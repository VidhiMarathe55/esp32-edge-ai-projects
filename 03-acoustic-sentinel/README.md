# Acoustic sentinel: distress-sound detector (ESP32-P4X-EYE)

An always-listening edge device for **hostel corridors, labs and quiet campus paths at night**. It listens for
**screams, breaking glass and bangs**, and when it hears one it:

- shows an alarm on its screen and flashes its light,
- sends an alert over Wi-Fi to the warden/security console ([05-tab5-warden-console](../05-tab5-warden-console)),
- saves a **WAV clip** (1 s before to 0.25 s after) and a row of features to the SD card.

All audio is processed **on the device**. Nothing is streamed or uploaded; only the short alert message leaves the board.

| Listening | Alarm |
|---|---|
| ![idle](docs/ui_idle.png) | ![alarm](docs/ui_alarm.png) |

*Screens rendered on a PC from the firmware's own drawing code (`host/preview/render.sh`), not photos.*

![demo](docs/demo_scene.png)

*Synthetic test scene run through the firmware's C detector on a PC: normal speech and a pressure-cooker whistle are
ignored (grey = loud but not an alarm); the bang, glass break and scream are caught.*

## How it works

Everything runs in `firmware/components/sentinel_dsp`, a portable C file the PC tests also use.

1. **Frames:** 512-sample Hann window every 256 samples (16 ms) at 16 kHz, with my own radix-2 FFT.
2. **Frame features:** level (dBFS), spectral centroid, flatness, share of energy above 3 kHz, spectral flux,
   tonality (how much energy sits in the single strongest peak) and **periodicity / pitch** from a normalised
   autocorrelation (160–1600 Hz). Only a true local maximum counts as a pitch, so low-pass noise is not called "voiced".
3. **Adaptive noise floor:** drops at once to quiet levels and rises slowly (about 2 dB/s). A sound that lasts longer
   than 3 s (fan, rain, traffic) becomes the new background.
4. **Events** start 12 dB above the floor and end after 64 ms back near it.
5. **Rules on event features**, checked in this order:

| Class | Rule (defaults, all configurable) | Why |
|---|---|---|
| **glass_break** | onset ≤ 35 ms **and** ≥ 35 % energy above 3 kHz, ≥ 18 dB above floor | sharp crack, high inharmonic ringing |
| **bang** | onset ≤ 35 ms, < 35 % HF energy, ≤ 0.8 s, not voiced, ≥ 20 dB | door slam, fall, impact |
| **scream** | ≥ 0.3 s, ≥ 50 % voiced frames, pitch ≥ 350 Hz, ≥ 20 dB, tonality ≤ 0.75 | long, loud, high-pitched voice |
| other | anything else that was loud | logged, never alarmed |

The tonality limit is there because of a very Indian false alarm: a **pressure-cooker whistle** is loud, long, high and
periodic just like a scream, but almost all of its energy sits in one tone.

## Board parts used

| Part | Use |
|---|---|
| PDM mic (GPIO22/21) | 16 kHz audio; a 6 s ring buffer in PSRAM for the clips |
| ESP32-P4 (360 MHz, PSRAM) | FFT + features on every hop; the audio task is pinned to core 1 |
| 1.54" ST7789 LCD | 16-band live spectrum, level vs. noise floor, recent events, alarm banner |
| Fill light | three flashes on an alarm |
| Buttons / knob | ENTER or knob press clears the banner |
| microSD | `events/NNNNN_<label>.wav` + `events/events.csv` (with an empty `true_label` column) |
| **ESP32-C6** (Wi-Fi) | UDP broadcast alert via `esp_wifi_remote` + `esp_hosted`, using the hosted `ESP32P4_EYE_C6_BOARD` pin preset |

Alert format (shared with the camera trap and the Tab5 console, [`../common/edge_alert`](../common/edge_alert)):

```json
{"v":1,"node":"sentinel-01","kind":"sound","label":"scream","sev":3,"seq":12,"up":3600,"val":-14.2,"unit":"dBFS","msg":"hostel corridor"}
```

## Build and flash

ESP-IDF **v5.5**. Wi-Fi components come from the Espressif component registry on the first build.

```bash
cd firmware
idf.py set-target esp32p4
idf.py menuconfig    # "Edge alert (Wi-Fi)": SSID, password, node name; "Acoustic sentinel": location, threshold
idf.py build flash monitor
```

The ESP32-C6 on the board must run the esp-hosted co-processor firmware (see the esp-hosted docs) for Wi-Fi to work.
Without an SSID the sentinel still works fully offline.

## PC tools and tests

```bash
pip install -r host/requirements.txt
python host/sentinel_tool.py wav recording.wav --plot out.png        # run the C detector on any WAV
python host/sentinel_tool.py wav recording.wav --set scream_min_f0=400
python host/sentinel_tool.py label sdcard/events/events.csv          # listen to the saved clips, type the true label
python -m pytest host/tests                                          # 25 tests
```

The tests check the FFT against NumPy, frame features on tones and white noise, each class on synthetic sounds,
event timing, several events in one scene, and that **speech, a loud shout at normal pitch, a cooker whistle, a fan
switching on and a quiet room never raise an alarm**. They also check that the alert JSON is valid and escaped.

## Limitations (honest)

- The rules are a **baseline**, tested only on synthetic sounds. Real-world accuracy is unknown until it runs in
  real corridors. Children playing, music, a dropped steel plate or a dog will produce false alarms.
- That is why every alarm saves a clip plus features with an empty `true_label` column. The plan is to label a few
  hundred real clips (plus public sets such as ESC-50 for glass and door sounds) and train a small classifier for
  ESP-DL on the P4, keeping these rules as a fallback.
- Privacy: clips are only saved around loud events and stay on the SD card. Anyone deploying this should put up a notice.

## Status

- Firmware (including the Wi-Fi stack) builds with ESP-IDF v5.5.7 for `esp32p4`; all 25 host tests pass.
- Not yet run on hardware.

Board drivers: [`../common/p4eye_board`](../common/p4eye_board), shared with the other projects in this repo.
