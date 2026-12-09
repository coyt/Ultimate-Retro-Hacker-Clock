// Gen 1 WOPR map projection, coastlines, and frame primitives.
void woprProject(float lon, float lat, int& x, int& y) {
  int W = 256, H = 128;
  x = (int)((lon + 180.0f) * (float)W / 360.0f);
  y = (int)((90.0f - lat) * (float)H / 180.0f);
}

void woprDrawPoly(const float* ll, int count) {
  int xf, yf;
  woprProject(ll[0], ll[1], xf, yf);
  int xp = xf, yp = yf;
  for (int i = 1; i < count; i++) {
    int x, y;
    woprProject(ll[i * 2], ll[i * 2 + 1], x, y);
    line(xp, yp, x, y);
    xp = x; yp = y;
  }
  line(xp, yp, xf, yf);   // close the outline
}

void woprDrawContinents() {
  // Coastline outlines in {lon, lat} degrees (approximate but recognizable).
  static const float eurasia[] = {
    -9,36, -9,43, -4,48, 2,51, 7,53, 8,57, 5,58, 7,63, 14,67, 20,70, 28,71,
    40,67, 55,68, 69,73, 90,75, 105,77, 115,74, 130,73, 160,70, 178,66,
    162,58, 155,52, 143,46, 140,42, 127,38, 122,40, 120,34, 122,31, 115,22,
    108,18, 106,10, 100,7, 98,10, 94,16, 88,21, 80,15, 77,8, 73,18, 68,24,
    61,25, 52,17, 45,12, 43,15, 38,22, 34,28, 36,36, 30,36, 28,41, 24,40,
    19,42, 13,45, 8,44, 3,43, -2,40, -6,36
  };
  static const float africa[] = {
    -5,36, 3,37, 10,37, 20,31, 25,32, 32,31, 34,28, 36,22, 39,15, 43,12,
    48,12, 51,11, 48,4, 41,-2, 40,-10, 40,-16, 35,-22, 32,-26, 27,-34,
    20,-35, 18,-34, 13,-23, 11,-18, 9,-5, 5,4, 0,5, -8,5, -13,8, -17,15,
    -16,21, -13,28, -10,31, -5,36
  };
  static const float madagascar[] = {
    43,-12, 50,-16, 47,-25, 44,-22, 43,-15
  };
  static const float northAmerica[] = {
    -168,65, -160,58, -148,60, -135,58, -130,54, -125,49, -124,40, -120,34,
    -110,23, -106,23, -97,16, -88,16, -83,9, -82,15, -82,28, -80,25, -81,31,
    -76,35, -70,42, -67,45, -60,47, -56,50, -64,60, -78,62, -95,58, -85,67,
    -105,68, -125,70, -140,70, -156,71, -168,66
  };
  static const float greenland[] = {
    -45,60, -42,66, -22,70, -20,76, -32,83, -50,82, -58,76, -53,68
  };
  static const float southAmerica[] = {
    -77,8, -78,1, -81,-5, -75,-14, -70,-18, -71,-30, -73,-40, -75,-48,
    -68,-55, -65,-48, -62,-40, -58,-38, -57,-34, -53,-34, -48,-28, -40,-22,
    -35,-8, -44,-2, -50,0, -52,5, -60,8, -66,11, -72,12
  };
  static const float australia[] = {
    113,-22, 114,-28, 115,-34, 123,-34, 129,-32, 138,-35, 141,-38, 147,-38,
    150,-37, 153,-30, 153,-25, 146,-19, 142,-11, 136,-12, 130,-12, 122,-18
  };
  static const float britain[] = {
    -5,50, -3,53, -3,55, -5,58, -6,57, -5,54, -4,52
  };
  static const float japan[] = {
    140,35, 141,40, 141,43, 137,37, 135,34
  };
  static const float newGuinea[] = {
    131,-2, 141,-3, 150,-7, 141,-9, 132,-7
  };
  static const float sumatra[] = {
    95,5, 100,0, 106,-6, 100,-3
  };
  static const float borneo[] = {
    109,2, 117,5, 119,-2, 110,-4
  };

  struct Poly { const float* ll; int count; };
  static const Poly polys[] = {
    {eurasia,      (int)(sizeof(eurasia)      / (2 * sizeof(float)))},
    {africa,       (int)(sizeof(africa)       / (2 * sizeof(float)))},
    {madagascar,   (int)(sizeof(madagascar)   / (2 * sizeof(float)))},
    {northAmerica, (int)(sizeof(northAmerica) / (2 * sizeof(float)))},
    {greenland,    (int)(sizeof(greenland)    / (2 * sizeof(float)))},
    {southAmerica, (int)(sizeof(southAmerica) / (2 * sizeof(float)))},
    {australia,    (int)(sizeof(australia)    / (2 * sizeof(float)))},
    {britain,      (int)(sizeof(britain)      / (2 * sizeof(float)))},
    {japan,        (int)(sizeof(japan)        / (2 * sizeof(float)))},
    {newGuinea,    (int)(sizeof(newGuinea)    / (2 * sizeof(float)))},
    {sumatra,      (int)(sizeof(sumatra)      / (2 * sizeof(float)))},
    {borneo,       (int)(sizeof(borneo)       / (2 * sizeof(float)))},
  };

  for (auto& poly : polys) woprDrawPoly(poly.ll, poly.count);
}

void woprDrawWorld() {
  int W = 256, H = 128;
  rect(0, 0, W, H);

  // Light dotted lat/long graticule for that map-room look.
  for (int x = 16; x < W; x += 24)
    for (int y = 14; y < H - 12; y += 4) pixel(x, y);
  for (int y = 24; y < H - 12; y += 22)
    for (int x = 4; x < W - 2; x += 4) pixel(x, y);

  woprDrawContinents();
}

void woprDrawArc(const DemoArc& a, float p) {
  if (p <= 0) return;
  float cx = (a.ax + a.bx) / 2.0f;
  float peak = min(a.ay, a.by) - 30.0f;
  if (peak < 14) peak = 14;

  const int steps = 44;
  int prevx = a.ax, prevy = a.ay;
  int lastx = a.ax, lasty = a.ay;
  for (int s = 1; s <= steps; s++) {
    float t = (float)s / steps;
    if (t > p) break;
    float omt = 1.0f - t;
    int x = (int)(omt * omt * a.ax + 2 * omt * t * cx + t * t * a.bx);
    int y = (int)(omt * omt * a.ay + 2 * omt * t * peak + t * t * a.by);
    line(prevx, prevy, x, y);
    prevx = x; prevy = y;
    lastx = x; lasty = y;
  }
  // launch site marker
  fill(a.ax - 1, a.ay - 1, 3, 3);
  // warhead head marker
  fillCircle(lastx, lasty, 1);
}

void woprExplode(int x, int y, int phase) {
  int r = phase % 7;
  circle(x, y, r + 1);
  if (r > 1) circle(x, y, (r + 1) / 2);
  for (int k = 0; k < 8; k++) {
    float a = k * 45.0f * 3.14159f / 180.0f;
    line(x, y, x + (int)((r + 2) * cos(a)), y + (int)((r + 2) * sin(a)));
  }
}



