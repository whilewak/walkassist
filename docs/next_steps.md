# Next steps to the demo (due 12/2)

## 2. Assemble everything (~1 h)
- [x] Wire every part onto the breadboard at once: both IMUs, FSR, LED, buzzer, 9 V.
- [x] Run `system_test` with everything connected (catches loose grounds and shared-wire problems); all 10 checks should PASS.
- [ ] Zip-tie the box to the cane, stick the breadboard against the top wall, battery in its bay.
- [x] Mount the tip IMU **rigidly**, 10–15 cm above the rubber tip; cable in through the bottom hole, over the battery.
- [x] FSR under one layer of tape where the palm presses hardest.

## 3. Bring up the demo firmware on the cane (~30–60 min)
- [ ] Find the buzzer's loudest pitch with `output_test`'s `[` `]` keys; set `BUZZER_PITCH` in `walkassist.ino`.
- [ ] Upload `walkassist` and watch the Serial Monitor status line while walking:
  - steps missed → `-` lowers the strike threshold
  - extra steps → `+` raises it
  - a drop isn't caught → `[` lowers the impact threshold
- [ ] Write the values that work back into the code (the keys don't save them).
- [ ] Run each demo step at least once:
  - [ ] calibrate → double beep + green → double tap
  - [ ] unsteady → amber → red
  - [ ] drop → locator
  - [ ] gripped lay-down → countdown → alarm
- Optional: record walks with `tools/log_serial.py`, only if tuning gets stuck.

## 4. Rehearse and record (~1 h)
- [ ] Run the demo script several times in a row (stand the cane upright for a second between the drop and the fall).
- [ ] Record the **1-minute video**.
- [ ] Make a **one-slide handout**:
  - two input modalities: motion + grip pressure
  - two output modalities: light + sound
  - intelligence: a personal baseline
  - beyond the screen
  - useful and novel

## 5. Wrap up
- [ ] Commit the tuned thresholds and `BUZZER_PITCH`.
- [ ] Bring **spare 9 V batteries**.

## Skipped / optional
- WiFi phone page.
- Saving the baseline to flash (the demo re-learns it at power-on).
