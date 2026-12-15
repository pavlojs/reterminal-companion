#include "buttons_core.h"
#include <string.h>
#include <stdio.h>

bool operator==(const BtnRef &a, const BtnRef &b) { return a.kind == b.kind && (a.kind != BTN_APP || !strcmp(a.app, b.app)); }

// An app's id: letters, digits, - _ and . (package ids are "calc", "clujbus"; built-in ones "weather").
static bool appIdChar(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
}

bool btnParse(const char *s, BtnRef &out, int n) {
  if (!s) return false;
  if (n < 0) n = strlen(s);
  for (int k = 0; k < BTN_APP; k++)
    if ((int)strlen(BTN_IDS[k]) == n && !strncmp(s, BTN_IDS[k], n)) {
      out = BtnRef();
      out.kind = (BtnKind)k;
      return true;
    }
  if (n <= 4 || n - 4 > BTN_APP_ID_MAX || strncmp(s, "app:", 4)) return false;
  for (int i = 4; i < n; i++)
    if (!appIdChar(s[i])) return false;
  out = BtnRef();
  out.kind = BTN_APP;
  memcpy(out.app, s + 4, n - 4);
  out.app[n - 4] = 0;
  return true;
}

const char *btnId(const BtnRef &r, char *buf, size_t size) {
  if (r.kind == BTN_APP) snprintf(buf, size, "app:%s", r.app);
  else snprintf(buf, size, "%s", BTN_IDS[r.kind < BTN_KIND_COUNT ? r.kind : 0]);
  return buf;
}

bool btnValidAction(const char *v) {
  BtnRef r;
  return btnParse(v, r);
}

bool btnValidOffScreen(const char *v) {
  for (const char *s : BTN_OFF_SCREENS)
    if (v && !strcmp(v, s)) return true;
  return false;
}

// Calls each(start, length) for every comma-separated part (spaces around it trimmed).
template <typename Each>
static void eachPart(const char *v, Each each) {
  const char *p = v;
  while (true) {
    const char *e = strchr(p, ',');
    if (!e) e = p + strlen(p);
    const char *a = p, *b = e;
    while (a < b && *a == ' ') a++;
    while (b > a && b[-1] == ' ') b--;
    if (!each(a, (int)(b - a))) return;
    if (!*e) return;
    p = e + 1;
  }
}

bool btnValidMenu(const char *v, char *err, size_t errSize) {
  if (!v || !*v) return snprintf(err, errSize, "buttons.menu: at least one action"), false;
  BtnRef seen[BTN_MENU_MAX];
  int n = 0;
  bool ok = true;
  eachPart(v, [&](const char *s, int len) {
    BtnRef r;
    int shown = len > 40 ? 40 : len;
    if (!btnParse(s, r, len)) snprintf(err, errSize, "buttons.menu: \"%.*s\" isn't an action", shown, s);
    else if (r.kind == BTN_MENU) snprintf(err, errSize, "buttons.menu: the menu can't be one of its tiles");
    else if (n == BTN_MENU_MAX) snprintf(err, errSize, "buttons.menu: at most %d", BTN_MENU_MAX);
    else {
      for (int i = 0; i < n; i++)
        if (seen[i] == r) {
          snprintf(err, errSize, "buttons.menu: \"%.*s\" twice", shown, s);
          return ok = false;
        }
      seen[n++] = r;
      return true;
    }
    return ok = false;
  });
  return ok;
}

bool btnResolveAction(const char *v, const char *def, BtnAvail avail, void *ctx, BtnRef &out) {
  if (v && btnParse(v, out) && (!avail || avail(out, ctx))) return true;
  if (!btnParse(def, out)) out = BtnRef();  // the default is always an id; the menu if not
  return false;
}

int btnMenuResolve(const char *v, BtnAvail avail, void *ctx, BtnRef out[BTN_MENU_MAX], int *dropped) {
  int n = 0, lost = 0;
  bool hasOff = false;
  BtnRef all[16];  // what's listed, in order, before Turn off goes in
  int m = 0;
  eachPart(v ? v : "", [&](const char *s, int len) {
    BtnRef r;
    if (!len) return true;
    if (!btnParse(s, r, len) || r.kind == BTN_MENU) return lost++, true;
    if (avail && !avail(r, ctx)) {
      lost++;
      if (r.kind != BTN_VOICE) return true;
      r = BtnRef();
      r.kind = BTN_CLEAN;
      if (avail && !avail(r, ctx)) return true;
    }
    for (int i = 0; i < m; i++)
      if (all[i] == r) return lost++, true;
    if (m == 16) return lost++, false;
    if (r.kind == BTN_OFF) hasOff = true;
    all[m++] = r;
    return true;
  });
  if (!hasOff) {
    out[n] = BtnRef();
    out[n++].kind = BTN_OFF;
  }
  for (int i = 0; i < m; i++) {
    if (n == BTN_MENU_MAX) {
      lost += m - i;
      break;
    }
    out[n++] = all[i];
  }
  if (dropped) *dropped = lost + !hasOff;
  return n;
}

bool btnMenuSet(BtnRef m[BTN_MENU_MAX], int &n, int slot, const BtnRef *ref) {
  if (n < 0 || n > BTN_MENU_MAX || slot < 0 || slot > n || slot == BTN_MENU_MAX) return false;
  if (ref && ref->kind >= BTN_KIND_COUNT) return false;
  if (ref && ref->kind == BTN_MENU) return false;  // the menu isn't one of its own tiles
  BtnRef t[BTN_MENU_MAX];
  int k = n, at = -1;
  for (int i = 0; i < n; i++) t[i] = m[i];
  for (int i = 0; ref && i < k; i++)
    if (t[i] == *ref) at = i;
  if (!ref) {  // no tile: it goes
    if (slot == k) return true;
    for (int i = slot; i + 1 < k; i++) t[i] = t[i + 1];
    k--;
  } else if (at == slot) {
    return true;
  } else if (at < 0) {  // not in the menu: in this tile
    t[slot] = *ref;
    if (slot == k) k++;
  } else if (slot == k) {  // in another, and this one is new: it moves to the end
    for (int i = at; i + 1 < k; i++) t[i] = t[i + 1];
    t[k - 1] = *ref;
  } else {  // in another: the two swap
    BtnRef s = t[slot];
    t[slot] = t[at];
    t[at] = s;
  }
  bool off = false;
  for (int i = 0; i < k; i++) off |= t[i].kind == BTN_OFF;
  if (!off) return false;
  for (int i = 0; i < k; i++) m[i] = t[i];
  n = k;
  return true;
}

const char *btnMenuJoin(const BtnRef *m, int n, char *buf, size_t size) {
  size_t at = 0;
  if (size) buf[0] = 0;
  for (int i = 0; i < n && at < size; i++) {
    char id[48];
    int w = snprintf(buf + at, size - at, "%s%s", i ? "," : "", btnId(m[i], id, sizeof id));
    if (w < 0) break;
    at += w;
  }
  return buf;
}

const char *btnMigrateHoldOk(int pref) { return pref == 1 ? "off" : pref == 2 ? "voice" : "menu"; }

const char *btnHoldOkUnset(bool aiKey) { return aiKey ? "voice" : "menu"; }
