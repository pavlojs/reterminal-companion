#include "net.h"

#include <HTTPClient.h>
#include <PubSubClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <algorithm>
#include <memory>

#include "config.h"
#include "glyphs.h"
#include "i18n.h"
#include "esp_heap_caps.h"
#include "esp_mac.h"
#include "esp_sleep.h"
#include "esp_sntp.h"
#include "here.h"
#include "letsencrypt_ca.h"
#include "ota.h"
#include "provjson.h"
#include "settings.h"

// ESP-IDF's bundle of public root CAs, in the core's mbedtls library.
extern const uint8_t caBundleStart[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t caBundleEnd[] asm("_binary_x509_crt_bundle_end");

bool netUp() { return WiFi.status() == WL_CONNECTED; }

int rssiBars(int rssi) { return rssi > -55 ? 4 : rssi > -67 ? 3 : rssi > -78 ? 2 : 1; }

int netBars() { return netUp() ? rssiBars(WiFi.RSSI()) : 0; }

bool timeKnown() { return time(nullptr) > 1700000000; }

// Without device.timezone the clock follows the weather's place: open-meteo
// answers (timezone=auto) with that place's offset from UTC, and it's fetched
// every 30 minutes, so a change to or from summer time shows within the hour.
// Kept in RTC memory so deep-sleep wakes keep the local offset before WiFi.
// Written and read on the network task only (and in setup, before it starts).
RTC_DATA_ATTR static char autoTz[24];
RTC_DATA_ATTR static char rtcPlace[48], rtcLat[12], rtcLon[12];
RTC_DATA_ATTR static bool rtcLocated;
static bool rtcInited = false;

static void initRtcOnce() {
  if (rtcInited) return;
  rtcInited = true;
  if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_UNDEFINED) {
    autoTz[0] = 0;
    rtcPlace[0] = rtcLat[0] = rtcLon[0] = 0;
    rtcLocated = false;
  }
}

static const char *timezoneNow() {
  initRtcOnce();
  static String tz;  // setenv copies it, but configTzTime keeps the pointer
  tz = cfg::isSet("device.timezone") || !autoTz[0] ? cfg::str("device.timezone") : String(autoTz);
  return tz.c_str();
}

// The same choice as timezoneNow(), without touching the string the clock keeps a pointer to.
String netTimezone() {
  initRtcOnce();
  return cfg::isSet("device.timezone") || !autoTz[0] ? cfg::str("device.timezone") : String(autoTz);
}

void netApplyTimezone() {
  initRtcOnce();
  setenv("TZ", timezoneNow(), 1);
  tzset();
}

// "utc_offset_seconds":7200 and "timezone_abbreviation":"EET" -> "<EET>-2:00"
// (POSIX counts the other way round). Only when no zone is set.
static void autoTimezone(const String &body) {
  if (cfg::isSet("device.timezone")) return;
  int at = body.indexOf("\"utc_offset_seconds\":");
  if (at < 0) return;
  long off = atol(body.c_str() + at + 21);
  if (off < -14 * 3600 || off > 14 * 3600) return;
  String abbr;
  int a = body.indexOf("\"timezone_abbreviation\":\"");
  if (a >= 0) {
    a += 25;
    abbr = body.substring(a, body.indexOf('"', a));
  }
  bool plain = abbr.length() >= 3 && abbr.length() <= 6;
  for (char c : abbr) plain = plain && (isalnum((unsigned char)c) || c == '+' || c == '-');
  if (!plain) abbr = "LOC";
  long m = labs(off) / 60;
  char tz[24];
  snprintf(tz, sizeof tz, "<%s>%c%ld:%02ld", abbr.c_str(), off > 0 ? '-' : '+', m / 60, m % 60);
  if (!strcmp(tz, autoTz)) return;
  strlcpy(autoTz, tz, sizeof autoTz);
  Serial.printf("time: no time zone set, so the weather's: %s\n", autoTz);
  netApplyTimezone();
}

bool weatherConfigured() {
  return cfg::flag("weather.locate") || (cfg::isSet("weather.lat") && cfg::isSet("weather.lon"));
}
bool weatherFixed() { return cfg::isSet("weather.lat") && cfg::isSet("weather.lon"); }
bool busConfigured() {
  char codes[BUS_MAX_STOPS][BUS_CODE_MAX];
  return busStopCodes(cfg::str("bus.stops").c_str(), codes, BUS_MAX_STOPS) > 0;
}
bool telemetryConfigured() { return cfg::flag("telemetry.enabled") && cfg::str("mqtt.host").length(); }

// ---------------------------------------------------------------- TLS

static String ownCa;  // setCACert keeps the pointer: loaded once in netBegin(), kept as long as the board runs

int NetPlainClient::read() {
  int c = NetworkClient::read();
  if (c < 0) delay(1);  // nothing yet: let the idle task run
  return c;
}
int NetPlainClient::available() {
  int n = NetworkClient::available();
  if (n <= 0) delay(1);
  return n;
}
int NetTlsClient::read() {
  int c = NetworkClientSecure::read();
  if (c < 0) delay(1);
  return c;
}
int NetTlsClient::available() {
  int n = NetworkClientSecure::available();
  if (n <= 0) delay(1);
  return n;
}

void netTrust(WiFiClientSecure &tls, bool own) {
  if (own && ownCa.length()) tls.setCACert(ownCa.c_str());
  else tls.setCACertBundle(caBundleStart, caBundleEnd - caBundleStart);
  tls.setHandshakeTimeout(NET_HANDSHAKE_S);  // the core's default is 120 s
}

static volatile int tlsOpen, tlsPeak;
static volatile uint32_t tlsLowest = UINT32_MAX;
static portMUX_TYPE tlsMux = portMUX_INITIALIZER_UNLOCKED;

NetTls::NetTls() {
  uint32_t block = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
  portENTER_CRITICAL(&tlsMux);
  tlsOpen = tlsOpen + 1;
  if (tlsOpen > tlsPeak) tlsPeak = tlsOpen;
  if (block < tlsLowest) tlsLowest = block;
  portEXIT_CRITICAL(&tlsMux);
}
NetTls::~NetTls() {
  portENTER_CRITICAL(&tlsMux);
  tlsOpen = tlsOpen - 1;
  portEXIT_CRITICAL(&tlsMux);
}
int netTlsPeak() {
  portENTER_CRITICAL(&tlsMux);
  int p = tlsPeak;
  tlsPeak = tlsOpen;
  portEXIT_CRITICAL(&tlsMux);
  return p;
}
uint32_t netTlsLowestBlock() {
  portENTER_CRITICAL(&tlsMux);
  uint32_t b = tlsLowest;
  tlsLowest = UINT32_MAX;
  portEXIT_CRITICAL(&tlsMux);
  return b == UINT32_MAX ? heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) : b;
}

// ---------------------------------------------------------------- errors, bodies

String capFirst(const String &s) {
  int i = 0;
  uint32_t cp = utf8Next(s.c_str(), i);
  if (!cp) return s;
  String out;
  utf8Append(out, cpUpper(cp, i18nLang() == L_TR));
  return out + (s.c_str() + i);
}

String netFailText(const char *who, int code, const char *secret) {
  switch (code) {
    case HTTPC_ERROR_CONNECTION_REFUSED: return capFirst(TF(S_N_FAIL_REACH, who));
    case HTTPC_ERROR_READ_TIMEOUT: return capFirst(TF(S_N_FAIL_SLOW, who));
    case HTTPC_ERROR_CONNECTION_LOST:
    case HTTPC_ERROR_NOT_CONNECTED: return capFirst(TF(S_N_FAIL_BROKE, who));
    case NET_ERR_BAD_BODY: return capFirst(TF(S_N_FAIL_BODY, who));
    case 401:
    case 403: {
      StrId id = secret && !strcmp(secret, "token") ? S_N_FAIL_TOKEN : secret && !strcmp(secret, "login") ? S_N_FAIL_LOGIN : S_N_FAIL_KEY;
      return capFirst(TF(id, who));
    }
    case 404: return capFirst(TF(S_N_FAIL_404, who));
    case 429: return capFirst(TF(S_N_FAIL_QUOTA, who));
  }
  if (code < 0) return capFirst(TF(S_N_FAIL_REACH, who));
  if (code >= 500) return capFirst(TF(S_N_FAIL_DOWN, who, code));
  return capFirst(TF(S_N_FAIL_CODE, who, code));
}

// A Stream that keeps what's written to it, up to a cap: HTTPClient's
// writeToStream() decodes chunked replies into it and stops at the cap.
class CapSink : public Stream {
 public:
  CapSink(String &out, size_t max) : out(out), max(max) {}
  size_t write(uint8_t b) override { return write(&b, 1); }
  size_t write(const uint8_t *b, size_t n) override {
    if (out.length() + n > max) return over = true, 0;
    out.concat((const char *)b, n);
    return n;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  String &out;
  size_t max;
  bool over = false;
};

bool netReadBody(HTTPClient &http, String &out, size_t max) {
  out = "";
  int size = http.getSize();
  if (size > (int)max) {
    Serial.printf("net: a reply of %d bytes, more than the %u expected: refused\n", size, (unsigned)max);
    return false;
  }
  if (size > 0) out.reserve(size);
  CapSink sink(out, max);
  int n = http.writeToStream(&sink);
  if (sink.over) Serial.printf("net: a reply longer than %u bytes: refused\n", (unsigned)max);
  return n >= 0 && !sink.over;
}

// ---------------------------------------------------------------- WiFi

static SemaphoreHandle_t wifiMutex;
static volatile uint8_t lastReason;
static char target[33];  // the network being joined: a disconnect from another one isn't its answer

static void onWifiEvent(arduino_event_id_t event, arduino_event_info_t info) {
  if (event != ARDUINO_EVENT_WIFI_STA_DISCONNECTED) return;
  const wifi_event_sta_disconnected_t &d = info.wifi_sta_disconnected;
  // Leaving the network it was on can be reported under the new name: not an answer either.
  if (d.reason == WIFI_REASON_ASSOC_LEAVE || d.reason == WIFI_REASON_STA_LEAVING) return;
  if (d.ssid_len == strlen(target) && !memcmp(d.ssid, target, d.ssid_len)) lastReason = d.reason;
}

static void beginJoin(const String &ssid, const String &pass) {
  strlcpy(target, ssid.c_str(), sizeof target);
  lastReason = 0;
  WiFi.begin(ssid.c_str(), pass.c_str());
}

static void wifiInit() {
  if (wifiMutex) return;
  wifiMutex = xSemaphoreCreateMutex();
  WiFi.onEvent(onWifiEvent);
  WiFi.persistent(false);  // the networks live in the settings, not in the WiFi driver's own flash
}

bool netLockWifi(uint32_t waitMs) {
  wifiInit();
  return xSemaphoreTake(wifiMutex, pdMS_TO_TICKS(waitMs)) == pdTRUE;
}

void netUnlockWifi() { xSemaphoreGive(wifiMutex); }

// Waits for the link. Not cut short by a refusal: the driver tries again by
// itself, and a first refusal is often only that (the router busy); after
// the wait, lastReason says why it never worked.
static bool waitJoined(uint32_t timeoutMs, bool (*abortFn)() = nullptr) {
  uint32_t start = millis();
  while (!netUp() && millis() - start < timeoutMs) {
    if (abortFn && abortFn()) return false;
    delay(50);
  }
  return netUp();
}

// The time servers, as addresses. SNTP given names looks them up itself, and
// when that lookup is still in flight as this task makes its own (the first
// weather or calendar fetch after joining), lwIP finishes SNTP's on this task:
// SNTP then sends from outside lwIP's core lock and the board resets
// ("udp_new_ip_type: Required to lock TCPIP core"). Looked up here, before SNTP
// starts, SNTP never uses DNS. lwIP keeps the pointers, hence the static strings.
static void startClock() {
  static char servers[2][46];
  static const char *const NAMES[2] = {"pool.ntp.org", "time.cloudflare.com"};
  esp_sntp_stop();  // a lookup of the last connection's SNTP can't be pending either
  for (int i = 0; i < 2; i++) {
    IPAddress ip;
    if (WiFi.hostByName(NAMES[i], ip) == 1) strlcpy(servers[i], ip.toString().c_str(), sizeof servers[i]);
    else strlcpy(servers[i], NAMES[i], sizeof servers[i]);  // no DNS now: SNTP tries the name itself
  }
  configTzTime(timezoneNow(), servers[0], servers[1]);
}

static void joined() {
  Serial.printf("wifi: connected, %s, %d dBm\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
  startClock();
  cfg::confirm();  // settings that get the board online stay (config.h, the trial)
}

// "Not found" answers: the network isn't in range (or not with a security it can use).
static bool notFound(uint8_t r) {
  return r == WIFI_REASON_NO_AP_FOUND || r == WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY ||
         r == WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD || r == WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD;
}

// Each saved network in turn, the radio's lock held for one try at a time
// (10 s at most) so the setup protocol's scan and test get in between.
static bool connectEach(bool *inRange, uint32_t perNetMs = 10000, uint32_t ntpMs = 5000, bool (*abortFn)() = nullptr) {
  std::vector<WifiCred> nets = cfg::wifiNetworks();
  bool seen = false;
  for (const WifiCred &n : nets) {
    if (abortFn && abortFn()) return false;
    if (!netLockWifi(5000)) break;  // the setup app is using the radio: the next round
    if (netUp()) {
      netUnlockWifi();
      if (inRange) *inRange = true;
      return true;
    }
    WiFi.mode(WIFI_STA);
    Serial.printf("wifi: trying %s\n", n.ssid.c_str());
    beginJoin(n.ssid, n.pass);
    bool ok = waitJoined(perNetMs, abortFn);
    if (ok) joined();
    else {
      if (lastReason && !notFound(lastReason)) seen = true;
      WiFi.disconnect();
    }
    netUnlockWifi();
    if (ok) {
      if (inRange) *inRange = true;
      uint32_t ntpStart = millis();
      while (!timeKnown() && millis() - ntpStart < ntpMs) {
        if (abortFn && abortFn()) break;
        delay(100);  // NTP, outside the lock
      }
      return true;
    }
    if (abortFn && abortFn()) return false;
    delay(100);
  }
  if (inRange) *inRange = seen;
  Serial.printf("wifi: no saved network answered%s\n", seen ? " (one is in range)" : "");
  return false;
}

bool netConnect(bool *inRange) {
  if (netUp()) return true;
  if (cfg::wifiNetworks().empty()) return false;
  return connectEach(inRange);
}

bool netConnectFast(uint32_t perNetMs, uint32_t ntpMs, bool (*abortFn)()) {
  if (netUp()) return true;
  if (cfg::wifiNetworks().empty()) return false;
  return connectEach(nullptr, perNetMs, ntpMs, abortFn);
}

bool netReconnect() {
  if (!netLockWifi()) return false;
  WiFi.disconnect();
  netUnlockWifi();
  delay(200);
  return connectEach(nullptr);
}

static String reasonText(uint8_t r) {
  switch (r) {
    case WIFI_REASON_NO_AP_FOUND: return T(S_N_WIFI_NOT_IN_RANGE);
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_MIC_FAILURE: return T(S_N_WIFI_WRONG_PASSWORD);
    case WIFI_REASON_ASSOC_FAIL: return T(S_N_WIFI_REFUSED);
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD: return T(S_N_WIFI_SECURITY);
    case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
    case WIFI_REASON_BEACON_TIMEOUT: return T(S_N_WIFI_WEAK);
    case WIFI_REASON_AUTH_EXPIRE:
    case WIFI_REASON_ASSOC_EXPIRE:
    case WIFI_REASON_ASSOC_TOOMANY:
    case WIFI_REASON_CONNECTION_FAIL:
    case WIFI_REASON_AP_TSF_RESET: return T(S_N_WIFI_NOT_LET_IN);
    case 0: return T(S_N_WIFI_NO_ANSWER);
    default: return TF(S_N_WIFI_TURNED_AWAY, (int)r);
  }
}

bool netScan(std::vector<NetSeen> &out, String &why) {
  out.clear();
  if (!netLockWifi(5000)) return why = T(S_N_WIFI_BUSY), false;
  if (!(WiFi.getMode() & WIFI_STA)) WiFi.mode(WIFI_STA);
  int n = -2;
  for (int attempt = 0; attempt < 3 && n < 0; attempt++) {
    if (attempt) delay(700);
    WiFi.scanDelete();
    n = WiFi.scanNetworks(false, false);
  }
  Serial.printf("wifi: scan, %d networks\n", n);
  for (int i = 0; i < n; i++) {
    String ssid = WiFi.SSID(i);
    if (!ssid.length()) continue;  // hidden
    bool dup = false;
    for (NetSeen &o : out)
      if (o.ssid == ssid) {
        o.rssi = max(o.rssi, (int)WiFi.RSSI(i));
        dup = true;
      }
    if (!dup) out.push_back({ssid, (int)WiFi.RSSI(i), WiFi.encryptionType(i) != WIFI_AUTH_OPEN});
  }
  WiFi.scanDelete();
  netUnlockWifi();
  std::sort(out.begin(), out.end(), [](const NetSeen &a, const NetSeen &b) { return a.rssi > b.rssi; });
  if (out.size() > 20) out.resize(20);
  if (n < 0) return why = T(S_N_WIFI_SCAN_FAILED), false;
  return true;
}

bool netSeesAny(const std::vector<String> &ssids) {
  std::vector<NetSeen> seen;
  String why;
  if (ssids.empty() || !netScan(seen, why)) return false;
  for (const NetSeen &n : seen)
    for (const String &s : ssids)
      if (n.ssid == s) return true;
  return false;
}

bool netJoin(const String &ssid, const String &pass, String &why, uint32_t timeoutMs) {
  if (!netLockWifi(5000)) return why = T(S_N_WIFI_BUSY), false;
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(100);
  beginJoin(ssid, pass);
  bool ok = waitJoined(timeoutMs);
  if (ok) joined();
  else {
    why = reasonText(lastReason);
    WiFi.disconnect();
  }
  netUnlockWifi();
  Serial.printf("wifi: join %s: %s\n", ssid.c_str(), ok ? "ok" : why.c_str());
  return ok;
}

// ---------------------------------------------------------------- weather

// The number after `"key":` at or after `from`; NAN when it isn't there.
static float numberAfter(const String &json, const char *key, int from) {
  String k = String("\"") + key + "\":";
  int at = json.indexOf(k, from);
  if (at < 0) return NAN;
  at += k.length();
  while (at < (int)json.length() && json[at] == ' ') at++;
  char c = at < (int)json.length() ? json[at] : 0;
  if (!(isdigit((unsigned char)c) || c == '-' || c == '.')) return NAN;  // null, a string, the end
  return atof(json.c_str() + at);
}

// Up to `max` numbers of the array after `"key":[` at or after `from`.
static int numbersAfter(const String &json, const char *key, int from, float *out, int max) {
  String k = String("\"") + key + "\":[";
  int at = json.indexOf(k, from);
  if (at < 0) return 0;
  at += k.length();
  int end = json.indexOf(']', at), n = 0;
  while (at < end && n < max) {
    out[n++] = json.substring(at, end).toFloat();
    at = json.indexOf(',', at);
    if (at < 0 || at > end) break;
    at++;
  }
  return n;
}

// Where the forecast is for: the settings, until (and unless) the lookup
// from the internet address answers.
// Fixed buffers, not Strings: the screen reads `place` while the network
// task may write it, and a char array never moves (a torn name at worst,
// never freed memory). Loaded in netBegin(), before the network task.
static char place[48], latitude[12], longitude[12];

// A fixed place (both coordinates) is home. With weather.away on, the board
// is away on any network but the first saved one: the place above is then
// the town found from the internet address, and home is Weather's other
// place (a sideways swipe). On the first network the place is home, and
// nothing is looked up.
static char homePlace[48], homeLat[12], homeLon[12];
static volatile bool away, testAway, relocateAsk;
static volatile uint32_t placeGen;  // one more each time the place changes

static void setPlace(const char *name, const char *lat, const char *lon) {
  utf8Copy(place, name, sizeof place);
  strlcpy(latitude, lat, sizeof latitude);
  strlcpy(longitude, lon, sizeof longitude);
  placeGen = placeGen + 1;
}

static void loadWhere() {
  initRtcOnce();
  utf8Copy(place, cfg::str("weather.place").c_str(), sizeof place);
  latitude[0] = longitude[0] = 0;
  if (cfg::isSet("weather.lat") && cfg::isSet("weather.lon")) {
    snprintf(latitude, sizeof latitude, "%.2f", cfg::real("weather.lat"));
    snprintf(longitude, sizeof longitude, "%.2f", cfg::real("weather.lon"));
  }
  utf8Copy(homePlace, place, sizeof homePlace);
  strlcpy(homeLat, latitude, sizeof homeLat);
  strlcpy(homeLon, longitude, sizeof homeLon);
  if (cfg::flag("weather.locate") && !weatherFixed() && rtcLocated && rtcLat[0] && rtcLon[0]) {
    utf8Copy(place, rtcPlace, sizeof place);
    strlcpy(latitude, rtcLat, sizeof latitude);
    strlcpy(longitude, rtcLon, sizeof longitude);
  }
}

void netBegin() {
  wifiInit();
  ownCa = cfg::str("mqtt.ca");
  loadWhere();
}

bool netDemo;
const char *weatherPlace() { return netDemo ? "Lisbon" : place; }
const char *weatherHomePlace() { return netDemo ? "Lisbon" : homePlace; }
bool weatherAway() { return away; }
uint32_t weatherPlaceGen() { return placeGen; }
uint32_t weatherWhere() {  // FNV-1a over the coordinates
  uint32_t h = 2166136261u;
  for (const char *p : {(const char *)latitude, ",", (const char *)longitude})
    for (; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
  return h;
}
float weatherKmFromHome() { return hereDistanceKm(atof(homeLat), atof(homeLon), atof(latitude), atof(longitude)); }
void weatherTestAway(bool on) {
  testAway = on, relocateAsk = true;
  Serial.printf("weather: %s\n", on ? "TESTING, as if on another network than home's" : "home's network as it is");
}
bool weatherRelocateAsked() {
  bool asked = relocateAsk;
  relocateAsk = false;
  return asked;
}

bool weatherKnowsWhere() { return latitude[0] && longitude[0]; }

long localDate(time_t t) {
  struct tm tm;
  localtime_r(&t, &tm);
  return (tm.tm_year + 1900) * 10000L + (tm.tm_mon + 1) * 100 + tm.tm_mday;
}

int weatherDayIndex(const Weather &w, time_t day) {
  long d = localDate(day);
  for (int i = 0; i < w.days; i++)
    if (w.dayDate[i] == d) return i;
  return -1;
}

static String textAfter(const String &json, const char *key) {
  String k = String("\"") + key + "\":\"";
  int at = json.indexOf(k);
  if (at < 0) return "";
  at += k.length();
  return json.substring(at, json.indexOf('"', at));
}

// Home's network: the first one saved.
static bool onHomeNetwork() {
  if (testAway) return false;
  std::vector<WifiCred> nets = cfg::wifiNetworks();
  return !nets.empty() && netName() == nets[0].ssid;
}

// The town from the internet address, when there's one to find: without a
// fixed place (weather.locate), or with one away from home (weather.away).
// True when that's done, or there's nothing to find; false to try again later.
bool weatherLocate() {
  bool fixed = weatherFixed();
  if (fixed && (!cfg::flag("weather.away") || onHomeNetwork())) {
    if (away) {
      away = false;
      setPlace(homePlace, homeLat, homeLon);
      Serial.println("weather: home again");
    }
    return true;
  }
  if (!fixed && !cfg::flag("weather.locate")) return true;
  if (!netUp()) return false;
  NetPlainClient plain;  // before the HTTPClient: it must outlive it (net.h)
  HTTPClient http;
  http.setTimeout(6000);
  http.setConnectTimeout(NET_CONNECT_MS);
  if (!http.begin(plain, "http://ip-api.com/json/?fields=status,city,lat,lon")) return false;
  int status = http.GET();
  String body;
  if (status == 200 && !netReadBody(http, body, 2048)) status = -200;
  http.end();
  String city = textAfter(body, "city");
  float lat = numberAfter(body, "lat", 0), lon = numberAfter(body, "lon", 0);
  if (status != 200 || !city.length() || isnan(lat) || isnan(lon) || fabsf(lat) > 90 || fabsf(lon) > 180) {
    Serial.printf("weather: couldn't find the town from the address (%d)\n", status);
    return false;
  }
  char la[12], lo[12];
  snprintf(la, sizeof la, "%.2f", lat);
  snprintf(lo, sizeof lo, "%.2f", lon);
  setPlace(city.c_str(), la, lo);
  if (fixed) {
    away = true;
    Serial.printf("weather: away from home, the address is in %s\n", place);
    return true;
  }
  strlcpy(rtcLat, la, sizeof rtcLat);
  strlcpy(rtcLon, lo, sizeof rtcLon);
  utf8Copy(rtcPlace, city.c_str(), sizeof rtcPlace);
  rtcLocated = true;
  Serial.printf("weather: the address is in %s\n", place);
  return true;
}

bool fetchWeather(Weather &w, String &error, bool home) {
  error = "";
  const char *lat = home ? homeLat : latitude, *lon = home ? homeLon : longitude;
  if (!netUp() || !lat[0] || !lon[0]) return error = T(S_N_NO_WIFI), false;
  NetTls use;
  NetTlsClient tls;
  tls.setCACert(LETSENCRYPT_CA);  // api.open-meteo.com is on Let's Encrypt
  tls.setHandshakeTimeout(NET_HANDSHAKE_S);
  tls.setTimeout(10000);          // or body reads stop after the stream's 1 s default
  HTTPClient http;
  http.setTimeout(10000);
  http.setConnectTimeout(NET_CONNECT_MS);
  String url = String("https://api.open-meteo.com/v1/forecast?latitude=") + lat + "&longitude=" + lon +
               "&current=temperature_2m,relative_humidity_2m,weather_code,wind_speed_10m"
               "&daily=weather_code,temperature_2m_max,temperature_2m_min&timezone=auto&forecast_days=5";
  if (!http.begin(tls, url)) return error = T(S_N_WEATHER_BAD_ADDRESS), false;
  int status = http.GET();
  String body;
  bool read = status == 200 && netReadBody(http, body, 16384);
  http.end();
  if (status != 200 || !read) {
    Serial.printf("weather: request failed, %d\n", status);
    error = netFailText(T(S_N_SVC_WEATHER), status == 200 ? NET_ERR_BAD_BODY : status);
    return false;
  }

  int current = body.indexOf("\"current\":{"), daily = body.indexOf("\"daily\":{");
  if (current < 0 || daily < 0) {
    Serial.println("weather: reply has no current or daily part");
    return error = capFirst(TF(S_N_FAIL_UNREADABLE, T(S_N_SVC_WEATHER))), false;
  }
  Weather r = {};
  r.temp = numberAfter(body, "temperature_2m", current);
  r.humidity = (int)numberAfter(body, "relative_humidity_2m", current);
  r.code = (int)numberAfter(body, "weather_code", current);
  r.wind = numberAfter(body, "wind_speed_10m", current);
  float codes[5];
  r.days = numbersAfter(body, "weather_code", daily, codes, 5);
  r.days = min(r.days, numbersAfter(body, "temperature_2m_max", daily, r.dayMax, 5));
  r.days = min(r.days, numbersAfter(body, "temperature_2m_min", daily, r.dayMin, 5));
  if (isnan(r.temp) || isnan(r.wind) || r.days == 0) {
    Serial.println("weather: reply is missing numbers");
    return error = capFirst(TF(S_N_FAIL_UNREADABLE, T(S_N_SVC_WEATHER))), false;
  }
  // The days' own dates ("time":["2026-11-13",...]), so "Today" stays right after midnight.
  time_t now = time(nullptr);
  int at = body.indexOf("\"time\":[", daily), end = -1;
  if (at >= 0) at += 8, end = body.indexOf(']', at);
  for (int i = 0; i < r.days; i++) {
    r.dayCode[i] = (int)codes[i];
    long date = 0;
    int q = at >= 0 ? body.indexOf('"', at) : -1;
    if (q >= 0 && q < end) {
      int y, m, d;
      if (sscanf(body.c_str() + q + 1, "%4d-%2d-%2d", &y, &m, &d) == 3) date = y * 10000L + m * 100 + d;
      at = body.indexOf('"', q + 1);  // this one's closing quote
      if (at >= 0) at++;
    }
    r.dayDate[i] = date ? date : localDate(now + i * 86400L);
  }
  r.ok = true;
  r.at = now;
  w = r;
  if (!home) autoTimezone(body);  // the clock follows the place, not a look at home from away
  Serial.printf("weather: %.1f C, code %d, %d days\n", w.temp, w.code, w.days);
  return true;
}

// ---------------------------------------------------------------- bus stops

bool busNeedsKey(const char *code) {
  return busSource(code) == BUS_NEXTBUSES && !(cfg::str("bus.tapi_id").length() && cfg::str("bus.tapi_key").length());
}

// TfL's arrivals (no key), or NextBuses' departures through TransportAPI
// (the owner's key, in headers so it never shows in a logged address).
// Times come back as they are; the screen counts the minutes down itself.
// One https GET for the Bus app into `body`: the status (200: read whole).
static int busGet(const String &url, String &body, size_t max, bool tapi) {
  NetTls use;
  NetTlsClient tls;
  netTrust(tls, false);
  tls.setTimeout(15000);
  HTTPClient http;
  http.setTimeout(15000);
  http.setConnectTimeout(NET_CONNECT_MS);
  http.setUserAgent(String("sticky-os/") + updVersion());
  if (!http.begin(tls, url)) return HTTPC_ERROR_CONNECTION_REFUSED;
  if (tapi) {
    http.addHeader("X-App-Id", cfg::str("bus.tapi_id"));
    http.addHeader("X-App-Key", cfg::str("bus.tapi_key"));
  }
  // TransportAPI moved its bus/stop/<code>/live.json and timetable.json to
  // bus/stop_timetables/<code>.json with a 301 (November 2026): follow one
  // if it moves again, rather than show "answered 301".
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setRedirectLimit(3);
  int status = http.GET();
  if (status == 200 && !netReadBody(http, body, max)) status = NET_ERR_BAD_BODY;
  http.end();
  return status;
}

bool fetchBus(BusBoard &b, String &error) {
  error = "";
  if (!netUp()) return error = T(S_N_NO_WIFI), false;
  bool tfl = busSource(b.code) == BUS_TFL;
  if (!tfl && busNeedsKey(b.code)) return error = T(S_BUS_NEEDS_KEY), false;
  const char *who = tfl ? "TfL" : "TransportAPI";
  String url = tfl ? String("https://api.tfl.gov.uk/StopPoint/") + b.code + "/Arrivals"
                   : String("https://transportapi.com/v3/uk/bus/stop_timetables/") + b.code + ".json?group=false&live=true&limit=" + (BUS_MAX_DEPS + 4);
  String body;
  int status = busGet(url, body, 49152, !tfl);
  if (status != 200) {
    Serial.printf("bus: %s for %s failed, %d\n", who, b.code, status);
    if (status == 404 || (tfl && status == 400)) error = TF(S_BUS_UNKNOWN_STOP, who, b.code);
    else error = netFailText(who, status, "key");
    return false;
  }
  bool ok = tfl ? busParseTfl(body.c_str(), b) : busParseNextBuses(body.c_str(), busUkTime, b);  // keeps b.code
  if (!ok) {
    Serial.printf("bus: %s's reply for %s isn't departures (%u bytes)\n", who, b.code, (unsigned)body.length());
    return error = capFirst(TF(S_N_FAIL_UNREADABLE, who)), false;
  }
  b.at = time(nullptr);
  Serial.printf("bus: %s %s, %d departures\n", b.code, b.name, b.n);
  return true;
}

bool fetchBusLater(BusLater &out, const BusBoard &live, String &error) {
  error = "";
  if (!netUp()) return error = T(S_N_NO_WIFI), false;
  bool tfl = busSource(out.code) == BUS_TFL;
  if (!tfl && busNeedsKey(out.code)) return error = T(S_BUS_NEEDS_KEY), false;
  time_t now = time(nullptr);
  struct tm tm;
  localtime_r(&now, &tm);
  String body;
  if (tfl) {
    // The routes that call here, then each one's timetable from this stop.
    int status = busGet(String("https://api.tfl.gov.uk/StopPoint/") + out.code, body, 65536, false);
    char ids[BUS_LINES_MAX][12];
    int lines = status == 200 ? busTflLines(body.c_str(), ids, BUS_LINES_MAX) : 0;
    if (!lines) {
      Serial.printf("bus: TfL's routes for %s: %d\n", out.code, status);
      error = status == 200 ? capFirst(TF(S_N_FAIL_UNREADABLE, "TfL")) : netFailText("TfL", status);
      return false;
    }
    int read = 0;
    for (int i = 0; i < lines; i++) {
      body = "";
      uint32_t t = millis();
      status = busGet(String("https://api.tfl.gov.uk/Line/") + ids[i] + "/Timetable/" + out.code, body, 524288, false);
      if (status != 200) {  // 400: the route doesn't run from this stop (it only arrives, say)
        Serial.printf("bus: TfL's timetable of %s from %s: %d\n", ids[i], out.code, status);
        if (status != 400 && !error.length()) error = netFailText("TfL", status);
        continue;
      }
      const char *dest = "";
      for (int k = 0; k < live.n; k++)
        if (!strcasecmp(live.dep[k].line, ids[i])) dest = live.dep[k].dest;
      int before = out.n;
      bool ok = busAddTflTimetable(body.c_str(), tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_wday, dest, busUkTime, out);
      Serial.printf("bus: TfL's timetable of %s: %u bytes, %d departures, %lu ms\n", ids[i], (unsigned)body.length(), out.n - before,
                    (unsigned long)(millis() - t));
      if (ok) read++;
    }
    body = String();
    if (!read) {
      if (!error.length()) error = capFirst(TF(S_N_FAIL_UNREADABLE, "TfL"));
      return false;
    }
    error = "";
    out.complete = true;
    return true;
  }
  // NextBuses: a page of the timetable from out.until on; an empty one moves to tomorrow.
  for (int tries = 0; tries < 2; tries++) {
    time_t from = max(out.until, out.from);
    struct tm f;
    localtime_r(&from, &f);
    long day = (f.tm_year + 1900) * 10000L + (f.tm_mon + 1) * 100 + f.tm_mday;
    // The 30 soonest from `from` on, up to 24 hours ahead (the most it
    // gives); `from` in UTC, its + written %2B so it stays a +.
    struct tm u;
    gmtime_r(&from, &u);
    char q[128];  // room for any int, so GCC's format-truncation check is satisfied
    snprintf(q, sizeof q, "datetime=%04d-%02d-%02dT%02d:%02d:00%%2B00:00&to_offset=PT24:00:00", u.tm_year + 1900, u.tm_mon + 1, u.tm_mday,
             u.tm_hour, u.tm_min);
    body = "";
    int status = busGet(String("https://transportapi.com/v3/uk/bus/stop_timetables/") + out.code + ".json?group=false&limit=30&" + q, body, 65536, true);
    busRequestCounted();
    if (status != 200) {
      Serial.printf("bus: NextBuses' timetable for %s: %d\n", out.code, status);
      error = netFailText("TransportAPI", status, "key");
      return false;
    }
    int added = 0;
    if (!busAddNextBuses(body.c_str(), busUkTime, out, &added)) return error = capFirst(TF(S_N_FAIL_UNREADABLE, "TransportAPI")), false;
    Serial.printf("bus: NextBuses' timetable for %s from %s: %d new\n", out.code, q, added);
    if (added) {
      out.until = out.dep[out.n - 1].at + 60;
      return true;
    }
    if (day != localDate(now)) break;  // tomorrow has no more either
    f.tm_mday += 1, f.tm_hour = f.tm_min = f.tm_sec = 0, f.tm_isdst = -1;
    out.until = mktime(&f);  // tomorrow, from midnight
  }
  out.complete = true;
  return true;
}

// Up to `max` numbers of the array after `"key":[` at or after `from`; a
// null (a value the model doesn't give that far out) is NAN.
static int valuesAfter(const String &json, const char *key, int from, float *out, int max) {
  String k = String("\"") + key + "\":[";
  int at = json.indexOf(k, from);
  if (at < 0) return 0;
  at += k.length();
  int end = json.indexOf(']', at), n = 0;
  while (at < end && n < max) {
    while (at < end && json[at] == ' ') at++;
    out[n++] = json.startsWith("null", at) ? NAN : (float)atof(json.c_str() + at);
    at = json.indexOf(',', at);
    if (at < 0 || at > end) break;
    at++;
  }
  return n;
}

bool fetchHourly(long date, HourlyDay &out, String &error, bool home) {
  error = "";
  const char *lat = home ? homeLat : latitude, *lon = home ? homeLon : longitude;
  if (!netUp() || !lat[0] || !lon[0]) return error = T(S_N_NO_WIFI), false;
  NetTls use;
  NetTlsClient tls;
  tls.setCACert(LETSENCRYPT_CA);  // api.open-meteo.com, as fetchWeather
  tls.setHandshakeTimeout(NET_HANDSHAKE_S);
  tls.setTimeout(10000);
  HTTPClient http;
  http.setTimeout(10000);
  http.setConnectTimeout(NET_CONNECT_MS);
  char day[12];
  snprintf(day, sizeof day, "%04ld-%02ld-%02ld", date / 10000, date / 100 % 100, date % 100);
  String url = String("https://api.open-meteo.com/v1/forecast?latitude=") + lat + "&longitude=" + lon +
               "&hourly=temperature_2m,precipitation_probability,precipitation,weather_code,wind_speed_10m"
               "&timezone=auto&start_date=" + day + "&end_date=" + day;
  if (!http.begin(tls, url)) return error = T(S_N_WEATHER_BAD_ADDRESS), false;
  int status = http.GET();
  String body;
  bool read = status == 200 && netReadBody(http, body, 8192);
  http.end();
  if (status != 200 || !read) {
    Serial.printf("weather: hourly for %s failed, %d\n", day, status);
    error = netFailText(T(S_N_SVC_WEATHER), status == 200 ? NET_ERR_BAD_BODY : status);
    return false;
  }
  int hourly = body.indexOf("\"hourly\":{");
  float v[5][25];
  int n = hourly < 0 ? 0 : valuesAfter(body, "temperature_2m", hourly, v[0], 25);
  static const char *const KEYS[] = {"precipitation_probability", "precipitation", "weather_code", "wind_speed_10m"};
  for (int k = 0; k < 4 && n; k++)
    if (valuesAfter(body, KEYS[k], hourly, v[k + 1], 25) != n) n = 0;
  if (n < 20) {
    Serial.printf("weather: hourly reply for %s has %d hours\n", day, n);
    return error = capFirst(TF(S_N_FAIL_UNREADABLE, T(S_N_SVC_WEATHER))), false;
  }
  HourlyDay r = {};
  r.date = date;
  r.hours = n;
  for (int i = 0; i < n; i++) {
    r.temp10[i] = isnan(v[0][i]) ? INT16_MIN : (int16_t)lroundf(v[0][i] * 10);
    r.rainPct[i] = isnan(v[1][i]) ? -1 : (int8_t)constrain((int)lroundf(v[1][i]), 0, 100);
    r.rain10[i] = isnan(v[2][i]) ? 0 : (uint16_t)constrain((long)lroundf(v[2][i] * 10), 0L, 65535L);
    r.code[i] = isnan(v[3][i]) ? 3 : (uint8_t)constrain((int)v[3][i], 0, 99);
    r.wind10[i] = isnan(v[4][i]) ? 0 : (uint16_t)constrain((long)lroundf(v[4][i] * 10), 0L, 65535L);
  }
  r.at = time(nullptr);
  out = r;
  Serial.printf("weather: hourly for %s, %d hours\n", day, n);
  return true;
}

// ---------------------------------------------------------------- the brief's text

// An address's host, for the screen and the log: never its user or password.
static String urlHost(const String &url) {
  int at = url.indexOf("//");
  int from = at < 0 ? 0 : at + 2;
  int end = from;
  while (end < (int)url.length() && url[end] != '/' && url[end] != '?' && url[end] != '#') end++;
  String h = url.substring(from, end);
  int cred = h.lastIndexOf('@');
  return cred < 0 ? h : h.substring(cred + 1);
}

bool fetchBriefText(String &text, String &error) {
  text = "";
  String url = cfg::str("today.url");
  if (!url.length()) return true;
  if (!netUp()) return error = T(S_N_NO_WIFI), false;
  String host = urlHost(url);
  // A user and password in the address (https://user:password@host/...) go as a login (HTTPClient's Basic auth).
  int from = url.indexOf("//") + 2, slash = url.indexOf('/', from), at = url.indexOf('@', from);
  bool login = at >= 0 && (slash < 0 || at < slash);
  bool https = url.startsWith("https://");
  NetTlsClient tls;
  NetPlainClient plain;
  std::unique_ptr<NetTls> use;
  if (https) {
    netTrust(tls, true);  // your own CA (mqtt.ca) when it's set, else the public ones; and the 8 s handshake
    tls.setTimeout(10000);
    use.reset(new NetTls);
  }
  HTTPClient http;
  http.setReuse(false);
  http.setTimeout(10000);
  http.setConnectTimeout(NET_CONNECT_MS);
  http.setUserAgent(String("sticky-os/") + updVersion());
  if (!http.begin(https ? (WiFiClient &)tls : plain, url)) return error = T(S_N_BRIEF_NOT_ADDRESS), false;
  int code = http.GET();
  String body;
  bool read = code == 200 && netReadBody(http, body, 4096);
  http.end();
  if (code != 200 || !read) {
    Serial.printf("brief: %s answered %d\n", host.c_str(), code);
    error = netFailText(host.c_str(), code == 200 ? NET_ERR_BAD_BODY : code, login ? "login" : "token");
    return false;
  }
  // JSON with a "text" string (n8n answers in JSON unless told otherwise); anything else is the text itself.
  String trimmed = body;
  trimmed.trim();
  pj::Val doc, value;
  if (trimmed.startsWith("{") && pj::parse(trimmed.c_str(), trimmed.length(), doc)) {
    if (!pj::member(doc, "text", value)) return error = capFirst(TF(S_N_BRIEF_NO_TEXT, host.c_str())), false;
    if (value.type != pj::NUL && !pj::str(value, text)) return error = capFirst(TF(S_N_BRIEF_NO_TEXT, host.c_str())), false;
  } else {
    text = body;
  }
  Serial.printf("brief: %u bytes of text from %s\n", (unsigned)text.length(), host.c_str());
  return true;
}

// ---------------------------------------------------------------- MQTT

// One short connection to the broker in the settings: TLS (checked against
// mqtt.ca, or the public CAs) unless mqtt.tls is off.
// Every wait is bounded: the TCP connect 4 s, the TLS handshake 8 s, the
// broker's answer (CONNACK) 5 s. `why` says what failed, for the screen.
struct Broker {
  NetTlsClient tls;
  NetPlainClient plain;
  PubSubClient mqtt;
  String host;  // PubSubClient keeps the pointer
  String why;
  NetTls *use = nullptr;
  ~Broker() { delete use; }
  bool open(const String &clientId, uint16_t bufferSize = 256) {
    host = cfg::str("mqtt.host");
    String user = cfg::str("mqtt.user"), pass = cfg::str("mqtt.password");
    uint16_t port = cfg::num("mqtt.port");
    if (!host.length()) return why = T(S_N_BROKER_NONE), false;
    Client *c = &plain;
    if (cfg::flag("mqtt.tls")) {
      netTrust(tls, true);
      use = new NetTls;
      c = &tls;
    }
    mqtt.setClient(*c);
    mqtt.setServer(host.c_str(), port);
    if (!mqtt.setBufferSize(bufferSize)) return why = "no memory", false;
    mqtt.setSocketTimeout(5);  // the wait for the broker's answer; PubSubClient's default is 15 s
    uint32_t start = millis();
    bool tcp = c == &tls ? tls.connect(host.c_str(), port, 4000) : plain.connect(host.c_str(), port, 4000);
    if (!tcp) {
      char err[80] = "";
      int e = c == &tls ? tls.lastError(err, sizeof err) : 0;
      bool slow = millis() - start >= NET_HANDSHAKE_S * 1000UL - 500;
      Serial.printf("mqtt: no connection to the broker after %lu ms%s%s\n", (unsigned long)(millis() - start), err[0] ? ": " : "", err);
      if (c != &tls || !e) why = T(S_N_BROKER_UNREACHABLE);
      else if (slow) why = T(S_N_BROKER_SLOW);
      else why = T(S_N_BROKER_TLS);
      return false;
    }
    if (mqtt.connect(clientId.c_str(), user.length() ? user.c_str() : nullptr, user.length() ? pass.c_str() : nullptr)) return true;
    switch (mqtt.state()) {
      case MQTT_CONNECT_BAD_CREDENTIALS:
      case MQTT_CONNECT_UNAUTHORIZED: why = T(S_N_BROKER_LOGIN); break;
      case MQTT_CONNECT_UNAVAILABLE: why = T(S_N_BROKER_UNAVAILABLE); break;
      case MQTT_CONNECTION_TIMEOUT: why = T(S_N_BROKER_SLOW); break;
      default: why = TF(S_N_BROKER_REFUSED, mqtt.state()); break;
    }
    Serial.printf("mqtt: broker said no, state %d\n", mqtt.state());
    return false;
  }
};

// ---------------------------------------------------------------- messages for installed apps

bool appBrokerConfigured() { return cfg::str("mqtt.host").length() > 0; }

static AppMessage *appMsgOut;
static int appMsgMax, appMsgCount;
static uint32_t appMsgAt;
static size_t appMsgPrefix;

static void onAppMessage(char *topic, uint8_t *payload, unsigned int length) {
  if (!appMsgOut || strlen(topic) <= appMsgPrefix) return;
  const char *channel = topic + appMsgPrefix;
  size_t n = strlen(channel);
  if (!n || n >= sizeof appMsgOut->channel || !length || length >= sizeof appMsgOut->text) return;
  if (memchr(payload, 0, length)) return;  // text: an app gets it as a C string
  for (size_t i = 0; i < n; i++) {
    char c = channel[i];
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) return;
  }
  int k = 0;
  while (k < appMsgCount && strcmp(appMsgOut[k].channel, channel)) k++;
  if (k == appMsgMax) return;
  if (k == appMsgCount) appMsgCount++;
  strlcpy(appMsgOut[k].channel, channel, sizeof appMsgOut[k].channel);
  memcpy(appMsgOut[k].text, payload, length);
  appMsgOut[k].text[length] = 0, appMsgOut[k].len = length;
  appMsgAt = millis();
}

int fetchAppMessages(const char *appId, AppMessage *out, int max, String &error) {
  error = "";
  if (!netUp() || !appBrokerConfigured()) return error = T(S_N_NO_WIFI), -1;
  Broker b;
  b.mqtt.setCallback(onAppMessage);
  if (!b.open("sticky-" + deviceId() + "-app", 4096 + 160)) return error = b.why, -1;  // 4 KB of text and its topic
  String prefix = String("sticky/app/") + appId + "/";
  appMsgOut = out, appMsgMax = max, appMsgCount = 0, appMsgPrefix = prefix.length();
  appMsgAt = 0;
  bool ok = b.mqtt.subscribe((prefix + "+").c_str());
  // Retained messages arrive straight after the subscribe: 1.5 s for the first, and it ends 0.3 s after the last.
  for (uint32_t start = millis(); ok && millis() - start < 1500 && appMsgCount < max;) {
    if (!b.mqtt.loop()) ok = false;
    if (appMsgAt && millis() - appMsgAt > 300) break;
    delay(10);
  }
  appMsgOut = nullptr;
  b.mqtt.disconnect();
  if (!ok) return error = T(S_N_BROKER_NONE), -1;  // the connection went: not "no messages"
  return appMsgCount;
}

String netName() { return netUp() ? (netDemo ? String("HomeNet") : WiFi.SSID()) : String(); }
String netAddress() { return netUp() ? (netDemo ? String("192.0.2.42") : WiFi.localIP().toString()) : String(); }
int netSignal() { return netUp() ? WiFi.RSSI() : 0; }
String netMac() {
  if (netDemo) return "AA:BB:CC:00:11:22";
  uint8_t m[6];
  esp_read_mac(m, ESP_MAC_WIFI_STA);
  char s[18];
  snprintf(s, sizeof s, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
  return s;
}

String deviceId() {
  uint8_t m[6];
  esp_read_mac(m, ESP_MAC_WIFI_STA);  // works with WiFi off too (Bluetooth setup mode)
  char s[9];
  snprintf(s, sizeof s, "%02x%02x%02x%02x", m[2], m[3], m[4], m[5]);
  return s;
}

bool publishTelemetry(const Metric *metrics, int count, const String &info, String &why) {
  why = "";
  if (!netUp() || !telemetryConfigured()) return why = T(S_N_NO_WIFI), false;
  Broker b;
  String id = deviceId();
  if (!b.open(id + "-sticky-telemetry", 1536)) return why = b.why, false;  // the identity record is about 1 KB
  bool ok = true;
  for (int i = 0; i < count; i++)
    ok &= b.mqtt.publish(("sensor/" + id + "/" + metrics[i].name).c_str(), metrics[i].value.c_str(), true);
  if (info.length()) ok &= b.mqtt.publish(("device/" + id + "/info").c_str(), info.c_str(), true);
  b.mqtt.loop();
  b.mqtt.disconnect();
  if (!ok) why = T(S_N_BROKER_NO_NUMBERS);
  return ok;
}
