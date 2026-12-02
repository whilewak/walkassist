# WALKASSIST — Complete Usage & Operations Guide (`USAGE.md`)

This guide explains how to set up, run, benchmark, tune, and troubleshoot every firmware sketch and Python script in the `walkassist` repository—covering both the **existing statistical mean/variance z-score engine** and the **side-by-side on-device ML pipeline** documented in [`INTELLIGENCE.md`](INTELLIGENCE.md).

---

## Quick-Reference Cheat Sheet (End-to-End)

```bash
# 1. Install Python dependencies (once)
pip3 install -r tools/requirements.txt

# 2. Flash the 100 Hz raw logger & record labeled sessions (Path A - recommended)
tools/arduino.sh upload firmware/imu_logger
python3 tools/log_serial.py --label normal_walk
python3 tools/log_serial.py --label unsteady_walk
python3 tools/plot_session.py data/normal_walk_*.csv

# 3. Extract 1 Hz 5-feature windows into data/gait_dataset.csv
python3 tools/extract_features.py data/normal_walk_*.csv --user sharabh --label 0
python3 tools/extract_features.py data/unsteady_walk_*.csv --user sharabh --label 1

# 4. Train ML models, benchmark side-by-side vs. Statistical Z-Score, & export C++ header
python3 tools/train_and_export.py --data data/gait_dataset.csv

# 5. Replay & visually compare Statistical vs. ML risk scores offline
python3 tools/compare_models.py --cal data/normal_walk_*.csv --test data/unsteady_walk_*.csv

# 6. Flash the main firmware & open live Serial Monitor (115200 baud)
tools/arduino.sh upload firmware/walkassist
tools/arduino.sh monitor
```

---

## 1. Environment & Dependency Setup

### 1.1 Arduino Toolchain (`arduino-cli` or Arduino IDE)
- **Board**: **Arduino Nano 33 IoT** (`arduino:samd:nano_33_iot`).
- **Board Package**: Install **Arduino SAMD Boards** via `arduino-cli core install arduino:samd` or the Arduino IDE Boards Manager.
- **External Libraries**: **None required.** All IMU, FSR, output, and intelligence drivers live in [`firmware/libraries/WalkAssist/`](firmware/libraries/WalkAssist/).

Using [`tools/arduino.sh`](tools/arduino.sh) from the repo root:
```bash
tools/arduino.sh boards                       # List connected boards
tools/arduino.sh port                         # Print auto-detected Nano 33 IoT port
tools/arduino.sh compile firmware/walkassist  # Compile only
tools/arduino.sh upload firmware/walkassist   # Compile + upload
tools/arduino.sh monitor                      # Open 115200 baud Serial Monitor
```
If using the **Arduino IDE** instead of `tools/arduino.sh`, copy or symlink `firmware/libraries/WalkAssist` into `~/Documents/Arduino/libraries/WalkAssist`.

### 1.2 Python Environment
Install all Python dependencies listed in [`tools/requirements.txt`](tools/requirements.txt):
```bash
pip3 install -r tools/requirements.txt
```
This installs:
- `pyserial` (used by `log_serial.py`, `log_gait_features.py`)
- `matplotlib` (used by `plot_session.py`, `compare_models.py`)
- `numpy` (used by `plot_session.py`, `train_and_export.py`, `compare_models.py`)
- `pandas` & `scikit-learn` (used by `train_and_export.py`)

> **Note:** [`tools/extract_features.py`](tools/extract_features.py) uses Python's standard library (`csv`, `math`, `argparse`) only, so it runs even in minimal Python environments without `pandas` or `scikit-learn`.

### 1.3 Serial Port Detection & Overrides
Both `tools/arduino.sh` and the Python loggers auto-detect the Nano 33 IoT by USB Vendor ID (`0x2341`). If auto-detection fails or multiple boards are plugged in, pass the port explicitly:
- **Linux**: `/dev/ttyACM0` (or `/dev/ttyUSB0`)
- **macOS**: `/dev/cu.usbmodem14101` (check `ls /dev/cu.usbmodem*`)
- **Windows**: `COM4` (check Device Manager)

```bash
PORT=/dev/ttyACM0 tools/arduino.sh upload firmware/walkassist
python3 tools/log_serial.py --label normal_walk --port /dev/ttyACM0
python3 tools/log_gait_features.py --user sharabh --label 0 --port /dev/ttyACM0
```

---

## 2. Pre-Flight Hardware & Bench Check Sketches

Run these diagnostic sketches (via `tools/arduino.sh upload <sketch>` then `tools/arduino.sh monitor`) before collecting walking data:

| Sketch | Purpose | What to Check |
|---|---|---|
| [`firmware/i2c_scan`](firmware/i2c_scan/i2c_scan.ino) | Verify I2C bus wiring (`A4`/`A5`) | Expect `0x60` (crypto), `0x68` (tip MPU-6050), `0x6A` (handle LSM6DS3). |
| [`firmware/fsr_test`](firmware/fsr_test/fsr_test.ino) | Raw FSR pressure on `A0` | ~0 when untouched; `GRIP` triggers above `150`. |
| [`firmware/touch_test`](firmware/touch_test/touch_test.ino) | FSR hysteresis & tap gestures | Verify resting hand < `100`, normal grip > `150`, double/triple taps register, 2-min hold stays `pressed`. |
| [`firmware/led_test`](firmware/led_test/led_test.ino) | Common-anode RGB LED (`D5/D6/D9`) | Cycles red, green, blue, white, amber, off (1 s each). |
| [`firmware/passive_buzzer_test`](firmware/passive_buzzer_test/passive_buzzer_test.ino) | Passive buzzer (`D4` via S8050) | Frequency sweep to find loudest pitch; update `BUZZER_PITCH` in `walkassist.ino`. |
| [`firmware/output_test`](firmware/output_test/output_test.ino) | All `CaneOutput` cues | Type `d` + Enter for full demo, or single keys for individual cues. |

### Checking Shaft Pitch & Roll Axes
1. Flash `firmware/imu_logger` and open the Serial Monitor/Plotter at `115200`.
2. Keep the cane upright and still for 2 s (startup gyro bias calibration).
3. Send `p` + Enter to switch to plotter mode; check which handle axis reads `±1.0 g` (vertical/shaft axis) and which gyro axis (`h_gx` vs `h_gy` vs `h_gz`) spikes during forward cane swing (`pitchAxis`) vs. side-to-side tilt (`rollAxis`).
4. By default, [`gait_features.h`](firmware/libraries/WalkAssist/gait_features.h) uses `pitchAxis = 1` (`gy`) and `rollAxis = 0` (`gx`). If your Nano is mounted rotated 90°, update `pitchAxis`/`rollAxis` in `GaitExtractorConfig` (or pass `--pitch-col` / `--roll-col` to `extract_features.py`).

---

## 3. Data Collection (Two Side-by-Side Paths)

Both data-collection paths produce the **exact same 10-column schema** in `data/gait_dataset.csv` and can be mixed freely.

### Label Convention & Recommended Protocol
| `--label` | Meaning | How to Record | Recommended Duration |
|---|---|---|---|
| `0` | **Normal** | Natural steady walking while gripping the cane | **2–5 min** per user (required for baseline normalization) |
| `1` | **Unsteady / Sway** | Irregular rhythm, knee brace/ankle weight, exaggerated side-to-side sway | **60–90 s** per user |
| `2` | **Fatigue / Shuffling** | Slow pace, short/low cane swing, dragging tip | **60–90 s** per user |
| `3` | **Stumble / Slip** | Safe simulated stumble or lateral tip slip on a mat | **45–60 s** per user (repeat several events) |

> **Multi-User Tip:** Record all 4 labels for **at least 2 users** (e.g., `sharabh` and `kyle`) so `train_and_export.py` can run Leave-One-User-Out cross-validation.

---

### Path A — Raw 100 Hz Logging + Offline Feature Extraction (Recommended)
Use Path A when you want full 100 Hz dual-IMU waveforms for plotting (`plot_session.py`) and offline side-by-side replay (`compare_models.py`).

1. **Flash `imu_logger`**:
   ```bash
   tools/arduino.sh upload firmware/imu_logger
   ```
   Serial commands available inside `imu_logger` (115200 baud):
   - `c`: Re-measure 2 s gyro bias (hold cane still).
   - `h`: Reprint the CSV header.
   - `p`: Switch to Serial Plotter mode (accelerations + grip).
   - `v`: Switch back to CSV mode (default).
   - `s`: Print IMU `WHO_AM_I`, grip status, tip read errors, and late sample count.

2. **Record a session with [`tools/log_serial.py`](tools/log_serial.py)**:
   ```bash
   python3 tools/log_serial.py --label normal_walk
   # Optional flags: --port /dev/ttyACM0 --out data
   ```
   - Press **Enter** while recording to drop an incremental marker (`mark = 1, 2, ...`, e.g., at the exact moment of a stumble or cane drop).
   - Press **Ctrl+C** to stop. Saves to `data/<label>_<YYYYmmdd-HHMMSS>.csv`.
   - **19-column raw CSV schema**:
     `t_ms,h_ax,h_ay,h_az,h_gx,h_gy,h_gz,t_ax,t_ay,t_az,t_gx,t_gy,t_gz,h_ok,t_ok,touch,gesture,grip,mark`

3. **Inspect the recording with [`tools/plot_session.py`](tools/plot_session.py)**:
   ```bash
   python3 tools/plot_session.py data/normal_walk_20261201-170000.csv
   ```
   Plots 5 synchronized panels: handle accel, handle gyro, tip accel, tip gyro, and grip (`touch`, `grip` pressure, gestures, and Enter markers).

4. **Extract 1 Hz 5-feature windows with [`tools/extract_features.py`](tools/extract_features.py)**:
   ```bash
   python3 tools/extract_features.py data/normal_walk_*.csv --user sharabh --label 0
   python3 tools/extract_features.py data/unsteady_*.csv    --user sharabh --label 1
   python3 tools/extract_features.py data/fatigue_*.csv     --user sharabh --label 2
   python3 tools/extract_features.py data/stumble_*.csv     --user sharabh --label 3
   ```
   - **Flags**:
     - `files`: One or more raw 100 Hz CSV files (positional, supports shell globs).
     - `--user` *(required)*: Participant name (e.g., `sharabh`).
     - `--label` *(required)*: `0`, `1`, `2`, or `3`.
     - `--out` *(default: `data/gait_dataset.csv`)*: Output CSV path (appends if file exists).
     - `--pitch-col` *(default: `h_gy`)* / `--roll-col` *(default: `h_gx`)*: Handle gyro columns if cane mounting differs.
   - Only windows where `touch == 1` (cane gripped) are appended.

---

### Path B — Direct 1 Hz Feature Streaming (Fastest)
Use Path B when you only need the ML training dataset and want zero post-processing.

1. **Flash [`firmware/ml_data_collector`](firmware/ml_data_collector/ml_data_collector.ino)**:
   ```bash
   tools/arduino.sh upload firmware/ml_data_collector
   ```
   It runs [`gait_features.h`](firmware/libraries/WalkAssist/gait_features.h) on-device at 100 Hz and prints 1 row/second:
   `gripped,grip_pressure,cadence,stride_var,swing_amp,lateral_sway,peak_jolt,t_ok`
   (Serial commands: `c` = re-measure 2 s gyro bias, `h` = reprint CSV header.)

2. **Log trials with [`tools/log_gait_features.py`](tools/log_gait_features.py)**:
   ```bash
   python3 tools/log_gait_features.py --user sharabh --label 0 --seconds 120
   python3 tools/log_gait_features.py --user sharabh --label 1 --seconds 90
   python3 tools/log_gait_features.py --user sharabh --label 2 --seconds 90
   python3 tools/log_gait_features.py --user sharabh --label 3 --seconds 60
   ```
   - **Flags**: `--user` *(required)*, `--label` *(required: `0|1|2|3`)*, `--seconds` *(default: `90`)*, `--port` *(auto-detected if omitted)*, `--out` *(default: `data/gait_dataset.csv`)*.
   - Filters out ungripped rows (`gripped == 0`) and prints live feature summaries every second.

### `data/gait_dataset.csv` Schema (10 Columns)
`user,label,gripped,grip_pressure,cadence,stride_var,swing_amp,lateral_sway,peak_jolt,t_ok`

---

## 4. Training, Side-by-Side Benchmarking & C++ Export

Run [`tools/train_and_export.py`](tools/train_and_export.py) once `data/gait_dataset.csv` has labeled data:
```bash
python3 tools/train_and_export.py --data data/gait_dataset.csv
# Optional: --out firmware/libraries/WalkAssist/walkassist_model.h
```

### What It Does
1. **Filters & Normalizes**: Drops stationary windows (`cadence <= 10.0`). For each user, computes mean and std over their own `label == 0` windows, applies the same minimum std floors (`[2.0, 5.0, 3.0, 2.0, 0.05]`) as `GaitBaseline` in `gait_features.h`, and clips z-scores to `[-6.0, 6.0]`.
2. **Side-by-Side Leave-One-User-Out (LOUO) Benchmark** *(when ≥ 2 users are present)*:
   - **Engine A (Statistical Z-Score)**: Evaluates `stat_zscore_risk(Z)` (weighted z-score formula) and reports ROC-AUC for binary risk (`label > 0`).
   - **Engine B (On-Device ML)**: Trains `LogisticRegression(class_weight="balanced", C=1.0)` on the other users, reports its ROC-AUC on the held-out user, and trains a `DecisionTreeClassifier(max_depth=3, min_samples_leaf=4, class_weight="balanced")` printing a 4-class confusion matrix and per-class precision/recall/F1 (`Stable`, `Unsteady`, `Fatigue`, `Stumble_Slip`).
3. **Final Training & C++ Export**:
   - Fits both `LogisticRegression` and `DecisionTreeClassifier` on the full dataset.
   - Overwrites [`firmware/libraries/WalkAssist/walkassist_model.h`](firmware/libraries/WalkAssist/walkassist_model.h), setting `#define WALKASSIST_MODEL_TRAINED 1` and writing `LR_INTERCEPT`, `LR_WEIGHTS[5]`, `computeRiskScore(z)`, and `classifyGaitState(z)`.

---

## 5. Offline Side-by-Side Model Comparison

Use [`tools/compare_models.py`](tools/compare_models.py) to replay any raw 100 Hz session CSV against a normal-walk calibration CSV and compare **Engine A (Statistical Z-Score)** vs. **Engine B (On-Device ML)** before flashing:

```bash
python3 tools/compare_models.py \
  --cal data/normal_walk_20261201-170000.csv \
  --test data/unsteady_walk_20261201-170500.csv
# Optional: --model firmware/libraries/WalkAssist/walkassist_model.h
```

### Interpreting the Output
- **Console summary**: Prints total walking windows and percentage of time each engine spent in Amber/Red (`>30`) and Red (`>60`):
  - On a **normal walk** `--test`, both `>30` and `>60` should be near **0%**.
  - On an **unsteady/fatigue/stumble** `--test`, both engines should rise cleanly into the Amber (`30–60`) or Red (`>60`) zones.
- **Matplotlib plot**: Overlays `Engine A: Statistical Z-Score` (solid) and `Engine B: On-Device ML (LR)` (dashed) across Green (`0–30`), Amber (`30–60`), and Red (`60–100`) bands. It reads `LR_INTERCEPT` and `LR_WEIGHTS` directly from `walkassist_model.h`.

---

## 6. Running & Tuning the Main Firmware (`firmware/walkassist`)

### 6.1 Compile, Upload & Monitor
```bash
tools/arduino.sh upload firmware/walkassist
tools/arduino.sh monitor
```
*(Before training, `walkassist` compiles with the safe clinical-prior stub in `walkassist_model.h` where `WALKASSIST_MODEL_TRAINED == 0`. After running `train_and_export.py`, simply re-upload `firmware/walkassist` to deploy the trained weights.)*

### 6.2 Live Operation Flow
1. **Startup (2 s)**: Keep cane still and upright. LED is **white** while measuring gyro bias, then **blue** (`WAIT`).
2. **Calibration**: Grip the cane and walk normally for `30 s` (`DEMO_CALIBRATE_MS`, or `300000` ms = 5 min for real use). LED blinks **blue**. Both `CaneBrain`'s per-step baseline and `GaitBaseline`'s 5-feature `(mean, std)` are learned simultaneously.
3. **Confirm**: Cane plays a double beep and turns **green** (`CONFIRM`). **Double tap** the FSR grip to accept (`ACTIVE`), or **triple tap** to re-calibrate. (Auto-accepts after 30 s if no tap.)
4. **Active Monitoring (`ACTIVE`)**:
   - **Green**: Stable walking (`score < 30`). When both engines are `< 25` and `mlState == STABLE`, `GaitBaseline` slowly adapts (`alpha = 0.02`).
   - **Amber** (`30–59`, hysteresis off at `< 20`):
     - Unsteady gait → amber LED + soft rhythm ticks at your baseline cadence.
     - Fatigue (`fatigue_` or `mlState == FATIGUE`) → amber LED + slow double "rest" beeps.
     - ML Stumble/Slip (`mlState == STUMBLE` in `ML` or `HYBRID` mode) → one-shot near-fall triple beep + 800 ms amber flash + increments `stumbles`.
   - **Red** (`>= 60` sustained for `8 s`, hysteresis off at `< 40`): Red LED + "stop and rest" beeps. Double tap = "I'm OK" (resets both `stat` and `ml` scores to 0).
5. **Deterministic Fall & Drop Safety (100 Hz)**:
   - **Dropped** (released before impact, lies flat & still): White blinking + locator chirps until gripped.
   - **Re-grip Wait** (grip lost at impact, lies flat & still): Waits `5 s` for re-grip → logs stumble if re-gripped, else enters `FALL_COUNTDOWN`.
   - **Fall Countdown** (held through impact, lies flat & still): `15 s` accelerating countdown + red flash; **double tap** cancels, otherwise `FALL_ALARM` siren.
   - **Parked** (laid down gently without impact): LED off, silent until gripped.

### 6.3 Serial Monitor Commands (`115200` baud, key + Enter)
| Key | Action |
|---|---|
| `m` | Cycle scoring mode: **`STAT`** (mean/variance only) → **`ML`** (Logistic Regression + Decision Tree only) → **`HYBRID`** (conservative `max(stat, ml)` + ML stumble/fatigue) |
| `v` | Toggle 1-second status line on/off |
| `r` | Start re-calibration immediately |
| `x` | Reset state to `ACTIVE` (if calibrated) or `WAIT` and zero both scores |
| `+` / `-` | Raise / lower step strike threshold (`strikeG`, default `1.80 g`) |
| `]` / `[` | Raise / lower fall impact threshold (`impactG`, default `2.50 g`) |
| `p` | Print current thresholds, scoring mode, and whether ML model is `trained` or `stub` |
| `?` | Print command help |

### 6.4 Reading the 1-Second Status Line
Example in `ACTIVE` state:
```text
ACTIVE | green | mode HYBRID | stat 4 ml 16 (STABLE) | walking | steps 24 | stride 602 ms cv 0.03 (base 600 ms cv 0.03) | tilt 4 | grip 412 held | tip ok
```
- `mode HYBRID | stat 4 ml 16 (STABLE)`: Shows both engines side-by-side (`score()` = 4, `mlScore()` = 16, `classifyGaitState()` = `STABLE`).
- `tip ok` vs `tip MISSING`: Indicates whether the tip MPU-6050 is responding or `CaneBrain` / `GaitFeatureExtractor` has fallen back to the handle LSM6DS3.

### 6.5 Key Compile-Time Tuning Constants
- [`firmware/walkassist/walkassist.ino`](firmware/walkassist/walkassist.ino): `DEMO_CALIBRATE_MS` (`30000` demo vs `300000` 5-min), `BUZZER_PITCH` (`2700` Hz), `I2C_CLOCK_HZ` (`100000`, lower to `50000` if long tip cable drops reads).
- [`firmware/libraries/WalkAssist/cane_touch.h`](firmware/libraries/WalkAssist/cane_touch.h): `PRESS_THRESHOLD` (`150`), `RELEASE_THRESHOLD` (`100`).
- [`firmware/libraries/WalkAssist/gait_features.h`](firmware/libraries/WalkAssist/gait_features.h): `pitchAxis` (`1`), `rollAxis` (`0`) in `GaitExtractorConfig`.

---

## 7. Troubleshooting

| Symptom / Error | Cause | Fix |
|---|---|---|
| `No Arduino found` / port busy | Serial Monitor or another Python logger holds the port, or charge-only USB cable | Close Arduino Serial Monitor / other terminals, use a data USB cable, or pass `--port` / `PORT=...`. |
| `tip IMU lost` / `tip MISSING` | Loose jumper or capacitance on ~1.2 m I2C cable | Run `i2c_scan`; twist SDA/SCL with GND, solder one continuous 4-wire run, or lower `I2C_CLOCK_HZ` to `50000`. Both engines automatically fall back to the handle IMU. |
| `ModuleNotFoundError: No module named 'pandas'` (or `sklearn`) | Python ML dependencies not installed yet | Run `pip3 install -r tools/requirements.txt`. (`extract_features.py` works without them.) |
| `ValueError: User '...' needs at least 5 normal walking rows.` | Missing or too-short `--label 0` recording for that user, or `cadence <= 10.0` (cane wasn't gripped/walking) | Record ≥ 30 s of normal walking (`--label 0`) with the FSR gripped (`touch == 1`) and `strikeG` low enough to detect steps. |
| `Not enough walking windows in calibration or test CSV.` | `compare_models.py` found `< 5` gripped walking windows in `--cal` or `0` in `--test` | Check that `touch == 1` in the CSV and steps are being detected (`t_az` or `h_az` crossing strike threshold). |
| `swing_amp` and `lateral_sway` look swapped | Nano 33 IoT mounted 90° rotated on the shaft | Swap `pitchAxis` / `rollAxis` in `GaitExtractorConfig` (`gait_features.h`), or pass `--pitch-col` / `--roll-col` to `extract_features.py`. |
| False alarms while carrying or parking the cane | FSR threshold too low (`PRESS_THRESHOLD = 150`) or loose grip | Run `touch_test` and raise `PRESS_THRESHOLD` / `RELEASE_THRESHOLD` in `cane_touch.h` so resting/carrying never triggers `gripped`. |
| `ML model stub` shown in `p` settings | `walkassist_model.h` has not been overwritten by `train_and_export.py` yet | Safe to test with! Once you collect data and run `tools/train_and_export.py`, `WALKASSIST_MODEL_TRAINED` becomes `1`; re-upload `walkassist`. |
