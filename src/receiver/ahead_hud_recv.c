/* ahead_hud_recv.c - reference receiver for the Ahead HUD link (part of ahead-hud, MIT licence). See PROTOCOL.md.
 *
 * A small, plain POSIX TCP server: the phone (Ahead) connects, says HELLO, proves it is paired (AUTH), then streams BLA1 HUD lines.
 * Each good line is written whole (temp file + rename, never half a file) to <dir>/ahead_hud_<kind>.txt as "<stamp> <line>", where
 * kind = nav | cam | lim | alr | tlk | set and a CLR line goes to every kind it clears. A renderer (src/example/ahead_view.c) polls those
 * files and draws. Splitting the two keeps the network code out of the process that talks to the car's display bus.
 *
 *   ahead_hud_recv [--port 6803] [--dir /tmp] [--tokens FILE] [--apair-net A.B.C.0/24] [--open] [--once]
 *     --tokens FILE  paired phones, one per line: "<phone id> <token as 64 hex>" (PROTOCOL.md section 3; APAIR adds lines here)
 *     --apair-net N  offer automatic pairing (APAIR, PROTOCOL.md 3b) to phones whose address is inside N - the head unit's OWN Wi-Fi
 *                    that only the car's phone can join (like a wireless-CarPlay Wi-Fi). This is how the Ahead app pairs itself: nothing to type.
 *     --open         development only: no AUTH needed. Never use it on a network other people can join.
 *     --once         serve one connection, then exit (tests)
 *
 * AUTH needs HMAC-SHA512: built with -DWITH_OPENSSL -lcrypto. Without OpenSSL only --open works (and AUTH is refused).
 * Pairing: APAIR (above) is built in. The 6-digit code pairing (PROTOCOL.md 3) needs a screen to show the code: add it if your head
 * unit has one; it is not needed for Ahead.
 */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#ifdef WITH_OPENSSL
#include <openssl/hmac.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#endif

#define CAPS "HELLO,AUTH,BYE,PING,HUD,HUD2,HUD3"   /* + ",APAIR" at the end when --apair-net is set */
#define HUD_LINE_MAX 120   /* longer = refused */
#define HUD_PER_S 4        /* more in one second = dropped (the phone resends within 3 s) */
#define HUD_BAD_MAX 32     /* this many refused lines = the connection is closed */
#define CMD_BAD_MAX 3

static const char *g_dir = "/tmp", *g_tokens = NULL;
static int g_open = 0;
static unsigned g_apair_net, g_apair_mask; static int g_apair = 0; static unsigned long long g_apair_t;
static unsigned g_seq;

static unsigned long long now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (unsigned long long)t.tv_sec * 1000ull + (unsigned long long)t.tv_nsec / 1000000ull; }
static void say(int c, const char *s) { size_t n = strlen(s); while (n) { ssize_t w = write(c, s, n); if (w <= 0) return; s += w; n -= (size_t)w; } }
static void hexs(char *o, const unsigned char *b, unsigned n) { unsigned i; for (i = 0; i < n; i++) sprintf(o + 2 * i, "%02x", b[i]); o[2 * n] = 0; }
#ifdef WITH_OPENSSL
static int unhex(unsigned char *o, const char *h, unsigned n) {
    unsigned i; for (i = 0; i < 2 * n; i++) { char c = h[i]; if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return -1; }
    if (h[2 * n]) return -1;
    for (i = 0; i < n; i++) { unsigned v; sscanf(h + 2 * i, "%2x", &v); o[i] = (unsigned char)v; }
    return 0;
}
#endif

/* write <dir>/ahead_hud_<kind>.txt atomically */
static int put(const char *kind, const char *data) {
    char p[600], t[620]; FILE *f;
    snprintf(p, sizeof p, "%s/ahead_hud_%s.txt", g_dir, kind); snprintf(t, sizeof t, "%s.tmp", p);
    if (!(f = fopen(t, "w"))) return -1;
    fputs(data, f);
    if (fclose(f) != 0) { unlink(t); return -1; }
    return rename(t, p);
}

/* light check (shape, ASCII, length) and file write; the renderer's cl_nav checks every field again. 0 = taken. */
static int hud_line(const char *line) {
    static const char *const kinds[6] = { "nav", "cam", "lim", "alr", "tlk", "set" };   /* set: what each screen shows (HUD3) */
    unsigned n = (unsigned)strlen(line), i; int want[6] = { 0, 0, 0, 0, 0, 0 }, k, any = 0; const char *v = line + 9; char b[200];
    if (n < 12 || n > HUD_LINE_MAX || strncmp(line, "BLA1 HUD ", 9)) return -1;
    for (i = 0; i < n; i++) if ((unsigned char)line[i] < 0x20 || (unsigned char)line[i] > 0x7e) return -1;
    if (!strncmp(v, "NAV ", 4)) want[0] = 1;
    else if (!strncmp(v, "CAM ", 4)) want[1] = 1;
    else if (!strncmp(v, "LIM ", 4)) want[2] = 1;
    else if (!strncmp(v, "ALR ", 4)) want[3] = 1;
    else if (!strncmp(v, "TLK ", 4)) want[4] = 1;
    else if (!strncmp(v, "SET ", 4)) want[5] = 1;
    else if (!strcmp(v, "CLR all")) want[0] = want[1] = want[2] = want[3] = want[4] = 1;
    else if (!strncmp(v, "CLR ", 4) && n == 16) { for (k = 0; k < 5; k++) if (!strcmp(v + 4, kinds[k])) want[k] = 1; }
    else return -1;
    snprintf(b, sizeof b, "%ld.%u %s\n", (long)getpid(), ++g_seq, line);
    for (k = 0; k < 6; k++) if (want[k] && !put(kinds[k], b)) any = 1;
    return any ? 0 : -1;
}

/* AUTH <id> <mac hex>: mac = first 32 bytes of HMAC-SHA512(token, "BLA1auth" | nonce) */
static int auth_ok(const char *id, const char *machex, const unsigned char nonce[32]) {
#ifdef WITH_OPENSSL
    FILE *f; char l[256]; unsigned char got[32], tok[32], msg[8 + 32], mac[64]; unsigned ml = 0; int hit = 0;
    if (!g_tokens || unhex(got, machex, 32)) return 0;
    if (!(f = fopen(g_tokens, "r"))) return 0;
    memcpy(msg, "BLA1auth", 8); memcpy(msg + 8, nonce, 32);
    while (fgets(l, sizeof l, f)) {
        char pid[32], th[80];
        if (sscanf(l, "%31s %79s", pid, th) != 2 || strcmp(pid, id) || unhex(tok, th, 32)) continue;
        if (!HMAC(EVP_sha512(), tok, 32, msg, sizeof msg, mac, &ml)) continue;
        { unsigned i, d = 0; for (i = 0; i < 32; i++) d |= (unsigned)(mac[i] ^ got[i]); if (!d) hit = 1; }   /* constant time */
    }
    fclose(f);
    return hit;
#else
    (void)id; (void)machex; (void)nonce; return 0;
#endif
}
static void fill_nonce(unsigned char n[32]) {
#ifdef WITH_OPENSSL
    if (RAND_bytes(n, 32) == 1) return;
#endif
    { FILE *f = fopen("/dev/urandom", "rb"); size_t got = f ? fread(n, 1, 32, f) : 0; if (f) fclose(f); if (got != 32) { unsigned i; srand((unsigned)time(NULL) ^ (unsigned)getpid()); for (i = 0; i < 32; i++) n[i] = (unsigned char)rand(); } }
}

#ifdef WITH_OPENSSL
/* APAIR (PROTOCOL.md 3b): X25519 with the fixed word "carplay" where the code would be. Only for a phone on --apair-net. */
static int hmac_parts(unsigned char out[64], const unsigned char *key, unsigned kl, const void *a, unsigned al, const void *b, unsigned bl,
                      const void *c, unsigned cl, const void *d, unsigned dl) {
    unsigned char m[8 + 8 + 32 + 32]; unsigned n = 0, ml = 0;
    if (al + bl + cl + dl > sizeof m) return -1;
    memcpy(m + n, a, al); n += al; memcpy(m + n, b, bl); n += bl; memcpy(m + n, c, cl); n += cl; memcpy(m + n, d, dl); n += dl;
    return HMAC(EVP_sha512(), key, (int)kl, m, n, out, &ml) ? 0 : -1;
}
/* bound(tag) = first 32 bytes of HMAC(HMAC(S, tag|"carplay"|ppk|apk), id) */
static int apair_bound(unsigned char out[32], const unsigned char S[32], const char *tag, const unsigned char ppk[32], const unsigned char apk[32], const char *id) {
    unsigned char in[64], o[64]; unsigned ml = 0;
    if (hmac_parts(in, S, 32, tag, 5, "carplay", 7, ppk, 32, apk, 32)) return -1;
    if (!HMAC(EVP_sha512(), in, 64, (const unsigned char *)id, strlen(id), o, &ml)) return -1;
    memcpy(out, o, 32); return 0;
}
static int id_ok(const char *id) { size_t n = strlen(id), i; if (n < 4 || n > 24) return 0; for (i = 0; i < n; i++) { char c = id[i]; if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return 0; } return 1; }
/* keep the token: this phone id's old line goes, the newest auto phone replaces any older one (lines marked " auto") */
static int token_save(const char *id, const unsigned char tok[32]) {
    char l[256], t[620], th[65]; FILE *f, *o; hexs(th, tok, 32);
    if (!g_tokens) return -1;
    snprintf(t, sizeof t, "%s.new", g_tokens);
    if (!(o = fopen(t, "w"))) return -1;
    if ((f = fopen(g_tokens, "r"))) { while (fgets(l, sizeof l, f)) { char pid[32]; if (sscanf(l, "%31s", pid) == 1 && (!strcmp(pid, id) || strstr(l, " auto"))) continue; fputs(l, o); } fclose(f); }
    fprintf(o, "%s %s auto\n", id, th);
    if (fclose(o)) return -1;
    return rename(t, g_tokens);
}
/* the whole APAIR exchange on this connection; 1 = paired (the session is authed) */
static int apair(int c, const char *id, const char *ppkhex, char *buf, size_t *have, size_t cap) {
    unsigned char ppk[32], apk[32], S[32], want[32], back[32], tok64[64], got[32]; size_t L = 32, sl = 32; char hx[65], r[200], line[256] = "";
    EVP_PKEY_CTX *kc = NULL, *dc = NULL; EVP_PKEY *mine = NULL, *peer = NULL; int ok = 0;
    if (!id_ok(id) || unhex(ppk, ppkhex, 32)) { say(c, "BLA1 ERR bad pair\n"); return 0; }
    if (!(kc = EVP_PKEY_CTX_new_id(EVP_PKEY_X25519, NULL)) || EVP_PKEY_keygen_init(kc) <= 0 || EVP_PKEY_keygen(kc, &mine) <= 0) goto out;
    if (EVP_PKEY_get_raw_public_key(mine, apk, &L) <= 0 || L != 32) goto out;
    if (!(peer = EVP_PKEY_new_raw_public_key(EVP_PKEY_X25519, NULL, ppk, 32))) goto out;
    if (!(dc = EVP_PKEY_CTX_new(mine, NULL)) || EVP_PKEY_derive_init(dc) <= 0 || EVP_PKEY_derive_set_peer(dc, peer) <= 0 || EVP_PKEY_derive(dc, S, &sl) <= 0 || sl != 32) goto out;
    { unsigned i, z = 0; for (i = 0; i < 32; i++) z |= S[i]; if (!z) goto out; }
    hexs(hx, apk, 32); snprintf(r, sizeof r, "BLA1 PK %s\n", hx); say(c, r);
    {   char *nl; ssize_t n;   /* the next line must be ACONFIRM */
        while (!(nl = memchr(buf, '\n', *have))) { if (*have == cap) goto out; n = read(c, buf + *have, cap - *have); if (n <= 0) goto out; *have += (size_t)n; }
        n = nl - buf; if ((size_t)n >= sizeof line) goto out; memcpy(line, buf, (size_t)n); line[n] = 0; *have -= (size_t)n + 1; memmove(buf, nl + 1, *have);
        while (n && (line[n - 1] == '\r' || line[n - 1] == ' ')) line[--n] = 0; }
    if (strncmp(line, "BLA1 ACONFIRM ", 14) || unhex(got, line + 14, 32) || apair_bound(want, S, "BLA1q", ppk, apk, id)) { say(c, "BLA1 ERR not paired\n"); goto out; }
    { unsigned i, d = 0; for (i = 0; i < 32; i++) d |= (unsigned)(want[i] ^ got[i]); if (d) { say(c, "BLA1 ERR not paired\n"); goto out; } }
    if (apair_bound(back, S, "BLA1b", ppk, apk, id) || hmac_parts(tok64, S, 32, "BLA1t", 5, "carplay", 7, ppk, 32, apk, 32) || token_save(id, tok64)) { say(c, "BLA1 ERR cannot save\n"); goto out; }
    hexs(hx, back, 32); snprintf(r, sizeof r, "BLA1 OK paired %s\n", hx); say(c, r); ok = 1;
out:
    EVP_PKEY_CTX_free(kc); EVP_PKEY_CTX_free(dc); EVP_PKEY_free(mine); EVP_PKEY_free(peer);
    if (!ok && line[0] == 0) say(c, "BLA1 ERR not paired\n");
    return ok;
}
#endif
/* is this phone on the --apair-net subnet? */
static int on_apair_net(int c) {
    struct sockaddr_in a; socklen_t l = sizeof a;
    if (!g_apair || getpeername(c, (struct sockaddr *)&a, &l) || a.sin_family != AF_INET) return 0;
    return (ntohl(a.sin_addr.s_addr) & g_apair_mask) == g_apair_net;
}

/* one phone connection */
static void session(int c) {
    char buf[512], line[256]; size_t have = 0; unsigned char nonce[32]; char nh[65];
    int authed = g_open, bad = 0, hud_ok = 0, hud_bad = 0, hud_n = 0; unsigned long long hud_t = 0;
    struct timeval tv = { 30, 0 };
    setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);   /* a dead phone: the renderer's 4 s stale timer already cleared the HUD */
    fill_nonce(nonce); hexs(nh, nonce, 32);
    for (;;) {
        char *nl; ssize_t r;
        while (!(nl = memchr(buf, '\n', have))) {
            if (have == sizeof buf) return;   /* a line too long for the protocol: drop the link */
            r = read(c, buf + have, sizeof buf - have);
            if (r <= 0) return;
            have += (size_t)r;
        }
        {   size_t n = (size_t)(nl - buf); if (n >= sizeof line) n = sizeof line - 1;
            memcpy(line, buf, n); line[n] = 0;
            have -= (size_t)(nl - buf) + 1; memmove(buf, nl + 1, have);
            while (n && (line[n - 1] == '\r' || line[n - 1] == ' ')) line[--n] = 0; }
        if (!strcmp(line, "BLA1 HELLO")) {
            char r2[256]; snprintf(r2, sizeof r2, "BLA1 OK v=1 agent=on paired=%d pairing=0 nonce=%s caps=" CAPS "%s\n", g_tokens ? 1 : 0, nh, g_apair ? ",APAIR" : ""); say(c, r2);
        } else if (!strcmp(line, "BLA1 PING")) { say(c, "BLA1 PONG\n");   /* the app's keep-alive (every 10 s) */
        } else if (!strncmp(line, "BLA1 APAIR ", 11)) {   /* PROTOCOL.md 3b: once per connection, one every 5 s, only on --apair-net */
            char id[32], pk[80]; unsigned long long t = now_ms();
            if (!g_apair || !on_apair_net(c)) { say(c, "BLA1 ERR not on the CarPlay Wi-Fi\n"); return; }
            if (g_apair_t && t - g_apair_t < 5000) { say(c, "BLA1 ERR try again in 5 s\n"); return; }
            g_apair_t = t;
            if (sscanf(line + 11, "%31s %79s", id, pk) != 2) { say(c, "BLA1 ERR bad pair\n"); return; }
#ifdef WITH_OPENSSL
            if (!apair(c, id, pk, buf, &have, sizeof buf)) return;
            authed = 1;
#else
            say(c, "BLA1 ERR auto pairing off\n"); return;
#endif
        } else if (!strncmp(line, "BLA1 AUTH ", 10)) {
            char id[32], mh[80];
            if (sscanf(line + 10, "%31s %79s", id, mh) == 2 && auth_ok(id, mh, nonce)) { authed = 1; say(c, "BLA1 OK auth\n"); }
            else { say(c, "BLA1 ERR not paired\n"); if (++bad >= CMD_BAD_MAX) return; }
        } else if (!strcmp(line, "BLA1 BYE")) { say(c, "BLA1 OK bye\n"); return;
        } else if (!authed) { say(c, "BLA1 ERR pair or auth first\n"); if (++bad >= CMD_BAD_MAX) return;
        } else if (!strncmp(line, "BLA1 HUD ", 9)) {   /* fire-and-forget: answered once on the first good line, once on the first bad one */
            unsigned long long t = now_ms();
            if (t - hud_t >= 1000) { hud_t = t; hud_n = 0; }
            if (++hud_n > HUD_PER_S) continue;
            if (!hud_line(line)) { if (!hud_ok) say(c, "BLA1 OK hud\n"); hud_ok = 1; }
            else { if (!hud_bad) say(c, "BLA1 ERR hud line refused\n"); if (++hud_bad >= HUD_BAD_MAX) return; }
        } else if (!strncmp(line, "BLA1 ", 5)) { say(c, "BLA1 ERR unknown\n"); if (++bad >= CMD_BAD_MAX) return; }
        else return;   /* not our protocol */
    }
}

int main(int argc, char **argv) {
    int port = 6803, once = 0, i, s, one = 1; struct sockaddr_in a;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--port") && i + 1 < argc) port = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--dir") && i + 1 < argc) g_dir = argv[++i];
        else if (!strcmp(argv[i], "--tokens") && i + 1 < argc) g_tokens = argv[++i];
        else if (!strcmp(argv[i], "--apair-net") && i + 1 < argc) {
            char net[32]; const char *v = argv[++i], *sl = strchr(v, '/'); int bits = sl ? atoi(sl + 1) : 24; struct in_addr ia;
            snprintf(net, sizeof net, "%.*s", sl ? (int)(sl - v) : (int)strlen(v), v);
            if (bits < 8 || bits > 32 || inet_pton(AF_INET, net, &ia) != 1) { fprintf(stderr, "--apair-net: A.B.C.D/bits\n"); return 2; }
            g_apair_mask = bits == 32 ? 0xffffffffu : ~((1u << (32 - bits)) - 1u); g_apair_net = ntohl(ia.s_addr) & g_apair_mask; g_apair = 1; }
        else if (!strcmp(argv[i], "--open")) g_open = 1;
        else if (!strcmp(argv[i], "--once")) once = 1;
        else { fprintf(stderr, "usage: ahead_hud_recv [--port N] [--dir D] [--tokens FILE] [--apair-net A.B.C.D/bits] [--open] [--once]\n"); return 2; }
    }
    if (g_apair && !g_tokens) { fprintf(stderr, "--apair-net needs --tokens FILE (where the paired phones are kept)\n"); return 2; }
    signal(SIGPIPE, SIG_IGN);
    if ((s = socket(AF_INET, SOCK_STREAM, 0)) < 0) { perror("socket"); return 1; }
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons((unsigned short)port); a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 2)) { perror("bind/listen"); return 1; }
    fprintf(stderr, "ahead_hud_recv: port %d, files in %s%s\n", port, g_dir, g_open ? " (OPEN: no auth, development only)" : "");
    for (;;) {   /* one phone at a time: the HUD has one driver */
        int c = accept(s, NULL, NULL);
        if (c < 0) { if (errno == EINTR) continue; perror("accept"); return 1; }
        session(c); close(c);
        if (once) break;
    }
    close(s);
    return 0;
}
