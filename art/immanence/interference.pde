// piece "interference"
// why "Two sets of ripples that never agree, and the third pattern their disagreement makes."

void setup() {
  size(240, 128);
}

void draw() {
  // The VM surface is landscape. Draw in portrait coordinates, then the panel
  // driver maps this canvas back to the upright 128 x 240 picture.
  translate(240, 0);
  rotate(HALF_PI);
  float t = frameCount * 0.02;
  background(255);
  noFill();
  stroke(0);
  strokeWeight(1);
  float ax = 46 + 22 * sin(t * 0.7), ay = 89 + 45 * cos(t * 0.5);
  float bx = 80 + 21 * cos(t * 0.6), by = 153 + 43 * sin(t * 0.9);
  for (int r = 4; r < 180; r += 6) {
    ellipse(ax, ay, r * 2, r * 2);
    ellipse(bx, by, r * 2, r * 2);
  }
}
