# ESP32-P4X-EYE board bring-up

A self-test firmware for the **Espressif ESP32-P4X-EYE** vision board. It checks every board part one by one,
shows progress on the LCD, and prints a machine-readable report you can parse on a PC.

**Why:** before building a real product on a new board (my edge-AI projects use this one), I want to know that
each part works and how fast it is, so later bugs aren't blamed on the wrong thing.
The board layer is written against plain ESP-IDF drivers (no board support package), so every pin and
peripheral setting is visible in one place.

## What it checks

| Check | Board part | How | Result |
|---|---|---|---|
| `chip`, `psram` | ESP32-P4 (rev v3.x), 32 MB PSRAM, 16 MB flash | chip info, PSRAM size and free heap | PASS if PSRAM ≥ 8 MB |
| `lcd` | 1.54" 240×240 ST7789 (SPI2) | draws R G B W K colour bars, measures full-frame time | INFO (look at the bars) |
| `backlight` | LCD backlight, LEDC PWM on GPIO20 | fades down and up | INFO |
| `fill_light` | white fill light on GPIO23 (BSP `LED_1`) | 20 kHz PWM fade, twice | INFO |
| `mic` | PDM digital mic (CLK GPIO22, DATA GPIO21) | 1 s at 16 kHz: RMS level in dBFS, range, clipping | PASS if the signal is alive |
| `sd_mount`, `sd_rw` | microSD, SDMMC slot 0, 4-bit, on-chip LDO ch. 4 | mounts FAT, writes and verifies 1 MiB, measures MB/s | PASS / FAIL |
| `battery` | Li-ion battery via 1:2 divider, ADC2 ch. 2 | calibrated voltage | INFO |
| `i2c_bus`, `accel` | shared I²C (SCL 13, SDA 14), QMA6100P accelerometer | scans the bus, reads the chip-id register | PASS / FAIL |
| `buttons` | 4 buttons (GPIO 35, 4, 5, 3) | asks you to press each within 10 s | PASS / FAIL |
| `knob_turn`, `knob_press` | rotary encoder (GPIO 48/47, press GPIO2) | hardware pulse counter (PCNT), 3 detents each way | PASS / FAIL |
| `camera`, `wifi_c6` | OV2710 camera, ESP32-C6 | skipped here, exercised in [04-camera-trap](../04-camera-trap) | SKIP |

Each result is printed as one line:

```
SELFTEST,<name>,<PASS|FAIL|SKIP|INFO>,<value>,<detail>
SELFTEST_SUMMARY,pass=<n>,fail=<n>,skip=<n>,info=<n>
```

## Build and flash

Needs **ESP-IDF v5.5** ([install guide](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32p4/get-started/)).

```bash
cd firmware
idf.py set-target esp32p4
idf.py build
idf.py -p /dev/ttyACM0 flash monitor | tee ../bringup.log    # use the board's USB debug port
```

`sdkconfig.defaults` selects chip revision v3.x (`CONFIG_ESP32P4_SELECTS_REV_LESS_V3=n`), 16 MB flash and PSRAM.

## Read the report on a PC

```bash
pip install -r host/requirements.txt
python host/parse_report.py bringup.log          # table
python host/parse_report.py bringup.log --json   # JSON, exit code 1 if anything failed
```

## Tests

`host/tests/test_report.py` compiles the firmware's report formatter (`firmware/main/report.c`) with the PC's C compiler,
runs it, and checks that the Python parser reads it back exactly, including escaping of commas and newlines.

```bash
python -m pytest host/tests
```

## Layout

```
firmware/
  main/                     main.c (the checks), report.c/.h (result table and line format)
host/
  parse_report.py           serial-log parser
  tests/                    host build of report.c + pytest
```

## Status

- Firmware builds cleanly with ESP-IDF v5.5.7 for `esp32p4`.
- Host tests pass.
- Hardware run: **not done yet**. I'll add the real report and photos once it runs on my board.
- Pins come from Espressif's ESP32-P4-EYE BSP. If your board revision differs, change `common/p4eye_board/board_pins.h`.

The board drivers live in [`../common/p4eye_board`](../common/p4eye_board) (`board_pins.h`, ST7789 LCD + backlight,
fill light, PDM mic, SD, encoder, buttons, battery, and `gfx.c` for tiny RGB565 drawing with a 5x7 font). They are
shared by every ESP32-P4X-EYE project in this repo.
