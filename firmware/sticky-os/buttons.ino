// ---------------------------------------------------------------- what the buttons do (buttons.*)
// buttons_core.cpp reads and checks the values. Here: whether an action can run on
// this board now, its name, running it, and Settings > Buttons.

// Why an action can't run here: a lock needs the screen lock on; a voice note an
// OpenAI key and Notes on Home; an app being on Home.
static bool btnCanRun(const BtnRef &r, StrId *why = nullptr) {
  bool ok = true;
  StrId w = S_BTN_WHY_HIDDEN;
  if (r.kind == BTN_LOCK) ok = lockEnabled, w = S_BTN_WHY_LOCK;
  else if (r.kind == BTN_VOICE) ok = notesAiConfigured() && appShown(APP_NOTES), w = S_BTN_WHY_VOICE;
  else if (r.kind == BTN_APP) {
    int a = appById(r.app);
    ok = a >= 0 && appShown(a);
  }
  if (!ok && why) *why = w;
  return ok;
}

static bool btnAvail(const BtnRef &r, void *) { return btnCanRun(r); }

static String btnName(const BtnRef &r) {
  static const StrId NAMES[] = {S_OKM_TITLE, S_OKM_OFF, S_OKM_SLEEP, S_OKM_VOICE, S_OK_REFRESH,
                                S_Q_CLEAN,   S_OKM_HOME, S_BAR_QUICK, S_Q_LOCK};
  if (r.kind != BTN_APP) return T(NAMES[r.kind]);
  int a = appById(r.app);
  return a >= 0 ? String(appName(a)) : String(r.app);  // not on this board: its id
}

static const char *btnHint(const BtnRef &r) {
  static const StrId HINTS[] = {S_BTN_MENU_HINT, S_OKM_OFF_HINT, S_OKM_SLEEP_HINT, S_OKM_VOICE_HINT, S_BTN_REFRESH_HINT,
                                S_Q_FULL_REFRESH, S_OKM_HOME_HINT, S_BTN_QUICK_HINT, S_Q_LOCK_HINT, S_BTN_APP_HINT};
  return T(HINTS[r.kind]);
}

// buttons.hold_ok as stored, or, never set, what boards did before it: record with an AI key.
static String btnHoldOkValue() {
  return cfg::isSet("buttons.hold_ok") ? cfg::str("buttons.hold_ok") : String(btnHoldOkUnset(notesAiConfigured()));
}

// An action key's value as it runs here: one that can't, its default (said in the log when `log`).
static BtnRef btnAction(const char *key, const String &v, const char *def, bool log) {
  BtnRef r;
  if (!btnResolveAction(v.c_str(), def, btnAvail, nullptr, r) && log)
    Serial.printf("buttons: %s \"%s\" can't run here, %s instead\n", key, v.c_str(), def);
  return r;
}
static BtnRef btnHoldOk(bool log) { return btnAction("buttons.hold_ok", btnHoldOkValue(), BTN_DEF_HOLD_OK, log); }
static BtnRef btnHoldUpDown(bool log) {
  return btnAction("buttons.hold_updown", cfg::str("buttons.hold_updown"), BTN_DEF_HOLD_UPDOWN, log);
}

// The OK menu's tiles as they run here (buttons_core.h: Turn off always, a voice note that can't is Clean screen).
static int btnMenu(BtnRef out[BTN_MENU_MAX], bool log) {
  String v = cfg::str("buttons.menu");
  int dropped = 0, n = btnMenuResolve(v.c_str(), btnAvail, nullptr, out, &dropped);
  if (dropped && log) Serial.printf("buttons: menu \"%s\": %d left out or changed here\n", v.c_str(), dropped);
  return n;
}

// Settings > Hold OK was for a while the board's own preference ("hold_ok"): once, it
// becomes buttons.hold_ok, unless the setup app has set that already.
static void btnMigrate(int pref) {
  if (cfg::isSet("buttons.hold_ok")) return;
  btnSet("buttons.hold_ok", btnMigrateHoldOk(pref));
}

static void btnSet(const char *key, const String &value) {
  String err, json = pj::esc(value);
  pj::Val val;
  bool ok = pj::parse(json.c_str(), json.length(), val) && cfg::setInPlace(key, val, err);
  Serial.printf("buttons: %s %s%s%s\n", key, value.c_str(), ok ? "" : ": ", err.c_str());
}

// A note still on the network: no sleep or turning off until it's back (it would be lost).
static bool btnNotNow() {
  if (!aiOnNetwork()) return false;
  Serial.println("buttons: not now, a note is still on the network");
  beep(1300, 60);
  app = APP_NOTES;
  screen = SCREEN_APP;
  notesSay = T(notesPending() ? S_NOTE_STILL_WORKING : S_NOTE_STILL_FINISHING);
  render(false);
  return true;
}

// Refresh: what OK does in an app with data from the network (Weather, Calendar,
// AI spend, Bus): fetch now and a full redraw. On Home, the weather and calendar it
// shows. Anywhere else, only the full redraw.
static void btnRefresh() {
  readSensors();
  if (screen == SCREEN_HOME) {
    fetchFor(APP_WEATHER, true);
    fetchFor(APP_CALENDAR, true);
  } else if (screen == SCREEN_APP && (app == APP_WEATHER || app == APP_CALENDAR || app == APP_SPEND || app == APP_BUS)) {
    if (app == APP_BUS) busPage = 0;
    fetchFor(app, true);
  }
  render(true);
}

static void btnRun(const BtnRef &r, BtnFrom from) {
  if (setupMode) return;  // setup mode: OK is its own
  char id[48];
  Serial.printf("buttons: %s, from %s\n", btnId(r, id, sizeof id),
                from == BTN_FROM_HOLD_OK ? "holding OK" : from == BTN_FROM_UPDOWN ? "holding UP + DOWN" : "the OK menu");
  pickDrop();
  okMenuOpen = false;
  if (screen == SCREEN_QUICK && r.kind != BTN_QUICK) screen = quickFrom;
  switch (r.kind) {
    case BTN_MENU: return okMenuShow();
    case BTN_OFF:
      if (btnNotNow()) return;
      return turnOff();
    case BTN_SLEEP:
      if (btnNotNow() || timerKeepsAwake()) return;
      return deepSleep();
    case BTN_VOICE: return from == BTN_FROM_HOLD_OK ? voiceNote() : voiceNote(true, true);  // held: until it's let go
    case BTN_REFRESH: return btnRefresh();
    case BTN_CLEAN: return render(true);
    case BTN_HOME: return goHome();
    case BTN_QUICK: return openQuick();
    case BTN_LOCK:
      lockNow();
      return render(false);
    case BTN_APP: {
      int a = appById(r.app);
      if (a >= 0) return openApp(a);
      return render(false);
    }
    default: return render(false);
  }
}

// ---- Settings > Buttons

// The menu as chosen (no check of what can run): Turn off first if missing, at most four.
static int btnMenuChosen(BtnRef out[BTN_MENU_MAX]) { return btnMenuResolve(cfg::str("buttons.menu").c_str(), nullptr, nullptr, out); }

static String btnMenuSummary() {
  BtnRef m[BTN_MENU_MAX];
  int n = btnMenu(m);
  String s;
  for (int i = 0; i < n; i++) s += (i ? ", " : "") + btnName(m[i]);
  return s;
}

static void btnSettingsRows(std::vector<ListRow> &rows) {
  auto add = [&](int kind, int id, int icon, String title, String summary, bool on = false, bool dim = false) {
    rows.push_back({kind, id, icon, title, summary, on, dim});
  };
  bool keep = cfg::str("buttons.off_screen") == "screen";
  switch (settingsPage) {
    case SP_BUTTONS:
      add(ROW_BACK, -1, -1, T(S_SET_BUTTONS), "");
      add(ROW_LINK, BTN_ROW_HOLD_OK, -1, T(S_SET_HOLD_OK), btnName(btnHoldOk()));
      add(ROW_LINK, BTN_ROW_MENU, -1, T(S_OKM_TITLE), btnMenuSummary());
      add(ROW_LINK, BTN_ROW_UPDOWN, -1, T(S_BTN_UPDOWN), btnName(btnHoldUpDown()));
      add(ROW_LINK, SP_BTN_OFF_SCREEN, -1, T(S_BTN_OFF_SCREEN), T(keep ? S_BTN_OFF_KEEP : S_BTN_OFF_LOGO));
      add(ROW_INFO, -1, -1, "", T(S_HOLD_OK_NOTE));
      return;
    case SP_BTN_OFF_SCREEN:
      add(ROW_BACK, -1, -1, T(S_BTN_OFF_SCREEN), "");
      add(ROW_RADIO, 0, -1, T(S_BTN_OFF_LOGO), T(S_BTN_OFF_LOGO_HINT), !keep);
      add(ROW_RADIO, 1, -1, T(S_BTN_OFF_KEEP), T(S_BTN_OFF_KEEP_HINT), keep);
      return;
    default: return;
  }
}

static bool btnSettingsPage(int page) { return page == SP_BUTTONS || page == SP_BTN_OFF_SCREEN; }

// Screen when off: one of its two.
static void btnSettingsTap(const ListRow &r) {
  if (settingsPage != SP_BTN_OFF_SCREEN) return;
  btnSet("buttons.off_screen", BTN_OFF_SCREENS[r.id == 1]);
  settingsOpenPage(SP_BUTTONS);
}

// ---- the chooser: a card over the Buttons page, drawn as the OK menu is
// Every action on one screen as a one-line chip, and Apps › for the apps on Home, ten at
// a time. For Hold OK and Hold UP + DOWN it sets the key; for the OK menu (its card in edit
// mode, sticky-os.ino) one tile, with No tile, and a badge on an action that's in another
// tile (choosing it swaps the two). UP / DOWN move the ring, OK chooses, a tap outside closes.

enum PickFor : uint8_t { PICK_HOLD_OK, PICK_UPDOWN, PICK_TILE };
static const int PICK_PAGE = 10;  // chips on the card: 2 x 5, or 1 x 10 in portrait
static uint8_t pickFor;
static bool pickApps;  // the apps level
static int pickPage;   // its page
static int pickSel;    // the ring: -1 the ‹ (apps level), 0.. a chip, the chips' count Cancel
static int pickSlot;   // PICK_TILE: which tile, 0..3 (okMenuHave: a new one)

// The apps a key can open: the ones on Home (a hidden one couldn't run).
static std::vector<BtnRef> pickAppRefs() {
  std::vector<BtnRef> out;
  for (int a : homeApps()) {
    BtnRef r;
    r.kind = BTN_APP;
    snprintf(r.app, sizeof r.app, "%s", appIdOf(a));
    if (r.app[0]) out.push_back(r);
  }
  return out;
}

static int pickPages() { return max(1, ((int)pickAppRefs().size() + PICK_PAGE - 1) / PICK_PAGE); }

// What's on the card now.
static std::vector<PickItem> pickItems() {
  std::vector<PickItem> out;
  if (pickApps) {
    std::vector<BtnRef> apps = pickAppRefs();
    for (int i = pickPage * PICK_PAGE; i < (int)apps.size() && i < (pickPage + 1) * PICK_PAGE; i++) out.push_back({PI_ACTION, apps[i]});
    return out;
  }
  for (int k = pickFor == PICK_TILE ? BTN_SLEEP : BTN_MENU; k < BTN_APP; k++) {  // a tile: not the menu, and Turn off stays where it is
    PickItem it{PI_ACTION, BtnRef()};
    it.ref.kind = (BtnKind)k;
    out.push_back(it);
  }
  out.push_back({PI_APPS, BtnRef()});
  if (pickFor == PICK_TILE) out.push_back({PI_NONE, BtnRef()});
  return out;
}

// The choice now: the key as stored (one that can't run here is still the one chosen), or the tile. False: none (a new tile).
static bool pickNow(BtnRef &r) {
  if (pickFor == PICK_TILE) {
    if (pickSlot >= okMenuHave) return false;
    r = okMenuTiles[pickSlot];
    return true;
  }
  bool ok = pickFor == PICK_HOLD_OK;
  if (!btnParse((ok ? btnHoldOkValue() : cfg::str("buttons.hold_updown")).c_str(), r))
    btnParse(ok ? BTN_DEF_HOLD_OK : BTN_DEF_HOLD_UPDOWN, r);
  return true;
}

// The OK menu's tile an action is in (1..4), other than the one being chosen; 0: none.
static int pickBadge(const BtnRef &r) {
  if (pickFor != PICK_TILE) return 0;
  for (int j = 0; j < okMenuHave; j++)
    if (j != pickSlot && okMenuTiles[j] == r) return j + 1;
  return 0;
}

static bool pickIsNow(const PickItem &it) {
  BtnRef now;
  if (!pickNow(now)) return false;
  if (it.kind == PI_APPS) return now.kind == BTN_APP;
  return it.kind == PI_ACTION && it.ref == now;
}

static void pickCard(int &cx, int &cy, int &cw, int &ch) {
  if (TALL) cx = 14, cy = 62, cw = W - 28, ch = H - 84;
  else cx = 28, cy = 54, cw = W - 56, ch = H - 62;
}

static int pickCancelW() { return max(130, textW(&FreeSansBold12pt7b, T(S_KB_CANCEL)) + 44); }

// Where chip i is (n: Cancel; -1: the ‹ and the title, apps level).
static void pickBox(int i, int n, int &x, int &y, int &w, int &h) {
  int cx, cy, cw, ch;
  pickCard(cx, cy, cw, ch);
  int pad = TALL ? 20 : 26, cols = TALL ? 1 : 2, chipH = TALL ? 48 : 54, gap = TALL ? 6 : 10, top = cy + 68;
  if (i < 0) {
    x = cx + pad - 8, y = cy + 14, h = 40;
    w = 34 + textW(&FreeSansBold12pt7b, T(S_BTN_APPS)) + 16;
  } else if (i == n) {
    w = pickCancelW(), h = TALL ? 44 : 42;
    if (TALL) x = cx + (cw - w) / 2, y = top + PICK_PAGE * (chipH + gap) + 8;
    else x = cx + cw - pad - w, y = cy + 12;
  } else {
    w = (cw - 2 * pad - (cols - 1) * 16) / cols, h = chipH;
    x = cx + pad + (i % cols) * (w + 16), y = top + (i / cols) * (chipH + gap);
  }
}

static void pickTick(int right, int cy, uint16_t c) {
  for (int k = -2; k <= 1; k++) {
    canvas->drawLine(right - 18, cy + k, right - 10, cy + 8 + k, c);
    canvas->drawLine(right - 10, cy + 8 + k, right + 2, cy - 8 + k, c);
  }
}

static void pickChip(int x, int y, int w, int h, const PickItem &it, bool ringed) {
  const int r = 14;
  int cy = y + h / 2;
  bool chosen = pickIsNow(it);
  StrId why;
  bool dim = it.kind == PI_ACTION && !btnCanRun(it.ref, &why);
  int badge = it.kind == PI_ACTION ? pickBadge(it.ref) : 0;
  if (ringed) cardRing(x, y, w, h, r, 6, 3);
  if (dim && !chosen) dottedBox(x, y, w, h, r);
  else if (!chosen) {
    canvas->drawRoundRect(x, y, w, h, r, INK);
    canvas->drawRoundRect(x + 1, y + 1, w - 2, h - 2, r - 1, INK);
  }
  if (it.kind == PI_APPS)  // nine little squares
    for (int i = 0; i < 9; i++) canvas->fillRect(x + 19 + i % 3 * 10, cy - 13 + i / 3 * 10, 7, 7, INK);
  else if (it.kind == PI_NONE) {  // a circle, struck through
    ring(x + 32, cy, 12, 3);
    for (int k = -1; k <= 1; k++) canvas->drawLine(x + 24 + k, cy + 8, x + 40 + k, cy - 8, INK);
  } else
    actionIcon(it.ref, x + 32, cy);
  const GFXfont *f = dim ? &FreeSans12pt7b : &FreeSansBold12pt7b;
  int right = x + w - (chosen || badge || it.kind == PI_APPS ? 46 : 12);
  String name = it.kind == PI_APPS ? T(S_BTN_APPS) : it.kind == PI_NONE ? T(S_BTN_NO_TILE) : btnName(it.ref);
  text(x + 62, cy + 8, f, fitted(f, name, right - x - 62).c_str());
  BtnRef now;
  if (it.kind == PI_APPS && chosen && pickNow(now)) {  // "Apps   Weather"
    int vx = x + 62 + textW(f, name.c_str()) + 14;
    if (right - vx > 30) text(vx, cy + 8, &FreeSans12pt7b, fitted(&FreeSans12pt7b, btnName(now), right - vx).c_str());
  }
  if (dim) faintArea(x + 14, y + 8, 40, h - 16);
  if (it.kind == PI_APPS) chevron(x + w - 12, cy);
  else if (chosen) pickTick(x + w - 18, cy, INK);
  if (badge) {
    canvas->fillCircle(x + w - 26, cy, 13, INK);
    canvas->setTextColor(PAPER);
    char num[4];
    snprintf(num, sizeof num, "%d", badge);
    textCentre(x + w - 26, cy + 6, &FreeSansBold9pt7b, num);
    canvas->setTextColor(INK);
  }
  if (chosen) invertRound(x, y, w, h, r);  // the choice: white on black
}

// The footer: what the ringed chip does, or why it can't; on Cancel, the keys; the apps' pages.
static String pickFooter(const std::vector<PickItem> &items) {
  int n = items.size();
  String foot = T(S_OKM_KEYS);
  if (pickSel >= 0 && pickSel < n) {
    const PickItem &it = items[pickSel];
    StrId why;
    BtnRef app;
    app.kind = BTN_APP;
    if (it.kind == PI_NONE) foot = T(S_BTN_MENU_NOTE);
    else if (it.kind == PI_APPS) foot = btnHint(app);
    else if (!btnCanRun(it.ref, &why)) foot = T(why);
    else if (pickBadge(it.ref)) return TF(S_BTN_SWAPS, pickBadge(it.ref));
    else foot = btnHint(it.ref);
  }
  int pages = pickPages();
  if (pickApps && pages > 1) {
    char where[80];
    snprintf(where, sizeof where, "%d / %d   %s", pickPage + 1, pages, T(pickPage + 1 < pages ? S_LIST_MORE : S_LIST_BACK));
    foot = where;
  }
  return foot;
}

static void drawPicker() {
  int cx, cy, cw, ch, pad = TALL ? 20 : 26;
  pickCard(cx, cy, cw, ch);
  cardOnTop(cx, cy, cw, ch);
  canvas->setTextColor(INK);
  std::vector<PickItem> items = pickItems();
  int n = items.size(), x, y, w, h;
  for (int i = 0; i < n; i++) {
    pickBox(i, n, x, y, w, h);
    pickChip(x, y, w, h, items[i], i == pickSel);
  }
  pickBox(n, n, x, y, w, h);  // Cancel
  if (pickSel == n) cardRing(x, y, w, h, 21, 6, 4);
  canvas->drawRoundRect(x, y, w, h, 21, INK);
  canvas->drawRoundRect(x + 1, y + 1, w - 2, h - 2, 20, INK);
  textCentre(x + w / 2, y + h / 2 + 8, &FreeSansBold12pt7b, T(S_KB_CANCEL));
  int tx = cx + pad, room = (TALL ? cx + cw - pad : x - 16) - tx;
  String title = pickApps ? T(S_BTN_APPS) : pickFor == PICK_TILE ? TF(S_BTN_TILE, pickSlot + 1)
                                                                  : T(pickFor == PICK_HOLD_OK ? S_SET_HOLD_OK : S_BTN_UPDOWN);
  if (pickApps) {  // ‹ Apps: back to the actions
    thickLine(tx + 10, cy + 25, tx + 2, cy + 33, 3);
    thickLine(tx + 2, cy + 33, tx + 10, cy + 41, 3);
    if (pickSel < 0) {
      pickBox(-1, n, x, y, w, h);
      cardRing(x, y, w, h, 14, 4, 3);
    }
    tx += 26, room -= 26;
  }
  text(tx, cy + 40, &FreeSansBold12pt7b, fitted(&FreeSansBold12pt7b, title, room).c_str());
  textCentre(cx + cw / 2, cy + ch - 16, &FreeSans9pt7b, fitted(&FreeSans9pt7b, pickFooter(items), cw - 40).c_str());
}

// The apps level, on the page with the app chosen (ringed), or the first.
static void pickShowApps() {
  pickApps = true;
  pickPage = 0, pickSel = 0;
  BtnRef now;
  if (pickNow(now) && now.kind == BTN_APP) {
    std::vector<BtnRef> apps = pickAppRefs();
    for (int i = 0; i < (int)apps.size(); i++)
      if (apps[i] == now) pickPage = i / PICK_PAGE, pickSel = i % PICK_PAGE;
  }
}

// The actions level, the ring on the choice now (or the first).
static void pickShowActions() {
  pickApps = false;
  pickSel = 0;
  std::vector<PickItem> items = pickItems();
  for (int i = 0; i < (int)items.size(); i++)
    if (pickIsNow(items[i])) pickSel = i;
}

static void pickOpenFor(uint8_t which) {
  pickFor = which;
  pickOpen = true;
  pickAt = millis();
  pickShowActions();
  Serial.printf("screen: Settings > Buttons, choosing %s\n", which == PICK_HOLD_OK ? "Hold OK" : which == PICK_UPDOWN ? "Hold UP + DOWN" : "a tile");
  render(false);
}

static void pickOpenTile(int slot) {
  if (!okMenuEdit || slot < 0 || slot >= okMenuN) return;
  pickSlot = slot;
  pickOpenFor(PICK_TILE);
}

// Settings > Buttons: Hold OK and Hold UP + DOWN open the chooser, the OK menu its card in edit mode.
static bool btnSettingsLink(int id) {
  if (id == BTN_ROW_HOLD_OK || id == BTN_ROW_UPDOWN) return pickOpenFor(id == BTN_ROW_HOLD_OK ? PICK_HOLD_OK : PICK_UPDOWN), true;
  if (id == BTN_ROW_MENU) return okMenuEditOpen(-1), true;
  return false;
}

static void pickDrop() {
  pickOpen = false;
  if (okMenuEdit) okMenuOpen = okMenuEdit = false;
}

// Cancel, or a tap outside: back to the OK menu's card (a tile), or to the page.
static void pickClose() {
  pickOpen = false;
  if (pickFor == PICK_TILE && okMenuEdit) return okMenuEditOpen(pickSlot);
  render(false);
}

// buttons.menu with tile pickSlot as `ref` (null: no tile), saved at once; then the OK menu's card again.
static void pickSetTile(const BtnRef *ref) {
  BtnRef m[BTN_MENU_MAX];
  int n = okMenuHave;
  for (int i = 0; i < n; i++) m[i] = okMenuTiles[i];
  if (!btnMenuSet(m, n, pickSlot, ref)) return beep(1300, 60);
  char v[200];
  btnSet("buttons.menu", btnMenuJoin(m, n, v, sizeof v));
  pickOpen = false;
  okMenuEditOpen(min(pickSlot, n));
}

static void pickChoose() {
  pickAt = millis();
  std::vector<PickItem> items = pickItems();
  int n = items.size();
  if (pickSel == n) return pickClose();
  if (pickSel < 0) {  // ‹: the actions, the ring on Apps
    pickShowActions();
    items = pickItems();
    for (int i = 0; i < (int)items.size(); i++)
      if (items[i].kind == PI_APPS) pickSel = i;
    return render(false);
  }
  const PickItem &it = items[pickSel];
  if (it.kind == PI_APPS) return pickShowApps(), render(false);
  if (it.kind == PI_NONE) return pickSetTile(nullptr);
  if (!btnCanRun(it.ref)) {  // faint: a beep, and the footer says why
    beep(1300, 60);
    return render(false);
  }
  if (pickFor == PICK_TILE) return pickSetTile(&it.ref);
  char id[48];
  btnSet(pickFor == PICK_HOLD_OK ? "buttons.hold_ok" : "buttons.hold_updown", btnId(it.ref, id, sizeof id));
  pickOpen = false;
  render(false);
}

static void pickTap(int x, int y) {
  pickAt = millis();
  int n = pickItems().size(), bx, by, w, h;
  for (int i = pickApps ? -1 : 0; i <= n; i++) {
    pickBox(i, n, bx, by, w, h);
    if (x >= bx && x < bx + w && y >= by && y < by + h) {
      pickSel = i;
      return pickChoose();
    }
  }
  int cx, cy, cw, ch;
  pickCard(cx, cy, cw, ch);
  if (x < cx || x >= cx + cw || y < cy || y >= cy + ch) pickClose();  // outside the card
}

// UP / DOWN: the chips in reading order, then Cancel, around again; on the apps level the ‹
// too, and past a page's last chip the next page's first.
static void pickMove(int move) {
  pickAt = millis();
  int lo = pickApps ? -1 : 0, pages = pickApps ? pickPages() : 1;
  for (int step = 0; step < abs(move); step++) {
    int n = pickItems().size();
    if (move > 0) {
      if (pickApps && pickSel == n - 1 && pickPage + 1 < pages) pickPage++, pickSel = 0;
      else pickSel = pickSel + 1 > n ? lo : pickSel + 1;
    } else {
      if (pickApps && pickSel == 0 && pickPage > 0) pickPage--, pickSel = (int)pickItems().size() - 1;
      else pickSel = pickSel - 1 < lo ? n : pickSel - 1;
    }
  }
  render(false);
}

// Up and down turn the apps' pages; the rest is taken for a sloppy tap and does nothing.
static void pickSwipe(int dx, int dy) {
  pickAt = millis();
  if (!pickApps || abs(dy) <= abs(dx)) return;
  int pages = pickPages(), to = constrain(pickPage + (dy < 0 ? 1 : -1), 0, pages - 1);
  if (to == pickPage) return;
  pickPage = to;
  pickSel = 0;
  render(false);
}
