// piece "ceiling fan"
// why "Lying on the floor in summer, watching the fan's blades and their shadows chase each other."

void blades(float a, float cx, float cy, int g) {
  fill(g);
  noStroke();
  for (int i = 0; i < 4; i++) {
    push();
    translate(cx, cy);
    rotate(a + HALF_PI * i);
    quad(8, -4, 54, -7, 54, 7, 8, 4);
    pop();
  }
}

void setup() {
  size(240, 128);
  noSmooth();
}

void draw() {
  // The VM surface is landscape. Draw in portrait coordinates, then the panel
  // driver maps this canvas back to the upright 128 x 240 picture.
  translate(240, 0);
  rotate(HALF_PI);
  float a = TWO_PI * frameCount / 120;
  background(255);
  blades(a + PI / 32, 64 + 12, 120 + 6, 192);   // the shadow on the ceiling, a little behind
  blades(a, 64, 120, 0);
  stroke(0);
  fill(255);
  circle(64, 120, 20);
  fill(0);
  circle(64, 120, 8);
}
