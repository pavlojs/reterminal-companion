# Using Sticky OS

The full guide to the board: setting it up, the home screen, every app and
game, and every setting. For installing, see the [README](../README.md).

## Setting up your board

Everything personal is a setting kept on the board (in its flash, NVS):
the WiFi networks, the OpenAI key, the MQTT broker, the time zone, where the
weather is for. Three ways to change them:

- **The setup app**, <https://stickyos.org/setup/>, in Chrome or
  Edge on a computer:
  - **over the USB cable:** plug the board in, open the page, choose USB.
    Opening the port restarts the board; the page waits for it.
  - **over Bluetooth** (also Chrome on Android): on the board,
    **Settings > Connect to the setup app**. The board restarts into
    Bluetooth setup mode and shows its name (`Sticky-` and four characters)
    and a 6-digit code; choose Bluetooth on the page, pick the board, type
    the code. Saving restarts the board normally; so does OK or *Leave setup
    mode*, and 10 minutes without a request. (Bluetooth needs RAM that WiFi
    and TLS hold, so it only runs in this mode.)

  The page has three groups. **Board**: WiFi, the board's name, language and
  time, background refresh. **Apps**: every app on the home screen, built-in
  and installed, with a switch to show or hide each and ⚙ for its own
  settings (Weather's town, Calendar's links, the OpenAI key under Notes, the
  photos to send under Photos, see [Photos](#photos)); *Get more apps*,
  the optional apps (see [Optional apps](#optional-apps)); and *Files*, the
  microSD card's files (see [Files on the card](#files-on-the-card)). **Advanced**:
  MQTT broker, telemetry, software updates, factory reset. The board's own
  Settings has the same three groups.

  Passwords and keys can be written, never read back. Saving writes all the
  changes at once and restarts the board; settings that fail to get it
  online in three starts are rolled back to the last ones that did, and the
  board says so on its screen until you tap it. A start only counts when
  one of the new or the old settings' networks is in range, so taking the
  board somewhere none of them reach doesn't throw your new settings away.
  A CA certificate (`mqtt.ca`) is checked when it's saved: one that doesn't
  decode is refused.
- **On the board, Settings > WiFi:** the saved networks in the order they're
  tried, the one in use marked. Tap one to *Connect now* or *Forget* it (tap
  Forget twice). *Add network* scans: networks show with their signal and a
  lock when they need a password; tap one, type the password on the
  on-screen keyboard (*Show* reveals it; `?123` and `=\<` have every symbol),
  and the board tries it. Once it's connected it's saved, in the same list
  the setup app edits; if it isn't, the board says why (wrong password, not
  in range) and goes back to its saved networks.
- **The first start** with no WiFi saved shows a welcome screen with the
  setup app's address and a QR code of it, *Set up WiFi* (Settings > WiFi)
  and *Start*, which goes home: the apps work without WiFi too (Clock and
  Weather say where to set WiFi up while none is saved).

An app whose service isn't set up (Weather without a town, Calendar,
AI spend) says what it needs and shows the setup app's address and its QR
code.

## When a service doesn't answer

Nothing the board fetches is required: without WiFi, your broker, your relay
or OpenAI it keeps working and says what's wrong, in plain words, where you
look for the data:

- **Weather and AI spend** keep the last numbers and show when they were
  fetched; once they're older than twice their interval (an hour for both)
  the time reads *Not updated since 14:32*, with the reason (*Can't reach
  the weather service.*, *AI key rejected: it's expired or wrong.*). The forecast's days follow their dates, so after midnight
  yesterday drops off instead of being called *Today*.
- **Calendar** keeps the events it had from each calendar, with *Not
  updated: Work: Calendar link rejected (404) - check the address.* (or
  *Couldn't reach calendar.google.com.*, *...didn't answer in time.*,
  *Calendar feed too big*, *That link isn't a calendar*, *InfluxDB rejected
  the token.*) at the foot. One calendar failing doesn't hide the others.
- **Notes:** while a voice or typed note is with the AI a large card over
  the list says *Thinking...* (a speech bubble with three dots) and *tap to
  cancel*, and the board stays usable (buttons, other apps, the timer, the
  setup app). A tap anywhere in Notes or OK cancels; the card goes when the
  answer is in. When
  it fails the strip says why: *AI key rejected*, *The AI account is out of
  credit*, *The relay is down*, *Can't reach the relay*; without the AI a
  note is still kept, sorted by how it starts.
- **Telemetry:** Settings > About shows when it was last sent, or why not.

Every wait is bounded (connect 5 s, TLS handshake 8 s, an answer 10 to 25 s).
A service that keeps failing is tried again after 1, 2, 4... up to 30
minutes (OK in its app tries at once); WiFi that isn't there after 30 s,
then 1, 2, 4 and every 5 minutes.

## The settings

| Setting | What | Default |
|---|---|---|
| `device.language` | The board's language: `en`, `es`, `pt`, `fr`, `de`, `it`, `ru`, `tr`, `pl` or `ro` (see [Languages](#languages)). Also Settings → Language on the board | `en` |
| `wifi.networks` | Up to 8 networks, tried in order. Secret: only the names are ever listed | none |
| `device.name` | A name for the board (Bluetooth shows it starting with "Sticky") | `Sticky-<id>` |
| `device.timezone` | A POSIX TZ string; the app picks it from a city. Not set: the clock follows the weather's place (the UTC offset open-meteo gives for it, so summer time changes within the hour), and UTC until the first forecast | the weather's |
| `weather.locate` | Find the town from the board's internet address (ip-api.com, once per start and per network). Only for a board without both coordinates | on |
| `weather.place`, `weather.lat`, `weather.lon` | The town shown, and where the forecast is for. With both coordinates set it's home, and the lookup above is left alone; with only a name, the lookup's town replaces it once it answers | none |
| `weather.away` | With home's coordinates set: on any network but the first in the WiFi list (a phone's hotspot), the town found from the internet address (ip-api.com, once for each network) is the place, on the clock, the home screen and in Weather, with how far it is from home; Weather's sideways swipe shows home. On the first network nothing is looked up. On mobile data the town is the operator's, which can be far off. The setup app says the same under the switch | off |
| `openai.api_key` | Secret. Voice notes, dictation and sorting notes with AI. Without it, typed notes are sorted by how they start | none |
| `openai.base_url` | Where the AI's requests go when there is no relay: a service that takes OpenAI's paths, such as `https://openrouter.ai/api`. The key is then that service's, and the models are its names (`openai/whisper-large-v3-turbo`). https only | none: `api.openai.com` |
| `openai.read_key` | Secret. An OpenRouter management key that can only read, for AI spend's whole-account numbers: Access level *Custom*, *API keys* Read Only, and *Billing* Read Only for the balance. Never one that can write: the board keeps its settings unencrypted, so whoever has the board can read them out over USB, and a key that can write could create keys and spend the credit. The setup app shows this under the field | none |
| `openai.relay_host`, `openai.relay_port` | A relay on your own network that passes OpenAI requests on (see [A relay](#a-relay)); empty: straight to `api.openai.com` | none, 8460 |
| `voice.stt_local` | Ask the relay to use its own speech-to-text engine. Only builds that know your relay's header send the request (see [A relay](#a-relay)); release builds leave it to the relay | off |
| `notes.stt_model` | The speech-to-text model | `gpt-4o-mini-transcribe` |
| `notes.ai_model` | The model that turns words into tasks and notes, and writes recipes | `gpt-5-mini` |
| `mqtt.host`, `mqtt.port`, `mqtt.tls` | Your MQTT broker (System Monitor, telemetry) | none, 8883, on |
| `mqtt.ca` | Your own CA certificate (PEM), for your broker, relay and InfluxDB; empty: the public CAs | none |
| `mqtt.user`, `mqtt.password` | The broker login (the password is secret) | none |
| `bus.stops` | The Bus UK app's stops, one or two: ATCO codes (`490008660N`, `2500717`) or their bustimes.org addresses (`https://bustimes.org/stops/2500717`), with spaces, commas or new lines between them | none |
| `bus.tapi_id`, `bus.tapi_key` | Your TransportAPI app ID and key (developer.transportapi.com), for stops outside London: NextBuses' times. The key is secret. Free for 30 requests a day | none |
| `qr.wifi_ssid`, `qr.wifi_pass`, `qr.wifi_auth`, `qr.wifi_hidden` | Guest WiFi QR card: network name, password (secret: never sent back or shown in plain text on screen), security (`WPA`, `WEP` or `nopass`) and whether the SSID is hidden | none, none, `WPA`, off |
| `qr.cards` | Up to 6 custom QR cards, one a line (`label \| text or URL`, or just the text or URL; up to 200 bytes each) | none |
| `calendar.ics` | Up to 3 calendar links (a calendar's secret iCal address, `https://` or `webcal://`), one a line, each with an optional label first (`Work https://...`). Secret: the setup app only ever sees the labels. Read every 30 minutes (see [Calendar links](#calendar-links)) | none |
| `influx.url`, `influx.org`, `influx.bucket`, `influx.token` | An InfluxDB bucket the Calendar also reads, merged with the links (the token is secret; read-only is enough) | none, none, `sensors`, none |
| `telemetry.enabled` | Send readings (memory, battery, climate...) to your broker, `sensor/<id>/...` | off |
| `update.auto` | Install a new release by itself (see [Updates](../README.md#updates)). Releases aren't signed yet, so it starts off | off |
| `update.url` | The release feed, for a fork: a `releases/latest` JSON like GitHub's. Empty: GitHub. Must be https (plain `http://` only in a test build, see [development](development.md)) | none |
| `quotes.online` | Quote of the Day from ZenQuotes (zenquotes.io); off: only the board's own list, and the board never asks ZenQuotes. Also a switch in Settings | on |
| `games.ai` | Quiz and Adventure ask the AI (`notes.ai_model`, with the OpenAI key) for a quiz on any theme and each scene of a story; off: only their built-in questions and story, and nothing is sent. Also a switch in Settings (*AI in games*) | on |
| `today.auto`, `today.hour` | Today comes up by itself once a day at `today.hour` (`0` to `23`, local time), from any screen: asleep, the board wakes for it (on battery, not under `refresh.min_battery`); awake, once nobody has touched it for 10 minutes and nothing is going on. Hidden from the home screen, it never does. See [Today](#today). Also Settings → Today | on, `7` |
| `today.ai` | A sentence from the AI at the top of Today: each time Today is made, the board sends the AI (`notes.ai_model`, with the OpenAI key) the town and today's weather, the times, titles and places of today's events, and the open tasks. Off: Today sends nothing to the AI. Also Settings → Today | off |
| `today.url` | Secret. An address whose text Today shows: plain text, or JSON with a `text` string, up to 4 KB (see [Today](#today)). `https://` is checked against `mqtt.ca` when that's set, else the public CAs; `http://` only on your own network | none |
| `refresh.interval` | Silent timer-wake refresh while asleep: `off`, `30m`, `1h`, `2h`, `3h`, `6h` or `daily` (once a day at `refresh.start_hour`). Also in Settings → Background refresh on the board | `off` |
| `refresh.start_hour`, `refresh.end_hour` | Active window for background refresh (`0` to `23`, local time). Quiet hours outside `[start_hour, end_hour)` are skipped; equal values mean 24/7 with no quiet hours, and `start_hour > end_hour` wraps overnight. In `daily` mode, `start_hour` is the wake hour | `7`, `22` |
| `refresh.target` | What a silent wake fetches: `weather` (Home and Weather screens, fast ~5 s wake) or `weather_calendar` (also updates iCal events on Home and Calendar) | `weather` |
| `refresh.min_battery` | Minimum battery percentage (`5` to `50`) for timer wakes on battery; ignored on USB power | `15` |
| `buttons.hold_ok` | What holding OK does: one action, `menu` (the OK menu), `off`, `sleep`, `voice`, `refresh`, `clean`, `home`, `quick` (quick settings), `lock`, or `app:<id>` (a built-in app's id, such as `app:weather`, or an installed app's package id). In Notes and the Recipes list holding OK always records. Never set, a board with `openai.api_key` records (`voice`). Also in Settings → Buttons | `menu` |
| `buttons.menu` | The OK menu's tiles: up to 4 actions, comma-separated, none twice, not `menu`. `off` goes first when it's missing; `voice` is `clean` on a board that can't record. Also in Settings → Buttons | `off,sleep,voice,home` |
| `buttons.hold_updown` | What holding UP and DOWN for 2 seconds does: one action, as `buttons.hold_ok`. Also in Settings → Buttons | `sleep` |
| `buttons.off_screen` | What Turn off leaves on the screen: `logo` (the logo, or `poweroff.jpg` from the card) or `screen` (the screen as it was) | `logo` |

An action that can't run on the board (an app that isn't on Home, `voice`
without an OpenAI key, `lock` without the screen lock) gives the key's
default; the board's log says so.

The board's own preferences (rotation, sound, temperature unit, sleep,
the screen lock, hidden apps and games) stay in the board's Settings. *Erase settings* in the setup app
(factory reset) erases them too, with the Bluetooth bonds; the notes,
tasks and photos stay.

### Screen lock

For a board left showing something on a desk or a wall, such as System
Monitor, a calendar or a photo. Settings → Screen lock, off by default.
Turning it on asks for a PIN of four digits, twice.

![The PIN pad on a locked board: Enter the PIN, four dots, and keys 0 to 9](lock/pin-pad.png)

- **Locked, the screen goes on as before.** The clock ticks and the network
  fills things in. Touches and buttons do nothing but bring up the PIN pad;
  the right PIN unlocks, and the pad goes away by itself after 20 seconds.
  A padlock in the status bar says the board is locked.
- **It locks by itself** after 5, 15 (the default), 30 or 60 minutes without
  a touch or a button, and it starts locked after every restart and every
  wake from sleep.
- **Lock now** is a tile in the quick settings (swipe down from the top),
  there while the lock is on. It goes back to what was on screen, locked.
- **Wrong PINs:** four tries are free. After that each wrong one makes the
  pad wait: 1, 2, 4, 8, then 15 minutes.
- **Turning it off or changing the PIN** asks for the PIN first.
- **A forgotten PIN** needs *Erase settings* (factory reset) in the setup
  app, over the cable.

The lock keeps fingers off; it doesn't keep a thief out. Anyone with a USB
cable and a computer can erase the board's settings or put other firmware on
it, and the PIN pad doesn't stop the setup app over the cable.

## Languages

English, Español, Português, Français, Deutsch, Italiano, Русский, Türkçe,
Polski, Română, Українська. Choose one in the setup app (the first step on its
overview, *Language*, before WiFi) or on the board: **Settings → Language**,
a list of the eleven by their own names; the choice takes effect at once (no
restart) and is the same setting the setup app edits (`device.language`).

What changes:

- every word on the screens, in every app, the status bar, quick settings,
  Settings and About, the Listening and Thinking cards, the games' screens,
  the welcome and update screens, and the plain-words errors;
- dates: day and month names in that language and in its order ("Vineri,
  13 noiembrie 2026", "13. November 2026"), the Calendar's week-strip
  initials, the weather's days; times stay 24-hour; temperatures and the
  battery voltage get a decimal comma where the language uses one;
- the keyboard: see below;
- the AI: Notes, Recipes, Quiz and Adventure ask the model to answer in the
  board's language (the words that steer the board, `TASK:` and the JSON
  keys, stay English), and speech to text is told which language to expect.

Text that comes from elsewhere shows with its own letters: calendar
events, notes, recipes, quotes and AI answers in any Latin or Cyrillic
language. Characters the fonts don't have (Chinese, Arabic, emoji) become
an ASCII look-alike or are left out; Ukrainian ґ shows as г.

Still English in this version: the setup app's own pages, the built-in quiz
questions and adventure story, the offline quotes and the Recipes example.

## Calendar links

`calendar.ics` holds up to three calendars' secret iCal addresses (the
setup app's **Calendar** section explains where Google Calendar, iCloud and
Outlook show them). The board reads each one itself, every 30 minutes and
when you press OK in the Calendar, over https checked against the public
CAs, straight from the calendar service: nothing goes through anyone else.

- It reads the feed as it arrives and keeps only what falls in the window
  (yesterday to 30 days ahead), so a calendar with years of history (a
  Google feed can be several MB) is fine; a feed over 8 MB, or one that
  takes more than 2 minutes to arrive, is refused.
- Repeating events are worked out on the board: daily, weekly, monthly and
  yearly, every few days or weeks, a number of times or until a date, on
  given weekdays ("the 2nd Tuesday", "the last Friday", "the last
  weekday"), given days of the month or months, with dates left out and
  single instances moved or cancelled. Times follow the calendar's own
  time zone (the feed's VTIMEZONE, or the zone's name), so a 9:00 meeting
  stays at 9:00 across a change to or from summer time. Events with
  *Cancelled* status don't show.
- Not read: repeats by week number or day of the year, or by the hour
  (these show their first time only), and "this and all future" changes.
- When the server says the feed hasn't changed (ETag, Last-Modified), the
  board keeps what it has. A calendar that fails keeps its last events and
  is tried again after 1, 2, 4... up to 30 minutes.
- With InfluxDB set up too, both are merged; the same event in two
  calendars shows once. At most 200 events, the soonest first. Tap an
  event to see which calendar it's from (its label).

## A relay

`openai.relay_host` points the AI's requests (voice notes, dictation,
recipes, the games) at an HTTPS server on your own network instead of
`api.openai.com`. It must take the same paths and answer as OpenAI does:
`/v1/audio/transcriptions` (speech to text) and `/v1/responses` (the
model). The board sends the request as it would to OpenAI, with the OpenAI
key in the `Authorization` header, and checks the relay's certificate
against your own CA (`mqtt.ca`) when one is set, else the public CAs. A relay
can log, cache, or send speech to a speech-to-text engine of its own.

`voice.stt_local` asks the relay to use its own speech-to-text engine. How
it asks is the relay's business: a build made with `RELAY_STT_HEADER`,
`RELAY_STT_LOCAL` and `RELAY_STT_CLOUD` defined in the git-ignored
`private_seed.h` sends that header on every request through the relay, with
one value or the other. Release builds send no such header, and the relay
decides.

## Home screen

Turned on (or restarted), the board shows Companion's mark and name, *based
on Sticky OS* and *Starting...* for a couple of seconds, then the home
screen; waking from sleep goes straight back to where it was. The home
screen is much like a simplified Android phone's:

- **A widget** at the top: the time and date, the weather outside, and the
  next calendar event. Tap the time for Clock, the weather for Weather, the
  event for Calendar.
- **An icon for every app** below it, in a grid (four across in landscape,
  three in portrait). Some icons are live: the clock's hands show the time,
  the calendar shows today's date, the weather icon shows the sky now, and the
  AI spend gauge points at how much of the key's limit is spent. A black badge shows open tasks on
  Notes and minutes left on Timer. Today is the sun coming up, Quote a speech bubble, Recipes a
  chef's hat, Games a folder showing four of its games small. Tapped, Games
  opens its own grid of games (see Games below).
- **More apps than fit** (landscape shows two rows): swipe up for the next
  rows, down to go back. A scroll bar on the right and an arrow at the bottom
  show there is more.
- **Buttons:** UP / DOWN move a ring from icon to icon (scrolling as needed),
  OK opens the ringed app.
- **Which apps show** is chosen in Settings > Home screen apps, or in the
  setup app's *Apps* (the same switches). Settings itself always shows.

**Quick settings:** swipe down from the status bar, on any screen. Tiles:
rotation (turns with the board, or locked the way it is now), sound, WiFi
(tap to connect again), clean screen (a full refresh to clear ghosting), power
(the OK menu below), and all settings. A filled tile is on. Swipe up or press OK to close.

**Going home** from an app: tap the status bar (a house shows at its left),
swipe up from the bottom edge, or press UP and DOWN together briefly. In
full screen (Photos and Quote, see below) there is no status bar to tap;
the swipe up from the bottom edge and UP + DOWN still go home.

## Optional apps

Some apps aren't built into Sticky OS: you add them when you want them. In
the setup app, **Apps > Get more apps** lists them, the ones for your
country first; **Install** sends one to the board and it gets its own icon
on the home screen, before Settings. ClujBus was the first.

- **Signed:** every optional app is reviewed and tested on a board by the
  Sticky OS team, then signed. The board checks the signature itself before
  it installs an app and each time it opens one: an unsigned or changed app
  won't install or run.
- **Where they're kept:** on the board's own memory (up to 4 MB of apps,
  always leaving 1 MB free for notes and photos). When that's full, the next
  one goes on the microSD card. *Apps*, ⋯ next to an installed app, moves it
  between the two. With the card out, its apps stay on the home screen with a
  small crossed card on their icon, and say to put the card back in.
- **Updates:** the setup app shows *Update* when a new version is out.
  Nothing installs or updates by itself.
- **Removing:** *Apps*, ⋯, *Remove* (click it twice). Its saved settings go
  too. Built-in apps can't be removed, only hidden.
- **An app that crashes or freezes the board** is stopped on the next start,
  and says so. Settings > Home screen apps, *Let stopped apps open again*,
  gives it another chance.
- Settings > Home screen apps lists the installed apps under *Installed
  apps*: what they take of the board's room, whether a card is in, and where
  each is kept.

## The apps

A status bar tops every screen: the time and the app's name on the left;
microSD card, Bluetooth, WiFi strength, USB power and battery on the right.
Bluetooth is on only in setup mode; otherwise its icon shows crossed out. A running
timer adds an hourglass and its minutes left when there is room.

| App | What it shows | Where the data comes from |
|---|---|---|
| Clock | Large time and the date, then a small dashboard: the weather now, the local sensor's temperature and humidity, and how many tasks are open (each only when there is something to show) | Internet time; the forecast (Open-Meteo); the board's SHT40; Notes |
| Today | The day on one screen: the date; the AI's sentence (with `today.ai`); the day's weather (high and low, the sky, the hours of rain or snow from now on, and now); today's events that haven't ended; the open tasks; the text from `today.url`. *Open-Meteo.com* in small type under the weather credits the forecast. Landscape puts the weather and the text on the left, the events and the tasks on the right; portrait is one column. It comes up by itself at its hour, and OK makes it again (see [Today](#today)) | Open-Meteo (the day and its hours), the calendar links, Notes; the AI (`notes.ai_model`) with `today.ai`; `today.url`. The sentence and the text are kept in the board's flash (`/brief.txt`) for the day |
| Weather | Now, and five days. Tap a day (or now, for today) for its hours, under the day's *High* and *Low* (beside the day in landscape, on a line of their own in portrait): in landscape a chart, the temperature as a line with its value every three hours, the chance of rain as bars under it (filled when rain is expected), the sky, the hour and the wind beneath; in portrait a row for each hour (sky, temperature, chance and amount of rain, wind), a page at a time. Swipe sideways (or the arrows) for the next or previous day; Back, OK, or a swipe down returns. Away from home (`weather.away`), the town's name has its distance from home under it (*15 km from home, by the internet address*) and two dots beside it: a sideways swipe on the forecast shows home and back, OK on home fetches it again, and Weather opens on the town. The board's own reading (*Local sensor:*) is under the humidity in portrait and in the right-hand column in landscape. *Open-Meteo.com* in small type credits the forecast, as its licence asks | api.open-meteo.com for the town found from the internet address, or the one in the settings (the coordinates are sent with each request). A day's hours are fetched when you open them and kept until the board restarts (fetched again after 3 hours) |
| Calendar | Read only, made to be read from across the room. A black card on top: the event on now (until when, time left, what's next today), or what's next ("Free until 14:00", "in 25 min"; "Nothing else today" and tomorrow's first event in the evening). Under it the week, Monday first, today in a black circle and a dot under days with events still to come. Then the agenda: a heading for each day with that day's forecast high / low (five days), a row for each event (start time and title; a bar marks one that's on now), and "Nothing else today" at the end of today. Events are added on the phone | Your calendars' secret iCal links (`calendar.ics`, up to three: Google, iCloud, Outlook...; see [Calendar links](#calendar-links)), and measurement `calendar` in your InfluxDB bucket if you set one up (see `influx.h` for what writes it); the forecast from Weather |
| Notes | Tasks with tick boxes, notes, and the AI's last line | Kept in the board's flash; changed by voice or by typing on the on-screen keyboard |
| Timer | A countdown in large digits: 1, 3, 5, 10, 25 minutes or an hour; +1 and +5 minutes and Stop while it runs | The board. It rings even with button sounds off, and opens itself when the time is up. The board doesn't sleep while it runs: UP + DOWN held, or Sleep or Turn off in the OK menu, bring up the Timer, with *Stop the timer to sleep* |
| Photos | Two albums, one after the other: the board's own photos, then the microSD card's JPEGs, in four greys, a new one every 10 minutes. The status bar says which album and where in it ("Board photos 2 / 5"). With none, it says how to add some. Double-tap the photo for full screen: the photo edge to edge, no status bar; double-tap again to bring it back | Photos sent from the setup app, kept in the board's flash (up to 100); the card's `photos` folder (baseline JPEG; progressive ones are refused) |
| Quote | Quote of the Day in large serif italic, the author under it; a long quote wraps and gets smaller type. It changes at local midnight. *New quote* (or OK) shows another. Double-tap the quote for full screen: only the words, larger (up to 40 pt, still smaller for a long one), and the author, with ZenQuotes' credit in small type at the foot when it's theirs; double-tap again to bring back the heading and the button | Today's quote from ZenQuotes (`zenquotes.io/api/today`, free, no key), fetched once a day and kept in the board's flash (`/quote.txt`), so it shows offline too; *New quote* asks `/api/random`. Its quotes show ZenQuotes' attribution, as its free API asks. Without WiFi, with `quotes.online` off, or when ZenQuotes asks for a pause (it allows 5 requests in 30 s; the board waits 7 s between them), a quote comes from the board's own list of 54 public-domain quotes, and a quiet line under it says so |
| Recipes | Say what you'd like to cook ("a quick vegetarian pasta for two") or type it, and the AI writes a recipe: the title, the time and how many it serves, the ingredients with tick boxes (tap one while you cook; the ticks last until another recipe is opened), the numbered steps, tips. A page at a time: large type (18 pt) with the board sideways, 12 pt held upright. Saved recipes are a list, newest first; *Delete* (tap twice) | Speech to text as for Notes (OpenAI or your relay), then the model in `notes.ai_model` answers as strict JSON (OpenAI structured outputs). The board reads it defensively (code fences and words around it, trailing commas, numbers as text, ingredients as plain strings, all capped, and anything the fonts lack folded to a look-alike) and keeps up to 30 in its flash (`/recipes/`; the 31st replaces the oldest). Failures say why: *AI key rejected: it's expired or wrong*, *The AI's recipe came back garbled. Try again.* |
| Books | An e-reader for the books on the microSD card: a library, then each book's cover and pages in a serif typeface, full screen, a page at a time (see [Books](#books)) | The card's `books` folder (EPUB, MOBI and AZW3 without DRM, FB2, PDF, plain text, Markdown, HTML); the board keeps where you are in each, and your bookmarks, on the card |
| Bus UK | The next buses at your stop, for Great Britain. A black card on top: the next bus's route, how many minutes until it comes (*Due* under a minute) and where it goes, the time it's due and the two after it. Beside it (under it, held upright) the stop's name and which way its buses go, then the rest of the departures: route, destination, minutes and clock time. Bold minutes are live; plain ones are the timetable's. The minutes count down by themselves. Swipe up for later buses from the timetable: the rest of today, then tomorrow, a page at a time with the day as a heading ("Later today", "Tomorrow, Wednesday 25 November"); swipe down for earlier, OK for now again. With two stops, tap the screen for the other one; with one, a tap or OK fetches now. The app starts hidden on the home screen and shows itself the first time the board starts with a stop set | London's stops (ATCO codes starting `490`): TfL's live arrivals (`api.tfl.gov.uk`, free, no key), every minute while the app is on screen. Other stops: NextBuses through TransportAPI (`transportapi.com`, your own free key: 30 requests a day), every 10 minutes while the app is on screen and by itself at most 24 times a day, so OK still works after that. Nothing is fetched while the app isn't on screen. The later pages: TfL's timetable of each route from the stop (`Line/<route>/Timetable/<stop>`), read once a day when you first swipe up; NextBuses' timetable (`stop_timetables`, the next 30 within 24 hours), a page at a time as you swipe (each one of the day's 30 requests) |
| QR codes | A Guest WiFi QR code and up to six website, link or text QR cards, drawn sharply with integer module scaling and a wide quiet zone for reliable scanning on e-paper. The WiFi card shows the network name and never displays the password on screen. With multiple cards, swipe, press UP / DOWN or OK, or tap *Prev* / *Next* to switch (`1 / N`). Double-tap the code for full screen (no status bar, no buttons, ideal for leaving frozen in deep sleep). Hidden on the home screen until Guest WiFi or a card is set | The board's settings (`qr.wifi_*`, `qr.cards`), generated on the board; works completely offline |
| ClujBus | An optional app: it is on the home screen once you install it from the setup app, under *Apps* → *Get more apps* (if the board had the built-in ClujBus of earlier versions, its favorites come with it). Cluj-Napoca's public transport, from the timetables in the app (CTP Cluj): nothing else to set up. The home screen of the app is the table of your favorite neighborhood: the time in Cluj and *next 20 minutes*, a control *All / Outbound / Return* (*Toate / Tur / Retur*) and a star that keeps only your favorite lines, then one row for each departure in the next 20 minutes from both ends of every line that serves the neighborhood: the time, the line's number in a box, and *from* → *to* (two rows when the two names don't fit one; favorite lines in bold). More than fits: *Back* and *Next*, or swipe up and down. When nothing leaves in 20 minutes it says so and when the next one does. Two big buttons: *Lines* (every line, urban then metropolitan, in number order; a star makes a line a favorite, and each list has a search field that opens the keyboard (case and accents don't matter), and tapping one opens its page with a table for each end) and *Neighborhoods* (a list from A to Z; tap a name for its table, tap the star to make it your favorite: only one at a time). With no favorite yet, the home screen says to star a neighborhood. The clock must be set (WiFi); until it is, it says it is waiting for the time. Day types follow the weekday in Cluj (Monday to Friday, Saturday, Sunday); public holidays are not known. The favorites and the *All / Outbound / Return* choice are kept. For live arrivals (each vehicle's GPS) and a map, the app's companion site is [clujbus.live](https://clujbus.live/en/) | The timetables in the app (CTP Cluj, ctpcj.ro, read in December 2026; a new version of the app brings new ones) and the board's clock |
| Games | A folder of thirteen games (see Games below): 2048, Memory, Maths Quest, Daily (Daily maths, a Sudoku and a Nonogram of the day), Quiz, Adventure, X and O, Tutor, Solitaire, Mines, Four in a Row, Chess, Bimaru | The board; Quiz and Adventure also the model in `notes.ai_model` when there's a key, WiFi and `games.ai` is on. Progress in the board's flash (`/games.txt`, `/games-practice.txt`, today's sudoku and nonogram in `/daily.txt`) |
| System Monitor | An optional app: your computers' CPU, memory, disk and battery, a screen a computer, with each row's last hour, day, week and 30 days | A small program on each computer, `sticky-monitor` ([apps/sysmon](../apps/sysmon/README.md)), sends them: through your MQTT broker, or over the USB cable |
| Calculator | An optional app: install it from the setup app, under *Apps* → *Get more apps*. A display on top: the sum as you type it on a line of its own (`12 + 3 × 4`), and under it, in large seven-segment digits, the number you're typing; just after an operator, what can be worked out already (`12 + 3 ×` shows 3, `12 × 3 +` shows 36), as on a phone, × and ÷ before + and −. **=** (or OK) gives the result, with the sum above it; **=** again repeats the last step (2 × 3 = = gives 18). After a result a digit starts a new sum, an operator goes on from it. **%** after + or − is that percent of what comes before (50 + 10 % = 55), after × or ÷ a hundredth (50 × 10 % = 5). **±** changes the sign, the back key takes off the last digit (or the operator), **C** clears everything. Numbers up to 12 digits; results to 12 digits, then as 1.23456789E15; dividing by 0, or a result of 1E100 or more, shows *Error* until a digit or C. The decimal comma in every language but English. A long number gets smaller digits to fit. Portrait: 4 keys across; landscape: 5 across, 4 down. What's on the display is still there when you come back to it | The board; nothing goes on the network. The display is kept with the app's saved settings when you leave it |
| AI spend | What the AI key has spent on OpenRouter today and this month, and its limit as a bar: spent, left, and when it starts again (*Limit reached* once it's spent). With `openai.read_key`, today and this month are the whole account's (every key added up), with its balance when the key may read Billing. Days and months are UTC's, as OpenRouter counts them. In landscape the amounts and the limit sit side by side. OK fetches now | OpenRouter (`openai.base_url` set to it): `GET /api/v1/key` with `openai.api_key`, every 30 minutes and a minute after each AI request; with `openai.read_key` also `/api/v1/keys` and `/api/v1/credits`. Never through the relay |
| Settings | Laid out like Android's: headings (Display, Sound and power, Connections, Apps, System), an icon, title and summary on each row. Tap a row with `>` for a page of choices (rotation, temperature, sleep on battery, background refresh, which apps the home screen shows); tap a switch to turn it on or off; WiFi has the saved networks and adds new ones; *Connect to the setup app* starts Bluetooth setup | Kept in the board's flash |
| About | First, Companion: what it is, that neither Seeed Studio nor the Sticky OS project made it, its version and its source code (github.com/pavlojs/reterminal-companion, with a QR code to scan). Then Sticky OS, which it is built on, as its own About showed it: its logo, that it's free, open-source firmware not made by or affiliated with Seeed Studio, its website (stickyos.org, with a QR code), its source code (github.com/Sticky-OS/sticky-os) and its videos (youtube.com/@stickyosapp). Then *Sources and licences*: what else it is built from, whose each part is, and under which licence. Then, a page at a time: firmware, chip, memory, network, screen, touch, battery, sensors, card, uptime, in large type with each value under its label | The board itself; OK also prints it on the serial port |

Controls inside an app:

- **UP / DOWN**, or a swipe left / right: previous or next app (hidden apps
  are skipped). Not in Games: there they move a ring through the games and
  buttons, and a game keeps its swipes.
- **Tap the status bar:** home (in full screen there is none: swipe up from the bottom edge, or UP and DOWN together).
- **Settings and About** are longer than the screen: swipe up for the next
  page, down for the one before (the foot of the screen says "2 / 3"). OK
  also turns the page; on a page of choices in Settings, OK goes back.
- **OK**, a tap, or a swipe up: the app's action (next photo, next page, or fetch again and redraw).
- **Photos:** OK, a tap or a swipe up for the next photo, a swipe down for
  the one before. A tap waits about a third of a second before it acts, in
  case a second tap follows.
- **Full screen (Photos, Quote and QR codes):** double-tap the photo, the quote or the QR code (two
  taps close together, in about the same place; not on a button) and the app
  takes the whole screen: no status bar, no buttons. Double-tap again to
  bring them back. Each app remembers it, across other apps and restarts. In
  full screen OK, the swipes and UP / DOWN work as before; home is a swipe up
  from the bottom edge, or UP and DOWN together. A photo sent from the setup
  app before full screen came, or to an older firmware, has no full-screen
  copy: it shows as before, centred, with a little more white above and
  below. A microSD photo is drawn for the whole screen. Until full screen
  has been used once, Quote's foot says *Double-tap the quote for full
  screen.*
- **Turn the board:** the picture follows (landscape or portrait, either way
  up). Settings can fix it to one. The motion sensor's axes are set in
  `settings.h`.
- **In Notes, tap the microphone, speak, and tap it again** (or hold OK and
  speak, then let go): a voice note. While it records, a large card in the
  middle of the screen shows a microphone, *Listening...* and *Speak now ·
  tap to stop* (or *let go of OK to stop*); then the *Thinking...* card
  while the AI works. The same cards show for every recording: Recipes'
  *Say a dish* and the keyboard's microphone (in Notes, Recipes and the
  games; its Thinking card says *Turning speech into text*). The recording goes to OpenAI (or your
  relay, `openai.relay_host`) for speech to text, then the words go to the
  model in `notes.ai_model` with the current list. It can add tasks and notes, tick, untick and
  remove items, and answer questions about the list. If the AI can't be
  reached, what was said is kept as a note. What the answer added gets a
  black *NEW* pill at the end of its row (and beside *Task* / *Note* when the
  item is open); a task it ticked or opened again gets an outlined *DONE* or
  *OPEN* pill. The pills go when you leave Notes or after two minutes, and
  the next answer replaces them (they are never saved).
- **With a microSD card in, a voice note waits on the card** when it can't
  be turned into text now: no WiFi, no key, no credit, a limit, the service
  down, or another note still going out (you can record while one is). Each
  recording is kept on the card before it's sent, in `.sticky/voice/`, and
  goes out by itself once that has passed: 30 seconds after a failure, then
  every 5 minutes from the fourth in a row. It's removed once its words are
  in the list, when nothing was heard, or when you cancel. One the service
  refused stays until the settings change. Until then the strip says how
  many wait. Without a card, a note recorded with no WiFi is lost, as before.
- **Weather:** tap a day for its hours (see the table). In portrait, swipe
  up / down for later and earlier hours.
- **Quote:** *New quote*, OK or a swipe up for another (in full screen, OK or
  a swipe up); opening the app shows the day's quote again.
- **Recipes:** *Say a dish* (tap, speak, tap again; or hold OK in the list,
  speak, let go) or *Type it* (the keyboard, its microphone dictates). While
  the AI writes, the *Thinking...* card says *Writing a recipe · tap to
  cancel*: a tap anywhere on the list (or OK) cancels. A recipe opens when it's ready and is saved. In a recipe:
  tap an ingredient to tick it, swipe up / down (or OK) for the pages, Back
  (or a swipe down on the first page) for the list. A recipe left open stays
  open when you go to another app and come back.
- **Calendar:** swipe up / down for the agenda's pages ("1 / 17" at the foot);
  tap an event (or the card) to see all of it: title, day, time, place and,
  with labelled links, which calendar; Back, a swipe up or down, or OK
  closes it. Tap a day in the week strip to jump to its page. OK goes back
  to today and reads the calendars again. Swipe left / right still changes app.
  Portrait stacks the card, the week and the agenda; landscape puts the card
  and the week on the left and the agenda on the right.
- **The on-screen keyboard** (Notes, Recipes, the games and WiFi passwords): QWERTY (QWERTZ in German) with shift (one
  letter; tap it twice for caps lock; a sentence starts with a capital). In a
  language with accented letters a key left of `.` (labelled with the first
  two, e.g. `ăâ`) opens a page of them: ă â î ș ț „ ” in Romanian, ä ö ü ß
  in German, ç ğ ı ö ş ü in Turkish (where shift makes i İ), and so on;
  `abc` goes back. In Russian the letters are the ЙЦУКЕН layout (with ъ and
  ё), in Ukrainian its own ЙЦУКЕН (with і, ї, є and the apostrophe ’; no ґ,
  which the fonts haven't got), and a globe key switches to the Latin letters
  and back; a password starts on the Latin ones. `?123`
  for digits and `@ # & - + ( ) / : ? ! ' " ; % *`, then `=\<` for
  `[ ] { } < > ^ ~ | \ $ _ =` and the backquote, backspace, space and
  Done (OK does the same). For a password it shows dots (*Show* reveals
  them), adds no capitals by itself and has no microphone. The microphone key dictates into the field: tap it,
  speak, tap anywhere to stop; if speech to text isn't set up or fails, the
  line above the keys says why. Cancel leaves without saving. The screen
  redraws once you pause (about a third of a second), so quick typing isn't
  lost while the panel refreshes.
- **Type a note:** in Notes, tap the keyboard button left of the
  microphone. What you type goes to the AI exactly as a voice note's words do
  (without the AI it is sorted into a task or a note by how it starts).
- **Notes list:** tap a tick box to tick or untick a task; tap the words to
  open the item full screen (a `>` marks the ones cut short). Swipe up or down
  to turn the list's pages.
- **One item open:** the whole text, as large as fits (large bold type when
  it's short), with when it was added.
  Buttons: Back, Done / Not done (or Make task), Make note, Delete (tap twice).
  Swipe left or right, or UP / DOWN, for the previous or next item; swipe down
  or OK to go back to the list.
- **Sleep by itself:** on battery, the board sleeps after 5 minutes without
  a touch or a button (Settings → Sleep on battery: *Never*, *5 minutes*, the
  default, or *30 minutes*). Never on USB, and not while the Timer runs, an
  update installs or a voice note is being sorted. Boards updated from 1.16
  or earlier that were on *Never* move to 5 minutes once; choose *Never*
  again to keep it awake.
- **Hold OK: the OK menu.** A card over the screen with up to four tiles
  (*Turn off*, *Sleep*, *Voice note* and *Home* to start with; *Clean screen*
  instead of *Voice note* without an OpenAI key) and *Cancel*. UP / DOWN move
  the ring, OK chooses; a tap chooses too, a tap outside the card or 10
  seconds left alone closes it. *Power* in quick settings opens it as well.
- **Settings → Buttons** chooses what the buttons do:
  - *Hold OK*: the OK menu (the default), or any one action straight away.
    Boards with an OpenAI key that never chose keep *Voice note*, as before
    1.18; a choice made in the earlier Settings → Hold OK carries over. In Notes
    and the Recipes list, holding OK always records.
  - *OK menu*: its tiles, up to four. *Turn off* is always one of them.
  - *Hold UP + DOWN*: *Sleep* (the default) or any other action. Not while
    the board is locked.
  - *Screen when off*: the logo (or `poweroff.jpg`, below), or the screen as
    it was.

  *Hold OK* and *Hold UP + DOWN* open a card over the page with every action
  on one screen, the current one in black with a tick, and *Apps ›* for the
  apps on the home screen (ten at a time; swipe up for more). *OK menu* opens
  the menu's own card to edit: tap a tile (or ring it and press OK) to choose
  what goes there, or *No tile*; an empty place says *Add a tile*. An action
  already in another tile shows that tile's number, and choosing it swaps the
  two. *Turn off* keeps its place. Each change is saved at once; *Done* closes
  the card. UP / DOWN move the ring, OK chooses, the footer says what the
  ringed action does (or why it can't run here), and a tap outside the card
  or 30 seconds left alone closes it.

  The actions: *OK menu*, *Turn off*, *Sleep*, *Voice note*, *Refresh* (what
  OK does in Weather, Calendar, AI spend and Bus: fetch now and a full
  redraw; on Home, the weather and the calendar; elsewhere a full redraw),
  *Clean screen*, *Home*, *Quick settings*, *Lock now*, and opening any app
  that is on the home screen. One that can't run on this board is grey, with
  the reason: *Voice note* needs an OpenAI key and Notes on Home, *Lock now*
  the screen lock, an app being on Home. If a chosen action stops being
  possible (the app hidden, the key removed), the button does its default
  instead, and a menu tile is left out (*Voice note* becomes *Clean screen*).
  Sleep and Turn off wait while a voice note is still being sorted. The same
  four settings are the `buttons.*` keys below, for the setup app.
- **Turn off:** the screen shows `poweroff.jpg` from the top of the microSD
  card if there is one (a baseline JPEG, filling the screen like a
  full-screen photo; 800 x 480, or 480 x 800 for a board held upright), or
  Companion's mark and name with *based on Sticky OS*, and *Off. Hold OK
  to turn on* (with *Screen when off*
  set to *As it was*, the screen stays as it was, with the moon). Turned off, the board
  doesn't refresh and UP and DOWN don't wake it: hold OK about 2 seconds
  (a tick says it's starting), and it comes back where it was. A shorter
  press lets it sleep on, the screen untouched. Not while the Timer runs.
- **Hold UP and DOWN for 2 seconds:** deep sleep (unless Settings → Buttons
  says otherwise; it acts once both are let go). Any button wakes it. The screen
  stays as it was (a quote, a photo, your list), with a small moon in the
  status bar, or in the top corner in full screen, to say the board is asleep
  and the screen isn't updating. The last forecast and located town stay in
  RTC memory across sleep, so waking shows them at once.
- **DOWN while asleep: refresh and sleep again.** On Home, Weather or
  Calendar, a press of DOWN wakes the board quietly (no boot screen, no
  beep), fetches the weather (and the calendar, on Calendar), redraws the
  same screen with the moon and goes back to sleep, as Background refresh
  does, whether or not that is on. On any other screen, or below
  `refresh.min_battery`% on battery, DOWN wakes it as OK does.
- **Background refresh while asleep** (Settings → Background refresh, or the
  setup app's *Background refresh* section; off by default): when sleeping on
  Home, Weather, or (with *Weather and calendar*) Calendar, the board sets a
  timer wake alongside the buttons. On a timer wake there is no boot screen and no
  beep: it joins WiFi with a tight timeout, fetches only the configured
  target (no AI, OTA or telemetry), redraws the same screen with the moon, and
  goes straight back to sleep. Quiet hours outside `[start_hour, end_hour)`
  are skipped, failed wakes double their gap up to 6 hours and reset on
  success, and wakes are skipped below `refresh.min_battery`% on battery
  (USB power is always allowed). Pressing a button during a silent wake turns
  it smoothly into a normal interactive wake.

## Games

**Games** on the home screen is a folder: it opens its own grid of games,
all thirteen on one page (four across upright, seven sideways), each with a
line of how you're doing (your best, your level, the daily streak, your
wins). Tap one; *Back* returns to the grid (top left upright; sideways at the top of the panel beside the board, where 2048 calls it *Games*; in Chess it is in the *Menu*), the status bar
goes home. UP / DOWN move a ring from game to game (and, inside a game,
from button to button), OK presses it; sideways swipes stay in the game
rather than changing app. A game left half-played (2048, X and O, a quiz,
a story, Solitaire, Mines, Four in a Row, Chess) is where you left it when
you come back; today's Sudoku and Nonogram are kept even when the board restarts or sleeps. Settings > Home screen
hides Games, or any game in it.

| Game | How it plays |
|---|---|
| 2048 | Swipe on the board to slide every tile (UP and DOWN slide them up and down; left and right need a swipe); two the same merge. Tiles get bolder as they grow, white on black from 128. *New game*; your best score is kept |
| Memory | Easy (12 cards) or Hard (20). Tap two cards; a pair stays up, a miss stays up until your next tap (e-paper doesn't flash them back for free). Fewest moves wins; the best for each is kept |
| Maths Quest | Ten levels, from adding within 100 through the order of operations and fractions to *Champion*, which mixes every kind, hard: eight questions and a boss each, three hearts, streaks and quick answers score more, up to three stars, and the next level opens. A wrong answer is struck through and gets a hint, never the answer. Questions you miss wait in *Practice* until you get them right first time |
| Daily | A screen of puzzles of the day, each with its own streak of days in a row: *Daily maths*, *Sudoku* and *Nonogram*. They come from the date, so every board has the same ones that day; they need the board to know the date (WiFi once) |
| Daily maths | Five mixed questions, the same all day, and a streak of days in a row. *Back* returns to the Daily screen |
| Sudoku | The puzzle of the day, made on the board from the date, at three levels: *Easy* (36 to 40 numbers given, and finding singles always solves it: a square with one number left, or a number with one place left in its row, column or box), *Medium* (30 to 34 given, at times needing a pair) and *Hard* (26 to 29, more to think through). Every puzzle has exactly one solution. The levels card shows each level's time and best, with a tick on those solved today. Tap a square (it's ringed, its row, column and box lightly hatched), then a number; the same number again takes it out. *Pencil* puts numbers in small, as notes (a number placed takes its notes off its row, column and box); *Erase* clears a square, *Undo* takes back a step. Given numbers are bold and can't change; nothing you put in is refused or marked until you ask. *Hint* strikes through your numbers that are wrong (they stay struck through until you change them); when none are wrong, it rings a square to do next and says why (only one number fits there, or it's the only place in its row, column or box for a number), and *Hint* again fills it in. A puzzle solved with hints keeps the streak and says how many it took, but sets no best time. The clock counts while the puzzle is on screen (a gap between taps counts 10 minutes at most). Solved: the time, the hints used, a new best, the streak (days in a row with a sudoku solved, any level) and *Come back tomorrow*. Today's grids, notes and times are kept through a restart or sleep, and a new day starts afresh. 51 px squares upright, the numbers below; 46 px sideways, the numbers beside |
| Nonogram | A picture puzzle of the day (also called picross), made on the board from the date, in two sizes: *Easy: 8 x 8* and *Normal: 10 x 10*. The numbers left of each row and above each column are the runs of filled squares in that line, in order, with at least one empty square between runs. Every puzzle has exactly one solution, and it can be worked out a line at a time, without guessing. The sizes card shows each size's time and best, with a tick on those solved today. The *Fill* / *Cross* switch says what a tap does (OK swaps them): fill a square, or cross it out as known to be empty; the same tap again clears it. A clue is struck through once its line matches it. The clock counts as Sudoku's. Solved: the time, a new best, the streak (days in a row with a nonogram solved, either size) and *Come back tomorrow*. Today's grids and times are kept through a restart or sleep, and a new day starts afresh. About 39 px squares at 10 x 10 upright (48 at 8 x 8), about 32 px sideways, the switch beside |
| Quiz | Pick a theme (Science, Space, Nature, Geography, History, Words and numbers) or type your own: the AI writes eight questions on it, four answers each and a fact to read after. Without the AI (no key, no WiFi, the key rejected, or *AI in games* off) the board's own 48 questions play instead, and the screen says why. *A mix* is always the board's own |
| Adventure | Pick a world (pirates, space, a castle...) or type your own idea, and the AI tells a story a scene at a time; you choose what happens next from two or three ways, and it ends happily after about eight scenes. *The Lighthouse Key* is a story built into the board, with its own turns and ending, for when there's no AI |
| X and O | You're X against the board, at Easy, Medium, Hard or Best (it can't be beaten, only drawn). Who starts takes turns; your wins, draws and losses are kept |
| Tutor | A school tutor: class, then subject, then lessons. Now 7th grade maths, geometry: all of Unit 4 (the quadrilateral: 4.1 to 4.8) and 7.2, the Pythagorean theorem (the numbers follow the Romanian textbook). Each lesson has a summary, three worked examples and 6 to 8 exercises with four answers (three in 7.2's converse exercises); a wrong one says why, *Hints* gives two clues that never give the answer away, and after a wrong answer *Solution* shows the whole solution. The exercises are made from numbers each time and checked a second way before they're shown. A lesson's best score (right first time) is kept; once there is one, *Clear progress* clears it (the first tap asks *Sure? Tap again*). **Languages:** the lessons and exercises are in Romanian and English. With the board in Romanian, Tutor is in Romanian; in English, or any other language, its lessons and exercises are in English (never half one language and half another), and its buttons follow the board's language where they're translated. Change the language with an exercise open and the same exercise, with the same numbers and the same right answer, comes back in the new language |
| Solitaire | Klondike. Tap a card and it goes to its foundation, or to the only column it fits; if it could go to more than one place it's picked up (drawn black) and your next tap says where. Tap the stock to turn a card: one at a time (*Draw 1*) or three (*Draw 3*, harder), chosen on the *New game* card. *Undo* takes back a move at a time. Once every card in the columns is face up, the game plays itself out. When no move can get anywhere, the screen says *No moves left*: Undo, or start a new game. Your wins (of games played) and the fewest moves in a win are kept |
| Mines | Find the mines without digging one up. Three sizes, chosen on the *New game* card with the best time for each: Small (8 x 10, 10 mines), Medium (9 x 12, 16) and Large (10 x 13, 20). The *Dig* / *Flag* switch says what a tap does (OK swaps them): dig a square, or flag it as a mine (tap again to take the flag off). The first square you dig is always safe and opens a patch. Tap a number that already has its flags around it to open the squares left around it. A counter shows the mines still to flag, a clock the time. The quickest win at each size is kept |
| Four in a Row | Against the board, at Easy, Medium or Hard. Tap a column to drop a disc: yours are rings, the board's are solid, and the disc played last has a dot. Four in a line (across, down or slanting) wins and is struck through. Who starts takes turns, a game each; your wins, draws and losses are kept |
| Chess | You play White against the board, at Easy, Medium or Hard. The board fills the screen (no status bar). Tap a piece: its moves show as dots, its captures as corners; tap where it goes (or the piece again to put it back). A pawn that reaches the last row asks what to become. The board shows *Thinking...*, then its move (on Hard it takes up to about 1.3 seconds). *Menu* opens a panel with *Back*, the levels, your wins, draws and losses, *Undo* (your last move and the board's reply) and *Resign* (tap twice), or *New game* before your first move and once a game is over; the button reads *Close* while the panel is open, and the panel also closes when you move. A game ends in checkmate, stalemate, or a draw (the same position three times, fifty moves with no capture or pawn move, or too few pieces to checkmate). Home is a swipe up from the bottom edge, or UP and DOWN together |
| Bimaru | Battleship solitaire: find the fleet hidden in the grid. The number beside each row and above each column says how many of its squares are ships; ships lie straight, across or down, and never touch, not even at a corner. Three difficulties and three sizes, chosen on the *New game* card with the best time for each: *Easy* and *Medium* can always be solved by reasoning alone, as the hints do (Easy gives a few more squares), while *Hard* gives just enough for one solution and may need a square tried out; 6 x 6 (6 ships), 8 x 8 (8) and 10 x 10 (the classic fleet of 10: one of four squares, two of three, three of two, four of one). Every puzzle is new and has exactly one solution. A few squares are given: water (bold waves) or a piece of a ship with a dot, whose shape says which way it goes on. Tap a square once to mark water, twice for a ship, a third time to clear it. A ship's square takes its shape from the marks around it. *Hint* (or OK) rings the next step on the board and says what that square is and why ("its row has all its ships"), without marking it; a wrong mark is pointed out first. *Check* crosses out every mark that's wrong (each cross stays until you change that square), or says there are none. *Undo* takes back a change at a time (a tap, or a line filled with water), back to the start of the puzzle. A solve with Hint or Check sets no best time. When all of a line's ships are marked its number is ringed: tap it to fill the rest of the line with water; a number turns black when its line has too many ships. The fleet under the board (beside it sideways) fills in as you find its ships whole. Squares left blank count as water: the puzzle is solved when the ships you marked are the fleet |

Memory, a Maths Quest round and Tutor also pick up where you left them. A game
left half-played is kept in memory, not in flash: a restart (or sleep on
battery) starts it afresh, and only the progress below is saved.

While the AI writes a quiz or a scene the screen says so, with *Cancel*
(OK cancels too); every wait is bounded (45 s for a quiz, 30 s for a scene).
When it fails, the screen says why in plain words (*AI key rejected: it's
expired or wrong*, *No WiFi*, *the quiz came back garbled*) and offers the
built-in questions or story. The AI's reply is strict JSON (OpenAI
structured outputs), read defensively as a recipe is: capped, folded to
the letters the fonts have, and a question without four answers is left out.

The progress is kept in the board's flash and written by the loop only:
`/games.txt` (best scores, levels, stars, the daily streaks, the X and O,
Four in a Row and Chess tallies, Solitaire's wins and fewest moves, Mines'
wins and best times, Bimaru's puzzles solved and best times, Sudoku's best time at each level, the Nonogram's at each size), `/games-practice.txt`
(up to 30 maths questions to practise) and `/daily.txt` (today's sudoku
grids at each level: the numbers, the pencil marks and the time; today's
nonogram grids at each size: the filled and crossed squares and the time; a
grid for another day is dropped).
Demo mode shows made-up progress and saves nothing.

`/games.txt` also holds Memory's fewest moves at each size, each Maths
Quest level's best score, the quiz rounds played and the best of 8, the
stories finished, Tutor's best for each lesson, the level chosen in X and O,
Four in a Row and Chess, the last Mines and Bimaru sizes and Mines' losses, the
Solitaire deals played and 2048's biggest tile.

The rules of Solitaire, Mines, Four in a Row and Chess come from
[CrossPlay](https://github.com/ma-r-s/crossplay) by Mario Ruiz (MIT); the
chess pieces are the "celtic" set by Maurizio Monge (MIT).

## Books

**Books** reads the books on the microSD card. Put them in a folder named
`books` at the card's top (sub-folders are fine, two levels deep: an author's
folder, then a title's, as Calibre lays them out); with no such folder, the
books at the card's top are listed. The board reads:

- **EPUB** (2 and 3), the usual format of free and bought e-books;
- **MOBI, AZW and AZW3** (Kindle) books **without DRM**;
- **FB2**, **plain text** (`.txt`, `.md`) and **HTML**;
- **PDF**, as its text, reflowed to the screen: the pages aren't shown as
  pictures (they would be too small to read). Most text PDFs read well;
  a scanned PDF has no text to show, and a page with columns, tables or
  formulas may come out in the wrong order.

Copy-protected books (DRM: most bought from Amazon, Kobo, Google or Apple)
can't be read, and the board says so. Free books without DRM: Project
Gutenberg (gutenberg.org) and Standard Ebooks (standardebooks.org).

**The library.** At the top, a line with your reading time and how many
days in a row you've read (tap it for the statistics), then a black card
with the book you were reading and how far you are: tap it to go straight
on. Under it the books in three parts: *Reading* (the last read first),
*New*, and *Finished*, each with its author and format, and how far you are
in the ones you're reading. Swipe up / down for more pages of the list.
UP / DOWN move a ring from book to book, OK opens the ringed one. The first
time the app looks at a card it reads each book's title as it goes (the
foot says *Reading the card: 3 of 12*); after that the list comes at once.

**A book's page.** Tap a book in the list to see its page: its cover, title,
author, format and size; *Start reading* (or *Continue reading*, *Read
again*); how far you are and in which chapter; how long you've read it, the
pages you've read, when you started and, once the board knows your pace,
the time left to the end. Then *About this book*, the book's own description,
when it has one (many EPUBs from publishers and Standard Ebooks do, Project
Gutenberg's usually don't), and *Chapters*: every chapter with where it
starts, the one you're in marked; tap one to open the book there. The
chapters show once the book has been opened once. Swipe up for the rest of
the page; *Back* returns to the list.

**Statistics.** Today's reading, this week's, the days in a row you've read
(at least a minute a day) and your longest run, books finished, the time and
pages in all, and a bar for each of the last 7 days. Time counts while a
book is open and its pages turn; a page left for more than 5 minutes counts
as one minute. They are kept on the card and need the clock (WiFi) for the
days.

**Opening a book** the first time, the board gets it ready (*Getting the
book ready*, with a bar): it turns the book into its own text once and
keeps that on the card, so the next time it opens at once. A novel takes
a few seconds; tap *Cancel* to stop.

**Reading.** A book opens on its cover (its own picture in four greys, or
the title set in type), then its pages, full screen: the chapter, the time
and the battery at the top, and at the foot how many pages are left in the
chapter (or, once the board knows how fast you read, the minutes left in
it) and how far you are in the book.

- **Turn a page:** tap the right side of the page, swipe left, or press
  DOWN. **Back a page:** tap the left side, swipe right, or press UP.
- **The menu:** tap the middle of the page, press OK, or swipe down. It
  shows the status bar, the title, the chapter, *Page 34 of about 312*, and
  a progress bar with a mark for each chapter: tap the bar to jump there.
  Under it four buttons: *Library*, *Contents* (the chapters; tap one to go
  to it, the one you're in has a dot), *Bookmarks*, and *Text*. Tap the
  page, or press OK, to close the menu.
- **Text:** seven text sizes (the smallest about 6 pt in print, the
  largest 12.5 pt), line spacing (tight, normal, loose), margins (narrow,
  normal, wide) and *Even right edge* (justified lines) on or off. The page
  changes as you choose and keeps your place; the choices are kept for
  every book.
- **Bookmarks:** tap the top right corner of a page to add one (a ribbon
  shows there) or remove it. *Bookmarks* in the menu lists them with the
  chapter and the first words; tap one to go there, the X removes it.
- **Your place** is kept on the card for every book, whatever text size or
  way up the board is; the app reopens on the page you left, even after a
  restart or sleep. A book read to the end moves to *Finished*.
- **Going home:** swipe up from the bottom edge, press UP and DOWN together,
  or open the menu and tap the status bar.

What the board keeps on the card is in a hidden folder, `.sticky/books`:
the books ready to read, their covers and your places and bookmarks. You can
delete it; the books are got ready again when opened (your places and
bookmarks go with it). When the card fills, the board makes room by
removing the ready copies of finished books first.

## Today

*Today* puts the day on one screen, and comes up by itself once a day at
`today.hour` (7:00 unless changed), from whatever the board shows:

- **Asleep**, the board wakes at that hour, fetches the weather, today's
  hours, the calendar and the text from your address, draws Today and goes
  back to sleep. The e-paper keeps it until you pick the board up. On
  battery it doesn't wake under Background refresh's minimum.
- **Awake** (on USB power the board never sleeps), it switches to Today
  once nobody has touched it for 10 minutes and nothing is going on: the
  timer, a recording, the page in a browser, typing.
- Turned on or restarted after that hour, it waits for the next day.

Today is *made* at its hour, the first time it's opened in a day, and on
OK: that is when the board asks the AI for its sentence (`today.ai`) and
fetches the text from your address (`today.url`). Both stay until the next
day's; the weather, the events and the tasks on it are always the latest.
Away from home (`weather.away`), its weather is the town's.

**The text from your address** is for anything you make yourself, such as
an n8n flow or a script on a server of yours. The board asks with a plain
GET and shows what comes back, up to 4 KB: plain text, or JSON whose
`text` member is the text (`{"text": "..."}`), which is how an n8n flow
answers (see below). When it doesn't come, a line says why.

### Setting it up

1. **Its hour.** On the board, *Settings → Today*: *Comes up by itself*
   and *Hour*. The setup app has the same under *Advanced → Today*.
2. **The AI's sentence.** It needs the AI that Notes uses: the OpenAI key,
   and `openai.base_url` for OpenRouter. Then turn on *A sentence from the
   AI* in *Settings → Today*. The model in `notes.ai_model` writes it, in the
   board's language.
3. **The text from your address.** Put the address in the setup app's
   *Text from your own address* (under *Advanced → Today*) and choose *Save
   and restart*. The address has to answer a plain GET within 10 seconds,
   with up to 4 KB: plain text, or JSON with a `text` member. A few ways to
   make one:
   - **A file on your network.** Any small web server that serves a text
     file, which a script of yours rewrites each night:
     `http://192.168.1.20:8080/today.txt`.
   - **An n8n flow.** A *Webhook* node with *HTTP Method* `GET`, the random
     *Path* it suggests, *Respond*: *When Last Node Finishes* and *Response
     Data*: *First Entry JSON*; then an *Edit Fields (Set)* node with one
     field, `text`, holding the words or an expression that makes them.
     Publish the workflow (in older n8n, make it *Active*) and give the
     board its *Production URL*. Answer in JSON like this rather than with
     *Respond to Webhook* set to *Text*: n8n sends text as HTML, and from
     n8n 1.103.0 it wraps HTML replies in an `<iframe>`.
   - **A text that takes longer**, such as an AI summary of the night: make
     it beforehand, on a schedule, and let the address only hand it out. In
     n8n, a data table with a `text` column; a *Schedule Trigger* at 6:30
     makes the text and keeps it in one row (the *Data Table* node, *Upsert*);
     the Webhook's flow reads that row (*Get*) and answers with it, as above:
     its `text` is what Today shows.

   To keep others out: n8n's random path is hard to guess, and the board
   keeps the address as secret as a key. The Webhook's *IP(s) Allowlist*
   can name the board's address. With the Webhook's *Basic auth*, the user
   and password go in the address, letters and digits only:
   `https://user:password@n8n.example.com/webhook/...`.

   Ideas for the text: an overnight summary of your repositories (pull
   requests waiting, failed runs), the bins to put out, the next train from
   your stop, a list you keep elsewhere.

## The page in a browser

*Settings → Page in a browser* (under Advanced) lets a computer or a phone on
the same network see the notes and the books on the card. The screen shows
the board's address (and its name ending in `.local`) and a 6-digit code:
open the address in a browser and type the code.

- **Notes**: tick and untick a task, change a note's words, delete it, add a
  note or a task (40 items at most, as on the board), and *Download as
  Markdown*: the tasks as `- [ ]` and `- [x]`, the notes as a list.
- **Books**: *Send to the card* takes EPUB, MOBI, AZW3, FB2, PDF and text
  files, several at once. The board reads each book's author and title and
  files it as `books/Author/Title.epub`; a book without them keeps its own
  name in `books/`, and a name already taken gets ` (2)`. Each book on the
  card can be deleted; the page asks once more first.

The page works only while its screen is open on the board: leaving that
screen, the board locking or WiFi dropping closes it, and the code and the
browser's sign-in end with it. While it's open the board doesn't sleep on
battery; left half an hour with no request and no touch, the board goes back
to Settings by itself. Five wrong codes make a new one on the screen. It's
plain HTTP on your own network, like a router's page: use it on networks you
trust.

## Files on the card

The setup app's **Files** page (over the cable, or Bluetooth in setup mode;
on a board whose firmware has it) shows the microSD card in the board, a
folder at a time: each file's size and when it was changed, and how much of
the card is free. Open a folder by its name, go back up by the path above the
list. **New folder**; **Download** a file; **Delete** a file or an empty
folder (tap twice; a folder with something in it is refused).

**Upload files**, or drop them on the page: they go one after the other,
with how much is left. Books (EPUB, MOBI, AZW3, FB2, PDF, TXT, HTML) go to
the card's `books` folder (or `ebooks`, if that's the one the card has),
where Books reads them, unless the folder open is already in it; JPEGs go to
`photos`, for Photos. With no such folder they go to the card's top, which
is where the apps look then. Anything else goes to the folder open. A file of
the same name is replaced only if you say so.

Each file goes into a `.part` file first, and the board checks its size and
SHA-256 before it becomes the file. A transfer cut short (the cable pulled,
the board restarted) goes on where it stopped when you send the same file
again: *Go on* in the list. *Stop* drops what was sent. Over the cable a file
goes to the board at about 6 KB a second (a book of 500 KB in a minute and a
half) and comes back at about 3 to 4; for large files a card reader is quicker.

The board's own folders, `.sticky` (Books' ready copies, the upload under
way), `apps` (installed apps: see [Optional apps](#optional-apps)) and
`System Volume Information`, are marked locked: you can look in them and
download, not change them.

## Photos

The setup app's **Photos** page (over the cable, or Bluetooth in setup
mode) sends photos to the board; the Photos app shows them before any on a
microSD card. Pick photos (or drop them on the page), and for each:

- **Crop:** a frame with the shape of the board's screen sits on the
  picture; drag it, zoom with the slider (or the mouse wheel). The arrow
  keys move it too.
- **Made for the board held** landscape or portrait. Held the other way,
  the board shows the same crop whole, smaller, with white above and below
  (the page makes that copy too, so the board never scales anything).
- **Full screen:** the page also makes a copy for the whole screen (800 x
  480, or 480 x 800 for portrait), for when you double-tap the photo on the
  board: the frame you chose, grown around its middle to the screen's
  shape, so a little more shows above and below. With *Show the whole
  picture* it is the whole picture again, fitted to the screen. Held the
  other way in full screen, the board shows the other-way copy, centred.
- **Show the whole picture** instead: no crop, white bars where it doesn't
  fill the screen.
- **Brightness and contrast.** The preview beside it is the board's screen,
  in its four greys, dithered (Floyd-Steinberg) exactly as it will be shown.
- **Send to the board**, with progress; *Stop* drops what the board has of
  it. Then the next photo you picked.

Under it, the photos on the board with their thumbnails, how much of its
storage they use, and **Delete** (tap twice). The board holds up to 100
photos; each is about 220 KB with its full-screen copy, so its 19.9 MB
hold about 90 (a board on older firmware is sent the photo without it,
about 120 KB). A factory reset keeps them.

Why this way: the board has no time or memory to spare for decoding and
scaling a phone's 12-megapixel JPEG, and dithering looks best done once,
from the full picture, at the exact size it's shown. So the browser does it
and the board only copies bytes to the screen (a photo is on screen about
1.7 s after the swipe, the four-grey refresh itself).

Not done yet: the board's clock chip (time comes from WiFi), and photo
rotation from EXIF.

