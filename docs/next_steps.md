# Next steps to the demo (due 12/2)

## 3. Bring up the demo firmware on the cane
- [x] Set `BUZZER_PITCH` in `walkassist.ino` (750 Hz: quieter; check the alarm is still heard across a room).
- [x] Calibrate, and reach low / rising / high scores (green → amber → red).
- [ ] Tune step detection: walk 20 **cane taps**, the `steps` count should go up by 18–22.
  - steps missed → `-` lowers the strike threshold
  - extra steps → `+` raises it
  - standing and fidgeting must not add steps
- [ ] Tune drops: a drop isn't caught → `[` lowers the impact threshold; a false drop → `]`.
- [ ] Write the values that work back into the code (`p` prints them; the keys don't save them).
- [ ] Run each demo step at least once:
  - [x] calibrate → double beep + green → double tap
  - [x] unsteady → amber → red
  - [ ] double tap → "I'm OK" → green
  - [ ] drop → locator → grip to stop
  - [ ] gripped lay-down → countdown → double tap cancels
  - [ ] gripped lay-down → countdown → alarm → double tap stops

## 3b. Phone page (optional, `PHONE_PAGE` in `walkassist.ino`)
- [ ] Upload `walkassist`; the startup lines should say `phone page: join WiFi "WALKASSIST"`.
- [ ] iPhone: join WiFi `WALKASSIST` (password `walkassist`), open http://192.168.4.1 in Safari.
- [ ] Walk with the page open: the status card and chart follow the LED, and the step count is still right.
- [ ] Try I'm OK during a fall countdown, and the threshold buttons.
- [ ] Battery: WiFi drains the 9 V in a few hours, so put in a fresh one right before the demo.
- If it causes any trouble: `PHONE_PAGE = false` and demo without it.

## 4. The demo (~4–5 min)
One story: **the cane learns *your* walk, warns you before a fall, and handles what happens if you do go down.**

| # | Show | Do | They see / hear | Say |
|---|---|---|---|---|
| 1 | Intro (20 s) | Hold up the cane | Box, tip sensor, grip | "Most fall detectors call for help *after* a fall. This cane warns you *before* one, using *your own* normal walk." |
| 2 | Personal baseline (40 s) | Power on upright, hands off. Grip and walk normally ~30 s. Double tap. | Green blips → green blinking → double beep + steady green | "It's learning my stride time and how steady I normally am. Everyone walks differently." (**intelligence**) |
| 3 | Normal walking (15 s) | Walk normally | Stays green, quiet | "When I walk like myself, it stays out of the way." |
| 4 | Early warning (45 s) | Walk unsteadily (exaggerate it) | **Amber** + soft ticks at my own pace → **red** + stop-and-rest beeps | "My rhythm got irregular compared to *my* baseline. The ticks give me a pace; red means stop and rest." |
| 5 | "I'm OK" (10 s) | Stop, double tap the grip | Back to green | The grip is an input for gestures, not just holding. |
| 6 | Dropped cane (20 s) | Let go so it falls | Yellow blinking + locator chirps; grip to stop | "I let go *before* it hit, so it's not a fall: it helps me find the cane." |
| 7 | Fall (40 s) | Stand it up 1 s. Kneel, keep pressing the grip, lay it flat, stay still. | Red flashing countdown, beeps speeding up | "I'm holding it and it's on the floor: that's a fall. I get 15 s to say I'm OK." Double tap cancels. |
| 8 | Alarm (25 s) | Stand it up 1 s, repeat the fall, let it run out | Two-tone siren | "If I can't respond, it alarms to get attention." Double tap stops. |
| 9 | Wrap-up (15 s) | — | — | Inputs: motion + grip pressure. Outputs: light + sound. All on the cane; the phone page is optional. |

Point out the difference between steps 6–8: **grip + motion together** tell a fall from a drop from a parked cane.

**Fall trigger:** the cane must be in the normal state (green / amber / red), stood upright ≥ 1 s first, then lie
flat (> 60°) and still for 1.5 s **with the palm pressing the grip**. If nothing happens, check the status line:
`ACTIVE`, `tilt` > 60, `grip ... held`.

**Recovery during the demo:** `x` reset to normal, `r` re-calibrate, or power cycle (then re-calibrate, 30 s).

**Phone page (optional):** hold up the iPhone during steps 4–8. The big status card and the score chart
make the risk score visible, and the full-screen red alert shows the fall countdown. Its I'm OK button
works like a double tap.

**Optional:** show the Serial Monitor on a laptop / projector so the audience sees the score and event lines
(`v` turns off the status line so only events show). Tape the USB cable down.

## 5. Rehearse and record
- [ ] Run the demo script twice in a row without a restart.
- [ ] Record the **1-minute video**: calibration (sped up) → normal → amber → red → drop → locator → fall →
      countdown → alarm. One line of on-screen text per step; make sure the buzzer is audible.
- [ ] Make a **one-slide handout**:
  - two input modalities: motion + grip pressure
  - two output modalities: light + sound
  - intelligence: a personal baseline
  - beyond the screen
  - useful and novel

## 6. Wrap up
- [ ] Commit the tuned thresholds and `BUZZER_PITCH`.
- [ ] Fresh 9 V in the cane, plus **spare 9 V batteries** (check: ≥ 9 V on the multimeter).
- [ ] Charge the laptop; bring the USB cable.

## Skipped / optional
- Saving the baseline to flash (the demo re-learns it at power-on).
- Updating the proposal slides (FSR instead of the touch sensor, no vibration motor, passive buzzer, breadboard, box).
