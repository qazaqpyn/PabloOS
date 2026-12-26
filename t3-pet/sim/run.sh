#!/bin/bash
# Draws the real screen code (firmware/main/ui.c) on the Mac and taps through it.
# No board needed. Output: sim/out/sheet.png. Build the firmware once first (it downloads LVGL).
set -e
SIM="$(cd "$(dirname "$0")" && pwd)"
export L="$SIM/../firmware/managed_components/lvgl__lvgl"
F="$SIM/../firmware/main"
[ -d "$L" ] || { echo "LVGL is missing: build the firmware once (../flash.sh or idf.py build)."; exit 1; }
export CF="-O1 -g -DLV_CONF_INCLUDE_SIMPLE -I$SIM -I$SIM/stub -I$L -I$F -w"
mkdir -p "$SIM/out/obj"
cd "$SIM/out"
# Paths with spaces would break $CF; the project path has none.
find "$L/src" -name '*.c' -print0 | xargs -0 -P 8 -n 8 sh -c \
  'for f in "$@"; do clang $CF -c "$f" -o "obj/$(md5 -q -s "$f").o" || exit 255; done' sh
clang $CF -c "$F/ui.c" -o obj/ui_app.o
clang $CF -c "$F/orb.c" -o obj/orb_app.o
clang $CF -c "$F/icons.c" -o obj/icons_app.o
clang $CF -c "$SIM/sim.c" -o obj/sim.o
clang -g obj/*.o -o sim
./sim || status=$?
python3 -I "$SIM/topng.py"
echo "Wrote $SIM/out/sheet.png"
exit ${status:-0}
