# Night camera trap (ESP32-P4X-EYE)

A low-cost **camera trap for campus wildlife**. The IISc campus is full of wildlife, and much of it is active at
night and rarely seen. The trap watches a trail, a drain or a garden edge. When an animal moves through, it saves a short burst of photos to the SD card and sends a small
alert to the warden console ([05-tab5-warden-console](../05-tab5-warden-console)).

| On the device | Motion trigger on a synthetic scene |
|---|---|
| ![screen](docs/ui_trigger.png) | ![demo](docs/demo_strip.png) |

*The screen is rendered on a PC from the firmware's own drawing code, and the strip is the firmware's C motion
trigger run on synthetic frames on a PC: a light switching on (cyan, background reset, no photo), then an animal
crossing (yellow candidate, red trigger, orange cooldown). Neither is a photo from the real camera.*

## How it works

```
OV2710 (MIPI-CSI, 1280x720 RAW10) ─► P4 ISP ─► RGB565 frame (esp_video, V4L2 API)
     │
     ├─► 96x54 luma grid ─► motion_core ─► trigger? ─► burst of JPEGs (P4 hardware JPEG encoder) ─► SD card
     │                                                └► edge alert over Wi-Fi (ESP32-C6) ─► Tab5 console
     └─► 240x135 live thumbnail + motion box on the LCD
```

`firmware/components/motion_core` is plain C, shared by the firmware and the PC tests:

1. **Background subtraction** against a running average, after removing the frame's **median brightness shift**
   so auto-exposure or passing clouds don't count as motion.
2. **Noise clean-up:** a changed cell needs at least two changed neighbours, which removes leaves, raindrops and sensor noise.
3. **Connected components:** the largest blob gives its area, bounding box and centroid.
4. **Confirmation:** a blob must be large enough, present in **3 of the last 5 frames**, and its centroid must
   **actually travel**. An object that is dropped and stays never triggers; the slow background update absorbs it in about 13 s.
5. **Lighting changes:** when most of the image changes at once (a light switched on, a car's headlights), the
   background is reset instead of triggering.
6. **Cooldown** of 25 frames between events, so one animal makes one event rather than fifty.

## Board parts used

| Part | Use |
|---|---|
| 2 MP OV2710 camera, MIPI-CSI (XCLK GPIO11 via the P4 clock router, reset GPIO26, SCCB on I²C 13/14) | 1280x720 at up to 25 fps |
| ESP32-P4 ISP | RAW10 to RGB565 (demosaic, auto exposure / white balance from `esp_ipa`) |
| ESP32-P4 hardware JPEG encoder | each photo is encoded in hardware (`esp_driver_jpeg`) |
| microSD | `trap/IMG#####_k.jpg` + `trap/captures.csv` (with an empty `label` column for review) |
| LCD | live thumbnail, motion box, state, fps, photo counter, free SD space |
| Fill light / expansion GPIO | **optional** light at night: an external **850 nm IR** LED board on a GPIO (recommended) or the white fill light |
| ESP32-C6 | Wi-Fi alert: `{"kind":"motion","label":"movement","val":<% of view>,...}` |

Why IR: white light scares animals and changes their behaviour, while most mammals barely see 850 nm. Check
whether your camera module has an IR-cut filter before relying on IR at night.

## Build and flash

ESP-IDF **v5.5**. `esp_video` (with the OV2710 driver), `esp_wifi_remote` and `esp_hosted` come from the Espressif
component registry on the first build.

```bash
cd firmware
idf.py set-target esp32p4
idf.py menuconfig    # "Camera trap": location, sensitivity, K-of-N, burst, IR GPIO; "Edge alert (Wi-Fi)": SSID
idf.py build flash monitor
```

## PC tools and tests

```bash
pip install -r host/requirements.txt
python host/trap_tool.py video my_night_clip.mp4 --out annotated.mp4   # replay any video through the trigger
python host/trap_tool.py sheet sdcard/trap --out sheet.jpg             # contact sheet of the SD photos
python -m pytest host/tests                                            # 12 tests
```

The tests use synthetic scenes (`host/scenes.py`). An animal crossing and a slow, thin snake-like body must
trigger quickly and only once per cooldown. These must **never** trigger: a quiet scene with sensor noise, a light
switched on, slow exposure drift, flickering leaves, an insect-sized dot, or an object dropped that never moves.
The RGB565 to luma conversion used on the device is tested too.

## Limitations and next steps

- The trigger is **motion only**: it says "something moved", not "a civet". Next step: run a small detector
  (YOLO11n via ESP-DL on the P4) on the burst photos to label the species, and review labels from `captures.csv`.
- Thresholds were tuned on synthetic scenes. Real night footage (IR noise, insects close to the lens, swaying
  grass) will need tuning with `trap_tool.py video`.
- Pins and the IR wiring should be checked against your board revision.

## Status

- Firmware builds with ESP-IDF v5.5.7 for `esp32p4`, including the camera stack (`esp_video` 2.6, OV2710), the
  hardware JPEG encoder and Wi-Fi. All 12 host tests pass.
- Not yet run on hardware.

Board drivers: [`../common/p4eye_board`](../common/p4eye_board); alert format: [`../common/edge_alert`](../common/edge_alert).
