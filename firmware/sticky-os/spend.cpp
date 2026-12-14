#include "spend.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- just enough JSON: positions in the text, -1 for none

static long skipSpace(const char *s, long i) {
  while (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t') i++;
  return i;
}

// Past the value at i: a string, an object, an array, a number or a word
// (true, false, null). -1 when the text ends first.
static long skipValue(const char *s, long i) {
  if (i < 0) return -1;
  i = skipSpace(s, i);
  if (s[i] == '"') {
    for (i++; s[i] && s[i] != '"'; i++)
      if (s[i] == '\\' && s[i + 1]) i++;
    return s[i] ? i + 1 : -1;
  }
  if (s[i] == '{' || s[i] == '[') {
    int depth = 0;
    while (s[i]) {
      if (s[i] == '"') {
        i = skipValue(s, i);
        if (i < 0) return -1;
        continue;
      }
      if (s[i] == '{' || s[i] == '[') depth++;
      else if ((s[i] == '}' || s[i] == ']') && --depth == 0) return i + 1;
      i++;
    }
    return -1;
  }
  long start = i;
  while (s[i] && !strchr(",}] \n\r\t", s[i])) i++;
  return i > start ? i : -1;
}

// Where the value of the object's member `name` starts; the object starts at
// i. -1 when it has none, or i isn't an object.
static long member(const char *s, long i, const char *name) {
  if (i < 0) return -1;
  i = skipSpace(s, i);
  if (s[i] != '{') return -1;
  size_t n = strlen(name);
  i = skipSpace(s, i + 1);
  while (s[i] == '"') {
    long key = i + 1, end = skipValue(s, i);
    if (end < 0) return -1;
    bool match = end - 1 - key == (long)n && !strncmp(s + key, name, n);
    i = skipSpace(s, end);
    if (s[i] != ':') return -1;
    long value = skipSpace(s, i + 1);
    if (match) return value;
    i = skipValue(s, value);
    if (i < 0) return -1;
    i = skipSpace(s, i);
    if (s[i] == ',') i = skipSpace(s, i + 1);
  }
  return -1;
}

// The number at i; false for null, a string, or nothing there.
static bool number(const char *s, long i, double &out) {
  if (i < 0 || !(s[i] == '-' || (s[i] >= '0' && s[i] <= '9'))) return false;
  out = strtod(s + i, nullptr);
  return true;
}

// The short string at i (no escapes in the ones read here); "" for null.
static void text(const char *s, long i, char *out, size_t size) {
  size_t n = 0;
  if (i >= 0 && s[i] == '"')
    for (i++; s[i] && s[i] != '"' && n + 1 < size; i++) out[n++] = s[i];
  out[n] = 0;
}

// ---- the replies

bool spendReadKey(const char *json, Spend &s) {
  long data = member(json, 0, "data");
  if (!number(json, member(json, data, "usage_daily"), s.day) || !number(json, member(json, data, "usage_monthly"), s.month))
    return false;
  s.budget = false, s.limit = s.spent = s.left = 0, s.every[0] = 0, s.resets = 0;
  long b = member(json, data, "effective_budget");  // null when nothing limits the key
  if (number(json, member(json, b, "limit_usd"), s.limit) && number(json, member(json, b, "spend_usd"), s.spent)) {
    s.budget = true;
    if (!number(json, member(json, b, "remaining_usd"), s.left)) s.left = s.limit - s.spent;
    char when[32];
    text(json, member(json, b, "reset_interval"), s.every, sizeof s.every);
    text(json, member(json, b, "resets_at"), when, sizeof when);
    s.resets = spendIsoTime(when);
  }
  return true;
}

int spendAddKeys(const char *json, Spend &s) {
  long i = member(json, 0, "data");
  if (i < 0 || json[i] != '[') return -1;
  int n = 0;
  i = skipSpace(json, i + 1);
  while (json[i] == '{') {
    double day = 0, month = 0;
    number(json, member(json, i, "usage_daily"), day);
    number(json, member(json, i, "usage_monthly"), month);
    s.accountDay += day, s.accountMonth += month, n++;
    i = skipValue(json, i);
    if (i < 0) return -1;
    i = skipSpace(json, i);
    if (json[i] == ',') i = skipSpace(json, i + 1);
  }
  if (json[i] != ']') return -1;
  s.keys += n;
  return n;
}

bool spendReadCredits(const char *json, Spend &s) {
  long data = member(json, 0, "data");
  double bought, used;
  if (!number(json, member(json, data, "total_credits"), bought) || !number(json, member(json, data, "total_usage"), used))
    return false;
  s.balanceKnown = true, s.balance = bought - used;
  return true;
}

// ---- amounts and times

void spendAmount(double usd, char *out, size_t size) {
  if (!(usd > 0)) snprintf(out, size, "0.00");
  else if (usd < 0.001) snprintf(out, size, "<0.001");
  else if (usd < 0.0995) snprintf(out, size, "%.3f", usd);  // from 0.0995, three decimals round to "0.100": two read "0.10"
  else snprintf(out, size, "%.2f", usd);
}

static long long daysFromCivil(int y, int m, int d) {  // days since 1970-01-01 (Howard Hinnant's)
  y -= m <= 2;
  long long era = (y >= 0 ? y : y - 399) / 400;
  unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (long long)doe - 719468;
}

time_t spendIsoTime(const char *s) {
  int y, mo, d, h, mi, sec;
  if (!s || sscanf(s, "%4d-%2d-%2dT%2d:%2d:%2d", &y, &mo, &d, &h, &mi, &sec) != 6) return 0;
  if (y < 1970 || mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || sec > 60) return 0;
  return (time_t)(daysFromCivil(y, mo, d) * 86400 + h * 3600 + mi * 60 + sec);
}
