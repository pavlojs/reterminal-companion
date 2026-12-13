// The voice queue's rules, apart from the card and the network so a computer
// can test them (firmware/test/voicequeue). Notes keeps a voice note on the
// microSD card until its words are kept; these say which failures it waits
// out, how long between tries, how a recording is named and its WAV header.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

// A failure that may pass keeps the recording for another try: no network or
// no answer (codes 0 and below), the key (401, 403), the credit (402), a
// timeout (408), a limit (429) or the service down (5xx). Any other refusal is
// about the recording itself and isn't sent again until the settings change.
inline bool voiceRetryable(int code) {
  return code <= 0 || code == 401 || code == 402 || code == 403 || code == 408 || code == 429 || code >= 500;
}

// The wait after `fails` failures in a row: none, then 30 s, then 5 minutes from the fourth.
inline uint32_t voiceBackoffMs(int fails) { return fails <= 0 ? 0 : fails > 3 ? 300000u : 30000u; }

// A recording's file name, after when it was made, so the names sort oldest
// first: "1797189237-0042.wav". `seq` keeps two in the same second apart.
inline void voiceName(char *out, size_t n, long epoch, unsigned seq) {
  snprintf(out, n, "%010ld-%04u.wav", epoch < 0 ? 0L : epoch, seq % 10000);
}

// A waiting recording, as opposed to one half written (".tmp") or a hidden file.
inline bool voiceIsRecording(const char *name) {
  size_t l = strlen(name);
  return l > 4 && name[0] != '.' && !strcmp(name + l - 4, ".wav");
}

// The 44-byte header of 16-bit mono PCM at `rate`, `samples` long.
inline void voiceWavHeader(uint8_t h[44], uint32_t samples, uint32_t rate) {
  auto u32 = [&](int at, uint32_t v) { for (int i = 0; i < 4; i++) h[at + i] = (uint8_t)(v >> (8 * i)); };
  auto u16 = [&](int at, uint16_t v) { h[at] = (uint8_t)v; h[at + 1] = (uint8_t)(v >> 8); };
  uint32_t bytes = samples * 2;
  memcpy(h, "RIFF", 4);
  u32(4, 36 + bytes);
  memcpy(h + 8, "WAVEfmt ", 8);
  u32(16, 16);         // the fmt chunk's size
  u16(20, 1);          // PCM
  u16(22, 1);          // mono
  u32(24, rate);
  u32(28, rate * 2);   // bytes a second
  u16(32, 2);          // bytes a sample
  u16(34, 16);         // bits a sample
  memcpy(h + 36, "data", 4);
  u32(40, bytes);
}
