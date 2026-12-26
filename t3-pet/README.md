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

## Status (26 December 2026)

| Part | State |
|---|---|
| Board | Flashed and running: screen, touch and Wi-Fi work. |
| Chat from the board | Works with the desktop T3 Code app. |
| Voice messages and spoken replies | Work. |
| BOOT button | Works. |
| Tailscale | Not tested. |

**Next step:** test Tailscale.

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
It does four things:
- creates the pet's secret token in `bridge/config.json`,
- writes `firmware/main/pet_config.h` (token, port, your Mac's local name, local IP, Tailscale IP),
- creates `ai/esp32/pet-home` and adds it to T3 Code as a project,
- picks the model for new pet chats (`claudeAgent` and the model T3 marks as default).

Options:

| Option | Meaning |
|---|---|
| `--project /path/to/folder` | Let the pet work in your own project instead of `pet-home`. |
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
On the pet: **gear → Wi-Fi → your network → password → ✓**. The first network you add is marked
**Home**. Up to 5 networks are remembered.

### 6. Say hello
Hold **Talk**, speak, let go, check the text, press **Send**.

### 7. Turn on Tailscale (away from home)
1. On the pet: **gear → Tailscale** switch on. A QR code appears.
2. Scan it with your phone and sign in to the **same Tailscale account as your Mac**.
3. In the Tailscale admin console: **pablo → Disable key expiry**, so it does not sign out later.
4. Test: turn on your phone's hotspot, join the pet to it (gear → Wi-Fi), send a message.

If you close the QR code too early, switch Tailscale off and on again.

## Using the pet

| You want to | Do this |
|---|---|
| Talk | Hold the microphone on screen, or the **BOOT** button. Up to 20 seconds. Then **Send** or **Cancel**. |
| Go back | Tap **BOOT**. |
| Turn spoken replies on or off | Speaker button at the top right. Turning it on reads the latest reply. |
| Stop him speaking | Tap the orb, or press BOOT. |
| Switch off or on | Hold **PWR** 2 seconds (built into the board; software cannot use this button). |
| Type or use a quick phrase | Keyboard button. |
| Answer the agent's question | Just talk or type: your message is sent as the answer. |
| Switch or start a chat | gear → **Chats** (shows up to 8 chats of the pet's project). |
| Mark a network as Home | gear → Wi-Fi → **hold** a saved network. |
| Retype a changed password | Tap the network; when joining fails, tap it again. |

Pablo is a glowing orb (design A of [docs/pablo-designs.html](docs/pablo-designs.html)). Its colour
and the word under its name show what is going on:

| Colour | Word | Meaning |
|---|---|---|
| Cyan | network name | Ready |
| Pale teal, pulses with your voice | LISTENING | Recording |
| Blue, spinning fast | THINKING | The agent is working |
| Amber | NEEDS YOU | A question or your recording to confirm |
| Red | FAULT | Something went wrong; the message says what |
| Dim grey-blue | OFFLINE | Cannot reach the Mac |

With a message on screen the orb shrinks to the top. **Tap the orb** to put the message away or
bring it back. It is put away by itself after 45 seconds when nothing is waiting for you.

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

- **The pet's agent can act on your Mac.** New chats use T3 Code's default **Full access** mode.
  To approve actions first, switch the "Pablo chat" thread to a supervised mode in T3 Code.
  Approvals are then given in T3 Code, not on the pet.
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
| "I can't reach your Mac" | Start the bridge. Same Wi-Fi? Guest and hotel networks often block device-to-device traffic. Did you allow `node` in the firewall? |
| "T3 Code is not running" | Open T3 Code. |
| "Download a speech model" | T3 Code → Settings → Voice. |
| "This isn't your home Wi-Fi" | Turn on Tailscale, or hold the network in the Wi-Fi list to mark it Home. |
| "Wrong Pablo token" | `setup` made a new token: flash again. |
| "Pablo's project is not added" | Run `setup` again with T3 Code open. |
| "Tailscale isn't connected yet" | Wait, or switch it off and on. Watch the log with `flash.sh`. |
| Chat fails after deleting the thread in T3 | gear → Chats → New chat. |
| Mac got a new address (new router) | Run `setup`, then flash again. |

## How it works

### The bridge (`bridge/pet-bridge.mjs`)
One Node file (Node 18 or newer); only the optional George voice needs more. T3 Code has **no plugin system**, so this is
the "plugin".

- **Chat:** runs `t3 thread start|send <…> - --wait --json`, with the message on stdin.
  The first message of a new chat gets a hint to answer briefly in plain English.
- **Voice:** reads the local port from `~/.t3/userdata/server-runtime.json` (so recordings stay
  on the Mac), issues a token with
  `t3 auth session issue` (7 days, revoked on Ctrl+C), then calls
  `GET /api/voice/status` and `POST /api/voice/transcribe`.
  The body is `[uint32 LE: options length | 0x80000000][options JSON][16 kHz mono PCM16]`.
  This is T3 Code's **internal** API (read from version 0.1.17), so an update could break it.
- **Speech:** George, kept loaded by `bridge/george.py`, or `say` on the Mac
  ([Pablo's voice](#pablos-voice)), at most one minute. A speaker must be connected to the board.
- **Screen text:** replies are stripped of markdown, turned into plain ASCII and cut at 1800
  characters.

API for the pet (every request needs the header `X-Pet-Token`):

| Request | Body | Answer |
|---|---|---|
| `GET /v1/state` | | `{seq, state: idle\|thinking\|waiting\|error, title, you, reply}` |
| `POST /v1/chat` | `{"text": "…"}` | the state; `409` while still working |
| `GET /v1/threads` | | `{threads: [{id, title, current}]}` |
| `POST /v1/thread` | `{"id": "…"}`, `""` for a new chat | the state |
| `POST /v1/voice` | raw 16 kHz mono PCM16, max 30 s | `{text}` |
| `GET /v1/speech` | | the latest reply as raw 16 kHz mono PCM16; `404` if there is none |

`bridge/config.json` (created for you): `port`, `project`, `threadId`, `provider`, `model`,
`token`. Environment variables for testing: `T3_BIN`, `T3CODE_HOME`, `PET_CONFIG`, `PET_HEADER`,
`PET_VOICE_DIR`, `SAY_BIN`.

### The firmware (`firmware/`)

| File | What it does |
|---|---|
| `main/main.c` | Starts storage, screen, audio and network. |
| `main/orb.c` | Draws the orb, without LVGL. |
| `main/ui.c` | Pablo, chat text, keyboard, settings, Wi-Fi, chats, QR code. |
| `main/net.c` | Wi-Fi, the Tailscale switch, a small HTTP client, polling (1 s while thinking, else 4 s). |
| `main/audio.c` | Push-to-talk recording and speech playback. |
| `main/app.h` | How those three talk to each other. |
| `main/pet_config.h` | Written by `setup`. Secret; not to be shared. |
| `sdkconfig.defaults` | Board, screen, network and Tailscale settings. |
| `components/` | Copied board code and MicroLink (see below). |

One network task does all the slow work; screen callbacks only queue commands for it.
The settings (saved networks, Tailscale on/off) are kept in the board's flash (NVS).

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
    docs/           screenshot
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

**Screen simulator** (no board needed, writes `sim/out/sheet.png`, takes a minute or two):
```bash
./t3-pet/sim/run.sh
```
The taps in `sim/sim.c` use fixed screen positions: update them when you move buttons.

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

**Next design:** [docs/pablo-os.html](docs/pablo-os.html) is the plan for "PabloOS": hardware,
BOOT and PWR buttons, gestures, all screens, settings, spoken replies and build order. It is not
built yet; read it before changing the screen or buttons.

First, on the real board:
- [ ] Run `setup`, start the bridge with the desktop T3 app open, flash.
- [ ] Check screen, touch, and that the keyboard is usable at this size.
- [ ] Check that the orb moves smoothly. The log shows `orb: … ms per frame, … particles`.
- [ ] Record and transcribe real speech. Check the microphone level (gain is set in `bsp_extra`).
- [ ] Sign in to Tailscale, test from a phone hotspot, switch off and on several times.
- [ ] Check that home Wi-Fi works the same with the switch on and off.

Known limits and ideas:
- The screen shows plain ASCII only: no Russian (Cyrillic) or emoji. It needs an extra font, plus a
  multilingual speech model in T3 for Russian speech.
- One Tailscale relay region is built in: Hong Kong (`CONFIG_ML_DERP_REGION=20`), your Mac's
  region when this was built (`tailscale netcheck` shows it). MicroLink also has open reports about
  peers in different regions and missing WireGuard fixes.
- The bridge does not start by itself when the Mac restarts.
- No sound or notification when a reply arrives, and no battery indicator.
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
