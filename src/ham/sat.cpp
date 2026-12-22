#include "ham/sat.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sgp4ext.h"
#include "sgp4io.h"

namespace sat {
namespace {

constexpr double DEG = M_PI / 180.0;
constexpr double OMEGA_E = 7.292115e-5;  // rad/s
constexpr double A_WGS84 = 6378.137, F_WGS84 = 1 / 298.257223563;

double julian(double t) { return t / 86400.0 + 2440587.5; }

bool checksum(const char* l) {
  if (strlen(l) < 69) return false;
  int sum = 0;
  for (int i = 0; i < 68; i++) {
    if (isdigit((unsigned char)l[i])) sum += l[i] - '0';
    else if (l[i] == '-') sum += 1;
  }
  return isdigit((unsigned char)l[68]) && sum % 10 == l[68] - '0';
}

void trimRight(char* s) {
  size_t n = strlen(s);
  while (n && (s[n - 1] == ' ' || s[n - 1] == '\r' || s[n - 1] == '\n' || s[n - 1] == '\t')) s[--n] = 0;
}

// Posição do observador (TEME, km) e velocidade devida à rotação da Terra.
void siteTeme(const Site& s, double theta, double r[3], double v[3]) {
  const double phi = s.lat * DEG, h = s.altM / 1000.0;
  const double e2 = F_WGS84 * (2 - F_WGS84);
  const double N = A_WGS84 / sqrt(1 - e2 * sin(phi) * sin(phi));
  const double rc = (N + h) * cos(phi);
  const double th = theta + s.lon * DEG;
  r[0] = rc * cos(th);
  r[1] = rc * sin(th);
  r[2] = (N * (1 - e2) + h) * sin(phi);
  v[0] = -OMEGA_E * r[1];
  v[1] = OMEGA_E * r[0];
  v[2] = 0;
}

}  // namespace

bool parseTle(const char* name, const char* l1, const char* l2, Tle& out) {
  if (!l1 || !l2 || l1[0] != '1' || l2[0] != '2') return false;
  char a[72], b[72];
  snprintf(a, sizeof(a), "%s", l1);
  snprintf(b, sizeof(b), "%s", l2);
  trimRight(a);
  trimRight(b);
  if (!checksum(a) || !checksum(b)) return false;
  if (strncmp(a + 2, b + 2, 5) != 0) return false;  // o mesmo satélite nas duas linhas
  snprintf(out.name, sizeof(out.name), "%s", name ? name : "");
  trimRight(out.name);
  if (out.name[0] == '0' && out.name[1] == ' ') memmove(out.name, out.name + 2, strlen(out.name + 2) + 1);
  snprintf(out.l1, sizeof(out.l1), "%s", a);
  snprintf(out.l2, sizeof(out.l2), "%s", b);
  char num[6];
  memcpy(num, a + 2, 5);
  num[5] = 0;
  out.norad = uint32_t(atol(num));
  char ep[15];
  memcpy(ep, a + 18, 14);
  ep[14] = 0;
  const int yy = (ep[0] - '0') * 10 + (ep[1] - '0');
  const double days = atof(ep + 2);
  const int year = yy < 57 ? 2000 + yy : 1900 + yy;
  double jd;
  jday(year, 1, 0, 0, 0, 0, 0, false, jd);  // dia 0 de janeiro
  out.epochJd = jd + days;
  return true;
}

bool Orbit::init(const Tle& t) {
  char a[130], b[130];
  snprintf(a, sizeof(a), "%s", t.l1);
  snprintf(b, sizeof(b), "%s", t.l2);
  memset(&rec_, 0, sizeof(rec_));
  twoline2rv(a, b, 'i', wgs72, rec_);
  ok_ = rec_.error == 0 && rec_.no > 0;
  period_ = ok_ ? 2 * M_PI / rec_.no : 0;  // no em rad/min
  return ok_;
}

bool Orbit::at(double t, double r[3], double v[3]) {
  if (!ok_) return false;
  const double tsince = (julian(t) - rec_.jdsatepoch) * 1440.0;
  return sgp4(wgs72, rec_, tsince, r, v) && rec_.error == 0;
}

bool look(Orbit& o, const Site& s, double t, Look& out) {
  double r[3], v[3];
  if (!o.at(t, r, v)) return false;
  const double theta = gstime(julian(t));
  double rs[3], vs[3];
  siteTeme(s, theta, rs, vs);
  const double rho[3] = {r[0] - rs[0], r[1] - rs[1], r[2] - rs[2]};
  const double dv[3] = {v[0] - vs[0], v[1] - vs[1], v[2] - vs[2]};
  const double range = sqrt(rho[0] * rho[0] + rho[1] * rho[1] + rho[2] * rho[2]);
  out.rangeKm = range;
  out.rateKmS = (rho[0] * dv[0] + rho[1] * dv[1] + rho[2] * dv[2]) / range;
  const double phi = s.lat * DEG, th = theta + s.lon * DEG;
  const double sp = sin(phi), cp = cos(phi), st = sin(th), ct = cos(th);
  const double S = sp * ct * rho[0] + sp * st * rho[1] - cp * rho[2];
  const double E = -st * rho[0] + ct * rho[1];
  const double Z = cp * ct * rho[0] + cp * st * rho[1] + sp * rho[2];
  out.el = asin(Z / range) / DEG;
  double az = atan2(E, -S) / DEG;
  out.az = az < 0 ? az + 360 : az;
  // ponto subsatélite (latitude geodésica, iterativa)
  const double rxy = sqrt(r[0] * r[0] + r[1] * r[1]);
  double lon = atan2(r[1], r[0]) - theta;
  lon = fmod(lon + 3 * M_PI, 2 * M_PI) - M_PI;
  const double e2 = F_WGS84 * (2 - F_WGS84);
  double lat = atan2(r[2], rxy), N = A_WGS84;
  for (int i = 0; i < 5; i++) {
    N = A_WGS84 / sqrt(1 - e2 * sin(lat) * sin(lat));
    lat = atan2(r[2] + N * e2 * sin(lat), rxy);
  }
  out.subLat = lat / DEG;
  out.subLon = lon / DEG;
  out.altKm = rxy / cos(lat) - N;
  return true;
}

// ── passagens ───────────────────────────────────────────────────────────────
void PassFinder::begin(Orbit* o, const Site& s, uint32_t from, uint32_t to, float minEl) {
  o_ = o;
  s_ = s;
  t_ = from;
  to_ = to;
  minEl_ = minEl;
  n_ = 0;
  started_ = false;
  done_ = !o || !o->ok() || o->geo();
}

double PassFinder::elAt(double t) {
  budget_--;
  Look l;
  return look(*o_, s_, t, l) ? l.el : -90;
}

bool PassFinder::run(int budget) {
  budget_ = budget;
  const bool leo = o_ && o_->periodMin() < 225;
  auto bisect = [&](double a, double b, bool rising) {
    while (b - a > 1) {
      const double m = (a + b) / 2;
      if ((elAt(m) > 0) == rising) b = m;
      else a = m;
    }
    return uint32_t((a + b) / 2 + 0.5);
  };
  while (!done_ && budget_ > 0) {
    if (!started_) {
      started_ = true;
      prevEl_ = elAt(t_);
      if (prevEl_ > 0) {  // já numa passagem: o AOS foi antes
        double back = t_;
        const double limit = t_ - (leo ? 3600.0 : 14 * 3600.0);
        while (back > limit && elAt(back) > 0) back -= leo ? 30 : 300;
        Pass& p = p_[n_];
        p = Pass();
        p.aos = back > limit ? bisect(back, back + (leo ? 30 : 300), true) : uint32_t(back);
      }
      continue;
    }
    double dt;
    if (prevEl_ < 0) {
      dt = -prevEl_ * (leo ? 8.0 : 30.0);
      const double lo = leo ? 20 : 60, hi = leo ? 300 : 1800;
      dt = dt < lo ? lo : dt > hi ? hi : dt;
    } else {
      dt = leo ? 30 : 120;
    }
    const uint32_t next = t_ + uint32_t(dt);
    const double el = elAt(next);
    if (prevEl_ <= 0 && el > 0) {
      Pass& p = p_[n_];
      p = Pass();
      p.aos = bisect(t_, next, true);
    } else if (prevEl_ > 0 && el <= 0) {
      Pass& p = p_[n_];
      p.los = bisect(t_, next, false);
      // máximo: secção dourada entre AOS e LOS
      double a = p.aos, b = p.los;
      const double g = 0.6180339887;
      double c = b - g * (b - a), d = a + g * (b - a);
      double fc = elAt(c), fd = elAt(d);
      while (b - a > 2) {
        if (fc > fd) { b = d; d = c; fd = fc; c = b - g * (b - a); fc = elAt(c); }
        else { a = c; c = d; fc = fd; d = a + g * (b - a); fd = elAt(d); }
      }
      p.tca = uint32_t((a + b) / 2 + 0.5);
      Look l;
      if (look(*o_, s_, p.tca, l)) { p.maxEl = float(l.el); p.azTca = float(l.az); }
      if (look(*o_, s_, p.aos, l)) p.azAos = float(l.az);
      if (look(*o_, s_, p.los, l)) p.azLos = float(l.az);
      if (p.maxEl >= minEl_ && n_ < MAX) n_++;
      if (n_ >= MAX) done_ = true;
    }
    prevEl_ = el;
    t_ = next;
    // acabou o período (mas uma passagem a meio vai até ao fim)
    if (t_ >= to_ && (el <= 0 || t_ > to_ + (leo ? 3600u : 6 * 3600u))) done_ = true;
  }
  return done_;
}

// ── frequências ─────────────────────────────────────────────────────────────
const char* const TRANSPONDER_CSV_HEADER = "sat;match;label;kind;up_lo;up_hi;dn_lo;dn_hi;inv;tone;nota";

namespace {
struct Def {
  const char *sat, *match, *label;
  Kind kind;
  double upLo, upHi, dnLo, dnHi;
  bool inv;
  uint16_t tone;
  const char* note;
};
// Frequências de referência (AMSAT); confirmar o estado antes de transmitir.
const Def DEFS[] = {
    {"ISS", "ISS (ZARYA)", "FM voz", K_FM, 145.200, 145.200, 145.800, 145.800, false, 0, "Regiao 1"},
    {"ISS", "ISS (ZARYA)", "Repetidor", K_FM, 145.990, 145.990, 437.800, 437.800, false, 670, "quando activo"},
    {"ISS", "ISS (ZARYA)", "APRS", K_DIGI, 145.825, 145.825, 145.825, 145.825, false, 0, "digipeater"},
    {"SO-50", "(SO-50)", "FM", K_FM, 145.850, 145.850, 436.795, 436.795, false, 670, "74,4 Hz arma o temporizador"},
    {"AO-91", "FOX-1B", "FM", K_FM, 435.250, 435.250, 145.960, 145.960, false, 670, "so com sol"},
    {"PO-101", "DIWATA-2B", "FM", K_FM, 437.500, 437.500, 145.900, 145.900, false, 1413, "por horario"},
    {"AO-27", "(AO-27)", "FM", K_FM, 145.850, 145.850, 436.795, 436.795, false, 0, ""},
    {"AO-123", "(AO-123)", "FM", K_FM, 145.850, 145.850, 435.400, 435.400, false, 670, ""},
    {"RS-44", "RS-44", "SSB/CW", K_LINEAR, 145.935, 145.995, 435.610, 435.670, true, 0, "baliza 435,605"},
    {"AO-7", "(AO-7)", "SSB/CW B", K_LINEAR, 432.125, 432.175, 145.925, 145.975, true, 0, "modo B"},
    {"FO-29", "(FO-29)", "SSB/CW", K_LINEAR, 145.900, 146.000, 435.800, 435.900, true, 0, ""},
    {"AO-73", "(AO-73)", "SSB/CW", K_LINEAR, 435.130, 435.150, 145.950, 145.970, true, 0, "em eclipse"},
    {"QO-100", "ES'HAIL 2", "NB SSB/CW", K_LINEAR, 2400.050, 2400.300, 10489.550, 10489.800, false, 0, "geoestacionario"},
    {"IO-117", "(IO-117)", "Digi GMSK", K_DIGI, 435.310, 435.310, 435.310, 435.310, false, 0, "1k2 GMSK"},
};
}  // namespace

int defaultTransponders(Transponder* out, int cap) {
  int n = 0;
  for (const Def& d : DEFS) {
    if (n >= cap) break;
    Transponder& t = out[n++];
    t = Transponder();
    snprintf(t.sat, sizeof(t.sat), "%s", d.sat);
    snprintf(t.match, sizeof(t.match), "%s", d.match);
    snprintf(t.label, sizeof(t.label), "%s", d.label);
    t.kind = d.kind;
    t.upLo = d.upLo;
    t.upHi = d.upHi;
    t.dnLo = d.dnLo;
    t.dnHi = d.dnHi;
    t.inverting = d.inv;
    t.toneDHz = d.tone;
    snprintf(t.note, sizeof(t.note), "%s", d.note);
  }
  return n;
}

bool transponderFromCsv(const char* line, Transponder& t) {
  char buf[256];
  snprintf(buf, sizeof(buf), "%s", line);
  trimRight(buf);
  if (!buf[0] || buf[0] == '#' || !strncmp(buf, "sat;", 4)) return false;
  char* f[11] = {};
  int n = 0;
  char* p = buf;
  while (n < 11) {
    f[n++] = p;
    char* e = strchr(p, ';');
    if (!e) break;
    *e = 0;
    p = e + 1;
  }
  if (n < 8) return false;
  t = Transponder();
  snprintf(t.sat, sizeof(t.sat), "%s", f[0]);
  snprintf(t.match, sizeof(t.match), "%s", f[1][0] ? f[1] : f[0]);
  snprintf(t.label, sizeof(t.label), "%s", f[2]);
  const char* k = f[3];
  t.kind = !strcasecmp(k, "LIN") ? K_LINEAR : !strcasecmp(k, "DIGI") ? K_DIGI : !strcasecmp(k, "BCN") ? K_BEACON : K_FM;
  t.upLo = atof(f[4]);
  t.upHi = f[5][0] ? atof(f[5]) : t.upLo;
  t.dnLo = atof(f[6]);
  t.dnHi = f[7][0] ? atof(f[7]) : t.dnLo;
  if (t.upHi < t.upLo) { const double x = t.upLo; t.upLo = t.upHi; t.upHi = x; }
  if (t.dnHi < t.dnLo) { const double x = t.dnLo; t.dnLo = t.dnHi; t.dnHi = x; }
  t.inverting = n > 8 && atoi(f[8]) != 0;
  t.toneDHz = n > 9 ? uint16_t(atof(f[9]) * 10 + 0.5) : 0;
  if (n > 10) snprintf(t.note, sizeof(t.note), "%s", f[10]);
  return t.sat[0] && t.dnLo > 0;
}

double linearUplink(const Transponder& t, double dnMHz) {
  const double o = dnMHz - t.dnLo;
  return t.inverting ? t.upHi - o : t.upLo + o;
}

}  // namespace sat
