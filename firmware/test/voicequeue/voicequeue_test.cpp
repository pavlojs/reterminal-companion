// Host-side unit tests for voicequeue.h: the voice queue's rules.
#include <cstdio>
#include <cstring>
#include "voicequeue.h"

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

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static void retryable() {
  // No network, no answer, a client error before any status: wait and try again.
  CHECK(voiceRetryable(0));
  CHECK(voiceRetryable(-1));
  CHECK(voiceRetryable(-11));
  // The key, the credit, a timeout, a limit: these pass once they're sorted out.
  CHECK(voiceRetryable(401));
  CHECK(voiceRetryable(402));
  CHECK(voiceRetryable(403));
  CHECK(voiceRetryable(408));
  CHECK(voiceRetryable(429));
  // The service down.
  CHECK(voiceRetryable(500));
  CHECK(voiceRetryable(502));
  CHECK(voiceRetryable(503));
  // About the recording itself: sending it again would be refused again.
  CHECK(!voiceRetryable(400));
  CHECK(!voiceRetryable(404));
  CHECK(!voiceRetryable(413));
  CHECK(!voiceRetryable(415));
  CHECK(!voiceRetryable(422));
}

static void backoff() {
  CHECK(voiceBackoffMs(0) == 0);
  CHECK(voiceBackoffMs(-3) == 0);
  CHECK(voiceBackoffMs(1) == 30000);
  CHECK(voiceBackoffMs(3) == 30000);
  CHECK(voiceBackoffMs(4) == 300000);
  CHECK(voiceBackoffMs(50) == 300000);
}

static void names() {
  char a[24], b[24], c[24];
  voiceName(a, sizeof a, 1797189237L, 42);
  CHECK(!strcmp(a, "1797189237-0042.wav"));
  voiceName(b, sizeof b, 1797189237L, 10042);  // the sequence wraps at four digits
  CHECK(!strcmp(b, "1797189237-0042.wav"));
  // Zero-padded, so a name sorts by time even across a power of ten.
  voiceName(a, sizeof a, 999999999L, 7);
  voiceName(b, sizeof b, 1000000000L, 0);
  CHECK(strcmp(a, b) < 0);
  // Two in the same second keep their order.
  voiceName(a, sizeof a, 1797189237L, 1);
  voiceName(b, sizeof b, 1797189237L, 2);
  CHECK(strcmp(a, b) < 0);
  // A clock not set yet (before 1970) doesn't make a name that sorts wrong or breaks the pattern.
  voiceName(c, sizeof c, -5L, 3);
  CHECK(!strcmp(c, "0000000000-0003.wav"));
  CHECK(voiceIsRecording(a));
}

static void recordings() {
  CHECK(voiceIsRecording("1797189237-0042.wav"));
  CHECK(!voiceIsRecording("1797189237-0042.wav.tmp"));  // half written
  CHECK(!voiceIsRecording(".1797189237-0042.wav"));     // hidden (macOS leaves these)
  CHECK(!voiceIsRecording(".wav"));
  CHECK(!voiceIsRecording("wav"));
  CHECK(!voiceIsRecording(""));
  CHECK(!voiceIsRecording("notes.txt"));
}

static void header() {
  uint8_t h[44];
  memset(h, 0xAA, sizeof h);
  voiceWavHeader(h, 16000, 16000);  // a second at 16 kHz
  CHECK(!memcmp(h, "RIFF", 4));
  CHECK(le32(h + 4) == 36 + 32000);
  CHECK(!memcmp(h + 8, "WAVE", 4));
  CHECK(!memcmp(h + 12, "fmt ", 4));
  CHECK(le32(h + 16) == 16);
  CHECK(le16(h + 20) == 1);      // PCM
  CHECK(le16(h + 22) == 1);      // mono
  CHECK(le32(h + 24) == 16000);  // samples a second
  CHECK(le32(h + 28) == 32000);  // bytes a second
  CHECK(le16(h + 32) == 2);
  CHECK(le16(h + 34) == 16);
  CHECK(!memcmp(h + 36, "data", 4));
  CHECK(le32(h + 40) == 32000);
  // The longest note, 30 s.
  voiceWavHeader(h, 30 * 16000, 16000);
  CHECK(le32(h + 40) == 960000);
  CHECK(le32(h + 4) == 960036);
}

int main() {
  retryable();
  backoff();
  names();
  recordings();
  header();
  printf("voice queue: %d passed, %d failed\n", passed, failed);
  return failed ? 1 : 0;
}
