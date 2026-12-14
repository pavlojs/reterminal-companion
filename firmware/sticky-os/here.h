// Weather away from home: how far the town found from the internet address
// is from home, and how that reads. Plain C++, no Arduino, so
// firmware/test/here checks it on a computer; net.cpp finds the town,
// sticky-os.ino draws.
#pragma once
#include <stddef.h>

// The great-circle distance, in km.
double hereDistanceKm(double lat1, double lon1, double lat2, double lon2);
// A distance as it reads on the screen, with a dot: "300 m", "1.5 km", "15 km".
void hereDistanceText(double km, char *out, size_t size);
