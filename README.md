# Put Ahead on your car's HUD / cluster

**Ahead** is a navigation app for drivers. While it guides a route on the driver's phone, it can send its next turn, speed cameras,
police / hazard / crash / closure / traffic reports, the speed limit (and "you are speeding") and who is talking in a convoy to the
car - and the car draws them on its own **head-up display (HUD)** and **instrument cluster**.

This project is the open part of that: the small line protocol the phone speaks, and the C code that runs in the car to parse it and
draw it. It is MIT-licensed, so you can build it into your own head unit, HUD, cluster, dashboard or display app.

![Every view on the windscreen HUD](docs/img/hud/sheet.png)

*Every view as the car's windscreen HUD shows it (120 x 72 picture), rendered on a PC from the exact drawing calls the car code sends.
Cluster version: [docs/img/cluster/sheet.png](docs/img/cluster/sheet.png). Single views: `docs/img/hud/step01.png` .. `step40.png`.*

## What you can build

- **A head unit / HUD / cluster add-on:** show Ahead's directions, cameras and alerts on the car's own displays, next to (and politely
  out of the way of) the car's own navigation.
- **A display app:** an Android head unit, a tablet dash, a custom digital cluster or a small screen on the dashboard that shows what
  the Ahead app on the driver's phone sends.
- **A different car:** the parser and pictures do not care what display you have. The reference drawing backend speaks BMW's
  HUDTerminal (NBT EVO head units); for anything else you write one small backend (`backend.h`) or draw the view yourself.

Everything shown comes from **the Ahead app on the driver's own phone, over the car's local link**. Nothing here talks to the internet.

## Quick start (any Linux or macOS PC)

```
sh build.sh            # builds into out/ and runs every test
sh build.sh --shots    # also renders the pictures in docs/img/ (needs python3 + Pillow)
```

Needs `cc` and `python3`. `node`, OpenSSL (`libssl-dev`) and Pillow are optional; their tests are skipped without them.
`build.sh` runs: the parser test, the drawing-layer test, a phone/car agreement check (every line `js/hudlink.js` makes must be taken by
the C parser), an end-to-end run (fake phone -> receiver -> daemon -> drawing calls), the AUTH test and the automatic-pairing (APAIR)
test (needs python3 `cryptography`).

**Try it with the simulator** (two terminals):

```
out/ahead_hud_recv --port 6803 --dir /tmp --open      # development only: --open skips pairing
out/ahead_hudd --dir /tmp                             # prints every drawing call it would send (watches 5 s first, as on a car)
node js/example-send.js 127.0.0.1 6803                # a ~12 s drive: a turn, a camera, a police report, speeding
```

`out/ahead_hudd --demo` steps through every view once (~3 s each) - the same parked test you would run on a real car.

## Make the Ahead app find your head unit

The Ahead app on the phone does all of this by itself once your head unit answers - your users install nothing else and type nothing:

1. **Same network:** the phone must be on your head unit's own Wi-Fi (e.g. its wireless-CarPlay / Android Auto access point).
2. **Listen on TCP 6803** (`ahead_hud_recv` does by default).
   **Open your firewall for it.** Many head units filter everything by default (BMW NBT EVO's packet filter starts with `block all`):
   the phone's connection then simply times out. Allow only what Ahead needs - TCP from your Wi-Fi's subnet to your own address on
   6803 (and 6802 if you also use code pairing) - e.g. pf: `pass in quick inet proto tcp from 172.16.224.0/24 to 172.16.224.1 port
   { 6802, 6803 } keep state`. Check the rule before loading it (`pfctl -nf`), keep a copy of the old file, and give users an undo.
   A port that answers nothing (timeout) is almost always this; a port that refuses (connection refused) means nothing is listening.
3. **Be findable** at one of the addresses Ahead tries (in order): `172.16.224.1`, or the mDNS name **`ahead-hud.local`** (publish it on
   that Wi-Fi, e.g. avahi: `avahi-publish -a -R ahead-hud.local <your IP>`; iPhone: from Ahead's next app update).
4. **Let it pair itself:** start the receiver with `--apair-net <your Wi-Fi subnet>/24 --tokens <file>`. The first time Ahead guides
   a route on that Wi-Fi it pairs (APAIR, `PROTOCOL.md` 3b) - no code. Only use your head unit's *own* access point here.
5. **Draw** with `ahead_hudd` + a backend for your display, or call `cl_nav_line()` / `cl_nav_view()` from your own code and draw the
   view yourself.

The moment a head unit answers, Ahead shows "BMW head-up display" in its menu (the name is the same for every car) with **What shows
where**: one list of tick boxes for the instrument cluster and one for the HUD (everything on by default except the speeding blink). Ahead sends the ticks as one `SET` line; `cl_nav` applies the list of the screen being drawn on - the HUD when it
is on, otherwise the cluster - so your port gets the settings with no menu work. Before any head unit has answered, users never see
these settings.

## Port it to your display

The code is split so you take only what you need:

| path | what |
|---|---|
| `PROTOCOL.md` | the link: HELLO / caps, pairing + AUTH, automatic pairing (APAIR), every HUD line, rates, timers, priorities |
| `js/hudlink.js` | phone side: navigation state -> lines (dedupe, 3 lines a second, keep-alive, lanes, the per-screen SET). Browser or Node |
| `src/core/cl_nav.[ch]` | parses the lines, keeps the state, picks the ONE view to show. Portable C99, no malloc, no float |
| `src/core/cl_navd.[ch]` | turns a view into drawing calls: texts, our own arrow / roundabout / lane / camera / report pictures, blinking, HUD vs cluster sizing, and the rules that yield to the car's own navigation |
| `src/core/cl_hud.[ch]` | the HUDTerminal call layer: payload whitelist, own-call tracking, "someone else is drawing" detection, picture-size query |
| `src/core/cl_demo.[ch]` | the parked-only test sequence (40 views, ~3 s each) |
| `src/receiver/ahead_hud_recv.c` | reference TCP receiver: HELLO, AUTH, automatic pairing (APAIR), PING, HUD lines -> files |
| `src/daemon/ahead_hudd.c` | reference daemon: files -> `cl_nav` -> `cl_navd` -> a backend |
| `src/daemon/backend.h` | **the one thing you implement for a new display** (4 functions) |
| `src/daemon/backend_host.c` | a backend that prints every call (PCs, tests) |
| `src/most/backend_most.c` | the BMW NBT EVO backend: HUDTerminal 82/00 over the head unit's MOST server |
| `src/render/` | `hud_dump` + `hud_png.py`: draws the calls as PNGs (what you see above) |
| `src/test/`, `tools/` | tests, the agreement check, a fake phone |

**Three ways in, easiest first:**

1. **Just the view.** Feed every received line to `cl_nav_line()`, set `screen_hud` (1 = drawing on a HUD, 0 = a cluster), call `cl_nav_view()` ~10 times a second, and draw what it gives
   you (`kind`, `street`, `dist`, `unit`, `limit`, `blink`, turn `type` / `angle` / side, junction arms, lanes, `speeding` + `speed`)
   with your own icons. `cl_nav.c` is small and pure - port it to Kotlin / Swift / JS if that is easier.
2. **Our pictures, your screen.** `cl_navd_pic()` gives the same polygons the car draws (in a 0..100 square, with a colour role per
   polygon: white, grey, amber, red, blue). Fill them on any canvas.
3. **The whole thing.** Implement `backend.h` for your display bus (open, send one call, poll for incoming events, close) and reuse
   `ahead_hudd` + `cl_navd` as they are:

```c
int  backend_open(const char *name);                                   /* 0 = ready */
int  backend_send(void *u, uint16_t fkt, const uint8_t *p, size_t n);  /* one drawing call, 0 = sent */
void backend_poll(cl_hud *h, unsigned long long now);                  /* deliver answers / other clients' draws + terminal up/down */
void backend_close(void);
```

Pairing: show a 6-digit code on your screen and follow `PROTOCOL.md` section 3 (the reference receiver does AUTH; pairing UI is yours).
After any parser change run `node tools/agree.js out/nav_test` to prove the phone's lines are still taken.

**BMW NBT EVO (ID5 / ID6) notes.** `ahead_hudd` with `backend_most.c` registers with the head unit's MOST server as a client of
HUDTerminal (FBlock 0x82, instance 00) - the same terminal feeds the windscreen HUD and the cluster's middle display. The head unit runs
QNX 6.5 on ARMv7: build with the QNX SDK, or freestanding with an ARM gcc against QNX-compatible headers and stub `libc.so.3` /
`libsocket.so.3`. Before it ever touches a car, check the binary's imports (`readelf --dyn-syms`): ELF32 ARM, interpreter
`/usr/lib/ldqnx.so.2`, only `libc.so.3` / `libsocket.so.3`, no 64-bit division helpers, no TLS, no C++ runtime. The core is written
for this: integer maths only, no libm. Handle sets for the 6WA cluster (proven on a real F80), 6WB and F25 are in `cl_hud.c`.

## The protocol in a nutshell

Plain ASCII lines over TCP on the car's local network (`PROTOCOL.md` has every detail):

```
phone: BLA1 HELLO                       car: BLA1 OK v=.. nonce=<hex> caps=HELLO,AUTH,BYE,PING,HUD,HUD2,HUD3[,APAIR]
phone: BLA1 AUTH <phone id> <mac>       car: BLA1 OK auth          (token from a one-time pairing; nothing secret in clear)
phone: BLA1 HUD NAV 2 90 L p 200 m j=-90,0 l=lsSR High Street      next turn: right, 200 m, side roads, lanes, road name
phone: BLA1 HUD CAM fixed 30 300 m                                 speed camera (only where the country allows)
phone: BLA1 HUD LIM 30 mph s=38                                    the limit; s= only while speeding
phone: BLA1 HUD ALR police 400 m                                   a live report ahead (HUD2)
phone: BLA1 HUD TLK Sam                                            a convoy member talking (HUD2)
phone: BLA1 HUD SET c=tscrk h=tlscrk                              what the cluster / the HUD show (the user's tick boxes, HUD3)
phone: BLA1 HUD CLR cam                                            gone
```

The phone sends a line when it changes and repeats it every 3 s while it is still true (at most 3 lines a second); the car drops
anything not refreshed for 4 s.
The car shows one view at a time: camera > report > turn > speeding > talking > speed limit. The phone only sends what the car's
`caps` list.

## HUD vs cluster sizing

The car tells you which display the picture lands on: the drawing layer asks the picture image its size (ImageGetSize, read-only,
every 3 s).

| | windscreen HUD | instrument cluster |
|---|---|---|
| picture image | **120 x 72** | **176 x 126** |
| where the picture goes | x 42..102 (the part the HUD shows, clear of its own distance text), full height | centred, full height less 4 px |
| speed-limit sign alone | always shown (like the car's own sign) | only while speeding (`--cluster-limit always / off`, or the user's `SET`) |
| nothing to show | cleared | cleared, so the car's own bottom line (drive mode, odometer) comes back |

Turn arrows fill the height (on the HUD without the distance bar: the distance is written right beside it). On the cluster report and
sign pictures are drawn at 70 %, cameras 64 %, the talking speaker 55 %; on the HUD's narrow visible part they are full size. Colours are palette
roles (measured on a 6WA cluster: white 4, grey 3, red 5, amber 8); dark parts are holes, so every picture still reads on a display
that paints everything white. Force a layout with `ahead_hudd --picsize hud|cluster`.

![Every view on the cluster](docs/img/cluster/sheet.png)

## Safety rules (keep these in your port)

- **Test parked only.** The demo / test mode (`--demo`) must only start while parked, and must stop at once when the car moves
  (create `/tmp/ahead_hudtest.stop` from your speed watcher) or real phone lines arrive. It stops itself after 3 minutes at most.
- **Yield to the car's own navigation.** Any drawing on the display that is not ours = our turns and limit stay off until 5 s after
  the last one, and we never clear over someone else's drawing. Only a speed-camera warning may cover it, once per camera, for at most
  5 s - and if the other client keeps drawing, it wins at once. The first 5 s after the display comes up are watch-only.
- **Never stale.** Anything not refreshed for **4 s** is cleared, so a lost phone or a dropped link never leaves an arrow or a camera
  on the windscreen.
- **Never distract.** One small view at a time, fixed texts, no animation except the blink for "turn now", "camera close" and
  "speeding". The phone sends at most 2 lines a second; the car takes at most 4.
- **The display says no = stop.** One refusal from the cluster and nothing more is drawn that run. Only whitelisted calls ever leave
  (`cl_payload_ok`), at most 24 per step.
- **Respect local law.** Camera warnings follow the phone's per-country setting: where camera positions may not be shown the phone
  sends only "danger zone" or nothing. Do not add them back on the car side.

## Rules of use

- **The code is MIT** (see `LICENSE`). Use it in your own car, your products and your apps, commercial or not. Keep the copyright
  notice with it, as the MIT licence asks.
- **It contains no map, traffic, camera or report data, and no access to Ahead's servers.** Everything shown comes only from the Ahead
  app on the driver's phone, over the car's local link. There is no public API and no key. Do not try to scrape or call Ahead's
  servers - they only answer the genuine Ahead app, and they are rate-limited. Building something that pulls Ahead's maps or data into
  another maps app is not allowed.
- **The "Ahead" name and icon are not part of the MIT licence.** Don't use them in your product's name, logo or app icon. You may say
  your product **"works with Ahead"**. Details: `TRADEMARKS.md`.

## Credits

MIT, Copyright (c) 2026 Boring Mods - see `LICENSE`. The DSI client in `src/most/third_party/id6-most/` is MIT, Copyright (c) 2026
ID6 Apps contributors - see `NOTICE` and its own `LICENSE`, which must ship with every binary built from it. Turn type numbers follow
Apple's CarPlay maneuver types (numbers only). HUDTerminal function numbers, byte layouts and handle numbers are protocol facts observed
on real cars.
