#include "jsonscan.h"

#include <stdlib.h>
#include <string.h>

namespace js {

long skipSpace(const char *s, long i) {
  while (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t') i++;
  return i;
}

long skipValue(const char *s, long i) {
  if (i < 0) return -1;
  i = skipSpace(s, i);
  if (s[i] == '"') {
    for (i++; s[i] && s[i] != '"'; i++)
      if (s[i] == '\\' && s[i + 1]) i++;
    return s[i] ? i + 1 : -1;
  }
  if (s[i] == '{' || s[i] == '[') {
    int depth = 0;
    while (s[i]) {
      if (s[i] == '"') {
        i = skipValue(s, i);
        if (i < 0) return -1;
        continue;
      }
      if (s[i] == '{' || s[i] == '[') depth++;
      else if ((s[i] == '}' || s[i] == ']') && --depth == 0) return i + 1;
      i++;
    }
    return -1;
  }
  long start = i;
  while (s[i] && !strchr(",}] \n\r\t", s[i])) i++;
  return i > start ? i : -1;
}

long member(const char *s, long i, const char *name) {
  if (i < 0) return -1;
  i = skipSpace(s, i);
  if (s[i] != '{') return -1;
  size_t n = strlen(name);
  i = skipSpace(s, i + 1);
  while (s[i] == '"') {
    long key = i + 1, end = skipValue(s, i);
    if (end < 0) return -1;
    bool match = end - 1 - key == (long)n && !strncmp(s + key, name, n);
    i = skipSpace(s, end);
    if (s[i] != ':') return -1;
    long value = skipSpace(s, i + 1);
    if (match) return value;
    i = skipValue(s, value);
    if (i < 0) return -1;
    i = skipSpace(s, i);
    if (s[i] == ',') i = skipSpace(s, i + 1);
  }
  return -1;
}

bool number(const char *s, long i, double &out) {
  if (i < 0 || !(s[i] == '-' || (s[i] >= '0' && s[i] <= '9'))) return false;
  out = strtod(s + i, nullptr);
  return true;
}

void text(const char *s, long i, char *out, size_t size) {
  size_t n = 0;
  if (i >= 0 && s[i] == '"')
    for (i++; s[i] && s[i] != '"' && n + 1 < size; i++) out[n++] = s[i];
  out[n] = 0;
}

}  // namespace js
