// geo.h — distâncias e rumos (comum às apps).
#pragma once
#include <math.h>

inline double geoRad(double d) { return d * M_PI / 180.0; }

inline double haversineKm(double lat1, double lon1, double lat2, double lon2) {
  double dlat = geoRad(lat2 - lat1), dlon = geoRad(lon2 - lon1);
  double a = sin(dlat / 2) * sin(dlat / 2) + cos(geoRad(lat1)) * cos(geoRad(lat2)) * sin(dlon / 2) * sin(dlon / 2);
  return 6371.0 * 2 * atan2(sqrt(a), sqrt(1 - a));
}

inline double bearingDeg(double lat1, double lon1, double lat2, double lon2) {
  double p1 = geoRad(lat1), p2 = geoRad(lat2), dl = geoRad(lon2 - lon1);
  double y = sin(dl) * cos(p2);
  double x = cos(p1) * sin(p2) - sin(p1) * cos(p2) * cos(dl);
  return fmod(atan2(y, x) * 180.0 / M_PI + 360.0, 360.0);
}
