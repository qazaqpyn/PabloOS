# Plan: a more human voice for Pablo

Status (26 December 2026): **George (Kokoro) is built and runs with the bridge**, see
[Pablo's voice](../README.md#pablos-voice). Below is how it was chosen; steps 5 and 6 are still open.

## Options

Sound quality below is by reputation: listen before choosing.

| Option | Sound | Cost | Reply text leaves the Mac | Needs |
|---|---|---|---|---|
| Apple "Premium" voices | Better than the basic ones | Free | No | A download in System Settings. Works today. |
| [Kokoro](https://huggingface.co/spaces/hexgrad/Kokoro-TTS) on the Mac | Much more human | Free | No | About 350 MB of model files plus Python packages |
| [ElevenLabs](https://elevenlabs.io) | Probably the most human | Small free plan, then paid | Yes | Account and API key |
| [Google Chirp 3 HD](https://cloud.google.com/text-to-speech/docs/chirp3-hd) | Very human | Free up to 1M characters a month | Yes | Google Cloud account with billing |

Replies can quote your code and files, which matters for the two online services. Prices are from
third-party comparisons and can change.

**Recommended: Kokoro.** Free, offline, no account or key, and the reply text stays on the Mac.

## Steps

1. **Quick try (no code).** System Settings > Accessibility > Spoken Content > System voice >
   Manage Voices: download a Premium voice, then `pet-bridge.mjs voice "<its name>"`.
2. **Samples.** Install Kokoro into `tools/voice` (inside this folder, Python 3.11) and save the
   same sentence in several voices as sound files. Pick by ear. Stop here if none is good enough.
3. **Keep it loaded.** A small helper process, started and stopped by the bridge, so the model is
   not reloaded for every reply. It also turns the 24 kHz sound into the 16 kHz the board plays.
4. **Choosing.** `voice` lists Kokoro and Mac voices together. If Kokoro fails or is not
   installed, fall back to `say`, so the bridge still needs nothing extra by default.
5. **Check the wait** from reply to first sound. If long replies lag, send one sentence at a time
   (bridge and firmware change).
6. **Speaker.** If it sounds thin on the board, try 24 kHz playback in the firmware. The small
   speaker limits how rich any voice can sound.

## Measured on an M1 MacBook Air (macOS 13)

Loading takes about 4 seconds at bridge start. A 9-second reply took 2.7 seconds to make. Memory:
about 700 MB. Pablo's screen and replies are English only for now.
