#!/bin/sh
# Renders the LCD layout on a PC: ./host/preview/render.sh  ->  docs/ui_*.png
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
FW=$ROOT/firmware
OUT=$ROOT/host/build
mkdir -p "$OUT" "$ROOT/docs"
${CC:-cc} -std=c99 -O2 -Wall -I"$FW/main" -I"$ROOT/../common/p4eye_board" -I"$FW/components/noise_core" \
  "$ROOT/host/preview/ui_preview.c" "$FW/main/ui.c" "$ROOT/../common/p4eye_board/gfx.c" \
  "$FW/components/noise_core/noise_core.c" -lm -o "$OUT/ui_preview"
"$OUT/ui_preview" "$OUT/ui_loud.ppm" 61 1
"$OUT/ui_preview" "$OUT/ui_quiet.ppm" 38 0
python3 -c "
from PIL import Image
for n in ('loud', 'quiet'):
    Image.open('$OUT/ui_' + n + '.ppm').resize((480, 480), Image.NEAREST).save('$ROOT/docs/ui_' + n + '.png')
print('wrote docs/ui_loud.png docs/ui_quiet.png')
"
