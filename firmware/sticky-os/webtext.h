// The page in a browser (web.cpp): what it checks and how it writes, apart in
// plain C++ (no Arduino) so firmware/test/web checks it on a computer: names
// for the card, the paths a request may name, a note's text, the Host, Origin
// and Cookie headers, HTML escaping, and the notes as Markdown.
#pragma once
#include <stddef.h>
#include <string>
#include <vector>

// A name for the card from a book's author or title: none of the characters
// FAT refuses or a path could use (/ \ : * ? " < > | and controls), no dot or
// space at either end, at most `max` bytes (cut on a whole UTF-8 letter); ""
// when nothing is left.
std::string webCardName(const std::string &in, size_t max = 60);
// Where an uploaded book goes, under the books folder: "Author/Title.epub",
// "Title.epub" without an author, or the upload's own name, made safe, when
// the book has no title. The extension is the upload's, in lower case.
std::string webBookPath(const std::string &author, const std::string &title, const std::string &upload);
// The file name in an upload's name, without any folders a browser put before it.
std::string webUploadName(const std::string &upload);
// A path a request names under the books folder: relative, no "." or ".."
// part, no empty part, no backslash or control character.
bool webSafeRelPath(const std::string &rel);
// A note's text as the page sent it: one line (line breaks and tabs become
// spaces, runs of spaces one), trimmed, at most `max` bytes (a whole letter).
std::string webNoteText(const std::string &in, size_t max = 300);
// The Host header names the board: its address, or its name.local, with or
// without ":80". Anything else, such as a name rebound to the board, is not.
bool webHostIsBoard(const std::string &host, const std::string &ip, const std::string &mdnsHost);
// A form sent from the page itself: an Origin of "http://<host>", or, without
// an Origin, a Referer under "http://<host>/".
bool webSameOrigin(const std::string &origin, const std::string &referer, const std::string &host);
// The value of cookie `name` in a Cookie header; "" when it has none.
std::string webCookie(const std::string &header, const std::string &name);
// Two secrets compared in a time that doesn't depend on where they differ.
bool webSameSecret(const std::string &a, const std::string &b);
// Text made safe for HTML, in an element or an attribute.
std::string webHtml(const std::string &s);

struct WebNote {
  bool task, done;
  std::string text;
};
// The notes as Markdown: "# title", then the tasks ("- [ ] ...", "- [x] ...")
// and the notes ("- ..."), each under its heading when there are any.
std::string webNotesMarkdown(const std::vector<WebNote> &items, const std::string &title, const std::string &tasksHeading,
                             const std::string &notesHeading);
