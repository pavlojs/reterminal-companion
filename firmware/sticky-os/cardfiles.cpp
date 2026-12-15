#include "cardfiles.h"

#include <dirent.h>
#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>

namespace cardfiles {

// ---------------------------------------------------------------- SHA-256

static const uint32_t K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
    0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
    0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
    0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
    0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

static inline uint32_t ror(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

static void block(uint32_t *h, const uint8_t *p) {
  uint32_t w[64];
  for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[i * 4] << 24 | (uint32_t)p[i * 4 + 1] << 16 | (uint32_t)p[i * 4 + 2] << 8 | p[i * 4 + 3];
  for (int i = 16; i < 64; i++) {
    uint32_t s0 = ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ (w[i - 15] >> 3);
    uint32_t s1 = ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], k = h[7];
  for (int i = 0; i < 64; i++) {
    uint32_t t1 = k + (ror(e, 6) ^ ror(e, 11) ^ ror(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i];
    uint32_t t2 = (ror(a, 2) ^ ror(a, 13) ^ ror(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
    k = g, g = f, f = e, e = d + t1, d = c, c = b, b = a, a = t1 + t2;
  }
  h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e, h[5] += f, h[6] += g, h[7] += k;
}

void Sha256::start() {
  static const uint32_t H0[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  memcpy(h, H0, sizeof h);
  bits = 0, n = 0;
}

void Sha256::update(const uint8_t *p, size_t len) {
  bits += (uint64_t)len * 8;
  while (len) {
    if (n == 0 && len >= 64) {
      block(h, p);
      p += 64, len -= 64;
      continue;
    }
    size_t take = std::min(len, 64 - n);
    memcpy(buf + n, p, take);
    n += take, p += take, len -= take;
    if (n == 64) block(h, buf), n = 0;
  }
}

void Sha256::finish(uint8_t out[32]) {
  uint64_t total = bits;
  uint8_t pad = 0x80, zero = 0, len[8];
  update(&pad, 1);
  while (n != 56) update(&zero, 1);
  for (int i = 0; i < 8; i++) len[i] = total >> (56 - i * 8);
  update(len, 8);
  for (int i = 0; i < 8; i++) out[i * 4] = h[i] >> 24, out[i * 4 + 1] = h[i] >> 16, out[i * 4 + 2] = h[i] >> 8, out[i * 4 + 3] = h[i];
}

uint32_t crc32(const uint8_t *p, size_t n) {
  uint32_t c = 0xFFFFFFFF;
  while (n--) {
    c ^= *p++;
    for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xEDB88320 & (0 - (c & 1)));
  }
  return ~c;
}

std::string hex(const uint8_t *p, size_t n) {
  static const char *D = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; i++) s += D[p[i] >> 4], s += D[p[i] & 15];
  return s;
}

static int hexVal(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

bool unhex(const std::string &s, uint8_t *out, size_t n) {
  if (s.size() != n * 2) return false;
  for (size_t i = 0; i < n; i++) {
    int a = hexVal(s[i * 2]), b = hexVal(s[i * 2 + 1]);
    if (a < 0 || b < 0) return false;
    out[i] = a << 4 | b;
  }
  return true;
}

// ---------------------------------------------------------------- paths

bool utf8Ok(const char *s, size_t len) {
  const uint8_t *p = (const uint8_t *)s, *end = p + len;
  while (p < end) {
    uint8_t c = *p++;
    if (c < 0x80) continue;
    int more = (c & 0xE0) == 0xC0 && c >= 0xC2 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 && c <= 0xF4 ? 3 : -1;
    if (more < 0 || end - p < more) return false;
    for (int i = 0; i < more; i++)
      if ((p[i] & 0xC0) != 0x80) return false;
    p += more;
  }
  return true;
}

static bool sameFold(const std::string &a, const char *b) {
  size_t n = strlen(b);
  if (a.size() != n) return false;
  for (size_t i = 0; i < n; i++)
    if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return false;
  return true;
}

bool lockedName(const char *name) {
  std::string s(name);
  return sameFold(s, ".sticky") || sameFold(s, "apps") || sameFold(s, "System Volume Information");
}

bool locked(const std::string &p) {
  if (p.size() < 2 || p[0] != '/') return false;
  size_t slash = p.find('/', 1);
  return lockedName(p.substr(1, slash == std::string::npos ? std::string::npos : slash - 1).c_str());
}

bool path(const std::string &in, std::string &out, std::string &why) {
  out = "/";
  if (in.size() > PATH_MAX_BYTES || strlen(in.c_str()) != in.size()) return why = "path: too long", false;
  if (!utf8Ok(in.c_str(), in.size())) return why = "path: not UTF-8", false;
  size_t i = 0;
  while (i < in.size()) {
    size_t j = in.find('/', i);
    if (j == std::string::npos) j = in.size();
    std::string part = in.substr(i, j - i);
    i = j + 1;
    if (part.empty()) continue;
    if (part == "." || part == "..") return why = "path: no . or .. in it", false;
    for (unsigned char c : part)
      if (c < 0x20 || c == 0x7F || strchr("\\:*?\"<>|", c)) return why = "path: a name can't hold \\ : * ? \" < > | or control characters", false;
    if (part.back() == '.' || part.back() == ' ') return why = "path: a name can't end with a dot or a space", false;
    if (part.size() > 255) return why = "path: a name is 255 bytes at most", false;
    if (out.size() > 1) out += '/';
    out += part;
  }
  if (out.size() > PATH_MAX_BYTES) return why = "path: too long", false;
  return true;
}

static std::string parentOf(const std::string &p) {
  size_t s = p.rfind('/');
  return s == 0 || s == std::string::npos ? "/" : p.substr(0, s);
}

static std::string full(const std::string &root, const std::string &p) { return p == "/" ? root : root + p; }

// 0 nothing there, 1 a file, 2 a folder
static int kind(const std::string &f, struct stat *st = nullptr) {
  struct stat s = {};
  if (::stat(f.c_str(), &s) != 0) return 0;
  if (st) *st = s;
  return S_ISDIR(s.st_mode) ? 2 : 1;
}

static bool changeable(const std::string &p, std::string &why) {
  if (p == "/") return why = "That's the card itself.", false;
  if (locked(p)) return why = "That's one of the board's own folders: it can't be changed from here.", false;
  return true;
}

// ---------------------------------------------------------------- reading

static bool before(const Entry &a, const Entry &b) {
  if (a.dir != b.dir) return a.dir;
  size_t n = std::min(a.name.size(), b.name.size());
  for (size_t i = 0; i < n; i++) {
    int x = tolower((unsigned char)a.name[i]), y = tolower((unsigned char)b.name[i]);
    if (x != y) return x < y;
  }
  return a.name.size() != b.name.size() ? a.name.size() < b.name.size() : a.name < b.name;
}

bool list(const std::string &root, const std::string &p, int offset, int max, std::vector<Entry> &out, int &total,
          std::string &why) {
  out.clear();
  total = 0;
  std::string dirPath = full(root, p);
  DIR *d = opendir(dirPath.c_str());
  if (!d) return why = kind(dirPath) == 1 ? "That's a file, not a folder." : "No such folder on the card.", false;
  std::vector<Entry> all;
  while (dirent *e = readdir(d)) {
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
    if (!utf8Ok(e->d_name, strlen(e->d_name))) continue;  // the answer is JSON: a name it can't hold is left out
    if ((int)all.size() >= LIST_MAX) break;
    Entry en;
    en.name = e->d_name;
#ifdef DT_DIR
    if (e->d_type == DT_DIR) en.dir = true;
    else if (e->d_type == DT_UNKNOWN) en.dir = kind(dirPath + "/" + en.name) == 2;
#else
    en.dir = kind(dirPath + "/" + en.name) == 2;
#endif
    en.locked = p == "/" ? lockedName(e->d_name) : locked(p);
    all.push_back(en);
  }
  closedir(d);
  std::sort(all.begin(), all.end(), before);
  total = all.size();
  if (offset < 0) offset = 0;
  for (int i = offset; i < total && i < offset + max; i++) {
    Entry &en = all[i];
    struct stat st = {};
    if (kind(dirPath + "/" + en.name, &st)) {
      en.size = en.dir ? 0 : (uint64_t)st.st_size;
      en.mtime = (int64_t)st.st_mtime;
    }
    out.push_back(en);
  }
  return true;
}

bool info(const std::string &root, const std::string &p, Entry &e, bool &exists, std::string &why) {
  struct stat st = {};
  int k = kind(full(root, p), &st);
  exists = k != 0;
  e = Entry();
  size_t slash = p.rfind('/');
  e.name = p == "/" ? "" : p.substr(slash + 1);
  e.locked = p == "/" ? false : locked(p);
  if (!exists) return true;
  e.dir = k == 2;
  e.size = e.dir ? 0 : (uint64_t)st.st_size;
  e.mtime = (int64_t)st.st_mtime;
  (void)why;
  return true;
}

bool readAt(const std::string &root, const std::string &p, long offset, int len, uint8_t *buf, int &n, uint64_t &size,
            std::string &why) {
  n = 0;
  struct stat st = {};
  int k = kind(full(root, p), &st);
  if (k == 0) return why = "No such file on the card.", false;
  if (k == 2) return why = "That's a folder.", false;
  size = st.st_size;
  if (len < 1 || len > CHUNK) return why = "len: 1 to " + std::to_string(CHUNK), false;
  if (offset < 0 || (uint64_t)offset > size) return why = "offset: past the end of the file", false;
  FILE *f = fopen(full(root, p).c_str(), "rb");
  if (!f) return why = "Can't open the file.", false;
  bool good = fseek(f, offset, SEEK_SET) == 0;
  if (good) n = fread(buf, 1, len, f), good = n > 0 || (uint64_t)offset == size;
  fclose(f);
  return good ? true : (why = "Can't read the file.", false);
}

// ---------------------------------------------------------------- changing

bool makeDir(const std::string &root, const std::string &p, std::string &why) {
  if (!changeable(p, why)) return false;
  if (kind(full(root, parentOf(p))) != 2) return why = "The folder it would go in isn't there.", false;
  int k = kind(full(root, p));
  if (k) return why = k == 2 ? "There is a folder of that name already." : "There is a file of that name already.", false;
  if (::mkdir(full(root, p).c_str(), 0775) != 0) return why = "Couldn't make the folder.", false;
  return true;
}

static bool emptyDir(const std::string &f) {
  DIR *d = opendir(f.c_str());
  if (!d) return false;
  bool empty = true;
  while (dirent *e = readdir(d))
    if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) {
      empty = false;
      break;
    }
  closedir(d);
  return empty;
}

bool erase(const std::string &root, const std::string &p, std::string &why) {
  if (!changeable(p, why)) return false;
  std::string f = full(root, p);
  int k = kind(f);
  if (k == 0) return why = "No such file or folder on the card.", false;
  if (k == 2) {
    if (!emptyDir(f)) return why = "The folder isn't empty: delete what's in it first.", false;
    if (::rmdir(f.c_str()) != 0) return why = "Couldn't delete the folder.", false;
    return true;
  }
  if (::remove(f.c_str()) != 0) return why = "Couldn't delete the file.", false;
  return true;
}

// ---------------------------------------------------------------- uploads

static const char *RECORD = "/.sticky/upload";

struct Record {
  long size = -1;
  std::string sha, path;
};

static bool readRecord(const std::string &root, Record &r) {
  FILE *f = fopen((root + RECORD).c_str(), "r");
  if (!f) return false;
  char line[PATH_MAX_BYTES + 80];
  std::string lines[4];
  int n = 0;
  while (n < 4 && fgets(line, sizeof line, f)) {
    lines[n] = line;
    while (lines[n].size() && (lines[n].back() == '\n' || lines[n].back() == '\r')) lines[n].pop_back();
    n++;
  }
  fclose(f);
  if (n < 4 || lines[0] != "sticky-upload 1") return false;
  char *end;
  r.size = strtol(lines[1].c_str(), &end, 10);
  r.sha = lines[2], r.path = lines[3];
  std::string norm, why;
  return *end == 0 && r.size >= 0 && r.sha.size() == 64 && path(r.path, norm, why) && norm == r.path && r.path != "/";
}

static bool writeRecord(const std::string &root, const Record &r) {
  std::string dir = root + "/.sticky";
  if (kind(dir) != 2 && ::mkdir(dir.c_str(), 0775) != 0) return false;
  FILE *f = fopen((root + RECORD).c_str(), "w");
  if (!f) return false;
  bool ok = fprintf(f, "sticky-upload 1\n%ld\n%s\n%s\n", r.size, r.sha.c_str(), r.path.c_str()) > 0;
  return (fclose(f) == 0) && ok;
}

// The folders of p (a file's path) that aren't there yet.
static bool makeParents(const std::string &root, const std::string &p, std::string &why) {
  for (size_t s = p.find('/', 1); s != std::string::npos; s = p.find('/', s + 1)) {
    std::string f = root + p.substr(0, s);
    int k = kind(f);
    if (k == 1) return why = "A file is in the way: " + p.substr(0, s), false;
    if (k == 0 && ::mkdir(f.c_str(), 0775) != 0) return why = "Couldn't make the folder " + p.substr(0, s), false;
  }
  return true;
}

void Upload::release() {
  if (f_) fclose(f_);
  f_ = nullptr;
}

void Upload::forget() {
  release();
  if (path_.size()) ::remove((root_ + path_ + ".part").c_str());
  ::remove((root_ + RECORD).c_str());
  path_.clear();
}

bool Upload::abort(const std::string &root) {
  if (root_ != root) path_.clear();
  root_ = root;
  bool was = f_ != nullptr || path_.size();
  if (path_.empty()) {  // nothing in memory: a record left from before a restart
    Record r;
    if (readRecord(root_, r)) path_ = r.path, was = true;
  }
  forget();
  return was;
}

void Upload::tick(uint32_t now) {
  if (f_ && now - at_ > IDLE_MS) release();
}

bool Upload::touches(const std::string &p) const { return path_.size() && p == path_ + ".part"; }

bool Upload::resume(const std::string &part, long have, std::string &why) {
  FILE *f = fopen(part.c_str(), "rb");
  if (!f) return why = "Can't read what came before.", false;
  uint8_t buf[1024];
  long left = have;
  while (left > 0) {
    size_t n = fread(buf, 1, std::min<long>(left, sizeof buf), f);
    if (!n) break;
    hash_.update(buf, n);
    left -= n;
  }
  fclose(f);
  if (left) return why = "Can't read what came before.", false;
  return true;
}

bool Upload::begin(const std::string &root, const std::string &p, long size, const std::string &sha, bool replace,
                   uint64_t freeBytes, uint32_t now, long &next, bool &exists, std::string &why) {
  exists = false;
  next = 0;
  release();
  root_ = root;
  if (!changeable(p, why)) return false;
  if (p.size() + 5 > PATH_MAX_BYTES) return why = "path: too long", false;
  if (size < 0 || size > MAX_SIZE) return why = "size: 0 to " + std::to_string(MAX_SIZE) + " bytes", false;
  uint8_t want[32];
  if (!unhex(sha, want, 32)) return why = "sha256: 64 hex digits", false;
  std::string want64 = hex(want, 32);  // lower case
  std::string target = root + p, part = target + ".part";
  int k = kind(target);
  if (k == 2) return why = "There is a folder of that name.", false;
  if (k == 1 && !replace) return exists = true, why = "There is a file of that name already.", false;
  if (!makeParents(root, p, why)) return false;

  Record rec;
  bool had = readRecord(root, rec);
  struct stat st = {};
  long have = kind(part, &st) == 1 ? (long)st.st_size : -1;
  hash_.start();
  if (had && rec.path == p && rec.size == size && rec.sha == want64 && have >= 0 && have <= size && resume(part, have, why)) {
    f_ = fopen(part.c_str(), "ab");
    if (!f_) return why = "Can't open the file on the card.", false;
    got_ = have;
  } else {
    hash_.start();
    if (had && rec.path != p) ::remove((root + rec.path + ".part").c_str());  // another file's, never finished
    if (have >= 0) ::remove(part.c_str());
    if ((uint64_t)size + RESERVE > freeBytes)
      return why = "Not enough room on the card: " + std::to_string((unsigned long long)(freeBytes / 1024)) +
                   " KB free, this file needs " + std::to_string((unsigned long long)((size + RESERVE) / 1024)) + " KB.",
             false;
    rec.path = p, rec.size = size, rec.sha = want64;
    if (!writeRecord(root, rec)) return why = "Couldn't write to the card.", false;
    f_ = fopen(part.c_str(), "wb");
    if (!f_) return why = "Can't make the file on the card.", false;
    got_ = 0;
  }
  path_ = p, sha_ = want64, size_ = size, replace_ = replace, at_ = now;
  next = got_;
  return true;
}

bool Upload::chunk(long offset, const uint8_t *data, size_t n, uint32_t now, long &next, std::string &why) {
  next = got_;
  if (!f_) return why = "no upload on: start with file_begin", false;
  if (offset != got_) return why = "expected offset " + std::to_string(got_), false;
  if (n < 1 || (long)n > size_ - got_) return why = "more data than the size given", false;
  // fsync: FAT writes the file's size into its folder only when told, and a part whose size the card
  // doesn't know is lost to a restart or a pulled card. A chunk at a time keeps the part good to go on from.
  if (fwrite(data, 1, n, f_) != n || fflush(f_) != 0 || fsync(fileno(f_)) != 0) {
    release();
    return why = "Couldn't write to the card: is it full?", false;
  }
  hash_.update(data, n);
  got_ += n, at_ = now;
  next = got_;
  return true;
}

bool Upload::end(std::string &why) {
  if (!f_) return why = "no upload on", false;
  if (got_ != size_) return why = "only " + std::to_string(got_) + " of " + std::to_string(size_) + " bytes came", false;
  bool closed = fclose(f_) == 0;
  f_ = nullptr;
  uint8_t got[32];
  hash_.finish(got);
  if (!closed) return why = "Couldn't write to the card.", false;
  std::string target = root_ + path_, part = target + ".part";
  if (hex(got, 32) != sha_) {
    forget();
    return why = "The file arrived damaged (its SHA-256 differs). Try again.", false;
  }
  int k = kind(target);
  if (k == 2) return why = "There is a folder of that name.", false;
  if (k == 1 && ::remove(target.c_str()) != 0) return why = "Couldn't replace the file that was there.", false;
  if (::rename(part.c_str(), target.c_str()) != 0) return why = "Couldn't put the file in place.", false;
  ::remove((root_ + RECORD).c_str());
  path_.clear();
  return true;
}

}  // namespace cardfiles
