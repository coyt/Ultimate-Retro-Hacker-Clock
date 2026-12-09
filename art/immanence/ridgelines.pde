// piece "ridgelines"
// why "Sixteen horizons stacked like breaths, each one hiding the one behind it."

void setup() {
  size(240, 128);
}

void draw() {
  // The VM surface is landscape. Draw in portrait coordinates, then the panel
  // driver maps this canvas back to the upright 128 x 240 picture.
  translate(240, 0);
  rotate(HALF_PI);
  float t = frameCount * 0.04;
  background(255);
  for (int row = 0; row < 16; row++) {
    float base = 59 + row * 11;
    fill(255);                                   // each ridge is paper, so it hides the ones behind
    stroke(0);
    strokeWeight(1);
    beginShape();
    vertex(0, 240);
    for (int x = 0; x <= 128; x += 3) {
      float mid = 1 - abs(x - 64) / 64.0;      // tall in the middle, flat at the edges
      float h = noise(x * 0.05, row * 0.4, t) * 74 * mid * mid;
      vertex(x, base - h);
    }
    vertex(128, 240);
    endShape(CLOSE);
  }
}
