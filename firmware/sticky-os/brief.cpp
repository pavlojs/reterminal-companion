// The brief's plain C++ parts (brief.h): no Arduino, so the host tests build it.
#include "brief.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vector>

long briefDate(time_t t) {
  struct tm tm;
  if (!localtime_r(&t, &tm)) return 0;
  return (tm.tm_year + 1900) * 10000L + (tm.tm_mon + 1) * 100L + tm.tm_mday;
}

static int clampHour(int h) { return h < 0 ? 0 : h > 23 ? 23 : h; }

// `hour`:00 local time on the day of `t`, `days` later. tm_isdst = -1: mktime
// works out summer time on that day, across a change too.
static time_t atHour(time_t t, int days, int hour) {
  struct tm tm;
  localtime_r(&t, &tm);
  tm.tm_mday += days;
  tm.tm_hour = hour;
  tm.tm_min = tm.tm_sec = 0;
  tm.tm_isdst = -1;
  return mktime(&tm);
}

bool briefDue(time_t now, int hour, long shownDate) {
  return briefDate(now) != shownDate && now >= atHour(now, 0, clampHour(hour));
}

uint32_t briefWakeSeconds(time_t now, int hour, long shownDate) {
  hour = clampHour(hour);
  if (briefDue(now, hour, shownDate)) return 60;
  // Shown today already (perhaps before the hour was moved later): tomorrow's.
  for (int days = shownDate == briefDate(now) ? 1 : 0; days <= 2; days++) {
    time_t at = atHour(now, days, hour);
    if (at > now) return at - now < 60 ? 60 : (uint32_t)(at - now);
  }
  return 24 * 3600;
}

// ---------------------------------------------------------------- the wet hours

static bool snowCode(int c) { return (c >= 71 && c <= 77) || c == 85 || c == 86; }

BriefWet briefWet(const int8_t *pct, const uint16_t *rain10, const uint8_t *code, int hours, int fromHour) {
  BriefWet w;
  if (!pct || !rain10 || !code) return w;
  int wet = 0, snow = 0, start = -1, last = -1;  // the span being built: its first and last wet hour
  auto close = [&]() {
    if (start < 0) return;
    if (w.spans < 3) {
      w.from[w.spans] = (uint8_t)start;
      w.to[w.spans] = (uint8_t)(last + 1);
      w.spans++;
    } else {
      w.more = true;
    }
    start = -1;
  };
  for (int h = fromHour < 0 ? 0 : fromHour; h < hours && h < 24; h++) {  // a 25-hour day's last entry is no clock hour
    if (!(pct[h] >= 50 || (pct[h] < 0 && rain10[h] >= 1))) continue;
    wet++;
    snow += snowCode(code[h]);
    if (start >= 0 && h - last > 2) close();  // two dry hours or more between: a span of its own
    if (start < 0) start = h;
    last = h;
  }
  close();
  w.snow = wet && snow * 2 > wet;
  return w;
}

// The longest start of `s` that fits `size` with its 0, cut between characters.
static void copyWhole(char *out, size_t size, const std::string &s) {
  if (!size) return;
  size_t n = s.size() < size ? s.size() : size - 1;
  while (n && n < s.size() && ((unsigned char)s[n] & 0xC0) == 0x80) n--;
  memcpy(out, s.data(), n);
  out[n] = 0;
}

void briefWetHours(const BriefWet &w, char *out, size_t size) {
  std::string s;
  char span[16];
  for (int i = 0; i < w.spans && i < 3; i++) {
    snprintf(span, sizeof span, "%s%d-%d", i ? ", " : "", w.from[i], w.to[i]);
    s += span;
  }
  if (w.more) s += "...";
  copyWhole(out, size, s);
}

// ---------------------------------------------------------------- the day, for the AI

bool briefEventToday(const BriefEvent &e, time_t now) {
  return e.end > (int64_t)now && e.start < (int64_t)atHour(now, 1, 0);
}

const char *briefSkyWords(int code) {
  switch (code) {
    case 0: return "clear sky";
    case 1: return "mainly clear";
    case 2: return "partly cloudy";
    case 3: return "overcast";
    case 45: case 48: return "fog";
    case 51: return "light drizzle";
    case 53: return "drizzle";
    case 55: return "dense drizzle";
    case 56: case 57: return "freezing drizzle";
    case 61: return "light rain";
    case 63: return "rain";
    case 65: return "heavy rain";
    case 66: case 67: return "freezing rain";
    case 71: return "light snow";
    case 73: return "snow";
    case 75: return "heavy snow";
    case 77: return "snow grains";
    case 80: return "light rain showers";
    case 81: return "rain showers";
    case 82: return "violent rain showers";
    case 85: return "snow showers";
    case 86: return "heavy snow showers";
    case 95: return "thunderstorm";
    case 96: case 99: return "thunderstorm with hail";
  }
  return "changeable";
}

static std::string whole(float v) {
  char b[16];
  snprintf(b, sizeof b, "%.0f", v);
  return strcmp(b, "-0") ? b : "0";
}

static std::string hhmm(int64_t t) {
  time_t tt = (time_t)t;
  struct tm tm;
  localtime_r(&tt, &tm);
  char b[8];
  snprintf(b, sizeof b, "%02d:%02d", tm.tm_hour, tm.tm_min);
  return b;
}

static const int AI_EVENTS = 12, AI_TASKS = 10;  // a full day's worth; the rest isn't what the sentence is about

std::string briefAiInput(const BriefDay &d) {
  std::string s;
  char line[96];
  struct tm tm;
  time_t now = d.now;
  localtime_r(&now, &tm);
  strftime(line, sizeof line, "Today is %A, %d %B %Y. It is now %H:%M.\n", &tm);
  s += line;
  if (d.place && *d.place) s += std::string("Place: ") + d.place + ".\n";
  if (d.weather) {
    s += std::string("Weather today: ") + briefSkyWords(d.code) + ", from " + whole(d.low) + " to " + whole(d.high) + " " +
         d.unit + ".";
    if (d.wet && !d.wet->spans) s += " No rain or snow for the rest of the day.";
    if (d.wet && d.wet->spans) {
      s += d.wet->snow ? " Snow likely " : " Rain likely ";
      for (int i = 0; i < d.wet->spans && i < 3; i++) {
        snprintf(line, sizeof line, "%s%02d:00-%02d:00", i ? ", " : "", d.wet->from[i], d.wet->to[i]);
        s += line;
      }
      s += d.wet->more ? ", and later too." : ".";
    }
    s += "\nNow: " + whole(d.temp) + " " + d.unit + ", wind " + whole(d.wind) + " km/h.\n";
  } else {
    s += "Weather: not known.\n";
  }
  time_t midnight = atHour(now, 1, 0), dayStart = atHour(now, 0, 0);
  if (d.eventCount < 0) {
    s += "Calendar: not known.\n";
  } else if (!d.eventCount) {
    s += "No events today.\n";
  } else {
    s += "Events today:\n";
    for (int i = 0; i < d.eventCount && i < AI_EVENTS; i++) {
      const BriefEvent &e = d.events[i];
      if (e.allDay) s += "- all day: ";
      else if (e.start < dayStart) s += "- until " + hhmm(e.end) + ": ";
      else if (e.end > midnight) s += "- from " + hhmm(e.start) + ": ";
      else s += "- " + hhmm(e.start) + "-" + hhmm(e.end) + ": ";
      s += e.title ? e.title : "";
      if (e.where && *e.where) s += std::string(" (at ") + e.where + ")";
      s += "\n";
    }
    if (d.eventCount > AI_EVENTS) s += "- and " + std::to_string(d.eventCount - AI_EVENTS) + " more\n";
  }
  if (!d.taskCount) {
    s += "No open tasks.\n";
  } else {
    s += "Open tasks:\n";
    for (int i = 0; i < d.taskCount && i < AI_TASKS; i++) s += std::string("- ") + (d.tasks[i] ? d.tasks[i] : "") + "\n";
    if (d.taskCount > AI_TASKS) s += "- and " + std::to_string(d.taskCount - AI_TASKS) + " more\n";
  }
  return s;
}

// ---------------------------------------------------------------- the text from your address

std::string briefCleanText(const std::string &text, size_t maxBytes) {
  std::vector<std::string> lines(1);
  for (char c : text) {
    if (c == '\r') continue;
    if (c == '\n') {
      lines.emplace_back();
      continue;
    }
    lines.back() += (unsigned char)c < 0x20 ? ' ' : c;  // a tab, or another control: a space
  }
  std::string out;
  bool blank = false;  // a blank line waits: written only before more text
  for (std::string &l : lines) {
    size_t end = l.find_last_not_of(' ');
    l.erase(end == std::string::npos ? 0 : end + 1);
    if (l.empty()) {
      blank = !out.empty();
      continue;
    }
    if (!out.empty()) out += blank ? "\n\n" : "\n";
    blank = false;
    out += l;
  }
  if (out.size() > maxBytes) {
    size_t n = maxBytes;
    while (n && ((unsigned char)out[n] & 0xC0) == 0x80) n--;
    out.erase(n);
    size_t end = out.find_last_not_of(" \n");
    out.erase(end == std::string::npos ? 0 : end + 1);
  }
  return out;
}

// ---------------------------------------------------------------- kept in the flash

static std::string oneLine(const std::string &s) {
  std::string out = s;
  for (char &c : out)
    if (c == '\n' || c == '\r') c = ' ';
  return out;
}

static const char HEAD[] = "brief 1\n";

std::string briefEncode(const BriefSaved &b) {
  std::string s = HEAD;
  s += "date " + std::to_string(b.date) + "\n";
  s += "at " + std::to_string((long long)b.at) + "\n";
  s += "say " + oneLine(b.say) + "\n";
  s += "saywhy " + oneLine(b.sayWhy) + "\n";
  s += "textwhy " + oneLine(b.textWhy) + "\n";
  s += "text\n" + b.text;  // the rest of the file, its lines as they are
  return s;
}

bool briefDecode(const std::string &s, BriefSaved &out) {
  out = BriefSaved();
  if (s.compare(0, sizeof HEAD - 1, HEAD)) return false;
  BriefSaved b;
  size_t i = sizeof HEAD - 1;
  while (i < s.size()) {
    size_t nl = s.find('\n', i);
    std::string line = s.substr(i, nl == std::string::npos ? std::string::npos : nl - i);
    i = nl == std::string::npos ? s.size() : nl + 1;
    if (line == "text") {
      b.text = s.substr(i);
      break;
    }
    size_t sp = line.find(' ');
    std::string key = line.substr(0, sp), value = sp == std::string::npos ? std::string() : line.substr(sp + 1);
    if (key == "date") b.date = strtol(value.c_str(), nullptr, 10);
    else if (key == "at") b.at = strtoll(value.c_str(), nullptr, 10);
    else if (key == "say") b.say = value;
    else if (key == "saywhy") b.sayWhy = value;
    else if (key == "textwhy") b.textWhy = value;
    // Any other key is a later version's: skipped.
  }
  if (b.date < 20000101 || b.date > 99991231) return false;
  out = b;
  return true;
}
