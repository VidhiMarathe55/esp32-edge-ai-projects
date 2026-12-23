# Warden console (M5Stack Tab5)

One screen for **hostel wardens and campus security**. The acoustic sentinels ([03](../03-acoustic-sentinel)) and
camera traps ([04](../04-camera-trap)) broadcast small alerts over the local Wi-Fi. The Tab5 console:

- shows every alert as a card, newest first, coloured by severity (critical red, warning orange, info blue),
- keeps a **banner** with the most serious open alert ("scream at hostel B, 2nd floor corridor"),
- **sounds a two-tone alarm** on its speaker while any critical alert is unacknowledged; **SILENCE** stops the sound,
  and the next critical alert starts it again,
- lets the warden **ACK** one alert or **ACK ALL** with a tap,
- shows which nodes have been heard and when,
- logs every alert to `alerts.csv` on the SD card,
- has a **TEST** button that injects a local alert, for demos without any nodes.

No cloud and no internet: it works on any Wi-Fi network, or a phone hotspot, that the nodes and the console share.

## Screen layout (portrait, 720 x 1280)

```
┌──────────────────────────────────────────────┐
│ Warden console                               │
│ Wi-Fi connected | SD logging | 6 alerts, 2 open | up 42 min │
│ ┌──────────────────────────────────────────┐ │
│ │ ⚠  scream at hostel B, 2nd floor corridor │ │  <- banner, colour = worst open alert
│ └──────────────────────────────────────────┘ │
│ [ ACK ALL ]  [ SILENCE ]  [ TEST ]           │
│ ┌──────────────────────────────────────────┐ │
│ │ scream - hostel B corridor        [ ACK ] │ │
│ │ sentinel-hostel-b | 12 s ago              │ │
│ ├──────────────────────────────────────────┤ │
│ │ movement - trail behind gate 2    [ ACK ] │ │
│ │ trap-gate-2 | 3 min ago                   │ │
│ └──────────────────────────────────────────┘ │
│ Nodes: (wifi) sentinel-hostel-b (12 s ago)  (wifi) trap-gate-2 (3 min ago) │
└──────────────────────────────────────────────┘
```

## How it works

- **Network:** Wi-Fi through the Tab5's on-board **ESP32-C6** (`esp_wifi_remote` + `esp_hosted`, using the hosted
  `ESP32P4_TAB5_C6_BOARD` pin preset). A FreeRTOS task listens on **UDP 47474**. Wi-Fi setup reuses
  [`../common/edge_alert`](../common/edge_alert), the same code the nodes use.
- **Alert store** (`firmware/components/alert_store`, plain C, unit-tested on a PC):
  - a small, strict JSON reader for the flat alert object. It never reads past the buffer, skips unknown or nested
    fields, truncates long strings and rejects malformed input;
  - **duplicate removal:** each node sends every alert 3 times because UDP can drop packets, and the console keeps
    one. A node that reboots (its uptime goes down) may reuse sequence numbers;
  - a ring of the newest 40 alerts, acknowledgement by id, the worst open severity, and a table of nodes with when
    each was last heard.
- **UI:** LVGL 9 through the `m5stack_tab5` board support package (MIPI-DSI display + capacitive touch). It is
  rebuilt only when something changes, so the touch stays responsive.
- **Alarm:** 880 Hz / 1320 Hz tones generated in code and played through the ES8388 codec (`esp_codec_dev`), with
  5 ms fades to avoid clicks.

## Build and flash

ESP-IDF **v5.5**. The board support package, LVGL and the Wi-Fi components come from the Espressif component
registry on the first build.

```bash
cd firmware
idf.py set-target esp32p4
idf.py menuconfig     # "Edge alert (Wi-Fi)": SSID and password; "Warden console": alarm volume
idf.py build flash monitor
```

`sdkconfig.defaults` selects ESP32-P4 **rev < 3.0**, which early Tab5 units have. If your Tab5 has a rev v3.x chip,
set `CONFIG_ESP32P4_SELECTS_REV_LESS_V3=n`. The Tab5's C6 must run the esp-hosted co-processor firmware.

## Try it without any nodes

```bash
python host/alert_sim.py              # pretends to be sentinels and camera traps on your Wi-Fi
python host/alert_sim.py --once scream
python host/alert_sim.py --listen     # see what is on the network (real nodes or the simulator)
```

## Tests

```bash
pip install -r host/requirements.txt
python -m pytest host/tests          # 22 tests
```

They cover a **round trip through the nodes' own C formatter** (`common/edge_alert`) into the console's parser,
escapes and unicode, unknown and nested fields, truncation, clamping, nine kinds of malformed input, **3000
randomly corrupted packets** (the parser must never crash), duplicate removal, node reboots, protocol versions,
ring overflow, acknowledgement, heartbeats, the online window and node-table overflow.

## Status

- Firmware builds with ESP-IDF v5.5.7 for `esp32p4`, including the Tab5 board support package, LVGL 9.4 and the
  Wi-Fi stack. All 22 host tests pass.
- Not yet run on a Tab5. The screen layout above is a sketch, not a screenshot.

## Next steps

- Time stamps from SNTP, so the log has wall-clock times.
- Map view: place each node on a floor plan of the hostel.
- A short "heartbeat" from every node each minute, so silent or dead nodes show up as offline.
