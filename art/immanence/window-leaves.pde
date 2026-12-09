// piece "window leaves"
// why "I wanted to see how window leaves would settle onto this small sheet."
void setup() { size(240, 128); }
void draw() {
  translate(240, 0);
  rotate(HALF_PI);
  background(255);
  stroke(0); noFill();
  rect(9, 12, 110, 211); line(64, 12, 64, 223);
  line(9, 194, 119, 194);
  fill(0); rect(41, 184, 46, 31);
  float t = frameCount * 0.016;
  for (int i = 0; i < 7; i++) {
    float x = 64 + (i-3.0)*13;
    float y = 95 + 18*sin(t+i);
    line(64, 186, x, y);
    noFill(); ellipse(x+3, y, 13, 6);
  }
}
