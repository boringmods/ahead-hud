# Put Ahead on your car's HUD / cluster

**Ahead** is a navigation app for drivers. While it guides a route on the driver's phone, it can send its next turn, speed cameras,
police / hazard / crash / closure / traffic reports, the speed limit (and "you are speeding") and who is talking in a convoy to the
car - and the car draws them on its own **head-up display (HUD)** and **instrument cluster**.

This project is the open part of that: the small line protocol the phone speaks, a reference receiver, and the C code that parses
the lines and picks the one view to show. You draw that view on your display, with your own icons. It is MIT-licensed, so you can build
it into your own head unit, HUD, cluster, dashboard or display app.

![Every view on the windscreen HUD](docs/img/hud/sheet.png)

*Every view, as Ahead's own in-car version draws it on a windscreen HUD (cluster version: [docs/img/cluster/sheet.png](docs/img/cluster/sheet.png)).
These are pictures of the result only: the drawing is yours, on your display.*

## What you can build

- **A head unit / HUD / cluster add-on:** show Ahead's directions, cameras and alerts on the car's own displays, next to (and politely
  out of the way of) the car's own navigation.
- **A display app:** an Android head unit, a tablet dash, a custom digital cluster or a small screen on the dashboard that shows what
  the Ahead app on the driver's phone sends.
- **Any car or screen:** the parser does not care what display you have. It gives you one small view (a turn, a camera, a report,
  the limit, who is talking) and you draw it.

Everything shown comes from **the Ahead app on the driver's own phone, over the car's local link**. Nothing here talks to the internet.

## Quick start (any Linux or macOS PC)

```
sh build.sh            # builds into out/ and runs every test
```

Needs `cc` and `python3`. `node` and OpenSSL (`libssl-dev`) are optional; their tests are skipped without them.
`build.sh` runs: the parser test, a phone/car agreement check (every line `js/hudlink.js` makes must be taken by the C parser), an
end-to-end run (fake phone -> receiver -> viewer), the AUTH test and the automatic-pairing (APAIR) test (needs python3 `cryptography`).

**Try it with the simulator** (two terminals):

```
out/ahead_hud_recv --port 6803 --dir /tmp --open      # development only: --open skips pairing
out/ahead_view --dir /tmp                             # prints the one view to show, every time it changes
node js/example-send.js 127.0.0.1 6803                # a ~12 s drive: a turn, a camera, a police report, speeding
```

`out/ahead_view --demo` steps through every view once (~3 s each) - the parked test to check your drawing on a real car.

## Make the Ahead app find your head unit

The Ahead app on the phone does all of this by itself once your head unit answers - your users install nothing else and type nothing:

1. **Same network:** the phone must be on your head unit's own Wi-Fi (e.g. its wireless-CarPlay / Android Auto access point).
2. **Listen on TCP 6803** (`ahead_hud_recv` does by default).
   **Open your firewall for it.** Many head units filter everything by default:
   the phone's connection then simply times out. Allow only what Ahead needs - TCP from your Wi-Fi's subnet to your own address on
   6803 (and 6802 if you also use code pairing) - e.g. pf: `pass in quick inet proto tcp from 172.16.224.0/24 to 172.16.224.1 port
   { 6802, 6803 } keep state`. Check the rule before loading it (`pfctl -nf`), keep a copy of the old file, and give users an undo.
   A port that answers nothing (timeout) is almost always this; a port that refuses (connection refused) means nothing is listening.
3. **Be findable** at one of the addresses Ahead tries (in order): `172.16.224.1`, or the mDNS name **`ahead-hud.local`** (publish it on
   that Wi-Fi, e.g. avahi: `avahi-publish -a -R ahead-hud.local <your IP>`; iPhone: from Ahead's next app update).
4. **Let it pair itself:** start the receiver with `--apair-net <your Wi-Fi subnet>/24 --tokens <file>`. The first time Ahead guides
   a route on that Wi-Fi it pairs (APAIR, `PROTOCOL.md` 3b) - no code. Only use your head unit's *own* access point here.
5. **Draw:** call `cl_nav_line()` / `cl_nav_view()` from your own code (or start from `ahead_view.c`) and draw the view.

The moment a head unit answers, Ahead shows its head-up display settings in its menu with **What shows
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
| `src/core/cl_demo.[ch]` | the parked-only test sequence (40 views, ~3 s each) |
| `src/receiver/ahead_hud_recv.c` | reference TCP receiver: HELLO, AUTH, automatic pairing (APAIR), PING, HUD lines -> files |
| `src/example/ahead_view.c` | reference viewer: files -> `cl_nav` -> the view, printed as text (swap the print for your drawing) |
| `src/test/`, `tools/` | tests, the agreement check, a fake phone |

**How to port it:** feed every received line to `cl_nav_line()`, set `screen_hud` (1 = drawing on a HUD, 0 = a cluster), call
`cl_nav_view()` ~10 times a second, and draw what it gives you (`kind`, `street`, `dist`, `unit`, `limit`, `blink`, turn `type` /
`angle` / side, junction arms, lanes, `speeding` + `speed`) with your own icons. `cl_nav.c` is small and pure (portable C99, no malloc,
no float) - port it to Kotlin / Swift / JS if that is easier.

Pairing: show a 6-digit code on your screen and follow `PROTOCOL.md` section 3 (the reference receiver does AUTH; pairing UI is yours).
After any parser change run `node tools/agree.js out/nav_test` to prove the phone's lines are still taken.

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

## Safety rules (keep these in your port)

- **Test parked only.** The demo / test mode (`--demo`) must only start while parked, and must stop at once when the car moves
  (create `/tmp/ahead_hudtest.stop` from your speed watcher) or real phone lines arrive. It stops itself after 3 minutes at most.
- **Yield to the car's own navigation.** If the car's own navigation is showing something, don't draw over it; at most a
  speed-camera warning, once per camera, for a few seconds.
- **Never stale.** Anything not refreshed for **4 s** is cleared, so a lost phone or a dropped link never leaves an arrow or a camera
  on the windscreen.
- **Never distract.** One small view at a time, fixed texts, no animation except the blink for "turn now", "camera close" and
  "speeding". The phone sends at most 2 lines a second; the car takes at most 4.
- **The display says no = stop.** If your display refuses a draw, stop drawing for that run.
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

MIT, Copyright (c) 2026 Boring Mods - see `LICENSE`. Turn type numbers follow Apple's CarPlay maneuver types (numbers only).
