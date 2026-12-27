// Libraries: Adafruit SSD1306 + Adafruit GFX
// OLED: VCC->3V3, GND->GND, SDA->21, SCL->22. Button: GPIO4 -> GND
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Wire.h>
#include <Adafruit_SSD1306.h>

const char* SSID = "YOUR_WIFI";
const char* PASS = "YOUR_PASSWORD";
const String URL = "https://YOUR-APP.up.railway.app";
const char* KEY  = "YOUR_SECRET";
const int BTN = 4;

Adafruit_SSD1306 oled(128, 64, &Wire, -1);
String cats[12], lines[60];
int nCats = 0, cur = 0, nLines = 0, page = 0;
bool reading = false, asleep = false, home = true;
String days;
unsigned long lastUse = 0;

void show(String s) {
  oled.clearDisplay(); oled.setCursor(0, 0); oled.print(s); oled.display();
}

bool get(String path, String &out) {
  if (WiFi.status() != WL_CONNECTED) return false;
  WiFiClientSecure c; c.setInsecure();
  HTTPClient h;
  h.begin(c, URL + path);
  h.addHeader("x-key", KEY);
  h.setTimeout(8000);
  bool ok = h.GET() == 200;
  if (ok) out = h.getString();
  h.end();
  return ok;
}

String enc(const String &s) {
  String o; char b[4];
  for (unsigned char ch : s) {
    if (isalnum(ch)) o += (char)ch;
    else { sprintf(b, "%%%02X", ch); o += b; }
  }
  return o;
}

void loadCats() {
  String r;
  nCats = 0;
  if (!get("/categories", r)) return;
  int a = 0;
  while (a < (int)r.length() && nCats < 12) {
    int b = r.indexOf('\n', a);
    if (b < 0) b = r.length();
    cats[nCats++] = r.substring(a, b);
    a = b + 1;
  }
  cur = 0;
}

void wrap(String s) {  // 21 chars per line
  nLines = 0;
  while (s.length() && nLines < 60) {
    int nl = s.indexOf('\n'), cut, skip = 1;
    if (nl >= 0 && nl <= 21) cut = nl;
    else if (s.length() <= 21) cut = s.length();
    else {
      cut = s.lastIndexOf(' ', 21);
      if (cut <= 0) { cut = 21; skip = 0; }
    }
    lines[nLines++] = s.substring(0, cut);
    s = s.substring(min((int)s.length(), cut + skip));
  }
}

void menu() {
  reading = false;
  if (!nCats) { show("Offline :(\n\nPress to retry"); return; }
  String s = "Open when...\n\n";
  int top = cur / 6 * 6;
  for (int i = top; i < nCats && i < top + 6; i++)
    s += (i == cur ? "> " : "  ") + cats[i] + "\n";
  show(s);
}

void drawPage() {  // 7 lines + footer
  String s;
  for (int i = page * 7; i < page * 7 + 7; i++)
    s += (i < nLines ? lines[i] : "") + "\n";
  s += (page + 1) * 7 < nLines ? "      press: more" : "      press x2: back";
  show(s);
}

const uint8_t HEART[7] = {0b01100110, 0b11111111, 0b11111111, 0b11111111,
                          0b01111110, 0b00111100, 0b00011000};

void drawHome(int s) {  // s = heart pixel size
  oled.clearDisplay();
  int x = 64 - 4 * s, y = 24 - 7 * s / 2;
  for (int r = 0; r < 7; r++)
    for (int c = 0; c < 8; c++)
      if (HEART[r] & (0x80 >> c)) oled.fillRect(x + c * s, y + r * s, s, s, SSD1306_WHITE);
  String t = days.length() ? days + " days together" : "Press me";
  oled.setCursor(64 - t.length() * 3, 54);
  oled.print(t);
  oled.display();
}

void refresh() {
  if (WiFi.status() != WL_CONNECTED) WiFi.reconnect();
  get("/days", days);
}

int readButton() {  // 0 none, 1 short, 2 double
  if (digitalRead(BTN)) return 0;
  delay(30);
  if (digitalRead(BTN)) return 0;
  while (!digitalRead(BTN)) delay(10);
  delay(30);
  unsigned long t = millis();
  while (millis() - t < 350) {
    if (!digitalRead(BTN)) {
      while (!digitalRead(BTN)) delay(10);
      delay(30);
      return 2;
    }
  }
  return 1;
}

void setup() {
  pinMode(BTN, INPUT_PULLUP);
  Wire.begin(21, 22);
  oled.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextWrap(false);
  show("Connecting...");
  WiFi.begin(SSID, PASS);
  for (int i = 0; i < 30 && WiFi.status() != WL_CONNECTED; i++) delay(500);
  refresh();
  lastUse = millis();
}

void loop() {
  int p = readButton();
  if (!p) {
    if (asleep) return;
    if (millis() - lastUse > 90000) {  // prevents burn-in
      oled.ssd1306_command(SSD1306_DISPLAYOFF); asleep = true;
    } else if (home) drawHome(millis() / 500 % 2 ? 5 : 4);
    return;
  }
  lastUse = millis();
  if (asleep) {
    oled.ssd1306_command(SSD1306_DISPLAYON); asleep = false;
    home = true; refresh(); return;
  }

  if (home || !nCats) {
    home = false; show("Loading..."); loadCats(); menu();
    lastUse = millis();
  }
  else if (reading) {
    if (p == 2) menu();
    else if ((page + 1) * 7 < nLines) { page++; drawPage(); }
    else { page = 0; drawPage(); }
  }
  else if (p == 1) { cur = (cur + 1) % nCats; menu(); }
  else {
    show("Opening...");
    String msg;
    if (!get("/next?c=" + enc(cats[cur]), msg)) msg = "Couldn't connect, but I love you anyway.";
    wrap(msg); page = 0; reading = true; drawPage();
  }
}