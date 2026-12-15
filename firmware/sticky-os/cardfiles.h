// Files on the microSD card, for the setup app's Files page (the file_* ops,
// docs/protocol.md): list a folder, make one, delete a file or an empty
// folder, read a file in pieces, and take a file in pieces, resumably, checked
// by its SHA-256.
//
// Plain C++ over stdio, dirent and stat (no Arduino), so the same code runs on
// the board, where the card is mounted at "/sd", and in a test on a computer
// with a folder standing in for the card (firmware/test/files/run.sh). The
// protocol side (JSON, the card being in) is the sketch's: sdfiles.ino.
//
// Paths are the card's own, from its top: "/books/Hesse/Demian.fb2". A path
// from a request is checked before anything is done with it (path()): no "."
// or "..", none of the characters FAT can't hold, at most PATH_MAX_BYTES; it
// can't reach out of the card's folder. The board's own folders at the top,
// .sticky (Books' converted copies, the upload record), apps (installed apps)
// and System Volume Information, any case, are locked: they and everything in
// them can be listed and read, never changed.
//
// An upload goes into <path>.part and replaces <path> only once its size and
// SHA-256 check out. What it is (path, size, SHA-256) is kept in
// .sticky/upload, so the same file sent again after a pulled cable or a
// restart goes on from the bytes already on the card.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string>
#include <vector>

namespace cardfiles {

static const int PAGE = 40;              // file_list's entries at most
static const int CHUNK = 3072;           // bytes of a file_chunk or file_read, before base64 (as photos)
static const size_t PATH_MAX_BYTES = 240;  // a path from the card's top, ".part" left room for
static const int LIST_MAX = 4000;        // a folder's entries read at most (sorted, then paged)
static const uint64_t RESERVE = 64 * 1024;  // left free on the card by an upload
static const uint32_t IDLE_MS = 30000;   // an upload with no chunk this long lets go of its file (the part stays)
static const long MAX_SIZE = 0x7FFFFFFF; // one file at most (the protocol's numbers are 32-bit)

// SHA-256, plain C++.
struct Sha256 {
  uint32_t h[8];
  uint64_t bits;
  uint8_t buf[64];
  size_t n;
  void start();
  void update(const uint8_t *p, size_t len);
  void finish(uint8_t out[32]);
};
// CRC-32 (zlib's), of one chunk: a line that lost bytes on the way and still decodes is sent again.
uint32_t crc32(const uint8_t *p, size_t n);
std::string hex(const uint8_t *p, size_t n);
bool unhex(const std::string &s, uint8_t *out, size_t n);  // exactly 2n hex digits, any case

bool utf8Ok(const char *s, size_t n);

// A request's path made the card's own: "/" + its parts joined by "/" ("/" is
// the card's top). False, with why, if it isn't one.
bool path(const std::string &in, std::string &out, std::string &why);
// In one of the board's own folders (or one of them itself).
bool locked(const std::string &p);
bool lockedName(const char *topName);  // a name at the card's top that is locked

struct Entry {
  std::string name;
  bool dir = false, locked = false;
  uint64_t size = 0;  // 0 for a folder
  int64_t mtime = 0;  // as the card has it; 0 unknown
};

// Folders first, then by name (letters' case aside). total: the folder's
// entries, of which at most `max` from `offset` are in out. False, with why.
bool list(const std::string &root, const std::string &p, int offset, int max, std::vector<Entry> &out, int &total,
          std::string &why);
bool info(const std::string &root, const std::string &p, Entry &e, bool &exists, std::string &why);
bool makeDir(const std::string &root, const std::string &p, std::string &why);
bool erase(const std::string &root, const std::string &p, std::string &why);  // a file, or an empty folder
// Up to len bytes (at most CHUNK) of a file from offset into buf; n the count, size the file's.
bool readAt(const std::string &root, const std::string &p, long offset, int len, uint8_t *buf, int &n, uint64_t &size,
          std::string &why);

// One upload at a time.
class Upload {
 public:
  // begin: freeBytes the card's free space. exists: the file is there and
  // replace wasn't asked (false is returned, nothing changed). next: where to
  // go on from (0, or the bytes already in the part).
  bool begin(const std::string &root, const std::string &p, long size, const std::string &sha, bool replace,
             uint64_t freeBytes, uint32_t now, long &next, bool &exists, std::string &why);
  // A chunk at offset (it must be next). next: where to go on from, whether it took the chunk or not.
  bool chunk(long offset, const uint8_t *data, size_t n, uint32_t now, long &next, std::string &why);
  bool end(std::string &why);  // checks the size and the SHA-256, then puts it in place
  bool abort(const std::string &root);  // drops it, part and all (one left from before a restart too): true if there was one
  void release();              // lets go of the file, keeping the part and the record (idle, a card out)
  void tick(uint32_t now);     // from the loop: release() after IDLE_MS with nothing
  bool on() const { return f_ != nullptr; }
  long got() const { return got_; }  // the bytes in the part so far
  const std::string &target() const { return path_; }  // the card's path ("" with none)
  // The upload's own files: the target or its part, or a folder holding them.
  bool touches(const std::string &p) const;

 private:
  bool resume(const std::string &part, long have, std::string &why);
  void forget();  // the record and the part
  std::string root_, path_, sha_;
  long size_ = 0, got_ = 0;
  uint32_t at_ = 0;
  bool replace_ = false;
  FILE *f_ = nullptr;
  Sha256 hash_;
};

}  // namespace cardfiles
