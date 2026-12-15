// WiFi, the clock, and the things fetched from the network. Every address,
// login and place comes from the settings (config.h); nothing here is
// compiled in.
#pragma once
#include <Arduino.h>
#include <WiFiClientSecure.h>
#include <vector>

#include "bus.h"

struct Weather {
  bool ok;
  float temp, wind;       // now: degrees C, km/h
  int humidity, code;     // now: percent, WMO weather code
  int days;               // forecast days filled in below, today first
  int dayCode[5];
  float dayMax[5], dayMin[5];
  long dayDate[5];        // the forecast's own dates, 20261113: matched to the calendar by date, not by place
  time_t at;              // when it was fetched
};

// One day's hourly forecast (Weather -> tap a day), fetched on demand and
// kept for the session. Kept in PSRAM by the app (about 230 bytes a day).
struct HourlyDay {
  long date;              // 20261114; 0: empty
  int hours;              // filled in below, from 00:00 local time (24; 23 or 25 on a clock change)
  int16_t temp10[25];     // tenths of a degree C
  int8_t rainPct[25];     // precipitation probability, percent; -1: not given
  uint16_t rain10[25];    // precipitation, tenths of a mm
  uint16_t wind10[25];    // tenths of km/h
  uint8_t code[25];       // WMO weather code
  time_t at;              // when it was fetched
  uint32_t place;         // whose hours: the screen's own tag, so another place's never show
};

// The forecast's entry for the local date of `day`; -1 when it has none
// (the forecast is older than that day, or doesn't reach it).
int weatherDayIndex(const Weather &w, time_t day);
long localDate(time_t t);  // 20261113

// Early in setup(), before the network task: loads what both tasks read
// (your CA, where the weather is for) so nothing is set up lazily twice.
void netBegin();

// Joins the first saved network that answers; false if none. The radio's
// lock is taken per network, so the setup protocol gets in between.
// inRange: set true when some saved network answered at all (it is in
// range, even if it refused), false when none was found.
bool netConnect(bool *inRange = nullptr);
// Faster join for silent timer wakes: tighter per-network and NTP waits,
// and stops early when `abortFn()` returns true (e.g. a button was pressed).
bool netConnectFast(uint32_t perNetMs = 6000, uint32_t ntpMs = 3000, bool (*abortFn)() = nullptr);
bool netUp();
int netBars();            // 0 (no link) to 4
int rssiBars(int rssi);   // the same for a signal strength in dBm
bool timeKnown();
void netApplyTimezone();  // device.timezone, for the clock and localtime()
String netTimezone();     // the POSIX TZ in use (device.timezone, or the weather's); network task only

// What each app needs set up (the settings), for its "set this up" screen.
bool weatherConfigured();   // weather.locate, or weather.lat and weather.lon
bool weatherFixed();        // weather.lat and weather.lon: that place is home
bool telemetryConfigured(); // telemetry.enabled and mqtt.host
bool busConfigured();       // bus.stops has a stop code in it

bool weatherLocate();          // finds the town from the internet address; false if it can't
bool weatherKnowsWhere();      // coordinates known: set, or found
const char *weatherPlace();    // the town the forecast is for ("" if none)
// Away from home (weather.away, a fixed place, on a network but the first
// saved one): the place is the town found from the internet address, and
// home is Weather's other place.
bool weatherAway();
const char *weatherHomePlace();  // home's name, from the settings
float weatherKmFromHome();       // away: how far the place is from home
uint32_t weatherPlaceGen();      // one more whenever the place changes
uint32_t weatherWhere();         // the place by its coordinates: the same after a restart or a wake, unlike the above
void weatherTestAway(bool on);   // testing (serial "away on|off"): as if on another network than home's, until a restart
bool weatherRelocateAsked();     // the network task: look the town up again (once)
// False, with a short plain reason for the screen in `error`, if they failed.
// `home`: home's forecast while away (Weather's sideways swipe), nothing else changes.
bool fetchWeather(Weather &w, String &error, bool home = false);
// What computers left on the broker for an installed app: the retained messages under
// sticky/app/<app id>/<channel>, the channel being the sender's name. How many (up to max), -1 if
// the broker couldn't be asked (`error` says why).
struct AppMessage {
  char channel[32];
  uint16_t len;
  char text[4097];
};
bool appBrokerConfigured();  // mqtt.host
int fetchAppMessages(const char *appId, AppMessage *out, int max, String &error);
bool fetchHourly(long date, HourlyDay &out, String &error, bool home = false);
// The brief's text from your address (today.url), on the network task or a
// silent wake: plain text, or JSON with a "text" string (n8n, a script).
// https:// is checked against your own CA when mqtt.ca is set, as InfluxDB
// is; http:// is for your own network. At most 4 KB. True, with "", when no
// address is set; false, and why in `error`, when it didn't come.
bool fetchBriefText(String &text, String &error);
// One bus stop's departures (bus.h): TfL for London's stops, NextBuses
// through TransportAPI for the rest, which needs bus.tapi_id and
// bus.tapi_key (busNeedsKey). b.code says which stop.
bool busNeedsKey(const char *code);  // a NextBuses stop, and no TransportAPI key set
bool fetchBus(BusBoard &b, String &error);  // b: filled in (half-filled when it fails)
// The Bus app's later pages, from the timetable, into `out` (out.code, out.from
// set): TfL's routes' timetables for today and tomorrow, all at once (`live`
// names where each goes); NextBuses one page from out.until on (a request of
// the day's 30). False, with a reason, when it failed.
bool fetchBusLater(BusLater &out, const BusBoard &live, String &error);
void busRequestCounted();  // busapp.ino: one more of the day's NextBuses requests  // date: 20261114, local to the forecast's place

// Every network wait is bounded: TLS handshakes 8 s, connects 5 s.
static const int NET_HANDSHAKE_S = 8;
static const int NET_CONNECT_MS = 5000;

// An HTTP status (or a negative HTTPClient error) in plain words for the
// screen, in the board's language: "Can't reach InfluxDB.", "InfluxDB
// rejected the token.", ... `who` is the service as it reads mid-sentence
// (T(S_N_SVC_WEATHER): "the weather service", or a name: "InfluxDB"); a
// sentence that starts with it gets its first letter up. `secret` is what it
// checks: "key", "token" or "login" (these three words, untranslated).
String netFailText(const char *who, int code, const char *secret = "key");
String capFirst(const String &s);  // the first letter in upper case: "the relay ..." -> "The relay ..."
static const int NET_ERR_BAD_BODY = -200;  // for netFailText: the reply came broken, or too long

// Reads an HTTP reply's body, `max` bytes at most (a reply that's longer
// is refused, not cut): false when it's too long or the read failed.
class HTTPClient;
bool netReadBody(HTTPClient &http, String &out, size_t max);

// TLS sessions open now, for telemetry: each costs 40-50 KB of internal
// RAM. Hold a NetTls while one is open.
struct NetTls {
  NetTls();
  ~NetTls();
};
int netTlsPeak();                 // the most open at once since the last call (then reset)
uint32_t netTlsLowestBlock();     // the smallest largest-free-internal-block seen as one opened (then reset)

// The clients every request and the broker use. They give the CPU away while
// they wait: HTTPClient reads a chunked reply's lines through
// Stream::timedRead, and PubSubClient waits for the broker's answer on
// available(), both asking again and again until data comes or the timeout
// passes. On core 0 a wait of more than 5 s (an AI writing a long answer)
// kept the idle task off the CPU, and the task watchdog restarted the board.
// These wait 1 ms after each empty answer.
// Declare one before the HTTPClient that uses it: end() can leave the
// HTTPClient holding the client (to reuse the connection), and its
// destructor stops it then; a client gone by that time takes another
// connection's buffers with it.
class NetPlainClient : public NetworkClient {
 public:
  using NetworkClient::read;
  int read() override;
  int available() override;
};
class NetTlsClient : public NetworkClientSecure {
 public:
  using NetworkClientSecure::read;
  int read() override;
  int available() override;
};

// TLS for a connection: `own` servers (the broker, the relay, InfluxDB) are
// checked against your own CA when mqtt.ca is set; everything else, and
// your own servers without it, against ESP-IDF's public CA bundle.
void netTrust(WiFiClientSecure &tls, bool own);

// For the Settings and About screens.
String netName();     // the network's name, "" when not connected
String netAddress();  // this board's IP address
int netSignal();      // dBm
String netMac();
extern bool netDemo;   // screenshots: show made-up network names, addresses and town
bool netReconnect();  // drops the link and joins again

// Settings -> WiFi, run on the network task. A scan: the networks in range,
// strongest first, one entry per name. A join: that network now, for
// `timeoutMs` at most; false and the reason in `why` if it didn't work (the
// board is then off WiFi until the next netConnect()).
struct NetSeen {
  String ssid;
  int rssi;
  bool secure;
};
bool netScan(std::vector<NetSeen> &out, String &why);
bool netSeesAny(const std::vector<String> &ssids);  // a scan: is one of these in range?
bool netJoin(const String &ssid, const String &pass, String &why, uint32_t timeoutMs = 15000);

// The radio, for the setup protocol's scan and test join (provcore.h): the
// network task keeps off WiFi while it's held.
bool netLockWifi(uint32_t waitMs = 30000);
void netUnlockWifi();

// Telemetry, per the device framework's MQTT contract: bare numbers
// retained on sensor/<id>/<metric>, and the identity record on device/<id>/info.
struct Metric { const char *name; String value; };
String deviceId();  // the last four bytes of the MAC address, in hex
bool publishTelemetry(const Metric *metrics, int count, const String &info, String &why);  // info "": not sent
