# Pablo

Pablo is a little pet on a Waveshare **ESP32-S3-Touch-LCD-1.85B** (round 360×360 touch screen) that chats
with your T3 Code agent by voice or typing, at home over Wi-Fi and away over Tailscale.

![Screens drawn by the simulator](docs/screens.png)

```
pet (ESP32) --home Wi-Fi, or Tailscale--> bridge on your Mac --> T3 Code (chats + speech-to-text)
```

- [Status](#status-26-december-2026) · [Set up](#set-it-up) · [Use](#using-the-pet) ·
  [Safety](#safety) · [Problems](#if-something-is-wrong) · [How it works](#how-it-works) ·
  [Developing](#developing) · [What we did](#what-we-did-and-why) ·
  [Left to do](#left-to-do) · [Remove](#remove-everything)

## Status (27 December 2026)

| Part | State |
|---|---|
| PabloOS 2 screens (0.4.0) | Pass the simulator. Flashed: the board starts, joins Wi-Fi, reaches the bridge, rests and reads the battery. |
| Touch controls, swipes, sounds, voice chat (0.4.0) | Tried by hand on the board: work. |
| BOOT button | Works. |
| Sessions list and finish chime (0.5.0) | Pass the simulator and tried by hand on the board: work. |
| Tailscale | Works from a phone hotspot (checked 26 December 2026, with the access rule in step 4 below). |

## Set it up

Run every command here from the repository folder (the one with `env.sh`).

You need: the board, a USB-C **data** cable, this Mac with T3 Code and Tailscale, and a 2.4 GHz
Wi-Fi network. The build tools are already downloaded into `ai/esp32`.

### 1. Get T3 Code ready
Open T3 Code. For voice, open **Settings → Voice** and download a speech model. T3's default model
is English only. Typing works without any model.

### 2. Run setup, once
```bash
node t3-pet/bridge/pet-bridge.mjs setup
```
It does five things:
- creates the pet's secret token in `bridge/config.json`,
- writes `firmware/main/pet_config.h` (token, port, your Mac's local name, local IP, Tailscale IP),
- creates `ai/esp32/pet-home` and adds it to T3 Code as a project,
- picks the model for new pet chats (`claudeAgent` and the model T3 marks as default),
- sets Pablo to ask you before changing anything (see [Safety](#safety)).

T3 Code must be open.

Options:

| Option | Meaning |
|---|---|
| `--project /path/to/folder` | Let the pet work in your own project instead of `pet-home`. |
| `--read /path/to/folder` | A folder he may also read without asking, such as your notes. Repeat for more. Applies when the project is first added. |
| `--model <slug>` | Model for new pet chats. Default `claude-haiku-5-5`. A chat keeps the model it started with. |
| `--provider <id>` | T3 provider instance. Default `claudeAgent`. |

Keep Tailscale on while you run it, or the Tailscale address is left empty.

### 3. Start the bridge and leave it running
```bash
caffeinate -s node t3-pet/bridge/pet-bridge.mjs
```
`caffeinate` keeps the Mac awake while the bridge runs: see
[Keeping the Mac awake](#keeping-the-mac-awake).

macOS may ask whether `node` can accept incoming connections: choose **Allow** (your firewall is
on). Look for `Voice: ready.` Stop it with Ctrl+C.

### 4. Flash the board (second terminal)
```bash
./t3-pet/flash.sh
```
It builds, flashes and then shows the board's log (leave with Ctrl+]). If no board is found:
unplug, hold **BOOT**, plug in, let go. This **replaces Waveshare's demo**, see
[Get the factory demo back](#get-the-factory-demo-back).

### 5. Join your home Wi-Fi
On the pet: **gear → Wi-Fi → your network → password → ✓**.
If your network is missing, tap the round arrow at the top to scan again. The first network you add is marked
**Home**. Up to 5 networks are remembered.

### 6. Say hello
**Tap Pablo**, speak, tap him again (or just stop talking), check the text, press **Send**.

### 7. Turn on Tailscale (away from home)
1. On the pet: **gear → Tailscale** to turn it on. A QR code appears.
2. Scan it with your phone and sign in to the **same Tailscale account as your Mac**.
3. In the Tailscale admin console: **pablo → Disable key expiry**, so it does not sign out later.
4. If your tailnet has access rules, let the pet reach your Mac on TCP port 8737. Better, give
   it its own tag (such as `tag:pet`) with only that rule, so it has none of your other rights;
   tagging also disables key expiry.
5. Test: turn on your phone's hotspot, join the pet to it (gear → Wi-Fi), send a message.

If you close the QR code too early, turn Tailscale off and on again.

## Using the pet

The screens are drawn in [docs/pablo-os-2.html](docs/pablo-os-2.html).

| You want to | Do this |
|---|---|
| Talk | **Tap Pablo**, speak, tap again. Or hold the **BOOT** button while you speak. Up to 20 seconds. |
| Send or drop what was heard | **Send** or **Cancel**. |
| Go back | Swipe right, tap the bottom of the screen, or tap **BOOT**. |
| Turn the screen off | Tap **BOOT** on the first screen; tap it again to light up. Touch is ignored meanwhile, and replies are still heard. |
| Quick controls (sound, microphone, brightness, type) | Swipe **down** on the first screen. |
| Quick replies or the keyboard | Swipe **up** on the first screen. |
| Hear a reply again, or answer it | The round arrow, or the microphone, under the reply. |
| Answer the agent's question | **Yes**, **No**, or tap Pablo and say something else. |
| Stop him speaking | Tap the orb, or press BOOT. |
| Switch or start a chat | List button → tap a chat. Scroll for older ones. |
| See what else is running on the Mac | List button → **Sessions** (or ask "what's running?"). Tap one to hear its latest reply. |
| Change settings | Gear button: see below. |
| Mark a network as Home, or forget it | Gear → Wi-Fi → **hold** a saved network. |
| Retype a changed password | Tap the network; when joining fails, tap it again. |
| Switch off or on | Hold **PWR** 2 seconds (built into the board; software cannot use this button). |

**Settings:**

| Setting | What it does |
|---|---|
| Battery | The level, and **Charging** while power is going in. The first screen shows a bolt while it charges. |
| Wi-Fi, Tailscale | Networks, and reaching the Mac from away. |
| Volume | Speaker loudness, in steps of 10. |
| Replies | Voice and text (**Both**), **Text** only, or **Voice** only. |
| Microphone | **Muted** stops both tapping and BOOT from recording. |
| Check words | Show what was heard before sending it. Off sends it at once. |
| Quiet stop | After a tap, stop recording when you have been quiet for about 1.6 seconds. |
| Sounds | Chimes when listening starts and ends, and when a reply arrives. |
| Alerts | Say when another session on the Mac stops working: a chime (if Sounds is on) and a notice. |
| Screen | Brightness, and when to rest (30 s, 1 min, 5 min, never). |
| Time | Set hours and minutes (hold to run through them). **Mac sets it** lets the bridge keep it right; changing the time yourself turns that off. |
| Colour | Cyan, amber, violet or green. |
| Brain | Haiku, Sonnet or Opus, for **new** chats. |
| About | Version, battery, network, Tailscale address, restart. |

Pablo is a glowing orb (design A of [docs/pablo-designs.html](docs/pablo-designs.html)). Its colour
and the words under the name show what is going on:

| Colour | Words | Meaning |
|---|---|---|
| Cyan (or your colour) | network name | Ready |
| Pale, pulses with your voice | Listening | Recording |
| Blue, spinning fast | Thinking | The agent is working |
| Amber | Needs you | A question, or something to try again |
| Red | Problem | Something went wrong; the message says what |
| Dim grey-blue | Offline | Cannot reach the Mac |

**Sessions** shows your running Claude Code sessions, and T3 Code chats used in the last day
(Pablo's own chats are left out). Amber is working, red needs you, grey is idle. It only looks:
nothing can be sent from there. Telling "needs you" from "finished" has not been tried against a
session that is really waiting for approval.

After a while without a touch the screen dims and shows the time and battery. Tap to wake it; a
new reply or question wakes it too. The time is kept on the board's clock chip. It shows
`--:--` until you set it in **Settings → Time**, or the Mac does.

**Where it connects:**

| | Home network | Other network |
|---|---|---|
| Tailscale switch **off** | Direct | Cannot reach the Mac |
| Tailscale switch **on** | Direct, falls back to Tailscale | Tailscale |

Your Mac must be awake, with T3 Code open and the bridge running.

## Keeping the Mac awake

A sleeping Mac cannot answer Pablo. `caffeinate` is a small tool built into macOS that stops the
Mac from falling asleep.

```bash
caffeinate -s node t3-pet/bridge/pet-bridge.mjs
```

The command has two parts: `caffeinate -s` asks macOS not to sleep, and the rest is the program it
runs. The request lasts only as long as that program. Stop the bridge (Ctrl+C) and the Mac sleeps
as before. No setting is changed.

| Situation | While the bridge runs |
|---|---|
| Plugged in, screen off | The Mac stays awake and Pablo works. |
| On battery | `-s` does nothing: the Mac sleeps as usual. |
| Laptop lid closed | The Mac normally still sleeps. |
| Screen | Still turns off and locks as usual. |

| Option | Effect |
|---|---|
| `-s` | No sleep, only while plugged in (recommended). |
| `-i` | No idle sleep, on battery too, which drains it. |
| `-d` | Also keeps the screen on. |

To check that it is working, while the bridge runs:

```bash
pmset -g assertions | grep caffeinate
```

To see how soon your Mac sleeps: `pmset -g custom` (`sleep` is in minutes).

## Pablo's voice

Pablo speaks as **George**, a British male voice from
[Kokoro](https://github.com/thewh1teagle/kokoro-onnx), which runs on your Mac: free, offline, and
replies are not sent to a voice company. Install it once (needs `python3.11`, about 620 MB in
`tools/voice`):

```bash
./t3-pet/bridge/install-voice.sh
```

Then start the bridge as usual. George starts with it, prints `Speaking: George.`, and stops with
it. He uses about 700 MB of memory while the bridge runs. On an M1 MacBook Air a 9-second reply
took under 3 seconds to make.

Without George, or if he fails, Pablo uses the Mac's voice Daniel. To use a Mac voice on purpose,
or to switch back:

```bash
node t3-pet/bridge/pet-bridge.mjs voice
```
```bash
node t3-pet/bridge/pet-bridge.mjs voice Samantha
```
```bash
node t3-pet/bridge/pet-bridge.mjs voice George
```

## Safety

- **Pablo reads; you approve the rest.** Writing files, shell commands and T3 Code's own tools
  wait until you approve them in T3 Code on your Mac. The pet can't approve: he only says he
  needs your OK, and brings the answer once you have decided.
  - `setup` makes Pablo's project **Supervised** in T3 Code and lists what must always ask in
    `.claude/settings.json` inside the project folder. Supervised alone is not enough: T3's
    own tools and some shell writes get through.
  - The bridge checks both before every message, and refuses a chat you switched to full access.
  - He reads his project folder and any `--read` folder without asking. T3 Code saves hidden
    git snapshots in a `--read` folder that is a git repository.
  - This covers messages sent from the pet. Chats you start yourself elsewhere are not affected.
- **Other sessions' latest replies reach the pet and Pablo.** While it runs, the bridge writes
  them, shortened and with things that look like keys or passwords hidden, to `sessions.md` in
  Pablo's folder. The hiding is a best effort. If Pablo may browse the web, a malicious page
  could try to get him to send that text out.
- **At home the traffic is plain HTTP.** Someone on your Wi-Fi could read messages and the token.
  Over Tailscale it is encrypted.
- The token is only sent to a local address on networks you marked **Home**.
- The bridge listens on all of the Mac's network interfaces (port 8737) and rejects requests
  without the token.
- The pet becomes a full member of your tailnet and can reach your other devices, unless your
  Tailscale access rules say otherwise. Consider limiting `pablo` to the Mac, port 8737.
- The board stores Wi-Fi passwords and Tailscale keys **unencrypted**.

**If the pet is lost:** remove `pablo` in the Tailscale admin console, delete
`bridge/config.json`, run `setup` again, restart the bridge, and change your Wi-Fi password.

## If something is wrong

| You see | Do this |
|---|---|
| "Your Mac doesn't answer on Tailscale" | Is the bridge running? If your tailnet has access rules, they must allow the pet to reach the Mac on TCP port 8737. |
| "I can't reach your Mac" | Start the bridge. Same Wi-Fi? Guest and hotel networks often block device-to-device traffic. Did you allow `node` in the firewall? |
| "T3 Code is not running" | Open T3 Code. |
| "Download a speech model" | T3 Code → Settings → Voice. |
| "This isn't your home Wi-Fi" | Turn on Tailscale, or hold the network in the Wi-Fi list and press **Make home**. |
| "Not found." or no clock | The bridge is older than the board: stop it and start it again. |
| "Wrong Pablo token" | `setup` made a new token: flash again. |
| "Pablo's project is not added" | Run `setup` again with T3 Code open. |
| "Tailscale isn't connected yet" | Wait, or turn it off and on. Watch the log with `flash.sh`. |
| Chat fails after deleting the thread in T3 | List button → New chat. |
| Mac got a new address (new router) | Run `setup`, then flash again. |
| Your phone's hotspot is not listed | The board only has 2.4 GHz. iPhone: Settings → Personal Hotspot → **Maximize Compatibility**, keep that screen open, then tap the round arrow in the Wi-Fi list. Android: set the hotspot band to 2.4 GHz. |

## How it works

### The bridge (`bridge/pet-bridge.mjs`)
One Node file (Node 18 or newer); only the optional George voice needs more. T3 Code has **no plugin system**, so this is
the "plugin".

- **Chat:** runs `t3 thread start|send <…> - --wait --json`, with the message on stdin.
  The first message of a new chat gets a hint to answer briefly in plain English. **New chat** greets you on the pet
  without asking the model. To give Pablo a character of his own, put a `CLAUDE.md` in his
  project folder: every chat reads it.
- **Voice:** reads the local port from `~/.t3/userdata/server-runtime.json` (so recordings stay
  on the Mac), issues a token with
  `t3 auth session issue` (7 days, revoked on Ctrl+C), then calls
  `GET /api/voice/status` and `POST /api/voice/transcribe`.
  The body is `[uint32 LE: options length | 0x80000000][options JSON][16 kHz mono PCM16]`.
  This is T3 Code's **internal** API (read from version 0.1.17), so an update could break it.
- **Sessions:** every 10 seconds `sessions.mjs` reads `claude agents --json`, the end of each
  session's transcript and `t3 thread list|show`, and writes `sessions.md`.
- **Speech:** George, kept loaded by `bridge/george.py`, or `say` on the Mac
  ([Pablo's voice](#pablos-voice)), at most one minute. A speaker must be connected to the board.
- **Screen text:** replies are stripped of markdown, turned into plain ASCII and cut at 1800
  characters.

API for the pet (every request needs the header `X-Pet-Token`):

| Request | Body | Answer |
|---|---|---|
| `GET /v1/state` | | `{seq, state: idle\|thinking\|waiting\|error, title, you, reply, clock, event}`; `clock` is seconds since midnight, `event.n` counts sessions that stopped working |
| `POST /v1/chat` | `{"text": "…"}` | the state; `409` while still working |
| `GET /v1/threads?offset=0` | | `{threads: [{id, title, age, current}], more}`, 8 at a time |
| `POST /v1/model` | `{"model": "haiku\|sonnet\|opus"}` | the state; used by new chats |
| `POST /v1/thread` | `{"id": "…"}`, `""` for a new chat | the state |
| `POST /v1/voice` | raw 16 kHz mono PCM16, max 30 s | `{text}` |
| `GET /v1/sessions` | | `{sessions: [{id, name, where, source, state}]}`, at most 16 |
| `GET /v1/session?id=…` | | one of them with `summary` |
| `GET /v1/speech` (`?session=…` for a summary) | | the latest reply as raw 16 kHz mono PCM16; `404` if there is none |

`bridge/config.json` (created for you): `port`, `project`, `threadId`, `provider`, `model`,
`token`. Environment variables for testing: `T3_BIN`, `T3CODE_HOME`, `PET_CONFIG`, `PET_HEADER`,
`PET_VOICE_DIR`, `SAY_BIN`.

### The firmware (`firmware/`)

| File | What it does |
|---|---|
| `main/main.c` | Starts storage, screen, audio and network. |
| `main/orb.c` | Draws the orb, without LVGL. |
| `main/ui.c` | Every screen, swipes, the BOOT button and the resting screen. |
| `main/icons.c` | The line icons, drawn from the same paths as the design. |
| `main/net.c` | Wi-Fi, the Tailscale switch, a small HTTP client, polling (1 s while thinking, else 4 s). |
| `main/audio.c` | Recording (tap or hold), stopping when quiet, chimes and speech. |
| `main/app.h` | How those three talk to each other. |
| `main/pet_config.h` | Written by `setup`. Secret; not to be shared. |
| `sdkconfig.defaults` | Board, screen, network and Tailscale settings. |
| `components/` | Copied board code and MicroLink (see below). |

One network task does all the slow work; screen callbacks only queue commands for it.
The settings and saved networks are kept in the board's flash (NVS).

**Tailscale** is [MicroLink](https://github.com/CamM2325/microlink) 2.3.0, an unofficial,
reverse-engineered client, not made by Tailscale. No auth key is built in: you sign in with the
QR code. With the switch off it is stopped completely.

### Folder layout
```
ai/esp32/
  env.sh            loads the build tools (source it before using idf.py)
  tools/            ESP-IDF, compiler, caches (4.8 GB), George (voice/)
  vendor/           Waveshare examples and MicroLink, as downloaded (414 MB)
  pet-home/         created by setup: the pet's default T3 project
  t3-pet/
    README.md  flash.sh
    bridge/         the Mac program
    firmware/       the board program
    sim/            screen simulator for the Mac
    docs/           designs and screenshots
```

## Developing

Load the tools in a terminal, then use `idf.py` as usual:
```bash
source ./env.sh
```
```bash
cd t3-pet/firmware && idf.py build
```
A build needs `main/pet_config.h`, so run `setup` first. After changing `sdkconfig.defaults`,
delete `sdkconfig` so it is applied.

**Screen simulator** (no board needed): taps and swipes through the real screen code, checks what
each touch asks for, and writes pictures to `sim/out/sheet.png`.
```bash
./t3-pet/sim/run.sh
```
Some taps in `sim/sim.c` use fixed screen positions: update them when you move buttons.

**Test the bridge without touching your real chats:** start a second T3 Code server with its own
data folder, then point the bridge at it with separate config files.
```bash
T3CODE_HOME=/tmp/t3test t3 serve --port 4999 --host 127.0.0.1
```
In another terminal:
```bash
export T3CODE_HOME=/tmp/t3test PET_CONFIG=/tmp/pet-test.json PET_HEADER=/tmp/pet-test.h
node t3-pet/bridge/pet-bridge.mjs setup --project /tmp/petproj --model claude-haiku-4-5
node t3-pet/bridge/pet-bridge.mjs
```
Messages sent this way still use your Claude account.

### Versions
| | |
|---|---|
| T3 Code | 0.1.17 (installed) |
| ESP-IDF | 5.5.4, with Homebrew `python3.11` (linked in `tools/shims`) |
| LVGL | 9.5.0 (pinned in `main/idf_component.yml`) |
| esp_lvgl_adapter / st77916 / cst816s / codec_dev | 0.3.2 / 2.0.2 / 1.1.2 / 1.5.11 |
| Waveshare repo | commit `5a98b8d` |
| MicroLink | commit `ebfd26a` (2.3.0) |

### Board pins used (from Waveshare's code)
LCD (ST77916, QSPI): CS 21, CLK 40, D0–D3 46/45/42/41, reset 3, backlight 5.
Touch (CST816S): I2C SDA 11, SCL 10, reset 1, interrupt 4.
Audio: MCLK 2, BCLK 48, LRCK 38, out 47, in 39, amplifier 9. BOOT button 0.
16 MB flash, 8 MB octal PSRAM.

## What we did and why

The request: chat with the T3 Code agent from a pet on the board over local Wi-Fi, keep it simple,
and add Tailscale behind an on/off switch without changing how local Wi-Fi works.

1. **Looked for a T3 Code plugin system.** There is none (only unmerged proposals), so we built the
   bridge around the `t3` command.
2. **Chose "also voice"** on top of typing. Instead of downloading a separate speech program, we
   found that T3 Code transcribes audio itself and use that.
3. **Kept all downloads inside `ai/esp32`**, as asked.
4. **Built the bridge** and tested it. Found that a new T3 project has no default model, so
   `setup` picks one.
5. **Wrote the firmware** on Waveshare's board code, with MicroLink for Tailscale.
6. **Fixed a build error:** the touch driver's settings macro did not compile in C++, so
   `components/esp32_s3_touch_lcd_1_85B/esp32_s3_touch_lcd_1_85B.cpp` now sets the fields one by
   one. This is the only change to other people's code.
7. **Checked the screens in a simulator** and fixed a title cut off by the round edge. On review,
   added a way to retype a changed Wi-Fi password and a clearer message when away from home.

8. **Renamed the pet Pablo** and gave it a Jarvis-style look. Four mock-ups were drawn and the
   particle orb was chosen; `main/orb.c` draws it, with fewer particles if the board is slow.

Copied code: Waveshare's board support (Apache-2.0) and MicroLink (MIT and BSD-3-Clause).

## Left to do

If quiet stop ever cuts you off, or does not stop, tune it in `main/audio.c`. The board's log
shows `recorded … room …, loudest …` for each recording.

Known limits and ideas:
- The screen shows plain ASCII only: no Russian (Cyrillic) or emoji. It needs an extra font, plus a
  multilingual speech model in T3 for Russian speech.
- One Tailscale relay region is built in: Hong Kong (`CONFIG_ML_DERP_REGION=20`), your Mac's
  region when this was built (`tailscale netcheck` shows it). MicroLink also has open reports about
  peers in different regions and missing WireGuard fixes.
- The bridge does not start by itself when the Mac restarts.
- The chat list stops at 64 chats.
- The `voice` field in `/v1/state` is unused.

**Continuing with an AI assistant:** tell it to read
`t3-pet/README.md`, keep new downloads inside this folder, ask before
downloading, and start from "Left to do".

## Remove everything
Delete the `ai/esp32` folder (tools, downloads and this project). Then remove the `pet-home`
project in T3 Code and the `pablo` device in Tailscale.

### Get the factory demo back
```bash
source ./env.sh && python -m esptool --chip esp32s3 write_flash 0x0 vendor/waveshare/firmware/ESP32-S3-Touch-LCD-1.85B_FactoryOnly_20261109.bin
```
