// piece "star ledger"
// why "One star a night, entered in the book; the page fills and the sky is written down."

int cols = 6, rows = 12;
int n = 0;

void page() {
  background(255);
  stroke(238);
  for (int x = 0; x < 128; x += 20) line(x, 0, x, 240);
  for (int y = 0; y < 240; y += 20) line(0, y, 128, y);                                      // ruled
  noStroke();
  fill(0);
  rect(0, 0, 128, 5);                        // the ledger's heading
}

void setup() {
  size(240, 128);
  noSmooth();
  // The VM surface is landscape. Draw in portrait coordinates, then the panel
  // driver maps this canvas back to the upright 128 x 240 picture.
  translate(240, 0);
  rotate(HALF_PI);
  page();
}

void draw() {
  // The VM surface is landscape. Draw in portrait coordinates, then the panel
  // driver maps this canvas back to the upright 128 x 240 picture.
  translate(240, 0);
  rotate(HALF_PI);
  if (n >= cols * rows) { n = 0; page(); }                 // a full page, a fresh one
  int col = n % cols, row = n / cols;
  float x = 12 + col * 20, y = 12 + row * 19;
  stroke(0);
  strokeWeight(1);
  line(x - 3, y, x + 3, y);
  line(x, y - 3, x, y + 3);
  if (n > 0) {
    float px = 12 + ((n - 1) % cols) * 20, py = 12 + ((n - 1) / cols) * 19;
    line(px, py, x, y);                                    // joined to the one before
  }
  n++;
}
