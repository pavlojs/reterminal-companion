// The calculator's sums (calc_core.h). No C library: an app gets only the
// SDK's minilibc, so the few string helpers are here, and numbers are turned
// into text without printf (the SDK's format has no %f).
#include "calc_core.h"

typedef unsigned long long u64;

static const double TOO_BIG = 1e100;  // a result this big (or bigger) is an error
static const double P10[23] = {1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
                               1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};

// 10 to the e. Exact from 1e0 to 1e22, so a typed number divided by one is the number itself.
static double pow10i(int e) {
  int k = e < 0 ? -e : e;
  double r = 1;
  for (; k > 22; k -= 22) r *= 1e22;
  r *= P10[k];
  return e < 0 ? 1 / r : r;
}
static int finite(double v) { return v == v && v - v == 0; }  // not NaN, not infinite
static double absd(double v) { return v < 0 ? -v : v; }
// The power of ten of v > 0: 10^e <= v < 10^(e + 1).
static int exponent(double v) {
  int e = 0;
  if (v >= 1)
    while (e < 400 && v >= pow10i(e + 1)) e++;
  else
    while (e > -400 && v < pow10i(e)) e--;
  return e;
}

static int len(const char *s) {
  int n = 0;
  while (s[n]) n++;
  return n;
}
static void copy(char *d, const char *s, int n) {
  int i = 0;
  for (; s[i] && i < n - 1; i++) d[i] = s[i];
  d[i] = 0;
}
static int same(const char *a, const char *b) {
  while (*a && *a == *b) a++, b++;
  return *a == *b;
}
// Appends s to the text in out (n bytes in all), as much as fits.
static void add_text(char *out, int n, const char *s) {
  int at = len(out);
  copy(out + at, s, n - at);
}
static int digits_of(u64 m, char *d) {  // m's digits, most significant first; returns how many
  char rev[24];
  int k = 0;
  do rev[k++] = (char)('0' + m % 10), m /= 10;
  while (m);
  for (int i = 0; i < k; i++) d[i] = rev[k - 1 - i];
  d[k] = 0;
  return k;
}

double calc_parse(const char *t) {
  int neg = *t == '-', frac = -1;
  u64 m = 0;
  for (t += neg; *t; t++) {
    if (*t == '.') {
      frac = 0;
      continue;
    }
    m = m * 10 + (u64)(*t - '0');
    if (frac >= 0) frac++;
  }
  double v = (double)m;  // 12 digits at most: exact
  if (frac > 0) v /= pow10i(frac);
  return neg ? -v : v;
}

// a + b, or a - b. A double can't hold 0.1 exactly, so 0.1 + 0.2 - 0.3 would leave 5.6E-17
// where a person expects 0: the result is rounded to 15 digits of the larger of the two,
// below which a double's error is.
static double add(double a, double b, int subtract) {
  double r = subtract ? a - b : a + b, big = absd(a) > absd(b) ? absd(a) : absd(b);
  if (big == 0 || !finite(r)) return r;
  int k = 14 - exponent(big);
  if (k < 0 || k > 22) return r;  // already whole at 15 digits, or too small to matter
  double s = r * P10[k];          // under 2E15: a whole number of it fits a u64 exactly
  double whole = s < 0 ? -(double)(u64)(-s + 0.5) : (double)(u64)(s + 0.5);
  return whole / P10[k];
}

int calc_format(double v, char *out, int n) {
  if (!finite(v) || v >= TOO_BIG || v <= -TOO_BIG) {
    copy(out, "Error", n);
    return 0;
  }
  char buf[40], d[24];
  int k = 0;
  if (v < 0) buf[k++] = '-', v = -v;
  if (v < 1e-99) {  // and -0
    copy(out, "0", n);
    return 1;
  }
  int e = exponent(v);
  if (e < CALC_DIGITS && e >= -6) {
    // Up to CALC_DIGITS digits in all: from 0.00000123456 to 999999999999.
    int frac = e >= 0 ? CALC_DIGITS - 1 - e : CALC_DIGITS - 1;
    int nd = digits_of((u64)(v * P10[frac] + 0.5), d);
    if (nd <= frac) {  // 0.0...: leading zeros
      int pad = frac + 1 - nd;
      for (int i = nd; i >= 0; i--) d[i + pad] = d[i];
      for (int i = 0; i < pad; i++) d[i] = '0';
      nd = frac + 1;
    }
    int whole = nd - frac;
    if (whole <= CALC_DIGITS) {  // else rounding carried it to 13 digits: written as 1E12 below
      for (int i = 0; i < whole; i++) buf[k++] = d[i];
      int last = nd;
      while (last > whole && d[last - 1] == '0') last--;
      if (last > whole) {
        buf[k++] = '.';
        for (int i = whole; i < last; i++) buf[k++] = d[i];
      }
      buf[k] = 0;
      copy(out, buf, n);
      return 1;
    }
  }
  // 1.23456789E15: nine digits, so the longest (-1.23456789E-99) still fits the display.
  double mant = e >= 0 ? v / pow10i(e) : v * pow10i(-e);
  u64 m = (u64)(mant * 1e8 + 0.5);
  if (m >= 1000000000ULL) m = (m + 5) / 10, e++;
  if (m < 100000000ULL) m = (u64)(mant * 1e9 + 0.5), e--;
  int nd = digits_of(m, d);
  while (nd > 1 && d[nd - 1] == '0') nd--;
  buf[k++] = d[0];
  if (nd > 1) {
    buf[k++] = '.';
    for (int i = 1; i < nd; i++) buf[k++] = d[i];
  }
  buf[k++] = 'E';
  if (e < 0) buf[k++] = '-', e = -e;
  k += digits_of((u64)e, buf + k);
  copy(out, buf, n);
  return 1;
}

char calc_decimal_sign(const char *language) {
  return language && !same(language, "en") ? ',' : '.';
}

// ---------------------------------------------------------------- the sum

static double value(const calc_number *x) { return x->computed ? x->value : calc_parse(x->text); }
static int empty(const calc_number *x) { return !x->computed && !x->text[0]; }
static void clear(calc_number *x) { x->value = 0, x->text[0] = 0, x->computed = 0; }
static void set(calc_number *x, double v) { x->value = v, x->text[0] = 0, x->computed = 1; }
static int in_range(double v) { return finite(v) && v < TOO_BIG && v > -TOO_BIG; }
static int times(char op) { return op == CALC_MUL || op == CALC_DIV; }

// num[from..to] with the operators between them, x and / first. 0 when it can't be
// worked out: divided by 0, or too big.
static int work_out(const calc_state *c, int from, int to, double *out) {
  double sum = 0, term = value(&c->num[from]);
  char sum_op = CALC_ADD;
  for (int i = from; i < to; i++) {
    double b = value(&c->num[i + 1]);
    char op = c->op[i];
    if (op == CALC_MUL) term *= b;
    else if (op == CALC_DIV) {
      if (b == 0) return 0;
      term /= b;
    } else {
      sum = add(sum, term, sum_op == CALC_SUB);
      sum_op = op, term = b;
    }
    if (!finite(term)) return 0;
  }
  double r = add(sum, term, sum_op == CALC_SUB);
  if (!in_range(r)) return 0;
  *out = r > -1e-99 && r < 1e-99 ? 0 : r;
  return 1;
}

// Just after an operator, what can be worked out already: before x or /, the run of
// x and / it ends (2 + 3 x 4 x shows 12); before + or -, everything (2 x 3 + shows 6).
static int so_far(const calc_state *c, double *out) {
  int k = c->n - 2;
  if (k < 0) return 0;
  int from = 0;
  if (times(c->op[k]))
    for (from = k; from > 0 && times(c->op[from - 1]);) from--;
  return work_out(c, from, k, out);
}

static char op_code(char op) { return op == CALC_SUB ? 'm' : op == CALC_MUL ? 'x' : op == CALC_DIV ? 'd' : '+'; }

// The sum in ASCII with the operators spaced and coded: "12 + 3 x 4 m 5" (m minus,
// x times, d divided by). Computed numbers as the display shows them.
static void sum_text(const calc_state *c, char *out, int n) {
  out[0] = 0;
  char num[40];
  for (int i = 0; i < c->n; i++) {
    const calc_number *x = &c->num[i];
    if (x->computed) calc_format(x->value, num, sizeof num);
    else copy(num, same(x->text, "-") ? "-0" : x->text, sizeof num);
    add_text(out, n, num);
    if (i < c->n - 1) {
      char op[4] = {' ', op_code(c->op[i]), ' ', 0};
      add_text(out, n, op);
    }
  }
  for (int k = len(out); k > 0 && out[k - 1] == ' ';) out[--k] = 0;
}

// Keeps a sum just worked out for the line above: its end, if it's long ('~' marks the cut,
// made at a space, so no number is cut in two).
static void keep_done(calc_state *c, const char *text) {
  int l = len(text), room = CALC_DONE - 1;
  if (l <= room) {
    copy(c->done, text, CALC_DONE);
    return;
  }
  const char *from = text + l - (room - 1);
  while (*from && *from != ' ') from++;
  c->done[0] = '~';
  copy(c->done + 1, from, CALC_DONE - 1);
}

void calc_reset(calc_state *c) {
  char *p = (char *)c;
  for (unsigned i = 0; i < sizeof *c; i++) p[i] = 0;
  c->n = 1;
}

static int digit_count(const char *t) {
  int d = 0;
  for (; *t; t++) d += *t >= '0' && *t <= '9';
  return d;
}

static void type_digit(calc_state *c, char digit) {
  if (c->error || c->result) calc_reset(c);
  calc_number *x = &c->num[c->n - 1];
  if (x->computed) clear(x);  // a percentage or a result: typing starts a new number
  int l = len(x->text);
  if (digit_count(x->text) >= CALC_DIGITS) return;
  if (same(x->text, "0") || same(x->text, "-0")) {  // a leading 0 gives way, but 0 stays one 0
    if (digit != '0') x->text[l - 1] = digit;
    return;
  }
  x->text[l] = digit, x->text[l + 1] = 0;
}

static void type_point(calc_state *c) {
  if (c->error || c->result) calc_reset(c);
  calc_number *x = &c->num[c->n - 1];
  if (x->computed) clear(x);
  for (const char *t = x->text; *t; t++)
    if (*t == '.') return;
  if (digit_count(x->text) >= CALC_DIGITS) return;
  if (!x->text[0] || same(x->text, "-")) add_text(x->text, CALC_TEXT, "0");
  add_text(x->text, CALC_TEXT, ".");
}

// "5." -> "5", "-" -> "-0": a number as it is once the next key moves on from it.
static void tidy(calc_number *x) {
  if (x->computed) return;
  int l = len(x->text);
  if (l && x->text[l - 1] == '.') x->text[--l] = 0;
  if (same(x->text, "-")) copy(x->text, "-0", CALC_TEXT);
}

static void operator_key(calc_state *c, char op) {
  if (c->error) return;
  if (c->result) c->result = 0, c->done[0] = 0;  // go on from the result
  calc_number *x = &c->num[c->n - 1];
  if (empty(x)) {
    if (c->n > 1) {  // two operators in a row: the second one stands
      c->op[c->n - 2] = op;
      double v;
      if (!so_far(c, &v)) c->error = 1;
      return;
    }
    copy(x->text, "0", CALC_TEXT);  // x first: 0 x
  }
  tidy(x);
  if (c->n == CALC_NUMBERS) {  // as long as a sum can be: work it out, and go on from that
    double v;
    if (!work_out(c, 0, c->n - 1, &v)) {
      c->error = 1;
      return;
    }
    c->n = 1;
    set(&c->num[0], v);
  }
  c->op[c->n - 1] = op;
  clear(&c->num[c->n++]);
  double v;
  if (!so_far(c, &v)) c->error = 1;
}

static void equals_key(calc_state *c) {
  if (c->error) return;
  char text[CALC_SUM], num[40];
  if (c->result) {  // = again: the last operator and number once more
    if (!c->repeat_op) return;
    double a = c->num[0].value, b = c->repeat_by, r = 0;
    int ok = 1;
    if (c->repeat_op == CALC_MUL) r = a * b;
    else if (c->repeat_op == CALC_DIV) ok = b != 0, r = ok ? a / b : 0;
    else r = add(a, b, c->repeat_op == CALC_SUB);
    calc_format(a, text, sizeof text);
    char op[4] = {' ', op_code(c->repeat_op), ' ', 0};
    add_text(text, sizeof text, op);
    calc_format(b, num, sizeof num);
    add_text(text, sizeof text, num);
    add_text(text, sizeof text, " =");
    keep_done(c, text);
    if (!ok || !in_range(r)) c->error = 1;
    else set(&c->num[0], r > -1e-99 && r < 1e-99 ? 0 : r);
    return;
  }
  if (c->n > 1 && empty(&c->num[c->n - 1])) c->n--;  // 5 + = : the + is dropped
  calc_number *x = &c->num[c->n - 1];
  if (c->n == 1 && empty(x)) return;
  tidy(x);
  if (c->n == 1) {  // a number alone: it becomes the result, nothing above it
    set(x, value(x));
    c->result = 1, c->done[0] = 0, c->repeat_op = 0;
    return;
  }
  sum_text(c, text, sizeof text);
  add_text(text, sizeof text, " =");
  keep_done(c, text);
  c->repeat_op = c->op[c->n - 2], c->repeat_by = value(x);
  c->result = 1;
  double v;
  if (!work_out(c, 0, c->n - 1, &v)) {
    c->error = 1;
    return;
  }
  c->n = 1;
  set(&c->num[0], v);
}

static void back_key(calc_state *c) {
  if (c->error) {
    calc_reset(c);
    return;
  }
  if (c->result) return;  // a result isn't typed: C clears it
  calc_number *x = &c->num[c->n - 1];
  if (x->computed) {
    clear(x);
    return;
  }
  int l = len(x->text);
  if (l) x->text[l - 1] = 0;
  else if (c->n > 1) c->n--;  // nothing typed after the operator: the operator goes
}

static void negate_key(calc_state *c) {
  if (c->error) return;
  calc_number *x = &c->num[c->n - 1];
  if (c->result) c->done[0] = 0;  // the line above was the old result's sum
  if (x->computed) {
    x->value = -x->value;
    return;
  }
  int l = len(x->text);
  if (x->text[0] == '-') {
    for (int i = 0; i < l; i++) x->text[i] = x->text[i + 1];
  } else if (l < CALC_TEXT - 1) {
    for (int i = l; i >= 0; i--) x->text[i + 1] = x->text[i];
    x->text[0] = '-';
  }
}

// %: after + or -, that percent of what comes before it (50 + 10 % is 50 + 5); after
// x or /, or alone, a hundredth (50 x 10 % is 50 x 0.1).
static void percent_key(calc_state *c) {
  if (c->error) return;
  calc_number *x = &c->num[c->n - 1];
  if (empty(x)) return;
  double b = value(x), r = b / 100;
  if (c->result) c->done[0] = 0;
  else if (c->n > 1 && !times(c->op[c->n - 2])) {
    double a;
    if (!work_out(c, 0, c->n - 2, &a)) {
      c->error = 1;
      return;
    }
    r = a * b / 100;
  }
  if (!in_range(r)) {
    c->error = 1;
    return;
  }
  set(x, r);
}

void calc_key(calc_state *c, int key) {
  if (c->n < 1 || c->n > CALC_NUMBERS) calc_reset(c);  // a saved state that doesn't make sense
  if (key >= '0' && key <= '9') type_digit(c, (char)key);
  else if (key == CALC_POINT) type_point(c);
  else if (key == CALC_ADD || key == CALC_SUB || key == CALC_MUL || key == CALC_DIV) operator_key(c, (char)key);
  else if (key == CALC_EQUALS) equals_key(c);
  else if (key == CALC_CLEAR) calc_reset(c);
  else if (key == CALC_BACK) back_key(c);
  else if (key == CALC_NEGATE) negate_key(c);
  else if (key == CALC_PERCENT) percent_key(c);
}

static int is_op(char op) { return op == CALC_ADD || op == CALC_SUB || op == CALC_MUL || op == CALC_DIV; }

// A typed number: "" or an optional '-', then at most CALC_DIGITS digits with at most one '.',
// ending inside its buffer.
static int typed_ok(const char *t) {
  int i = 0, digits = 0, points = 0;
  if (t[0] == '-') i++;
  for (; i < CALC_TEXT && t[i]; i++) {
    if (t[i] >= '0' && t[i] <= '9') digits++;
    else if (t[i] == '.') points++;
    else return 0;
  }
  return i < CALC_TEXT && digits <= CALC_DIGITS && points <= 1;
}

int calc_valid(const calc_state *c) {
  if (c->n < 1 || c->n > CALC_NUMBERS || c->result > 1 || c->error > 1) return 0;
  if (c->repeat_op && (!is_op(c->repeat_op) || !in_range(c->repeat_by))) return 0;
  for (int i = 0; i < CALC_NUMBERS; i++) {
    const calc_number *x = &c->num[i];
    if (x->computed > 1 || !typed_ok(x->text)) return 0;
    if (x->computed && !in_range(x->value)) return 0;
  }
  for (int i = 0; i < c->n - 1; i++)
    if (!is_op(c->op[i])) return 0;
  // The line above: what sum_text and keep_done write, ending inside its buffer.
  int i = 0;
  for (; i < CALC_DONE && c->done[i]; i++) {
    char ch = c->done[i];
    if (!((ch >= '0' && ch <= '9') || ch == '.' || ch == '-' || ch == 'E' || ch == ' ' || ch == '+' ||
          ch == 'm' || ch == 'x' || ch == 'd' || ch == '=' || ch == '~'))
      return 0;
  }
  return i < CALC_DONE;
}

void calc_display(const calc_state *c, char *out, int n) {
  if (c->error) {
    copy(out, "Error", n);
    return;
  }
  const calc_number *x = &c->num[c->n - 1];
  if (x->computed) {
    calc_format(x->value, out, n);
    return;
  }
  if (x->text[0]) {
    copy(out, same(x->text, "-") ? "-0" : x->text, n);
    return;
  }
  double v;
  if (so_far(c, &v)) {
    calc_format(v, out, n);
    return;
  }
  copy(out, "0", n);
}

void calc_expression(const calc_state *c, char *out, int n, char dec) {
  if (c->result) copy(out, c->done, n);
  else if (c->n > 1) sum_text(c, out, n);
  else out[0] = 0;
  // ASCII to what the screen shows, in place from the end: the operators' own signs (two or
  // three bytes each), the language's decimal sign. If that doesn't fit n, the start goes.
  int l = len(out), grow = 0;
  for (int i = 0; i < l; i++) grow += out[i] == 'm' || out[i] == '~' ? 2 : out[i] == 'x' || out[i] == 'd' ? 1 : 0;
  int from = 0;
  for (; l - from + grow > n - 1; from++) grow -= out[from] == 'm' || out[from] == '~' ? 2 : out[from] == 'x' || out[from] == 'd' ? 1 : 0;
  for (int i = from; i <= l; i++) out[i - from] = out[i];  // the start goes first, so the
  l -= from;                                                 // copy below only ever moves right
  int k = l + grow;
  out[k] = 0;
  for (int i = l - 1; i >= 0; i--) {
    const char *s = 0;
    char one[2] = {out[i], 0};
    if (out[i] == 'm') s = "\xE2\x88\x92";       // U+2212 minus
    else if (out[i] == 'x') s = "\xC3\x97";      // U+00D7 times
    else if (out[i] == 'd') s = "\xC3\xB7";      // U+00F7 divided by
    else if (out[i] == '~') s = "\xE2\x80\xA6";  // U+2026 the start was cut
    else if (out[i] == '.') one[0] = dec;
    if (!s) s = one;
    for (int j = len(s) - 1; j >= 0; j--) out[--k] = s[j];
  }
}
