# PabloOS

Pablo is a voice and text companion for a [T3 Code](https://github.com/pingdotgg/t3code) agent,
running on a Waveshare **ESP32-S3-Touch-LCD-1.85B** (round 360×360 touch screen). He talks to a
small bridge program on your Mac over home Wi-Fi, or over Tailscale when you are away.

![Pablo's screens, drawn by the simulator](t3-pet/docs/screens.png)

> **Version 0.4.0, PabloOS 2.** The redesigned screens pass the simulator and start up on the real
> board; the new touch controls and sounds have not all been tried by hand yet. See
> [CHANGELOG.md](CHANGELOG.md).

## Where to look

| File | What is in it |
|---|---|
| [t3-pet/README.md](t3-pet/README.md) | Set up, daily use, safety, troubleshooting, how it works |
| [t3-pet/docs/pablo-os-2.html](t3-pet/docs/pablo-os-2.html) | The current design; open in a browser and click through it |
| [t3-pet/docs/pablo-os.html](t3-pet/docs/pablo-os.html) | The first PabloOS design |
| [t3-pet/docs/pablo-designs.html](t3-pet/docs/pablo-designs.html) | The four looks we chose from |
| [CHANGELOG.md](CHANGELOG.md) | What each version contains |

```
env.sh              loads the build tools
t3-pet/bridge/      the program on the Mac
t3-pet/firmware/    the program on the board
t3-pet/sim/         screen simulator
t3-pet/docs/        designs and screenshots
```

Not in the repository: `tools/` (ESP-IDF and compiler), `vendor/` (Waveshare and MicroLink as
downloaded), `pet-home/`, and the files `setup` writes with your secret token.

## Build tools on a fresh clone

For another computer or a new clone. These steps have **not** been tried from scratch.
You need Python 3.11 and about 5 GB.

```bash
git clone -b v5.5.4 --depth 1 --recursive --shallow-submodules https://github.com/espressif/esp-idf.git tools/esp-idf
```
```bash
mkdir -p tools/shims && ln -s "$(which python3.11)" tools/shims/python3 && ln -s "$(which python3.11)" tools/shims/python
```
```bash
source ./env.sh && tools/esp-idf/install.sh esp32s3
```

Then follow [the setup steps](t3-pet/README.md#set-it-up).

## Versions

Each release is a git tag (`v0.1.0`, `v0.2.0`, …), and the firmware carries the tag as its version.

**Release a new one:** add a section to `CHANGELOG.md`, commit, then
```bash
git tag -a v0.2.0 -m "PabloOS 0.2.0"
```
```bash
git push --follow-tags
```

**Go back to an older one** (commit or stash your changes first):
```bash
git switch --detach v0.1.0
```
```bash
./t3-pet/flash.sh
```
Return to the newest code with `git switch main`. Your token files are not in git, so switching
versions does not touch them.

## Third-party code

`t3-pet/firmware/components/` contains copies of Waveshare's board support (Apache-2.0) and
[MicroLink](https://github.com/CamM2325/microlink) (MIT and BSD-3-Clause), each with its licence.
One line of the board support was changed so that it compiles. PabloOS's own code has no licence
chosen yet.
