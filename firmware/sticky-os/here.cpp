#include "here.h"

#include <math.h>
#include <stdio.h>

double hereDistanceKm(double lat1, double lon1, double lat2, double lon2) {
  const double R = 6371.0088, rad = 3.14159265358979323846 / 180;
  double dLat = (lat2 - lat1) * rad, dLon = (lon2 - lon1) * rad;
  double a = sin(dLat / 2) * sin(dLat / 2) + cos(lat1 * rad) * cos(lat2 * rad) * sin(dLon / 2) * sin(dLon / 2);
  return 2 * R * asin(fmin(1.0, sqrt(a)));
}

void hereDistanceText(double km, char *out, size_t size) {
  long tenths = km > 0 ? lround(km * 10) : 0;  // to the 100 m: no closer than that
  if (tenths < 10) snprintf(out, size, "%ld m", tenths * 100);
  else if (tenths < 100) snprintf(out, size, "%ld.%ld km", tenths / 10, tenths % 10);
  else snprintf(out, size, "%ld km", lround(km));
}
