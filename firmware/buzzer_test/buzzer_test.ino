// WALKASSIST - simple buzzer test (active buzzer driven by an S8050 on D4).
//
// Wiring (see docs/circuit.svg), S8050 flat side facing you, legs E-B-C:
//   E -> GND (right),  B -> 1 kOhm -> D4,  C -> buzzer -,  buzzer + -> 3V3 strip (top row).
//
// Repeats: one short beep, a pause, a 1-second beep, a pause. The Serial Monitor
// (115200) says what should be happening, and the Nano's orange LED mirrors D4,
// so you can tell a wiring problem (LED blinks, no sound) from a code problem.
//
//   Silent but the orange LED blinks   -> E and C swapped, or the buzzer is backwards
//   Beeps all the time, even "silent"  -> C and E shorted, or the buzzer is wired
//                                         straight across 3V3 and GND
//   Faint click instead of a beep      -> it's a passive buzzer, not an active one

const uint8_t BUZZER_PIN = 4;

void buzz(const char* what, uint32_t ms) {
  Serial.println(what);
  digitalWrite(BUZZER_PIN, HIGH);
  digitalWrite(LED_BUILTIN, HIGH);
  delay(ms);
  digitalWrite(BUZZER_PIN, LOW);
  digitalWrite(LED_BUILTIN, LOW);
}

void setup() {
  Serial.begin(115200);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
}

void loop() {
  buzz("short beep (100 ms)", 100);
  Serial.println("silent");
  delay(1000);
  buzz("long beep (1 s)", 1000);
  Serial.println("silent");
  delay(2000);
}
