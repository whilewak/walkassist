// WALKASSIST - simple FSR test: shows the raw grip pressure on A0.
//
// Wiring (see docs/circuit.svg): FSR leg 1 -> 3V3, FSR leg 2 -> row 16 (left half),
// jumper row 16 -> A0, 10 kOhm from row 16 to GND. The FSR has no + or -.
//
// Open the Serial Monitor at 115200. Ten times a second it prints the pressure
// (0 = no hand .. 1023 = squeezed hard), a bar, and whether that counts as a grip.
// The Nano's orange LED lights while the pressure is above the threshold.
// Tools -> Serial Plotter also works: it draws the pressure as a line.
//
// What to check:
//   - no hand: about 0-20
//   - light touch / resting hand: below 150
//   - normal grip: well above 150 (a few hundred)
//   - leaning on the cane: higher still
// If the pressure stays at 0 when you squeeze: check the jumper to A0, the
// 10 kOhm to GND and that leg 1 is on 3V3. If it sits near 1023 with no hand,
// the 10 kOhm isn't connected to GND.

const uint8_t FSR_PIN = A0;
const int THRESHOLD = 150;   // same as PRESS_THRESHOLD in cane_touch.h
const int BAR_WIDTH = 40;

int lowest = 1023, highest = 0;

void setup() {
  Serial.begin(115200);
  pinMode(LED_BUILTIN, OUTPUT);
  analogReadResolution(10);  // 0..1023
}

void loop() {
  int p = analogRead(FSR_PIN);
  lowest = min(lowest, p);
  highest = max(highest, p);
  bool gripped = p > THRESHOLD;
  digitalWrite(LED_BUILTIN, gripped ? HIGH : LOW);

  // e.g. "pressure  523  ####################                     GRIP   (min 3, max 812)"
  Serial.print("pressure ");
  if (p < 1000) Serial.print(' ');
  if (p < 100) Serial.print(' ');
  if (p < 10) Serial.print(' ');
  Serial.print(p);
  Serial.print("  ");
  int bars = (long)p * BAR_WIDTH / 1023;
  for (int i = 0; i < BAR_WIDTH; i++) Serial.print(i < bars ? '#' : ' ');
  Serial.print(gripped ? "  GRIP " : "       ");
  Serial.print("  (min ");
  Serial.print(lowest);
  Serial.print(", max ");
  Serial.print(highest);
  Serial.println(")");

  delay(100);
}
