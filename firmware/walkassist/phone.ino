// WALKASSIST - phone page over WiFi (a second tab of walkassist.ino).
//
// The cane makes its own WiFi network (PHONE_SSID / PHONE_PASSWORD in walkassist.ino).
// Join it on the phone, then open http://192.168.4.1 in Safari. No internet needed.
//
//   GET /        the page (phone_page.h)
//   GET /s?e=N   status as JSON, plus the events after event number N
//   GET /c?k=K   a command, same keys as the Serial Monitor (o = I'm OK)
//
// Each request is handled in one go (a few to ~20 ms), at most every 25 ms, so the
// 100 Hz sampling only skips a sample now and then. Turn it all off with
// PHONE_PAGE = false: then none of this runs and WiFi stays off (saves battery).

// (WiFiNINA.h and phone_page.h are included at the top of walkassist.ino.)

WiFiServer phoneServer(80);
bool phoneOn = false;
uint32_t phoneNextPollMs = 0;
uint16_t phoneMaxMs = 0;            // slowest request so far (printed by p)

// The last events, for the page's event list.
struct PhoneEvent { uint16_t id; uint32_t ms; char text[80]; };
const uint8_t PHONE_EVENTS = 16;
PhoneEvent phoneEvents[PHONE_EVENTS];
uint16_t phoneEventCount = 0;       // events so far = id of the newest one

void phoneEvent(const char* m) {
  PhoneEvent& e = phoneEvents[phoneEventCount % PHONE_EVENTS];
  e.id = ++phoneEventCount;
  e.ms = millis();
  strncpy(e.text, m, sizeof(e.text) - 1);
  e.text[sizeof(e.text) - 1] = 0;
}

// One line for the settings printout (p).
void phonePrintStatus() {
  Serial.print("# phone page: ");
  if (!phoneOn) Serial.println(PHONE_PAGE ? "off (WiFi did not start)" : "off (PHONE_PAGE = false)");
  else { Serial.print("on, slowest request "); Serial.print(phoneMaxMs); Serial.println(" ms"); }
}

void phoneBegin() {
  if (!PHONE_PAGE) return;
  if (WiFi.status() == WL_NO_MODULE) { Serial.println("# phone page: WiFi chip not answering, page off"); return; }
  Serial.print("# phone page: starting WiFi \""); Serial.print(PHONE_SSID); Serial.println("\"...");
  uint8_t st = WiFi.beginAP(PHONE_SSID, PHONE_PASSWORD);
  if (st != WL_AP_LISTENING) {
    Serial.print("# phone page: could not start WiFi (status "); Serial.print(st); Serial.println("), page off");
    return;
  }
  phoneServer.begin();
  phoneOn = true;
  IPAddress ip = WiFi.localIP();
  Serial.print("# phone page: join WiFi \""); Serial.print(PHONE_SSID);
  Serial.print("\" (password "); Serial.print(PHONE_PASSWORD);
  Serial.print("), then open http://"); Serial.println(ip);
}

// Call every loop pass; does real work at most every 25 ms.
void phoneUpdate() {
  if (!phoneOn) return;
  uint32_t now = millis();
  if ((int32_t)(now - phoneNextPollMs) < 0) return;
  phoneNextPollMs = now + 25;

  WiFiClient c = phoneServer.available();
  if (!c) return;
  uint32_t t0 = millis();

  // Read the request: keep the first line, skip the headers up to the blank line.
  char req[96];
  uint8_t n = 0, lineLen = 0;
  bool firstLine = true, done = false;
  uint8_t buf[128];
  while (!done && c.connected() && millis() - t0 < 300) {
    int avail = c.available();
    if (avail <= 0) continue;
    int got = c.read(buf, min(avail, (int)sizeof(buf)));
    for (int i = 0; i < got && !done; i++) {
      char ch = buf[i];
      if (ch == '\r') continue;
      if (ch == '\n') {
        if (lineLen == 0 && !firstLine) done = true;
        firstLine = false;
        lineLen = 0;
        continue;
      }
      lineLen++;
      if (firstLine && n < sizeof(req) - 1) req[n++] = ch;
    }
  }
  req[n] = 0;

  // "GET /path?query HTTP/1.1" -> path and query
  char* path = strchr(req, ' ');
  if (path) {
    path++;
    char* end = strchr(path, ' ');
    if (end) *end = 0;
  }
  char* query = path ? strchr(path, '?') : nullptr;
  if (query) *query++ = 0;

  if (!path) phoneSend(c, "400 Bad Request", "text/plain", "bad request", 11);
  else if (!strcmp(path, "/")) phoneSend(c, "200 OK", "text/html; charset=utf-8", PHONE_HTML, strlen(PHONE_HTML));
  else if (!strcmp(path, "/s")) {
    String j = phoneStatusJson(query ? phoneParam(query, "e") : 0);
    phoneSend(c, "200 OK", "application/json", j.c_str(), j.length());
  } else if (!strcmp(path, "/c")) {
    char k = query ? phoneKey(query) : 0;
    bool ok = k && runCommand(k, "phone");
    phoneSend(c, ok ? "200 OK" : "400 Bad Request", "application/json", ok ? "{\"ok\":1}" : "{\"ok\":0}", 8);
  } else if (!strcmp(path, "/hotspot-detect.html")) {
    // iPhone's "is there internet?" check: answer yes, so iOS keeps the page open
    // instead of popping up a sign-in sheet.
    const char* ok = "<HTML><HEAD><TITLE>Success</TITLE></HEAD><BODY>Success</BODY></HTML>";
    phoneSend(c, "200 OK", "text/html", ok, strlen(ok));
  } else phoneSend(c, "404 Not Found", "text/plain", "not found", 9);

  c.stop();
  uint16_t took = millis() - t0;
  if (took > phoneMaxMs) phoneMaxMs = took;
}

void phoneSend(WiFiClient& c, const char* status, const char* type, const char* body, size_t len) {
  String h = String("HTTP/1.1 ") + status + "\r\nContent-Type: " + type +
             "\r\nContent-Length: " + len + "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
  c.write((const uint8_t*)h.c_str(), h.length());
  const size_t CHUNK = 1024;
  for (size_t i = 0; i < len; i += CHUNK)
    c.write((const uint8_t*)body + i, min(CHUNK, len - i));
}

// Value of a number parameter, e.g. phoneParam("e=12", "e") = 12.
long phoneParam(const char* query, const char* name) {
  size_t nl = strlen(name);
  for (const char* p = query; p && *p; ) {
    if (!strncmp(p, name, nl) && p[nl] == '=') return atol(p + nl + 1);
    p = strchr(p, '&');
    if (p) p++;
  }
  return 0;
}

// The command key from "k=r", decoding %2B (+), %5B ([), %5D (]).
char phoneKey(const char* query) {
  const char* p = strstr(query, "k=");
  if (!p) return 0;
  p += 2;
  if (p[0] == '%' && p[1] && p[2]) {
    char hex[3] = {p[1], p[2], 0};
    return (char)strtol(hex, nullptr, 16);
  }
  return p[0];
}

// A number for JSON: never "nan" or "inf", which would break the page.
String jnum(float v, int decimals) {
  return isfinite(v) ? String(v, decimals) : String("0");
}

void jsonText(String& j, const char* s) {
  j += '"';
  for (; *s; s++) {
    if (*s == '"' || *s == '\\') j += '\\';
    if ((uint8_t)*s >= 0x20) j += *s;
  }
  j += '"';
}

String phoneStatusJson(long afterEvent) {
  uint32_t now = millis();
  String j;
  j.reserve(700);
  j += "{\"st\":"; j += (int)brain.state();
  j += ",\"ss\":"; j += String((now - brain.stateSinceMs()) / 1000.0f, 1);
  j += ",\"lv\":"; j += (int)brain.level();
  j += ",\"sc\":"; j += jnum(brain.score(), 1);
  j += ",\"wk\":"; j += brain.walking() ? 1 : 0;
  j += ",\"n\":"; j += brain.steps();
  j += ",\"sm\":"; j += jnum(brain.strideMs(), 0);
  j += ",\"cv\":"; j += jnum(brain.strideCv(), 3);
  j += ",\"base\":"; j += brain.hasBaseline() ? 1 : 0;
  j += ",\"bm\":"; j += jnum(brain.baseStrideMs(), 0);
  j += ",\"bcv\":"; j += jnum(brain.baseCv(), 3);
  j += ",\"cal\":"; j += brain.calSteps();
  j += ",\"tilt\":"; j += jnum(brain.tiltDeg(), 0);
  j += ",\"grip\":"; j += grip.pressure();
  j += ",\"held\":"; j += grip.touched() ? 1 : 0;
  j += ",\"fat\":"; j += brain.fatigue() ? 1 : 0;
  j += ",\"stb\":"; j += brain.stumbles();
  j += ",\"tip\":"; j += tipOk ? 1 : 0;
  j += ",\"sg\":"; j += jnum(brain.cfg.strikeG, 2);
  j += ",\"ig\":"; j += jnum(brain.cfg.impactG, 2);
  j += ",\"up\":"; j += jnum(now / 1000.0f, 1);
  j += ",\"ev\":[";
  bool first = true;
  uint16_t oldest = phoneEventCount > PHONE_EVENTS ? phoneEventCount - PHONE_EVENTS + 1 : 1;
  for (uint16_t id = max((long)oldest, afterEvent + 1); id <= phoneEventCount; id++) {
    const PhoneEvent& e = phoneEvents[(id - 1) % PHONE_EVENTS];
    if (!first) j += ',';
    first = false;
    j += '['; j += e.id; j += ','; j += jnum(e.ms / 1000.0f, 1); j += ',';
    jsonText(j, e.text);
    j += ']';
  }
  j += "]}";
  return j;
}
