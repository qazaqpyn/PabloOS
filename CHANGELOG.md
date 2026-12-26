# Changelog

## 0.5.0 (27 December 2026)

**Restart the bridge and flash the board** after updating.

- **Chats → Sessions** lists the other sessions on your Mac, Claude Code and T3 Code, with what
  each is doing. Tap one to hear its latest reply. It only looks: nothing can be sent.
- A chime and a notice when a session stops working. **Settings → Alerts** turns it off.
- Ask Pablo "what's running?" and he answers from the same list.
- Session names in Russian are spelled in Latin letters.

## 0.4.3 (26 December 2026)

- **Settings → Battery** shows the level and whether it is charging. While it charges, the first
  screen shows a bolt and the level, and the resting screen says "Charging".
- The Wi-Fi list says how to make a phone hotspot show up, and draws names with curly quotes.
- **New chat** greets you: "Pablo here. What do you need?"
- The offline message keeps up with what is wrong: it no longer says Tailscale is still
  connecting once it has connected.

## 0.4.2 (26 December 2026)

- A tap of BOOT on the first screen turns the screen off; another tap turns it back on.
- Pablo no longer has full access. He reads; writing, shell commands and T3 Code's tools wait
  for your OK in T3 Code, and he brings the answer once you decide. Run `setup` again.
- `setup --read <folder>` adds a folder he may read, such as your notes.

## 0.4.1 (26 December 2026)

- The resting screen keeps the time on the board's clock chip, so it shows without the Mac.
- **Settings → Time** sets that clock by hand. The Mac can keep it right for you, or not.

## 0.4.0 (26 December 2026), PabloOS 2

The whole screen was redesigned (`t3-pet/docs/pablo-os-2.html`). **Restart the bridge** after
updating, or the new chat list, clock and Brain setting do not work.

- Tap Pablo to talk, tap again when done. It also stops by itself when you go quiet.
- One button style: small blue rings with large touch areas. No microphone button.
- Back: swipe right, the bottom of the screen, or a tap of BOOT. BOOT hold is now half a second.
- Swipe down for quick controls, swipe up for quick replies and the keyboard.
- "Needs you" has Yes and No buttons; a reply has Again and Answer.
- Chats scroll and load older ones as you go. Wi-Fi scans again from the top, and a saved network
  can be forgotten.
- New settings: volume, replies (voice, text or both), microphone, check words, quiet stop,
  sounds, brightness, rest screen, colour, model for new chats, about.
- A resting screen with clock and battery.

## 0.3.0 (26 December 2026)

- Pablo speaks as George, a more human voice (Kokoro) that runs on the Mac and starts and stops
  with the bridge. Install with `t3-pet/bridge/install-voice.sh`.
- Recordings go straight to T3 Code on the Mac, not through T3's internet relay.

## 0.2.0 (26 December 2026)

- Spoken replies through the speaker, with an on/off button on the screen.
- BOOT button: tap to go back, hold to talk.
- Choose Pablo's voice with `pet-bridge.mjs voice`.
- New chats use Claude Haiku 5.5.
- First run on the real board: screen, touch, Wi-Fi, voice chat, spoken replies and the BOOT
  button work. Tailscale is not tested yet.

## 0.1.0 (26 December 2026), first version

**Built**
- Pablo's screen: the particle orb, with a colour and word for each mood.
- Chat with the T3 Code agent by holding the on-screen microphone, typing or quick phrases.
- Chat list, Wi-Fi setup, Tailscale on/off switch with QR sign-in.
- Mac bridge: chat through the `t3` command, speech-to-text through T3 Code.

**Designed, not built** (`t3-pet/docs/pablo-os.html`)
- BOOT button (tap back, hold talk), gestures, settings around Pablo, spoken replies,
  microphone mute, volume, brightness, rest screen, battery.

**Not tested**
- Anything on the real board, including the microphones, Wi-Fi and Tailscale.
- Speech-to-text with a real speech model, and the bridge with the desktop T3 Code app.
