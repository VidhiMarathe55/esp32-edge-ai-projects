#!/bin/sh
# Renders the LCD layout on a PC: ./host/preview/render.sh  ->  docs/ui_idle.png, docs/ui_alarm.png
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
FW=$ROOT/firmware
OUT=$ROOT/host/build
mkdir -p "$OUT" "$ROOT/docs"
${CC:-cc} -std=c99 -O2 -Wall -I"$FW/main" -I"$ROOT/../common/p4eye_board" -I"$FW/components/sentinel_dsp" \
  "$ROOT/host/preview/ui_preview.c" "$FW/main/ui.c" "$ROOT/../common/p4eye_board/gfx.c" -lm -o "$OUT/ui_preview"
"$OUT/ui_preview" "$OUT"
python3 -c "
from PIL import Image
for n in ('idle', 'alarm'):
    Image.open('$OUT/ui_' + n + '.ppm').resize((480, 480), Image.NEAREST).save('$ROOT/docs/ui_' + n + '.png')
print('wrote docs/ui_idle.png docs/ui_alarm.png')
"
