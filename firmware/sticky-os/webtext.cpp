#include "webtext.h"

#include <ctype.h>
#include <string.h>

// A length of at most `max` bytes that doesn't end inside a UTF-8 letter.
static size_t utf8Cut(const std::string &s, size_t max) {
  if (s.size() <= max) return s.size();
  size_t n = max;
  while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) n--;
  return n;
}

static std::string lower(std::string s) {
  for (char &c : s) c = (char)tolower((unsigned char)c);
  return s;
}

std::string webCardName(const std::string &in, size_t max) {
  std::string out;
  bool gap = false;
  for (unsigned char c : in) {
    if (c < 0x20 || c == 0x7F || c == ' ' || strchr("/\\:*?\"<>|", c)) {
      gap = !out.empty();
      continue;
    }
    if (gap) out += ' ', gap = false;
    out += (char)c;
  }
  size_t a = 0;
  while (a < out.size() && (out[a] == '.' || out[a] == ' ')) a++;
  out.erase(0, a);
  out.resize(utf8Cut(out, max));
  while (!out.empty() && (out.back() == '.' || out.back() == ' ')) out.pop_back();
  return out;
}

std::string webUploadName(const std::string &upload) {
  size_t slash = upload.find_last_of("/\\");
  return slash == std::string::npos ? upload : upload.substr(slash + 1);
}

std::string webBookPath(const std::string &author, const std::string &title, const std::string &upload) {
  std::string name = webUploadName(upload), ext;
  size_t dot = name.rfind('.');
  if (dot != std::string::npos) {  // ".epub" alone too: then it's called "book"
    std::string e = name.substr(dot + 1);
    bool plain = !e.empty() && e.size() <= 5;
    for (char c : e) plain = plain && isalnum((unsigned char)c);
    if (plain) ext = "." + lower(e), name.resize(dot);
  }
  std::string t = webCardName(title), a = webCardName(author);
  if (!t.empty()) return a.empty() ? t + ext : a + "/" + t + ext;
  std::string base = webCardName(name);
  return (base.empty() ? std::string("book") : base) + ext;
}

bool webSafeRelPath(const std::string &rel) {
  if (rel.empty() || rel.size() > 400 || rel[0] == '/') return false;
  for (unsigned char c : rel)
    if (c < 0x20 || c == 0x7F || c == '\\') return false;
  size_t start = 0;
  for (;;) {
    size_t slash = rel.find('/', start);
    std::string part = rel.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
    if (part.empty() || part == "." || part == "..") return false;
    if (slash == std::string::npos) return true;
    start = slash + 1;
  }
}

std::string webNoteText(const std::string &in, size_t max) {
  std::string out;
  bool gap = false;
  for (unsigned char c : in) {
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
      gap = !out.empty();
      continue;
    }
    if (c < 0x20 || c == 0x7F) continue;
    if (gap) out += ' ', gap = false;
    out += (char)c;
  }
  out.resize(utf8Cut(out, max));
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}

// A Host as it names the board: lower case, without ":80" or a final dot.
static std::string hostName(const std::string &host) {
  std::string h = lower(host);
  if (h.size() > 3 && h.compare(h.size() - 3, 3, ":80") == 0) h.resize(h.size() - 3);
  if (!h.empty() && h.back() == '.') h.pop_back();
  return h;
}

bool webHostIsBoard(const std::string &host, const std::string &ip, const std::string &mdnsHost) {
  std::string h = hostName(host);
  return !h.empty() && ((!ip.empty() && h == ip) || (!mdnsHost.empty() && h == lower(mdnsHost)));
}

bool webSameOrigin(const std::string &origin, const std::string &referer, const std::string &host) {
  std::string base = "http://" + hostName(host);
  if (hostName(host).empty()) return false;
  if (!origin.empty()) return hostName(origin) == base;
  std::string r = lower(referer);
  return r.compare(0, base.size() + 1, base + "/") == 0;
}

std::string webCookie(const std::string &header, const std::string &name) {
  size_t i = 0;
  while (i < header.size()) {
    while (i < header.size() && (header[i] == ' ' || header[i] == ';')) i++;
    size_t end = header.find(';', i);
    if (end == std::string::npos) end = header.size();
    size_t eq = header.find('=', i);
    if (eq != std::string::npos && eq < end && eq - i == name.size() && header.compare(i, name.size(), name) == 0)
      return header.substr(eq + 1, end - eq - 1);
    i = end + 1;
  }
  return "";
}

bool webSameSecret(const std::string &a, const std::string &b) {
  if (a.empty() || a.size() != b.size()) return false;
  unsigned char d = 0;
  for (size_t i = 0; i < a.size(); i++) d |= (unsigned char)(a[i] ^ b[i]);
  return d == 0;
}

std::string webHtml(const std::string &s) {
  std::string o;
  o.reserve(s.size() + 16);
  for (char c : s) {
    switch (c) {
      case '&': o += "&amp;"; break;
      case '<': o += "&lt;"; break;
      case '>': o += "&gt;"; break;
      case '"': o += "&quot;"; break;
      case '\'': o += "&#39;"; break;
      default: o += c;
    }
  }
  return o;
}

std::string webNotesMarkdown(const std::vector<WebNote> &items, const std::string &title, const std::string &tasksHeading,
                             const std::string &notesHeading) {
  std::string out = "# " + title + "\n";
  for (int tasks = 1; tasks >= 0; tasks--) {
    bool any = false;
    for (const WebNote &n : items) {
      if (n.task != (tasks == 1)) continue;
      if (!any) out += "\n## " + (tasks ? tasksHeading : notesHeading) + "\n\n", any = true;
      out += tasks ? (n.done ? "- [x] " : "- [ ] ") : "- ";
      out += n.text + "\n";
    }
  }
  return out;
}
