#include "notes.h"

#include <ESP_I2S.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <WiFiClientSecure.h>
#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>

#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "freertos/idf_additions.h"

#include "card.h"
#include "config.h"
#include "glyphs.h"
#include "i18n.h"
#include "json.h"
#include "net.h"
#include "pins.h"
#include "recipes.h"
#include "settings.h"
#include "voicequeue.h"

// An error reply for the log: its first n characters, with any API key in it
// ("Incorrect API key provided: sk-proj-abc...xyz") cut to "sk-...", so a
// pasted log never carries part of a key.
static String logSafe(const String &reply, unsigned n) {
  String s = reply.substring(0, n);
  for (int at = s.indexOf("sk-"); at >= 0; at = s.indexOf("sk-", at + 3)) {
    int end = at + 3;
    while (end < (int)s.length() && (isalnum((unsigned char)s[end]) || s[end] == '-' || s[end] == '_' || s[end] == '*')) end++;
    s = s.substring(0, at + 3) + "..." + s.substring(end);
  }
  return s;
}

static const int RATE = 16000;
static const size_t MAX_ITEMS = 40;
static const char *FILE_PATH = "/notes.txt";
static std::vector<NoteItem> items;
static bool storage;
static uint32_t listGen;  // bumps on every change: an AI answer about an older list mustn't renumber it
static bool demoActive;   // demo mode: the made-up list lives in RAM only, never written to the flash

std::vector<NoteItem> &notesItems() { return items; }

void notesDemo(bool on) {
  static std::vector<NoteItem> real;
  static bool active;
  if (on == active) return;
  active = demoActive = on;
  if (!on) {
    items = real;
    return;
  }
  real = items;
  uint32_t t = time(nullptr);
  items = {{true, false, "Buy oat milk", t - 3600},
           {true, false, "Book the car service", t - 7200},
           {true, false, "Water the plants", t - 9000},
           {false, false, "Guest WiFi is on the fridge door", t - 86400},
           {true, true, "Pay the electricity bill", t - 260000}};
}

// One item a line: "T0 @1794500000 text" (task, not done, added then), "T1 ..." (done),
// "N0 ..." (note). Older lines have no "@time".
static void save() {
  listGen++;
  if (!storage || demoActive) return;  // demo: the owner's saved list stays as it was
  // A new file, then renamed over the old one: a full flash keeps the old list.
  static const char *TMP = "/notes.tmp";
  File f = LittleFS.open(TMP, "w");
  if (!f) return;
  bool ok = true;
  for (const NoteItem &i : items)
    ok = ok && f.printf("%c%c @%lu %s\n", i.task ? 'T' : 'N', i.done ? '1' : '0', (unsigned long)i.added, i.text.c_str()) > 0;
  f.close();
  // (LittleFS renames over an existing file; if it ever refused, the old one goes first.)
  if (ok && !LittleFS.rename(TMP, FILE_PATH)) ok = LittleFS.remove(FILE_PATH) && LittleFS.rename(TMP, FILE_PATH);
  if (!ok) {
    LittleFS.remove(TMP);
    Serial.println("notes: couldn't save the list (storage full?): the last saved one stays");
  }
}

void notesBegin() {
  storage = LittleFS.begin(true);  // formats the first time
  if (!storage) {
    Serial.println("notes: no storage, the list won't survive a restart");
    return;
  }
  File f = LittleFS.open(FILE_PATH, "r");
  while (f && f.available()) {
    String line = f.readStringUntil('\n');
    if (line.length() < 4) continue;
    NoteItem it = {line[0] == 'T', line[1] == '1', line.substring(3), 0};
    if (it.text.startsWith("@")) {
      int space = it.text.indexOf(' ');
      it.added = strtoul(it.text.c_str() + 1, nullptr, 10);
      it.text = space > 0 ? it.text.substring(space + 1) : String();
    }
    items.push_back(it);
  }
  if (f) f.close();
  Serial.printf("notes: %d saved items\n", (int)items.size());
}

void notesToggle(int index) {
  if (index < 0 || index >= (int)items.size() || !items[index].task) return;
  items[index].done = !items[index].done;
  save();
}

void notesSetTask(int index, bool task) {
  if (index < 0 || index >= (int)items.size()) return;
  items[index].task = task;
  items[index].done = false;
  save();
}

void notesDelete(int index) {
  if (index < 0 || index >= (int)items.size()) return;
  items.erase(items.begin() + index);
  save();
}

uint32_t notesGen() { return listGen; }

void notesSetText(int index, const String &text) {
  if (index < 0 || index >= (int)items.size() || !text.length()) return;
  items[index].text = text;
  save();
}

bool notesAdd(bool task, const String &text) {
  if (items.size() >= MAX_ITEMS || !text.length()) return false;
  items.push_back({task, false, text, (uint32_t)time(nullptr)});
  save();
  return true;
}


static uint32_t markedAt;
bool notesMarked() {
  for (const NoteItem &i : items)
    if (i.mark) return true;
  return false;
}
uint32_t notesMarkedAt() { return markedAt; }
void notesClearMarks() {
  for (NoteItem &i : items) i.mark = 0;
}

static void add(bool task, String text) {
  text = textFold(text);  // as the fonts can draw it: emoji and the like folded or dropped, new lines to spaces
  text.trim();
  if (!text.length()) return;
  if (items.size() >= MAX_ITEMS) {  // full: the oldest finished task goes, else the oldest item
    size_t drop = 0;
    for (size_t i = 0; i < items.size(); i++)
      if (items[i].task && items[i].done) { drop = i; break; }
    items.erase(items.begin() + drop);
  }
  time_t now = time(nullptr);
  items.push_back({task, false, text, now > 1700000000 ? (uint32_t)now : 0, NOTE_NEW});
  markedAt = millis();
}

// ---------------------------------------------------------------- microphone

static const char *micWhy = "";
const char *micError() { return micWhy; }

size_t micRecord(bool (*keepGoing)(), int16_t **pcm) {
  *pcm = nullptr;
  micWhy = "";
  // GPIO19/20 are the chip's USB pins: hand them back to the pin matrix first.
  gpio_reset_pin((gpio_num_t)PIN_MIC_CLK);
  gpio_reset_pin((gpio_num_t)PIN_MIC_DATA);
  pinMode(PIN_MIC_EN, OUTPUT);
  digitalWrite(PIN_MIC_EN, HIGH);

  I2SClass i2s;
  i2s.setPinsPdmRx(PIN_MIC_CLK, PIN_MIC_DATA);
  if (!i2s.begin(I2S_MODE_PDM_RX, RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO)) {
    Serial.println("mic: the PDM input didn't start");
    digitalWrite(PIN_MIC_EN, LOW);
    micWhy = T(S_N_MIC_NOT_STARTED);
    return 0;
  }
  const size_t maxSamples = (size_t)RATE * NOTES_MAX_SECONDS;
  int16_t *buf = (int16_t *)heap_caps_malloc(maxSamples * 2, MALLOC_CAP_SPIRAM);
  size_t n = 0;
  if (buf) {
    i2s.readBytes((char *)buf, 1600 * 2);  // the mic's first 100 ms is its power-up thump: read and overwritten (not 3 KB of the loop's stack)
    while (n < maxSamples && keepGoing()) {
      size_t want = min<size_t>(1600, maxSamples - n);
      n += i2s.readBytes((char *)(buf + n), want * 2) / 2;
    }
  }
  i2s.end();
  digitalWrite(PIN_MIC_EN, LOW);
  if (!buf || !n) {
    if (!buf) Serial.println("mic: no PSRAM for the recording");
    micWhy = T(!buf ? S_N_MIC_NO_MEMORY : S_N_MIC_NOTHING);
    free(buf);
    return 0;
  }

  // Take out the DC offset, then bring the loudest sample to about 70 %.
  int64_t sum = 0;
  for (size_t i = 0; i < n; i++) sum += buf[i];
  int mean = sum / (int64_t)n, peak = 1;
  for (size_t i = 0; i < n; i++) peak = max(peak, abs(buf[i] - mean));
  int gain = min(64 * 256, 23000 * 256 / peak);  // 8.8 fixed point, 64x at most
  for (size_t i = 0; i < n; i++) buf[i] = constrain((buf[i] - mean) * gain / 256, -32767, 32767);
  Serial.printf("mic: %u ms recorded, peak %d, gain %.1fx\n", (unsigned)(n * 1000 / RATE), peak, gain / 256.0);
  *pcm = buf;
  return n;
}

// ---------------------------------------------------------------- OpenAI, or the relay

static String testHost;  // the serial "airelay" command: a fake server, RAM only
static int testPort;

bool notesAiConfigured() { return cfg::isSet("openai.api_key") || testHost.length(); }
void notesTestRelay(const String &host, int port) {
  testHost = host, testPort = port;
  Serial.printf("notes: AI requests go to %s\n", host.length() ? (host + ":" + port + ", TESTING, no certificate check, no key").c_str() : "the settings again");
}

static bool viaRelay() { return testHost.length() || cfg::str("openai.relay_host").length() > 0; }

// Without a relay: OpenAI, or another service that takes the same /v1 paths
// (openai.base_url, such as https://openrouter.ai/api).
static String aiBase() {
  String base = cfg::str("openai.base_url");
  while (base.endsWith("/")) base.remove(base.length() - 1);
  return base.length() ? base : String("https://api.openai.com");
}

// The service's name for the screen: OpenAI, or the host of openai.base_url.
static String aiName() {
  String base = cfg::str("openai.base_url");
  if (!base.length()) return "OpenAI";
  int from = base.indexOf("://") + 3, to = base.indexOf('/', from);
  return base.substring(from, to < 0 ? base.length() : to);
}

// OpenAI's API, straight (checked against the public CAs), or through a
// relay on your own network (openai.relay_host): an HTTPS server that takes
// the same paths and passes them on, checked against your own CA (mqtt.ca)
// when that's set. Runs on the job's task.
static volatile bool cancelled;
const char *cfgRelaySttHeader(bool local, const char **value);  // config_seed.cpp

static int post(const char *path, const String &type, const uint8_t *body, size_t len, String &reply, uint32_t waitMs = 25000) {
  reply = "";
  if (cancelled) return -1;
  NetTls use;
  WiFiClientSecure tls;
  bool relay = viaRelay(), test = testHost.length() > 0;
  netTrust(tls, relay);  // and the 8 s handshake
  if (test) tls.setInsecure();
  tls.setTimeout(waitMs);  // a read waits this long at most (the stream's default is 1 s)
  HTTPClient http;
  http.setTimeout(waitMs);
  http.setConnectTimeout(NET_CONNECT_MS);
  String base = test    ? "https://" + testHost + ":" + testPort
                : relay ? "https://" + cfg::str("openai.relay_host") + ":" + cfg::num("openai.relay_port")
                        : aiBase();
  if (!http.begin(tls, base + path)) return -1;
  if (!test) http.addHeader("Authorization", "Bearer " + cfg::str("openai.api_key"));
  // Which speech-to-text engine the relay uses: OpenAI's, or its own
  // (voice.stt_local). The header is the relay's own, set at build time
  // (config_seed.cpp); release builds send none.
  if (relay) {
    const char *value, *name = cfgRelaySttHeader(cfg::flag("voice.stt_local"), &value);
    if (name) http.addHeader(name, value);
  }
  http.addHeader("Content-Type", type);
  uint32_t start = millis();
  int code = http.POST((uint8_t *)body, len);
  // A TLS handshake that ran out of time comes back as "connection refused": say it didn't answer.
  if (code == HTTPC_ERROR_CONNECTION_REFUSED && millis() - start >= NET_HANDSHAKE_S * 1000UL - 500) code = HTTPC_ERROR_READ_TIMEOUT;
  if (code > 0 && !netReadBody(http, reply, 65536)) {
    reply = "";
    code = NET_ERR_BAD_BODY;  // without its whole body a reply is no answer
  }
  if (code < 0) {
    char err[80] = "";
    tls.lastError(err, sizeof err);
    reply = String(HTTPClient::errorToString(code)) + (err[0] ? String(", ") + err : String());
  }
  http.end();
  return code;
}

// What went wrong, in plain words for the screen.
static String failure(int code, const String &reply) {
  String who = viaRelay() ? String(T(S_N_SVC_RELAY)) : aiName();
  if (code < 0) return netFailText(who.c_str(), code);
  if (code == 402 || reply.indexOf("insufficient_quota") >= 0) return T(S_N_AI_NO_CREDIT);  // 402: OpenRouter's
  if (reply.indexOf("expired") >= 0 || reply.indexOf("invalid_api_key") >= 0 || code == 401) return T(S_N_AI_KEY_REJECTED);
  if (reply.indexOf("model_not_found") >= 0 || reply.indexOf("does not exist") >= 0) return T(S_N_AI_NO_MODEL);
  return netFailText(viaRelay() ? T(S_N_SVC_RELAY) : T(S_N_SVC_AI), code);
}

// ---------------------------------------------------------------- AI spend

// What the AI key has spent, from the service itself (openai.base_url:
// OpenRouter's GET /v1/key), never through the relay: it passes speech and
// notes on, not an account's numbers. With openai.read_key, a read-only
// management key, the whole account too (/v1/keys, /v1/credits). The
// serial "airelay" sends these to its test server as well.
bool notesSpendConfigured() {
  return testHost.length() || (cfg::isSet("openai.api_key") && cfg::str("openai.base_url").length());
}

static const int SPEND_KEYS_PAGE = 100;  // keys in a page of /v1/keys (OpenRouter's examples page by 100)

static int serviceGet(const String &path, const String &key, String &reply, size_t max) {
  reply = "";
  NetTls use;
  WiFiClientSecure tls;
  bool test = testHost.length() > 0;
  netTrust(tls, false);  // and the 8 s handshake
  if (test) tls.setInsecure();
  tls.setTimeout(15000);
  HTTPClient http;
  http.setTimeout(15000);
  http.setConnectTimeout(NET_CONNECT_MS);
  if (!http.begin(tls, (test ? "https://" + testHost + ":" + testPort : aiBase()) + path)) return -1;
  if (!test) http.addHeader("Authorization", "Bearer " + key);
  uint32_t start = millis();
  int code = http.GET();
  if (code == HTTPC_ERROR_CONNECTION_REFUSED && millis() - start >= NET_HANDSHAKE_S * 1000UL - 500) code = HTTPC_ERROR_READ_TIMEOUT;
  if (code > 0 && !netReadBody(http, reply, max)) {
    reply = "";
    code = NET_ERR_BAD_BODY;
  }
  http.end();
  return code;
}

static String spendFailure(int code, bool readKey) {
  String who = aiName();
  if (code == 200) return capFirst(TF(S_N_FAIL_UNREADABLE, who.c_str()));
  if (code == 404) return capFirst(TF(S_N_SPEND_NOT_HERE, who.c_str()));  // a service other than OpenRouter
  if (readKey && code == 401) return capFirst(TF(S_N_SPEND_READ_KEY_REJECTED, who.c_str()));
  if (readKey && code == 403) return T(S_N_SPEND_READ_KEY_GRANT);
  if (code == 401) return T(S_N_AI_KEY_REJECTED);
  return netFailText(who.c_str(), code);
}

bool notesFetchSpend(Spend &out, String &error) {
  error = "";
  if (!netUp()) return error = T(S_N_NO_WIFI), false;
  Spend s = {};
  String reply;
  int code = serviceGet("/v1/key", cfg::str("openai.api_key"), reply, 16384);
  if (code != 200 || !spendReadKey(reply.c_str(), s)) {
    Serial.printf("spend: the key: %d %s\n", code, logSafe(reply, 160).c_str());
    return error = spendFailure(code, false), false;
  }
  String readKey = cfg::str("openai.read_key");
  if (readKey.length()) {
    s.account = true;
    for (int offset = 0, n = SPEND_KEYS_PAGE; n == SPEND_KEYS_PAGE && offset < 10 * SPEND_KEYS_PAGE; offset += n) {
      code = serviceGet("/v1/keys?include_disabled=true&include_expired=true&offset=" + String(offset), readKey, reply, 131072);
      n = code == 200 ? spendAddKeys(reply.c_str(), s) : -1;
      if (n < 0) {  // the key's own numbers still show, with why the account's don't
        Serial.printf("spend: the account's keys: %d %s\n", code, logSafe(reply, 160).c_str());
        error = spendFailure(code, true);
        s.account = false, s.accountDay = s.accountMonth = 0, s.keys = 0;
        break;
      }
    }
    // The balance needs Billing > Read Only, which the read key may well not have.
    if (s.account && ((code = serviceGet("/v1/credits", readKey, reply, 4096)) != 200 || !spendReadCredits(reply.c_str(), s)))
      Serial.printf("spend: no balance (%d)\n", code);
  }
  s.ok = true;
  s.at = time(nullptr);
  out = s;
  Serial.printf("spend: key %.6f today, %.6f this month; limit %s %.2f, %.6f spent; account %s %.6f today, %.6f this month, %d keys, balance %s %.4f\n",
                s.day, s.month, s.budget ? s.every : "none", s.limit, s.spent, s.account ? "yes" : "no", s.accountDay, s.accountMonth, s.keys,
                s.balanceKnown ? "yes" : "no", s.balance);
  return true;
}

// Speech to text, on the job's task: true and the words, or false and why.
// `code`: the HTTP status, or 0 when it never got an answer to go by (no key,
// no WiFi, no memory, a reply that isn't speech to text): what voiceRetryable() reads.
static bool hear(const int16_t *pcm, size_t samples, String &heard, String &error, int &code) {
  code = 0;
  if (!notesAiConfigured()) return error = T(S_N_VOICE_NO_KEY), false;
  if (!netUp()) return error = T(S_N_VOICE_NO_WIFI), false;
  static const char *BOUNDARY = "----stickynote5d1e";
  // The board's language (ISO-639-1, "ro") helps the speech to text: better
  // words, and the right letters. Every part is in `head`, so the length below holds.
  String head = String("--") + BOUNDARY + "\r\nContent-Disposition: form-data; name=\"model\"\r\n\r\n" + cfg::str("notes.stt_model") + "\r\n--" +
                BOUNDARY + "\r\nContent-Disposition: form-data; name=\"language\"\r\n\r\n" + LANGS[i18nLang()].code + "\r\n--" +
                BOUNDARY + "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"note.wav\"\r\n"
                "Content-Type: audio/wav\r\n\r\n";
  String tail = String("\r\n--") + BOUNDARY + "--\r\n";
  size_t pcmBytes = samples * 2, len = head.length() + 44 + pcmBytes + tail.length();
  uint8_t *body = (uint8_t *)heap_caps_malloc(len, MALLOC_CAP_SPIRAM);
  if (!body) return error = T(S_N_MIC_NO_MEMORY), false;
  uint8_t *p = body;
  memcpy(p, head.c_str(), head.length());
  p += head.length();
  voiceWavHeader(p, samples, RATE);
  p += 44;
  memcpy(p, pcm, pcmBytes);
  memcpy(p + pcmBytes, tail.c_str(), tail.length());

  uint32_t start = millis();
  String reply;
  code = post("/v1/audio/transcriptions", String("multipart/form-data; boundary=") + BOUNDARY, body, len, reply);
  free(body);
  if (code != 200) {
    error = failure(code, reply);
    Serial.printf("notes: speech to text failed, %d: %s\n", code, logSafe(reply, 160).c_str());
    return false;
  }
  if (reply.indexOf("\"text\"") < 0) {  // a 200 that isn't speech to text (a captive portal, a wrong server)
    Serial.printf("notes: speech to text sent no text: %s\n", logSafe(reply, 80).c_str());
    code = 0;  // no answer to go by: like no network, it may pass
    return error = capFirst(TF(S_N_VOICE_NOT_STT, viaRelay() ? T(S_N_SVC_RELAY) : aiName().c_str())), false;
  }
  heard = jsonString(reply, "text");
  heard.trim();
  Serial.printf("notes: heard \"%s\" in %lu ms\n", heard.c_str(), (unsigned long)(millis() - start));
  if (!heard.length()) return error = T(S_N_VOICE_NO_WORDS), false;
  return true;
}

// The AI's instructions, in English; what it writes for the person is in
// the board's language (built for each request: the language can change).
// The line words (TASK:, NOTE:...) stay English: applyAnswer() reads them.
static String instructions() {
  String lang = LANGS[i18nLang()].english;
  return "You keep a to-do list and notes shown on a small e-paper screen. You get the numbered list as it is "
         "now and what the person just said. It is often speech turned into text, so it may have small errors. "
         "Reply with lines only, each starting with one of these words, written exactly like this, in English:\n"
         "TASK: a new task, short\n"
         "NOTE: a new note\n"
         "DONE: the number of a task that is now finished\n"
         "UNDONE: the number of a task to open again\n"
         "REMOVE: the number of an item to delete\n"
         "SAY: one short sentence for the person, 150 characters at most\n"
         "Write the text after TASK:, NOTE: and SAY: in " + lang + ", with " + lang + "'s proper letters and "
         "diacritics, and no emoji. "
         "Several things to do become several TASK lines. Something to remember that isn't an action is a NOTE. "
         "If the person asks a question about the list or wants it analysed (what is most urgent, what to do "
         "first, a summary), answer in SAY and change nothing. Always end with exactly one SAY line.";
}

// The list as the AI sees it, numbered from 1. Built on the loop.
static String listText() {
  String list;
  for (size_t i = 0; i < items.size(); i++)
    list += String(i + 1) + ". " + (items[i].task ? (items[i].done ? "[done] " : "[to do] ") : "[note] ") + items[i].text + "\n";
  return list;
}

// Reasoning models take an effort; the older GPT-4 and 3.5 ones refuse the
// field. A service's provider prefix ("openai/gpt-4o-mini") doesn't count.
static bool takesEffort(const String &model) {
  String bare = model.substring(model.lastIndexOf('/') + 1);
  return !bare.startsWith("gpt-4") && !bare.startsWith("gpt-3");
}

// The AI's plain answer to `input` under `instructions`, on the caller's task
// (the job's, or a silent wake's): the HTTP status (0: no AI, no WiFi) and its text.
static int askText(const char *who, const String &instructions, const String &input, String &out, String &reply) {
  out = "";
  if (!notesAiConfigured() || !netUp()) return 0;
  String model = cfg::str("notes.ai_model");
  bool reasons = takesEffort(model);
  String body = "{\"model\":\"" + jsonEscape(model) + "\"," + (reasons ? "\"reasoning\":{\"effort\":\"low\"}," : "") +
                "\"max_output_tokens\":2000,\"store\":false,\"instructions\":\"" + jsonEscape(instructions) +
                "\",\"input\":\"" + jsonEscape(input) + "\"}";
  uint32_t start = millis();
  int code = post("/v1/responses", "application/json", (const uint8_t *)body.c_str(), body.length(), reply);
  int at = reply.indexOf("\"output_text\"");
  if (code == 200 && at >= 0) out = jsonString(reply, "text", at);
  Serial.printf("%s: AI answered %d in %lu ms, %u characters\n", who, code, (unsigned long)(millis() - start), out.length());
  return code;
}

// The AI's turn with the list, on the job's task.
static int askAi(const String &list, const String &heard, String &out, String &reply) {
  String input = "The list now:\n" + (list.length() ? list : String("(empty)\n")) + "\nThe person said: " + heard;
  return askText("notes", instructions(), input, out, reply);
}

// The brief (briefapp.ino): one or two sentences for the top of the day, in
// the board's language, from what the board knows about it (briefAiInput()).
static String briefInstructions() {
  String lang = LANGS[i18nLang()].english;
  return "You write the first line of a person's brief for the day, shown on a small e-paper screen. You get what is "
         "known about their day. Answer with one or two short sentences, 160 characters at most, in " + lang + ", with " +
         lang + "'s proper letters and diacritics. Plain text only: no emoji, no markdown, no quotation marks around it. "
         "Say what matters most today: weather that changes plans (rain or snow and when, frost, strong wind, heat), the "
         "first or the most important event, at most one task. The screen lists the day under your words, so don't "
         "repeat all of it. Use only what you are given; for an empty day, a few kind words.";
}

bool notesAskBrief(const String &input, String &say, String &why) {
  String reply;
  int code = askText("brief", briefInstructions(), input, say, reply);
  if (code == 0) return why = T(!notesAiConfigured() ? S_N_GAME_NO_KEY : S_N_NO_WIFI), false;
  if (code != 200) {
    Serial.printf("brief: %s\n", logSafe(reply, 160).c_str());
    return why = failure(code, reply), false;
  }
  say.trim();
  if (!say.length()) return why = T(S_N_GAME_NOTHING), false;
  why = "";
  return true;
}

// Strict JSON from the AI, on the job's task: the HTTP status (0: no AI, no
// WiFi) and the AI's text, for the caller's own parser on the loop.
// Structured outputs hold the model to the schema; the parsers still trust
// nothing. A recipe (RECIPE_SCHEMA) and the games' requests (games.h).
static int askJson(const char *name, const String &instructions, const String &schema, const String &input, uint32_t waitMs,
                   String &out, String &reply) {
  out = "";
  if (!notesAiConfigured() || !netUp()) return 0;
  String model = cfg::str("notes.ai_model");
  bool reasons = takesEffort(model);
  String body = "{\"model\":\"" + jsonEscape(model) + "\"," + (reasons ? "\"reasoning\":{\"effort\":\"low\"}," : "") +
                "\"max_output_tokens\":6000,\"store\":false,\"instructions\":\"" + jsonEscape(instructions) +
                "\",\"text\":{\"format\":{\"type\":\"json_schema\",\"name\":\"" + name + "\",\"strict\":true,\"schema\":" + schema +
                "}},\"input\":\"" + jsonEscape(input) + "\"}";
  uint32_t start = millis();
  int code = post("/v1/responses", "application/json", (const uint8_t *)body.c_str(), body.length(), reply, waitMs);
  int at = reply.indexOf("\"output_text\"");
  if (code == 200 && at >= 0) out = jsonString(reply, "text", at);
  Serial.printf("%s: AI answered %d in %lu ms, %u characters\n", name, code, (unsigned long)(millis() - start), out.length());
  return code;
}

// The AI's answer applied to the list, on the loop. `sameList`: the list
// hasn't changed since the AI saw it, so its numbers are still right.
static void applyAnswer(const String &heard, int code, const String &out, const String &reply, bool sameList, String &say) {
  notesClearMarks();  // only this answer's changes stand out
  if (!out.length()) {
    // No AI: sort it by how it starts. "Add a task to...", "remind me to...",
    // "I need to..." are tasks; anything else is a note. English starts only:
    // in another language everything said becomes a note.
    static const char *const STARTS[] = {"add a task to ", "add a task ", "add task ", "new task ", "task ", "to do ", "todo ",
                                          "remind me to ", "i need to ", "i have to ", "don't forget to "};
    String lower = heard;
    lower.toLowerCase();
    String task;
    for (const char *start : STARTS)
      if (lower.startsWith(start)) {
        task = heard.substring(strlen(start));
        break;
      }
    while (task.endsWith(".") || task.endsWith("!")) task.remove(task.length() - 1);
    if (task.length()) task.setCharAt(0, toupper(task[0]));
    add(task.length() > 0, task.length() ? task : heard);
    save();
    String why = !notesAiConfigured() ? String(T(S_N_NOTES_NO_KEY))
                 : code == 0          ? String(T(S_N_NOTES_NO_WIFI))
                 : code == 200        ? String(T(S_N_NOTES_NO_ANSWER))
                                      : failure(code, reply);
    say = why + T(task.length() ? S_N_NOTES_ADDED_TASK : S_N_NOTES_SAVED_NOTE);
    Serial.printf("notes: %s\n", logSafe(reply, 160).c_str());
    return;
  }

  // The numbered changes first, against the list the AI saw (removals
  // highest number first); the new items after, so a full list dropping its
  // oldest item can't shift a number the AI meant.
  std::vector<int> remove;
  std::vector<std::pair<bool, String>> adds;
  bool skipped = false;
  say = "";
  int from = 0;
  while (from < (int)out.length()) {
    int nl = out.indexOf('\n', from);
    if (nl < 0) nl = out.length();
    String line = out.substring(from, nl);
    from = nl + 1;
    line.trim();
    int colon = line.indexOf(':');
    if (colon < 0) continue;
    String word = line.substring(0, colon), rest = line.substring(colon + 1);
    rest.trim();
    int number = rest.toInt() - 1;
    bool valid = sameList && number >= 0 && number < (int)items.size();
    bool numbered = word == "DONE" || word == "UNDONE" || word == "REMOVE";
    if (numbered && !sameList) skipped = true;
    if (word == "TASK") adds.push_back({true, rest});
    else if (word == "NOTE") adds.push_back({false, rest});
    else if ((word == "DONE" || word == "UNDONE") && valid) {
      items[number].done = word == "DONE";
      items[number].mark = NOTE_CHANGED;
      markedAt = millis();
    }
    else if (word == "REMOVE" && valid) remove.push_back(number);
    else if (word == "SAY") say = textFold(rest);
  }
  std::sort(remove.begin(), remove.end());
  remove.erase(std::unique(remove.begin(), remove.end()), remove.end());
  for (int i = remove.size() - 1; i >= 0; i--)
    if (remove[i] < (int)items.size()) items.erase(items.begin() + remove[i]);
  for (auto &a : adds) add(a.first, a.second);
  save();
  say.trim();
  if (!say.length()) say = T(S_N_NOTES_DONE);
  if (skipped) say = T(S_N_NOTES_CHANGED);
}

void notesApplyAi(const String &out, String &say) { applyAnswer("", 200, out, "", true, say); }

// ---------------------------------------------------------------- the job

static struct {
  NotesJob kind;
  int16_t *pcm;
  size_t samples;
  String heard, list, error, out, reply;  // in: the typed words and the list; out: the rest
  String instructions, schema;            // a game's request (JOB_GAME)
  const char *name;
  uint32_t waitMs;
  uint32_t gen;
  int code;
  bool heardOk;
  int sttCode;    // speech to text's answer (hear()), for the card's copy
  String queued;  // the recording's copy on the card, "" when there's none
} job;
enum : uint8_t { J_IDLE, J_RUNNING, J_DONE };
static volatile uint8_t jobState = J_IDLE;
static TaskHandle_t worker;

static void workerTask(void *) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    if (jobState != J_RUNNING) continue;
    bool typed = job.kind == JOB_TYPED || job.kind == JOB_RECIPE_TYPED || job.kind == JOB_GAME || job.kind == JOB_BRIEF;
    job.heardOk = typed;
    job.sttCode = 200;
    if (!typed) job.heardOk = hear(job.pcm, job.samples, job.heard, job.error, job.sttCode);
    free(job.pcm);
    job.pcm = nullptr;
    job.code = 0;
    if (job.kind == JOB_BRIEF) {
      if (!cancelled) job.code = notesAskBrief(job.heard, job.out, job.error) ? 200 : -1;
    } else if (job.kind == JOB_GAME) {
      if (!cancelled) {
        job.code = askJson(job.name, job.instructions, job.schema, job.heard, job.waitMs, job.out, job.reply);
        if (job.code == 0) job.error = T(!notesAiConfigured() ? S_N_GAME_NO_KEY : S_N_GAME_NO_WIFI);
        else if (job.code != 200) job.error = failure(job.code, job.reply);
        else if (!job.out.length()) job.error = T(S_N_GAME_NOTHING);
        if (job.code != 200) Serial.printf("%s: %s\n", job.name, logSafe(job.reply, 160).c_str());
      }
    } else if (notesJobIsRecipe(job.kind)) {
      if (job.heardOk && !cancelled) {
        job.code = askJson("recipe", recipeInstructions(), RECIPE_SCHEMA, "The person said: " + job.heard, 45000, job.out, job.reply);  // a recipe takes a while
        if (job.code == 0) job.error = T(!notesAiConfigured() ? S_N_RECIPE_NO_KEY : S_N_RECIPE_NO_WIFI);
        else if (job.code != 200) job.error = failure(job.code, job.reply);
        else if (!job.out.length()) job.error = T(S_N_RECIPE_NONE);
        if (job.code != 200) Serial.printf("recipes: %s\n", logSafe(job.reply, 160).c_str());
      }
    } else if (job.kind != JOB_DICTATE && job.heardOk && !cancelled) job.code = askAi(job.list, job.heard, job.out, job.reply);
    Serial.printf("notes: the job's stack has %u bytes to spare\n", (unsigned)uxTaskGetStackHighWaterMark(nullptr));
    __sync_synchronize();
    jobState = J_DONE;
  }
}

void notesWorkerBegin() {
  if (worker) return;
  // The stack in PSRAM: this task never writes the flash (the loop saves).
  if (xTaskCreatePinnedToCoreWithCaps(workerTask, "notes", 16384, nullptr, 1, &worker, 0, MALLOC_CAP_SPIRAM) != pdPASS) {
    worker = nullptr;
    Serial.println("notes: the network task didn't start");
  }
}

bool notesStart(NotesJob kind, int16_t *pcm, size_t samples, const String &typed, String &why, const String &queued) {
  if (!worker || jobState == J_RUNNING) {
    free(pcm);
    why = T(worker ? S_N_STILL_FINISHING : S_N_NO_MEMORY_RESTART);
    return false;
  }
  job.kind = kind;
  job.pcm = pcm;
  job.samples = samples;
  job.queued = queued;
  job.heard = kind == JOB_TYPED || kind == JOB_RECIPE_TYPED ? typed : String();
  job.list = kind == JOB_DICTATE || notesJobIsRecipe(kind) ? String() : listText();
  job.gen = listGen;
  job.error = job.out = job.reply = "";
  cancelled = false;
  __sync_synchronize();
  jobState = J_RUNNING;
  xTaskNotifyGive(worker);
  return true;
}

bool notesStartGame(const char *name, const String &instructions, const String &schema, const String &input, uint32_t waitMs, String &why) {
  if (!worker || jobState == J_RUNNING) {
    why = T(worker ? S_N_STILL_FINISHING_REQUEST : S_N_NO_MEMORY_RESTART);
    return false;
  }
  job.kind = JOB_GAME;
  job.pcm = nullptr;
  job.samples = 0;
  job.queued = "";
  job.heard = input;
  job.list = "";
  job.instructions = instructions;
  job.schema = schema;
  job.name = name;
  job.waitMs = waitMs;
  job.error = job.out = job.reply = "";
  cancelled = false;
  __sync_synchronize();
  jobState = J_RUNNING;
  xTaskNotifyGive(worker);
  return true;
}

bool notesStartBrief(const String &input, String &why) {
  if (!worker || jobState != J_IDLE) {
    why = T(worker ? S_N_STILL_FINISHING_REQUEST : S_N_NO_MEMORY_RESTART);
    return false;
  }
  job.kind = JOB_BRIEF;
  job.pcm = nullptr;
  job.samples = 0;
  job.queued = "";
  job.heard = input;
  job.list = "";
  job.error = job.out = job.reply = "";
  cancelled = false;
  __sync_synchronize();
  jobState = J_RUNNING;
  xTaskNotifyGive(worker);
  return true;
}

NotesJob notesKind() { return job.kind; }

bool notesPending() { return jobState != J_IDLE && !cancelled; }
bool notesBusy() { return jobState == J_RUNNING; }
uint32_t notesStackFree() { return worker ? uxTaskGetStackHighWaterMark(worker) : 0; }

// ---------------------------------------------------------------- the voice queue

static const char *const VOICE_DIR = CARD_ROOT "/.sticky/voice";
static std::vector<String> waiting;  // the recordings in VOICE_DIR, oldest first, as last counted
static unsigned waitingCard = ~0u;   // the card (cardGeneration()) `waiting` was counted on
static std::vector<String> refused;  // the service refused these: left alone until the settings change
static uint32_t refusedGen;          // the settings (cfg::generation()) they were refused under
static int queueFails;               // failures in a row that may pass (no network, the key, the credit)
static uint32_t queueFailAt;

// Counts what waits on the card, on the loop. A half-written one (".tmp", the
// battery gone mid-write) is thrown away.
static void queueScan() {
  waiting.clear();
  waitingCard = cardGeneration();
  DIR *d = opendir(VOICE_DIR);
  if (!d) return;
  while (struct dirent *e = readdir(d)) {
    if (voiceIsRecording(e->d_name)) waiting.push_back(e->d_name);
    else if (String(e->d_name).endsWith(".tmp")) remove((String(VOICE_DIR) + "/" + e->d_name).c_str());
  }
  closedir(d);
  std::sort(waiting.begin(), waiting.end());
}

bool notesQueueSave(const int16_t *pcm, size_t samples, String &path) {
  path = "";
  if (!cardIn() || !cardMount()) return false;
  mkdir(CARD_ROOT "/.sticky", 0777);  // there already: an error nobody needs
  mkdir(VOICE_DIR, 0777);
  static unsigned seq;
  char name[24];
  voiceName(name, sizeof name, (long)time(nullptr), seq++);
  String full = String(VOICE_DIR) + "/" + name, tmp = full + ".tmp";
  FILE *f = fopen(tmp.c_str(), "wb");
  if (!f) return false;
  uint8_t h[44];
  voiceWavHeader(h, samples, RATE);
  bool ok = fwrite(h, 1, sizeof h, f) == sizeof h && fwrite(pcm, 2, samples, f) == samples;
  ok = fclose(f) == 0 && ok;
  if (!ok || rename(tmp.c_str(), full.c_str()) != 0) {  // a full or locked card: nothing half there
    remove(tmp.c_str());
    Serial.println("voice: couldn't keep the recording on the card");
    return false;
  }
  if (waitingCard != cardGeneration()) queueScan();
  else waiting.push_back(name), std::sort(waiting.begin(), waiting.end());
  Serial.printf("voice: kept %s on the card, %u waiting\n", name, (unsigned)waiting.size());
  path = full;
  return true;
}

int notesQueued() { return cardIn() ? (int)waiting.size() : 0; }

// A recording from the card into PSRAM, as micRecord() leaves one: the
// samples, 0 when it can't be read. As long as the header says, or as much as
// is there when that is less (a file still being copied), 30 s at most.
static size_t queueRead(const String &full, int16_t **pcm) {
  *pcm = nullptr;
  FILE *f = fopen(full.c_str(), "rb");
  if (!f) return 0;
  uint8_t h[44];
  size_t samples = 0;
  if (fread(h, 1, sizeof h, f) == sizeof h && !memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4)) {
    size_t said = (h[40] | h[41] << 8 | h[42] << 16 | (uint32_t)h[43] << 24) / 2;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, sizeof h, SEEK_SET);
    size_t there = size > (long)sizeof h ? (size_t)(size - sizeof h) / 2 : 0;
    samples = min(min(said, there), (size_t)RATE * NOTES_MAX_SECONDS);
  }
  int16_t *buf = samples ? (int16_t *)heap_caps_malloc(samples * 2, MALLOC_CAP_SPIRAM) : nullptr;
  if (buf && fread(buf, 2, samples, f) != samples) free(buf), buf = nullptr;
  fclose(f);
  *pcm = buf;
  return buf ? samples : 0;
}

// The card's copy of the recording that just went out, on the loop: removed
// once its words are kept, or when nothing was heard or it was cancelled;
// kept, with the next try further off, when the failure may pass; kept but
// left alone until the settings change when the service refused it.
static void queueSettle(bool dropped, String *say) {
  if (!job.queued.length()) return;
  String full = job.queued, name = full.substring(full.lastIndexOf('/') + 1);
  job.queued = "";
  bool failed = !dropped && !job.heardOk;
  if (failed && voiceRetryable(job.sttCode)) {
    queueFails++, queueFailAt = millis();
    if (say) *say = TF(S_N_QUEUE_KEPT, say->c_str());
    return;
  }
  if (failed && job.sttCode != 200) {  // 200 with no words: nothing was heard, nothing to keep
    refused.push_back(name);
    if (say) *say = TF(S_N_QUEUE_REFUSED, say->c_str());
    return;
  }
  if (job.heardOk) queueFails = 0;
  remove(full.c_str());
  waiting.erase(std::remove(waiting.begin(), waiting.end(), name), waiting.end());
}

void notesQueueTick() {
  if (!worker || jobState != J_IDLE) return;
  static uint32_t lookedAt;
  if (lookedAt && millis() - lookedAt < 3000) return;  // the card's switch and the list, every 3 s at most
  lookedAt = millis();
  if (cfg::generation() != refusedGen) refusedGen = cfg::generation(), refused.clear(), queueFails = 0;  // new settings: everything may go
  if (!cardIn()) return;
  static uint32_t scannedAt;
  if (waitingCard != cardGeneration() || millis() - scannedAt > 60000) {  // a new card, or once a minute (files put there by other means)
    if (!cardMount()) return;
    queueScan();
    scannedAt = millis();
  }
  if (waiting.empty() || !netUp() || !notesAiConfigured()) return;
  if (queueFails && millis() - queueFailAt < voiceBackoffMs(queueFails)) return;
  for (const String &name : waiting) {
    if (std::find(refused.begin(), refused.end(), name) != refused.end()) continue;
    String full = String(VOICE_DIR) + "/" + name, why;
    int16_t *pcm;
    size_t samples = queueRead(full, &pcm);
    if (samples < (size_t)RATE / 2) {  // unreadable, or under half a second (as the screen says "too short"): nothing to send, ever
      free(pcm);
      Serial.printf("voice: %s can't be read or is too short, dropped\n", name.c_str());
      remove(full.c_str());
      queueScan();
      return;
    }
    Serial.printf("voice: sending %s from the card (%u s)\n", name.c_str(), (unsigned)(samples / RATE));
    notesStart(JOB_NOTE, pcm, samples, "", why, full);
    return;
  }
}

void notesCancel() {
  if (jobState == J_IDLE) return;
  cancelled = true;
  if (jobState == J_DONE) queueSettle(true, nullptr), jobState = J_IDLE;
  Serial.println("notes: cancelled");
}

bool notesFinish(String &say, String &heard, NotesJob &kind, String *raw) {
  if (jobState != J_DONE) return false;
  __sync_synchronize();
  if (cancelled) {  // nobody's waiting for it
    queueSettle(true, nullptr);
    jobState = J_IDLE;
    return false;
  }
  kind = job.kind;
  heard = job.heard;
  if (!job.heardOk) say = job.error;
  else if (job.kind == JOB_DICTATE) say = "";
  else if (notesJobIsRecipe(job.kind) || job.kind == JOB_GAME || job.kind == JOB_BRIEF) {
    say = job.error;
    if (raw) *raw = job.out;
  }
  else applyAnswer(job.heard, job.code, job.out, job.reply, job.gen == listGen, say);
  queueSettle(false, &say);
  job.heard = job.list = job.out = job.reply = job.instructions = job.schema = "";
  jobState = J_IDLE;
  return true;
}
