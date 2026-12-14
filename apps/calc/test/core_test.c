// The calculator's sums (../calc_core.c) on a computer: keys in, the display
// and the line above it out. Run by run.sh, under the sanitizers.
#include "calc_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failed, run;

// keys: '0'..'9' . + - * / = C, and < back, n the sign, % percent.
static void press(calc_state *c, const char *keys) {
  for (; *keys; keys++) calc_key(c, *keys);
}

static void check(const char *keys, const char *display, const char *expression) {
  calc_state c;
  calc_reset(&c);
  press(&c, keys);
  char d[64], e[400];
  calc_display(&c, d, sizeof d);
  calc_expression(&c, e, sizeof e, '.');
  run++;
  if (strcmp(d, display) || (expression && strcmp(e, expression))) {
    failed++;
    printf("FAIL %-28s display \"%s\" (want \"%s\"), above \"%s\"", keys, d, display, e);
    if (expression) printf(" (want \"%s\")", expression);
    printf("\n");
  }
}

static void check_format(double v, const char *want) {
  char out[64];
  calc_format(v, out, sizeof out);
  run++;
  if (strcmp(out, want)) failed++, printf("FAIL format %.17g: \"%s\" (want \"%s\")\n", v, out, want);
}

#define TIMES "\xC3\x97"
#define BY "\xC3\xB7"
#define MINUS "\xE2\x88\x92"

// Saved states that keys can't make (calc_valid refuses each).
static void spoil_text_end(calc_state *c) { memset(c->num[c->n - 1].text, '1', CALC_TEXT); }
static void spoil_text_letter(calc_state *c) { strcpy(c->num[c->n - 1].text, "1a"); }
static void spoil_text_digits(calc_state *c) { strcpy(c->num[c->n - 1].text, "1234567890123"); }
static void spoil_text_points(calc_state *c) { strcpy(c->num[c->n - 1].text, "1.2.3"); }
static void spoil_done_end(calc_state *c) { memset(c->done, '1', CALC_DONE); }
static void spoil_done_byte(calc_state *c) { c->done[0] = (char)0xC3; }
static void spoil_op(calc_state *c) { c->op[0] = 'q'; }
static void spoil_value(calc_state *c) { c->num[0].computed = 1, c->num[0].value = 1e300 * 1e300; }
static void spoil_repeat(calc_state *c) { c->repeat_op = 'q'; }
static void spoil_n(calc_state *c) { c->n = CALC_NUMBERS + 1; }
static void spoil_flag(calc_state *c) { c->error = 2; }

int main(void) {
  // Typing a number.
  check("", "0", "");
  check("123", "123", "");
  check("007", "7", "");
  check("00", "0", "");
  check("0.0", "0.0", "");
  check("0.50", "0.50", "");
  check("1.2.3", "1.23", "");
  check(".5", "0.5", "");
  check("1234567890123", "123456789012", "");      // 12 digits at most
  check("0.000000000011", "0.00000000001", "");    // leading zeros count
  check("5.+", "5", "5 +");                        // a trailing point goes once the number is done

  // x and / before + and -.
  check("12+3*4=", "24", "12 + 3 " TIMES " 4 =");
  check("10-4/2=", "8", "10 " MINUS " 4 " BY " 2 =");
  check("2*3+4*5=", "26", "2 " TIMES " 3 + 4 " TIMES " 5 =");
  // Just after an operator: what can be worked out already.
  check("12+3*", "3", "12 + 3 " TIMES);
  check("12*3+", "36", "12 " TIMES " 3 +");
  check("2+3*4*", "12", NULL);
  check("2+3*4+", "14", NULL);
  check("2+3*4-", "14", NULL);

  // A double's error doesn't show.
  check("0.1+0.2=", "0.3", NULL);
  check("0.1+0.2-0.3=", "0", NULL);
  check("0.1*3-0.3=", "0", NULL);
  check("1/3=", "0.33333333333", NULL);
  check("2/3=", "0.66666666667", NULL);
  check("1/3*3=", "1", NULL);
  check("1/3=*3=", "1", NULL);          // a result keeps its value, not its 12 digits
  check("4.35*100=", "435", NULL);
  check("1.1+2.2=", "3.3", NULL);

  // Too big, divided by 0.
  check("5/0=", "Error", "5 " BY " 0 =");
  check("5/0*", "Error", "5 " BY " 0 " TIMES);
  check("5/0=7", "7", "");               // a digit starts again
  check("5/0=+", "Error", NULL);         // an operator doesn't
  check("5/0=<", "0", "");               // back clears it
  check("123456789*1000=", "123456789000", NULL);
  check("123456789*10000=", "1.23456789E12", NULL);
  check("999999999999*10=", "1E13", NULL);
  check("999999999999*999999999999=", "1E24", NULL);
  check("100000000000*100000000000*100000000000*100000000000*100000000000*100000000000*100000000000*"
        "100000000000*100000000000=",
        "1E99", NULL);
  check("100000000000*100000000000*100000000000*100000000000*100000000000*100000000000*100000000000*"
        "100000000000*100000000000*10=",
        "Error", NULL);
  check("1/1000000=", "0.000001", NULL);
  check("1/10000000=", "1E-7", NULL);
  check("1/3/1000000=", "3.33333333E-7", NULL);

  // =, and = again.
  check("5=", "5", "");
  check("5+=", "5", "");
  check("=", "0", "");
  check("2*3==", "18", "6 " TIMES " 3 =");
  check("10-1===", "7", "8 " MINUS " 1 =");
  check("2+3=+4=", "9", "5 + 4 =");
  check("2+3=7", "7", "");
  check("2+3=.5", "0.5", "");
  check("2+3=+", "5", "5 +");

  // Operators.
  check("5+*3=", "15", "5 " TIMES " 3 =");   // the second one stands
  check("*5=", "0", "0 " TIMES " 5 =");
  check("-5=", "-5", "0 " MINUS " 5 =");

  // Percent.
  check("50+10%", "5", "50 + 5");
  check("50+10%=", "55", NULL);
  check("50-10%=", "45", NULL);
  check("50*10%=", "5", NULL);
  check("10%", "0.1", "");
  check("200=%", "2", "");
  check("50+10%<", "50", "50 +");
  check("50+10%7=", "57", NULL);          // a digit after % starts a new number

  // The sign.
  check("5n", "-5", "");
  check("5nn", "5", "");
  check("n", "-0", "");
  check("n5", "-5", "");
  check("n.5", "-0.5", "");
  check("1.5n", "-1.5", "");
  check("3-n2=", "5", "3 " MINUS " -2 =");
  check("5+3=n", "-8", "");
  check("n+", "0", "-0 +");

  // Back and C.
  check("123<", "12", "");
  check("12+<", "12", "");
  check("12+3<", "12", "12 +");
  check("1<<<", "0", "");
  check("5+3=<", "8", "5 + 3 =");          // a result isn't typed
  check("12+3*4C", "0", "");

  // Longer than a sum can be: the first sixteen are worked out, and it goes on.
  check("1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1+1=", "17", NULL);

  // The decimal comma.
  {
    calc_state c;
    calc_reset(&c);
    press(&c, "1.5+2=");
    char e[200];
    calc_expression(&c, e, sizeof e, ',');
    run++;
    if (strcmp(e, "1,5 + 2 =")) failed++, printf("FAIL comma: \"%s\"\n", e);
    run += 2;
    if (calc_decimal_sign("en") != '.') failed++, printf("FAIL en's decimal sign\n");
    if (calc_decimal_sign("ro") != ',' || calc_decimal_sign("uk") != ',') failed++, printf("FAIL ro/uk's decimal sign\n");
  }

  // A long sum above the result: its end, marked as cut.
  {
    calc_state c;
    calc_reset(&c);
    for (int i = 0; i < 15; i++) press(&c, "123456789012+");
    press(&c, "1=");
    char e[400];
    calc_expression(&c, e, sizeof e, '.');
    run++;
    if (strncmp(e, "\xE2\x80\xA6 ", 4) || strcmp(e + strlen(e) - 5, "+ 1 =")) failed++, printf("FAIL long sum above: \"%s\"\n", e);
  }

  // Into less room than the sum takes: cut, never past the room, never inside a character.
  {
    calc_state c;
    calc_reset(&c);
    press(&c, "12-34*56/78-9");
    char full[400], e[16];
    calc_expression(&c, full, sizeof full, ',');
    memset(e, 'z', sizeof e);
    calc_expression(&c, e, 12, ',');
    run++;
    if (strlen(e) > 11 || e[12] != 'z' || !strlen(e) || (e[0] & 0xC0) == 0x80 || !strstr(full, e))
      failed++, printf("FAIL a sum in 12 bytes: \"%s\" of \"%s\"\n", e, full);
  }

  // Numbers as text.
  check_format(0, "0");
  check_format(-0.0, "0");
  check_format(123.456, "123.456");
  check_format(-2.5, "-2.5");
  check_format(0.1 + 0.2, "0.3");
  check_format(1234567.891, "1234567.891");
  check_format(99.99999999999999, "100");
  check_format(999999999999.4, "999999999999");
  check_format(999999999999.6, "1E12");
  check_format(0.0000012345678, "0.00000123457");
  check_format(1e-99, "1E-99");
  check_format(-1.23456789e-99, "-1.23456789E-99");
  check_format(9.99999999e99, "9.99999999E99");
  check_format(1e100, "Error");
  check_format(-1e100, "Error");
  {
    double zero = 0;
    check_format(1 / zero, "Error");
    check_format(zero / zero, "Error");
  }
  {
    run++;
    if (calc_parse("-12.50") != -12.5 || calc_parse("") != 0 || calc_parse("-") != 0 || calc_parse("0.1") != 0.1)
      failed++, printf("FAIL parse\n");
  }

  // A million random keys: never anything the display can't draw, never longer than it holds.
  {
    calc_state c;
    calc_reset(&c);
    const char keys[] = "0123456789.+-*/=C<n%";
    srand(7);
    for (long i = 0; i < 1000000; i++) {
      // Fewer C, so the sums get long.
      int k = rand() % (int)(sizeof keys - 1);
      if (keys[k] == 'C' && rand() % 8) continue;
      calc_key(&c, keys[k]);
      char d[64], e[400];
      calc_display(&c, d, sizeof d);
      calc_expression(&c, e, sizeof e, ',');
      int ok = strlen(d) <= 15 && (!strcmp(d, "Error") || strspn(d, "0123456789.-E") == strlen(d)) && strlen(e) < 300;
      ok = ok && calc_valid(&c);  // every state keys can make passes the check a saved one gets
      if (!ok) {
        failed++, run++;
        printf("FAIL random keys: display \"%s\", above \"%s\"\n", d, e);
        break;
      }
    }
    run++;
  }

  // A saved state comes back from a file the signature doesn't cover: one that keys couldn't
  // have made is refused before any key touches it.
  {
    calc_state good;
    calc_reset(&good);
    press(&good, "12+3*4=*5+0.5");
    run++;
    if (!calc_valid(&good)) failed++, printf("FAIL calc_valid: a real state refused\n");
    struct { const char *what; void (*spoil)(calc_state *); } bad[] = {
      {"a typed number with no end", spoil_text_end},
      {"a typed number with a letter", spoil_text_letter},
      {"a typed number with 13 digits", spoil_text_digits},
      {"a typed number with two points", spoil_text_points},
      {"the line above with no end", spoil_done_end},
      {"the line above with a stray byte", spoil_done_byte},
      {"an operator that isn't one", spoil_op},
      {"a result that isn't a number", spoil_value},
      {"a repeat that isn't an operator", spoil_repeat},
      {"too many numbers", spoil_n},
      {"a flag that isn't 0 or 1", spoil_flag},
    };
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
      calc_state c = good;
      bad[i].spoil(&c);
      run++;
      if (calc_valid(&c)) failed++, printf("FAIL calc_valid: %s passes\n", bad[i].what);
    }
  }

  printf("calc core: %d of %d passed\n", run - failed, run);
  return failed ? 1 : 0;
}
