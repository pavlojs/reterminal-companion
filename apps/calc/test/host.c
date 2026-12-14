// The Calculator app (../app.c) with a stand-in firmware, under the sanitizers:
// the API with no screen, where every shape and text is checked to fall on the
// screen (and the display's inside the display), taps go to the keys' own
// centres, and saved state comes back. Not a picture: that needs a board.
// app.c is included, so the test finds the keys where the app puts them.
#include "../app.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failed, run;
#define CHECK(cond, ...) \
  do { \
    run++; \
    if (!(cond)) failed++, printf("FAIL " __VA_ARGS__), printf("\n"); \
  } while (0)

// ---------------------------------------------------------------- the stand-in firmware

static int W, H, TOP;
static int clipX0, clipY0, clipX1, clipY1;  // where shapes may go now: the screen, or the display
static long shapes, outside;
static char texts[16][400];
static int ntexts;
static const char *lang = "en";
static char store[1100];
static int stored = -1;

static void at(int x0, int y0, int x1, int y1, const char *what) {  // a shape's box, inclusive
  shapes++;
  if (x0 < clipX0 || y0 < clipY0 || x1 >= clipX1 || y1 >= clipY1) {
    if (!outside++) printf("  outside: %s %d,%d - %d,%d (allowed %d,%d - %d,%d)\n", what, x0, y0, x1, y1, clipX0, clipY0, clipX1 - 1, clipY1 - 1);
  }
}
static void fill_rect(int x, int y, int w, int h, int c) { at(x, y, x + w - 1, y + h - 1, "fill_rect"); }
static void rect(int x, int y, int w, int h, int c) { at(x, y, x + w - 1, y + h - 1, "rect"); }
static void round_rect(int x, int y, int w, int h, int r, int c, int f) { at(x, y, x + w - 1, y + h - 1, "round_rect"); }
static int mn(int a, int b) { return a < b ? a : b; }
static int mx(int a, int b) { return a > b ? a : b; }
static void line(int x0, int y0, int x1, int y1, int c) { at(mn(x0, x1), mn(y0, y1), mx(x0, x1), mx(y0, y1), "line"); }
static void circle(int cx, int cy, int r, int c, int f) { at(cx - r, cy - r, cx + r, cy + r, "circle"); }
static void triangle(int x0, int y0, int x1, int y1, int x2, int y2, int c, int f) {
  at(mn(x0, mn(x1, x2)), mn(y0, mn(y1, y2)), mx(x0, mx(x1, x2)), mx(y0, mx(y1, y2)), "triangle");
}
static void thick_line(int x0, int y0, int x1, int y1, int t, int c) {
  at(mn(x0, x1) - t / 2, mn(y0, y1) - t / 2, mx(x0, x1) + t / 2, mx(y0, y1) + t / 2, "thick_line");
}
// About FreeSans: a character (not a byte) 11 px wide in the small fonts, 16 in the 18 pt ones.
static int text_width(int font, const char *s) {
  int chars = 0;
  for (; *s; s++) chars += (*s & 0xC0) != 0x80;
  return chars * (font == STICKY_FONT_TITLE || font == STICKY_FONT_LARGE ? 16 : 11);
}
static void text(int x, int y, int font, int c, const char *s) {
  at(x, y - 26, x + text_width(font, s) - 1, y + 6, "text");
  if (ntexts < 16) snprintf(texts[ntexts++], sizeof texts[0], "%s", s);
}
static uint32_t ms(void) { return 0; }
static int local_time(int *h, int *m, int *s, int *w) { return 0; }
static void lg(const char *l) { printf("  app: %s\n", l); }
static void redraw(void) {}
static void *alloc(uint32_t n) { return calloc(1, n); }
static void fr(void *p) { free(p); }
static int format(char *b, uint32_t n, const char *f, ...) {
  va_list a;
  va_start(a, f);
  int r = vsnprintf(b, n, f, a);
  va_end(a);
  return r;
}
static int read_file(const char *name, uint32_t off, void *b, uint32_t n) { return -1; }
static int64_t utc(void) { return 0; }
static const char *language(void) { return lang; }
static int load(const char *k, void *b, uint32_t n) {
  if (strcmp(k, "state") || stored < 0) return -1;
  int m = stored < (int)n ? stored : (int)n;
  memcpy(b, store, m);
  return m;
}
static int save(const char *k, const void *b, uint32_t n) {
  if (strcmp(k, "state") || n > 1024) return -1;
  memcpy(store, b, n), stored = (int)n;
  return 0;
}
static void text_input(const char *t, const char *h, const char *i, int m, int f) {}

static sticky_api api_for(int w, int h) {
  W = w, H = h, TOP = 44;
  sticky_api a = {STICKY_API_VERSION, sizeof(sticky_api), (int16_t)w, (int16_t)h, (int16_t)TOP,
                  fill_rect, rect, round_rect, line, circle, text, text_width, ms, local_time, lg, redraw, alloc, fr,
                  format, read_file, utc, language, triangle, thick_line, load, save, text_input, 0};
  return a;
}

// ---------------------------------------------------------------- helpers

static const sticky_app *app;

static void draw(void *st, const sticky_api *a) {
  clipX0 = 0, clipY0 = TOP, clipX1 = W, clipY1 = H;
  shapes = outside = 0, ntexts = 0;
  app->draw(st, a);
}

// Taps the key that types `key` at its centre.
static int tap_key(void *st, const sticky_api *a, int key) {
  layout l = layout_of(a);
  for (int row = 0; row < l.rows; row++)
    for (int col = 0; col < l.cols; col++)
      if (key_at(&l, row, col) == key) {
        int x, y, w, h;
        key_box(&l, row, col, &x, &y, &w, &h);
        return app->tap(st, a, x + w / 2, y + h / 2);
      }
  printf("  no key %c\n", key);
  return -1;
}
static void tap_keys(void *st, const sticky_api *a, const char *keys) {
  for (; *keys; keys++) tap_key(st, a, *keys);
}
static const char *shown(void *st) {
  static char d[64];
  calc_display(&((app_state *)st)->saved.calc, d, sizeof d);
  return d;
}
static int drew(const char *t) {
  for (int i = 0; i < ntexts; i++)
    if (!strcmp(texts[i], t)) return 1;
  return 0;
}

// The display's shapes for `keys` stay inside the display, and the digits stay big.
static void display_fits(const sticky_api *a, const char *keys, const char *what) {
  stored = -1;
  void *st = app->open(a);
  tap_keys(st, a, keys);
  app_state *s = (app_state *)st;
  layout l = layout_of(a);
  char d[40];
  calc_display(&s->saved.calc, d, sizeof d);
  clipX0 = l.dx + 2, clipY0 = l.dy + 2, clipX1 = l.dx + l.dw - 2, clipY1 = l.dy + l.dh - 2;
  shapes = outside = 0;
  int digits = draw_display(a, &l, &s->saved.calc, decimal_sign(a), s->line);
  CHECK(outside == 0 && shapes > 0, "%s %s %s: \"%s\" in %d px digits: %ld of %ld shapes outside the display", W > H ? "landscape" : "portrait",
        lang, what, d, digits, outside, shapes);
  CHECK(digits >= 40, "%s %s %s: \"%s\" only %d px tall", W > H ? "landscape" : "portrait", lang, what, d, digits);
  app->close(st, a);
}

int main(void) {
  char *argv[1] = {(char *)&app};
  if (app_main(1, argv) || !app || app->api > STICKY_API_VERSION || !app->event) return puts("no app"), 1;
  CHECK(app->api == 2, "the app is built against api %d, its app.json says 2", app->api);
  const char *langs[] = {"en", "ro"};
  for (int orient = 0; orient < 2; orient++)
    for (int li = 0; li < 2; li++) {
      lang = langs[li];
      sticky_api a = orient ? api_for(800, 480) : api_for(480, 800);
      const char *o = orient ? "landscape" : "portrait";
      stored = -1;
      void *st = app->open(&a);
      CHECK(st != 0, "%s %s: open", o, lang);
      draw(st, &a);
      CHECK(outside == 0 && shapes > 60, "%s %s: the first screen: %ld shapes, %ld outside", o, lang, shapes, outside);

      // Every key is there once, and its box is inside the keys' part.
      layout l = layout_of(&a);
      const char *all = "0123456789.+-*/=C<n%";
      for (const char *k = all; *k; k++) {
        int found = 0;
        for (int row = 0; row < l.rows; row++)
          for (int col = 0; col < l.cols; col++) found += key_at(&l, row, col) == *k;
        CHECK(found == 1, "%s: key %c is there %d times", o, *k, found);
      }
      int x, y, w, h;
      key_box(&l, l.rows - 1, l.cols - 1, &x, &y, &w, &h);
      CHECK(x + w <= W - MARGIN && y + h <= H - MARGIN && w >= 90 && h >= 50, "%s: the last key %d,%d %dx%d", o, x, y, w, h);
      CHECK(l.ky > l.dy + l.dh, "%s: the keys start below the display", o);

      // A sum, tapped.
      tap_keys(st, &a, "12+3*4");
      draw(st, &a);
      CHECK(!strcmp(shown(st), "4"), "%s %s: 12+3x4 shows \"%s\"", o, lang, shown(st));
      CHECK(drew("12 + 3 \xC3\x97 4"), "%s %s: the sum above: \"%s\"", o, lang, ntexts ? texts[0] : "");
      sticky_event ok = {STICKY_EV_OK, 0, 0, 0};
      CHECK(app->event(st, &a, &ok) == STICKY_REDRAW, "%s: OK is =", o);
      draw(st, &a);
      CHECK(!strcmp(shown(st), "24") && drew("12 + 3 \xC3\x97 4 ="), "%s %s: = shows \"%s\"", o, lang, shown(st));
      CHECK(outside == 0, "%s %s: the result's screen: %ld outside", o, lang, outside);

      // The decimal sign follows the language.
      tap_keys(st, &a, "C1.5+1=");
      draw(st, &a);
      CHECK(drew(li ? "1,5 + 1 =" : "1.5 + 1 ="), "%s %s: the decimal sign: \"%s\"", o, lang, ntexts ? texts[0] : "");

      // The buttons and swipes the app leaves to the board.
      sticky_event move = {STICKY_EV_MOVE, 1, 0, 0}, swipe = {STICKY_EV_SWIPE, -200, 0, 0};
      CHECK(app->event(st, &a, &move) == STICKY_IGNORED, "%s: UP / DOWN change app", o);
      CHECK(app->event(st, &a, &swipe) == STICKY_IGNORED, "%s: swipes are the board's", o);

      // Taps: on the display nothing, between two keys one of them, anywhere no crash.
      tap_keys(st, &a, "C7");
      CHECK(app->tap(st, &a, l.dx + l.dw / 2, l.dy + l.dh / 2) == 0, "%s: a tap on the display does nothing", o);
      int x1, y1, w1, h1;
      key_box(&l, 1, 0, &x, &y, &w, &h);  // 7 in portrait, 4 in landscape
      key_box(&l, 1, 1, &x1, &y1, &w1, &h1);
      app->tap(st, &a, (x + w + x1) / 2, y + h / 2);
      CHECK(strlen(shown(st)) == 2, "%s: a tap between two keys types one of them: \"%s\"", o, shown(st));
      for (int ty = 0; ty < H; ty += 7)
        for (int tx = 0; tx < W; tx += 7) app->tap(st, &a, tx, ty);
      draw(st, &a);
      CHECK(outside == 0, "%s %s: after taps all over: %ld outside", o, lang, outside);

      // A sum longer than the line: it's cut from the start, and still fits.
      tap_keys(st, &a, "C");
      for (int i = 0; i < 12; i++) tap_keys(st, &a, "123456789+");
      draw(st, &a);
      CHECK(outside == 0, "%s %s: a long sum: %ld outside", o, lang, outside);
      CHECK(ntexts && !strncmp(texts[0], "\xE2\x80\xA6 ", 4), "%s %s: a long sum is cut at a space: \"%s\"", o, lang, ntexts ? texts[0] : "");

      // Kept when the app closes, back when it opens.
      tap_keys(st, &a, "C2*3=");
      app->close(st, &a);
      CHECK(stored == (int)sizeof(saved_state), "%s: saved %d bytes", o, stored);
      st = app->open(&a);
      CHECK(!strcmp(shown(st), "6"), "%s: opened again it shows \"%s\"", o, shown(st));
      app->close(st, &a);
      // A saved state that doesn't make sense: a fresh one.
      ((saved_state *)store)->calc.n = 999;
      st = app->open(&a);
      CHECK(!strcmp(shown(st), "0"), "%s: a broken saved state gives \"%s\"", o, shown(st));
      app->close(st, &a);
      // A typed number with no end (the file can be on the card, outside the signature): a fresh one.
      st = app->open(&a);
      tap_keys(st, &a, "C12");
      app->close(st, &a);
      memset(((saved_state *)store)->calc.num[0].text, 'a', CALC_TEXT);
      st = app->open(&a);
      CHECK(!strcmp(shown(st), "0"), "%s: a saved number with no end gives \"%s\"", o, shown(st));
      tap_keys(st, &a, "5");
      CHECK(!strcmp(shown(st), "5"), "%s: and a key after it gives \"%s\"", o, shown(st));
      app->close(st, &a);
      stored = 10;
      st = app->open(&a);
      CHECK(!strcmp(shown(st), "0"), "%s: a short saved state gives \"%s\"", o, shown(st));
      app->close(st, &a);

      // The longest the display can show, inside it and still big.
      display_fits(&a, "n123456789012.", "the longest typed number");
      display_fits(&a, "1/3/1000000=n", "the longest result");
      display_fits(&a, "5/0=", "an error");
      display_fits(&a, "7", "one digit");
      display_fits(&a, "123456789*10000=", "a result in E notation");
    }
  printf("calc app: %d of %d passed\n", run - failed, run);
  return failed ? 1 : 0;
}
