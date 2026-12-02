# WALKASSIST

**A smart cane that learns how *you* walk and warns you *before* a fall.**

ECE/CS M119 (Fall 2026) course project: an embedded agent built on the Arduino Nano 33 IoT.

![WALKASSIST: inputs, outputs and intelligence](docs/walkassist_summary.png)

Most fall detectors call for help *after* someone falls. WALKASSIST watches your gait while you walk,
compares it with **your own** normal walk, and warns you while there is still time to slow down or rest. If
you do go down, it uses grip and motion together to tell a real fall from a dropped or parked cane, and
gives you 15 seconds to say "I'm OK" before it sounds an alarm.

## What it does

| Feature | How |
|---|---|
| **Learns your walk** | A 30 s calibration walk records your normal stride time and rhythm variability, and which way is "upright" for this cane. Double tap to accept it; triple tap to re-learn. |
| **Warns before a fall** | Every cane tap updates a **risk score (0–100)**: how far your recent walking is from your own normal. **Green** = steady, **amber** = careful (soft ticks at your own pace to walk to, or slow "rest" beeps if you're just much slower), **red** = stop and rest. |
| **Tells a fall from a drop** | When the cane ends up lying flat and still, the grip decides what happened: still **held** → fall countdown, then alarm; **let go before the impact** → dropped cane, locator chirps; **grip lost at the impact** → waits 5 s for a re-grip; **laid down gently** → parked. |
| **Gestures on the grip** | Double tap = "I'm OK" / accept the baseline / cancel the countdown. Triple tap = re-calibrate. |
| **Phone page (optional)** | The cane makes its own WiFi network; any phone's browser shows live status, walk stats, a risk-score chart, events, a full-screen fall alert and buttons. No app or internet needed. |
| **Self-checks** | Gyro offsets and each accelerometer's resting error are measured at power-on; the tip IMU is auto-reconnected if its cable drops out (steps fall back to the handle IMU meanwhile). |

**Course requirements:** two input modalities (**motion**: 2 IMUs; **force**: grip pressure sensor), two
output modalities (**light**: RGB LED; **sound**: buzzer), intelligence (personal baseline + context
reasoning), and it only works as a physical object you hold while walking.

## Hardware

| Part | Where | Role |
|---|---|---|
| Arduino Nano 33 IoT | Box under the handle | Runs everything; its onboard **LSM6DS3** IMU is the handle IMU (I2C `0x6A`) |
| MPU-6050 (GY-521 board) | Shaft, 10–15 cm above the rubber tip | Tip IMU (I2C `0x68`): detects each cane tap |
| Round FSR + 10 kΩ pulldown | Top of the grip, under one layer of tape | Grip pressure on **A0** |
| RGB LED, common anode, 3 × 220 Ω | Top of the box | Status light on **D5 / D6** (red / green). Blue (D9) is wired but unused: it barely lights from 3.3 V |
| Passive buzzer + S8050 NPN + 1 kΩ | In the box, under the lid grille | Sound on **D4** (the Nano plays tones, so each cue has its own pitch) |
| 9 V battery | Battery bay in the box | Power → **VIN**; unplug the clip to turn off |
| 3D-printed clamp box | Zip-tied to the shaft below the handle | Holds the Nano on a mini breadboard, the battery and the buzzer; sliding lid |

Wiring: [`docs/circuit.svg`](docs/circuit.svg) (breadboard diagram) and the pin map in
[`firmware/README.md`](firmware/README.md). Box: [`cad/clamp_box.scad`](cad/clamp_box.scad) (parametric OpenSCAD;
print 3 is about 60 × 86 × 41 mm); earlier prints with their measurements are in `cad/print1/` and `cad/print2/`.

## How it works

Everything runs on the Nano, 100 times a second (`firmware/libraries/WalkAssist/cane_brain.h`).

**Steps.** A cane tap is a spike in the tip IMU's total g-force (√(x² + y² + z²)) above **1.8 g**; it has to drop
below 1.3 g before the next one counts. The time between taps is the **stride time**. Only the total g-force is
used, so it works however the boards are mounted.

**Gait from the last 10 strides:**
- **stride time** = their average (how fast you walk)
- **rhythm variability** = their standard deviation ÷ average (coefficient of variation: how *even* your walk is,
  independent of speed)

**Risk score.** Both are compared with your calibration walk as z-scores, then
`raw = 20 × max(0, z_variability) + 8 × max(0, |z_stride| − 1)`, capped at 100 and smoothed
(`score = 0.7 × score + 0.3 × raw` on every tap; it fades while you stand still). Irregular rhythm counts most;
small speed changes are ignored. Amber at ≥ 30, red after ≥ 60 for 8 s, with hysteresis. Much slower but
still even = **fatigue** → rest beeps instead of rhythm ticks.

**Falls and drops.** "Lying flat" = more than 60° from the upright direction learned during calibration, and
"still" = gyro below 25 °/s for 1.5 s. An impact is the handle IMU above 2.5 g. The grip at those moments picks
the response (table above). After any of them, the cane must stand upright for 1 s before it detects falls
again, so picking it up never triggers one.

### What you see and hear

| Situation | LED | Sound |
|---|---|---|
| Waiting to calibrate | green blip every 2 s | — |
| Calibrating (learning your walk) | green blinking | — |
| Baseline learned | steady green | double beep every 5 s until you double tap (auto-accepts after 30 s) |
| Steady | green | silent |
| Unsteady | amber | soft ticks at your own normal pace |
| Fatigue | amber | slow double "rest" beep |
| High risk | red | repeated "stop and rest" beeps |
| Dropped cane | yellow blinking | locator chirps (grip to stop) |
| Grip lost at an impact | amber flashing | three quick beeps; waits 5 s for a re-grip |
| Possible fall | red flashing | countdown beeps getting faster for 15 s |
| Fall alarm | red flashing | two-tone siren (double tap to stop) |
| Gesture recognized | yellow flash | short chirp |

## Getting started

### 1. Tools (once)

```bash
brew install arduino-cli
```

```bash
arduino-cli core update-index && arduino-cli core install arduino:samd && arduino-cli lib install WiFiNINA
```

Optional, for recording and plotting walks:

```bash
pip3 install -r tools/requirements.txt
```

The IMU, grip, LED/buzzer and brain code is our own library in `firmware/libraries/WalkAssist/`; `tools/arduino.sh`
and the VS Code tasks pass it to the compiler automatically. (Arduino IDE: copy that folder into
`~/Documents/Arduino/libraries/`.)

### 2. Compile and upload

```bash
tools/arduino.sh upload firmware/walkassist
```

```bash
tools/arduino.sh monitor
```

The port is found automatically (`PORT=/dev/cu.usbmodemXXXX` overrides it). In VS Code, open any `.ino` and use
**Cmd+Shift+B** (compile) or **Run Task → Arduino: Upload + Monitor**.

### 3. Check the hardware

Upload `firmware/tests/system_test` with everything wired up and follow the prompts in the Serial Monitor. It
checks the I2C bus, both IMUs, the grip sensor (idle, squeeze, double tap), the LED, the buzzer, a tip strike and
lying flat, then prints a PASS/FAIL summary. Lean the cane against a wall with your hands off for the IMU checks.

### 4. Run it

1. Upload `firmware/walkassist`. Stand the cane **upright, hands off** for the first 2 s (it measures sensor
   offsets), with a fresh 9 V in.
2. Grip and walk normally for ~30 s: green blinking, then a double beep and steady green. **Double tap** to accept.
3. Walk; it stays green while you walk like yourself, and warns as described above.

**Serial Monitor keys** (115200 baud, key + Enter):

| Key | Does |
|---|---|
| `+` / `-` | Strike threshold up / down (extra steps → `+`; missed steps → `-`) |
| `]` / `[` | Impact threshold up / down (false drops → `]`; missed drops → `[`) |
| `o` | "I'm OK" (same as a double tap) |
| `r` / `x` | Re-calibrate / reset to normal |
| `v` / `p` / `?` | Status line on/off / print settings / help |

Key changes are lost at power-off: copy values that work into the code.

### 5. Phone page (optional)

On the phone, join WiFi **`WALKASSIST`** (password **`walkassist`**) and open **http://192.168.4.1**. iOS may say
"No Internet Connection"; stay connected. Turn it off with `PHONE_PAGE = false` in `walkassist.ino` (WiFi uses
noticeably more battery). Preview or edit the page on a laptop with fake data: `python3 tools/phone_preview.py`,
then http://localhost:8119.

### Settings

At the top of `firmware/walkassist/walkassist.ino`:

| Setting | Default | |
|---|---|---|
| `BUZZER_PITCH` | 2700 | Base pitch; all cues scale from it. Lower = quieter. Find the loudest with `tests/output_test` (`[` `]`) |
| `DEMO_CALIBRATE_MS` | 30000 | Calibration walk length (real use: 5 min) |
| `PHONE_PAGE`, `PHONE_SSID`, `PHONE_PASSWORD` | on, `WALKASSIST`, `walkassist` | Phone page over WiFi |
| `COMMON_ANODE`, `PASSIVE_BUZZER` | true, true | Match our LED and buzzer |

Thresholds (strike 1.8 g, impact 2.5 g, flat 60°, score levels, timings) are in `BrainConfig` in `cane_brain.h`.

## Repo layout

| Path | What it is |
|---|---|
| `firmware/walkassist/` | **Main firmware**: `walkassist.ino`, plus the phone page (`phone.ino`, `phone_page.h`) |
| `firmware/libraries/WalkAssist/` | Shared library: `cane_imu.h` (IMU drivers + offset fix), `cane_touch.h` (grip + gestures), `cane_output.h` (LED + buzzer patterns), `cane_brain.h` (steps, baseline, score, fall / drop states) |
| `firmware/tests/` | Component tests: `system_test` (everything at once), `i2c_scan`, `fsr_test`, `touch_test`, `led_test`, `passive_buzzer_test`, `output_test` |
| `firmware/imu_logger/` | Streams both IMUs + grip as CSV at 100 Hz, for recording walks |
| `firmware/README.md` | Pin map, wiring details, every sketch, sound and light patterns |
| `tools/arduino.sh` | Compile / upload / monitor (used by the VS Code tasks) |
| `tools/log_serial.py`, `tools/plot_session.py` | Record labeled walks from `imu_logger` to `data/`, and plot them |
| `tools/phone_preview.py` | Laptop preview of the phone page with fake data |
| `tools/gen_circuit.py` | Regenerates `docs/circuit.svg` |
| `cad/` | Box model (`clamp_box.scad`) and earlier prints |
| `docs/` | Wiring diagram and the project summary image |

## Troubleshooting

| Problem | Fix |
|---|---|
| `tip MISSING` on the status line | The tip IMU stopped answering: check its 4 joints and the A4 / A5 jumpers, add strain relief, tape the cable to the shaft. Run `tests/i2c_scan` (expect `0x68` and `0x6A`). |
| `Port closed` / USB drops on hard hits | The USB plug jiggled or a breadboard wire came loose. Tape the cable to the cane; press in and glue the jumpers. The cane keeps running on the 9 V. |
| Grip reads random values | A0 is floating: the 10 kΩ from the FSR row to GND, or the jumper to A0, isn't making contact. |
| Steps missed or extra | `-` / `+` in the Serial Monitor; mount the tip IMU rigidly. |
| No fall detected | It needs: normal state (green / amber / red), upright for 1 s first, then flat and still for 1.5 s **with the palm on the grip**. Check `tilt` > 60 and `grip ... held`. |
| IMU check fails in `system_test` | Hands off and still. A resting offset up to 0.35 g is corrected automatically. |
| Buzzer too loud | Lower `BUZZER_PITCH`, or put 100–220 Ω in series with the buzzer. |
| Battery | ~20 h from an alkaline 9 V without WiFi, a few hours with the phone page. Replace below ~8.5 V. |

## Limitations and next steps

- The baseline is re-learned at every power-on (not saved to flash yet), and stays fixed until you re-calibrate.
  Next: keep adapting it slowly during steady walking, and save it.
- The score uses stride timing only. The `intelligence` branch adds a 5-feature gait model (cadence, stride
  variability, swing, sway, jolt) with a training pipeline; its model is not trained on real walks yet.
- Fall alerts stay on the cane and the phone page; nothing is sent to a caregiver yet.
- The blue LED channel is unused (too dim at 3.3 V); swapping its resistor for 47–100 Ω would bring it back.

## AI usage

This project was developed with help from an AI assistant (Claude, through Claude Code), which wrote most of the
firmware, tools and documentation; the team designed, built and tested the hardware and directed and verified the
work.
