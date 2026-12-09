#include "panel.h"
#include <Arduino.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace panel {
namespace {
// GU256X128-300, 8-bit parallel bus via the existing HCT245 level shifters.
constexpr uint8_t dataPins[] = {11, 10, 9, 8, 7, 6, 5, 4}; // D0 through D7
constexpr uint8_t wr = 12, cd = 13, rd = 14, cs = 15, blank = 16, light = 3;
constexpr uint8_t selectA = 0x14, selectB = 0x15, screen1 = 0x01;
constexpr uint8_t cursorAuto = 0x04, dataWrite = 0x08, startLo = 0x0A, cursorLo = 0x0E;
constexpr int frameBytes = 4096;
uint8_t pixels[frameBytes], lastSent[frameBytes];
bool ready = false, landscape = false;
uint32_t warmStart, lightSample;
int brightness = 3;
portMUX_TYPE busMux = portMUX_INITIALIZER_UNLOCKED;

void busWrite(bool command, uint8_t byte) {
  portENTER_CRITICAL(&busMux);
  digitalWrite(wr, HIGH);
  digitalWrite(rd, HIGH);
  digitalWrite(cs, HIGH);
  digitalWrite(cd, command ? HIGH : LOW);
  for (int i = 0; i < 8; ++i) digitalWrite(dataPins[i], (byte >> i) & 1);
  delayMicroseconds(1);
  digitalWrite(cs, LOW);
  digitalWrite(wr, LOW);
  delayMicroseconds(1);
  digitalWrite(wr, HIGH);
  delayMicroseconds(1);
  digitalWrite(cs, HIGH);
  portEXIT_CRITICAL(&busMux);
  delayMicroseconds(command ? 40 : 2);
}

void cmd(uint8_t byte) { busWrite(true, byte); }
void data(uint8_t byte) { busWrite(false, byte); }
void address(uint8_t lowRegister, uint16_t addr) {
  cmd(lowRegister);
  data(addr & 0xff);
  cmd(lowRegister + 1);
  data(addr >> 8);
}

void initializePanel() {
  cmd(selectA);
  cmd(cursorAuto);
  cmd(0x18);
  address(cursorLo, 0);
  cmd(dataWrite);
  for (int i = 0; i < frameBytes; ++i) data(pixels[i]);
  memcpy(lastSent, pixels, sizeof(pixels));
  address(startLo, 0x0000);
  cmd(screen1);
  delay(2);
  cmd(selectB);
  address(startLo, 0x0800);
  cmd(screen1);
  delay(2);
  cmd(selectA);
  digitalWrite(blank, HIGH);
  ready = true;
}

#include "gfx/glyphs.inc"

// Lowercase glyphs keep case-sensitive setup credentials legible.
constexpr uint8_t lower[][5] = {
  {32,84,84,84,120},{127,72,68,68,56},{56,68,68,68,32},{56,68,68,72,127},
  {56,84,84,84,24},{8,126,9,1,2},{12,82,82,82,62},{127,8,4,4,120},
  {0,68,125,64,0},{32,64,68,61,0},{127,16,40,68,0},{0,65,127,64,0},
  {124,4,24,4,120},{124,8,4,4,120},{56,68,68,68,56},{124,20,20,20,8},
  {8,20,20,24,124},{124,8,4,4,8},{72,84,84,84,32},{4,63,68,64,32},
  {60,64,64,32,124},{28,32,64,32,28},{60,64,48,64,60},{68,40,16,40,68},
  {12,80,80,80,60},{68,100,84,76,68}
};
constexpr char punctChars[] = "!\x22#$%&'()*+,-./:;<=>?@[\\]^_`{|}~";
constexpr uint8_t punct[][5] = {
  {0,0,95,0,0},{0,7,0,7,0},{20,127,20,127,20},{36,42,127,42,18},
  {35,19,8,100,98},{54,73,85,34,80},{0,5,3,0,0},{0,28,34,65,0},
  {0,65,34,28,0},{20,8,62,8,20},{8,8,62,8,8},{0,80,48,0,0},
  {8,8,8,8,8},{0,96,96,0,0},{32,16,8,4,2},{0,54,54,0,0},
  {0,86,54,0,0},{8,20,34,65,0},{20,20,20,20,20},{0,65,34,20,8},
  {2,1,81,9,6},{50,73,121,65,62},{0,127,65,65,0},{2,4,8,16,32},
  {0,65,65,127,0},{4,2,1,2,4},{64,64,64,64,64},{0,1,2,4,0},
  {0,8,54,65,0},{0,0,127,0,0},{0,65,54,8,0},{8,4,8,16,8}
};
static_assert(sizeof(punctChars) - 1 == sizeof(punct) / sizeof(punct[0]));

const uint8_t* glyph(char c) {
  if (c >= 'A' && c <= 'Z') return font5x7[c - 'A' + 1];
  if (c >= '0' && c <= '9') return font5x7[c - '0' + 27];
  if (c >= 'a' && c <= 'z') return lower[c - 'a'];
  if (c == ' ' || c == 0) return font5x7[0];
  const char* p = strchr(punctChars, c);
  return p ? punct[p - punctChars] : punct[19];
}

void letter(int x, int y, char c, int scale = 1, bool stipple = false) {
  const uint8_t* g = glyph(c);
  for (int col = 0; col < 5; ++col)
    for (int row = 0; row < 7; ++row)
      if ((g[col] & (1 << row)) && (!stipple || ((col + row + x + y) % 2 == 0)))
        fill(x + col * scale, y + row * scale, scale, scale);
}

void circle(int cx, int cy, int radius) {
  int x = radius, y = 0, error = 1 - radius;
  while (x >= y) {
    pixel(cx+x, cy+y); pixel(cx-x, cy+y); pixel(cx+x, cy-y); pixel(cx-x, cy-y);
    pixel(cx+y, cy+x); pixel(cx-y, cy+x); pixel(cx+y, cy-x); pixel(cx-y, cy-x);
    ++y;
    if (error <= 0) error += 2 * y + 1;
    else { --x; error += 2 * (y - x) + 1; }
  }
}

void fillCircle(int x, int y, int radius) {
  for (int row = -radius; row <= radius; ++row) {
    int half = static_cast<int>(sqrtf(radius*radius - row*row));
    fill(x-half, y+row, 2*half+1, 1);
  }
}

void dialLine(int cx, int cy, float turns, int inner, int outer, int width) {
  float angle = turns * 2.0f * PI;
  float sx = sinf(angle), sy = -cosf(angle);
  for (int t = 0; t < width; ++t) {
    int x = cx + lroundf(t * sy), y = cy - lroundf(t * sx);
    line(x + lroundf(inner*sx), y + lroundf(inner*sy),
         x + lroundf(outer*sx), y + lroundf(outer*sy));
  }
}

void analogClock(const tm* t, bool hour12) {
  constexpr int cx = 64, cy = 66;
  circle(cx, cy, 58);
  circle(cx, cy, 57);
  for (int i = 0; i < 12; ++i) dialLine(cx, cy, i / 12.0f, i % 3 ? 54 : 50, 56, i % 3 ? 1 : 2);
  if (!t) {
    centered(151, "--:--:--", 2);
    centered(180, "WAITING FOR TIME");
    return;
  }
  dialLine(cx, cy, ((t->tm_hour % 12) + t->tm_min / 60.0f) / 12.0f, 0, 29, 3);
  dialLine(cx, cy, (t->tm_min + t->tm_sec / 60.0f) / 60.0f, 0, 45, 2);
  dialLine(cx, cy, t->tm_sec / 60.0f, 0, 50, 1);
  fillCircle(cx, cy, 3);
  char buf[32];
  strftime(buf, sizeof(buf), hour12 ? "%I:%M:%S" : "%H:%M:%S", t);
  centered(150, buf, 2);
  if (hour12) centered(168, t->tm_hour < 12 ? "AM" : "PM");
  strftime(buf, sizeof(buf), "%A", t);
  centered(180, buf);
  strftime(buf, sizeof(buf), "%b %d %Y", t);
  centered(197, buf);
}

struct Bar { int x,y,w,h; };
// Gen 1 geometry on the portrait 128x256 canvas, preserving the original face.
constexpr Bar bars[] = {
  {25,18,78,19},{103,37,19,81},{103,137,19,81},{25,219,78,19},
  {6,137,19,81},{6,37,19,81},{25,118,78,19}
};
constexpr uint8_t segments[] = {0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};

void segmentDigit(int digit, uint8_t font) {
  for (int i=0; i<7; ++i) {
    if (!(segments[digit] & (1 << i))) continue;
    const auto& b = bars[i];
    if (font == 0) fill(b.x,b.y,b.w,b.h);
    else if (font == 1) {
      rect(b.x,b.y,b.w,b.h);
      rect(b.x+3,b.y+3,b.w-6,b.h-6);
      line(b.x+1,b.y+1,b.x+3,b.y+3);
      line(b.x+b.w-2,b.y+b.h-2,b.x+b.w-4,b.y+b.h-4);
    } else if (font == 2) {
      for (int y=b.y; y<b.y+b.h; y+=4) fill(b.x,y,b.w,std::min(2,b.y+b.h-y));
    } else { // Neon: parallel tubes, rounded end caps.
      bool vertical = b.h > b.w;
      int c1x = vertical ? b.x+b.w/2 : b.x+5;
      int c1y = vertical ? b.y+5 : b.y+b.h/2;
      int c2x = vertical ? c1x : b.x+b.w-6;
      int c2y = vertical ? b.y+b.h-6 : c1y;
      for (int side : {-4, 0, 4}) {
        int ox = vertical ? side : 0, oy = vertical ? 0 : side;
        line(c1x+ox,c1y+oy,c2x+ox,c2y+oy);
      }
      circle(c1x,c1y,4); circle(c2x,c2y,4);
    }
  }
}

void bitmapDigit(int digit, uint8_t font) {
  const uint8_t* g = glyph('0' + digit);
  constexpr int cellW = 21, cellH = 29, x0 = 12, y0 = 26;
  for (int col=0; col<5; ++col) for (int row=0; row<7; ++row) {
    if (!(g[col] & (1<<row))) continue;
    int x=x0+col*cellW, y=y0+row*cellH;
    if (font == 3) {
      for (int dy : {6, 21}) for (int dx : {5,15}) fillCircle(x+dx, y+dy, 4);
    } else if (font == 4) {
      fill(x,y,cellW,cellH);
    } else if (font == 5) {
      for (int k=0; k<cellH; ++k) {
        int shift=(cellH-1-k)/5;
        fill(x+shift,y+k,cellW-5,1);
      }
    } else { // Circuit: plated vias and copper tracks between populated cells.
      int mx=x+cellW/2, my=y+cellH/2;
      circle(mx,my,6); circle(mx,my,3);
      if (col<4 && (g[col+1] & (1<<row))) {
        line(mx+6,my,mx+cellW-6,my); line(mx+6,my+1,mx+cellW-6,my+1);
      }
      if (row<6 && (g[col] & (1<<(row+1)))) {
        line(mx,my+6,mx,my+cellH-6); line(mx+1,my+6,mx+1,my+cellH-6);
      }
      if (row<6 && col<4 && (g[col+1] & (1<<(row+1))) &&
          !(g[col+1] & (1<<row)) && !(g[col] & (1<<(row+1))))
        line(mx+4,my+4,mx+cellW-4,my+cellH-4);
      if (row<6 && col>0 && (g[col-1] & (1<<(row+1))) &&
          !(g[col-1] & (1<<row)) && !(g[col] & (1<<(row+1))))
        line(mx-4,my+4,mx-cellW+4,my+cellH-4);
    }
  }
}

#include "gfx/retro_digits.inc"
#include "gfx/hp150.inc"

struct DemoArc { int ax, ay, bx, by; };
#include "gfx/wopr.inc"
}

void begin() {
  pinMode(blank, OUTPUT);
  digitalWrite(blank, LOW); // hold blank until both controller starts and RAM are initialized
  for (int pin : dataPins) { pinMode(pin, OUTPUT); digitalWrite(pin, LOW); }
  for (int pin : {wr, rd, cs, cd}) { pinMode(pin, OUTPUT); digitalWrite(pin, HIGH); }
  analogReadResolution(12);
  analogSetPinAttenuation(light, ADC_11db);
  warmStart = millis();
}

void service() {
  uint32_t now = millis();
  if (!ready) {
    if (now - warmStart >= 5000) initializePanel();
    return;
  }
  if (now - lightSample < 1500) return;
  lightSample = now;
  int sum = 0;
  for (int i=0; i<8; ++i) sum += analogRead(light);
  constexpr int threshold[] = {700,1600,2900};
  int previous = brightness;
  if (brightness < 3 && sum/8 > threshold[brightness]+150) ++brightness;
  else if (brightness > 0 && sum/8 < threshold[brightness-1]-150) --brightness;
  if (brightness != previous) { cmd(selectA); cmd(0x1B - brightness); }
}

void clear() {
  memset(pixels, 0, sizeof(pixels));
  landscape = false;
}

void present() {
  if (!ready) return;
  int first = 0, last = frameBytes - 1;
  while (first < frameBytes && pixels[first] == lastSent[first]) ++first;
  if (first == frameBytes) return;
  while (last > first && pixels[last] == lastSent[last]) --last;
  // Single auto-increment burst. Changing small text usually touches a fraction of RAM.
  cmd(selectA);
  cmd(cursorAuto);
  address(cursorLo, first);
  cmd(dataWrite);
  for (int i=first; i<=last; ++i) data(pixels[i]);
  memcpy(lastSent + first, pixels + first, last-first+1);
}

void pixel(int x, int y) {
  int nativeX = landscape ? x : y;
  int nativeY = landscape ? y : 127-x;
  if (unsigned(nativeX) >= 256 || unsigned(nativeY) >= 128) return;
  pixels[nativeX*16 + (nativeY >> 3)] |= 0x80 >> (nativeY & 7);
}

void line(int x1, int y1, int x2, int y2) {
  int dx=abs(x2-x1), sx=x1<x2 ? 1 : -1;
  int dy=-abs(y2-y1), sy=y1<y2 ? 1 : -1;
  int err=dx+dy;
  while (true) {
    pixel(x1,y1);
    if (x1==x2 && y1==y2) return;
    int next=2*err;
    if (next>=dy) { err+=dy; x1+=sx; }
    if (next<=dx) { err+=dx; y1+=sy; }
  }
}

void fill(int x, int y, int w, int h) {
  for (int j=0; j<h; ++j) for (int i=0; i<w; ++i) pixel(x+i,y+j);
}
void rect(int x, int y, int w, int h) {
  if (w<1 || h<1) return;
  fill(x,y,w,1); fill(x,y+h-1,w,1); fill(x,y,1,h); fill(x+w-1,y,1,h);
}
void text(int x, int y, const char* s, int scale) {
  if (!s || scale<1) return;
  for (; *s; ++s, x+=6*scale) letter(x,y,*s,scale);
}
void centered(int y, const char* s, int scale) {
  if (s) text(((landscape ? 256 : Width) - int(strlen(s))*6*scale + scale)/2,y,s,scale);
}

void setupScreen(const char* ap, const char* ip, const char* password) {
  clear();
  rect(0,0,Width,Height);
  centered(12,"VFD / 02");
  centered(32,"SETUP",3);
  line(8,66,119,66);
  centered(77,"JOIN WI-FI");
  centered(94,ap);
  if (password && *password) {
    centered(119,"SETUP WI-FI KEY");
    centered(136,password);
  }
  centered(185,"OPEN IN BROWSER");
  int scale = strlen(ip) <= 10 ? 2 : 1;
  centered(204,ip,scale);
  centered(231,"LOCAL CONFIGURATION");
}

void clock(const tm* local, int slot, uint8_t font, bool hour12) {
  clear();
  if (slot < 0) { analogClock(local, hour12); return; }
  if (!local || slot>5) { centered(123, "WAITING FOR TIME"); return; }
  int hour = hour12 ? (local->tm_hour + 11) % 12 + 1 : local->tm_hour;
  int values[] = {hour, local->tm_min, local->tm_sec};
  int value = values[slot/2];
  int digit = (slot%2 ? value : value/10) % 10;
  if (font < 3 || font==7) segmentDigit(digit,font);
  else if (font < 7) bitmapDigit(digit,font);
  else if (font == 8) terminalDigit(mdaDigits[digit], 15, 1);
  else if (font == 9) terminalDigit(biosDigits[digit], 26, 0);
  else if (font == 11) hpHalfDotDigit(digit);
  else vectorDigit(digit);
}

void matrix(uint32_t elapsedMs) {
  constexpr int cols = Width/6, rows = Height/8;
  struct Column { int lead, trail, period, phase; };
  static Column columns[cols];
  static uint32_t last = UINT32_MAX;
  if (elapsedMs < last) {
    for (auto& c : columns) {
      c.lead = random(0,rows);
      c.trail = random(6,20);
      c.period = random(45,140);
      c.phase = random(0,12);
    }
  }
  last = elapsedMs;
  clear();
  constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
  for (int i=0; i<cols; ++i) {
    const auto& c = columns[i];
    int head = int((elapsedMs/c.period + c.lead) % (rows+c.trail+c.phase)) - c.phase;
    for (int k=0; k<c.trail; ++k) {
      int row = head-k;
      if (row<0 || row>=rows) continue;
      unsigned symbol = (i*7 + row*13 + (elapsedMs/120)*((i%3)+1)) % 36;
      letter(i*6,row*8,alphabet[symbol],1,k>=c.trail/3);
    }
  }
}

void wargames(uint32_t elapsedMs) {
  // Gen 1 scenarios, drawn one frame per call so OTA and the web server stay responsive.
  static const DemoArc west[] = {{45,40,196,32},{45,40,214,40},{45,40,172,44},{45,40,132,34}};
  static const DemoArc east[] = {{196,32,45,40},{196,32,58,52},{196,32,36,30},{196,32,120,60}};
  static const DemoArc global[] = {{45,40,196,32},{196,32,45,40},{45,40,132,34},{196,32,58,52},
                                    {45,40,214,40},{196,32,36,30},{132,34,196,32},{45,40,120,60}};
  struct Scenario { const char* title; const DemoArc* arcs; int count; unsigned duration; };
  static const Scenario scenarios[] = {
    {"UNITED STATES FIRST STRIKE",west,4,4000},
    {"USSR FIRST STRIKE",east,4,4000},
    {"GLOBAL THERMONUCLEAR WAR",global,8,5000}
  };
  clear();
  unsigned pos = elapsedMs % 16500;
  for (const auto& scene : scenarios) {
    if (pos >= scene.duration) { pos -= scene.duration; continue; }
    landscape = true;
    woprDrawWorld();
    text(3,3,"WOPR");
    if ((pos/400)&1) text(205,3,"DEFCON 1");
    centered(119,scene.title);
    unsigned growth = scene.duration*65/100;
    float fraction = std::min(1.0f, float(pos)/growth);
    for (int i=0; i<scene.count; ++i) {
      woprDrawArc(scene.arcs[i],fraction);
      if (pos>=growth) woprExplode(scene.arcs[i].bx,scene.arcs[i].by,(pos-growth)/110);
    }
    landscape = false;
    return;
  }
  // The map uses the wide native glass. Its ending reads upright on the clock.
  rect(1,1,Width-2,Height-2);
  centered(28,"WINNER: NONE");
  centered(60,"A STRANGE",2);
  centered(80,"GAME.",2);
  centered(120,"THE ONLY",2);
  centered(140,"WINNING",2);
  centered(160,"MOVE IS",2);
  centered(180,"NOT TO",2);
  centered(200,"PLAY.",2);
}

void life(uint32_t elapsedMs) {
  // One 32-bit row per 32-cell rank. Edges wrap in both directions.
  constexpr int rows = 64, cols = 32, stepMs = 160;
  static uint32_t field[rows];
  static uint32_t lastStep = UINT32_MAX;
  static unsigned quietSteps = 0;
  uint32_t step = elapsedMs / stepMs;
  if (lastStep==UINT32_MAX || step<lastStep || quietSteps>15) {
    for (auto& row : field) row = esp_random() & esp_random();
    quietSteps = 0;
  } else if (step!=lastStep) {
    uint32_t next[rows] = {};
    uint32_t changed = 0;
    for (int y=0; y<rows; ++y) {
      for (int x=0; x<cols; ++x) {
        int adjacent = 0;
        for (int dy=-1; dy<=1; ++dy) {
          uint32_t row = field[(y+dy+rows)%rows];
          for (int dx=-1; dx<=1; ++dx)
            if (dx || dy) adjacent += (row >> ((x+dx+cols)%cols)) & 1;
        }
        uint32_t bit = uint32_t(1) << x;
        if (adjacent==3 || (adjacent==2 && (field[y]&bit))) next[y] |= bit;
      }
      changed += __builtin_popcount(next[y] ^ field[y]);
    }
    memcpy(field,next,sizeof(field));
    quietSteps = changed<8 ? quietSteps+1 : 0;
  }
  lastStep = step;
  clear();
  for (int y=0; y<rows; ++y) for (int x=0; x<cols; ++x)
    if (field[y] & (uint32_t(1)<<x)) fill(x*4,y*4,3,3);
}
}
