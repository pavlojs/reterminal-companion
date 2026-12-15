// Host-side unit tests for cardfiles.cpp: SHA-256, the paths a request may
// name, listing, folders, deleting, reading, and uploads (resumed after a
// restart, checked, refused). A fresh folder under /tmp stands in for the card.
#include <dirent.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "cardfiles.h"

using namespace cardfiles;

static int passed = 0, failed = 0;

#define CHECK(expr)                                                   \
  do {                                                                \
    if (expr) {                                                       \
      passed++;                                                       \
    } else {                                                          \
      failed++;                                                       \
      fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
    }                                                                 \
  } while (0)

#define CHECK_STR(got, want)                                                                   \
  do {                                                                                         \
    std::string _g = (got), _w = (want);                                                       \
    if (_g == _w) {                                                                            \
      passed++;                                                                                \
    } else {                                                                                   \
      failed++;                                                                                \
      fprintf(stderr, "FAIL %s:%d: %s is \"%s\", expected \"%s\"\n", __FILE__, __LINE__, #got, \
              _g.c_str(), _w.c_str());                                                         \
    }                                                                                          \
  } while (0)

static std::string root;

static std::string shaOf(const std::string &s) {
  Sha256 h;
  h.start();
  h.update((const uint8_t *)s.data(), s.size());
  uint8_t out[32];
  h.finish(out);
  return hex(out, 32);
}

static void put(const std::string &p, const std::string &content) {
  FILE *f = fopen((root + p).c_str(), "wb");
  fwrite(content.data(), 1, content.size(), f);
  fclose(f);
}

static std::string get(const std::string &p) {
  FILE *f = fopen((root + p).c_str(), "rb");
  if (!f) return "<none>";
  std::string s;
  char b[4096];
  size_t n;
  while ((n = fread(b, 1, sizeof b, f)) > 0) s.append(b, n);
  fclose(f);
  return s;
}

static bool there(const std::string &p) {
  struct stat st;
  return ::stat((root + p).c_str(), &st) == 0;
}

static void rmTree(const std::string &f) {
  DIR *d = opendir(f.c_str());
  if (!d) {
    ::remove(f.c_str());
    return;
  }
  while (dirent *e = readdir(d))
    if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) rmTree(f + "/" + e->d_name);
  closedir(d);
  ::rmdir(f.c_str());
}

static std::string norm(const std::string &in) {
  std::string out, why;
  return path(in, out, why) ? out : "!" + why;
}

static void testSha() {
  CHECK_STR(shaOf(""), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK_STR(shaOf("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  CHECK_STR(shaOf("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
            "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
  std::string million(1000000, 'a');
  CHECK_STR(shaOf(million), "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
  // In pieces of every size: the same.
  std::string text;
  for (int i = 0; i < 3000; i++) text += (char)(i * 7 + 3);
  std::string whole = shaOf(text);
  for (size_t step : {1, 3, 63, 64, 65, 1000}) {
    Sha256 h;
    h.start();
    for (size_t at = 0; at < text.size(); at += step) h.update((const uint8_t *)text.data() + at, std::min(step, text.size() - at));
    uint8_t out[32];
    h.finish(out);
    CHECK_STR(hex(out, 32), whole);
  }
  CHECK(crc32((const uint8_t *)"123456789", 9) == 0xCBF43926u);
  CHECK(crc32(nullptr, 0) == 0);
  uint8_t b[2];
  CHECK(unhex("aF09", b, 2) && b[0] == 0xAF && b[1] == 0x09);
  CHECK(!unhex("aF0", b, 2));
  CHECK(!unhex("zz09", b, 2));
}

static void testPaths() {
  CHECK_STR(norm(""), "/");
  CHECK_STR(norm("/"), "/");
  CHECK_STR(norm("books"), "/books");
  CHECK_STR(norm("//books///Hesse/"), "/books/Hesse");
  CHECK_STR(norm("/books/Hermann Hesse/Demian.fb2"), "/books/Hermann Hesse/Demian.fb2");
  CHECK_STR(norm("/cărți/Ελληνικά.epub"), "/cărți/Ελληνικά.epub");
  CHECK(norm("/books/../secrets")[0] == '!');
  CHECK(norm("..")[0] == '!');
  CHECK(norm("/a/./b")[0] == '!');
  CHECK(norm("/a\\b")[0] == '!');
  CHECK(norm("/a:b")[0] == '!');
  CHECK(norm("/what?")[0] == '!');
  CHECK(norm("/tab\there")[0] == '!');
  CHECK(norm("/name.")[0] == '!');
  CHECK(norm("/name ")[0] == '!');
  CHECK(norm(std::string("/a\0b", 4))[0] == '!');
  CHECK(norm("/\xC3")[0] == '!');                 // cut UTF-8
  CHECK(norm("/" + std::string(250, 'x'))[0] == '!');  // too long
  CHECK_STR(norm("/.hidden"), "/.hidden");         // dot files are fine
  CHECK_STR(norm("/..x"), "/..x");                 // a name starting with two dots too

  CHECK(locked("/.sticky"));
  CHECK(locked("/.STICKY/books/library.idx"));
  CHECK(locked("/apps"));
  CHECK(locked("/Apps/calc/app.elf"));
  CHECK(locked("/System Volume Information"));
  CHECK(locked("/system volume information/IndexerVolumeGuid"));
  CHECK(!locked("/"));
  CHECK(!locked("/books"));
  CHECK(!locked("/apps2"));
  CHECK(!locked("/books/apps"));
  CHECK(!locked("/.sticky2"));
}

static void testList() {
  ::mkdir((root + "/books").c_str(), 0775);
  ::mkdir((root + "/Music").c_str(), 0775);
  ::mkdir((root + "/.sticky").c_str(), 0775);
  ::mkdir((root + "/apps").c_str(), 0775);
  put("/zeta.txt", "zz");
  put("/Alpha.jpg", "aaaa");
  put("/beta.pdf", "b");
  std::vector<Entry> got;
  int total = 0;
  std::string why;
  CHECK(list(root, "/", 0, PAGE, got, total, why));
  CHECK(total == 7);
  std::string names;
  for (auto &e : got) names += e.name + (e.dir ? "/" : "") + (e.locked ? "L" : "") + " ";
  CHECK_STR(names, ".sticky/L apps/L books/ Music/ Alpha.jpg beta.pdf zeta.txt ");
  CHECK(got[4].size == 4 && got[6].size == 2 && got[2].size == 0);
  CHECK(got[4].mtime > 0);
  // Pages.
  CHECK(list(root, "/", 5, 40, got, total, why));
  CHECK(total == 7 && got.size() == 2 && got[0].name == "beta.pdf");
  CHECK(list(root, "/", 2, 2, got, total, why));
  CHECK(got.size() == 2 && got[0].name == "books" && got[1].name == "Music");
  CHECK(list(root, "/", 99, 40, got, total, why) && got.empty() && total == 7);
  // Inside a locked folder everything is locked.
  put("/.sticky/x", "x");
  CHECK(list(root, "/.sticky", 0, 40, got, total, why) && got.size() == 1 && got[0].locked);
  // Not a folder, nothing there.
  CHECK(!list(root, "/zeta.txt", 0, 40, got, total, why));
  CHECK_STR(why, "That's a file, not a folder.");
  CHECK(!list(root, "/nope", 0, 40, got, total, why));
  CHECK_STR(why, "No such folder on the card.");
  ::remove((root + "/.sticky/x").c_str());

  Entry e;
  bool exists;
  CHECK(info(root, "/Alpha.jpg", e, exists, why) && exists && !e.dir && e.size == 4 && e.name == "Alpha.jpg");
  CHECK(info(root, "/books", e, exists, why) && exists && e.dir);
  CHECK(info(root, "/none", e, exists, why) && !exists);
  CHECK(info(root, "/apps", e, exists, why) && exists && e.locked);
}

static void testChange() {
  std::string why;
  CHECK(makeDir(root, "/books/Hesse", why));
  CHECK(there("/books/Hesse"));
  CHECK(!makeDir(root, "/books/Hesse", why));
  CHECK_STR(why, "There is a folder of that name already.");
  CHECK(!makeDir(root, "/zeta.txt", why));
  CHECK(!makeDir(root, "/no/such/parent", why));
  CHECK_STR(why, "The folder it would go in isn't there.");
  CHECK(!makeDir(root, "/apps/mine", why));
  CHECK(!makeDir(root, "/", why));
  CHECK(!erase(root, "/.sticky", why));
  CHECK(!erase(root, "/APPS", why));
  CHECK(!erase(root, "/", why));
  put("/books/Hesse/Demian.fb2", "<FictionBook/>");
  CHECK(!erase(root, "/books/Hesse", why));
  CHECK_STR(why, "The folder isn't empty: delete what's in it first.");
  CHECK(erase(root, "/books/Hesse/Demian.fb2", why));
  CHECK(!there("/books/Hesse/Demian.fb2"));
  CHECK(erase(root, "/books/Hesse", why));
  CHECK(!there("/books/Hesse"));
  CHECK(!erase(root, "/books/Hesse", why));
  CHECK_STR(why, "No such file or folder on the card.");

  // Reading in pieces.
  std::string big;
  for (int i = 0; i < 7000; i++) big += (char)('a' + i % 26);
  put("/big.txt", big);
  uint8_t buf[CHUNK];
  int n;
  uint64_t size;
  CHECK(readAt(root, "/big.txt", 0, CHUNK, buf, n, size, why) && n == CHUNK && size == 7000 && !memcmp(buf, big.data(), CHUNK));
  CHECK(readAt(root, "/big.txt", 6144, CHUNK, buf, n, size, why) && n == 856 && !memcmp(buf, big.data() + 6144, 856));
  CHECK(readAt(root, "/big.txt", 7000, CHUNK, buf, n, size, why) && n == 0);
  CHECK(!readAt(root, "/big.txt", 7001, CHUNK, buf, n, size, why));
  CHECK(!readAt(root, "/big.txt", 0, CHUNK + 1, buf, n, size, why));
  CHECK(!readAt(root, "/books", 0, 10, buf, n, size, why));
  CHECK(!readAt(root, "/none", 0, 10, buf, n, size, why));
  CHECK(readAt(root, "/.sticky", 0, 10, buf, n, size, why) == false);  // a folder, even locked
}

// Sends content in CHUNK pieces from `from`, stopping before `stopAt` bytes (-1: all of it).
static bool send(Upload &u, const std::string &content, long from, long stopAt = -1) {
  long next = from;
  std::string why;
  while (next < (long)content.size() && (stopAt < 0 || next < stopAt)) {
    size_t n = std::min<size_t>(CHUNK, content.size() - next);
    if (!u.chunk(next, (const uint8_t *)content.data() + next, n, 0, next, why)) return false;
  }
  return true;
}

static void testUpload() {
  const uint64_t FREE = 1ull << 30;
  std::string why;
  long next;
  bool exists;
  std::string book;
  for (int i = 0; i < 10000; i++) book += (char)(i * 31 + 7);
  std::string sha = shaOf(book);

  // Whole, into folders that aren't there yet.
  {
    Upload u;
    CHECK(u.begin(root, "/books/Hesse/Demian.fb2", book.size(), sha, false, FREE, 0, next, exists, why));
    CHECK(next == 0 && u.on());
    CHECK(there("/books/Hesse/Demian.fb2.part") && there("/.sticky/upload"));
    CHECK(send(u, book, 0));
    CHECK(u.end(why));
    CHECK(get("/books/Hesse/Demian.fb2") == book);
    CHECK(!there("/books/Hesse/Demian.fb2.part") && !there("/.sticky/upload"));
  }
  // There already: refused unless replace; replaced.
  {
    Upload u;
    CHECK(!u.begin(root, "/books/Hesse/Demian.fb2", 3, shaOf("new"), false, FREE, 0, next, exists, why) && exists);
    CHECK(!there("/books/Hesse/Demian.fb2.part"));
    CHECK(u.begin(root, "/books/Hesse/Demian.fb2", 3, shaOf("new"), true, FREE, 0, next, exists, why));
    CHECK(send(u, "new", 0) && u.end(why));
    CHECK_STR(get("/books/Hesse/Demian.fb2"), "new");
  }
  // Cut short (a pulled cable, a restart), then the same file again: it goes on from the bytes on the card.
  {
    Upload u;
    CHECK(u.begin(root, "/books/Steppenwolf.epub", book.size(), sha, false, FREE, 0, next, exists, why));
    CHECK(send(u, book, 0, 2 * CHUNK));
    u.release();  // as at a restart: nothing kept in memory
  }
  {
    Upload u;  // a new board session
    CHECK(u.begin(root, "/books/Steppenwolf.epub", book.size(), sha, false, FREE, 0, next, exists, why));
    CHECK(next == 2 * CHUNK);
    CHECK(!u.chunk(0, (const uint8_t *)book.data(), CHUNK, 0, next, why) && next == 2 * CHUNK);  // the wrong offset: where to go on from
    CHECK_STR(why, "expected offset 6144");
    CHECK(send(u, book, next) && u.end(why));
    CHECK(get("/books/Steppenwolf.epub") == book);
  }
  // Going quiet lets go of the file; begin again goes on.
  {
    Upload u;
    std::string why2;
    CHECK(u.begin(root, "/quiet.bin", book.size(), sha, false, FREE, 1000, next, exists, why));
    CHECK(u.chunk(0, (const uint8_t *)book.data(), CHUNK, 2000, next, why));
    u.tick(2000 + IDLE_MS - 1);
    CHECK(u.on());
    u.tick(2000 + IDLE_MS + 1);
    CHECK(!u.on());
    CHECK(!u.chunk(CHUNK, (const uint8_t *)book.data() + CHUNK, CHUNK, 40000, next, why2));
    CHECK_STR(why2, "no upload on: start with file_begin");
    CHECK(u.begin(root, "/quiet.bin", book.size(), sha, false, FREE, 50000, next, exists, why) && next == CHUNK);
    CHECK(send(u, book, next) && u.end(why));
    CHECK(get("/quiet.bin") == book);
  }
  // A different file, or the same name with other bytes, starts afresh; the old part goes.
  {
    Upload u;
    CHECK(u.begin(root, "/a.bin", book.size(), sha, false, FREE, 0, next, exists, why));
    CHECK(send(u, book, 0, CHUNK));
    u.release();
    CHECK(u.begin(root, "/b.bin", 5, shaOf("hello"), false, FREE, 0, next, exists, why) && next == 0);
    CHECK(!there("/a.bin.part"));
    CHECK(send(u, "hel", 0));
    u.release();
    CHECK(u.begin(root, "/b.bin", 5, shaOf("HELLO"), false, FREE, 0, next, exists, why) && next == 0);
    CHECK(send(u, "HELLO", 0) && u.end(why));
    CHECK_STR(get("/b.bin"), "HELLO");
  }
  // Damaged on the way: SHA-256 differs, nothing kept.
  {
    Upload u;
    std::string bad = book;
    bad[5000] ^= 1;
    CHECK(u.begin(root, "/bad.bin", book.size(), sha, false, FREE, 0, next, exists, why));
    CHECK(send(u, bad, 0));
    CHECK(!u.end(why));
    CHECK_STR(why, "The file arrived damaged (its SHA-256 differs). Try again.");
    CHECK(!there("/bad.bin") && !there("/bad.bin.part") && !there("/.sticky/upload"));
  }
  // Short, too much, an empty file, aborted.
  {
    Upload u;
    CHECK(u.begin(root, "/short.bin", 10, shaOf("0123456789"), false, FREE, 0, next, exists, why));
    CHECK(send(u, "01234", 0));
    CHECK(!u.end(why));
    CHECK_STR(why, "only 5 of 10 bytes came");
    CHECK(!u.chunk(5, (const uint8_t *)"5678901", 7, 0, next, why));
    CHECK_STR(why, "more data than the size given");
    CHECK(u.abort(root));
    CHECK(!there("/short.bin.part") && !there("/.sticky/upload") && !there("/short.bin"));
    CHECK(!u.abort(root));
    CHECK(u.begin(root, "/empty.txt", 0, shaOf(""), false, FREE, 0, next, exists, why));
    CHECK(u.end(why));
    CHECK(there("/empty.txt") && get("/empty.txt").empty());
  }
  // A part left from before a restart is aborted by a fresh session too.
  {
    Upload u;
    CHECK(u.begin(root, "/left.bin", 10, shaOf("0123456789"), false, FREE, 0, next, exists, why));
    CHECK(send(u, "0123", 0));
    u.release();
    Upload fresh;
    CHECK(fresh.abort(root));
    CHECK(!there("/left.bin.part") && !there("/.sticky/upload"));
  }
  // Refused: no room, locked folders, the card itself, a folder of that name, a file in the way, bad sha.
  {
    Upload u;
    CHECK(!u.begin(root, "/huge.bin", 2000000, sha, false, 1000000, 0, next, exists, why));
    CHECK_STR(why, "Not enough room on the card: 976 KB free, this file needs 2017 KB.");
    CHECK(!there("/huge.bin.part"));
    CHECK(!u.begin(root, "/apps/evil/app.elf", 5, shaOf("hello"), false, FREE, 0, next, exists, why));
    CHECK(!u.begin(root, "/.Sticky/upload", 5, shaOf("hello"), true, FREE, 0, next, exists, why));
    CHECK(!u.begin(root, "/", 5, shaOf("hello"), true, FREE, 0, next, exists, why));
    CHECK(!u.begin(root, "/books", 5, shaOf("hello"), true, FREE, 0, next, exists, why));
    CHECK_STR(why, "There is a folder of that name.");
    CHECK(!u.begin(root, "/zeta.txt/inside.txt", 5, shaOf("hello"), true, FREE, 0, next, exists, why));
    CHECK_STR(why, "A file is in the way: /zeta.txt");
    CHECK(!u.begin(root, "/x.bin", 5, "123", false, FREE, 0, next, exists, why));
    CHECK(!u.begin(root, "/x.bin", -1, shaOf(""), false, FREE, 0, next, exists, why));
    CHECK(!u.on());
  }
  // touches(): the part of the upload on.
  {
    Upload u;
    CHECK(u.begin(root, "/t.bin", 5, shaOf("hello"), false, FREE, 0, next, exists, why));
    CHECK(u.touches("/t.bin.part") && !u.touches("/t.bin") && !u.touches("/other.part"));
    CHECK(u.abort(root));
  }
}

int main() {
  char tmpl[] = "/tmp/cardfiles-XXXXXX";
  if (!mkdtemp(tmpl)) return 1;
  root = tmpl;
  testSha();
  testPaths();
  testList();
  testChange();
  testUpload();
  rmTree(root);
  printf("files: %d passed, %d failed\n", passed, failed);
  return failed ? 1 : 0;
}
