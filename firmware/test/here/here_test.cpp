// Host-side unit tests for here.cpp: how far the town found away from home
// is from home, and how that distance reads in Weather.
#include <cmath>
#include <cstdio>
#include <cstring>
#include "here.h"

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

static bool textIs(double km, const char *want) {
  char out[24];
  hereDistanceText(km, out, sizeof out);
  if (strcmp(out, want)) fprintf(stderr, "  %g km reads \"%s\", not \"%s\"\n", km, out, want);
  return !strcmp(out, want);
}

static void distances() {
  CHECK(hereDistanceKm(52.5, 7.95, 52.5, 7.95) == 0);
  CHECK(std::fabs(hereDistanceKm(0, 0, 0, 1) - 111.195) < 0.01);     // a degree along the equator
  CHECK(std::fabs(hereDistanceKm(0, 0, 1, 0) - 111.195) < 0.01);     // and along a meridian
  CHECK(std::fabs(hereDistanceKm(90, 0, -90, 0) - 20015.1) < 0.1);   // pole to pole
  CHECK(std::fabs(hereDistanceKm(0, 0, 0, 180) - 20015.1) < 0.1);    // the far side: no NaN
  CHECK(std::fabs(hereDistanceKm(52.5, 7.95, 52.5, 8.2) - hereDistanceKm(52.5, 8.2, 52.5, 7.95)) < 1e-9);
  CHECK(std::fabs(hereDistanceKm(52.5, 179.9, 52.5, -179.9) - hereDistanceKm(52.5, -0.1, 52.5, 0.1)) < 1e-6);  // across the date line
  // Two decimals of a degree, as the settings and the lookup keep them: about a kilometre.
  CHECK(std::fabs(hereDistanceKm(52.50, 7.95, 52.51, 7.95) - 1.112) < 0.01);
}

static void reading() {
  CHECK(textIs(0, "0 m"));
  CHECK(textIs(0.04, "0 m"));
  CHECK(textIs(0.26, "300 m"));
  CHECK(textIs(0.94, "900 m"));
  CHECK(textIs(0.96, "1.0 km"));
  CHECK(textIs(1.5, "1.5 km"));
  CHECK(textIs(9.94, "9.9 km"));
  CHECK(textIs(9.96, "10 km"));
  CHECK(textIs(15.2, "15 km"));
  CHECK(textIs(1234.4, "1234 km"));
  CHECK(textIs(-3, "0 m"));
  CHECK(textIs(NAN, "0 m"));
}

int main() {
  distances();
  reading();
  printf("here: %d passed, %d failed\n", passed, failed);
  return failed ? 1 : 0;
}
