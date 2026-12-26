# Pablo's voice: Kokoro's "George" (British male), kept loaded so replies start quickly.
#
# The bridge runs this. One request per line on stdin, {"text": ..., "out": ...}; one answer per
# line on stdout: "ready" once loaded, then "ok" or "error: ..." for each request. The sound is
# written to "out" as raw 16 kHz mono PCM16. It ends when stdin closes, so it never outlives the
# bridge.
import json
import os
import re
import signal
import sys

signal.signal(signal.SIGINT, signal.SIG_IGN)  # Ctrl+C: the bridge closes us itself
answers = os.fdopen(os.dup(1), "w", buffering=1)
os.dup2(2, 1)  # whatever the libraries print must not mix with the answers

import numpy as np
from kokoro_onnx import Kokoro

VOICE, LANG = "bm_george", "en-gb"
RATE = 24000  # what Kokoro makes; the board plays 16000
MAX_SECONDS = 60

# Low-pass filter for 24 kHz -> 16 kHz: go up to 48 kHz, filter, keep every third sample.
n = np.arange(-96, 97)
LOWPASS = np.sinc(2 * 7600 / 48000 * n) * np.hamming(len(n))
LOWPASS *= 2 / LOWPASS.sum()


def to_16k(samples):
    up = np.zeros(len(samples) * 2, dtype=np.float32)
    up[::2] = samples
    return np.convolve(up, LOWPASS, mode="same")[::3]


def speak(kokoro, text):
    parts, length = [], 0
    pause = np.zeros(RATE // 5, dtype=np.float32)
    # One sentence at a time, so a long reply stops being made once the minute is full.
    for sentence in re.split(r"(?<=[.!?])\s+", text.strip()):
        if not re.search(r"[A-Za-z0-9]", sentence):
            continue
        samples, rate = kokoro.create(sentence, voice=VOICE, lang=LANG)
        assert rate == RATE
        parts += [samples, pause]
        length += len(samples) + len(pause)
        if length >= MAX_SECONDS * RATE:
            break
    if not parts:
        return b""
    sound = to_16k(np.concatenate(parts)[: MAX_SECONDS * RATE])
    return (np.clip(sound, -1, 1) * 32767).astype("<i2").tobytes()


def main(folder):
    kokoro = Kokoro(os.path.join(folder, "kokoro-v1.0.onnx"), os.path.join(folder, "voices-v1.0.bin"))
    speak(kokoro, "Ready.")  # the first sentence is slow, so get it over with
    answers.write("ready\n")
    for line in sys.stdin:
        try:
            request = json.loads(line)
            sound = speak(kokoro, request["text"])
            with open(request["out"], "wb") as file:
                file.write(sound)
            answers.write("ok\n")
        except Exception as error:  # report it and stay alive for the next one
            answers.write("error: " + " ".join(str(error).split())[:200] + "\n")


main(sys.argv[1])
