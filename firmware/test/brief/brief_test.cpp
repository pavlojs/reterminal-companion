// Host-side unit tests for brief.cpp: when the brief comes up by itself and
// when the board wakes for it, the wet hours, today's events, what the AI is
// told, the text from an address tidied, and the day's brief as kept in the flash.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <string>

#include "brief.h"

static int passed = 0, failed = 0;

#define CHECK(expr)                                                   \
  do {                                                                \
    if (expr) {                                                       \
      passed++;                                                       \
    } else {                                                          \
      failed++;                                                       \
      fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
    }                                                                 \
  } while (0)

// Unix seconds of a UTC time, worked out without the C library's time zones.
static time_t utc(int y, int m, int d, int h, int mi) {
  y -= m <= 2;
  long era = (y >= 0 ? y : y - 399) / 400;
  unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  long days = era * 146097 + (long)doe - 719468;
  return (time_t)(days * 86400L + h * 3600L + mi * 60L);
}

// Berlin: UTC+1 in winter, UTC+2 in summer (from the last Sunday of March to the last of October).
static time_t winter(int y, int m, int d, int h, int mi) { return utc(y, m, d, h, mi) - 3600; }
static time_t summer(int y, int m, int d, int h, int mi) { return utc(y, m, d, h, mi) - 7200; }

static bool has(const std::string &s, const char *part) {
  if (s.find(part) != std::string::npos) return true;
  fprintf(stderr, "  missing \"%s\" in:\n%s\n", part, s.c_str());
  return false;
}

static void dates() {
  CHECK(briefDate(winter(2026, 12, 15, 0, 0)) == 20261215);
  CHECK(briefDate(winter(2026, 12, 15, 23, 59)) == 20261215);
  CHECK(briefDate(winter(2026, 12, 15, 23, 59) + 60) == 20261216);  // local midnight, not UTC's
}

static void due() {
  long yesterday = 20261214, today = 20261215;
  CHECK(!briefDue(winter(2026, 12, 15, 6, 59), 7, yesterday));
  CHECK(briefDue(winter(2026, 12, 15, 7, 0), 7, yesterday));
  CHECK(briefDue(winter(2026, 12, 15, 23, 59), 7, yesterday));  // missed all day: still due until midnight
  CHECK(!briefDue(winter(2026, 12, 15, 7, 0), 7, today));       // once a day
  CHECK(!briefDue(winter(2026, 12, 16, 0, 30), 7, today));      // a new day, before its hour
  CHECK(briefDue(winter(2026, 12, 15, 0, 0), 0, yesterday));    // midnight as the hour
  CHECK(briefDue(winter(2026, 12, 15, 7, 0), 7, 0));            // never shown
  CHECK(!briefDue(winter(2026, 12, 15, 6, 0), 7, 0));
  CHECK(briefDue(winter(2026, 12, 15, 23, 0), 99, yesterday));  // an hour out of range is read as 23
  CHECK(!briefDue(winter(2026, 12, 15, 22, 59), 99, yesterday));
}

static void wake() {
  long yesterday = 20261214, today = 20261215;
  CHECK(briefWakeSeconds(winter(2026, 12, 15, 6, 0), 7, yesterday) == 3600);
  CHECK(briefWakeSeconds(winter(2026, 12, 15, 6, 59) + 30, 7, yesterday) == 60);  // 30 s away: never less than 60
  CHECK(briefWakeSeconds(winter(2026, 12, 15, 7, 30), 7, yesterday) == 60);       // due now: asleep after the hour, not shown
  CHECK(briefWakeSeconds(winter(2026, 12, 15, 7, 30), 7, today) == 23 * 3600 + 1800);  // shown: tomorrow's
  // Shown at 7, then the hour moved to 9: not again today.
  CHECK(briefWakeSeconds(winter(2026, 12, 15, 8, 0), 9, today) == 25 * 3600);
  CHECK(briefWakeSeconds(winter(2026, 12, 15, 23, 0), 7, today) == 8 * 3600);
  // Over the clock changes: the next 07:00 by the clock, an hour sooner or later in real time.
  CHECK(briefWakeSeconds(winter(2026, 3, 28, 22, 0), 7, 20260328) == (uint32_t)(summer(2026, 3, 29, 7, 0) - winter(2026, 3, 28, 22, 0)));
  CHECK(briefWakeSeconds(winter(2026, 3, 28, 22, 0), 7, 20260328) == 8 * 3600);
  CHECK(briefWakeSeconds(summer(2026, 10, 24, 22, 0), 7, 20261024) == 10 * 3600);
}

// The day's hours, all dry, then made wet hour by hour.
struct Hours {
  int8_t pct[25];
  uint16_t rain10[25];
  uint8_t code[25];
  Hours() {
    for (int h = 0; h < 25; h++) pct[h] = 0, rain10[h] = 0, code[h] = 3;
  }
  Hours &wet(int from, int to, int8_t p = 80, uint8_t c = 61) {
    for (int h = from; h < to; h++) pct[h] = p, code[h] = c;
    return *this;
  }
};

static std::string hoursText(const BriefWet &w) {
  char out[48];
  briefWetHours(w, out, sizeof out);
  return out;
}

static void wetHours() {
  Hours dry;
  BriefWet w = briefWet(dry.pct, dry.rain10, dry.code, 24, 0);
  CHECK(w.spans == 0 && !w.more && !w.snow);
  CHECK(hoursText(w) == "");

  Hours a;
  a.wet(14, 18);
  w = briefWet(a.pct, a.rain10, a.code, 24, 0);
  CHECK(w.spans == 1 && w.from[0] == 14 && w.to[0] == 18 && !w.snow);
  CHECK(hoursText(w) == "14-18");

  Hours edge;  // 50% counts, 49% doesn't
  edge.pct[9] = 49, edge.pct[10] = 50;
  w = briefWet(edge.pct, edge.rain10, edge.code, 24, 0);
  CHECK(w.spans == 1 && w.from[0] == 10 && w.to[0] == 11);

  Hours amount;  // no chance given: the amount decides, from 0.1 mm
  amount.pct[8] = -1, amount.rain10[8] = 1;
  amount.pct[12] = -1, amount.rain10[12] = 0;
  amount.pct[13] = 20, amount.rain10[13] = 30;  // a chance given, under 50%: dry, whatever the amount
  w = briefWet(amount.pct, amount.rain10, amount.code, 24, 0);
  CHECK(w.spans == 1 && w.from[0] == 8 && w.to[0] == 9);

  Hours gap1;  // one dry hour between: one span
  gap1.wet(9, 11).wet(12, 13);
  w = briefWet(gap1.pct, gap1.rain10, gap1.code, 24, 0);
  CHECK(w.spans == 1 && w.from[0] == 9 && w.to[0] == 13);

  Hours gap2;  // two dry hours between: two spans
  gap2.wet(9, 10).wet(12, 13);
  w = briefWet(gap2.pct, gap2.rain10, gap2.code, 24, 0);
  CHECK(w.spans == 2 && w.from[0] == 9 && w.to[0] == 10 && w.from[1] == 12 && w.to[1] == 13);
  CHECK(hoursText(w) == "9-10, 12-13");

  Hours later;  // what fell before the hour asked for doesn't count
  later.wet(6, 11).wet(14, 15);
  w = briefWet(later.pct, later.rain10, later.code, 24, 13);
  CHECK(w.spans == 1 && w.from[0] == 14 && w.to[0] == 15);
  w = briefWet(later.pct, later.rain10, later.code, 24, 8);  // in the middle of a span: from the hour asked for
  CHECK(w.spans == 2 && w.from[0] == 8 && w.to[0] == 11);

  Hours many;  // four spans: three kept, and "more"
  many.wet(1, 2).wet(5, 6).wet(9, 10).wet(13, 14);
  w = briefWet(many.pct, many.rain10, many.code, 24, 0);
  CHECK(w.spans == 3 && w.more);
  CHECK(hoursText(w) == "1-2, 5-6, 9-10...");

  Hours night;  // until midnight
  night.wet(20, 24);
  w = briefWet(night.pct, night.rain10, night.code, 24, 0);
  CHECK(w.spans == 1 && w.from[0] == 20 && w.to[0] == 24);

  Hours longDay;  // a 25-hour day (the clock goes back): its 25th entry is no clock hour
  longDay.wet(24, 25);
  w = briefWet(longDay.pct, longDay.rain10, longDay.code, 25, 0);
  CHECK(w.spans == 0);
  Hours shortDay;  // a 23-hour day: only its 23 entries are read
  shortDay.wet(23, 24);
  w = briefWet(shortDay.pct, shortDay.rain10, shortDay.code, 23, 0);
  CHECK(w.spans == 0);

  Hours snow;  // snow on most of the wet hours: snow
  snow.wet(6, 9, 80, 73).wet(9, 10, 80, 61);
  w = briefWet(snow.pct, snow.rain10, snow.code, 24, 0);
  CHECK(w.snow);
  Hours half;  // half and half: rain
  half.wet(6, 8, 80, 85).wet(8, 10, 80, 63);
  w = briefWet(half.pct, half.rain10, half.code, 24, 0);
  CHECK(!w.snow);

  w = briefWet(nullptr, nullptr, nullptr, 24, 0);
  CHECK(w.spans == 0);
}

static void events() {
  time_t now = winter(2026, 12, 15, 7, 0);
  time_t day = winter(2026, 12, 15, 0, 0), next = winter(2026, 12, 16, 0, 0);
  auto at = [&](int h, int m) { return (int64_t)winter(2026, 12, 15, h, m); };
  CHECK(briefEventToday({"Stand-up", "", at(9, 0), at(9, 30), false}, now));
  CHECK(!briefEventToday({"Early", "", at(6, 0), at(6, 30), false}, now));      // over before now
  CHECK(!briefEventToday({"Just over", "", at(6, 0), at(7, 0), false}, now));   // ends as now
  CHECK(briefEventToday({"On now", "", at(6, 30), at(7, 30), false}, now));
  CHECK(briefEventToday({"Late", "", at(23, 30), at(23, 30) + 3600, false}, now));  // into tomorrow
  CHECK(!briefEventToday({"Tomorrow", "", next + 9 * 3600, next + 10 * 3600, false}, now));
  CHECK(!briefEventToday({"At midnight", "", next, next + 3600, false}, now));
  CHECK(briefEventToday({"Birthday", "", day, next, true}, now));
  CHECK(!briefEventToday({"Yesterday's", "", day - 86400, day, true}, now));
  CHECK(!briefEventToday({"Tomorrow's", "", next, next + 86400, true}, now));
  CHECK(briefEventToday({"Holiday", "", day - 86400, next + 86400, true}, now));  // a few days long
  CHECK(briefEventToday({"Reminder", "", at(15, 0), at(15, 0), false}, now));    // no length
}

static void aiInput() {
  time_t now = winter(2026, 12, 15, 7, 0);
  BriefWet wet;
  wet.spans = 1, wet.from[0] = 14, wet.to[0] = 18;
  auto at = [&](int h, int m) { return (int64_t)winter(2026, 12, 15, h, m); };
  BriefEvent ev[] = {
      {"Night shift", "", at(0, 0) - 3 * 3600, at(8, 0), false},
      {"Birthday", "", at(0, 0), at(0, 0) + 86400, true},
      {"Stand-up", "Video call", at(9, 0), at(9, 30), false},
      {"Party", "", at(23, 30), at(23, 30) + 7200, false},
  };
  const char *tasks[] = {"Buy milk", "Return the book"};
  BriefDay d;
  d.now = now, d.place = "Alfhausen", d.weather = true, d.code = 3, d.high = 8.4f, d.low = -0.3f, d.temp = 4, d.wind = 12;
  d.wet = &wet, d.events = ev, d.eventCount = 4, d.tasks = tasks, d.taskCount = 2;
  std::string s = briefAiInput(d);
  CHECK(has(s, "Today is Tuesday, 15 December 2026. It is now 07:00.\n"));
  CHECK(has(s, "Place: Alfhausen.\n"));
  CHECK(has(s, "Weather today: overcast, from 0 to 8 C. Rain likely 14:00-18:00.\n"));  // -0.3 is 0, not -0
  CHECK(has(s, "Now: 4 C, wind 12 km/h.\n"));
  CHECK(has(s, "Events today:\n- until 08:00: Night shift\n- all day: Birthday\n- 09:00-09:30: Stand-up (at Video call)\n"
               "- from 23:30: Party\n"));
  CHECK(has(s, "Open tasks:\n- Buy milk\n- Return the book\n"));

  wet.snow = true, wet.spans = 2, wet.from[1] = 20, wet.to[1] = 22, wet.more = true;
  CHECK(has(briefAiInput(d), "Snow likely 14:00-18:00, 20:00-22:00, and later too.\n"));
  wet.spans = 0, wet.more = false;
  CHECK(has(briefAiInput(d), "from 0 to 8 C. No rain or snow for the rest of the day.\n"));
  d.wet = nullptr;  // the hours didn't come: nothing said about rain
  s = briefAiInput(d);
  CHECK(has(s, "from 0 to 8 C.\n") && s.find("rain") == std::string::npos);

  BriefDay empty;
  empty.now = now;
  empty.eventCount = -1;
  s = briefAiInput(empty);
  CHECK(has(s, "Weather: not known.\n"));
  CHECK(has(s, "Calendar: not known.\n"));
  CHECK(has(s, "No open tasks.\n"));
  CHECK(s.find("Place:") == std::string::npos);
  empty.eventCount = 0;
  CHECK(has(briefAiInput(empty), "No events today.\n"));

  // A full day: twelve events and ten tasks told, and how many more.
  BriefEvent lots[15];
  for (int i = 0; i < 15; i++) lots[i] = {"Meeting", "", at(8 + i / 2, 30 * (i % 2)), at(8 + i / 2, 30 * (i % 2) + 20), false};
  const char *todo[13];
  for (int i = 0; i < 13; i++) todo[i] = "Task";
  BriefDay full = d;
  full.events = lots, full.eventCount = 15, full.tasks = todo, full.taskCount = 13;
  s = briefAiInput(full);
  int meetings = 0, taskLines = 0;
  for (size_t p = 0; (p = s.find(": Meeting\n", p)) != std::string::npos; p++) meetings++;
  for (size_t p = 0; (p = s.find("- Task\n", p)) != std::string::npos; p++) taskLines++;
  CHECK(meetings == 12 && taskLines == 10);
  CHECK(has(s, "- and 3 more\nOpen tasks:"));
  CHECK(has(s, "- and 3 more\n") && s.rfind("- and 3 more\n") > s.find("Open tasks:"));
}

static void cleanText() {
  CHECK(briefCleanText("Two PRs merged.\r\nCI green.\r\n", 500) == "Two PRs merged.\nCI green.");
  CHECK(briefCleanText("\n\n  \nFirst\n\n\n\nSecond\n\n", 500) == "First\n\nSecond");  // runs of blank lines: one
  CHECK(briefCleanText("a\tb   \nc\x01" "d", 500) == "a b\nc d");                    // tabs and controls: spaces
  CHECK(briefCleanText("   ", 500) == "");
  CHECK(briefCleanText("", 500) == "");
  CHECK(briefCleanText("  indented", 500) == "  indented");  // a line's start is kept
  // Cut to the size between characters: "ż" is two bytes.
  CHECK(briefCleanText("Zażółć", 3) == "Za");
  CHECK(briefCleanText("Zażółć", 4) == "Zaż");
  CHECK(briefCleanText("ab\ncd", 3) == "ab");  // and no line end left at the cut
}

static void kept() {
  BriefSaved b;
  b.date = 20261215, b.at = 1765778400;
  b.say = "Rain from 14:00.\nTake an umbrella.";
  b.sayWhy = "";
  b.text = "Overnight:\n- 2 PRs merged\n\n- CI green";
  b.textWhy = "No answer from n8n.local.";
  BriefSaved r;
  CHECK(briefDecode(briefEncode(b), r));
  CHECK(r.date == 20261215 && r.at == 1765778400);
  CHECK(r.say == "Rain from 14:00. Take an umbrella.");  // one line
  CHECK(r.text == b.text && r.textWhy == b.textWhy && r.sayWhy.empty());

  BriefSaved none;
  CHECK(briefDecode(briefEncode(none), r) == false && r.date == 0);  // nothing made yet: not one
  CHECK(!briefDecode("", r));
  CHECK(!briefDecode("quote 1\ndate 20261215\n", r));
  CHECK(!briefDecode("brief 1\ndate 1999\n", r));
  // A later version's key is skipped; no text line: no text.
  CHECK(briefDecode("brief 1\ndate 20261215\nmood sunny\nsay Hi\n", r) && r.say == "Hi" && r.text.empty());
  // A broken file (the battery gone mid-write) keeps what came before the break.
  CHECK(briefDecode("brief 1\ndate 20261215\nat 17657", r) && r.at == 17657 && r.say.empty());
}

int main() {
  setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
  tzset();
  dates();
  due();
  wake();
  wetHours();
  events();
  aiInput();
  cleanText();
  kept();
  printf("brief: %d passed, %d failed\n", passed, failed);
  return failed ? 1 : 0;
}
