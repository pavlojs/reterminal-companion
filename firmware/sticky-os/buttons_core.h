// What the buttons do (buttons.* settings): the actions' ids, checking a value,
// and the OK menu's list made whole. Plain C++, no Arduino, so the host tests
// (firmware/test/buttons/run.sh) build it as it is. Running an action, and
// whether one can run on this board now, are the sketch's (buttons.ino).
#pragma once
#include <stddef.h>
#include <stdint.h>

enum BtnKind : uint8_t {
  BTN_MENU,     // the OK menu (not one of its own tiles)
  BTN_OFF,      // Turn off
  BTN_SLEEP,    // deep sleep, any button wakes it
  BTN_VOICE,    // a voice note
  BTN_REFRESH,  // fetch the app's data again, as OK does in Weather
  BTN_CLEAN,    // a full refresh of the screen
  BTN_HOME,     // the home screen
  BTN_QUICK,    // quick settings
  BTN_LOCK,     // lock now
  BTN_APP,      // app:<id>, a built-in app's id (sdhome.ino's APP_IDS) or an installed one's package id
  BTN_KIND_COUNT
};
// The ids, BtnKind's order; BTN_APP's is the prefix.
static const char *const BTN_IDS[BTN_KIND_COUNT] = {"menu", "off", "sleep", "voice", "refresh", "clean", "home", "quick", "lock", "app:"};

static const int BTN_APP_ID_MAX = 31;  // an app id's length, at most (package ids are shorter)
static const int BTN_MENU_MAX = 4;     // the OK menu's tiles

// Where an action was asked from: a voice note records while OK is held, or until a press.
enum BtnFrom : uint8_t { BTN_FROM_HOLD_OK, BTN_FROM_UPDOWN, BTN_FROM_MENU };

struct BtnRef {
  BtnKind kind = BTN_MENU;
  char app[BTN_APP_ID_MAX + 1] = "";  // BTN_APP: the id after "app:"
};
bool operator==(const BtnRef &a, const BtnRef &b);

// A chip on Settings > Buttons' chooser card (buttons.ino): an action (or an app), Apps, No tile.
enum PickKind : uint8_t { PI_ACTION, PI_APPS, PI_NONE };
struct PickItem {
  PickKind kind;
  BtnRef ref;
};

// The defaults (config.cpp's table has the same text).
static const char *const BTN_DEF_HOLD_OK = "menu";
static const char *const BTN_DEF_MENU = "off,sleep,voice,home";
static const char *const BTN_DEF_HOLD_UPDOWN = "sleep";
static const char *const BTN_DEF_OFF_SCREEN = "logo";
static const char *const BTN_OFF_SCREENS[] = {"logo", "screen"};
static const int BTN_OFF_SCREEN_COUNT = 2;

// One id ("sleep", "app:weather"); n: its length (-1: up to the 0). False: not an id.
bool btnParse(const char *s, BtnRef &out, int n = -1);
// The id as text, into buf.
const char *btnId(const BtnRef &r, char *buf, size_t size);

// The values the four keys take, checked for their form only: whether an app is
// on the board, or a voice note can be made, is the sketch's at run time.
bool btnValidAction(const char *v);                         // buttons.hold_ok, buttons.hold_updown
bool btnValidMenu(const char *v, char *err, size_t errSize);  // buttons.menu: ids, commas, at most 4, none twice, no "menu"
bool btnValidOffScreen(const char *v);                      // buttons.off_screen

// An action key's value as the board takes it: an id that doesn't parse, or one
// that can't run here (avail false), gives `def`. True: the value itself was used.
typedef bool (*BtnAvail)(const BtnRef &r, void *ctx);
bool btnResolveAction(const char *v, const char *def, BtnAvail avail, void *ctx, BtnRef &out);

// buttons.menu as the OK menu shows it: ids that don't parse, "menu", ones that
// are there twice and ones that can't run here (avail false) are left out, but a
// voice note that can't becomes Clean screen (as on a board without an AI key);
// Turn off goes first if it's missing; at most BTN_MENU_MAX. Returns how many,
// and sets *dropped to how many were left out or changed (for the log).
int btnMenuResolve(const char *v, BtnAvail avail, void *ctx, BtnRef out[BTN_MENU_MAX], int *dropped = nullptr);

// Settings > Buttons > OK menu: tile `slot` (0..n-1; n, while there's room, adds one) becomes
// `ref`, or, ref null, goes (the ones after it move up). One already in another tile swaps
// places with it (in a new tile: it moves to the end), so none is there twice. False, and
// m and n as they were: a slot or ref that can't be ("menu"), or Turn off would be left out.
bool btnMenuSet(BtnRef m[BTN_MENU_MAX], int &n, int slot, const BtnRef *ref);
// The tiles as buttons.menu's value ("off,sleep,app:weather"), into buf.
const char *btnMenuJoin(const BtnRef *m, int n, char *buf, size_t size);

// For a while Settings > Hold OK was a number in the board's preferences
// ("hold_ok": 0 menu, 1 turn off, 2 voice note): its buttons.hold_ok.
const char *btnMigrateHoldOk(int pref);
// buttons.hold_ok when it was never set: a board with an OpenAI key records, as it
// did before the OK menu; one without opens the menu.
const char *btnHoldOkUnset(bool aiKey);
