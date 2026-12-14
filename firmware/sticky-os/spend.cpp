#include "spend.h"

#include <stdio.h>
#include <string.h>

#include "jsonscan.h"

using js::member;
using js::number;
using js::skipSpace;
using js::skipValue;
using js::text;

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
