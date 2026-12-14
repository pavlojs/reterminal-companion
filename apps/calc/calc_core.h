// The calculator's sums: the keys, the sum typed so far, and what the display
// shows. Plain C with nothing from the board, so it's tested on a computer
// (test/run.sh); app.c draws it and turns taps into keys.
//
// A sum is numbers joined by + - x /, worked out the way a phone's calculator
// does: x and / before + and -. A number is kept as it was typed ("0.50"
// stays "0.50") until it's worked out; results, percentages and a sign changed
// on a result are kept as a double, so 1 / 3 x 3 gives 1 again.
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

enum {
  CALC_DIGITS = 12,  // the digits a number can be typed with, and the digits a result is shown to
  CALC_NUMBERS = 16, // numbers in one sum; an operator after the last works the sum out first
  CALC_TEXT = 16,    // a typed number: "-", 12 digits, "." and the end
  CALC_DONE = 160,   // the sum just worked out, for the line above the result (its end, if long)
  // The longest sum as text: 16 numbers of up to 15 characters ("-1.23456789E-99"), 15 operators
  // with their spaces, " =" and the end: 288 in ASCII, 318 in UTF-8 (a minus sign is 3 bytes).
  CALC_SUM = 300,
  CALC_LINE = 340,   // what calc_expression needs, at most
};

// The keys: '0'..'9' and these.
enum {
  CALC_POINT = '.', CALC_ADD = '+', CALC_SUB = '-', CALC_MUL = '*', CALC_DIV = '/',
  CALC_EQUALS = '=', CALC_CLEAR = 'C', CALC_BACK = '<', CALC_NEGATE = 'n', CALC_PERCENT = '%',
};

typedef struct {
  double value;            // when computed
  char text[CALC_TEXT];    // as typed: digits, at most one '.', maybe a leading '-'; "" nothing yet
  unsigned char computed;  // value holds it (a result, a percentage), not text
} calc_number;

typedef struct {
  calc_number num[CALC_NUMBERS];
  char op[CALC_NUMBERS];     // op[i] stands between num[i] and num[i + 1]
  int n;                     // numbers in the sum, 1..CALC_NUMBERS: the last is the one being typed
  unsigned char result;      // num[0] is the result of = : a digit starts a new sum, an operator goes on from it
  unsigned char error;       // divided by 0, or too big: only C, a digit or the point go on
  char repeat_op;            // = again: the last operator and number once more (0: none)
  double repeat_by;
  char done[CALC_DONE];      // the sum = worked out, ASCII ("12+3*4="), shown above the result
} calc_state;

void calc_reset(calc_state *c);
// 1 when c could have come from calc_reset and keys: every text ends inside its buffer and
// holds only what typing puts there, every operator is one, every number is in range. A
// saved state is read back from a file the signature doesn't cover (it can be on the card),
// so it is checked with this before any key touches it.
int calc_valid(const calc_state *c);
void calc_key(calc_state *c, int key);

// What the big display shows, ASCII: "-12.5", "0.", "1.5E15" or "Error".
void calc_display(const calc_state *c, char *out, int n);
// The line above it, UTF-8: the sum being typed ("12 + 3 × 4 −"), or the one = worked out
// ("12 + 3 × 4 ="); "" while there is only one number. dec: the decimal sign, '.' or ','.
// n: CALC_LINE holds any sum. With less it's cut, never past n and never inside a character.
void calc_expression(const calc_state *c, char *out, int n, char dec);

// A number as the display shows it: up to CALC_DIGITS digits, then 1.23456789E15.
// Returns 0 (and "Error") when it is too big to show.
int calc_format(double v, char *out, int n);
// A typed number's value ("" and "-" are 0).
double calc_parse(const char *text);

// A language's decimal sign: ',' in every language of the board but English (as decimalFix).
char calc_decimal_sign(const char *language);

#ifdef __cplusplus
}
#endif
