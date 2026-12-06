# Ahead HUD link - protocol

The phone (the Ahead navigation app) tells the car what to show; the car decides how and whether to draw it. Everything is plain
ASCII lines ending in `\n` (a trailing `\r` is ignored). The reference code: phone side `js/hudlink.js`, car side
`src/receiver/ahead_hud_recv.c` (link) and `src/core/cl_nav.c` (parser + view).

## 1. Transport

- TCP, the head unit listens on port **6803**, on the Wi-Fi network the phone joins in the car (the head unit's own access point, e.g. the
  wireless-CarPlay Wi-Fi).
- **How the Ahead app finds it** - it tries these addresses in order and uses the first that answers:
  1. `172.16.224.1` (BMW NBT EVO's CarPlay Wi-Fi address),
  2. `ahead-hud.local` (an mDNS name: publish it on your head unit's Wi-Fi, e.g. with avahi; needs Ahead's next app update on iPhone).
  So your head unit needs **one** of: that IP on its Wi-Fi interface, or the mDNS name `ahead-hud.local` pointing at it.
- Ahead only looks while it is guiding a route, so a head unit that is never found costs nothing. The first time a head unit answers
  `HELLO`, Ahead shows its "BMW head-up display" settings (what shows on the cluster / the HUD); before that, users never see them.
- One phone at a time. The car may close the link at any time; the phone reconnects. Because every HUD item expires on the car after
  4 s without a refresh, a dropped link can never leave a stale arrow or camera on the windscreen.
- Every command line starts `BLA1 `. A command is answered with one line starting `BLA1 OK`, `BLA1 ERR` (or `BLA1 PK` during pairing).
  A phone must skip any other line the car sends, so a newer car can add its own lines.
- Keep-alive: the phone sends `BLA1 PING` every 10 s; answer `BLA1 PONG` (an `ERR unknown` would count as a bad command).

## 2. HELLO and caps

```
phone: BLA1 HELLO
car:   BLA1 OK v=<version> agent=on paired=<n> pairing=<0|1> nonce=<64 hex> caps=HELLO,AUTH,BYE,PING,HUD,HUD2,HUD3[,APAIR]
```
New fields are only ever added at the end. `caps` lists what this car takes:

| cap | meaning |
|---|---|
| `HUD` | NAV, CAM, LIM, CLR lines |
| `HUD2` | also ALR (live reports ahead) and TLK (convoy talking) |
| `HUD3` | NAV may carry the optional `j=` and `l=` tokens (junction arms, lanes), and the phone sends `SET` (what each screen shows, section 4b) |
| `APAIR` | automatic pairing over the car's own CarPlay Wi-Fi (section 3b), no code to type |

`LIM ... s=<speed>` needs no cap: a car that does not know `s=` ignores it.

The phone sends **only** what the caps allow: an older car refuses an unknown line, and the phone must not even send a `CLR alr` to a
car without HUD2.

## 3. Pairing and AUTH (challenge-response with a pairing token)

Nothing secret ever crosses the link in clear, and there are no fixed keys anywhere: each phone/car pair makes its own token.

**Pairing (once per phone)** - the car shows a 6-digit code on its own screen (only someone sitting in the car can read it):
1. phone makes an X25519 key pair, sends `BLA1 PAIR <phone id> <phone public key, 64 hex>`;
2. car answers `BLA1 PK <car public key, 64 hex>`; both compute the X25519 shared secret `S`;
3. phone proves it knows the code: `BLA1 CONFIRM <hex of first 32 bytes of HMAC-SHA512(HMAC-SHA512(S, "BLA1p"|code|ppk|apk), id)>`;
4. car checks it and proves the same back: `BLA1 OK paired <same construction with tag "BLA1a">`; the phone checks that
   (a wrong code on either side = not paired);
5. both keep `token = first 32 bytes of HMAC-SHA512(S, "BLA1t"|code|ppk|apk)` (phone: app storage; car: its list of up to 4 phones).

`ppk` / `apk` = phone / car public key bytes, `|` = byte concatenation, strings are ASCII. A phone id is 4-24 characters
`[A-Za-z0-9-]`, random per phone.

**Every later session:**
```
phone: BLA1 HELLO                 car: BLA1 OK ... nonce=<32 random bytes as hex> ...
phone: BLA1 AUTH <phone id> <hex of first 32 bytes of HMAC-SHA512(token, "BLA1auth" | nonce)>
car:   BLA1 OK auth               (or BLA1 ERR not paired; 3 bad commands close the link)
```
The car compares in constant time. Before AUTH every other command gets `BLA1 ERR pair or auth first`. The nonce is new for every
connection, so a recorded session cannot be replayed. The reference receiver implements AUTH (with OpenSSL); pairing is left to your
head unit's UI (see README).

### 3b. Automatic pairing (APAIR) - nothing to type

A head unit with wireless CarPlay may offer `APAIR` (at the end of its caps). It lets the phone pair itself the first time it guides a
route, like the car's own CarPlay features:

```
phone: BLA1 APAIR <phone id> <phone public key, 64 hex>
car:   BLA1 PK <car public key, 64 hex>
phone: BLA1 ACONFIRM <hex of first 32 bytes of HMAC-SHA512(HMAC-SHA512(S, "BLA1q"|"carplay"|ppk|apk), id)>
car:   BLA1 OK paired <same construction with tag "BLA1b">
both:  token = first 32 bytes of HMAC-SHA512(S, "BLA1t"|"carplay"|ppk|apk)
```

The same X25519 exchange as section 3, with the fixed word `carplay` where the code would be. What makes it safe is **where** it is
accepted, so a car that offers APAIR must enforce all of these:
- only on the head unit's own CarPlay Wi-Fi (the car listens there, and the phone's address must be on that same subnet). The WPA2 key of
  that network only ever goes to the phone the car has CarPlay with, so a phone on it is the CarPlay phone in the car;
- one try per connection, at most one every 5 s; never for a phone id already paired with the code;
- the token it makes is **HUD-only**: the car takes only HUD / BYE (and keep-alive) lines from it, nothing that changes the car;
- one auto-paired phone per car (the newest replaces the older one); the owner can switch APAIR off.

Every later session still uses AUTH. The phone falls back to the code (section 3) when the car does not list APAIR or refuses it. The
reference receiver offers APAIR only when started with `--apair-net <your head unit's own Wi-Fi subnet>` (it then checks the phone's
address, keeps the token in `--tokens` and marks it `auto`; the newest auto phone replaces the older one). Never point it at a network
other people can join.

`BLA1 BYE` -> `BLA1 OK bye`, the car closes the link.

## 4. HUD lines (after AUTH)

Fire-and-forget: the car answers `BLA1 OK hud` to the **first** good HUD line of a connection and `BLA1 ERR hud line refused` to the
**first** bad one, nothing else. Limits on the car: a line is at most 120 characters, printable ASCII only; more than 4 lines in one
second are dropped; 32 refused lines close the link.

```
BLA1 HUD NAV <type> <angle|-> <L|R> <state> <dist> <unit> [j=<deg>[,<deg>..]] [l=<lanes>] <road...>
BLA1 HUD CAM <fixed|section|red|zone> <limit> <dist> <unit>
BLA1 HUD LIM <limit> <kmh|mph> [s=<speed>]
BLA1 HUD ALR <police|hazard|crash|closure|traffic> <dist> <unit>        (HUD2)
BLA1 HUD TLK <name>                                                     (HUD2)
BLA1 HUD CLR <nav|cam|lim|alr|tlk|all>
```

| field | values |
|---|---|
| `type` | 0..53, the turn kind (table below) |
| `angle` | -180..180 degrees, 0 = straight on, + = right; `-` = unknown. For roundabouts: the exit's direction |
| `L`/`R` | the country drives on the Left / Right (roundabout direction, U-turn side) |
| `state` | `c` continue, `i` initial, `p` prepare, `x` execute (the turn is happening now: the car blinks it) |
| `dist` | digits with at most one dot, at most 6 characters: `450`, `1.2` |
| `unit` | `m`, `km`, `yd`, `mi` |
| `j=` | (HUD3, optional) up to 4 other roads at the junction, degrees like `angle`, drawn grey |
| `l=` | (HUD3, optional) 1..6 lanes left to right, one letter each: `S`/`L`/`R` = this lane's arrow straight/left/right; upper case = take this lane, lower case = not |
| `road` | the rest of the line: road name and/or exit (`Exit 18 A46 Bath`), ASCII, the phone cuts it to 32, the car shows 22 |
| `limit` | 0..250 (0 = none / unknown; a zone always sends 0) |
| `s=` | (LIM, optional) the car's speed 0..400 in the same unit, sent **only while the phone's own over-limit rule says over** (per-country tolerance). The car's rule is then simply speed > limit: the limit sign blinks (the speed itself is not written: the car already shows it), and stays on 2 s after the last over line so it never flickers at the threshold |
| `name` | the rest of the line, ASCII, shown as `<name> talking` (cut to 14) |

### 4b. What each screen shows (HUD3)

```
BLA1 HUD SET c=<letters|-> h=<letters|->
```
The user's tick boxes in Ahead: `c=` for the instrument cluster, `h=` for the windscreen HUD. Letters (in this order, any subset):
`t` turns, `l` speed limit (beside turns and on its own), `s` blink the limit sign while speeding (unticked: the sign stays steady), `c` speed cameras, `r` police / hazards / traffic reports,
`k` convoy talking; `-` = nothing. Ahead's default: everything except the speeding blink on both (`c=tlcrk h=tlcrk`): a driver who cruises over the limit does not want a
sign blinking all the time; unticked, the plain limit sign simply stays up.

The receiver keeps it until the next SET (no stale timer, CLR does not touch it) and uses the list of **the screen it is drawing on**:
the HUD when the car's HUD is on, otherwise the cluster (on a BMW the picture image size tells which: 120 x 72 = HUD, 176 x 126 =
cluster). No SET yet (an older phone) = show everything, except the plain limit sign on a cluster (`cl_navd.lim_cluster`). The phone sends SET when it changes and again every 30 s (a head unit that restarted gets it
back), and sends every other line as before: the filtering happens on the car.

The phone folds accents to ASCII (`Strasse`, `Malmo`) before sending.

**Turn types** (the same numbers as Apple's CarPlay maneuver types): 0 no turn, 1 left, 2 right, 3 straight ahead, 4 U-turn,
5 follow road, 6 enter roundabout, 7 exit roundabout, 8 off ramp, 9 on ramp, 10 arrive (end of navigation), 11 start route,
12 arrive at destination, 13 keep left, 14 keep right, 15 enter ferry, 16 exit ferry, 17 change ferry, 18 start route with U-turn,
19 U-turn at roundabout, 20 left at end, 21 right at end, 22 highway off ramp left, 23 highway off ramp right, 24 arrive (destination
on the left), 25 arrive (destination on the right), 26 U-turn when possible, 27 arrive (end of directions), 28..46 roundabout exit
1..19, 47 sharp left, 48 sharp right, 49 slight left, 50 slight right, 51 change highway, 52 change highway left, 53 change highway right.

### What the phone sends, and when (js/hudlink.js `session().feed`)

- The phone calls `feed()` on every navigation update (about once a second) with the current turn, camera, limit, report and talker.
- A line is sent only when it **changed**, or as a **keep-alive** every 3 s while it is still true (the car's stale timer is 4 s).
- When something is gone (route ended, camera passed, alerts switched off) it sends `CLR <kind>` once.
- At most **3 lines a second**: first any line due for its keep-alive (so nothing is ever dropped by the car's stale timer while two
  other things change every second), then in priority order: SET, camera, report, turn, limit, talking; the rest go on the next tick.
  Speeding starting or ending (`s=` appearing / going) jumps straight after the camera.
- Lanes (`l=`, HUD3) go with the turn only within 1 km of it.
- Cameras follow the user's country setting: `full` (kind + limit), `zone` (only `CAM zone 0 ...`, for countries where camera
  positions may not be shown), `off` (no CAM line at all).
- Units follow the phone's setting: metric `m`/`km` (5 m steps under 100 m, 10 m steps under 1 km, one decimal under 10 km),
  imperial `yd` (10 yd steps under 1000 yd) then `mi` with one decimal.

## 5. What the car shows (src/core/cl_nav.c)

One view at a time, in this priority:
1. **camera** - when it is a zone, or there is no turn, or it is within 500 m and the turn is not executing; blinks within 200 m;
2. **report ahead** (HUD2) - when it is nearer than the turn (or there is no turn) and the turn is not executing; blinks within 200 m;
3. **turn** - blinks while executing;
4. **speeding** - the limit sign blinking (LIM with `s=` over the limit; no speed text, the car shows its own);
5. **talking** (HUD2) - only where the plain limit sign or nothing would be; never over a turn, camera or report;
6. **speed limit** - the round red-ringed sign on its own, no street text.

Anything not refreshed for **4 s** is dropped. Street texts: `SPEED CAMERA [limit]`, `RED LIGHT CAMERA`, `AVERAGE SPEED CHECK`,
`DANGER ZONE`, `POLICE AHEAD`, `HAZARD AHEAD`, `CRASH AHEAD`, `ROAD CLOSED AHEAD`, `TRAFFIC AHEAD`, `<name> talking`.

### HUD vs cluster (src/core/cl_navd.c)

The drawing layer asks the car's picture image its size (HUDTerminal ImageGetSize, read-only, every 3 s): **120 x 72** = the windscreen
HUD is on, **176 x 126** = it is off and the picture goes to the instrument cluster. Pictures are fitted to it: on the HUD hard left at
the full height (next to the distance, as the car's own navigation); on the cluster centred. Turn arrows fill the height; reports and
signs are drawn at 70 %, cameras 64 %, the talking speaker 55 %, so they look calm next to the arrows.

On the **cluster** our picture replaces the car's own bottom line (drive mode, odometer), so it is only up while there is something to
act on: turns, cameras, reports, talking and speeding. The plain limit sign is **not** shown there on its own (`cl_navd.lim_cluster`:
`SPEEDING` default, `ALWAYS`, `OFF`), and with nothing to show our drawing is cleared so the car's line comes back. The **HUD** keeps the
limit sign up all the time, like the car's own sign.

Colours are palette indices per role (white 4, grey 3, red 5, amber 8 measured on a 6WA cluster: no true red or blue exists there, so
red/amber show as orange-red). Dark parts are holes, never painted, so every picture still reads on a cluster that paints everything white.

## 6. Receiver -> renderer files (reference design only)

`ahead_hud_recv` writes each good line whole (temp + rename) to `<dir>/ahead_hud_<kind>.txt` as `<stamp> <line>`; a CLR goes to every
kind it clears. `ahead_hudd` polls them every 200 ms and feeds a line to `cl_nav` whenever the stamp changes. You can skip the files and
call `cl_nav_line()` straight from your own network code.
