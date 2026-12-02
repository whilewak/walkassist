#!/usr/bin/env python3
"""Record 1 Hz gait feature windows from ml_data_collector.ino to data/gait_dataset.csv.

Usage:
    python3 tools/log_gait_features.py --user sharabh --label 0 --seconds 120
    python3 tools/log_gait_features.py --user kyle --label 1 --seconds 60
"""

import argparse
import csv
import sys
import time
from pathlib import Path

import serial
from serial.tools import list_ports

ARDUINO_VID = 0x2341
COLUMNS = [
    "user", "label", "gripped", "grip_pressure",
    "cadence", "stride_var", "swing_amp", "lateral_sway", "peak_jolt", "t_ok",
]


def find_port():
    ports = list(list_ports.comports())
    for p in ports:
        if p.vid == ARDUINO_VID:
            return p.device
    names = ", ".join(p.device for p in ports) or "none"
    sys.exit(f"No Arduino found. Ports seen: {names}. Pass --port.")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", help="Serial port (auto-detected if omitted)")
    parser.add_argument("--user", required=True, help="Participant name, e.g. sharabh or kyle")
    parser.add_argument("--label", type=int, required=True, choices=[0, 1, 2, 3],
                        help="0=Normal, 1=Unsteady/Sway, 2=Fatigue/Shuffling, 3=Stumble/Slip")
    parser.add_argument("--seconds", type=int, default=90, help="Recording duration (s)")
    parser.add_argument("--out", default="data/gait_dataset.csv")
    args = parser.parse_args()

    port = args.port or find_port()
    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    file_exists = out_path.is_file() and out_path.stat().st_size > 0

    ser = serial.Serial(port, 115200, timeout=2)
    time.sleep(2)
    ser.reset_input_buffer()

    print(f"Recording user={args.user}, label={args.label} for {args.seconds}s on {port}... Start walking!")
    start = time.time()
    rows = 0

    try:
        with open(out_path, "a", newline="") as f:
            writer = csv.writer(f)
            if not file_exists:
                writer.writerow(COLUMNS)
            while time.time() - start < args.seconds:
                line = ser.readline().decode("utf-8", errors="ignore").strip()
                if not line or line.startswith("#") or line.startswith("gripped,"):
                    continue
                parts = line.split(",")
                if len(parts) != 8:
                    continue
                try:
                    vals = [float(p) for p in parts]
                    if int(vals[0]) == 1:  # keep gripped windows only
                        writer.writerow([args.user, args.label] + vals)
                        rows += 1
                        print(f"[{rows:03d}] cad={vals[2]:.1f} var={vals[3]:.1f} "
                              f"swg={vals[4]:.1f} swy={vals[5]:.1f} jolt={vals[6]:.2f} tip={int(vals[7])}")
                except ValueError:
                    continue
    except KeyboardInterrupt:
        pass
    finally:
        ser.close()

    print(f"Done. Saved {rows} gripped windows to {out_path}.")


if __name__ == "__main__":
    main()
