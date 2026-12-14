#include "web.h"

#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <string>
#include <vector>

#include "card.h"
#include "ebook.h"
#include "esp_random.h"
#include "esp_vfs_fat.h"
#include "i18n.h"
#include "net.h"
#include "notes.h"
#include "webtext.h"

static WebServer *server;     // only while the page runs
static char code[7];          // the 6 digits on the board's screen
static char session[33];      // the signed-in browsers' cookie; "" before the first sign-in
static int wrongTries;
static bool redraw;           // a new code: the board's screen shows it
static uint32_t lastHit;
static String boardName, flash;
static std::string mdnsHost;
static std::string askedBook;  // a book's delete asked once: a second, within two minutes, deletes it
static uint32_t askedAt;
static bool askFresh() { return askedBook.size() && millis() - askedAt < 120000; }

// The upload under way: one file at a time, to a hidden name in the books
// folder, then probed for its author and title and moved to its place.
static FILE *upFile;
static std::string upRoot, upTemp, upName;
static bool upAllowed;
static std::vector<std::string> upSaved, upErrors;

static void newCode() {
  snprintf(code, sizeof code, "%06lu", (unsigned long)(esp_random() % 1000000));
  wrongTries = 0;
}

String webCode() { return code[0] ? String(code).substring(0, 3) + " " + String(code).substring(3) : String(); }
String webMdnsHost() { return mdnsHost.c_str(); }
bool webRunning() { return server != nullptr; }
uint32_t webLastHit() { return lastHit; }

// ---------------------------------------------------------------- the checks

static std::string arg(const char *name) { return server->arg(name).c_str(); }
static std::string header(const char *name) { return server->header(name).c_str(); }

static void redirect(const char *where) {
  server->sendHeader("Location", where);
  server->send(303, "text/plain", "");
}

// Every request: addressed to this board by its address or its own name (a
// name some other site rebound to the board's address is turned away).
static bool hostOk() {
  lastHit = millis();
  if (webHostIsBoard(server->hostHeader().c_str(), WiFi.localIP().toString().c_str(), mdnsHost)) return true;
  server->send(421, "text/plain", "Not this board");
  return false;
}
static bool sameOrigin() { return webSameOrigin(header("Origin"), header("Referer"), server->hostHeader().c_str()); }
static bool signedIn() { return session[0] && webSameSecret(webCookie(header("Cookie"), "s"), session); }

// A change: addressed to the board, sent from the page itself, signed in.
static bool changeOk() {
  if (!hostOk()) return false;
  if (sameOrigin() && signedIn()) return true;
  server->send(403, "text/plain", "Not allowed");
  return false;
}

// ---------------------------------------------------------------- the page

// A page goes out in pieces as it's written: a long list never sits whole in memory.
struct Out {
  String buf;
  void begin() {
    server->sendHeader("Cache-Control", "no-store");
    server->sendHeader("X-Content-Type-Options", "nosniff");
    server->sendHeader("X-Frame-Options", "DENY");
    server->sendHeader("Referrer-Policy", "same-origin");
    server->sendHeader("Content-Security-Policy",
                       "default-src 'none'; style-src 'unsafe-inline'; form-action 'self'; frame-ancestors 'none'; base-uri 'none'");
    server->setContentLength(CONTENT_LENGTH_UNKNOWN);
    server->send(200, "text/html; charset=utf-8", "");
    buf.reserve(2048);
  }
  Out &operator<<(const String &s) {
    buf += s;
    if (buf.length() > 1500) flush();
    return *this;
  }
  Out &operator<<(const char *s) { return *this << String(s); }
  Out &operator<<(const std::string &s) { return *this << String(s.c_str()); }
  void flush() {
    if (buf.length()) server->sendContent(buf);
    buf = "";
  }
  void end() {
    flush();
    server->sendContent("");
  }
};

static String esc(const String &s) { return webHtml(s.c_str()).c_str(); }

static const char *CSS =
    "body{font:16px/1.45 system-ui,-apple-system,'Segoe UI',sans-serif;margin:0;background:#f6f6f4;color:#1b1b1b}"
    "main{max-width:760px;margin:0 auto;padding:16px}h1{font-size:22px;margin:8px 0 16px}"
    "h2{font-size:18px;margin:26px 0 10px}section{background:#fff;border:1px solid #ddd;border-radius:12px;padding:4px 16px 16px;margin-bottom:16px}"
    "ul{list-style:none;padding:0;margin:0}li{display:flex;gap:8px;align-items:center;padding:6px 0;border-bottom:1px solid #eee}"
    "li form{display:flex;gap:6px;align-items:center;margin:0}li .edit{flex:1}li .edit input{flex:1;min-width:0}"
    "input[type=text],input:not([type]){font:inherit;padding:7px 9px;border:1px solid #bbb;border-radius:8px}"
    "button{font:inherit;padding:7px 12px;border:1px solid #999;border-radius:8px;background:#fff;cursor:pointer}"
    "button.main{background:#1b1b1b;color:#fff;border-color:#1b1b1b}button.del{color:#a11}"
    ".tick button{padding:2px 8px;font-size:20px}.done input{text-decoration:line-through;color:#777}"
    ".flash{background:#fff7d6;border:1px solid #e6cf73;border-radius:10px;padding:10px 12px;margin-bottom:14px}"
    ".row{display:flex;gap:8px;align-items:center;flex-wrap:wrap}.hint{color:#666;font-size:14px}.size{color:#777;font-size:14px;white-space:nowrap}"
    ".book{flex:1;word-break:break-word}";

static void pageTop(Out &o) {
  o.begin();
  o << "<!doctype html><html lang=" << LANGS[i18nLang()].code << "><head><meta charset=utf-8>"
    << "<meta name=viewport content='width=device-width,initial-scale=1'><title>" << esc(boardName) << "</title><style>"
    << CSS << "</style></head><body><main><h1>" << esc(boardName) << "</h1>";
  if (flash.length()) o << "<div class=flash>" << esc(flash) << "</div>";
  flash = "";
}

static void pageEnd(Out &o) {
  o << "<p class=hint>" << esc(T(S_W_WHILE_OPEN)) << "</p></main></body></html>";
  o.end();
}

static void pageSignIn() {
  Out o;
  pageTop(o);
  o << "<section><form method=post action=/login><h2>" << esc(T(S_W_SIGN_IN)) << "</h2><div class=row>"
    << "<input name=code inputmode=numeric autocomplete=one-time-code maxlength=7 required autofocus aria-label='"
    << esc(T(S_WEB_CODE)) << "'><button class=main>" << esc(T(S_OPEN)) << "</button></div></form></section>";
  pageEnd(o);
}

// ---------------------------------------------------------------- books on the card

// The card's books folder, as the library finds it: "books" in any case, or
// "ebooks". Made as "books" when `make` and there's none. "" without one.
static std::string booksRoot(bool make) {
  std::string found;
  if (DIR *d = opendir(CARD_ROOT)) {
    while (dirent *e = readdir(d)) {
      std::string n = e->d_name, l = n;
      for (char &c : l) c = (char)tolower((unsigned char)c);
      if (e->d_type == DT_DIR && (l == "books" || l == "ebooks") && (found.empty() || l == "books")) found = n;
    }
    closedir(d);
  }
  if (found.empty()) {
    if (!make) return "";
    found = "books";
    mkdir((std::string(CARD_ROOT) + "/" + found).c_str(), 0775);
  }
  return std::string(CARD_ROOT) + "/" + found;
}

struct BookFile {
  std::string rel;
  long size;
};

// The books under the folder and two levels of folders below it, as the
// library reads them (books/Author/Title/book.epub, as Calibre lays them out).
static void listBooks(const std::string &root, const std::string &rel, int depth, std::vector<BookFile> &out) {
  DIR *d = opendir((rel.empty() ? root : root + "/" + rel).c_str());
  if (!d) return;
  while (dirent *e = readdir(d)) {
    std::string n = e->d_name;
    if (n.empty() || n[0] == '.' || n == "System Volume Information" || n == "__MACOSX" || out.size() >= 400) continue;
    std::string r = rel.empty() ? n : rel + "/" + n;
    if (e->d_type == DT_DIR) {
      if (depth < 2) listBooks(root, r, depth + 1, out);
    } else if (bookFormatOfName(n.c_str()) != BF_UNKNOWN) {
      struct stat st;
      out.push_back({r, stat((root + "/" + r).c_str(), &st) == 0 ? (long)st.st_size : 0L});
    }
  }
  closedir(d);
}

static String sizeText(long bytes) {
  char s[16];
  if (bytes >= 1024L * 1024) snprintf(s, sizeof s, "%.1f MB", bytes / 1048576.0);
  else snprintf(s, sizeof s, "%ld KB", (bytes + 1023) / 1024);
  return s;
}

// ---------------------------------------------------------------- the main page

static void pageMain() {
  Out o;
  pageTop(o);
  // The notes: a task's tick, its text to change, and delete; a new one at the top.
  uint32_t gen = notesGen();
  String g = "<input type=hidden name=g value=" + String((unsigned long)gen) + ">";
  o << "<section id=notes><h2>" << esc(T(S_APP_NOTES)) << "</h2><form method=post action=/note class=row>" << g
    << "<input type=hidden name=a value=add><input name=t maxlength=300 required style='flex:1' aria-label='"
    << esc(T(S_W_ADD)) << "'><label><input type=checkbox name=task value=1> " << esc(T(S_W_AS_TASK))
    << "</label><button class=main>" << esc(T(S_W_ADD)) << "</button></form><ul>";
  std::vector<NoteItem> &items = notesItems();
  for (size_t i = 0; i < items.size(); i++) {
    const NoteItem &it = items[i];
    String id = g + "<input type=hidden name=i value=" + String((unsigned)i) + ">";
    o << "<li>";
    if (it.task)
      o << "<form method=post action=/note class=tick>" << id << "<button name=a value=toggle aria-label='"
        << esc(T(S_W_TICK)) << "'>" << (it.done ? "&#9745;" : "&#9744;") << "</button></form>";
    o << "<form method=post action=/note class='edit" << (it.task && it.done ? " done" : "") << "'>" << id
      << "<input name=t maxlength=300 required value='" << esc(it.text) << "'><button name=a value=save>"
      << esc(T(S_W_SAVE)) << "</button><button name=a value=delete class=del>" << esc(T(S_NOTE_DELETE))
      << "</button></form></li>";
  }
  o << "</ul><p><a href=/notes.md>" << esc(T(S_W_MARKDOWN)) << "</a></p></section>";

  // The books: send from the computer (the board files each under its author), the list, delete.
  o << "<section id=books><h2>" << esc(T(S_APP_BOOKS)) << "</h2>";
  if (!cardMount()) {
    o << "<p>" << esc(T(S_W_NO_CARD)) << "</p>";
  } else {
    o << "<form method=post action=/upload enctype=multipart/form-data class=row><input type=file name=f multiple required "
         "accept='.epub,.mobi,.azw3,.azw,.prc,.fb2,.pdf,.txt,.md,.html,.htm'><button class=main>"
      << esc(T(S_W_UPLOAD)) << "</button></form><p class=hint>" << esc(T(S_W_UPLOAD_HINT)) << "</p>";
    if (askFresh())
      o << "<form method=post action=/book class='row flash'><input type=hidden name=p value='" << webHtml(askedBook)
        << "'><span class=book>" << esc(TF(S_W_DELETE_ASK, askedBook.c_str())) << "</span><button name=a value=delete class=del>"
        << esc(T(S_W_DELETE_SURE)) << "</button></form>";
    std::vector<BookFile> books;
    std::string root = booksRoot(false);
    if (root.size()) listBooks(root, "", 0, books);
    std::sort(books.begin(), books.end(), [](const BookFile &a, const BookFile &b) { return strcasecmp(a.rel.c_str(), b.rel.c_str()) < 0; });
    if (books.empty()) o << "<p>" << esc(T(S_W_NO_BOOKS)) << "</p>";
    o << "<ul>";
    for (const BookFile &b : books)
      o << "<li><form method=post action=/book class=row style='flex:1'><input type=hidden name=p value='" << webHtml(b.rel)
        << "'><span class=book>" << webHtml(b.rel) << "</span><span class=size>" << sizeText(b.size)
        << "</span><button name=a value=ask class=del>" << esc(T(S_NOTE_DELETE)) << "</button></form></li>";
    o << "</ul>";
  }
  o << "</section>";
  pageEnd(o);
}

static void handleRoot() {
  if (!hostOk()) return;
  if (signedIn()) pageMain();
  else pageSignIn();
}

static void handleLogin() {
  if (!hostOk()) return;
  if (!sameOrigin()) {
    server->send(403, "text/plain", "Not allowed");
    return;
  }
  std::string given;
  for (char c : arg("code"))
    if (isdigit((unsigned char)c)) given += c;
  if (code[0] && webSameSecret(given, code)) {
    if (!session[0]) {
      uint8_t r[16];
      esp_fill_random(r, sizeof r);
      for (int i = 0; i < 16; i++) snprintf(session + 2 * i, 3, "%02x", r[i]);
    }
    server->sendHeader("Set-Cookie", String("s=") + session + "; Path=/; HttpOnly; SameSite=Strict");
    wrongTries = 0;
    Serial.println("web: a browser signed in");
  } else if (++wrongTries >= 5) {
    newCode();
    redraw = true;
    flash = T(S_W_NEW_CODE);
    Serial.println("web: five wrong codes: a new one");
  } else {
    flash = T(S_W_WRONG);
  }
  redirect("/");
}

// ---------------------------------------------------------------- the notes

static void handleNote() {
  if (!changeOk()) return;
  askedBook.clear();  // another change: a delete asked before is no longer
  std::string a = arg("a");
  if (strtoul(arg("g").c_str(), nullptr, 10) != notesGen()) {
    flash = T(S_W_CHANGED);  // the list changed since the page was made: never the wrong item
    return redirect("/#notes");
  }
  int i = atoi(arg("i").c_str());
  std::string text = webNoteText(arg("t"));
  if (a == "add") {
    if (text.size() && !notesAdd(server->hasArg("task"), text.c_str())) flash = TF(S_W_FULL, (int)notesItems().size());
  } else if (a == "toggle") {
    notesToggle(i);
  } else if (a == "save") {
    if (text.size()) notesSetText(i, text.c_str());
  } else if (a == "delete") {
    notesDelete(i);
  }
  redirect("/#notes");
}

static void handleMarkdown() {
  if (!hostOk()) return;
  if (!signedIn()) return redirect("/");
  std::vector<WebNote> notes;
  for (const NoteItem &it : notesItems()) notes.push_back({it.task, it.done, it.text.c_str()});
  std::string md = webNotesMarkdown(notes, std::string(T(S_APP_NOTES)) + ": " + boardName.c_str(), T(S_W_TASKS), T(S_APP_NOTES));
  server->sendHeader("Cache-Control", "no-store");
  server->sendHeader("Content-Disposition", "attachment; filename=notes.md");
  server->send(200, "text/markdown; charset=utf-8", md.c_str());
}

// ---------------------------------------------------------------- books

static void handleBook() {
  if (!changeOk()) return;
  std::string rel = arg("p"), root = cardMount() ? booksRoot(false) : "";
  std::string path = root + "/" + rel;
  struct stat st;
  if (root.empty() || !webSafeRelPath(rel) || bookFormatOfName(rel.c_str()) == BF_UNKNOWN || stat(path.c_str(), &st) != 0 ||
      !S_ISREG(st.st_mode)) {
    flash = TF(S_W_NOT_THERE, rel.c_str());
  } else if (arg("a") != "delete" || askedBook != rel || !askFresh()) {
    askedBook = rel, askedAt = millis();  // asked once: the page asks again before deleting
    return redirect("/#books");
  } else if (remove(path.c_str()) == 0) {
    flash = TF(S_W_DELETED, rel.c_str());
    size_t slash = path.rfind('/');
    if (slash != std::string::npos && path.substr(0, slash) != root) rmdir(path.substr(0, slash).c_str());  // the author's folder, when it's empty now
    Serial.printf("web: deleted %s\n", rel.c_str());
  } else {
    flash = TF(S_W_NOT_SAVED, rel.c_str());
  }
  askedBook.clear();
  redirect("/#books");
}

static void uploadClose(bool keep) {
  if (upFile) fclose(upFile);
  upFile = nullptr;
  if (!keep && upTemp.size()) remove(upTemp.c_str());
}

// A whole file in: its author and title from inside it, then its place.
static void uploadFiled() {
  BookMeta meta;
  BookErr err;
  if (!bookProbe(upTemp.c_str(), meta, err)) meta = BookMeta();  // no metadata: it keeps its own name
  std::string rel = webBookPath(meta.author, meta.title, upName), dst;
  size_t slash = rel.find('/'), dot = rel.rfind('.');
  if (dot == std::string::npos || (slash != std::string::npos && dot < slash)) dot = rel.size();  // no extension: numbers go at the end
  if (slash != std::string::npos) mkdir((upRoot + "/" + rel.substr(0, slash)).c_str(), 0775);
  struct stat st;
  for (int n = 1; n <= 20; n++) {  // a book already there keeps its place: "Title (2).epub"
    std::string name = n == 1 ? rel : rel.substr(0, dot) + " (" + std::to_string(n) + ")" + rel.substr(dot);
    if (stat((upRoot + "/" + name).c_str(), &st) != 0) {
      dst = name;
      break;
    }
  }
  if (dst.size() && rename(upTemp.c_str(), (upRoot + "/" + dst).c_str()) == 0) {
    upSaved.push_back(dst);
    Serial.printf("web: %s saved as %s\n", upName.c_str(), dst.c_str());
  } else {
    upErrors.push_back(TF(S_W_NOT_SAVED, upName.c_str()).c_str());
    remove(upTemp.c_str());
  }
  upTemp.clear();
}

static void handleUploadChunk() {
  HTTPUpload &up = server->upload();
  if (up.status == UPLOAD_FILE_START) {
    uploadClose(false);
    lastHit = millis();
    upAllowed = webHostIsBoard(server->hostHeader().c_str(), WiFi.localIP().toString().c_str(), mdnsHost) && sameOrigin() && signedIn();
    upName = webUploadName(up.filename.c_str());
    if (!upAllowed || upName.empty()) return;
    if (bookFormatOfName(upName.c_str()) == BF_UNKNOWN) {
      upErrors.push_back(TF(S_W_NOT_A_BOOK, upName.c_str()).c_str());
      return;
    }
    upRoot = cardMount() ? booksRoot(true) : "";
    uint64_t total = 0, free = 0;
    unsigned long need = strtoul(header("Content-Length").c_str(), nullptr, 10);
    if (upRoot.empty() || esp_vfs_fat_info(CARD_ROOT, &total, &free) != ESP_OK) {
      upErrors.push_back(T(S_W_NO_CARD));
      return;
    }
    if (free < (uint64_t)need + 1024 * 1024) {  // the whole request, and room to spare
      upErrors.push_back(TF(S_W_NO_ROOM, upName.c_str()).c_str());
      return;
    }
    // In a dot folder while it comes in, so the library never lists half a book; named as the book it
    // is, since bookProbe() goes by the name (a name starting with a dot isn't a book to it).
    size_t dot = upName.rfind('.');
    mkdir(CARD_ROOT "/.sticky", 0775);
    upTemp = std::string(CARD_ROOT "/.sticky/upload") + (dot == std::string::npos ? std::string() : upName.substr(dot));
    upFile = fopen(upTemp.c_str(), "wb");
    if (!upFile) upErrors.push_back(TF(S_W_NOT_SAVED, upName.c_str()).c_str()), upTemp.clear();
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (upFile && fwrite(up.buf, 1, up.currentSize, upFile) != up.currentSize) {
      upErrors.push_back(TF(S_W_NOT_SAVED, upName.c_str()).c_str());
      uploadClose(false);
      upTemp.clear();
    }
    if ((up.totalSize & 0x3FFFF) < up.currentSize) delay(1);  // every 256 KB: the other tasks get a turn
  } else if (up.status == UPLOAD_FILE_END) {
    if (upFile) {
      uploadClose(true);
      uploadFiled();
    }
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    uploadClose(false);
    upTemp.clear();
  }
}

static void handleUploadDone() {
  if (!changeOk()) {
    upSaved.clear(), upErrors.clear();
    return;
  }
  askedBook.clear();
  String said;
  for (const std::string &s : upSaved) said += (said.length() ? ". " : "") + TF(S_W_SAVED_AS, s.c_str());
  for (const std::string &e : upErrors) said += (said.length() ? ". " : "") + String(e.c_str());
  flash = said;
  upSaved.clear(), upErrors.clear();
  redirect("/#books");
}

// ---------------------------------------------------------------- starting and stopping

bool webStart(const String &name) {
  if (server || !netUp()) return false;
  boardName = name;
  newCode();
  session[0] = 0;
  flash = "";
  askedBook.clear();
  // The board's name for mDNS: lower case letters, digits and dashes.
  std::string host;
  for (char c : std::string(name.c_str())) host += isalnum((unsigned char)c) ? (char)tolower((unsigned char)c) : '-';
  while (host.size() && host.back() == '-') host.pop_back();
  while (host.size() && host[0] == '-') host.erase(0, 1);
  if (host.empty()) host = "sticky";
  mdnsHost = MDNS.begin(host.c_str()) ? host + ".local" : "";
  if (mdnsHost.size()) MDNS.addService("http", "tcp", 80);
  server = new WebServer(80);
  const char *headers[] = {"Origin", "Referer", "Cookie", "Content-Length"};
  server->collectHeaders(headers, 4);
  server->on("/", HTTP_GET, handleRoot);
  server->on("/login", HTTP_POST, handleLogin);
  server->on("/note", HTTP_POST, handleNote);
  server->on("/notes.md", HTTP_GET, handleMarkdown);
  server->on("/book", HTTP_POST, handleBook);
  server->on("/upload", HTTP_POST, handleUploadDone, handleUploadChunk);
  server->onNotFound([] { server->send(404, "text/plain", "Not here"); });
  server->begin();
  lastHit = millis();
  Serial.printf("web: the page is at http://%s/%s%s\n", WiFi.localIP().toString().c_str(),
                mdnsHost.size() ? " and http://" : "", mdnsHost.size() ? (mdnsHost + "/").c_str() : "");
  return true;
}

void webStop() {
  if (!server) return;
  server->stop();
  delete server;
  server = nullptr;
  MDNS.end();
  uploadClose(false);
  upTemp.clear();
  code[0] = session[0] = 0;
  mdnsHost.clear();
  Serial.println("web: the page is closed");
}

bool webTick() {
  if (server) server->handleClient();
  bool r = redraw;
  redraw = false;
  return r;
}
