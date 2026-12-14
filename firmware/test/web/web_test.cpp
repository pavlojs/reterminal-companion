// Host-side unit tests for webtext.cpp: what the page in a browser checks and
// how it writes (names on the card, the paths a request may name, a note's
// text, the Host, Origin and Cookie headers, HTML, the notes as Markdown).
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "webtext.h"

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

static bool is(const std::string &got, const char *want) {
  if (got != want) fprintf(stderr, "  got \"%s\", want \"%s\"\n", got.c_str(), want);
  return got == want;
}

static void cardNames() {
  CHECK(is(webCardName("J. R. R. Tolkien"), "J. R. R. Tolkien"));
  CHECK(is(webCardName("AC/DC: Live?"), "AC DC Live"));              // what FAT refuses, or a path would use
  CHECK(is(webCardName("a\\b*c\"d<e>f|g"), "a b c d e f g"));
  CHECK(is(webCardName("  ...Hidden.  "), "Hidden"));                // no dot or space at either end
  CHECK(is(webCardName("Bad\x01Name\x7f"), "Bad Name"));
  CHECK(is(webCardName("Łódź  Ąę"), "Łódź Ąę"));
  CHECK(is(webCardName("..."), ""));
  CHECK(is(webCardName(""), ""));
  // Cut to the length, never inside a letter, and no dot left at the end.
  CHECK(is(webCardName(std::string(59, 'a') + "ł", 60), std::string(59, 'a').c_str()));
  CHECK(is(webCardName(std::string(58, 'a') + ".b", 59), std::string(58, 'a').c_str()));
  CHECK(webCardName(std::string(200, 'x')).size() == 60);
}

static void bookPaths() {
  CHECK(is(webUploadName("C:\\Users\\me\\Book.epub"), "Book.epub"));  // a browser that sends its folders too
  CHECK(is(webUploadName("dir/sub/a.pdf"), "a.pdf"));
  CHECK(is(webUploadName("plain.txt"), "plain.txt"));
  CHECK(is(webBookPath("Tolkien, J.R.R.", "The Hobbit", "hobbit.EPUB"), "Tolkien, J.R.R/The Hobbit.epub"));
  CHECK(is(webBookPath("", "The Hobbit", "x.epub"), "The Hobbit.epub"));
  CHECK(is(webBookPath("Anon", "", "My Book.pdf"), "My Book.pdf"));   // no title: its own name
  CHECK(is(webBookPath("A/B", "C:D", "x.fb2"), "A B/C D.fb2"));
  CHECK(is(webBookPath("..", "..", "../../etc.epub"), "etc.epub"));    // never out of the books folder
  CHECK(is(webBookPath("", "", ".epub"), "book.epub"));
  CHECK(is(webBookPath("", "", "notes.verylongext"), "notes.verylongext"));  // not an extension: part of the name
  CHECK(is(webBookPath("", "", "a.ep\x01"), "a.ep"));
  CHECK(webBookPath("", std::string(100, 't'), "x.mobi") == std::string(60, 't') + ".mobi");
}

static void relPaths() {
  CHECK(webSafeRelPath("Author/Title.epub"));
  CHECK(webSafeRelPath("book.epub"));
  CHECK(webSafeRelPath("A/B/c.pdf"));
  CHECK(!webSafeRelPath(""));
  CHECK(!webSafeRelPath("/abs.epub"));
  CHECK(!webSafeRelPath("../x.epub"));
  CHECK(!webSafeRelPath("a/../x.epub"));
  CHECK(!webSafeRelPath("a/./x.epub"));
  CHECK(!webSafeRelPath("a//x.epub"));
  CHECK(!webSafeRelPath("a/"));
  CHECK(!webSafeRelPath("a\\..\\x.epub"));
  CHECK(!webSafeRelPath("a\x01" "b.epub"));
  CHECK(!webSafeRelPath(std::string(401, 'a')));
}

static void noteText() {
  CHECK(is(webNoteText("  Buy\r\n milk\t now  "), "Buy milk now"));   // one line: the notes file has a line an item
  CHECK(is(webNoteText("a\x07" "b"), "ab"));
  CHECK(is(webNoteText(" \r\n "), ""));
  CHECK(is(webNoteText("Zażółć gęślą jaźń"), "Zażółć gęślą jaźń"));
  CHECK(is(webNoteText(std::string(299, 'a') + "ł"), std::string(299, 'a').c_str()));
  CHECK(webNoteText(std::string(400, 'n')).size() == 300);
}

static void headers() {
  const std::string ip = "192.168.2.225", mdns = "sticky-1a2b.local";
  CHECK(webHostIsBoard("192.168.2.225", ip, mdns));
  CHECK(webHostIsBoard("192.168.2.225:80", ip, mdns));
  CHECK(webHostIsBoard("Sticky-1A2B.local", ip, mdns));
  CHECK(webHostIsBoard("sticky-1a2b.local.", ip, mdns));
  CHECK(!webHostIsBoard("192.168.2.225:8080", ip, mdns));
  CHECK(!webHostIsBoard("192.168.2.22", ip, mdns));
  CHECK(!webHostIsBoard("evil.example", ip, mdns));                   // a name rebound to the board
  CHECK(!webHostIsBoard("", ip, mdns));
  CHECK(!webHostIsBoard("", ip, ""));
  CHECK(webHostIsBoard("192.168.2.225", ip, ""));

  CHECK(webSameOrigin("http://192.168.2.225", "", "192.168.2.225"));
  CHECK(webSameOrigin("http://192.168.2.225:80", "", "192.168.2.225"));
  CHECK(webSameOrigin("http://sticky-1a2b.local", "", "Sticky-1A2B.local"));
  CHECK(!webSameOrigin("https://192.168.2.225", "", "192.168.2.225"));
  CHECK(!webSameOrigin("http://evil.example", "http://192.168.2.225/", "192.168.2.225"));  // the Origin decides
  CHECK(!webSameOrigin("null", "", "192.168.2.225"));
  CHECK(webSameOrigin("", "http://192.168.2.225/#notes", "192.168.2.225"));
  CHECK(!webSameOrigin("", "http://192.168.2.225.evil.example/", "192.168.2.225"));
  CHECK(!webSameOrigin("", "http://192.168.2.225", "192.168.2.225"));
  CHECK(!webSameOrigin("", "", "192.168.2.225"));
  CHECK(!webSameOrigin("http://", "", ""));

  CHECK(is(webCookie("a=1; s=abc; b=2", "s"), "abc"));
  CHECK(is(webCookie("s=abc", "s"), "abc"));
  CHECK(is(webCookie("ss=1; s=2", "s"), "2"));
  CHECK(is(webCookie("xs=1", "s"), ""));
  CHECK(is(webCookie("", "s"), ""));
  CHECK(is(webCookie("s=", "s"), ""));

  CHECK(webSameSecret("0123abcd", "0123abcd"));
  CHECK(!webSameSecret("0123abcd", "0123abce"));
  CHECK(!webSameSecret("0123abcd", "0123abc"));
  CHECK(!webSameSecret("", ""));
}

static void html() {
  CHECK(is(webHtml("<a href=\"x\">'&"), "&lt;a href=&quot;x&quot;&gt;&#39;&amp;"));
  CHECK(is(webHtml("Zażółć"), "Zażółć"));
}

static void markdown() {
  std::vector<WebNote> items = {{true, false, "Buy milk"}, {false, false, "WiFi: guest"}, {true, true, "Pay the bill"}};
  CHECK(is(webNotesMarkdown(items, "Notes: Sticky", "Tasks", "Notes"),
           "# Notes: Sticky\n\n## Tasks\n\n- [ ] Buy milk\n- [x] Pay the bill\n\n## Notes\n\n- WiFi: guest\n"));
  CHECK(is(webNotesMarkdown({{false, false, "Only a note"}}, "T", "Tasks", "Notes"), "# T\n\n## Notes\n\n- Only a note\n"));
  CHECK(is(webNotesMarkdown({}, "T", "Tasks", "Notes"), "# T\n"));
}

int main() {
  cardNames();
  bookPaths();
  relPaths();
  noteText();
  headers();
  html();
  markdown();
  printf("web: %d passed, %d failed\n", passed, failed);
  return failed ? 1 : 0;
}
