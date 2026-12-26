# Keeps every build tool, cache and download inside this folder.
# Delete the whole "esp32" folder to remove all of it.
# Use with:  source ./env.sh
export PET_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]:-$0}")" && pwd)"
export IDF_PATH="$PET_ROOT/tools/esp-idf"
export IDF_TOOLS_PATH="$PET_ROOT/tools/espressif"
export IDF_COMPONENT_CACHE_PATH="$PET_ROOT/tools/component-cache"
export PIP_CACHE_DIR="$PET_ROOT/tools/pip-cache"
export IDF_CCACHE_ENABLE=0
# ESP-IDF 5.5 needs a Python older than the newest one installed on this Mac.
export PATH="$PET_ROOT/tools/shims:$PATH"
if [ -f "$IDF_PATH/export.sh" ] && [ -d "$IDF_TOOLS_PATH/python_env" ]; then
  . "$IDF_PATH/export.sh" >/dev/null
fi
