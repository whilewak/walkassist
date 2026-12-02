#!/usr/bin/env python3
"""Replay a calibration + test 100 Hz session and plot Statistical Z-Score vs. ML Risk Score.

Usage:
    python3 tools/compare_models.py --cal data/normal_walk.csv --test data/unsteady_walk.csv
"""

import argparse
import re
from pathlib import Path

import matplotlib.pyplot as plt
import numpy as np

from extract_features import extract_file
from train_and_export import MIN_STD, stat_zscore_risk


def load_lr_from_header(header_path):
    txt = Path(header_path).read_text()
    b = float(re.search(r"LR_INTERCEPT\s*=\s*([-\d.]+)f", txt).group(1))
    w_raw = re.search(r"LR_WEIGHTS\[5\]\s*=\s*\{([^}]+)\}", txt).group(1)
    w = np.array([float(x.replace("f", "").strip()) for x in w_raw.split(",")])
    return b, w


def ml_risk(Z, b, w):
    logits = b + Z @ w
    return 100.0 / (1.0 + np.exp(-logits))


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--cal", required=True, help="Normal walk 100 Hz CSV for baseline")
    p.add_argument("--test", required=True, help="Test session 100 Hz CSV")
    p.add_argument("--model", default="firmware/libraries/WalkAssist/walkassist_model.h")
    args = p.parse_args()

    cal_rows = np.array([r[4:9] for r in extract_file(args.cal, "u", 0) if r[4] > 10.0])
    test_rows = np.array([r[4:9] for r in extract_file(args.test, "u", 0) if r[4] > 10.0])
    if len(cal_rows) < 5 or len(test_rows) == 0:
        raise SystemExit("Not enough walking windows in calibration or test CSV.")

    mu = cal_rows.mean(axis=0)
    sd = np.maximum(cal_rows.std(axis=0), MIN_STD)
    Z = np.clip((test_rows - mu) / sd, -6.0, 6.0)

    b, w = load_lr_from_header(args.model)
    s_stat = stat_zscore_risk(Z)
    s_ml = ml_risk(Z, b, w)
    t = np.arange(len(Z))

    print(
        f"Windows: {len(Z)} | Stat >30: {(s_stat>=30).mean()*100:.1f}%, >60: {(s_stat>=60).mean()*100:.1f}%"
        f" | ML >30: {(s_ml>=30).mean()*100:.1f}%, >60: {(s_ml>=60).mean()*100:.1f}%"
    )

    plt.figure(figsize=(10, 4))
    plt.axhspan(0, 30, color="green", alpha=0.08)
    plt.axhspan(30, 60, color="orange", alpha=0.08)
    plt.axhspan(60, 100, color="red", alpha=0.08)
    plt.plot(t, s_stat, label="Engine A: Statistical Z-Score", linewidth=2)
    plt.plot(t, s_ml, label="Engine B: On-Device ML (LR)", linewidth=2, linestyle="--")
    plt.ylim(0, 105)
    plt.xlabel("Walking Window (s)")
    plt.ylabel("Risk Score (0–100)")
    plt.title(f"Side-by-Side Risk Score: {Path(args.test).name}")
    plt.legend()
    plt.tight_layout()
    plt.show()


if __name__ == "__main__":
    main()
