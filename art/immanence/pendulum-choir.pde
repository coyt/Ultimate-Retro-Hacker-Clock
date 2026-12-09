// piece "pendulum choir"
// why "Twelve swings that started together drift apart and find each other again. I trust that."

void setup() {
  size(240, 128);
}

void draw() {
  // The VM surface is landscape. Draw in portrait coordinates, then the panel
  // driver maps this canvas back to the upright 128 x 240 picture.
  translate(240, 0);
  rotate(HALF_PI);
  background(255);
  float f = frameCount;
  for (int i = 0; i < 12; i++) {
    float px = 8 + i * 10;
    float len = 40 + i * 14;
    float ang = 0.20 * sin(f * (0.11 + i * 0.0133) + i * 0.4);
    float bx = px + len * sin(ang), by = 20 + len * cos(ang);
    stroke(0);
    strokeWeight(1);
    line(px, 20, bx, by);                        // the rod, all business
    noStroke();
    fill(0);
    ellipse(bx, by, 7, 7);                      // the bob, all feeling
  }
}
