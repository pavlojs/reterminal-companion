// Today (the brief): the day on one screen, by itself at its hour.
//
// On it: the date; a sentence from the AI (today.ai, off unless turned on);
// the day's weather (high and low, the sky, the hours of rain or snow, now);
// today's events that haven't ended; the open tasks; and a text from your
// own address (today.url: an n8n flow, a script of yours).
//
// It comes up by itself once a day at its hour (today.auto, today.hour), from
// any screen. Asleep, the board wakes for it: deepSleep() arms the timer
// (briefNextWakeS()), runSilentBrief() makes it, draws it and sleeps again.
// Awake, briefTick() switches to it once nobody has touched the board for 10
// minutes and nothing is going on.
//
// Made: the sentence and the text, once a day: at its hour, the first time
// it's open in a day (with a network), and on OK. They are kept in
// /brief.txt (brief.h), so a wake shows them at once. The weather, the
// events and the tasks are drawn live from what their apps keep.
//
//   serial: brief       what it holds, and when it comes up next
//           brief now   as if its hour had come, awake
//           brief due   as if it hadn't come up today: asleep, the board wakes for it a minute later
//           brief ask   what the AI would be told now, and its sentence, printed and not kept
//                       (with demo on, the made-up day: nothing private goes)

static const char BRIEF_FILE[] = "/brief.txt";
static const uint32_t BRIEF_IDLE_MS = 10 * 60000UL;   // awake: this long without a touch before it comes up by itself
static const uint32_t BRIEF_FETCH_MS = 90000;         // the network's part, at most: then it goes on without
static const uint32_t BRIEF_AI_MS = 120000;           // the AI's part, a note it waits for included
static const uint32_t BRIEF_RETRY_MS = 10 * 60000UL;  // open and not made today: tried again this often
static const int BRIEF_TEXT_MAX = 1500;               // the text from your address, in bytes, as kept and shown
static const int BRIEF_SAY_MAX = 320;                 // the AI's sentence (160 characters asked for)
static const int BRIEF_ROW = 30;                      // an event's or a task's line

// Demo mode (screenshots): made up, as the demo's events are.
static const char BRIEF_DEMO_SAY[] = "Rain from about 13:00, so take an umbrella. A quiet evening, with a call home at 23:00.";
static const char BRIEF_DEMO_TEXT[] = "Overnight: 2 pull requests merged, 1 waits for a review.\nEvery CI run is green.";

RTC_DATA_ATTR static long briefShownDate;      // the last day it came up by itself
RTC_DATA_ATTR static HourlyDay rtcBriefHours;  // today's hours, kept across sleep: the rain line at once
RTC_DATA_ATTR static uint32_t rtcBriefWhere;   // whose (weatherWhere())

static BriefSaved briefKept;  // the sentence and the text, today's or an older day's, as in /brief.txt
static bool briefLoaded, briefCold;
enum : uint8_t { BRIEF_IDLE, BRIEF_FETCHING, BRIEF_AI_WAIT, BRIEF_AI };
static uint8_t briefStep;
static uint32_t briefStepAt, briefTriedAt;
static volatile bool briefFetched;         // the network task's part is done
static bool briefAskOnly;                  // testing ("brief ask"): the AI's answer is printed, not kept
static bool briefWanted;                   // opened and not made today: made as soon as there's a network
static String briefGotText, briefGotWhy;   // what it got from your address (dataLock)
static String briefNewText, briefNewWhy;   // the same, on the loop, while the AI writes

static bool briefAutoOn() { return cfg::flag("today.auto") && appShown(APP_BRIEF) && !demoMode; }
static int briefHour() { return constrain((int)cfg::num("today.hour"), 0, 23); }
static bool briefAiOn() { return cfg::flag("today.ai") && !demoMode; }
static bool briefKeptToday() { return briefKept.date && briefKept.date == briefDate(time(nullptr)); }

// In setup(): started from off or restarted (not a wake), so its hour, if past, isn't coming now.
static void briefBoot(bool cold) { briefCold = cold; }

// ---------------------------------------------------------------- kept in the flash

static void briefLoad() {
  if (briefLoaded) return;
  briefLoaded = true;
  File f = LittleFS.open(BRIEF_FILE, "r");
  if (!f) return;
  std::string s;
  char buf[256];
  for (int n; (n = f.read((uint8_t *)buf, sizeof buf)) > 0;) s.append(buf, n);
  f.close();
  if (!briefDecode(s, briefKept)) Serial.println("brief: /brief.txt isn't one: left as it is");
}

static void briefSave() {  // on the loop (or a silent wake's own setup()): the flash is written there only
  File f = LittleFS.open(BRIEF_FILE, "w");
  if (!f) return (void)Serial.println("brief: couldn't write /brief.txt");
  std::string s = briefEncode(briefKept);
  f.write((const uint8_t *)s.data(), s.size());
  f.close();
}

// The AI's sentence as the screen shows it: one line of what the fonts draw, no quotes around it.
static String briefSayShown(const String &raw) {
  String s = textFold(raw);  // line ends and other controls become spaces
  s.trim();
  while (s.length() >= 2 && (s[0] == '"' || s[0] == '\'') && s[s.length() - 1] == s[0]) {
    s = s.substring(1, s.length() - 1);
    s.trim();
  }
  String out;
  for (unsigned i = 0; i < s.length(); i++)
    if (s[i] != ' ' || !out.endsWith(" ")) out += s[i];
  if ((int)out.length() > BRIEF_SAY_MAX) out.remove(utf8Cut(out.c_str(), BRIEF_SAY_MAX));
  return out;
}

// The text from your address as the screen shows it: tidied (brief.h), each line as the fonts draw it.
static String briefTextShown(const String &raw) {
  std::string tidy = briefCleanText(std::string(raw.c_str(), raw.length()), BRIEF_TEXT_MAX);
  String out;
  size_t from = 0;
  while (from <= tidy.size()) {
    size_t nl = tidy.find('\n', from);
    if (nl == std::string::npos) nl = tidy.size();
    String line = textFold(String(tidy.substr(from, nl - from).c_str()));
    if (from) out += "\n";
    out += line;
    from = nl + 1;
  }
  if ((int)out.length() > BRIEF_TEXT_MAX) out.remove(utf8Cut(out.c_str(), BRIEF_TEXT_MAX));
  return out;
}

// ---------------------------------------------------------------- the day

// Today's hours for the place the board is at (not home, swiped to in
// Weather): fetched for Today or for Weather, else kept across sleep.
static const HourlyDay *briefHoursToday() {
  long today = localDate(time(nullptr));
  uint32_t tag = weatherPlaceGen() * 2;
  if (hourlyCache)
    for (int i = 0; i < HOURLY_DAYS; i++)
      if (hourlyCache[i].date == today && hourlyCache[i].hours && hourlyCache[i].place == tag) return &hourlyCache[i];
  if (rtcBriefHours.date == today && rtcBriefHours.hours && rtcBriefWhere == weatherWhere()) return &rtcBriefHours;
  return nullptr;
}

// The wet hours from this hour on; false when the hours aren't here.
static bool briefWetNow(BriefWet &w) {
  time_t t = time(nullptr);
  HourlyDay demo;
  const HourlyDay *d = demoMode ? (demo = hourlyDemo(localDate(t)), &demo) : briefHoursToday();
  if (!d) return false;
  w = briefWet(d->rainPct, d->rain10, d->code, d->hours, localtime(&t)->tm_hour);
  return true;
}

static std::vector<const CalEvent *> briefEvents() {  // today's that haven't ended, in order (dataLock)
  std::vector<const CalEvent *> out;
  time_t t = time(nullptr);
  for (const CalEvent &e : events)
    if (briefEventToday({e.title, e.where, e.start, e.end, e.allDay}, t)) out.push_back(&e);
  return out;
}

static std::vector<const NoteItem *> briefTasks() {  // the open tasks, in the list's order
  std::vector<const NoteItem *> out;
  for (const NoteItem &it : notesItems())
    if (it.task && !it.done) out.push_back(&it);
  return out;
}

// What the AI is told about the day (brief.h), from what the apps hold now. Under dataLock.
static String briefInput() {
  time_t t = time(nullptr);
  BriefDay d;
  d.now = t;
  d.place = weatherPlace();
  int i = weather.ok ? weatherDayIndex(weather, t) : -1;
  if (i >= 0) {
    d.weather = true;
    d.code = weather.dayCode[i];
    d.high = shownTemp(weather.dayMax[i]), d.low = shownTemp(weather.dayMin[i]);
    d.temp = shownTemp(weather.temp), d.wind = weather.wind;
    d.unit = tempUnit();
  }
  BriefWet wet;
  if (briefWetNow(wet)) d.wet = &wet;
  std::vector<BriefEvent> today;
  for (const CalEvent *e : briefEvents()) today.push_back({e->title, e->where, e->start, e->end, e->allDay});
  d.events = today.data();
  d.eventCount = calendarConfigured() && calendarOk ? (int)today.size() : -1;
  std::vector<const char *> tasks;
  for (const NoteItem *it : briefTasks()) tasks.push_back(it->text.c_str());
  d.tasks = tasks.data();
  d.taskCount = tasks.size();
  return String(briefAiInput(d).c_str());
}

// A day's hours into Weather's cache, by their place: the same day again,
// else an empty slot, else the oldest. Under dataLock.
static void hourlyKeep(const HourlyDay &day) {
  if (!hourlyCache) return;
  int slot = 0;
  for (int i = 0; i < HOURLY_DAYS; i++)
    if ((hourlyCache[i].date == day.date && hourlyCache[i].place == day.place) || !hourlyCache[i].date) {
      slot = i;
      break;
    } else if (hourlyCache[i].at < hourlyCache[slot].at) {
      slot = i;
    }
  hourlyCache[slot] = day;
}

// The weather, today's hours, the calendar and the text from your address,
// fresh, each kept where its app keeps it: on the network task
// (serviceBrief()) or on a silent wake's own task. `stop`: give up (a button).
static void briefFetchAll(bool (*stop)()) {
  auto stopped = [&] { return stop && stop(); };
  if (weatherKnowsWhere() && !stopped()) {
    Weather fresh;
    String error;
    bool ok = fetchWeather(fresh, error);
    xSemaphoreTake(dataLock, portMAX_DELAY);
    if (ok) weather = fresh, rtcWeather = fresh;
    weatherError = error;
    xSemaphoreGive(dataLock);
    fetchDone[APP_WEATHER] = true;
  }
  if (weatherKnowsWhere() && timeKnown() && !stopped()) {
    HourlyDay day;
    String error;
    uint32_t tag = weatherPlaceGen() * 2, where = weatherWhere();
    if (fetchHourly(localDate(time(nullptr)), day, error) && tag == weatherPlaceGen() * 2) {  // still the same place
      day.place = tag;
      xSemaphoreTake(dataLock, portMAX_DELAY);
      hourlyKeep(day);
      rtcBriefHours = day, rtcBriefWhere = where;
      xSemaphoreGive(dataLock);
    }
  }
  if (calendarConfigured() && !stopped()) {
    CalList fresh;
    String error;
    bool any = false;
    calendarFetch(true, fresh, error, any);
    xSemaphoreTake(dataLock, portMAX_DELAY);
    if (any && !demoMode) events.swap(fresh), calendarOk = true;
    calendarError = error;
    xSemaphoreGive(dataLock);
    fetchDone[APP_CALENDAR] = true;
  }
  String text, why;
  if (!stopped() && !fetchBriefText(text, why)) text = "";
  xSemaphoreTake(dataLock, portMAX_DELAY);
  briefGotText = text, briefGotWhy = why;
  xSemaphoreGive(dataLock);
}

// On the network task: Today is being made (briefMake()). Not while an AI
// job is on the network: one TLS session at a time; the loop's wait is bounded.
static void serviceBrief() {
  if (!fetchAsk[APP_BRIEF] || aiOnNetwork()) return;
  fetchAsk[APP_BRIEF] = false;
  briefFetchAll(nullptr);
  briefFetched = true;
  fetchDone[APP_BRIEF] = true;
}

// ---------------------------------------------------------------- making it, awake

// Nothing is going on that Today would get in the way of.
static bool briefCalm() {
  return !timerRunning && !voiceBusy && !wifiBusy && !wifiJoining && !webRunning() && updInfo().state == UPD_IDLE && !lockPadUp &&
         !revertNotice && screen != SCREEN_WELCOME && !notesTyping && !wifiTyping && recipeMode != RM_TYPING && !gamesTyping();
}

// Everything fresh on the network task, then the AI's sentence (today.ai), then kept.
static void briefMake() {
  if (briefStep != BRIEF_IDLE || setupMode || demoMode) return;
  briefTriedAt = max<uint32_t>(millis(), 1);
  briefFetched = false;
  briefStep = BRIEF_FETCHING, briefStepAt = millis();
  fetchAsk[APP_BRIEF] = true;
  Serial.println("brief: making it");
}

// Kept: what came, with the AI's sentence or why there is none.
static void briefDone(const String &say, const String &sayWhy) {
  time_t t = time(nullptr);
  briefKept.date = briefDate(t), briefKept.at = t;
  briefKept.say = briefSayShown(say).c_str();
  briefKept.sayWhy = sayWhy.c_str();
  briefKept.text = briefTextShown(briefNewText).c_str();
  briefKept.textWhy = briefNewWhy.c_str();
  briefSave();
  briefStep = BRIEF_IDLE;
  Serial.printf("brief: made, a sentence of %u bytes%s%s, a text of %u\n", (unsigned)briefKept.say.size(), sayWhy.length() ? ", none: " : "",
                sayWhy.c_str(), (unsigned)briefKept.text.size());
  if (screen == SCREEN_APP && app == APP_BRIEF) render(false);
}

// The AI's turn, now that it's free.
static void briefTryAi() {
  xSemaphoreTake(dataLock, portMAX_DELAY);
  String input = briefInput();
  xSemaphoreGive(dataLock);
  String why;
  if (!notesStartBrief(input, why)) return briefDone(String(), why);
  briefStep = BRIEF_AI, briefStepAt = millis();
  if (screen == SCREEN_APP && app == APP_BRIEF) render(false);  // "The AI is writing..."
}

// From openApp(): the first time in a day it's opened, it's made.
static void briefOpened() { briefWanted = !briefKeptToday(); }

// From notesPoll(): the AI's job is back. `why`: why there's no sentence ("" when there is).
static void briefAiArrived(const String &why, const String &raw) {
  if (briefStep != BRIEF_AI) return;  // given up on meanwhile
  if (briefAskOnly) {
    briefAskOnly = false, briefStep = BRIEF_IDLE;
    Serial.printf("brief: the AI %s: %s\n", why.length() ? "failed" : "said", why.length() ? why.c_str() : briefSayShown(raw).c_str());
    return;
  }
  briefDone(why.length() ? String() : raw, why);
}

// Each pass of the loop.
static void briefTick() {
  if (setupMode) return;
  time_t t = time(nullptr);
  static bool coldChecked;
  if (!coldChecked && timeKnown()) {
    coldChecked = true;
    if (briefCold && briefDue(t, briefHour(), briefShownDate)) briefShownDate = briefDate(t);  // started after its hour: not today
  }
  bool here = screen == SCREEN_APP && app == APP_BRIEF;
  // By itself, awake: its hour has come, nobody has touched the board for a while, and nothing is going on.
  if (briefAutoOn() && timeKnown() && briefDue(t, briefHour(), briefShownDate) && millis() - lastActivity >= BRIEF_IDLE_MS && briefCalm()) {
    briefShownDate = briefDate(t);
    Serial.println("brief: its hour has come");
    if (!here) openApp(APP_BRIEF);  // and briefOpened()
    else briefOpened();
    here = true;
    briefMake();  // fresh for its hour, even when made earlier today
  }
  // Opened, and not made today: as soon as there's a network, then every 10 minutes while it fails.
  if (briefWanted && (!here || briefKeptToday())) briefWanted = false;
  if (briefWanted && briefStep == BRIEF_IDLE && !demoMode && timeKnown() && netUp() &&
      (!briefTriedAt || millis() - briefTriedAt > BRIEF_RETRY_MS))
    briefMake();
  if (briefStep == BRIEF_FETCHING && (briefFetched || millis() - briefStepAt > BRIEF_FETCH_MS)) {
    if (!briefFetched) {  // no network all along: nothing new to keep
      briefStep = BRIEF_IDLE;
      Serial.println("brief: the network's part didn't come");
      if (here) render(false);
      return;
    }
    xSemaphoreTake(dataLock, portMAX_DELAY);
    briefNewText = briefGotText, briefNewWhy = briefGotWhy;
    xSemaphoreGive(dataLock);
    if (!briefAiOn()) return briefDone(String(), String());
    briefStep = BRIEF_AI_WAIT, briefStepAt = millis();
  }
  if (briefStep == BRIEF_AI_WAIT) {
    if (!notesPending()) briefTryAi();  // a note may be on the AI first
    else if (millis() - briefStepAt > BRIEF_AI_MS) briefDone(String(), T(S_N_STILL_FINISHING_REQUEST));
  }
  if (briefStep == BRIEF_AI && millis() - briefStepAt > BRIEF_AI_MS) {
    if (briefAskOnly) briefAskOnly = false, briefStep = BRIEF_IDLE;
    else briefDone(String(), capFirst(TF(S_N_FAIL_SLOW, T(S_N_SVC_AI))));
  }
}

// OK in Today: everything again.
static void briefOk() {
  readSensors();
  briefMake();
  render(true);
}

// ---------------------------------------------------------------- asleep

// deepSleep(): seconds to the timer wake Today needs; 0 for none (off, no
// clock, or the battery under Background refresh's minimum).
static uint32_t briefNextWakeS(const RefreshConfig &rc, const RefreshContext &ctx) {
  if (!briefAutoOn() || !timeKnown() || !refreshBatteryAllowed(rc, ctx)) return 0;
  return briefWakeSeconds(time(nullptr), briefHour(), briefShownDate);
}

// A timer wake is Today's: its hour has come and it hasn't come up today.
static bool briefWakeIsMine() { return briefAutoOn() && timeKnown() && briefDue(time(nullptr), briefHour(), briefShownDate); }

struct SilentBriefJob {
  volatile bool abort, done;
  bool wifiOk, aiAsked, aiOk;
  String say, why;
};

// Runs on a stack of its own, as the silent refresh does: TLS and the iCal reading need more than the loop's.
static void silentBriefTask(void *arg) {
  SilentBriefJob *j = (SilentBriefJob *)arg;
  silentAbortFlag = &j->abort;
  j->wifiOk = netConnectFast(6000, 3000, silentShouldAbort);
  if (j->wifiOk && !silentShouldAbort()) {
    bool lookUp = weatherFixed() ? cfg::flag("weather.away") : !weatherKnowsWhere() && cfg::flag("weather.locate");
    if (lookUp) weatherLocate();
    briefFetchAll(silentShouldAbort);
    if (briefAiOn() && !silentShouldAbort()) {
      xSemaphoreTake(dataLock, portMAX_DELAY);
      String input = briefInput();
      xSemaphoreGive(dataLock);
      j->aiAsked = true;
      j->aiOk = notesAskBrief(input, j->say, j->why);
    }
  }
  silentAbortFlag = nullptr;
  j->done = true;
  vTaskDelete(nullptr);
}

// The board woke at Today's hour: make it, draw it, sleep again. True when a
// button was pressed meanwhile: setup() goes on as for any wake, on Today.
static bool runSilentBrief(bool &screenOk, bool &notesInited, bool &netInited) {
  briefShownDate = briefDate(time(nullptr));  // once today, whatever happens now
  RefreshConfig rc = loadRefreshConfig();
  RefreshContext rctx = makeRefreshContext();
  if (!refreshBatteryAllowed(rc, rctx)) {
    Serial.printf("brief: its hour, but the battery is under %d%%: not today\n", rc.minBattery);
    deepSleep(false);
    return false;
  }
  Serial.println("brief: its hour: the board woke for it");
  screen = SCREEN_APP, app = APP_BRIEF;
  if (!notesInited) notesBegin(), notesInited = true;  // the open tasks, and LittleFS for /brief.txt
  briefLoad();
  if (!netInited) netBegin(), netInited = true;
  if (!hourlyCache) hourlyCache = (HourlyDay *)heap_caps_calloc(HOURLY_DAYS, sizeof(HourlyDay), MALLOC_CAP_SPIRAM);
  SilentBriefJob *job = new SilentBriefJob();
  bool started = xTaskCreatePinnedToCore(silentBriefTask, "sbrief", 16384, job, 1, nullptr, 0) == pdPASS;
  bool promoted = false;
  while (started && !job->done) {
    if (anyButtonPressed()) promoted = true, job->abort = true;
    delay(20);
  }
  delay(10);  // the task's own cleaning up
  if (promoted || anyButtonPressed()) {  // awake now, on Today: made there, once the network is up
    delete job;
    briefWanted = true;
    return true;
  }
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  if (job->wifiOk) {
    xSemaphoreTake(dataLock, portMAX_DELAY);
    briefNewText = briefGotText, briefNewWhy = briefGotWhy;
    xSemaphoreGive(dataLock);
    time_t t = time(nullptr);
    briefKept.date = briefDate(t), briefKept.at = t;
    briefKept.say = job->aiOk ? briefSayShown(job->say).c_str() : "";
    briefKept.sayWhy = job->aiAsked && !job->aiOk ? job->why.c_str() : "";
    briefKept.text = briefTextShown(briefNewText).c_str();
    briefKept.textWhy = briefNewWhy.c_str();
    briefSave();
  } else {
    Serial.println("brief: no WiFi: drawn with what the board had");
  }
  delete job;
  if (!screenOk) {
    screenOk = screenBegin();
    Serial.printf("screen: %s (%s)\n", screenOk ? "ok" : "FAILED", panelName);
  }
  if (screenOk) {
    readSensors();
    setRotation(wantedRotation());
  }
  if (anyButtonPressed()) return true;
  Serial.printf("brief: drawn in %lu ms, back to sleep\n", (unsigned long)millis());
  deepSleep(true);
  return false;
}

// ---------------------------------------------------------------- the screen

static void briefRule(int x, int y, int w) { canvas->drawFastHLine(x, y, w, INK); }

// The AI's sentence under the date, or what's become of it. Where it ends.
static int briefSentence(int x, int y, int w, int maxLines) {
  const GFXfont *f = &FreeSans12pt7b, *small = &FreeSans9pt7b;
  String say = demoMode ? String(BRIEF_DEMO_SAY) : briefAiOn() && briefKeptToday() ? String(briefKept.say.c_str()) : String();
  if (say.length()) {
    std::vector<String> lines = wrapped(f, say, w);
    if ((int)lines.size() > maxLines) {
      for (size_t i = maxLines; i < lines.size(); i++) lines[maxLines - 1] += " " + lines[i];
      lines[maxLines - 1] = fitted(f, lines[maxLines - 1], w);
      lines.resize(maxLines);
    }
    for (const String &l : lines) text(x, y += 29, f, l.c_str());
    return y;
  }
  if (!briefAiOn()) return y;
  String why = briefStep == BRIEF_AI_WAIT || briefStep == BRIEF_AI ? String(T(S_BRIEF_WRITING))
               : briefKeptToday() && briefKept.sayWhy.size() ? TF(S_BRIEF_NO_SENTENCE, briefKept.sayWhy.c_str())
                                                              : String();
  std::vector<String> lines = wrapped(small, why, w);
  for (size_t i = 0; i < lines.size() && i < 2; i++) text(x, y += 24, small, lines[i].c_str());
  return y;
}

// The day's weather, from y (its top): the sky, high and low, the wet hours, now. Where it ends.
static int briefWeather(int x, int y, int w) {
  const GFXfont *f = &FreeSans12pt7b, *big = &FreeSansBold18pt7b;
  if (!weatherConfigured() || !weather.ok) {
    StrId why = !weatherConfigured() ? S_HOME_WEATHER_SETUP : netUp() ? S_HOME_WEATHER_COMING : S_HOME_NO_WEATHER;
    for (const String &l : wrapped(f, T(why), w)) text(x, y += 29, f, l.c_str());
    return y + 12;
  }
  time_t t = time(nullptr);
  int i = weatherDayIndex(weather, t), code = i >= 0 ? weather.dayCode[i] : weather.code;
  skyIcon(x + 38, y + 44, 76, code);
  int tx = x + 92;
  if (i >= 0) {
    int end = tempText(tx, y + 40, big, wholeTemp(shownTemp(weather.dayMax[i])), 0, "");
    text(end + 6, y + 40, big, "/");
    tempText(canvas->getCursorX() + 10, y + 40, big, wholeTemp(shownTemp(weather.dayMin[i])), 0, tempUnit());
  }
  text(tx, y + 72, f, fitted(f, skyText(code), x + w - tx).c_str());
  y += 84;
  BriefWet wet;
  if (briefWetNow(wet)) {
    char hours[48];
    briefWetHours(wet, hours, sizeof hours);
    String line = wet.spans ? TF(wet.snow ? S_BRIEF_SNOW : S_BRIEF_RAIN, hours) : String(T(S_BRIEF_DRY));
    text(x, y += 30, f, fitted(f, line, w).c_str());
  }
  y += 30;
  text(x, y, f, T(S_BRIEF_NOW));
  int end = tempText(canvas->getCursorX() + 8, y, f, round(shownTemp(weather.temp)), 0, tempUnit());
  if (weatherPlace()[0] && end + 20 < x + w) text(end, y, f, fitted(f, String(", ") + weatherPlace(), x + w - end).c_str());
  weatherCredit(x, y += 24, w, false);  // Open-Meteo's credit, as its licence asks
  return y + 14;
}

// Today's events that haven't ended, from y, `rows` lines at most (the last
// one "and 2 more" when they don't all fit). Where it ends.
static int briefEventRows(int x, int y, int w, int rows) {
  if (!calendarConfigured() || rows <= 0) return y;
  const GFXfont *f = &FreeSans12pt7b, *bold = &FreeSansBold12pt7b, *small = &FreeSansBold9pt7b;
  if (!calendarOk && !demoMode) {
    text(x, y += BRIEF_ROW, f, fitted(f, calendarError.length() ? calendarError : String(T(S_BRIEF_CAL_WAITING)), w).c_str());
    return y + 12;
  }
  std::vector<const CalEvent *> today = briefEvents();
  if (today.empty()) {
    text(x, y += BRIEF_ROW, f, fitted(f, T(S_BRIEF_NO_EVENTS), w).c_str());
    return y + 12;
  }
  int shown = (int)today.size() <= rows ? (int)today.size() : rows - 1;
  time_t t = time(nullptr);
  struct tm day = *localtime(&t);
  day.tm_hour = day.tm_min = day.tm_sec = 0;
  day.tm_isdst = -1;
  uint32_t dayStart = mktime(&day);
  const int TIME_W = 100;  // the time's column
  char when[32];
  for (int k = 0; k < shown; k++) {
    const CalEvent &e = *today[k];
    y += BRIEF_ROW;
    time_t at = e.start < dayStart ? e.end : e.start;
    strftime(when, sizeof when, "%H:%M", localtime(&at));
    if (e.allDay) text(x, y, small, fitted(small, T(S_CAL_ALL_DAY), TIME_W - 8).c_str());
    else if (e.start < dayStart) text(x, y, small, fitted(small, TF(S_CAL_UNTIL, when), TIME_W - 8).c_str());  // since yesterday
    else text(x, y, bold, when);
    text(x + TIME_W, y, f, fitted(f, e.title[0] ? e.title : T(S_CAL_NO_TITLE), w - TIME_W).c_str());
  }
  if (shown < (int)today.size()) text(x + TIME_W, y += 26, &FreeSans9pt7b, TP(S_BRIEF_MORE_N, today.size() - shown).c_str());
  return y + 12;
}

// The open tasks, from y, `rows` lines at most. Where it ends.
static int briefTaskRows(int x, int y, int w, int rows) {
  std::vector<const NoteItem *> open = briefTasks();
  if (open.empty() || rows <= 0) return y;
  const GFXfont *f = &FreeSans12pt7b;
  int shown = (int)open.size() <= rows ? (int)open.size() : rows - 1;
  for (int k = 0; k < shown; k++) {
    y += BRIEF_ROW;
    canvas->drawRect(x + 1, y - 16, 17, 17, INK);  // an empty tick box, as in Notes
    canvas->drawRect(x + 2, y - 15, 15, 15, INK);
    text(x + 30, y, f, fitted(f, open[k]->text, w - 30).c_str());
  }
  if (shown < (int)open.size()) text(x + 30, y += 26, &FreeSans9pt7b, TP(S_BRIEF_MORE_N, open.size() - shown).c_str());
  return y + 12;
}

// The text from your address, from y down to `bottom` at most, or why it didn't come.
static int briefTextRows(int x, int y, int w, int bottom) {
  if (!cfg::isSet("today.url") && !demoMode) return y;
  const GFXfont *f = &FreeSans9pt7b;
  String body = demoMode ? String(BRIEF_DEMO_TEXT) : briefKeptToday() ? String(briefKept.text.c_str()) : String();
  if (!body.length()) {
    if (!briefKeptToday() || !briefKept.textWhy.size()) return y;
    std::vector<String> lines = wrapped(f, TF(S_BRIEF_TEXT_FAILED, briefKept.textWhy.c_str()), w);
    for (size_t i = 0; i < lines.size() && i < 2 && y + 22 <= bottom; i++) text(x, y += 22, f, lines[i].c_str());
    return y;
  }
  int from = 0;
  while (from <= (int)body.length()) {
    int nl = body.indexOf('\n', from);
    if (nl < 0) nl = body.length();
    String para = body.substring(from, nl);
    from = nl + 1;
    if (!para.length()) {
      y += 10;
      continue;
    }
    for (const String &l : wrapped(f, para, w)) {
      if (y + 22 > bottom) return y;
      text(x, y += 22, f, l.c_str());
    }
  }
  return y;
}

// Landscape: the date and the sentence across, then the weather and the
// text on the left, the events and the tasks on the right. Portrait: all of
// it in one column, in that order.
static void drawBrief() {
  briefLoad();
  char line[96];
  time_t t = time(nullptr);
  struct tm tm = *localtime(&t);
  int x = 30, w = W - 60, bottom = H - 12;
  if (timeKnown()) tStrftime(line, sizeof line, T(S_FMT_WEEKDAY_DAY_MONTH), &tm);
  else utf8Copy(line, T(netUp() ? S_CLOCK_SETTING_TIME : S_NO_WIFI_YET), sizeof line);
  int y = BODY_Y + 40;
  text(x, y, &FreeSansBold18pt7b, fitted(&FreeSansBold18pt7b, line, w).c_str());
  y = briefSentence(x, y + 2, w, TALL ? 4 : 3) + 14;
  briefRule(x, y, w);
  int tasks = briefTasks().size();
  if (TALL) {
    y = briefWeather(x, y + 4, w);
    bool hasText = cfg::isSet("today.url") || demoMode;
    int left = (bottom - y) / BRIEF_ROW - (hasText ? 4 : 0);  // the rows for the events and the tasks, with room kept for the text
    int eventRows = tasks ? max(2, left - min(tasks, 5) - 1) : left;
    if (calendarConfigured()) briefRule(x, y, w), y = briefEventRows(x, y, w, min(eventRows, 7));
    if (tasks) briefRule(x, y, w), y = briefTaskRows(x, y, w, (bottom - y) / BRIEF_ROW - (hasText ? 3 : 0));
    if (hasText) briefRule(x, y, w), briefTextRows(x, y + 2, w, bottom);
    return;
  }
  int split = W * 41 / 100, top = y;
  canvas->drawFastVLine(split, top + 12, bottom - top - 12, INK);
  int ly = briefWeather(x, top + 4, split - x - 20);
  briefTextRows(x, ly + 4, split - x - 20, bottom);
  int rx = split + 22, rw = W - 30 - rx, rows = (bottom - top - 12) / BRIEF_ROW;
  int eventRows = tasks ? max(2, rows - min(tasks, 4) - 1) : rows;
  int ry = calendarConfigured() ? briefEventRows(rx, top, rw, eventRows) : top;
  if (tasks) {
    if (ry > top) briefRule(rx, ry, rw);
    briefTaskRows(rx, ry, rw, (bottom - ry) / BRIEF_ROW);
  }
}

// ---------------------------------------------------------------- Settings > Today

static void briefSetFlag(const char *key, bool on) {
  String err;
  const char *text = on ? "true" : "false";
  pj::Val val;
  bool ok = pj::parse(text, strlen(text), val) && cfg::setInPlace(key, val, err);
  Serial.printf("settings: %s %s%s%s\n", key, text, ok ? "" : ": ", err.c_str());
}

static void briefSetHour(int hour) {
  String err, json = String(constrain(hour, 0, 23));
  pj::Val val;
  bool ok = pj::parse(json.c_str(), json.length(), val) && cfg::setInPlace("today.hour", val, err);
  Serial.printf("settings: today.hour %s%s%s\n", json.c_str(), ok ? "" : ": ", err.c_str());
}

static String briefSummary() {
  return cfg::flag("today.auto") ? TF(S_BRIEF_AUTO_ON, briefHour()) : String(T(S_BRIEF_AUTO_OFF));
}

// ---------------------------------------------------------------- serial

static void briefCommand(String arg) {
  arg.trim();
  time_t t = time(nullptr);
  if (arg == "now") {
    briefShownDate = briefDate(t);
    if (!(screen == SCREEN_APP && app == APP_BRIEF)) openApp(APP_BRIEF);
    briefMake();
    return;
  }
  if (arg == "ask") {
    if (briefStep != BRIEF_IDLE) return (void)Serial.println("brief: it's being made: ask again in a moment");
    xSemaphoreTake(dataLock, portMAX_DELAY);
    String input = briefInput();
    xSemaphoreGive(dataLock);
    Serial.print(input);
    String why;
    if (!notesStartBrief(input, why)) return (void)Serial.printf("brief: %s\n", why.c_str());
    briefAskOnly = true;
    briefStep = BRIEF_AI, briefStepAt = millis();
    return;
  }
  if (arg == "due") briefShownDate = 0;
  briefLoad();
  RefreshConfig rc = loadRefreshConfig();
  RefreshContext ctx = makeRefreshContext();
  Serial.printf("brief: by itself %s at %02d:00, AI %s, text address %s; came up %ld; kept %ld (%u bytes said%s%s, %u of text%s%s); "
                "making: %d; asleep it would wake in %lu s\n",
                briefAutoOn() ? "on" : "off", briefHour(), briefAiOn() ? "on" : "off", cfg::isSet("today.url") ? "set" : "none", briefShownDate,
                briefKept.date, (unsigned)briefKept.say.size(), briefKept.sayWhy.size() ? ", none: " : "", briefKept.sayWhy.c_str(),
                (unsigned)briefKept.text.size(), briefKept.textWhy.size() ? ", none: " : "", briefKept.textWhy.c_str(), briefStep,
                (unsigned long)briefNextWakeS(rc, ctx));
}
