// piece "even and random"
// why "Above, points placed by reversing the digits of the counting numbers; below, points thrown at random. The same count on each side, and only one side leaves holes."

int n = 1;

float reverse(int k, int base) {                 // the digits of k, mirrored behind the point
  float f = 1, r = 0;
  while (k > 0) {
    f /= base;
    r += f * (k % base);
    k /= base;
  }
  return r;
}

void setup() {
  size(240, 128);
  noSmooth();
  background(255);
}

void draw() {
  translate(240, 0);
  rotate(HALF_PI);
  if (n > 1800) {                                // full: wash and begin again
    fade(80);
    if (frameCount % 40 == 0) n = 1;
    return;
  }
  noStroke();
  fill(0);
  float h = 116;
  for (int k = 0; k < 30; k++) {
    rect(reverse(n, 2) * 128, reverse(n, 3) * h, 1, 1);          // Halton: bases two and three
    rect(cellRandom(n, 0, frameCount / 2000) * 128, 240 - h + cellRandom(n, 1, frameCount / 2000) * h, 1, 1);
    n++;
  }
  fill(160);
  rect(0, 119, 128, 2);
  patternRect("flat", 4, 0, 119, 128, 2);
}
