// The brief (the Today app, briefapp.ino): its plain C++ parts, so
// firmware/test/brief checks them on a computer. When it comes up by itself,
// which hours of the day are wet, which events it lists, what the AI is told
// about the day, the text from your address tidied, and the day's brief as
// it is kept in the flash. No Arduino here.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <time.h>
#include <string>

// The local date of `t`: 20261215.
long briefDate(time_t t);

// It comes up by itself now: today at `hour` (0..23) or later, and it hasn't
// come up today yet (`shownDate`: the last day it did).
bool briefDue(time_t now, int hour, long shownDate);

// Seconds from `now` until the board should wake for it: 60 when it is due
// now (it went to sleep after the hour, before the brief came up), else to
// the next `hour`:00, today's or tomorrow's. Never less than 60.
uint32_t briefWakeSeconds(time_t now, int hour, long shownDate);

// The day's wet hours from `fromHour` on, from the hourly forecast (an entry
// a clock hour, as the Weather app reads them): an hour is wet at a 50%
// chance or more, or, where the forecast gives no chance, at 0.1 mm or more.
// Spans one dry hour apart join up; at most three are kept, and `more` says
// there were more.
struct BriefWet {
  int spans = 0;
  uint8_t from[3] = {}, to[3] = {};  // to: the hour it ends (14 to 18: 14:00 to 18:00)
  bool snow = false;                 // most of the wet hours are snow
  bool more = false;
};
BriefWet briefWet(const int8_t *pct, const uint16_t *rain10, const uint8_t *code, int hours, int fromHour);
// The spans as the screen writes them (the fonts have no en dash): "14-18",
// "9-11, 15-18...".
void briefWetHours(const BriefWet &w, char *out, size_t size);

// An event as the brief sees it (calendar.h's CalEvent): unix seconds, an
// all-day one from local midnight to local midnight.
struct BriefEvent {
  const char *title, *where;
  int64_t start, end;
  bool allDay;
};
// It belongs in today's brief: it hasn't ended, and it starts before midnight.
bool briefEventToday(const BriefEvent &e, time_t now);

// What the AI is told about the day, in English; the brief's words are its own.
struct BriefDay {
  time_t now = 0;
  const char *place = "";      // where the weather is for; "" when unknown
  bool weather = false;        // the numbers below are known
  int code = 0;                // today's WMO weather code
  float high = 0, low = 0;     // today, in `unit`
  float temp = 0, wind = 0;    // now: in `unit`, and km/h
  const char *unit = "C";
  const BriefWet *wet = nullptr;  // nullptr: the hours aren't known
  const BriefEvent *events = nullptr;  // today's (briefEventToday), in order
  int eventCount = 0;                  // -1: the calendar isn't known (not set up, or not come yet)
  const char *const *tasks = nullptr;  // the open ones, in order
  int taskCount = 0;
};
std::string briefAiInput(const BriefDay &d);
const char *briefSkyWords(int code);  // a WMO weather code in plain English: "light rain"

// The text from your address (today.url) as the screen shows it: line ends
// made plain, tabs as spaces, no spaces at a line's end, blank lines at the
// ends dropped and runs of them made one, at most `maxBytes` (whole characters).
std::string briefCleanText(const std::string &text, size_t maxBytes);

// The day's brief, kept in the flash (/brief.txt) so a wake shows it at once.
struct BriefSaved {
  long date = 0;    // the day it was made for; 0: none
  int64_t at = 0;   // when (unix seconds)
  std::string say;      // the AI's sentence; "" without one
  std::string sayWhy;   // why there is none, when the AI was asked
  std::string text;     // from today.url; "" without
  std::string textWhy;  // why it didn't come
};
std::string briefEncode(const BriefSaved &b);
bool briefDecode(const std::string &s, BriefSaved &out);  // false, and `out` empty, when it isn't one
