// ham_tests — a camada portátil do FieldDeck Rádio (src/ham) no Linux.
//
// Valores de referência do PyEphem 4.2 (Sol, Lua, satélites) para Lisboa
// (38,7223 N, 9,1393 W, 50 m) em 20/12/2026 09:00 UTC e TLE da Celestrak de
// 22/12/2026. Uso: make -C tests/host ham_tests && ./ham_tests
// (REP_JSON=ficheiro.json testa também a lista verdadeira do repetidores.rep.pt).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include "ham/astro.h"
#include "ham/bands.h"
#include "ham/calc.h"
#include "ham/dxspots.h"
#include "ham/locator.h"
#include "ham/logbook.h"
#include "ham/morse.h"
#include "ham/qrz.h"
#include "ham/repeaters.h"
#include "ham/sat.h"
#include "ham/satdb.h"
#include "ham/solar.h"
#include "hw/chunked.h"

static int g_ok = 0, g_fail = 0;
static void check(bool ok, const char* what) {
  if (ok) g_ok++;
  else {
    g_fail++;
    printf("FALHOU: %s\n", what);
  }
}
static bool near(double a, double b, double tol) { return fabs(a - b) <= tol; }
static double angDiff(double a, double b) {
  double d = fmod(fabs(a - b), 360.0);
  return d > 180 ? 360 - d : d;
}

static const double LAT = 38.7223, LON = -9.1393;
static const uint32_t T0 = 1797757200;  // 20/12/2026 09:00 UTC

// ── locator ─────────────────────────────────────────────────────────────────
static void testLocator() {
  char b[12];
  check(loc::toLocator(LAT, LON, 6, b, sizeof(b)) && !strcmp(b, "IM58kr"), "Lisboa = IM58kr");
  check(loc::toLocator(48.14666, 11.60833, 6, b, sizeof(b)) && !strcmp(b, "JN58td"), "Munique = JN58td");
  check(loc::toLocator(-34.91, -56.21166, 6, b, sizeof(b)) && !strcmp(b, "GF15vc"), "Montevideu = GF15vc");
  check(loc::toLocator(38.7223, -9.1393, 4, b, sizeof(b)) && !strcmp(b, "IM58"), "4 caracteres");
  check(loc::toLocator(90, 180, 6, b, sizeof(b)) && !strcmp(b, "RR99xx"), "canto 90/180");
  check(!loc::toLocator(91, 0, 6, b, sizeof(b)), "latitude inválida");
  double la, lo;
  check(loc::fromLocator("im58KR", la, lo) && near(la, 38.729, 0.001) && near(lo, -9.125, 0.001), "centro de IM58kr");
  check(!loc::valid("ZZ99") && !loc::valid("IM5") && !loc::valid("IM58k1") && loc::valid("IM58kr12ab"), "validação");
  // ida e volta em pontos ao acaso
  srand(7);
  int bad = 0;
  for (int i = 0; i < 2000; i++) {
    const double lat = (rand() / double(RAND_MAX)) * 179.99 - 89.995, lon = (rand() / double(RAND_MAX)) * 359.99 - 179.995;
    for (int n = 2; n <= 10; n += 2) {
      char a[12], c[12];
      double cla, clo;
      if (!loc::toLocator(lat, lon, n, a, sizeof(a)) || !loc::fromLocator(a, cla, clo) ||
          !loc::toLocator(cla, clo, n, c, sizeof(c)) || strcmp(a, c))
        bad++;
    }
  }
  check(bad == 0, "locator: ida e volta (2000 pontos, 2–10 caracteres)");
}

// ── Sol e Lua ───────────────────────────────────────────────────────────────
struct AstroRef {
  uint32_t t;
  double sunAz, sunEl, moonAz, moonEl, illum;
  uint32_t sunrise, sunset, moonrise, moonset;
};
static const AstroRef ASTRO[] = {
    {1797757200, 131.447, 10.188, 1.755, -33.460, 0.8142, 1797753024, 1797787071, 1797775138, 1797738005},
    {1767272400, 185.184, 28.128, 31.226, -17.377, 0.9479, 1767254079, 1767288344, 1767280231, 1767247238},
    {1800000000, 117.838, 0.330, 35.593, -33.395, 0.4467, 1799999595, 1800034728, 1800012427, 1799972180},
    {1782000000, 350.129, -27.199, 273.083, 0.188, 0.4081, 1782018720, 1782072285, 1782044294, 1782000317},
};

static bool nearT(uint32_t a, uint32_t b, uint32_t tol) { return (a > b ? a - b : b - a) <= tol; }

static void testAstro() {
  int posBad = 0, rsBad = 0, illBad = 0;
  for (const AstroRef& r : ASTRO) {
    astro::Pos s;
    astro::sun(r.t, LAT, LON, s);
    astro::MoonInfo m;
    astro::moon(r.t, LAT, LON, m);
    if (angDiff(s.az, r.sunAz) > 0.02 || !near(s.el, r.sunEl, 0.02)) posBad++;
    if (angDiff(m.p.az, r.moonAz) > 0.05 || !near(m.p.el, r.moonEl, 0.05)) posBad++;
    if (!near(m.illum, r.illum, 0.005)) illBad++;
    const uint32_t d0 = r.t - r.t % 86400;
    const astro::RiseSet sr = astro::sunRiseSet(d0, d0 + 86400, LAT, LON);
    const astro::RiseSet mr = astro::moonRiseSet(d0, d0 + 86400, LAT, LON);
    // o ephem dá o próximo a partir das 00:00 (pode ser no dia seguinte)
    if (!nearT(sr.rise, r.sunrise, 30) || !nearT(sr.set, r.sunset, 30)) rsBad++;
    if ((r.moonrise < d0 + 86400 && !nearT(mr.rise, r.moonrise, 60)) ||
        (r.moonset < d0 + 86400 && !nearT(mr.set, r.moonset, 60)))
      rsBad++;
  }
  check(posBad == 0, "Sol (0,02°) e Lua (0,05°) = PyEphem");
  check(illBad == 0, "fração iluminada da Lua = PyEphem (0,5 %)");
  check(rsBad == 0, "nascer e pôr do Sol (30 s) e da Lua (60 s) = PyEphem");
  check(astro::moonPhaseIndex(0.01, true) == 0 && astro::moonPhaseIndex(0.99, false) == 4 &&
            astro::moonPhaseIndex(0.5, true) == 2 && astro::moonPhaseIndex(0.3, false) == 7,
        "nome da fase da Lua");
  // inverno em Tromsø: o Sol não nasce
  const uint32_t d = 1797724800;  // 20/12/2026
  const astro::RiseSet polar = astro::sunRiseSet(d, d + 86400, 69.65, 18.96);
  check(polar.alwaysDown && !polar.rise && !polar.set, "noite polar: sem nascer do Sol");
}

// ── satélites ───────────────────────────────────────────────────────────────
struct SatRef {
  const char *name, *l1, *l2;
  double az, el, range, rate;
  uint32_t aos, tca, los;
  double maxEl;
};
static const SatRef SATS[] = {
    {"OSCAR 7 (AO-7)", "1 07530U 74089B   26356.29474323 -.00000030  00000+0  10208-3 0  9996",
     "2 07530 101.9845  11.4567 0012415 131.8563 239.3613 12.53701149384093", 41.490, -70.083, 13531.0, -1.9364,
     1797759323, 1797759883, 1797760444, 21.86},
    {"ISS (ZARYA)", "1 25544U 98067A   26356.41438001  .00006286  00000+0  11819-3 0  9997",
     "2 25544  51.6325  88.4731 0006733 155.1090 205.0224 15.49955939600937", 89.360, -4.018, 2828.7, 6.2441, 1797762338,
     1797762664, 1797762987, 78.82},
    {"SAUDISAT 1C (SO-50)", "1 27607U 02058C   26356.20161051  .00000174  00000+0  38814-4 0  9994",
     "2 27607  64.5524 267.1201 0064649 227.4360 132.1280 14.83409628292344", 143.963, -36.368, 8527.9, -2.7431,
     1797769700, 1797769985, 1797770271, 7.61},
    {"ES'HAIL 2", "1 43700U 18090A   26356.42181535  .00000164  00000+0  00000+0 0  9992",
     "2 43700   0.0145 304.4211 0002515  10.8732 313.3413  1.00270013 29569", 131.869, 32.429, 38389.8, -0.0007, 0, 0, 0,
     0},
    {"PHASE 3B (AO-10)", "1 14129U 83058B   26355.25300311  .00000104  00000+0  00000+0 0  9990",
     "2 14129  26.0269 189.3328 5962206 166.5878 221.5371  2.05870417299341", 174.802, 57.308, 23904.7, -2.1216,
     1797808683, 1797843051, 1797847710, 56.81},
};

static void testSat() {
  const sat::Site site{LAT, LON, 50};
  int lookBad = 0, passBad = 0;
  for (const SatRef& r : SATS) {
    sat::Tle t;
    if (!sat::parseTle(r.name, r.l1, r.l2, t)) { check(false, r.name); continue; }
    sat::Orbit o;
    o.init(t);
    sat::Look l;
    sat::look(o, site, T0, l);
    // o AO-10 (Molniya, SDP4) tem diferenças maiores entre implementações
    const bool deep = o.periodMin() > 225;
    const double tol = deep ? 0.2 : 0.01;
    if (angDiff(l.az, r.az) > tol || !near(l.el, r.el, tol) || !near(l.rangeKm, r.range, deep ? 5 : 0.5) ||
        !near(l.rateKmS, r.rate, 0.005)) {
      lookBad++;
      printf("  %s: az %.3f el %.3f d %.1f v %.4f\n", r.name, l.az, l.el, l.rangeKm, l.rateKmS);
    }
    if (!r.aos) {
      check(o.geo(), "QO-100: geoestacionário (sem passagens)");
      continue;
    }
    sat::PassFinder pf;
    pf.begin(&o, site, T0, T0 + 2 * 86400, 0);
    int guard = 0;
    while (!pf.run(40) && guard++ < 10000) {}
    bool found = false;
    for (int i = 0; i < pf.count(); i++) {
      const sat::Pass& p = pf.pass(i);
      if (nearT(p.aos, r.aos, deep ? 20 : 3)) {
        found = nearT(p.los, r.los, deep ? 20 : 3) && nearT(p.tca, r.tca, deep ? 120 : 5) && near(p.maxEl, r.maxEl, 0.1);
        if (!found) printf("  %s: aos %u tca %u los %u max %.2f\n", r.name, p.aos, p.tca, p.los, p.maxEl);
      }
    }
    if (!found) passBad++;
  }
  check(lookBad == 0, "satélites: azimute, elevação, distância e velocidade radial = PyEphem");
  check(passBad == 0, "satélites: AOS, máximo e LOS da passagem seguinte = PyEphem");

  // passagens: não perder nenhuma (ISS em 48 h comparado com amostragem fina)
  sat::Tle iss;
  sat::parseTle(SATS[1].name, SATS[1].l1, SATS[1].l2, iss);
  sat::Orbit o;
  o.init(iss);
  sat::PassFinder pf;
  pf.begin(&o, site, T0, T0 + 86400, 0);
  int evals = 0;
  while (!pf.run(10)) evals += 10;
  int brute = 0;
  double prev = -90;
  for (uint32_t t = T0; t < T0 + 86400; t += 10) {
    sat::Look l;
    sat::look(o, site, t, l);
    if (prev <= 0 && l.el > 0) brute++;
    prev = l.el;
  }
  check(pf.count() == brute, "ISS: as mesmas passagens que a amostragem a cada 10 s");
  check(evals < 1500, "ISS: menos de 1500 propagações para 24 h");

  // TLE estragado
  sat::Tle bad;
  char l1[80];
  snprintf(l1, sizeof(l1), "%s", SATS[1].l1);
  l1[20] = l1[20] == '6' ? '7' : '6';
  check(!sat::parseTle("x", l1, SATS[1].l2, bad), "TLE com soma de controlo errada é recusado");
  check(sat::parseTle("0 ISS (ZARYA)", SATS[1].l1, SATS[1].l2, bad) && !strcmp(bad.name, "ISS (ZARYA)") &&
            bad.norad == 25544,
        "nome com \"0 \" e número NORAD");

  // Doppler na ISS a afastar-se a 6,244 km/s
  check(near(sat::rxHz(437.800, 6.2441), 437.790881, 0.000002), "Doppler na descida");
  check(near(sat::txHz(145.990, -6.2441), 145.986960, 0.000002), "Doppler na subida (a aproximar-se)");

  // frequências
  sat::Transponder tr[20];
  const int n = sat::defaultTransponders(tr, 20);
  int fo29 = -1, rs44 = -1;
  for (int i = 0; i < n; i++) {
    if (!strcmp(tr[i].sat, "FO-29")) fo29 = i;
    if (!strcmp(tr[i].sat, "RS-44")) rs44 = i;
  }
  check(fo29 >= 0 && near(sat::linearUplink(tr[fo29], 435.850), 145.950, 1e-6), "FO-29 invertido: 435,850 ↔ 145,950");
  check(rs44 >= 0 && near(sat::linearUplink(tr[rs44], 435.640), 145.965, 1e-6), "RS-44 invertido: 435,640 ↔ 145,965");
  sat::Transponder c;
  check(sat::transponderFromCsv("XO-99;(XO-99);FM;FM;145.900;;436.500;;0;67.0;teste", c) && c.toneDHz == 670 &&
            c.upHi == 145.9 && c.dnLo == 436.5 && c.kind == sat::K_FM,
        "frequências a partir de CSV");
  check(!sat::transponderFromCsv(sat::TRANSPONDER_CSV_HEADER, c), "cabeçalho do CSV ignorado");
  int matched = 0;
  for (int i = 0; i < n; i++)
    for (const SatRef& r : SATS)
      if (strstr(r.name, tr[i].match)) matched++;
  check(matched >= 5, "a tabela reconhece os nomes da Celestrak (ISS, SO-50, AO-7, QO-100)");
}

// ── registo ─────────────────────────────────────────────────────────────────
static std::vector<hamlog::Qso> g_read;
static void onRead(const hamlog::Qso& q, void*) { g_read.push_back(q); }

static void testLog() {
  using namespace hamlog;
  static Qso buf[50];
  Log log(buf, 50);
  Qso a;
  a.epoch = T0 + 3723;  // 10:02:03
  a.freqMHz = 7.074;
  snprintf(a.call, sizeof(a.call), "EA1ABC");
  snprintf(a.mode, sizeof(a.mode), "FT8");
  snprintf(a.rstS, sizeof(a.rstS), "-08");
  snprintf(a.rstR, sizeof(a.rstR), "-12");
  snprintf(a.grid, sizeof(a.grid), "IN73");
  snprintf(a.myGrid, sizeof(a.myGrid), "IM58kr");
  snprintf(a.name, sizeof(a.name), "Jos\xC3\xA9");
  a.powerW = 10;
  log.add(a);
  Qso b = a;
  b.epoch += 600;
  b.freqMHz = 7.150;
  snprintf(b.call, sizeof(b.call), "CT1XYZ");
  snprintf(b.mode, sizeof(b.mode), "SSB");
  snprintf(b.rstS, sizeof(b.rstS), "59");
  snprintf(b.rstR, sizeof(b.rstR), "57");
  snprintf(b.ref, sizeof(b.ref), "CT-0123");
  snprintf(b.note, sizeof(b.note), "QRP <portatil>");
  b.flags = F_QRZ;
  log.add(b);
  Qso c = a;
  c.epoch += 1200;
  c.freqMHz = 145.990;
  c.rxMHz = 437.800;
  snprintf(c.call, sizeof(c.call), "F4ABC");
  snprintf(c.mode, sizeof(c.mode), "FM");
  snprintf(c.sat, sizeof(c.sat), "ISS");
  snprintf(c.ref, sizeof(c.ref), "F/AM-123");
  log.add(c);
  Qso d = a;
  d.epoch += 1800;
  d.freqMHz = 14.080;
  snprintf(d.call, sizeof(d.call), "DL1AAA");
  snprintf(d.mode, sizeof(d.mode), "FT4");
  snprintf(d.stx, sizeof(d.stx), "001");
  snprintf(d.srx, sizeof(d.srx), "042");
  log.add(d);

  char rec[1024], all[8192];
  Station st;
  st.call = "CT7BRA";
  st.myRef = "CT-0001";
  size_t at = adifHeader(all, sizeof(all), "0.3.0");
  for (int i = 0; i < log.count(); i++) {
    adifRecord(log.at(i), st, rec, sizeof(rec));
    at += snprintf(all + at, sizeof(all) - at, "\n%s", rec);
  }
  adifRecord(b, st, rec, sizeof(rec));
  check(strstr(rec, "<MODE:3>SSB <SUBMODE:3>LSB") != nullptr, "SSB em 40 m: SUBMODE LSB");
  check(strstr(rec, "<POTA_REF:7>CT-0123") && strstr(rec, "<MY_POTA_REF:7>CT-0001"), "referências POTA");
  check(strstr(rec, "<QRZCOM_QSO_UPLOAD_STATUS:1>Y") != nullptr, "estado de envio ao QRZ");
  adifRecord(c, st, rec, sizeof(rec));
  check(strstr(rec, "<SOTA_REF:8>F/AM-123") && strstr(rec, "<PROP_MODE:3>SAT <SAT_NAME:3>ISS") &&
            strstr(rec, "<FREQ_RX:10>437.800000") && strstr(rec, "<BAND_RX:4>70cm"),
        "satélite: SOTA, PROP_MODE, SAT_NAME, FREQ_RX, BAND_RX");
  adifRecord(d, st, rec, sizeof(rec));
  check(strstr(rec, "<MODE:4>MFSK <SUBMODE:3>FT4") && strstr(rec, "<BAND:3>20m"), "FT4 = MFSK/FT4");
  adifRecord(a, st, rec, sizeof(rec));
  check(strstr(rec, "<QSO_DATE:8>20261220 <TIME_ON:6>100203") && strstr(rec, "<NAME:5>Jos\xC3\xA9"),
        "data, hora e nome em UTF-8 (comprimento em bytes)");

  // ler de volta, de uma vez e byte a byte
  for (int pass = 0; pass < 2; pass++) {
    g_read.clear();
    AdifReader r;
    r.onQso = onRead;
    if (pass == 0) r.feed(all, strlen(all));
    else
      for (size_t i = 0; all[i]; i++) r.feed(all + i, 1);
    bool same = int(g_read.size()) == log.count();
    for (int i = 0; same && i < log.count(); i++) {
      const Qso& x = log.at(i);
      const Qso& y = g_read[size_t(i)];
      same = x.epoch == y.epoch && near(x.freqMHz, y.freqMHz, 1e-6) && near(x.rxMHz, y.rxMHz, 1e-6) &&
             !strcmp(x.call, y.call) && !strcmp(x.mode, y.mode) && !strcmp(x.rstS, y.rstS) && !strcmp(x.rstR, y.rstR) &&
             !strcmp(x.stx, y.stx) && !strcmp(x.srx, y.srx) && !strcmp(x.name, y.name) && !strcmp(x.grid, y.grid) &&
             !strcmp(x.ref, y.ref) && !strcmp(x.sat, y.sat) && !strcmp(x.note, y.note) && !strcmp(x.myGrid, y.myGrid) &&
             x.powerW == y.powerW && x.flags == y.flags;
      if (!same) printf("  diferente no QSO %d (%s)\n", i, x.call);
    }
    check(same, pass == 0 ? "ADIF: ida e volta sem perdas" : "ADIF: lido byte a byte igual");
  }
  // ADIF de outro programa (minúsculas, tipos, campos desconhecidos, USB)
  g_read.clear();
  AdifReader r;
  r.onQso = onRead;
  const char* other =
      "Log exportado\n<adif_ver:5>3.1.0<eoh>\n<call:5>k1abc<qso_date:8:d>20240101<time_on:4>2359"
      "<band:3>20m<freq:6>14.200<mode:3>SSB<submode:3>USB<app_x_foo:3>bar<rst_sent:2>59<eor>\n"
      "<CALL:6>JA1XYZ<QSO_DATE:8>20240102<TIME_ON:6>000102<FREQ:5>7.030<MODE:2>CW<EOR>";
  r.feed(other, strlen(other));
  check(g_read.size() == 2 && !strcmp(g_read[0].call, "K1ABC") && !strcmp(g_read[0].mode, "SSB") &&
            g_read[0].epoch == 1704153540 && !strcmp(g_read[1].mode, "CW") && g_read[1].epoch == 1704153662,
        "ADIF de outro programa");

  // duplicados e números de série
  const Log::Dupe du = log.check("ea1abc", 7.0745, "FT8", 0);
  check(du.times == 1 && du.last == 0 && du.sameBandMode, "duplicado: mesmo indicativo, banda e modo");
  check(!log.check("EA1ABC", 14.074, "FT8", 0).sameBandMode, "outra banda não é duplicado");
  check(!log.check("EA1ABC", 7.074, "FT8", a.epoch + 1).sameBandMode, "antes do concurso não conta");
  check(log.pendingQrz() == 3 && log.nextSerial(T0 + 3723 + 600) == 4, "por enviar ao QRZ e número de série");
  log.remove(1);
  check(log.count() == 3 && !strcmp(log.at(1).call, "F4ABC"), "apagar um QSO");

  // Cabrillo
  char line[160];
  cabrilloQso(d, "CT7BRA", line, sizeof(line));
  check(!strcmp(line, "QSO: 14080 DG 2026-12-20 1032 CT7BRA        -08 001    DL1AAA        -12 042   \n"),
        "linha Cabrillo (HF em kHz)");
  cabrilloQso(c, "CT7BRA", line, sizeof(line));
  check(!strncmp(line, "QSO:   144 FM 2026-12-20 1022 ", 30), "linha Cabrillo (VHF pela banda)");
  check(!strcmp(cabrilloCategoryMode(log, 0), "MIXED") && !strcmp(cabrilloCategoryMode(log, d.epoch), "DIGI"),
        "categoria de modo");
  Contest ct;
  ct.name = "CQ-WW-SSB";
  ct.call = "CT7BRA";
  ct.grid = "IM58";
  ct.version = "0.3.0";
  cabrilloHeader(ct, "SSB", all, sizeof(all));
  check(!strncmp(all, "START-OF-LOG: 3.0\n", 18) && strstr(all, "CONTEST: CQ-WW-SSB\n") && strstr(all, "CALLSIGN: CT7BRA\n"),
        "cabeçalho Cabrillo");
  check(validCall("CT7BRA") && validCall("EA8/DL1ABC/P") && !validCall("HELLO") && !validCall("12") &&
            !validCall("CT 7"),
        "indicativo válido");
}

// ── repetidores ─────────────────────────────────────────────────────────────
static void testRepeaters() {
  const char* json =
      "[{\"State ID\":\"PT\",\"Rptr ID\":1,\"Frequency\":\"145.600000\",\"Input Freq\":\"145.00000\",\"PL\":\"74.4\","
      "\"Nearest City\":\"Cascais\",\"Landmark\":\"Serra de Sintra; Peninha\",\"Region\":null,\"Lat\":\"38.7690\","
      "\"Long\":\"-9.4590\",\"Callsign\":\"CQ0VLX\",\"Operational Status\":\"On-air\",\"FM Analog\":\"Yes\","
      "\"DMR\":\"No\",\"Emergency Power\":\"No\",\"Last Update\":\"2025-11-28\",\"emergency_agreement\":false},"
      "{\"Frequency\":\"438.650000\",\"Input Freq\":\"431.05000\",\"PL\":\"Restricted\",\"Nearest City\":\"Cabe\\u00e7o "
      "\\\"Alto\\\"\",\"Lat\":\"40.0\",\"Long\":\"-8.0\",\"Callsign\":\"CQ0DCB\",\"Operational Status\":\"Off-air\","
      "\"FM Analog\":\"No\",\"DMR\":\"Yes\",\"DMR Color Code\":\"1\",\"D-Star\":\"Yes\",\"emergency_agreement\":true},"
      "{\"Frequency\":\"0\",\"Callsign\":\"\"}]";
  rpt::Repeater r[4];
  const int n = rpt::parseRepJson(json, strlen(json), r, 4);
  check(n == 2, "JSON: 2 repetidores (o vazio fica de fora)");
  {  // resposta em blocos (Transfer-Encoding: chunked), como a do repetidores.rep.pt
    const std::string body(json);
    std::string ch;
    char hdr[16];
    for (size_t i = 0; i < body.size(); i += 97) {
      const size_t k = body.size() - i < 97 ? body.size() - i : 97;
      snprintf(hdr, sizeof(hdr), "%zx\r\n", k);
      ch += hdr;
      ch += body.substr(i, k);
      ch += "\r\n";
    }
    ch += "0\r\n\r\n";
    std::vector<char> b(ch.begin(), ch.end());
    b.push_back(0);
    rpt::Repeater rc[4];
    check(rpt::parseRepJson(b.data(), ch.size(), rc, 4) == 0, "chunked: sem desfazer, o JSON parte-se");
    const size_t m = http::dechunk(b.data(), ch.size());
    check(m == body.size() && !memcmp(b.data(), body.data(), m) && b[m] == 0, "chunked: os blocos juntam-se");
    check(rpt::parseRepJson(b.data(), m, rc, 4) == 2, "chunked: depois de desfazer, 2 repetidores");
    char cut[] = "5;ext=1\r\nabcde\r\n4\r\nfg";  // extensão e último bloco cortado
    check(http::dechunk(cut, strlen(cut)) == 7 && !strcmp(cut, "abcdefg"), "chunked: extensões e bloco cortado");
  }
  check(!strcmp(r[0].call, "CQ0VLX") && near(r[0].outMHz, 145.6, 1e-4) && near(r[0].offset(), -0.6, 1e-4) &&
            near(r[0].pl, 74.4f, 1e-3) && r[0].modes == rpt::M_FM && r[0].onAir && !r[0].emergency &&
            !strcmp(r[0].site, "Serra de Sintra  Peninha") && !strcmp(r[0].updated, "2025-11-28"),
        "JSON: campos do primeiro");
  check(!strcmp(r[1].city, "Cabe\xC3\xA7o \"Alto\"") && r[1].pl < 0 && r[1].modes == (rpt::M_DMR | rpt::M_DSTAR) &&
            r[1].dmrCC == 1 && !r[1].onAir && r[1].emergency && near(r[1].offset(), -7.6, 1e-3),
        "JSON: \\u00e7, aspas, PL reservado, DMR+D-STAR, fora do ar");
  char line[256];
  rpt::Repeater back;
  bool rt = true;
  for (int i = 0; i < n; i++) {
    rpt::toCsv(r[i], line, sizeof(line));
    rt = rt && rpt::fromCsv(line, back) && !strcmp(back.call, r[i].call) && near(back.outMHz, r[i].outMHz, 1e-5) &&
         near(back.inMHz, r[i].inMHz, 1e-5) && near(back.pl, r[i].pl, 0.05) && back.modes == r[i].modes &&
         back.onAir == r[i].onAir && back.emergency == r[i].emergency && abs(back.latE7 - r[i].latE7) < 2 &&
         !strcmp(back.city, r[i].city) && !strcmp(back.site, r[i].site) && back.dmrCC == r[i].dmrCC;
  }
  check(rt, "CSV: ida e volta");
  check(!rpt::fromCsv(rpt::CSV_HEADER, back), "CSV: cabeçalho ignorado");
  // UTF-8 não é cortado a meio
  rpt::Repeater u;
  snprintf(line, sizeof(line), "CQ0X;145;145;0;1;0;1;0;0;0;%s;x;", "Concelho de S\xC3\xA3o Br\xC3\xA1s de Alportel");
  check(rpt::fromCsv(line, u) && (uint8_t(u.city[strlen(u.city) - 1]) & 0xC0) != 0xC0, "nome comprido sem UTF-8 partido");

  if (const char* path = getenv("REP_JSON")) {
    FILE* f = fopen(path, "rb");
    std::string s;
    if (f) {
      char b[4096];
      size_t k;
      while ((k = fread(b, 1, sizeof(b), f)) > 0) s.append(b, k);
      fclose(f);
    }
    static rpt::Repeater all[400];
    const int m = rpt::parseRepJson(s.data(), s.size(), all, 400);
    int fm = 0, on = 0, pos = 0;
    for (int i = 0; i < m; i++) {
      if (all[i].modes & rpt::M_FM) fm++;
      if (all[i].onAir) on++;
      if (all[i].latE7 > 360000000 && all[i].latE7 < 430000000) pos++;
    }
    printf("  repetidores.rep.pt: %d repetidores, %d FM, %d no ar, %d com posição entre 36 e 43 N\n", m, fm, on, pos);
    check(m > 200 && fm > 100 && pos > 150, "lista verdadeira do repetidores.rep.pt");
  }
}

// ── Morse ───────────────────────────────────────────────────────────────────
static void testMorse() {
  check(!strcmp(morse::code('k'), "-.-") && !strcmp(morse::code('0'), "-----") && !strcmp(morse::code('/'), "-..-.") &&
            morse::code('#') == nullptr,
        "tabela Morse");
  const morse::Timing t = morse::timing(20, 20);
  check(t.dot == 60 && t.dash == 180 && t.charGap == 180 && t.wordGap == 420, "tempos a 20 WPM");
  morse::Seg seg[200];
  const int n = morse::toSegments("PARIS PARIS", t, seg, 200);
  int units = 0;
  for (int i = 0; i < n; i++) units += seg[i].ms / t.dot;
  check(units == 43 + 7 + 43, "PARIS = 50 unidades com o espaço entre palavras");
  const morse::Timing f = morse::timing(18, 10);
  check(f.dot == 66 && f.charGap > 3 * f.dot && f.wordGap > f.charGap, "Farnsworth 18/10");
  // a velocidade efectiva de "PARIS " em Farnsworth é a pedida
  const int m = morse::toSegments("PARIS PARIS", f, seg, 200);
  int ms = 0;
  for (int i = 0; i < m; i++) ms += seg[i].ms;
  const double perWord = (ms - f.wordGap) / 2.0 + f.wordGap;  // duas palavras, um espaço
  check(near(60000.0 / perWord, 10, 0.3), "Farnsworth: 10 palavras por minuto");
  char g[8];
  morse::kochGroup(2, 5, [] { static uint32_t x = 1; x = x * 1103515245u + 12345u; return x >> 8; }, g, sizeof(g));
  bool km = strlen(g) == 5;
  for (char* c = g; *c; c++) km = km && (*c == 'K' || *c == 'M');
  check(km, "Koch nível 2: só K e M");
  check(morse::score("KMKMR", "kmxmr") == 4, "pontuação do treino");
}

// ── propagação e DX cluster ─────────────────────────────────────────────────
static void testSolarDx() {
  const char* xml =
      "<?xml version=\"1.0\" encoding=\"UTF-8\" ?>\n<solar>\n<solardata>\n<source url=\"http://www.hamqsl.com/solar.html\">N0NBH</source>\n"
      "<updated> 22 Dec 2026 1941 GMT</updated>\n<solarflux>84</solarflux>\n<aindex> 7</aindex>\n<kindex> 3</kindex>\n"
      "<xray>B2.0</xray>\n<sunspots>15</sunspots>\n<solarwind>328.3</solarwind>\n<magneticfield> -1.8</magneticfield>\n"
      "<calculatedconditions>\n<band name=\"80m-40m\" time=\"day\">Good</band>\n<band name=\"30m-20m\" time=\"day\">Fair</band>\n"
      "<band name=\"17m-15m\" time=\"day\">Poor</band>\n<band name=\"12m-10m\" time=\"day\">Poor</band>\n"
      "<band name=\"80m-40m\" time=\"night\">Good</band>\n<band name=\"30m-20m\" time=\"night\">Fair</band>\n"
      "<band name=\"17m-15m\" time=\"night\">Poor</band>\n<band name=\"12m-10m\" time=\"night\">Poor</band>\n"
      "</calculatedconditions>\n<calculatedvhfconditions>\n"
      "<phenomenon name=\"vhf-aurora\" location=\"northern_hemi\">Band Closed</phenomenon>\n"
      "<phenomenon name=\"E-Skip\" location=\"europe\">50MHz ES</phenomenon>\n"
      "<phenomenon name=\"E-Skip\" location=\"europe_6m\">Band Closed</phenomenon>\n"
      "</calculatedvhfconditions>\n</solardata>\n</solar>\n";
  solar::Data d;
  check(solar::parse(xml, strlen(xml), d) && d.sfi == 84 && d.a == 7 && d.k == 3 && d.sunspots == 15 &&
            !strcmp(d.xray, "B2.0") && !strcmp(d.updated, "22 Dec 2026 1941 GMT") && near(d.bz, -1.8f, 0.01),
        "hamqsl: índices");
  check(d.day[0] == solar::C_GOOD && d.day[1] == solar::C_FAIR && d.night[3] == solar::C_POOR && d.esEurope &&
            !d.es6m && !d.aurora,
        "hamqsl: bandas de dia e de noite, E esporádica");
  check(!solar::parse("<html>erro</html>", 17, d), "hamqsl: resposta inválida");

  dx::Spot s;
  check(dx::parseLine("DX de EA4XYZ:     14025.0  CT7BRA       CW 599 tnx                   1405Z IN80\a\r", s) &&
            !strcmp(s.spotter, "EA4XYZ") && near(s.kHz, 14025.0, 1e-6) && !strcmp(s.call, "CT7BRA") &&
            !strcmp(s.comment, "CW 599 tnx") && s.hhmm == 1405,
        "spot ao vivo");
  check(dx::parseLine("DX de W3LPL-#:   7074.0  ja1abc       FT8 -12dB from PM95 1234Hz     0102Z", s) &&
            !strcmp(s.call, "JA1ABC") && s.hhmm == 102 && !strcmp(dx::guessMode(s), "FT8"),
        "spot de skimmer (minúsculas, FT8)");
  check(dx::parseLine("  21295.0 PY2XX       22-Dec-2026 1405Z  59 in Lisbon             <CT1AAA>", s) &&
            !strcmp(s.call, "PY2XX") && !strcmp(s.spotter, "CT1AAA") && s.hhmm == 1405 &&
            !strcmp(s.comment, "59 in Lisbon") && !strcmp(dx::guessMode(s), "SSB"),
        "spot de sh/dx");
  check(!dx::parseLine("Hello CT7BRA, this is VE7CC-1", s) && !dx::parseLine("login: ", s), "linhas que não são spots");
  dx::Spot cw;
  cw.kHz = 7012;
  check(!strcmp(dx::guessMode(cw), "CW"), "modo pelo plano de bandas (CW)");
  dx::List list;
  for (int i = 0; i < 70; i++) {
    dx::Spot x;
    snprintf(x.call, sizeof(x.call), "EA%dA", i % 100);
    x.kHz = 14000 + i * 5;
    list.add(x);
  }
  check(list.count() == dx::List::CAP && !strcmp(list.at(0).call, "EA69A"), "lista: os 60 mais recentes");
  dx::Spot again;
  snprintf(again.call, sizeof(again.call), "EA30A");
  again.kHz = 14150.5;
  snprintf(again.comment, sizeof(again.comment), "outra vez");
  list.add(again);
  int copies = 0;
  for (int i = 0; i < list.count(); i++) copies += !strcmp(list.at(i).call, "EA30A");
  check(copies == 1 && !strcmp(list.at(0).call, "EA30A") && !strcmp(list.at(1).call, "EA69A") &&
            list.count() == dx::List::CAP,
        "lista: o mesmo DX sobe para o topo sem repetir");
}

// ── contas e bandas ─────────────────────────────────────────────────────────
static void testCalcBands() {
  check(near(calc::dipoleM(14.2), 10.028, 0.002) && near(calc::quarterM(145), 0.4911, 0.0005), "dipolo e 1/4 de onda");
  check(near(calc::returnLossDb(1.5), 13.979, 0.001) && near(calc::mismatchLossDb(1.5), 0.1773, 0.0005) &&
            near(calc::reflectedPct(2), 11.11, 0.01) && near(calc::swrFromReturnLoss(13.979), 1.5, 0.001),
        "ROE, perda de retorno e desadaptação");
  check(near(calc::wattsFromDbm(30), 1, 1e-9) && near(calc::dbmFromWatts(100), 50, 1e-9) &&
            near(calc::sUnits(-73, 14), 9, 1e-9) && near(calc::sUnits(-105, 145), 7, 1e-9),
        "dBm, watts e unidades S");
  int n;
  const calc::Coax* t = calc::coaxTable(n);
  check(near(calc::coaxLossDb(t[0], 100, 100), 16.0, 1e-6) && near(calc::coaxLossDb(t[0], 1000, 100), 60.0, 1e-6) &&
            calc::coaxLossDb(t[3], 145, 20) < calc::coaxLossDb(t[0], 145, 20),
        "perda em cabo coaxial");
  check(near(calc::radioHorizonKm(10, 10), 26.06, 0.01) && near(calc::fsplDb(1, 145), 75.67, 0.01) &&
            near(calc::fresnelMidM(10, 145), 71.89, 0.05),
        "horizonte, espaço livre e Fresnel");
  check(!strcmp(bands::byFreq(14.074)->adif, "20m") && !strcmp(bands::byFreq(145.5)->cabrillo, "144") &&
            !strcmp(bands::byFreq(10489.6)->adif, "3cm") && bands::byFreq(100.0) == nullptr,
        "bandas ADIF e Cabrillo");
  check(bands::segment(145.500) && strstr(bands::segment(145.500)->pt, "simplex") && bands::segment(14.074) &&
            strstr(bands::segment(14.074)->pt, "FT8"),
        "plano de bandas");
  bool ordered = true;
  for (int i = 1; i < bands::segmentCount(); i++)
    ordered = ordered && bands::segmentAt(i).lo >= bands::segmentAt(i - 1).hi - 1e-9;
  for (int i = 1; i < bands::presetCount(); i++) ordered = ordered && bands::preset(i) > bands::preset(i - 1);
  check(ordered, "segmentos e frequências habituais por ordem, sem sobreposição");
}

// ── base de satélites e QRZ ─────────────────────────────────────────────────
static void testSatDb() {
  static sat::Entry buf[8];
  sat::Db db(buf, 8);
  std::string text;
  for (const SatRef& r : SATS) text += std::string(r.name) + "\r\n" + r.l1 + "\r\n" + r.l2 + "\r\n";
  text += "LIXO\n1 99999U nada\n2 99999 nada\n";
  check(db.loadTleText(text.data(), text.size()) == 5 && db.count() == 5, "TLE de 3 linhas (com CRLF e lixo)");
  // o mesmo satélite com TLE mais antigo não substitui
  check(db.addTle("ISS velho", SATS[1].l1, SATS[1].l2) && db.count() == 5, "TLE repetido não duplica");
  sat::Transponder tr[20];
  db.setTransponders(tr, sat::defaultTransponders(tr, 20));
  int iss = -1, ao10 = -1, qo = -1;
  for (int i = 0; i < db.count(); i++) {
    if (db.at(i).tle.norad == 25544) iss = i;
    if (db.at(i).tle.norad == 14129) ao10 = i;
    if (db.at(i).tle.norad == 43700) qo = i;
  }
  check(iss >= 0 && db.at(iss).nTp == 3 && !strcmp(db.at(iss).shortName, "ISS") && db.at(iss).fav,
        "ISS: 3 modos da tabela");
  check(ao10 >= 0 && !db.at(ao10).fav && !strcmp(db.at(ao10).shortName, "AO-10"), "AO-10: nome curto, sem tabela");
  db.setSite({LAT, LON, 50});
  db.setMinEl(0);
  int calls = 0;
  while (db.busy() && calls < 2000) { db.work(T0, 60); calls++; }
  check(!db.busy(), "todas as passagens calculadas");
  sat::Db::Item it[40];
  int n = db.upcoming(T0, it, 40);
  bool sorted = n > 5, hasAo10 = false;
  for (int i = 1; i < n; i++) sorted = sorted && it[i].p.aos >= it[i - 1].p.aos;
  for (int i = 0; i < n; i++) hasAo10 = hasAo10 || it[i].sat == ao10;
  check(sorted && !hasAo10, "passagens por ordem (só os satélites da tabela)");
  check(n > 0 && db.at(it[0].sat).tle.norad == 7530 && it[0].p.aos == 1797759323, "a primeira é o AO-7 às 09:35");
  int g[4];
  check(db.geos(g, 4) == 1 && g[0] == qo, "QO-100 na lista dos geoestacionários");
  db.setAll(true);
  calls = 0;
  while (db.busy() && calls < 2000) { db.work(T0, 60); calls++; }
  n = db.upcoming(T0, it, 40);
  for (int i = 0; i < n; i++) hasAo10 = hasAo10 || it[i].sat == ao10;
  check(hasAo10, "com \"todos\": também o AO-10");
  // janela envelhecida: recalcula
  const uint32_t later = T0 + 4 * 3600;
  db.work(later, 60);
  check(db.busy() || db.at(0).from == later, "ao fim de 3 h recalcula");
  check(near(db.newestTleAgeDays(T0), -2.047, 0.001), "idade do TLE mais recente (dias)");

  char body[2048];
  const size_t len = qrz::insertBody("AB12-CD34", "<CALL:6>EA1ABC <MODE:2>CW <EOR>", body, sizeof(body));
  check(len && !strcmp(body, "KEY=AB12-CD34&ACTION=INSERT&ADIF=%3CCALL%3A6%3EEA1ABC%20%3CMODE%3A2%3ECW%20%3CEOR%3E"),
        "QRZ: corpo do pedido");
  check(qrz::insertBody("k", "x", body, 10) == 0, "QRZ: não cabe");
  char why[96];
  check(qrz::parse("RESULT=OK&LOGID=130877825&COUNT=1", why, sizeof(why)) == qrz::Q_OK, "QRZ: OK");
  check(qrz::parse("RESULT=FAIL&REASON=Unable+to+add+QSO+to+database%3A+duplicate&EXTENDED=", why, sizeof(why)) ==
                qrz::Q_DUPLICATE &&
            !strcmp(why, "Unable to add QSO to database: duplicate"),
        "QRZ: duplicado (motivo descodificado)");
  check(qrz::parse("RESULT=AUTH&REASON=invalid api key", why, sizeof(why)) == qrz::Q_AUTH, "QRZ: chave inválida");
  check(qrz::parse("<html>502</html>", why, sizeof(why)) == qrz::Q_FAIL, "QRZ: resposta estranha");
}

int main() {
  testLocator();
  testAstro();
  testSat();
  testSatDb();
  testLog();
  testRepeaters();
  testMorse();
  testSolarDx();
  testCalcBands();
  printf("ham_tests: %d OK, %d falhas\n", g_ok, g_fail);
  return g_fail ? 1 : 0;
}
