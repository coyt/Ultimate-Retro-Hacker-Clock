// piece "doppler"
// why "It goes past, and the sound is squeezed in front of it and stretched out behind."

void setup() {
  size(240, 128);
  noSmooth();
}

float sourceY(int t) { return t - width / 12; }         // one pixel a frame, from above the top edge

void draw() {
  // The VM surface is landscape. Draw in portrait coordinates, then the panel
  // driver maps this canvas back to the upright 128 x 240 picture.
  translate(240, 0);
  rotate(HALF_PI);
  background(255);
  int P = width + width / 6;                            // frames to cross the frame, and a little over
  int now = (frameCount + P / 3) % P;
  float cx = 64, c = 2;                         // sound runs twice as fast as it does
  noFill();
  strokeWeight(1);
  for (int k = 0; k < 24; k++) {                        // it calls out every eighth frame
    int te = (now / 8 - k) * 8;
    if (te < 0) break;
    float r = (now - te) * c;
    stroke(constrain(r, 0, 200));
    ellipse(cx, sourceY(te), r * 2, r * 2);
  }
  float sy = sourceY(now);
  stroke(0);
  fill(0);
  ellipse(cx, sy, 8, 8);
  line(cx, sy, cx, sy + 12);
  stroke(190);
  line(5, 0, 5, 240);
}
