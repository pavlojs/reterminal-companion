// Just enough JSON for the small replies read in plain C++ (spend.cpp,
// here.cpp): positions in the text, -1 for none. No Arduino, so the host
// tests build it too.
#pragma once
#include <stddef.h>

namespace js {
long skipSpace(const char *s, long i);
// Past the value at i: a string, an object, an array, a number or a word
// (true, false, null). -1 when the text ends first.
long skipValue(const char *s, long i);
// Where the value of the object's member `name` starts; the object starts at
// i. -1 when it has none, or i isn't an object.
long member(const char *s, long i, const char *name);
// The number at i; false for null, a string, or nothing there.
bool number(const char *s, long i, double &out);
// The short string at i (no escapes in the ones read here); "" for null.
void text(const char *s, long i, char *out, size_t size);
}  // namespace js
