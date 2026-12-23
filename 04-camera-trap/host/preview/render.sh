#!/bin/sh
# Renders the LCD layout on a PC: ./host/preview/render.sh  ->  docs/ui_trigger.png
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
FW=$ROOT/firmware
OUT=$ROOT/host/build
mkdir -p "$OUT" "$ROOT/docs"
${CC:-cc} -std=c99 -O2 -Wall -I"$FW/main" -I"$ROOT/../common/p4eye_board" -I"$FW/components/motion_core" \
  "$ROOT/host/preview/ui_preview.c" "$FW/main/ui.c" "$ROOT/../common/p4eye_board/gfx.c" "$FW/components/motion_core/motion_core.c" -lm -o "$OUT/ui_preview"
"$OUT/ui_preview" "$OUT/ui_trigger.ppm"
python3 -c "
from PIL import Image
Image.open('$OUT/ui_trigger.ppm').resize((480, 480), Image.NEAREST).save('$ROOT/docs/ui_trigger.png')
print('wrote docs/ui_trigger.png')
"
