#include "ham/astro.h"

#include <math.h>

namespace astro {
namespace {

constexpr double DEG = M_PI / 180.0;
constexpr double RE_KM = 6378.14;
constexpr double AU_KM = 149597870.7;

double norm360(double a) {
  a = fmod(a, 360.0);
  return a < 0 ? a + 360.0 : a;
}

// Tempo sideral médio de Greenwich (graus).
double gmstDeg(double jd) {
  const double d = jd - 2451545.0, T = d / 36525.0;
  return norm360(280.46061837 + 360.98564736629 * d + 0.000387933 * T * T - T * T * T / 38710000.0);
}

double obliquity(double T, double omega) {
  const double e0 = 23.0 + (26.0 + (21.448 - T * (46.815 + T * (0.00059 - T * 0.001813))) / 60.0) / 60.0;
  return e0 + 0.00256 * cos(omega * DEG);
}

// Eclíptica aparente do Sol: longitude (graus) e distância (km).
void sunEcliptic(double jd, double& lambda, double& distKm, double& eps) {
  const double T = (jd - 2451545.0) / 36525.0;
  const double L0 = norm360(280.46646 + T * (36000.76983 + 0.0003032 * T));
  const double M = 357.52911 + T * (35999.05029 - 0.0001537 * T);
  const double e = 0.016708634 - T * (0.000042037 + 0.0000001267 * T);
  const double Mr = M * DEG;
  const double C = (1.914602 - T * (0.004817 + 0.000014 * T)) * sin(Mr) + (0.019993 - 0.000101 * T) * sin(2 * Mr) +
                   0.000289 * sin(3 * Mr);
  const double trueLong = L0 + C;
  const double nu = (M + C) * DEG;
  const double R = 1.000001018 * (1 - e * e) / (1 + e * cos(nu));
  const double omega = 125.04 - 1934.136 * T;
  lambda = trueLong - 0.00569 - 0.00478 * sin(omega * DEG);
  distKm = R * AU_KM;
  eps = obliquity(T, omega);
}

// Coordenadas eclípticas → equatoriais (graus).
void eclToEq(double lambda, double beta, double eps, double& ra, double& dec) {
  const double l = lambda * DEG, b = beta * DEG, e = eps * DEG;
  ra = norm360(atan2(sin(l) * cos(e) - tan(b) * sin(e), cos(l)) / DEG);
  dec = asin(sin(b) * cos(e) + cos(b) * sin(e) * sin(l)) / DEG;
}

// Geocêntrico (ra, dec, distância) → azimute/elevação topocêntricos.
void topo(double jd, double lat, double lon, double ra, double dec, double distKm, double& az, double& el) {
  const double lst = (gmstDeg(jd) + lon) * DEG;
  const double phi = lat * DEG;
  // vector do astro e do observador no referencial equatorial (km)
  const double cd = cos(dec * DEG);
  double x = distKm * cd * cos(ra * DEG), y = distKm * cd * sin(ra * DEG), z = distKm * sin(dec * DEG);
  // elipsoide (achatamento 1/298.257)
  const double f = 1 / 298.257, u = atan((1 - f) * tan(phi));
  const double rc = RE_KM * cos(u), rs = RE_KM * (1 - f) * sin(u);
  x -= rc * cos(lst);
  y -= rc * sin(lst);
  z -= rs;
  const double r = sqrt(x * x + y * y + z * z);
  const double raT = atan2(y, x), decT = asin(z / r);
  const double H = lst - raT;
  el = asin(sin(phi) * sin(decT) + cos(phi) * cos(decT) * cos(H)) / DEG;
  az = norm360(atan2(-cos(decT) * sin(H), sin(decT) * cos(phi) - cos(decT) * cos(H) * sin(phi)) / DEG);
}

// Lua geocêntrica: longitude/latitude eclípticas aparentes (graus) e distância (km).
struct Term {
  int8_t d, m, mp, f;
  int32_t a, b;  // Σl (seno) e Σr (cosseno)
};
const Term LR[] = {
    {0, 0, 1, 0, 6288774, -20905355}, {2, 0, -1, 0, 1274027, -3699111}, {2, 0, 0, 0, 658314, -2955968},
    {0, 0, 2, 0, 213618, -569925},    {0, 1, 0, 0, -185116, 48888},     {0, 0, 0, 2, -114332, -3149},
    {2, 0, -2, 0, 58793, 246158},     {2, -1, -1, 0, 57066, -152138},   {2, 0, 1, 0, 53322, -170733},
    {2, -1, 0, 0, 45758, -204586},    {0, 1, -1, 0, -40923, -129620},   {1, 0, 0, 0, -34720, 108743},
    {0, 1, 1, 0, -30383, 104755},     {2, 0, 0, -2, 15327, 10321},      {0, 0, 1, 2, -12528, 0},
    {0, 0, 1, -2, 10980, 79661},      {4, 0, -1, 0, 10675, -34782},     {0, 0, 3, 0, 10034, -23210},
    {4, 0, -2, 0, 8548, -21636},      {2, 1, -1, 0, -7888, 24208},      {2, 1, 0, 0, -6766, 30824},
    {1, 0, -1, 0, -5163, -8379},      {1, 1, 0, 0, 4987, -16675},       {2, -1, 1, 0, 4036, -12831},
    {2, 0, 2, 0, 3994, -10445},       {4, 0, 0, 0, 3861, -11650},       {2, 0, -3, 0, 3665, 14403},
    {0, 1, -2, 0, -2689, -7003},      {2, 0, -1, 2, -2602, 0},          {2, -1, -2, 0, 2390, 10056},
    {1, 0, 1, 0, -2348, 6322},        {2, -2, 0, 0, 2236, -9884},       {0, 1, 2, 0, -2120, 5751},
    {0, 2, 0, 0, -2069, 0},
};
struct TermB {
  int8_t d, m, mp, f;
  int32_t a;
};
const TermB BT[] = {
    {0, 0, 0, 1, 5128122}, {0, 0, 1, 1, 280602},  {0, 0, 1, -1, 277693}, {2, 0, 0, -1, 173237},
    {2, 0, -1, 1, 55413},  {2, 0, -1, -1, 46271}, {2, 0, 0, 1, 32573},   {0, 0, 2, 1, 17198},
    {2, 0, 1, -1, 9266},   {0, 0, 2, -1, 8822},   {2, -1, 0, -1, 8216},  {2, 0, -2, -1, 4324},
    {2, 0, 1, 1, 4200},    {2, 1, 0, -1, -3359},  {2, -1, -1, 1, 2463},  {2, -1, 0, 1, 2211},
    {2, -1, -1, -1, 2065}, {0, 1, -1, -1, -1870}, {4, 0, -1, -1, 1828},  {0, 1, 0, 1, -1794},
    {0, 0, 0, 3, -1749},   {0, 1, -1, 1, -1565},  {1, 0, 0, 1, -1491},   {0, 1, 1, 1, -1475},
    {0, 1, 1, -1, -1410},  {0, 1, 0, -1, -1344},  {1, 0, 0, -1, -1335},  {0, 0, 3, 1, 1107},
};

void moonEcliptic(double jd, double& lambda, double& beta, double& distKm) {
  const double T = (jd - 2451545.0) / 36525.0;
  const double Lp = norm360(218.3164477 + 481267.88123421 * T - 0.0015786 * T * T);
  const double D = norm360(297.8501921 + 445267.1114034 * T - 0.0018819 * T * T);
  const double M = norm360(357.5291092 + 35999.0502909 * T - 0.0001536 * T * T);
  const double Mp = norm360(134.9633964 + 477198.8675055 * T + 0.0087414 * T * T);
  const double F = norm360(93.2720950 + 483202.0175233 * T - 0.0036539 * T * T);
  const double A1 = 119.75 + 131.849 * T, A2 = 53.09 + 479264.290 * T, A3 = 313.45 + 481266.484 * T;
  const double E = 1 - 0.002516 * T - 0.0000074 * T * T;
  double sl = 0, sr = 0, sb = 0;
  for (const Term& t : LR) {
    const double arg = (t.d * D + t.m * M + t.mp * Mp + t.f * F) * DEG;
    const double e = t.m == 0 ? 1 : (t.m == 1 || t.m == -1) ? E : E * E;
    sl += t.a * e * sin(arg);
    sr += t.b * e * cos(arg);
  }
  for (const TermB& t : BT) {
    const double arg = (t.d * D + t.m * M + t.mp * Mp + t.f * F) * DEG;
    const double e = t.m == 0 ? 1 : (t.m == 1 || t.m == -1) ? E : E * E;
    sb += t.a * e * sin(arg);
  }
  sl += 3958 * sin(A1 * DEG) + 1962 * sin((Lp - F) * DEG) + 318 * sin(A2 * DEG);
  sb += -2235 * sin(Lp * DEG) + 382 * sin(A3 * DEG) + 175 * sin((A1 - F) * DEG) + 175 * sin((A1 + F) * DEG) +
        127 * sin((Lp - Mp) * DEG) - 115 * sin((Lp + Mp) * DEG);
  // nutação em longitude (termo principal)
  const double omega = 125.04452 - 1934.136261 * T;
  const double dpsi = -17.20 / 3600.0 * sin(omega * DEG) - 1.32 / 3600.0 * sin(2 * (280.4665 + 36000.7698 * T) * DEG);
  lambda = norm360(Lp + sl / 1e6 + dpsi);
  beta = sb / 1e6;
  distKm = 385000.56 + sr / 1000.0;
}

void moonAt(double jd, double lat, double lon, MoonInfo& m) {
  double lam, bet, dist;
  moonEcliptic(jd, lam, bet, dist);
  const double T = (jd - 2451545.0) / 36525.0;
  const double eps = obliquity(T, 125.04 - 1934.136 * T);
  eclToEq(lam, bet, eps, m.p.ra, m.p.dec);
  m.p.distKm = dist;
  topo(jd, lat, lon, m.p.ra, m.p.dec, dist, m.p.az, m.p.el);
  double slam, sdist, seps;
  sunEcliptic(jd, slam, sdist, seps);
  const double cpsi = cos(bet * DEG) * cos((lam - slam) * DEG);
  const double psi = acos(cpsi < -1 ? -1 : cpsi > 1 ? 1 : cpsi);
  const double i = atan2(sdist * sin(psi), dist - sdist * cos(psi));
  m.illum = (1 + cos(i)) / 2;
  m.elong = psi / DEG;
  m.waxing = norm360(lam - slam) < 180;
}

double sunEl(double t, double lat, double lon) {
  Pos p;
  sun(t, lat, lon, p);
  return p.el;
}

// Altitude da Lua acima do limiar do nascer (bordo superior a −34′ de refração).
double moonAboveHorizon(double t, double lat, double lon) {
  MoonInfo m;
  moonAt(julian(t), lat, lon, m);
  const double sd = asin(1737.4 / m.p.distKm) / DEG;
  return m.p.el - (-0.5667 - sd);
}

template <typename F>
RiseSet cross(uint32_t t0, uint32_t t1, F f) {
  RiseSet r;
  const uint32_t STEP = 600;
  double prev = f(double(t0));
  bool anyUp = prev > 0, anyDown = prev <= 0;
  for (uint32_t t = t0; t < t1;) {
    const uint32_t n = t + STEP > t1 ? t1 : t + STEP;
    const double v = f(double(n));
    if (v > 0) anyUp = true;
    else anyDown = true;
    if ((prev > 0) != (v > 0)) {
      double a = t, b = n, fa = prev;
      while (b - a > 5) {
        const double mid = (a + b) / 2, fm = f(mid);
        if ((fm > 0) == (fa > 0)) { a = mid; fa = fm; }
        else b = mid;
      }
      const uint32_t when = uint32_t((a + b) / 2 + 0.5);
      if (v > 0) { if (!r.rise) r.rise = when; }
      else if (!r.set) r.set = when;
    }
    prev = v;
    t = n;
  }
  r.alwaysUp = anyUp && !anyDown;
  r.alwaysDown = anyDown && !anyUp;
  return r;
}

}  // namespace

double julian(double unixSec) { return unixSec / 86400.0 + 2440587.5; }

void sun(double t, double lat, double lon, Pos& p) {
  const double jd = julian(t);
  double lam, dist, eps;
  sunEcliptic(jd, lam, dist, eps);
  eclToEq(lam, 0, eps, p.ra, p.dec);
  p.distKm = dist;
  topo(jd, lat, lon, p.ra, p.dec, dist, p.az, p.el);
}

void moon(double t, double lat, double lon, MoonInfo& m) { moonAt(julian(t), lat, lon, m); }

int moonPhaseIndex(double illum, bool waxing) {
  if (illum < 0.03) return 0;
  if (illum > 0.97) return 4;
  if (fabs(illum - 0.5) < 0.07) return waxing ? 2 : 6;
  if (illum < 0.5) return waxing ? 1 : 7;
  return waxing ? 3 : 5;
}

RiseSet sunCross(uint32_t t0, uint32_t t1, double lat, double lon, double elevDeg) {
  return cross(t0, t1, [&](double t) { return sunEl(t, lat, lon) - elevDeg; });
}

RiseSet moonRiseSet(uint32_t t0, uint32_t t1, double lat, double lon) {
  return cross(t0, t1, [&](double t) { return moonAboveHorizon(t, lat, lon); });
}

}  // namespace astro
