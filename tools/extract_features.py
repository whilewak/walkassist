#!/usr/bin/env python3
"""Replay raw 100 Hz imu_logger CSVs through the exact gait_features.h math
and append 1 s feature windows to data/gait_dataset.csv.

Usage:
    python3 tools/extract_features.py data/normal_walk_*.csv --user sharabh --label 0
    python3 tools/extract_features.py data/unsteady_*.csv --user sharabh --label 1
"""

import argparse
import csv
import math
from pathlib import Path

WINDOW_SAMPLES = 100
MAX_STRIKES = 6
MIN_STRIKE_MS = 300
MAX_STRIDE_MS = 2500
TIP_STRIKE_G = 1.8
TIP_REARM_G = 1.3
HANDLE_SCALE = 0.6

COLUMNS = [
    "user", "label", "gripped", "grip_pressure",
    "cadence", "stride_var", "swing_amp", "lateral_sway", "peak_jolt", "t_ok",
]


class PyGaitFeatureExtractor:
    """Bit-faithful Python mirror of GaitFeatureExtractor in gait_features.h."""

    def __init__(self, pitch_col="h_gy", roll_col="h_gx"):
        self.pitch_col = pitch_col
        self.roll_col = roll_col
        self.reset_window()
        self.strike_times = []
        self.last_strike_ms = 0
        self.strike_armed = True

    def reset_window(self):
        self.sample_count = 0
        self.sum_pitch_sq = 0.0
        self.sum_roll_sq = 0.0
        self.max_jolt = 0.0

    def update(self, row):
        now = float(row["t_ms"])
        h_ok = int(float(row.get("h_ok", 1))) == 1
        t_ok = int(float(row.get("t_ok", 0))) == 1

        if h_ok:
            h_ax, h_ay, h_az = float(row["h_ax"]), float(row["h_ay"]), float(row["h_az"])
            h_mag = math.sqrt(h_ax * h_ax + h_ay * h_ay + h_az * h_az)
        else:
            h_mag = 1.0

        if t_ok:
            t_ax, t_ay, t_az = float(row["t_ax"]), float(row["t_ay"]), float(row["t_az"])
            t_mag = math.sqrt(t_ax * t_ax + t_ay * t_ay + t_az * t_az)
        else:
            t_mag = 1.0

        jolt = abs(h_mag - 1.0) if h_ok else 0.0
        if t_ok:
            jolt = max(jolt, abs(t_mag - 1.0))
        self.max_jolt = max(self.max_jolt, jolt)

        if h_ok:
            p = float(row[self.pitch_col])
            r = float(row[self.roll_col])
            self.sum_pitch_sq += p * p
            self.sum_roll_sq += r * r

        if t_ok or h_ok:
            a_mag = t_mag if t_ok else h_mag
            thr = TIP_STRIKE_G if t_ok else 1.0 + (TIP_STRIKE_G - 1.0) * HANDLE_SCALE
            rearm = TIP_REARM_G if t_ok else 1.0 + (TIP_REARM_G - 1.0) * HANDLE_SCALE
            if a_mag < rearm:
                self.strike_armed = True
            if self.strike_armed and a_mag > thr and (
                not self.strike_times or (now - self.last_strike_ms) >= MIN_STRIKE_MS
            ):
                self.strike_armed = False
                self.last_strike_ms = now
                self.strike_times.append(now)
                if len(self.strike_times) > MAX_STRIKES:
                    self.strike_times.pop(0)

        self.sample_count += 1
        if self.sample_count < WINDOW_SAMPLES:
            return None

        cadence, stride_var = 0.0, 0.0
        intervals = []
        if len(self.strike_times) >= 2 and (now - self.last_strike_ms < 3000):
            for i in range(len(self.strike_times) - 1):
                dt = self.strike_times[i + 1] - self.strike_times[i]
                if MIN_STRIKE_MS <= dt <= MAX_STRIDE_MS:
                    intervals.append(dt)
        if intervals:
            mean_dt = sum(intervals) / len(intervals)
            cadence = 60000.0 / mean_dt
            if len(intervals) >= 2:
                var = sum((x - mean_dt) ** 2 for x in intervals) / len(intervals)
                stride_var = math.sqrt(var)

        feats = [
            round(cadence, 3),
            round(stride_var, 3),
            round(math.sqrt(self.sum_pitch_sq / self.sample_count), 3),
            round(math.sqrt(self.sum_roll_sq / self.sample_count), 3),
            round(self.max_jolt, 3),
        ]
        self.reset_window()
        return feats


def extract_file(csv_path, user, label, pitch_col="h_gy", roll_col="h_gx"):
    ext = PyGaitFeatureExtractor(pitch_col=pitch_col, roll_col=roll_col)
    out_rows = []
    with open(csv_path, "r", newline="") as f:
        lines = (line for line in f if line.strip() and not line.lstrip().startswith("#"))
        reader = csv.DictReader(lines)
        for row in reader:
            feats = ext.update(row)
            if feats is not None:
                gripped = int(float(row.get("touch", 1)))
                grip_p = float(row.get("grip", 0))
                t_ok = int(float(row.get("t_ok", 0)))
                if gripped == 1:
                    out_rows.append([user, label, gripped, grip_p] + feats + [t_ok])
    return out_rows


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("files", nargs="+", help="Raw 100 Hz CSV files from imu_logger")
    parser.add_argument("--user", required=True)
    parser.add_argument("--label", type=int, required=True, choices=[0, 1, 2, 3])
    parser.add_argument("--out", default="data/gait_dataset.csv")
    parser.add_argument("--pitch-col", default="h_gy")
    parser.add_argument("--roll-col", default="h_gx")
    args = parser.parse_args()

    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    file_exists = out_path.is_file() and out_path.stat().st_size > 0

    total = 0
    with open(out_path, "a", newline="") as f:
        w = csv.writer(f)
        if not file_exists:
            w.writerow(COLUMNS)
        for fp in args.files:
            rows = extract_file(fp, args.user, args.label, args.pitch_col, args.roll_col)
            w.writerows(rows)
            total += len(rows)
            print(f"{fp}: extracted {len(rows)} gripped windows")
    print(f"Total appended to {out_path}: {total}")


if __name__ == "__main__":
    main()
