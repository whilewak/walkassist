// WALKASSIST - simple RGB LED test.
//
// Wiring: D5 -> 220 Ohm -> red leg, D6 -> 220 Ohm -> green leg,
//         D9 -> 220 Ohm -> blue leg, common (longest) leg -> 3V3.
// Our LED is common anode: a colour lights when its pin goes LOW.
// Common-cathode LED instead? Set COMMON_ANODE to false and put its common leg on GND.
//
// Cycles red, green, blue, white, amber, off, one second each, and prints the
// colour to the Serial Monitor (115200). If the colour you see doesn't match
// the printed name, two colour wires are swapped on the breadboard.

const uint8_t RED_PIN = 5;
const uint8_t GREEN_PIN = 6;
const uint8_t BLUE_PIN = 9;
const bool COMMON_ANODE = true;   // our LED: common leg on 3V3

void setColor(uint8_t r, uint8_t g, uint8_t b) {
  if (COMMON_ANODE) { r = 255 - r; g = 255 - g; b = 255 - b; }
  analogWrite(RED_PIN, r);
  analogWrite(GREEN_PIN, g);
  analogWrite(BLUE_PIN, b);
}

void show(const char* name, uint8_t r, uint8_t g, uint8_t b) {
  Serial.println(name);
  setColor(r, g, b);
  delay(1000);
}

void setup() {
  Serial.begin(115200);
  pinMode(RED_PIN, OUTPUT);
  pinMode(GREEN_PIN, OUTPUT);
  pinMode(BLUE_PIN, OUTPUT);
  setColor(0, 0, 0);
}

void loop() {
  show("red",   255, 0,   0);
  show("green", 0,   255, 0);
  show("blue",  0,   0,   255);
  show("white", 255, 255, 255);
  show("amber", 255, 80,  0);
  show("off",   0,   0,   0);
}
