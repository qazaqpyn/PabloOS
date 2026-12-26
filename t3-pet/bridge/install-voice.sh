#!/bin/bash
# Installs George (Kokoro text-to-speech) into ai/esp32/tools/voice: about 620 MB.
# Needs python3.11. Delete that folder to remove it.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
DIR="$HERE/../../tools/voice"
FROM=https://github.com/thewh1teagle/kokoro-onnx/releases/download/model-files-v1.0

mkdir -p "$DIR"
cd "$DIR"
python3.11 -m venv venv
venv/bin/pip install --no-cache-dir --disable-pip-version-check -q -r "$HERE/voice-requirements.txt"
for file in kokoro-v1.0.onnx voices-v1.0.bin; do
  [ -f "$file" ] || { curl -fL --progress-bar -o "$file.part" "$FROM/$file" && mv "$file.part" "$file"; }
done
# The same files this was tested with.
shasum -a 256 -c <<'SUMS'
7d5df8ecf7d4b1878015a32686053fd0eebe2bc377234608764cc0ef3636a6c5  kokoro-v1.0.onnx
bca610b8308e8d99f32e6fe4197e7ec01679264efed0cac9140fe9c29f1fbf7d  voices-v1.0.bin
SUMS
echo "George is installed. Start the bridge."
