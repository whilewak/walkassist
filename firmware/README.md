# WALKASSIST firmware

Board: **Arduino Nano 33 IoT** (Arduino IDE → Boards Manager → "Arduino SAMD Boards").
Only one library needs installing: **WiFiNINA** (for the phone page: `arduino-cli lib install WiFiNINA`,
or Library Manager). Shared drivers live in `libraries/WalkAssist/`
(`cane_imu.h`, `cane_touch.h`, `cane_output.h`, `cane_brain.h`); `tools/arduino.sh` and the VS Code tasks pass
that folder to the compiler. In the Arduino IDE, copy or symlink
`libraries/WalkAssist` into `~/Documents/Arduino/libraries/` instead.

| Sketch | What it does |
|---|---|
| **`walkassist/`** | **Main firmware for the demo**: steps, personal baseline, risk score, fall / dropped-cane detection, LED + buzzer. Includes the optional **phone page** over WiFi (`phone.ino`). See "Running the demo" below. |
| `imu_logger/` | Reads both IMUs and the grip sensor at 100 Hz and streams CSV over USB. |

**Component tests** are in `tests/`. Upload one the same way, e.g.
`tools/arduino.sh upload firmware/tests/system_test`, or open its `.ino` and use the VS Code tasks.

| Test (`tests/…`) | What it does |
|---|---|
| **`system_test/`** | **Whole-system check with everything wired up**: I2C, both IMUs (corrects a resting g-force offset up to 0.35 g, as walkassist does), FSR idle / squeeze / double tap, LED colours, buzzer, a tip strike and lying flat, then a PASS/FAIL summary and a live mode. Follow the prompts in the Serial Monitor. |
| `i2c_scan/` | Lists every I2C device. Run this first to check the wiring. |
| `touch_test/` | Grip sensor (FSR) test: pressure readings, gestures, and the 2-minute hold test. |
| `fsr_test/` | Simple FSR check: raw pressure on A0 with a bar, min / max, and GRIP above 150. |
| `led_test/` | Simple RGB LED check: red, green, blue, white, amber, off, 1 s each. (Blue barely lights from 3.3 V, so blue looks dark and white looks yellow: expected.) |
| `passive_buzzer_test/` | **Passive** buzzer check: frequency sweep to find the loudest pitch, a preview of pitched cue sounds, and type a frequency to hold it. |
| `output_test/` | Every LED colour and buzzer pattern, by key or as a demo of each cane situation. |

## Running the demo (`walkassist/`)

Upload `walkassist`, open the Serial Monitor (115200). It prints events
(calibrated, level changes, falls, drops) and a status line every second:
state, level, score, walking or not, stride time and variability vs. the
baseline, tilt, grip pressure.

| Step | Do | Cane |
|---|---|---|
| 0 | Power on with the cane still and upright for 2 s, **hands off** (it measures the gyro offsets and the tip IMU's g-force offset; the startup lines show how much it removed) | yellow, then a **green blip every 2 s** |
| 1 | Grip and walk normally ~30 s | **green blinking** while learning; then **double beep + steady green** |
| | **Double tap** | accepted (chirp); green |
| 2 | Walk unsteadily (irregular rhythm) | **amber** + soft ticks at your own cadence |
| 3 | Keep walking badly ~8 s | **red** + stop-and-rest beeps; double tap = "I'm OK" (score reset) |
| 4 | Let go so the cane falls | **locator chirps + yellow blinking**; grip to stop |
| 5 | Lay the cane down while gripping it | **fall countdown** (red flashing, beeps speed up); double tap cancels, else **alarm** after 15 s |

After 4 or 5, stand the cane upright for a second before the next drop/fall
(it re-arms only once upright). Much slower but steady walking = fatigue:
amber + slow "rest" beeps. Triple tap (standing) = re-calibrate.

**Tuning live** (Serial Monitor, key + Enter): `+`/`-` strike threshold (steps
not counted → lower it; extra steps → raise it), `]`/`[` impact threshold,
`r` re-calibrate, `x` reset to normal, `v` status line on/off, `p` settings.
Defaults: strike 1.8 g at the tip, impact 2.5 g at the handle, flat > 60°.
Set `BUZZER_PITCH` at the top of the sketch to the loudest pitch.

The baseline is not saved yet: it's re-learned after each power-on.

### Phone page (`phone.ino`, `phone_page.h`)

With `PHONE_PAGE = true` (top of `walkassist.ino`) the cane makes its own WiFi
network. On the iPhone: **Settings → WiFi → `WALKASSIST`**, password
**`walkassist`**, then open **http://192.168.4.1** in Safari. iOS may say "No
Internet Connection": that's expected, stay connected. The startup lines show
whether WiFi started.

The page polls the cane twice a second and shows:
- a big status card (state, green / amber / red, the score) in words and colour
- walk stats: steps, stride time and rhythm variability vs. your baseline, tilt,
  grip, fatigue / stumbles, tip sensor
- the risk score over the last 2 minutes, with the amber and red lines
- the event list (level changes, drops, falls, phone commands)
- a full-screen red alert during the fall countdown (seconds left) and alarm
- buttons: **I'm OK** (= double tap), re-calibrate, reset, step and impact
  thresholds (same as the Serial keys). "Turn on alert sound" makes the phone
  beep during a fall alert too (iPhones can't vibrate from a web page).

Notes:
- WiFi uses noticeably more battery (roughly 80-100 mA more): expect a few hours
  from a 9 V instead of ~20.
- Each request pauses sensing for a few ms (`p` prints the slowest one). If steps
  get missed with the page open, close the page or set `PHONE_PAGE = false`.
- Nothing safety-related depends on the page: the LED and buzzer work the same
  without it.
- Preview / edit the page on a laptop with fake data:
  `python3 tools/phone_preview.py`, then open http://localhost:8119.

## Pin map

Full schematic: [`docs/circuit.svg`](../docs/circuit.svg). Everything runs at 3.3 V.

| Nano pin | Connects to | Notes |
|---|---|---|
| 3V3, GND | All modules' power | Never 9 V here |
| A4 (SDA), A5 (SCL) | MPU-6050 tip IMU | Onboard LSM6DS3 shares this bus (0x6A) |
| A0 | Round FSR grip sensor | 3V3 → FSR → row 16 → jumper → A0; 10 kΩ from row 16 to GND |
| D4 | 1 kΩ → S8050 base → **passive** buzzer (tones via `tone()`) | Buzzer + leg to the 3V3 strip (top row, right half), − leg to collector; emitter to GND (right) |
| D5 / D6 / D9 (PWM) | 220 Ω → RGB LED red / green / blue | **Common anode**: longest leg to the 3V3 strip; a colour lights when its pin is LOW. **Blue is not used** (it barely lights from 3.3 V); every light is red + green |
| Top row, right half | **3V3 strip** (jumper from the 3V3 row) | Feeds the LED common anode and buzzer + (the 3V3 row's own holes are full) |
| VIN | 9 V battery + | Battery − to GND |

Free: D2, D3, D7, D8, D10–D12, A1–A3, A6, A7. Avoid D0/D1 (Serial1) and D13 (onboard LED).
(No vibration motor: outputs are the RGB LED and the buzzer.)

## Wiring: grip sensor (round FSR on A0)

The FSR's resistance drops when it's pressed. With a 10 kΩ resistor to GND,
A0 reads ~0 with no hand and rises toward 1023 as the grip is squeezed.

| Connection | Breadboard |
|---|---|
| FSR leg 1 | **3V3** row |
| FSR leg 2 | free **row 16** (left half) |
| 10 kΩ resistor | from the left **GND** row to row 16 |
| Jumper | from row 16 to the **A0** row |

- Don't solder the FSR's legs (heat melts its plastic): push female jumper wires on.
- Place it on top of the handle where the palm presses hardest, under one thin
  layer of tape. The FSR's legs can go either way round.
- The Nano's orange LED lights while the grip counts as pressed (both sketches).
- "Pressed" = pressure above 150, "released" = below 100 (`PRESS_THRESHOLD`,
  `RELEASE_THRESHOLD` in `cane_touch.h`). The gap stops flicker.
- Unlike the old AT42QT1010 touch board, the FSR has no timeout, so a long
  grip stays "pressed". The touch board is no longer used; D2 is free.

### Gestures

The hand leaves the grip, then taps (each tap under 0.35 s, gaps under 0.45 s):

| Gesture | Meaning |
|---|---|
| Double tap | Cancel / "I'm OK" / accept baseline |
| Triple tap | Re-calibrate |

A long press isn't used: holding the cane while walking already looks like one.
Timing constants are at the top of `cane_touch.h`.

### Grip test

Upload `touch_test` and open the Serial Monitor:

1. With no hand on the grip, the status line shows the pressure (should be near 0).
2. Rest your hand lightly, grip normally, then lean hard; note each pressure.
   150 should sit between "resting" and "gripping"; if not, change the
   thresholds in `cane_touch.h`.
3. Try double and triple taps.
4. Hold for 2+ minutes: `still held` prints every 10 s with the pressure, and
   `UP` should appear only when you let go.

## Outputs: LED and buzzer patterns (`cane_output.h`)

Wiring: buzzer driver on **D4** (1 kΩ → S8050 NPN, buzzer + to the 3V3 strip), RGB LED on
**D5 / D6 / D9** through 220 Ω, **common anode** leg to the 3V3 strip (see `docs/circuit.svg`).

Each output has a **background** pattern that loops until changed and a
**one-shot** that plays on top, then the background carries on. `update()`
never blocks, so sensing keeps running.

Our buzzer is **passive**, so the Nano plays a tone for each beep and every sound
has its own **pitch** as well as its own timing. `setPitch(hz)` moves all pitches
together (default 2700 Hz as the middle): set it to the buzzer's loudest
frequency from `passive_buzzer_test`. For an active buzzer, pass
`passiveBuzzer = false` to `begin()`: it then just switches D4 on and off.

| Sound | Pattern | Pitch | Meaning |
|---|---|---|---|
| `ACK` | one 40 ms chirp | 3200 Hz | gesture acknowledged |
| `CONFIRM` | two 80 ms beeps | rising 2700 → 3400 Hz | calibration done / accepted |
| `SLIP` | one 60 ms beep | 2200 Hz | tip slip |
| `NEAR_FALL` | three quick 60 ms beeps | 3400 Hz | stumble |
| `REST` | double beep every 4 s | low, 1800 Hz | fatigue: take a rest |
| `STOP_REST` | three firm beeps, pause, repeat | 2400 Hz | high risk: stop and rest |
| `LOCATOR` | rising chirp pair every 2 s | 2000 → 3000 Hz | dropped cane: find me |
| `COUNTDOWN` | 15 s of beeps speeding up (1 s → 0.25 s apart) | 3000 Hz | fall detected: double tap to cancel |
| `ALARM` | continuous two-tone siren, 250 ms each | 2500 / 3500 Hz | fall not cancelled |
| `RHYTHM` | 25 ms tick every N ms (`setRhythm(N)`) | soft, 1500 Hz | unsteady gait: tick at the user's cadence |

| Light | Meaning |
|---|---|
| `GREEN` | stable |
| `AMBER` / `AMBER_FLASH` | rising risk / warning |
| `RED` / `RED_FLASH` | high risk / fall |
| `LOCATE` (yellow blinking) | dropped cane: find me |
| `GREEN_PULSE` (blip every 2 s) | waiting to calibrate |
| `GREEN_BLINK` | calibrating |
| `YELLOW` (short flash) | acknowledgement |

```cpp
#include <cane_output.h>
CaneOutput out;
out.begin();                          // D4 passive buzzer, D5/D6/D9 common-anode LED (the defaults)
out.setPitch(2700);                   // optional: the buzzer's loudest frequency
out.setLight(Light::AMBER);           // background light
out.setRhythm(900);                   // background sound: tick every 900 ms
out.playBeep(Beep::NEAR_FALL);        // one-shot on top, rhythm carries on after
out.update();                         // every loop
```

**Test:** upload `output_test`, open the Serial Monitor and type `d` for a demo
of every situation (6 s each), or single keys (listed at startup) to try each
sound and colour. The Nano's orange LED blinks steadily the whole time to show
nothing blocks. `COMMON_ANODE = true` matches our LED; set it to `false` for a common-cathode one.

## Wiring: tip IMU (MPU-6050 / GY-521 board)

| GY-521 pin | Nano 33 IoT pin |
|---|---|
| VCC | **3.3V** (not 5V: the Nano's 5V pin is off unless a jumper is soldered) |
| GND | GND |
| SCL | **A5** |
| SDA | **A4** |
| AD0, INT, XDA, XCL | leave unconnected (AD0 floating = address `0x68`) |

The handle IMU (LSM6DS3) is built into the Nano and already on the same A4/A5 bus at `0x6A`.

Long cable down the shaft: start on the breadboard with short jumpers. Once
that works, swap in the full ~1.2 m wire and run `i2c_scan` again. The sketches
already use the slow, more reliable 100 kHz I2C clock.

## Recording walks (`imu_logger`)

1. Upload `tests/i2c_scan`, open Serial Monitor at 115200. Expect `0x60`, `0x68`, `0x6A`.
2. Upload `imu_logger`. Keep the cane still for the first 2 s (gyro bias).
3. Type `p` + Enter and open **Tools → Serial Plotter** to watch acceleration live.
   With the cane upright and still, the axis pointing along the shaft reads about ±1 g.
   Write down which axis that is for each IMU.
4. Close the Serial Monitor/Plotter (only one program can use the port), then record:

```bash
pip3 install -r tools/requirements.txt
python3 tools/log_serial.py --label normal_walk
python3 tools/plot_session.py data/normal_walk_<timestamp>.csv
```

## Serial commands (imu_logger)

| Key | Action |
|---|---|
| `c` | Re-measure gyro bias (hold still 2 s) |
| `p` | Plotter mode (labeled accelerations) |
| `v` | CSV mode (default) |
| `h` | Print the CSV header |
| `s` | Status: which IMUs answered, grip state, read errors |

CSV columns: `t_ms`, handle `h_ax…h_gz`, tip `t_ax…t_gz`, `h_ok`, `t_ok`,
`touch` (1 = gripped), `gesture` (2 = double tap, 3 = triple tap, on the
sample where it finished), `grip` (FSR pressure 0–1023). `log_serial.py` adds
`mark` for Enter presses.

## If the tip IMU isn't found

- Swap SDA/SCL: A4 is SDA, A5 is SCL.
- Check the GY-521 power LED is on.
- `WHO_AM_I` other than `0x68` (e.g. `0x70`, `0x98`) means a clone chip. The
  sketch still uses it, but if the readings look wrong, try another MPU-6050.
- Works on short wires but not the long cable: shorten it, or twist the
  SDA and SCL wires each together with a ground wire.
- When the tip IMU drops out mid-stream, the logger prints `# tip IMU lost`
  and keeps sending handle data with `t_ok = 0`, retrying every second.
