// Calculator: a pocket calculator's keys and a big seven-segment display. The
// sums are calc_core.c's (tested on a computer); this file draws them and turns
// taps into keys. Everything goes through `api` (sdk/sticky_app.h).
//
// Portrait: the display, then 4 keys across and 5 down. Landscape: the display,
// then 5 across and 4 down. The OK button is =. What's on the display is kept
// when the app closes, so it's there when it opens again.
#include "sticky_app.h"
#include "calc_core.h"

enum { MARGIN = 12, GAP = 10 };

static const char KEYS_PORTRAIT[5][4] = {
    {CALC_CLEAR, CALC_BACK, CALC_PERCENT, CALC_DIV},
    {'7', '8', '9', CALC_MUL},
    {'4', '5', '6', CALC_SUB},
    {'1', '2', '3', CALC_ADD},
    {CALC_NEGATE, '0', CALC_POINT, CALC_EQUALS},
};
static const char KEYS_LANDSCAPE[4][5] = {
    {'7', '8', '9', CALC_DIV, CALC_CLEAR},
    {'4', '5', '6', CALC_MUL, CALC_BACK},
    {'1', '2', '3', CALC_SUB, CALC_PERCENT},
    {CALC_NEGATE, '0', CALC_POINT, CALC_ADD, CALC_EQUALS},
};

// What's kept between openings: the whole state, behind a mark that changes with its shape.
#define SAVED_MARK (0x43414C00u + 1u)  // "CAL" and a version
typedef struct {
  unsigned mark;
  calc_state calc;
} saved_state;
_Static_assert(sizeof(saved_state) <= 1024, "api->save keeps at most 1 KB");

// The app's state (in PSRAM): what's kept, and the line above the number, drawn from here
// rather than from the board's loop, whose stack is small.
typedef struct {
  saved_state saved;
  char line[CALC_LINE];
} app_state;

typedef struct {
  int landscape;
  int dx, dy, dw, dh;  // the display
  int kx, ky, kw, kh;  // the keys, all of them
  int cols, rows;
} layout;

static layout layout_of(const sticky_api *api) {
  layout l;
  int w = api->width, top = api->top, h = api->height;
  l.landscape = w > h;
  l.cols = l.landscape ? 5 : 4, l.rows = l.landscape ? 4 : 5;
  l.dx = MARGIN, l.dy = top + MARGIN, l.dw = w - 2 * MARGIN;
  l.dh = l.landscape ? 150 : 222;
  l.kx = MARGIN, l.ky = l.dy + l.dh + MARGIN, l.kw = w - 2 * MARGIN, l.kh = h - MARGIN - l.ky;
  return l;
}

static int key_at(const layout *l, int row, int col) {
  return l->landscape ? KEYS_LANDSCAPE[row][col] : KEYS_PORTRAIT[row][col];
}
// Key (row, col)'s box.
static void key_box(const layout *l, int row, int col, int *x, int *y, int *w, int *h) {
  int x0 = l->kx + col * (l->kw + GAP) / l->cols, x1 = l->kx + (col + 1) * (l->kw + GAP) / l->cols - GAP;
  int y0 = l->ky + row * (l->kh + GAP) / l->rows, y1 = l->ky + (row + 1) * (l->kh + GAP) / l->rows - GAP;
  *x = x0, *y = y0, *w = x1 - x0, *h = y1 - y0;
}

static char decimal_sign(const sticky_api *api) {
  return calc_decimal_sign(api->language ? api->language() : "en");
}

// ---------------------------------------------------------------- the seven-segment display

// Segments: a top, b top right, c bottom right, d bottom, e bottom left, f top left, g middle.
enum { SA = 1, SB = 2, SC = 4, SD = 8, SE = 16, SF = 32, SG = 64 };
static int segments(char ch) {
  switch (ch) {
    case '0': return SA | SB | SC | SD | SE | SF;
    case '1': return SB | SC;
    case '2': return SA | SB | SD | SE | SG;
    case '3': return SA | SB | SC | SD | SG;
    case '4': return SB | SC | SF | SG;
    case '5': return SA | SC | SD | SF | SG;
    case '6': return SA | SC | SD | SE | SF | SG;
    case '7': return SA | SB | SC;
    case '8': return SA | SB | SC | SD | SE | SF | SG;
    case '9': return SA | SB | SC | SD | SF | SG;
    case '-': return SG;
    case 'E': return SA | SD | SE | SF | SG;
    case 'r': return SE | SG;
    case 'o': return SC | SD | SE | SG;
  }
  return 0;
}

typedef struct {
  int h, w, t, space;  // a digit's height and width, the segments' thickness, the space after a digit
} seg_size;

static seg_size seg_size_for(int h) {
  seg_size s;
  s.h = h, s.w = h * 52 / 100, s.t = h / 8;
  if (s.t < 4) s.t = 4;
  s.t &= ~1;  // even, so its halves meet in the middle
  s.space = h * 16 / 100;
  return s;
}
static int is_point(char ch) { return ch == '.' || ch == ','; }
// A character's width. A 1 is narrow, as in most LCD faces: in a digit's whole width it
// stands apart from the digit before it, and 1.21927 reads as 1.2 1927.
static int seg_cell(const seg_size *s, char ch) { return is_point(ch) ? s->t : ch == '1' ? s->t * 2 : s->w; }
static int seg_width(const seg_size *s, const char *text) {
  int w = 0;
  for (const char *p = text; *p; p++) w += seg_cell(s, *p) + s->space;
  return w > 0 ? w - s->space : 0;
}

// A segment: a bar with pointed ends, from (x0, y0) to (x1, y1), level or upright.
static void bar(const sticky_api *api, int x0, int y0, int x1, int y1, int t) {
  int r = t / 2;
  if (y0 == y1) {
    api->fill_rect(x0 + r, y0 - r, x1 - x0 - 2 * r + 1, t, STICKY_INK);
    api->triangle(x0, y0, x0 + r, y0 - r, x0 + r, y0 + r - 1, STICKY_INK, 1);
    api->triangle(x1, y0, x1 - r, y0 - r, x1 - r, y0 + r - 1, STICKY_INK, 1);
  } else {
    api->fill_rect(x0 - r, y0 + r, t, y1 - y0 - 2 * r + 1, STICKY_INK);
    api->triangle(x0, y0, x0 - r, y0 + r, x0 + r - 1, y0 + r, STICKY_INK, 1);
    api->triangle(x0, y1, x0 - r, y1 - r, x0 + r - 1, y1 - r, STICKY_INK, 1);
  }
}

static void seg_char(const sticky_api *api, const seg_size *s, int x, int y, char ch) {
  int t = s->t, g = t / 4 + 1;  // the gap where two segments meet
  int l = x + t / 2, r = x + seg_cell(s, ch) - t / 2, top = y + t / 2, mid = y + s->h / 2, bot = y + s->h - t / 2;
  int on = segments(ch);
  if (on & SA) bar(api, l + g, top, r - g, top, t);
  if (on & SG) bar(api, l + g, mid, r - g, mid, t);
  if (on & SD) bar(api, l + g, bot, r - g, bot, t);
  if (on & SF) bar(api, l, top + g, l, mid - g, t);
  if (on & SB) bar(api, r, top + g, r, mid - g, t);
  if (on & SE) bar(api, l, mid + g, l, bot - g, t);
  if (on & SC) bar(api, r, mid + g, r, bot - g, t);
}

// text right-aligned at `right`, its digits' bottom at `bottom`; '.' as dec.
static void seg_text(const sticky_api *api, const seg_size *s, int right, int bottom, const char *text, char dec) {
  int x = right - seg_width(s, text), y = bottom - s->h;
  for (const char *p = text; *p; p++) {
    if (is_point(*p)) {
      api->fill_rect(x, bottom - s->t, s->t, s->t, STICKY_INK);
      if (dec == ',') api->triangle(x + s->t - 1, bottom - 1, x + s->t - 1, bottom + s->t / 2, x - s->t / 3, bottom + s->t, STICKY_INK, 1);
    } else {
      seg_char(api, s, x, y, *p);
    }
    x += seg_cell(s, *p) + s->space;
  }
}

// ---------------------------------------------------------------- the keys

static void centre_text(const sticky_api *api, int cx, int cy, int font, int colour, const char *t) {
  int cap = font == STICKY_FONT_TITLE ? 25 : 17;  // about the height of a digit
  api->text(cx - api->text_width(font, t) / 2, cy + cap / 2, font, colour, t);
}

static void draw_key(const sticky_api *api, int key, int x, int y, int w, int h, char dec) {
  int filled = key == CALC_ADD || key == CALC_SUB || key == CALC_MUL || key == CALC_DIV || key == CALC_EQUALS;
  int cx = x + w / 2, cy = y + h / 2, ink = filled ? STICKY_PAPER : STICKY_INK;
  if (filled) api->round_rect(x, y, w, h, 12, STICKY_INK, 1);
  else api->round_rect(x, y, w, h, 12, STICKY_INK, 0), api->round_rect(x + 1, y + 1, w - 2, h - 2, 11, STICKY_INK, 0);
  int r = (h < w ? h : w) / 5;  // the size of a drawn sign
  if (r > 18) r = 18;
  int t = r / 4 + 2;
  if (key >= '0' && key <= '9') {
    char one[2] = {(char)key, 0};
    centre_text(api, cx, cy, STICKY_FONT_TITLE, ink, one);
  } else if (key == CALC_ADD) {
    api->thick_line(cx - r, cy, cx + r, cy, t, ink);
    api->thick_line(cx, cy - r, cx, cy + r, t, ink);
  } else if (key == CALC_SUB) {
    api->thick_line(cx - r, cy, cx + r, cy, t, ink);
  } else if (key == CALC_MUL) {
    int d = r * 3 / 4;
    api->thick_line(cx - d, cy - d, cx + d, cy + d, t, ink);
    api->thick_line(cx - d, cy + d, cx + d, cy - d, t, ink);
  } else if (key == CALC_DIV) {
    api->thick_line(cx - r, cy, cx + r, cy, t, ink);
    api->circle(cx, cy - r * 2 / 3 - 2, t / 2 + 2, ink, 1);
    api->circle(cx, cy + r * 2 / 3 + 2, t / 2 + 2, ink, 1);
  } else if (key == CALC_EQUALS) {
    api->thick_line(cx - r, cy - r / 3 - 1, cx + r, cy - r / 3 - 1, t, ink);
    api->thick_line(cx - r, cy + r / 3 + 1, cx + r, cy + r / 3 + 1, t, ink);
  } else if (key == CALC_POINT) {  // a big dot (or comma): the font's is a few pixels
    api->circle(cx, cy + r / 2, 5, ink, 1);
    if (dec == ',') api->thick_line(cx + 3, cy + r / 2 + 2, cx - 2, cy + r / 2 + 11, 2, ink);
  } else if (key == CALC_NEGATE) {
    centre_text(api, cx, cy, STICKY_FONT_TITLE, ink, "\xC2\xB1");  // ±
  } else if (key == CALC_PERCENT) {
    centre_text(api, cx, cy, STICKY_FONT_TITLE, ink, "%");
  } else if (key == CALC_CLEAR) {
    centre_text(api, cx, cy, STICKY_FONT_TITLE, ink, "C");
  } else if (key == CALC_BACK) {  // a key with a point to the left, and an x on it
    int bw = r * 2 + 12, bh = r * 3 / 2 + 4, bx = cx - bw / 2 + 6, top = cy - bh / 2, bot = cy + bh / 2, tip = bx - bh / 2;
    api->thick_line(tip, cy, bx, top, 2, ink);
    api->thick_line(tip, cy, bx, bot, 2, ink);
    api->thick_line(bx, top, bx + bw, top, 2, ink);
    api->thick_line(bx, bot, bx + bw, bot, 2, ink);
    api->thick_line(bx + bw, top, bx + bw, bot, 2, ink);
    int d = bh / 4, xc = bx + bw / 2;
    api->thick_line(xc - d, cy - d, xc + d, cy + d, 2, ink);
    api->thick_line(xc - d, cy + d, xc + d, cy - d, 2, ink);
  }
}

// ---------------------------------------------------------------- the app

static void *calc_open(const sticky_api *api) {
  app_state *a = (app_state *)api->alloc(sizeof(app_state));
  if (!a) return 0;
  saved_state *s = &a->saved;
  int n = api->load ? api->load("state", s, sizeof *s) : -1;
  if (n != (int)sizeof *s || s->mark != SAVED_MARK || !calc_valid(&s->calc)) {  // the file isn't signed
    s->mark = SAVED_MARK;
    calc_reset(&s->calc);
  }
  return a;
}

static void calc_close(void *state, const sticky_api *api) {
  app_state *a = (app_state *)state;
  if (a && api->save) api->save("state", &a->saved, sizeof a->saved);
  api->free(state);
}

// Cuts the start of the sum until it fits `width`, with an ellipsis where it was cut: whole
// numbers and operators, so what's left starts at a space ("… ÷ 7 + 2 ="), never inside a
// number. In place: the ellipsis (3 bytes) takes the room of what was cut.
static void fit_from_end(const sticky_api *api, int font, char *line, int width) {
  if (api->text_width(font, line) <= width) return;
  const char *dots = "\xE2\x80\xA6";
  int room = width - api->text_width(font, dots), from = 0;
  while (line[from]) {
    from++;
    while (line[from] && line[from] != ' ') from++;
    if (from >= 3 && api->text_width(font, line + from) <= room) break;
  }
  int i = 0;
  if (!line[from]) {  // nothing fits: the ellipsis alone
    for (; dots[i]; i++) line[i] = dots[i];
    line[i] = 0;
    return;
  }
  for (; dots[i]; i++) line[i] = dots[i];
  for (int j = from; (line[i] = line[j]) != 0; i++, j++) {}
}

// Inside the display: the sum above, the number big below it. line: CALC_LINE bytes to
// write the sum in. Returns the digits' height.
static int draw_display(const sticky_api *api, const layout *l, const calc_state *c, char dec, char *line) {
  calc_expression(c, line, CALC_LINE, dec);
  int pad = 18, right = l->dx + l->dw - pad;
  fit_from_end(api, STICKY_FONT_LARGE, line, l->dw - 2 * pad);
  if (line[0]) api->text(right - api->text_width(STICKY_FONT_LARGE, line), l->dy + 44, STICKY_FONT_LARGE, STICKY_INK, line);

  char shown[40];
  calc_display(c, shown, sizeof shown);
  if (dec == ',')
    for (char *p = shown; *p; p++)
      if (*p == '.') *p = ',';
  // As big as fits: up to 130 px tall, smaller for a long number.
  int bottom = l->dy + l->dh - pad - (dec == ',' ? 4 : 0), h = bottom - (l->dy + 62);
  if (h > 130) h = 130;
  seg_size sz = seg_size_for(h);
  while (h > 20 && seg_width(&sz, shown) > l->dw - 2 * pad) sz = seg_size_for(h -= 2);
  seg_text(api, &sz, right, bottom, shown, dec);
  return sz.h;
}

static void calc_draw(void *state, const sticky_api *api) {
  app_state *a = (app_state *)state;
  if (!a) {  // no memory for the state (under 1 KB): say so in a way every language reads
    seg_size sz = seg_size_for(60);
    seg_text(api, &sz, api->width - MARGIN - 18, api->top + 100, "Error", '.');
    return;
  }
  layout l = layout_of(api);
  char dec = decimal_sign(api);
  api->round_rect(l.dx, l.dy, l.dw, l.dh, 14, STICKY_INK, 0);
  api->round_rect(l.dx + 1, l.dy + 1, l.dw - 2, l.dh - 2, 13, STICKY_INK, 0);
  draw_display(api, &l, &a->saved.calc, dec, a->line);
  for (int row = 0; row < l.rows; row++)
    for (int col = 0; col < l.cols; col++) {
      int x, y, w, kh;
      key_box(&l, row, col, &x, &y, &w, &kh);
      draw_key(api, key_at(&l, row, col), x, y, w, kh, dec);
    }
}

static int calc_tap(void *state, const sticky_api *api, int x, int y) {
  app_state *a = (app_state *)state;
  if (!a) return 0;
  layout l = layout_of(api);
  // Each key has its share of the gaps around it, so a tap between two keys still counts.
  if (x < l.kx - GAP / 2 || x >= l.kx + l.kw + GAP / 2 || y < l.ky - GAP / 2 || y >= l.ky + l.kh + GAP / 2) return 0;
  int col = (x - l.kx + GAP / 2) * l.cols / (l.kw + GAP), row = (y - l.ky + GAP / 2) * l.rows / (l.kh + GAP);
  if (col < 0) col = 0;
  if (col >= l.cols) col = l.cols - 1;
  if (row < 0) row = 0;
  if (row >= l.rows) row = l.rows - 1;
  calc_key(&a->saved.calc, key_at(&l, row, col));
  return 1;
}

static int calc_event(void *state, const sticky_api *api, const sticky_event *e) {
  app_state *a = (app_state *)state;
  if (!a || e->type != STICKY_EV_OK) return STICKY_IGNORED;  // UP / DOWN and swipes: the board's own
  calc_key(&a->saved.calc, CALC_EQUALS);
  return STICKY_REDRAW;
}

static const sticky_app calc_app = {2, sizeof(sticky_app), calc_open, calc_draw, calc_tap, calc_close, calc_event};
STICKY_APP(calc_app)
