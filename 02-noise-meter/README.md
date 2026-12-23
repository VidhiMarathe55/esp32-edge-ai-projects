# Study-room noise meter (ESP32-P4X-EYE)

A small sound level meter for **libraries, reading rooms and hostel study rooms**. It shows the A-weighted noise level,
and when the room stays too loud for a few seconds it shows **"PLEASE KEEP IT DOWN"** and pulses its fill light softly.
It warns people without making more noise. Every minute it logs LAeq and LAmax to the SD card so you can see when
and where a room gets noisy.

| Normal | Too loud for 5 s |
|---|---|
| ![quiet screen](docs/ui_quiet.png) | ![loud screen](docs/ui_loud.png) |

*Screens rendered on a PC from the firmware's own drawing code (`host/preview/render.sh`), not photos.*

## How it works

```
PDM mic 48 kHz ─► DC blocker ─► A-weighting (3 biquads) ─► 125 ms energy ─► LAeq,1s ─► quiet / busy / loud
                                                                │                      │   (hysteresis, 5 s hold)
                                                                └─► LAeq,60s + LAmax ─► SD card CSV
```

- **A-weighting** is designed from the IEC 61672-1 analog poles with the bilinear transform at 48 kHz
  (`host/design_aweighting.py`). It matches the standard curve within 0.05 dB from 31.5 Hz to 4 kHz and 0.6 dB at 8 kHz.
- **Levels:** LAeq over 125 ms blocks, a 1 s energy average for the display, and LAeq/LAmax per log interval.
- **Decision:** QUIET below the busy limit, BUSY in between, LOUD above the limit. Each step down needs 3 dB of
  hysteresis, so the zone doesn't flicker. The warning starts only after **5 s** of LOUD (a single laugh or door slam
  doesn't trigger it) and stops after 3 s below the limit.
- `noise_core.c` is plain C with no ESP-IDF dependency. The firmware and the PC tests run the same file.

## Board parts used

| Part | Use |
|---|---|
| PDM digital mic (GPIO22 clock, GPIO21 data) | audio at 48 kHz, 16-bit |
| 1.54" ST7789 LCD | level, zone, limit markers, last 60 s |
| Fill light (GPIO23, PWM) | soft "breathing" warning |
| Rotary encoder | turn: change the limit (35–90 dBA), press: light warning on/off |
| microSD | `noise_log.csv`: `uptime_s,laeq_dba,lamax_dba,alarm_s,limit_dba` |

## Build and flash

ESP-IDF **v5.5**:

```bash
cd firmware
idf.py set-target esp32p4
idf.py menuconfig        # "Noise meter": calibration offset, default limit, hold time, log period
idf.py build flash monitor
```

### Calibration

The meter reports `dBFS + offset`. The default offset of **120 dB** suits a typical MEMS mic (−26 dBFS at 94 dB SPL),
but treat the numbers as approximate until calibrated. Place the board next to a reference meter (or a calibrated
phone app) with steady pink noise or a 1 kHz tone, then set `NOISE_CAL_OFFSET_DB` so the two readings match.
This is a classroom indicator, not a certified Class 1/2 meter.

## PC tools (they run the firmware's C code)

```bash
pip install -r host/requirements.txt
python host/noise_tool.py wav my_room.wav --plot room.png    # replay a recording through the meter
python host/noise_tool.py log noise_log.csv                  # plot the SD-card log
python host/noise_tool.py simulate --out docs/simulated_study_room.png
python -m pytest host/tests                                  # 18 tests
```

`noisecore.py` compiles `noise_core.c` into a shared library with the PC's C compiler and calls it with `ctypes`.

![simulation](docs/simulated_study_room.png)

*Synthetic 15-minute study room: background ~36 dBA, page turns, a quiet discussion, a group that gets loud twice
(warning shown) and one 4-second laugh at minute 8 (correctly ignored).*

## Tests

`host/tests/test_noise_core.py` checks the C core against known answers:

- a full-scale 1 kHz sine reads −3.01 dBFS
- A-weighting matches IEC 61672-1 at 31.5 Hz … 8 kHz
- DC offset is removed; the calibration offset adds exactly
- the 1 s level and the interval LAeq are true energy averages; LAmax is correct
- zone hysteresis, the 5 s hold, the 3 s release, and short bursts never triggering the warning

## Status

- Firmware builds cleanly with ESP-IDF v5.5.7 for `esp32p4`; all 18 host tests pass.
- Not yet run on hardware. Next: calibrate against a reference meter, then log a week in a real reading room.

Board drivers: [`../common/p4eye_board`](../common/p4eye_board), shared with the other projects in this repo.
