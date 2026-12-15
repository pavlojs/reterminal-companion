// Files on the microSD card, for the setup app's Files page: the file_* ops of
// the setup protocol (docs/protocol.md), over the cable or Bluetooth. What they
// do is cardfiles.cpp's (plain C++, tested on a computer); here, the JSON and
// the card itself (in, mounted, swapped).
//
//   file_list   {path, offset}               up to 40 entries {name, dir, size, mtime, locked}, total, the card's room
//   file_stat   {path}                       exists, and the entry
//   file_mkdir  {path}   file_delete {path}  a folder; a file or an empty folder
//   file_begin  {path, size, sha256, replace} into <path>.part; next: where to go on from
//   file_chunk  {offset, data}               base64 of up to 3072 bytes; next
//   file_end                                 checks the size and the SHA-256, then puts it in place
//   file_abort                               drops it, part and all
//   file_read   {path, offset, len}          base64 of up to 3072 bytes, and the file's size
//
// Listing and reading also answer a gated (read-only) link; changing doesn't.

static cardfiles::Upload filesUp;
static unsigned filesCardGen;  // the card the upload's file is open on
static uint8_t *filesBuf;      // PSRAM: one chunk

static bool filesFail(String &rest, const String &why) {
  rest = ",\"error\":" + pj::esc(why);
  return false;
}

static String filesU64(uint64_t v) {
  char b[24];
  snprintf(b, sizeof b, "%llu", (unsigned long long)v);
  return b;
}

static String filesRoom() {
  uint64_t t = 0, f = 0;
  if (esp_vfs_fat_info(CARD_ROOT, &t, &f) != ESP_OK) return ",\"card\":{}";
  return ",\"card\":{\"total\":" + filesU64(t) + ",\"free\":" + filesU64(f) + "}";
}

static String filesEntry(const cardfiles::Entry &e) {
  String s = "{\"name\":" + pj::esc(String(e.name.c_str())) + ",\"dir\":" + (e.dir ? "true" : "false");
  if (!e.dir) s += ",\"size\":" + filesU64(e.size);
  if (e.mtime > 0) s += ",\"mtime\":" + filesU64(e.mtime);
  if (e.locked) s += ",\"locked\":true";
  return s + "}";
}

// The request's "path", made the card's own.
static bool filesPath(const pj::Val &doc, std::string &p, String &rest) {
  pj::Val v;
  String in;
  if (!pj::member(doc, "path", v) || !pj::str(v, in)) return filesFail(rest, "no path");
  std::string why;
  if (!cardfiles::path(std::string(in.c_str(), in.length()), p, why)) return filesFail(rest, why.c_str());
  return true;
}

static long filesNum(const pj::Val &doc, const char *key, long dflt) {
  pj::Val v;
  long n;
  return pj::member(doc, key, v) && pj::num(v, n) ? n : dflt;
}

// What the board shows from the card may have changed: the Photos app lists the card's again.
static void filesChanged() { photosReady = false; }

void filesTick() {
  filesUp.tick(millis());
  if (filesUp.on() && (!cardIn() || cardGeneration() != filesCardGen)) filesUp.release();  // the card went out: the part stays on it
}

void filesInfo(String &s) {
  s += String(",\"files\":{\"v\":1,\"chunk\":") + cardfiles::CHUNK + ",\"page\":" + cardfiles::PAGE + ",\"card\":" + (cardIn() ? "true" : "false") + "}";
}

bool fileOp(const String &op, const pj::Val &doc, bool readOnly, bool &ok, String &rest) {
  if (!op.startsWith("file_")) return false;
  bool reads = op == "file_list" || op == "file_stat" || op == "file_read";
  bool known = reads || op == "file_mkdir" || op == "file_delete" || op == "file_begin" || op == "file_chunk" || op == "file_end" || op == "file_abort";
  if (!known) return false;
  rest = "";
  ok = false;
  if (!reads && readOnly) return filesFail(rest, "read-only"), true;
  if (!cardMount()) {
    filesUp.release();
    return filesFail(rest, cardIn() ? "The board can't read the microSD card (is it FAT32 or exFAT?)." : "No microSD card in the board."), true;
  }
  if (filesUp.on() && cardGeneration() != filesCardGen) filesUp.release();
  if (!filesBuf) filesBuf = (uint8_t *)heap_caps_malloc(cardfiles::CHUNK + 8, MALLOC_CAP_SPIRAM);
  if (!filesBuf) return filesFail(rest, "no memory"), true;
  std::string p, why;
  if (op != "file_chunk" && op != "file_end" && op != "file_abort" && !filesPath(doc, p, rest)) return true;

  if (op == "file_list") {
    std::vector<cardfiles::Entry> got;
    int total = 0;
    long offset = filesNum(doc, "offset", 0);
    if (!cardfiles::list(CARD_ROOT, p, offset, cardfiles::PAGE, got, total, why)) return filesFail(rest, why.c_str()), true;
    rest = ",\"path\":" + pj::esc(String(p.c_str())) + ",\"offset\":" + offset + ",\"total\":" + total;
    if (cardfiles::locked(p)) rest += ",\"locked\":true";
    rest += ",\"entries\":[";
    for (size_t i = 0; i < got.size(); i++) rest += (i ? "," : "") + filesEntry(got[i]);
    rest += "]" + filesRoom();
    return ok = true, true;
  }
  if (op == "file_stat") {
    cardfiles::Entry e;
    bool exists;
    cardfiles::info(CARD_ROOT, p, e, exists, why);
    rest = String(",\"exists\":") + (exists ? "true" : "false");
    if (exists) rest += ",\"entry\":" + filesEntry(e);
    return ok = true, true;
  }
  if (op == "file_read") {
    int n = 0;
    uint64_t size = 0;
    long len = filesNum(doc, "len", cardfiles::CHUNK);
    if (!cardfiles::readAt(CARD_ROOT, p, filesNum(doc, "offset", 0), (int)constrain(len, 0L, (long)cardfiles::CHUNK + 1), filesBuf, n, size, why))
      return filesFail(rest, why.c_str()), true;
    size_t b64cap = (n + 2) / 3 * 4 + 4, b64n = 0;
    unsigned char *b64 = (unsigned char *)heap_caps_malloc(b64cap, MALLOC_CAP_SPIRAM);
    if (!b64 || mbedtls_base64_encode(b64, b64cap, &b64n, filesBuf, n) != 0) {
      heap_caps_free(b64);
      return filesFail(rest, "no memory"), true;
    }
    rest = ",\"size\":" + filesU64(size) + ",\"data\":\"";
    rest.concat((const char *)b64, b64n);
    rest += "\"";
    heap_caps_free(b64);
    return ok = true, true;
  }
  if (op == "file_mkdir") {
    if (!cardfiles::makeDir(CARD_ROOT, p, why)) return filesFail(rest, why.c_str()), true;
    Serial.printf("files: made %s\n", p.c_str());
    return ok = true, true;
  }
  if (op == "file_delete") {
    if (filesUp.touches(p)) filesUp.abort(CARD_ROOT);
    if (!cardfiles::erase(CARD_ROOT, p, why)) return filesFail(rest, why.c_str()), true;
    Serial.printf("files: deleted %s\n", p.c_str());
    filesChanged();
    rest = filesRoom();
    return ok = true, true;
  }
  if (op == "file_begin") {
    pj::Val v;
    String sha;
    bool replace = false, exists = false;
    long size = filesNum(doc, "size", -1), next = 0;
    if (!pj::member(doc, "sha256", v) || !pj::str(v, sha)) return filesFail(rest, "no sha256"), true;
    if (pj::member(doc, "replace", v)) pj::boolean(v, replace);
    uint64_t t = 0, f = 0;
    esp_vfs_fat_info(CARD_ROOT, &t, &f);
    if (!filesUp.begin(CARD_ROOT, p, size, sha.c_str(), replace, f, millis(), next, exists, why)) {
      rest = ",\"error\":" + pj::esc(why.c_str());
      if (exists) rest += ",\"exists\":true";
      return true;
    }
    filesCardGen = cardGeneration();
    Serial.printf("files: upload of %s, %ld bytes, from %ld\n", p.c_str(), size, next);
    rest = String(",\"chunk\":") + cardfiles::CHUNK + ",\"next\":" + next;
    return ok = true, true;
  }
  if (op == "file_chunk") {
    pj::Val v;
    long offset = filesNum(doc, "offset", -1), next = 0;
    if (!pj::member(doc, "data", v) || v.type != pj::STR) return filesFail(rest, "no data"), true;
    // Base64 has no escapes: decode straight from the request, no copy.
    const unsigned char *b64 = (const unsigned char *)v.p + 1;
    size_t b64n = v.n - 2, n = 0;
    if (b64n > (cardfiles::CHUNK + 2) / 3 * 4 || memchr(b64, '\\', b64n) ||
        mbedtls_base64_decode(filesBuf, cardfiles::CHUNK + 8, &n, b64, b64n) != 0 || n == 0 || n > (size_t)cardfiles::CHUNK)
    {  // with "next": a line garbled on the way (another program writing to the port) is sent again
      rest = ",\"error\":\"data: base64 of 1 to " + String(cardfiles::CHUNK) + " bytes\"";
      if (filesUp.on()) rest += String(",\"next\":") + filesUp.got();
      return true;
    }
    // "crc" (CRC-32 of the bytes, 8 hex digits, optional): a line that lost characters on the way can still be base64.
    String crc;
    if (pj::member(doc, "crc", v) && pj::str(v, crc) && strtoul(crc.c_str(), nullptr, 16) != cardfiles::crc32(filesBuf, n)) {
      rest = ",\"error\":\"data: damaged on the way (CRC-32)\"";
      if (filesUp.on()) rest += String(",\"next\":") + filesUp.got();
      return true;
    }
    ok = filesUp.chunk(offset, filesBuf, n, millis(), next, why);
    rest = ok ? String(",\"next\":") + next : ",\"error\":" + pj::esc(why.c_str()) + (filesUp.on() ? String(",\"next\":") + next : String());
    return true;
  }
  if (op == "file_end") {
    std::string target = filesUp.target();
    if (!filesUp.end(why)) return filesFail(rest, why.c_str()), true;
    Serial.printf("files: %s saved\n", target.c_str());
    filesChanged();
    cardfiles::Entry e;
    bool exists;
    cardfiles::info(CARD_ROOT, target, e, exists, why);
    rest = ",\"path\":" + pj::esc(String(target.c_str())) + ",\"entry\":" + filesEntry(e) + filesRoom();
    return ok = true, true;
  }
  // file_abort
  bool was = filesUp.abort(CARD_ROOT);
  rest = String(",\"aborted\":") + (was ? "true" : "false");
  return ok = true, true;
}
