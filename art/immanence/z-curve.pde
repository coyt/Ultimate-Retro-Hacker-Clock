// piece "z curve"
// why "Every cell gets a number by weaving the bits of where it is; follow the numbers in order and the path writes Z inside Z inside Z."

int depth = 2;
int drawn = 0;
int traced = 0;
int hold = 0;

float cellX(int key, int d) {                    // unweave: even bits are x, odd bits y, the last bit picks a half
  int n = 0;
  for (int i = 0; i < d; i++) n |= (1 & (key >> (2 * i))) << i;
  n |= (1 & (key >> (2 * d))) << d;
  return n;
}

float cellY(int key, int d) {
  int m = 0;
  for (int i = 0; i < d; i++) m |= (1 & (key >> (2 * i + 1))) << i;
  return m;
}

void curve(int d, int first, int upTo) {
  int w = 1 << d;
  float size = 112.0 / w;
  float x0 = (128 - w * size) / 2 + size / 2, y0 = (240 - 2 * w * size) / 2 + size / 2;
  for (int k = first; k < upTo; k++) {
    line(x0 + size * cellY(k, d), y0 + size * cellX(k, d), x0 + size * cellY(k + 1, d), y0 + size * cellX(k + 1, d));
  }
}

void setup() {
  size(240, 128);
  noSmooth();
}

void draw() {
  translate(240, 0);
  rotate(HALF_PI);
  int total = 2 * (1 << depth) * (1 << depth) - 1;
  // The VM canvas persists across frames. Trace the pale path in batches so
  // even the finest curve gets onto the panel without a long-running frame.
  if (traced == 0) background(255);
  if (traced < total) {
    stroke(150);
    strokeWeight(1);
    int end = min(traced + 32, total);
    curve(depth, traced, end);
    traced = end;
    return;
  }
  if (drawn < total) {
    stroke(0);
    strokeWeight(depth < 4 ? 2 : 1);
    int end = min(drawn + constrain(total / 24, 1, 32), total);
    curve(depth, drawn, end);
    drawn = end;
  } else if (++hold > 16) {
    hold = 0;
    drawn = 0;
    traced = 0;
    depth = depth % 5 + 1;
    if (depth == 1) depth = 2;
  }
}
