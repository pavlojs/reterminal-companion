// AI spend: what the AI key has spent, read from OpenRouter's replies, and
// how an amount reads on the screen. Plain C++, no Arduino, so
// firmware/test/spend checks it on a computer; notes.cpp fetches,
// sticky-os.ino draws.
#pragma once
#include <stddef.h>
#include <time.h>

struct Spend {
  bool ok;
  double day, month;           // the board's key (openai.api_key), in USD: this UTC day, this UTC month
  // The limit that stops the key first (OpenRouter's effective_budget): the
  // key's own, or a budget over it. None: the key spends without a limit.
  bool budget;
  double limit, spent, left;   // USD, in the limit's window; left 0 or less: the key is stopped
  char every[8];               // "daily", "weekly", "monthly"; "" when it never starts again
  time_t resets;               // when the window starts again; 0 when it never does
  time_t at;                        // when it was fetched
};

// GET /api/v1/key: the key's day and month, and its limit. False when the
// reply hasn't them.
bool spendReadKey(const char *json, Spend &s);

// An amount in USD as it reads on the screen, with a dot: "12.30", "0.41",
// "0.004", "<0.001", "0.00" (also for less than nothing).
void spendAmount(double usd, char *out, size_t size);
// OpenRouter's times ("2027-01-01T00:00:00.000Z", UTC) as Unix seconds; 0
// when it isn't one.
time_t spendIsoTime(const char *s);
