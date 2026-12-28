#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Wire.h>
#include <Adafruit_SSD1306.h>
#include "secrets.h"

const int BTN = 4;

Adafruit_SSD1306 oled(128, 64, &Wire, -1);
String cats[12], lines[60], days, until;
int nCats = 0, cur = 0, nLines = 0, page = 0;
bool asleep = false;
enum { HOME, MENU, READING } screen = HOME;
unsigned long lastUse = 0;

const uint8_t HEART[7] = {0x66, 0xFF, 0xFF, 0xFF, 0x7E, 0x3C, 0x18};

bool get(String path, String &out) {
  if (WiFi.status() != WL_CONNECTED) return false;
  WiFiClientSecure c; c.setInsecure();
  HTTPClient h;
  h.begin(c, URL + path);
  h.addHeader("x-key", KEY);
  h.setTimeout(8000);
  int code = h.GET();
  Serial.printf("%s -> %d\n", path.c_str(), code);
  if (code == 200) out = h.getString();
  h.end();
  return code == 200;
}

String enc(const String &s) {
  String o; char b[4];
  for (unsigned char ch : s) {
    if (isalnum(ch)) o += (char)ch;
    else { sprintf(b, "%%%02X", ch); o += b; }
  }
  return o;
}

// text inside a rounded block; filled = highlighted
void block(int y, int h, const String &t, bool filled, bool centre = true) {
  if (filled) oled.fillRoundRect(0, y, 128, h, 3, SSD1306_WHITE);
  else oled.drawRoundRect(0, y, 128, h, 3, SSD1306_WHITE);
  oled.setTextColor(filled ? SSD1306_BLACK : SSD1306_WHITE);
  oled.setCursor(centre ? 64 - (int)t.length() * 3 : 4, y + (h - 7) / 2);
  oled.print(t);
  oled.setTextColor(SSD1306_WHITE);
}

String countdown() {
  if (!until.length()) return "";
  if (until == "0") return "Today is special!";
  return until + (until == "1" ? " day" : " days") + " til surprise";
}

void notice(const String &t) {
  oled.clearDisplay(); block(22, 20, t, false); oled.display();
}

void drawHome(int s) {
  oled.clearDisplay();
  int x = 64 - 4 * s, y = 40 - 7 * s / 2;
  for (int r = 0; r < 7; r++)
    for (int c = 0; c < 8; c++)
      if (HEART[r] & (0x80 >> c)) oled.fillRect(x + c * s, y + r * s, s, s, SSD1306_WHITE);
  String top = days.length() ? days + " days together" : String("Press me");
  String t = countdown();
  oled.setCursor(64 - (int)top.length() * 3, 0);
  oled.print(top);
  oled.setCursor(64 - (int)t.length() * 3, 8);
  oled.print(t);
  oled.display();
}

void menu() {
  screen = MENU;
  if (!nCats) { notice("Offline :( press"); return; }
  oled.clearDisplay();
  block(0, 15, "Open when...", true);
  int top = cur / 3 * 3;
  for (int i = top; i < nCats && i < top + 3; i++)
    block(16 + (i - top) * 13, 12, cats[i], i == cur, false);
  if (until.length()) {
    String t = countdown();
    oled.setCursor(64 - (int)t.length() * 3, 55);
    oled.print(t);
  }
  oled.display();
}

void drawPage() {  // header + 6 lines
  oled.clearDisplay();
  block(0, 15, cats[cur], true);
  for (int i = 0; i < 6 && page * 6 + i < nLines; i++) {
    oled.setCursor(1, 16 + i * 8);
    oled.print(lines[page * 6 + i]);
  }
  if (nLines > 6 && (page + 1) * 6 < nLines) oled.fillTriangle(120, 6, 124, 6, 122, 9, SSD1306_BLACK);
  oled.display();
}

void wrap(String s) {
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

void openMessage() {
  notice("Opening...");
  String msg;
  if (!get("/next?c=" + enc(cats[cur]), msg)) msg = "Couldn't connect, but I love you anyway.";
  wrap(msg); page = 0; screen = READING; drawPage();
}

void loadCats() {
  String r;
  nCats = 0; cur = 0;
  if (!get("/categories", r)) return;
  int a = 0;
  while (a < (int)r.length() && nCats < 12) {
    int b = r.indexOf('\n', a);
    if (b < 0) b = r.length();
    cats[nCats++] = r.substring(a, b);
    a = b + 1;
  }
}

void refresh() {
  if (WiFi.status() != WL_CONNECTED) WiFi.reconnect();
  get("/days", days);
  get("/until", until);
}

int readButton() {  // 0 none, 1 short, 2 double, 3 hold
  static bool held = false;
  if (held) {  // ignore until released
    if (digitalRead(BTN)) { held = false; delay(30); }
    return 0;
  }
  if (digitalRead(BTN)) return 0;
  delay(30);
  if (digitalRead(BTN)) return 0;
  unsigned long t = millis();
  while (!digitalRead(BTN)) {
    if (millis() - t > 600) { held = true; return 3; }
    delay(10);
  }
  delay(30);
  t = millis();
  while (millis() - t < 350) {
    if (!digitalRead(BTN)) { held = true; return 2; }
  }
  return 1;
}

void setup() {
  Serial.begin(115200);
  pinMode(BTN, INPUT_PULLUP);
  Wire.begin(21, 22);
  oled.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextWrap(false);
  notice("Connecting...");
  WiFi.begin(SSID, PASS);
  for (int i = 0; i < 30 && WiFi.status() != WL_CONNECTED; i++) delay(500);
  refresh();
  lastUse = millis();
}

void loop() {
  int p = readButton();
  if (!p) {
    if (asleep) return;
    if (millis() - lastUse > 90000) {
      oled.ssd1306_command(SSD1306_DISPLAYOFF); asleep = true;
    } else if (screen == HOME) drawHome(millis() / 500 % 2 ? 6 : 5);
    return;
  }
  if (asleep) {
    oled.ssd1306_command(SSD1306_DISPLAYON); asleep = false;
    screen = HOME; refresh();
  }
  else if (p == 3) screen = HOME;
  else if (screen == HOME || !nCats) { notice("Loading..."); loadCats(); menu(); }
  else if (screen == MENU) {
    if (p == 1) { cur = (cur + 1) % nCats; menu(); }
    else openMessage();
  }
  else if (p == 2) menu();
  else if ((page + 1) * 6 < nLines) { page++; drawPage(); }
  else openMessage();
  lastUse = millis();
}