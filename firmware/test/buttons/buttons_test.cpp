// Host-side unit tests for buttons_core.cpp: the buttons.* values, the OK menu's
// tiles made whole, falling back when an action can't run, the old Hold OK setting.
// Its argument: config.cpp, whose key table must agree with the defaults here.
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include "buttons_core.h"

static int passed = 0, failed = 0;

#define CHECK(expr)                                                       \
  do {                                                                    \
    if (expr) {                                                           \
      passed++;                                                           \
    } else {                                                              \
      failed++;                                                           \
      fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);     \
    }                                                                     \
  } while (0)

#define CHECK_STR(got, want)                                                                      \
  do {                                                                                            \
    std::string _g = (got), _w = (want);                                                          \
    if (_g == _w) {                                                                               \
      passed++;                                                                                   \
    } else {                                                                                      \
      failed++;                                                                                   \
      fprintf(stderr, "FAIL %s:%d: %s is \"%s\", expected \"%s\"\n", __FILE__, __LINE__, #got,    \
              _g.c_str(), _w.c_str());                                                            \
    }                                                                                             \
  } while (0)

// What a board has: which actions can run (a mask of BtnKind), and the apps on Home.
struct Board {
  unsigned kinds = ~0u;
  const char *apps[4] = {"weather", "notes", "calc", nullptr};
};

static bool avail(const BtnRef &r, void *ctx) {
  const Board *b = (const Board *)ctx;
  if (!(b->kinds >> r.kind & 1)) return false;
  if (r.kind != BTN_APP) return true;
  for (const char *a : b->apps)
    if (a && !strcmp(a, r.app)) return true;
  return false;
}

static std::string ids(const BtnRef *r, int n) {
  std::string s;
  char buf[48];
  for (int i = 0; i < n; i++) s += (i ? "," : "") + std::string(btnId(r[i], buf, sizeof buf));
  return s;
}

static std::string menu(const char *v, const Board &b, int *dropped = nullptr) {
  BtnRef out[BTN_MENU_MAX];
  int n = btnMenuResolve(v, avail, (void *)&b, out, dropped);
  return ids(out, n);
}

static std::string action(const char *v, const char *def, const Board &b, bool *used = nullptr) {
  BtnRef r;
  bool u = btnResolveAction(v, def, avail, (void *)&b, r);
  if (used) *used = u;
  char buf[48];
  return btnId(r, buf, sizeof buf);
}

static void testParse() {
  BtnRef r;
  for (int k = 0; k < BTN_APP; k++) {
    CHECK(btnParse(BTN_IDS[k], r));
    CHECK(r.kind == k);
  }
  CHECK(btnParse("app:weather", r) && r.kind == BTN_APP && !strcmp(r.app, "weather"));
  CHECK(btnParse("app:clujbus-builtin", r) && !strcmp(r.app, "clujbus-builtin"));
  CHECK(btnParse("app:my_app.2", r));
  CHECK(!btnParse("app:", r));
  CHECK(!btnParse("app", r));
  CHECK(!btnParse("app:we ather", r));
  CHECK(!btnParse("app:a,b", r));
  CHECK(!btnParse("app:/etc", r));
  CHECK(!btnParse("App:weather", r));
  CHECK(!btnParse("Sleep", r));
  CHECK(!btnParse("", r));
  CHECK(!btnParse(nullptr, r));
  CHECK(!btnParse("sleep ", r));
  CHECK(btnParse("app:0123456789012345678901234567890", r));    // 31
  CHECK(!btnParse("app:01234567890123456789012345678901", r));  // 32
  CHECK(btnParse("sleep,off", r, 5) && r.kind == BTN_SLEEP);   // a part of a list
  char buf[48];
  CHECK_STR(btnId(r, buf, sizeof buf), "sleep");
  btnParse("app:calc", r);
  CHECK_STR(btnId(r, buf, sizeof buf), "app:calc");
  BtnRef a, b;
  btnParse("app:calc", a), btnParse("app:notes", b);
  CHECK(!(a == b));
  btnParse("app:calc", b);
  CHECK(a == b);
}

static void testValidate() {
  // buttons.hold_ok, buttons.hold_updown
  for (const char *v : {"menu", "off", "sleep", "voice", "refresh", "clean", "home", "quick", "lock", "app:weather", "app:calc"})
    CHECK(btnValidAction(v));
  for (const char *v : {"", "nothing", "off,sleep", "app:", " menu", "MENU"}) CHECK(!btnValidAction(v));

  // buttons.off_screen
  CHECK(btnValidOffScreen("logo"));
  CHECK(btnValidOffScreen("screen"));
  CHECK(!btnValidOffScreen("Logo"));
  CHECK(!btnValidOffScreen(""));
  CHECK(!btnValidOffScreen("photo"));

  // buttons.menu
  char err[96];
  CHECK(btnValidMenu("off,sleep,voice,home", err, sizeof err));
  CHECK(btnValidMenu("sleep", err, sizeof err));  // Turn off goes in at run time
  CHECK(btnValidMenu("off, app:calc , quick", err, sizeof err));
  CHECK(btnValidMenu("lock,refresh,clean,app:weather", err, sizeof err));
  CHECK(!btnValidMenu("", err, sizeof err));
  CHECK(!btnValidMenu("off,sleep,voice,home,quick", err, sizeof err));
  CHECK(strstr(err, "at most 4"));
  CHECK(!btnValidMenu("off,menu", err, sizeof err));
  CHECK(strstr(err, "menu can't"));
  CHECK(!btnValidMenu("off,sleep,off", err, sizeof err));
  CHECK(strstr(err, "twice"));
  CHECK(!btnValidMenu("app:calc,app:calc", err, sizeof err));
  CHECK(btnValidMenu("app:calc,app:weather", err, sizeof err));
  CHECK(!btnValidMenu("off,,sleep", err, sizeof err));
  CHECK(!btnValidMenu("off,snooze", err, sizeof err));
  CHECK(strstr(err, "snooze"));
  CHECK(!btnValidMenu("off,sleep,", err, sizeof err));

  // The defaults are what they say they are.
  CHECK(btnValidAction(BTN_DEF_HOLD_OK));
  CHECK(btnValidAction(BTN_DEF_HOLD_UPDOWN));
  CHECK(btnValidMenu(BTN_DEF_MENU, err, sizeof err));
  CHECK(btnValidOffScreen(BTN_DEF_OFF_SCREEN));
}

static void testMenu() {
  Board all;
  CHECK_STR(menu(BTN_DEF_MENU, all), "off,sleep,voice,home");
  int dropped = -1;
  CHECK_STR(menu("off,sleep,voice,home", all, &dropped), "off,sleep,voice,home");
  CHECK(dropped == 0);
  // Turn off goes first when it's missing; the last one then doesn't fit.
  CHECK_STR(menu("sleep,voice,home,quick", all, &dropped), "off,sleep,voice,home");
  CHECK(dropped == 2);
  CHECK_STR(menu("home", all), "off,home");
  // Where it is, it stays.
  CHECK_STR(menu("sleep,off,home", all), "sleep,off,home");
  // Not one of its own tiles; none twice; ids that don't parse left out.
  CHECK_STR(menu("menu,sleep", all), "off,sleep");
  CHECK_STR(menu("sleep,sleep,home", all), "off,sleep,home");
  CHECK_STR(menu("sleep,snooze,home", all, &dropped), "off,sleep,home");
  CHECK(dropped == 2);
  CHECK_STR(menu("", all), "off");
  CHECK_STR(menu(nullptr, all), "off");
  CHECK_STR(menu(" off , app:calc ", all), "off,app:calc");
  // Too many (only from an old or hand-made value): the first four.
  CHECK_STR(menu("off,sleep,voice,home,quick,lock", all), "off,sleep,voice,home");

  // No voice note here (no AI key, or Notes hidden): Clean screen, as the menu did before.
  Board noAi;
  noAi.kinds &= ~(1u << BTN_VOICE);
  CHECK_STR(menu(BTN_DEF_MENU, noAi, &dropped), "off,sleep,clean,home");
  CHECK(dropped == 1);
  CHECK_STR(menu("off,voice,clean,home", noAi), "off,clean,home");  // not twice
  // No lock set: lock is left out. An app not on Home: left out.
  Board noLock;
  noLock.kinds &= ~(1u << BTN_LOCK);
  CHECK_STR(menu("off,lock,home", noLock), "off,home");
  CHECK_STR(menu("off,app:books,app:calc", all), "off,app:calc");
}

static void testAction() {
  Board all;
  bool used = false;
  CHECK_STR(action("off", BTN_DEF_HOLD_OK, all, &used), "off");
  CHECK(used);
  CHECK_STR(action("app:weather", BTN_DEF_HOLD_UPDOWN, all), "app:weather");
  // Unknown: the default.
  CHECK_STR(action("snooze", BTN_DEF_HOLD_OK, all, &used), "menu");
  CHECK(!used);
  CHECK_STR(action("", BTN_DEF_HOLD_UPDOWN, all), "sleep");
  CHECK_STR(action(nullptr, BTN_DEF_HOLD_UPDOWN, all), "sleep");
  // Can't run here: the default.
  Board noAi;
  noAi.kinds &= ~(1u << BTN_VOICE);
  CHECK_STR(action("voice", BTN_DEF_HOLD_OK, noAi, &used), "menu");
  CHECK(!used);
  Board noLock;
  noLock.kinds &= ~(1u << BTN_LOCK);
  CHECK_STR(action("lock", BTN_DEF_HOLD_UPDOWN, noLock), "sleep");
  CHECK_STR(action("app:books", BTN_DEF_HOLD_UPDOWN, all), "sleep");
  // No check at all (avail null): any id is taken.
  BtnRef r;
  CHECK(btnResolveAction("app:anything", "menu", nullptr, nullptr, r) && r.kind == BTN_APP);
}

static void testMigration() {
  CHECK_STR(btnMigrateHoldOk(0), "menu");
  CHECK_STR(btnMigrateHoldOk(1), "off");
  CHECK_STR(btnMigrateHoldOk(2), "voice");
  CHECK_STR(btnMigrateHoldOk(3), "menu");   // a value from nowhere: the default
  CHECK_STR(btnMigrateHoldOk(-1), "menu");
  for (int i = -1; i < 4; i++) CHECK(btnValidAction(btnMigrateHoldOk(i)));
  CHECK_STR(btnHoldOkUnset(true), "voice");
  CHECK_STR(btnHoldOkUnset(false), "menu");
}

// Settings > Buttons > OK menu: one tile changed, from "off,sleep,voice,home" (or as given).
static std::string menuSet(const char *from, int slot, const char *to, bool *ok = nullptr) {
  BtnRef m[BTN_MENU_MAX], r;
  int n = btnMenuResolve(from, nullptr, nullptr, m);
  bool done = btnMenuSet(m, n, slot, to ? (btnParse(to, r), &r) : nullptr);
  if (ok) *ok = done;
  char buf[200];
  return btnMenuJoin(m, n, buf, sizeof buf);
}

static void testMenuSet() {
  const char *def = BTN_DEF_MENU;  // off,sleep,voice,home
  bool ok = false;
  // Not in the menu: it takes the tile.
  CHECK_STR(menuSet(def, 2, "quick", &ok), "off,sleep,quick,home");
  CHECK(ok);
  CHECK_STR(menuSet(def, 3, "app:weather"), "off,sleep,voice,app:weather");
  // In another tile: the two swap.
  CHECK_STR(menuSet(def, 2, "home"), "off,sleep,home,voice");
  CHECK_STR(menuSet(def, 1, "voice"), "off,voice,sleep,home");
  // Turn off can swap too: it's still there.
  CHECK_STR(menuSet(def, 2, "off", &ok), "voice,sleep,off,home");
  CHECK(ok);
  // The one it is: nothing changes.
  CHECK_STR(menuSet(def, 1, "sleep", &ok), "off,sleep,voice,home");
  CHECK(ok);
  // No tile: it goes, the rest move up.
  CHECK_STR(menuSet(def, 1, nullptr), "off,voice,home");
  CHECK_STR(menuSet(def, 3, nullptr), "off,sleep,voice");
  // Turn off can't go: not as No tile, nor replaced.
  CHECK_STR(menuSet(def, 0, nullptr, &ok), "off,sleep,voice,home");
  CHECK(!ok);
  CHECK_STR(menuSet(def, 0, "quick", &ok), "off,sleep,voice,home");
  CHECK(!ok);
  // A new tile, while there's room: added; one already there moves to the end.
  CHECK_STR(menuSet("off,sleep", 2, "lock"), "off,sleep,lock");
  CHECK_STR(menuSet("off,sleep,home", 3, "sleep"), "off,home,sleep");
  CHECK_STR(menuSet("off,sleep", 2, nullptr, &ok), "off,sleep");
  CHECK(ok);
  // No room past four; no tile far past the end; the menu isn't a tile.
  CHECK_STR(menuSet(def, 4, "quick", &ok), "off,sleep,voice,home");
  CHECK(!ok);
  CHECK_STR(menuSet("off,sleep", 3, "quick", &ok), "off,sleep");
  CHECK(!ok);
  CHECK_STR(menuSet(def, 1, "menu", &ok), "off,sleep,voice,home");
  CHECK(!ok);
  CHECK_STR(menuSet(def, -1, "quick", &ok), "off,sleep,voice,home");
  CHECK(!ok);
  // Turn off where it is, not first: it stays put.
  CHECK_STR(menuSet("sleep,off,home", 0, "app:calc"), "app:calc,off,home");
  // What comes out is always a value buttons.menu takes.
  char err[80];
  CHECK(btnValidMenu(menuSet(def, 2, "app:weather").c_str(), err, sizeof err));
  CHECK(btnValidMenu(menuSet("off", 1, "sleep").c_str(), err, sizeof err));
  // The join: a short buffer is cut, never overrun.
  BtnRef m[BTN_MENU_MAX];
  int n = btnMenuResolve(def, nullptr, nullptr, m);
  char small[8];
  CHECK_STR(btnMenuJoin(m, n, small, sizeof small), "off,sle");
  CHECK_STR(btnMenuJoin(m, 0, small, sizeof small), "");
}

// config.cpp's rows for the four keys: CFG_STR, not secret, the check, and the defaults above.
static void testConfigTable(const char *path) {
  std::ifstream f(path);
  CHECK(f.good());
  std::stringstream ss;
  ss << f.rdbuf();
  std::string src = ss.str();
  struct Want {
    const char *key, *check, *def;
  } wants[] = {{"buttons.hold_ok", "CHK_BTN_ACTION", BTN_DEF_HOLD_OK},
               {"buttons.menu", "CHK_BTN_MENU", BTN_DEF_MENU},
               {"buttons.hold_updown", "CHK_BTN_ACTION", BTN_DEF_HOLD_UPDOWN},
               {"buttons.off_screen", "CHK_BTN_OFFSCR", BTN_DEF_OFF_SCREEN}};
  for (const Want &w : wants) {
    size_t at = src.find(std::string("{\"") + w.key + "\",");
    CHECK(at != std::string::npos);
    if (at == std::string::npos) continue;
    std::string row = src.substr(at, src.find('\n', at) - at);
    CHECK(row.find("CFG_STR") != std::string::npos);
    CHECK(row.find("false, " + std::string(w.check)) != std::string::npos);
    if (row.find(std::string("\"") + w.def + "\"") == std::string::npos)
      failed++, fprintf(stderr, "FAIL %s: default isn't \"%s\": %s\n", w.key, w.def, row.c_str());
    else
      passed++;
  }
}

int main(int argc, char **argv) {
  testParse();
  testValidate();
  testMenu();
  testAction();
  testMigration();
  testMenuSet();
  if (argc > 1) testConfigTable(argv[1]);
  printf("buttons: %d passed, %d failed\n", passed, failed);
  return failed ? 1 : 0;
}
