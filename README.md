# ESP32 edge-AI projects

Embedded projects on the **Espressif ESP32-P4X-EYE** (ESP32-P4 + ESP32-C6, 2 MP MIPI-CSI camera, 1.54" LCD, PDM mic,
microSD) and the **M5Stack Tab5** (ESP32-P4, 5" touch screen, speaker, mics). Each one tackles a real problem on a
campus or in a hostel, runs fully **on the device**, and ships with ESP-IDF firmware, PC tools that run the same C
code, and tests.

| # | Project | Problem it tackles | Board and parts | Level |
|---|---|---|---|---|
| 01 | [Board bring-up](01-board-bringup) | Check that every part of a new board works before building on it | P4X-EYE: LCD, mic, SD, buttons, encoder, fill light, battery, accelerometer | Basic |
| 02 | [Study-room noise meter](02-noise-meter) | Noise in libraries and hostel study rooms | P4X-EYE: PDM mic, LCD, fill light, encoder, SD | Basic |
| 03 | [Acoustic sentinel](03-acoustic-sentinel) | Detecting distress sounds (screams, glass breaking, bangs) | P4X-EYE: PDM mic, FFT on the P4, LCD, SD, Wi-Fi via C6 | Advanced |
| 04 | [Night camera trap](04-camera-trap) | Recording night-time wildlife on campus without disturbing it | P4X-EYE: MIPI-CSI camera, ISP, hardware JPEG, fill light, SD, Wi-Fi via C6 | Advanced |
| 05 | [Warden console](05-tab5-warden-console) | One screen for wardens and security to see and acknowledge alerts | Tab5: 5" MIPI-DSI touch display, speaker, Wi-Fi via C6, SD | Advanced |

## How they fit together

```
 03 acoustic sentinel ──┐                         ┌── shows, sounds and logs every alert
                        ├── UDP JSON on Wi-Fi ──► │   05 warden console (Tab5)
 04 camera trap ────────┘   (common/edge_alert)   └── acknowledge with a tap
```

## Repository layout

```
common/
  p4eye_board/     ESP32-P4X-EYE drivers on plain ESP-IDF: pin map, ST7789 LCD, PDM mic, SD, encoder,
                   buttons, fill light, battery, plus a tiny RGB565 drawing library
  edge_alert/      the shared alert message (portable JSON formatter + Wi-Fi/UDP sender)
01-board-bringup/ … 05-tab5-warden-console/
  firmware/        ESP-IDF project (idf.py build)
  host/            Python tools and pytest tests; most compile the firmware's C core for the PC
  docs/            screenshots rendered on the PC from the firmware's drawing code, and plots
```

## Build

All firmware targets **ESP-IDF v5.5** and `esp32p4` (chip revision v3.x for the P4X-EYE):

```bash
cd 03-acoustic-sentinel/firmware
idf.py set-target esp32p4
idf.py build flash monitor
```

Run the PC tests for any project:

```bash
cd 03-acoustic-sentinel
pip install -r host/requirements.txt
python -m pytest host/tests
```

## Status

Every firmware project compiles with ESP-IDF v5.5.7, and every host test suite passes. **None has run on real
hardware yet.** Each project's README says what is verified and what isn't, and results from the boards will be
added as they come in.

## License

MIT, see [LICENSE](LICENSE). Third-party sources are listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
