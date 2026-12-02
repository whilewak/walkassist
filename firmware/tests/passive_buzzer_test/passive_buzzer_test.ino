// WALKASSIST - passive buzzer test.
//
// A passive buzzer has no built-in oscillator: it only clicks on a steady
// voltage, so the Nano has to play a tone (a square wave) on D4. Same wiring as
// the active buzzer (see docs/circuit.svg), S8050 flat side facing you, legs E-B-C:
//   E -> GND (right),  B -> 1 kOhm -> D4,  C -> buzzer -,  buzzer + -> 3V3 strip (top row).
//
// Open the Serial Monitor at 115200. It repeats three parts:
//   1. Sweep: 500 Hz to 5000 Hz in 250 Hz steps. Note which frequency is
//      loudest: that's the buzzer's sweet spot (often around 2-4 kHz).
//   2. Cue preview: how the cane's sounds could differ by pitch, not just timing.
//   3. A few seconds of silence.
// Type a number + Enter (e.g. 2700) to hold that frequency for 2 s.
//
// Silent? The orange LED still blinks with each tone, so you can tell a wiring
// problem from a code problem: E and C swapped, or the buzzer in backwards.

const uint8_t BUZZER_PIN = 4;

void play(uint16_t hz, uint16_t ms) {
  digitalWrite(LED_BUILTIN, HIGH);
  tone(BUZZER_PIN, hz);
  delay(ms);
  noTone(BUZZER_PIN);
  digitalWrite(LED_BUILTIN, LOW);
}

void checkSerial() {
  if (!Serial.available()) return;
  long hz = Serial.parseInt();
  while (Serial.available()) Serial.read();
  if (hz >= 100 && hz <= 10000) {
    Serial.print("holding ");
    Serial.print(hz);
    Serial.println(" Hz for 2 s");
    play(hz, 2000);
  }
}

void pause(uint16_t ms) {
  uint32_t end = millis() + ms;
  while ((int32_t)(millis() - end) < 0) checkSerial();
}

void setup() {
  Serial.begin(115200);
  Serial.setTimeout(50);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
}

void loop() {
  Serial.println("--- 1. sweep: which frequency is loudest? ---");
  for (uint16_t hz = 500; hz <= 5000; hz += 250) {
    Serial.print(hz);
    Serial.println(" Hz");
    play(hz, 300);
    pause(150);
  }
  pause(1000);

  Serial.println("--- 2. cue preview ---");
  Serial.println("rhythm tick (low, soft)");
  for (int i = 0; i < 4; i++) { play(1500, 25); pause(875); }
  Serial.println("near-fall (three quick high beeps)");
  for (int i = 0; i < 3; i++) { play(3000, 60); pause(60); }
  pause(800);
  Serial.println("locator (rising chirp)");
  for (int k = 0; k < 2; k++) { play(2000, 60); play(3000, 60); play(4000, 60); pause(600); }
  Serial.println("fall alarm (two-tone)");
  for (int i = 0; i < 4; i++) { play(2500, 250); play(3500, 250); }

  Serial.println("--- 3. quiet (type a frequency, e.g. 2700, to hold it) ---");
  pause(4000);
}
