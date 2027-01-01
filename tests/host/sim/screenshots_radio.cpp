// screenshots_radio — desenha a interface verdadeira do FieldDeck Rádio (src/ham/ui_ham.cpp)
// com satélites (TLE públicos da Celestrak, 22/12/2026), um registo, repetidores e
// spots de DX inventados. Uso:
//   make -C tests/host screenshots-radio  →  tests/host/sim/out-radio/*.png
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <zlib.h>

#include <string>
#include <vector>

#include "app/platform.h"
#include "ham/dxspots.h"
#include "ham/ham_config.h"
#include "ham/logbook.h"
#include "ham/repeaters.h"
#include "ham/satdb.h"
#include "ham/solar.h"
#include "hw/gps.h"
#include "hw/input.h"
#include "hw/power.h"
#include "hw/sound.h"
#include "ui/display.h"

#include "../../../src/ham/ui_ham.cpp"

// Linhas do arranque nas capturas em inglês (FIELDDECK_LANG_EN=1).
#define SL(pt, en) (getenv("FIELDDECK_LANG_EN") ? (en) : (pt))

uint32_t g_simMs = 1000;
uint32_t g_simEpoch0 = 1797933600;  // 22/12/2026 10:00 UTC
static uint32_t g_rng = 0x6A09E667;
bool input::next(InputEvent&) { return false; }  // sem teclado no simulador
uint32_t platform::millis32() { return g_simMs; }
uint32_t platform::epoch() { return g_simEpoch0 + g_simMs / 1000; }
uint32_t platform::random32() {
  g_rng ^= g_rng << 13;
  g_rng ^= g_rng >> 17;
  g_rng ^= g_rng << 5;
  return g_rng;
}
int16_t platform::tzOffsetMin() { return 0; }  // Portugal no inverno

// ── hardware falso ──────────────────────────────────────────────────────────
static GpsState g_gps;
const GpsState& gps::state() { return g_gps; }
int power::percent() { return 81; }
float power::voltage() { return 4.01f; }
uint32_t input::lastActivityMs() { return g_simMs; }
void input::keyboardLight(bool) {}
void input::noteActivity() {}
static sound::Settings g_snd;
sound::Settings& sound::settings() { return g_snd; }
void sound::saveSettings() {}
void sound::play(sound::Tone) {}
LGFX_TDeck* LGFX_TDeck::instance = nullptr;
hamcfg::Config& hamcfg::get() { static Config c; return c; }
bool hamcfg::save() { return true; }

static hamlog::Qso g_qsoBuf[500];
static hamlog::Log g_log(g_qsoBuf, 500);
static sat::Entry g_satBuf[20];
static sat::Db g_sats(g_satBuf, 20);
static rpt::Repeater g_rpts[20];
static int g_nRpts = 0;
static dx::List g_spots;
static solar::Data g_solar;
static std::string g_lastMorse;
static int g_alerts = 0, g_cluster = ui::CL_OFF;

// TLE públicos (Celestrak, grupo "amateur", 22/12/2026)
static const char* TLE =
    "OSCAR 7 (AO-7)\n1 07530U 74089B   26356.29474323 -.00000030  00000+0  10208-3 0  9996\n"
    "2 07530 101.9845  11.4567 0012415 131.8563 239.3613 12.53701149384093\n"
    "EYESAT A (AO-27)\n1 22825U 93061C   26356.44198819  .00000023  00000+0  25611-4 0  9997\n"
    "2 22825  98.6671  63.5677 0007273 267.2655  92.7695 14.30982487733922\n"
    "JAS-2 (FO-29)\n1 24278U 96046B   26356.47193187 -.00000007  00000+0  30903-4 0  9996\n"
    "2 24278  98.5091 179.4657 0349319 327.8872  30.1407 13.53282527498635\n"
    "ISS (ZARYA)\n1 25544U 98067A   26356.41438001  .00006286  00000+0  11819-3 0  9997\n"
    "2 25544  51.6325  88.4731 0006733 155.1090 205.0224 15.49955939600937\n"
    "SAUDISAT 1C (SO-50)\n1 27607U 02058C   26356.20161051  .00000174  00000+0  38814-4 0  9994\n"
    "2 27607  64.5524 267.1201 0064649 227.4360 132.1280 14.83409628292344\n"
    "FUNCUBE-1 (AO-73)\n1 39444U 13066AE  26356.37354023  .00002353  00000+0  14027-3 0  9998\n"
    "2 39444  97.8503 332.3326 0032796 283.6425  76.1153 15.11802804708072\n"
    "DIWATA-2B\n1 43678U 18084H   26356.52467606  .00001289  00000+0  10584-3 0  9997\n"
    "2 43678  98.1232 201.0475 0010336 269.7332  90.2706 15.01083121444467\n"
    "ES'HAIL 2\n1 43700U 18090A   26356.42181535  .00000164  00000+0  00000+0 0  9992\n"
    "2 43700   0.0145 304.4211 0002515  10.8732 313.3413  1.00270013 29569\n"
    "RS-44 & BREEZE-KM R/B\n1 44909U 19096E   26356.34092061  .00000036  00000+0  92483-4 0  9996\n"
    "2 44909  82.5202 214.6729 0218388  64.5499 297.8023 12.79750970326419\n"
    "GREENCUBE (IO-117)\n1 53109U 22080E   26356.03734009 -.00000003  00000+0  00000+0 0  9990\n"
    "2 53109  70.1211 232.8950 0008637 250.6348 109.3378  6.42583782104138\n"
    "ASRTU-1 (AO-123)\n1 61781U 24199AY  26356.25723613  .00003401  00000+0  91926-4 0  9997\n"
    "2 61781  97.2713 223.2313 0013067   0.1874 359.9374 15.38345152162812\n";

static const char* SOLAR_XML =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" ?>\n<solar>\n<solardata>\n<updated> 22 Dec 2026 0941 GMT</updated>\n"
    "<solarflux>142</solarflux>\n<aindex> 7</aindex>\n<kindex> 2</kindex>\n<xray>C1.2</xray>\n<sunspots>118</sunspots>\n"
    "<solarwind>388.1</solarwind>\n<magneticfield> -1.8</magneticfield>\n<calculatedconditions>\n"
    "<band name=\"80m-40m\" time=\"day\">Fair</band>\n<band name=\"30m-20m\" time=\"day\">Good</band>\n"
    "<band name=\"17m-15m\" time=\"day\">Good</band>\n<band name=\"12m-10m\" time=\"day\">Fair</band>\n"
    "<band name=\"80m-40m\" time=\"night\">Good</band>\n<band name=\"30m-20m\" time=\"night\">Good</band>\n"
    "<band name=\"17m-15m\" time=\"night\">Fair</band>\n<band name=\"12m-10m\" time=\"night\">Poor</band>\n"
    "</calculatedconditions>\n<calculatedvhfconditions>\n"
    "<phenomenon name=\"vhf-aurora\" location=\"northern_hemi\">Band Closed</phenomenon>\n"
    "<phenomenon name=\"E-Skip\" location=\"europe\">Band Closed</phenomenon>\n"
    "</calculatedvhfconditions>\n</solardata>\n</solar>\n";

// ── ecrã → PNG ──────────────────────────────────────────────────────────────
static void putU32(std::vector<uint8_t>& v, uint32_t x) {
  for (int i = 3; i >= 0; i--) v.push_back(uint8_t(x >> (8 * i)));
}
static void chunk(FILE* f, const char* type, const std::vector<uint8_t>& data) {
  std::vector<uint8_t> c;
  putU32(c, uint32_t(data.size()));
  c.insert(c.end(), type, type + 4);
  c.insert(c.end(), data.begin(), data.end());
  putU32(c, uint32_t(crc32(0, c.data() + 4, uInt(c.size() - 4))));
  fwrite(c.data(), 1, c.size(), f);
}
static int g_shot = 0;
static void savePng(const char* name, int scale = 2) {
  LGFX_TDeck* s = LGFX_TDeck::instance;
  const int w = s->width(), h = s->height();
  std::vector<uint8_t> rgbv(size_t(w) * h * 3);
  s->readRectRGB(0, 0, w, h, rgbv.data());
  const int SW = w * scale, SH = h * scale;
  std::vector<uint8_t> raw;
  raw.reserve(size_t(SH) * (SW * 3 + 1));
  for (int y = 0; y < SH; y++) {
    raw.push_back(0);
    for (int x = 0; x < SW; x++) {
      const uint8_t* px = &rgbv[(size_t(y / scale) * w + x / scale) * 3];
      raw.insert(raw.end(), px, px + 3);
    }
  }
  uLongf zn = compressBound(uLong(raw.size()));
  std::vector<uint8_t> z(zn);
  compress2(z.data(), &zn, raw.data(), uLong(raw.size()), 9);
  z.resize(zn);
  char path[128];
  snprintf(path, sizeof(path), "out-radio/%02d-%s.png", ++g_shot, name);
  FILE* f = fopen(path, "wb");
  if (!f) { perror(path); exit(1); }
  static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  fwrite(sig, 1, 8, f);
  std::vector<uint8_t> ihdr;
  putU32(ihdr, uint32_t(SW));
  putU32(ihdr, uint32_t(SH));
  ihdr.insert(ihdr.end(), {8, 2, 0, 0, 0});
  chunk(f, "IHDR", ihdr);
  chunk(f, "IDAT", z);
  chunk(f, "IEND", {});
  fclose(f);
  printf("%s\n", path);
}

static void key(char k) {
  InputEvent e;
  e.kind = IN_KEY;
  e.key = k;
  ui::handle(e);
}
static void keys(const char* s) {
  for (; *s; s++) key(*s);
}
static void press(InputKind k, int times = 1) {
  for (int i = 0; i < times; i++) {
    InputEvent e;
    e.kind = k;
    ui::handle(e);
  }
}
static void step(uint32_t ms) {
  for (uint32_t t = 0; t < ms; t += 20) {
    g_simMs += 20;
    g_sats.work(platform::epoch(), 40);
  }
}
static void draw() {
  step(200);
  ui::lastDraw = 0;
  ui::dirty = true;
  ui::loop();
  for (int i = 0; i < 60 && ui::animating(); i++) {  // as listas acabam de deslizar
    g_simMs += 33;
    ui::loop();
  }
}
// A ajuda deste ecrã, só para procurar textos cortados (não muda o tempo simulado).
static void layoutProbe() {
  const bool was = ui::helpOpen;
  ui::helpOpen = true;
  ui::lastDraw = 0;
  ui::dirty = true;
  ui::loop();
  ui::helpOpen = was;
  ui::lastDraw = 0;
  ui::dirty = true;
}
static void shot(const char* name, bool keepToast = false) {
  if (!keepToast) ui::toastText[0] = 0;
  draw();
  savePng(name);
  layoutProbe();
}
static int g_checkFail = 0;
static void check(bool ok, const char* what) {
  printf("%s %s\n", ok ? "OK:" : "FALHOU:", what);
  if (!ok) g_checkFail++;
}

static void addQso(int minutesAgo, const char* call, double mhz, const char* mode, const char* s, const char* r,
                   const char* grid = "", const char* name = "", const char* sat = "", bool qrz = true) {
  hamlog::Qso q;
  q.epoch = platform::epoch() - uint32_t(minutesAgo) * 60;
  q.freqMHz = mhz;
  snprintf(q.call, sizeof(q.call), "%s", call);
  snprintf(q.mode, sizeof(q.mode), "%s", mode);
  snprintf(q.rstS, sizeof(q.rstS), "%s", s);
  snprintf(q.rstR, sizeof(q.rstR), "%s", r);
  snprintf(q.grid, sizeof(q.grid), "%s", grid);
  snprintf(q.name, sizeof(q.name), "%s", name);
  snprintf(q.sat, sizeof(q.sat), "%s", sat);
  snprintf(q.myGrid, sizeof(q.myGrid), "IM58kr");
  q.powerW = 50;
  q.flags = qrz ? hamlog::F_QRZ : 0;
  g_log.add(q);
}

// Repetidores inventados à volta de Lisboa (a lista verdadeira vem da REP).
static void addRpt(const char* call, float out, float in, float pl, uint8_t modes, double lat, double lon,
                   const char* city, const char* site, bool onAir = true) {
  rpt::Repeater& r = g_rpts[g_nRpts++];
  snprintf(r.call, sizeof(r.call), "%s", call);
  r.outMHz = out;
  r.inMHz = in;
  r.pl = pl;
  r.modes = modes;
  r.dmrCC = 1;
  r.onAir = onAir;
  r.latE7 = int32_t(lround(lat * 1e7));
  r.lonE7 = int32_t(lround(lon * 1e7));
  snprintf(r.city, sizeof(r.city), "%s", city);
  snprintf(r.site, sizeof(r.site), "%s", site);
  snprintf(r.updated, sizeof(r.updated), "2026-11-02");
}

static void spot(const char* line) {
  dx::Spot s;
  if (dx::parseLine(line, s)) g_spots.add(s);
  else printf("spot recusado: %s\n", line);
}

int main() {
  mkdir("out-radio", 0755);
  g_snd.on = true;
  hamcfg::Config& c = hamcfg::get();
  c.lang = getenv("FIELDDECK_LANG_EN") ? 1 : 0;  // capturas em inglês ou português
  snprintf(c.call, sizeof(c.call), "CT7BRA");
  snprintf(c.ssid, sizeof(c.ssid), "Casa");
  snprintf(c.qrzKey, sizeof(c.qrzKey), "0000-0000-0000-0000");  // falsa
  c.tzMin = 0;

  static const double LAT = 38.7223, LON = -9.1393;
  g_gps.present = g_gps.fix = true;
  g_gps.lat = LAT;
  g_gps.lon = LON;
  g_gps.altM = 50;
  g_gps.hasAlt = true;
  g_gps.sats = 9;

  static sat::Transponder tp[sat::Db::MAX_TP];
  g_sats.setTransponders(tp, sat::defaultTransponders(tp, sat::Db::MAX_TP));
  check(g_sats.loadTleText(TLE, strlen(TLE)) == 11, "11 TLE carregados");
  g_sats.setSite(sat::Site{LAT, LON, 50});
  g_sats.setMinEl(5);
  solar::parse(SOLAR_XML, strlen(SOLAR_XML), g_solar);

  addQso(2900, "EA4AAA", 14.074, "FT8", "-08", "-12", "IN80", "", "", true);
  addQso(2500, "F5BBB", 7.130, "SSB", "59", "57", "JN18", "Jean");
  addQso(1500, "CT1CCC", 145.500, "FM", "59", "59", "IM58", "Rui");
  addQso(300, "DL1DDD", 14.025, "CW", "599", "579", "JO62");
  addQso(95, "EA7EEE", 435.800, "FM", "59", "55", "IM76", "", "SO-50", false);
  addQso(40, "G4FFF", 21.074, "FT8", "-04", "-10", "IO91", "", "", false);

  addRpt("CQ0XAA", 145.6625f, 145.0625f, 67.0f, rpt::M_FM, 38.7800, -9.1700, "Lisboa", "Monsanto (inventado)");
  addRpt("CQ0XBB", 438.7250f, 431.1250f, 0, rpt::M_DMR, 38.7400, -9.1500, "Lisboa", "Avenidas (inventado)");
  addRpt("CQ0XCC", 145.7500f, 145.1500f, 88.5f, rpt::M_FM | rpt::M_C4FM, 38.7900, -9.3900, "Sintra", "Serra (inventado)");
  addRpt("CQ0XDD", 439.1250f, 431.5250f, 0, rpt::M_DSTAR, 38.5300, -8.8900, "Set\xC3\xBA" "bal", "Arr\xC3\xA1" "bida (inventado)");
  addRpt("CQ0XEE", 145.6000f, 145.0000f, 71.9f, rpt::M_FM, 39.2300, -8.6800, "Santar\xC3\xA9m", "Castelo (inventado)");
  addRpt("CQ0XFF", 438.6000f, 431.0000f, -1, rpt::M_FM | rpt::M_DMR, 38.6600, -9.2000, "Almada", "Cristo Rei (inventado)");
  addRpt("CQ0XGG", 29.6400f, 29.5400f, 0, rpt::M_FM, 38.7000, -9.4200, "Cascais", "Farol (inventado)", false);
  addRpt("CQ0XHH", 1297.0000f, 1291.0000f, 0, rpt::M_DSTAR, 38.7600, -9.1300, "Lisboa", "Lumiar (inventado)");

  spot("DX de EA1XYZ:     14025.0  JA1ABC       CW 15 dB 26 WPM               0952Z");
  spot("DX de F4XYZ:      21074.0  VK2ABC       FT8 -12 dB                     0955Z");
  spot("DX de DL2XYZ:     18100.0  ZS6ABC       FT8 strong                     0957Z");
  spot("DX de CT2XYZ:     14195.0  PY2ABC       SSB 59 Brasil                  0958Z");
  spot("DX de G3XYZ:      7012.5   F5BBB        CW                             0959Z");
  spot("DX de I2XYZ:      50313.0  CT1CCC       FT8 Es?                        1000Z");

  ui::HamDeps deps{};
  deps.log = &g_log;
  deps.sats = &g_sats;
  deps.rpts = g_rpts;
  deps.rptCount = [] { return g_nRpts; };
  deps.spots = &g_spots;
  deps.solar = &g_solar;
  deps.solarEpoch = [] { return platform::epoch() - 1100; };
  deps.logAdd = [](const hamlog::Qso& q, char* m, size_t cap) { m[0] = 0; return g_log.add(q); };
  deps.logRewrite = [](char* m, size_t cap) { snprintf(m, cap, "Registo guardado"); return true; };
  deps.exportCabrillo = [](char* m, size_t cap) { snprintf(m, cap, "Cabrillo: 3 QSO (concurso.log)"); return true; };
  deps.qrzUpload = [](char* m, size_t cap) {
    int n = 0;
    for (int i = 0; i < g_log.count(); i++)
      if (!(g_log.at(i).flags & hamlog::F_QRZ)) { g_log.edit(i).flags |= hamlog::F_QRZ; n++; }
    snprintf(m, cap, "QRZ: %d enviados", n);
    return true;
  };
  deps.update = [](ui::Update, char* m, size_t cap) { snprintf(m, cap, SL("Sem liga\xC3\xA7\xC3\xA3o Wi-Fi", "No Wi-Fi connection")); return false; };
  deps.wifiConnect = [](char* m, size_t cap) { snprintf(m, cap, SL("Sem liga\xC3\xA7\xC3\xA3o Wi-Fi", "No Wi-Fi connection")); return false; };
  deps.wifiUp = [] { return g_cluster == ui::CL_ON; };
  deps.wifiInfo = [](char* out, size_t cap) { snprintf(out, cap, g_cluster == ui::CL_ON ? "192.168.1.57 \xC2\xB7 -61 dBm" : SL("desligado", "off")); };
  deps.clusterSet = [](bool on) { g_cluster = on ? ui::CL_ON : ui::CL_OFF; };
  deps.clusterState = [] { return int8_t(g_cluster); };
  deps.position = [](double& lat, double& lon, double& alt, bool& gps) {
    lat = g_gps.lat;
    lon = g_gps.lon;
    alt = g_gps.altM;
    gps = true;
    return g_gps.fix;
  };
  deps.morse = [](const char* t) { g_lastMorse = t; };
  deps.morseStop = [] {};
  deps.morseBusy = [] { return false; };
  deps.alert = [] { g_alerts++; };
  deps.saveCfg = [] {};
  deps.reboot = [] {};
  deps.rebootToLauncher = [] { return true; };
  deps.sdOk = [] { return true; };
  deps.touchEnabled = [] { return true; };
  deps.setTouch = [](bool) {};
  ui::begin(deps);
  ui::splash("CT7BRA");
  ui::splash(SL("Teclado OK", "Keyboard OK"));
  ui::splash(SL("SD OK \xC2\xB7 6 QSO \xC2\xB7 11 sat\xC3\xA9lites \xC2\xB7 8 repetidores", "SD OK \xC2\xB7 6 QSO \xC2\xB7 11 satellites \xC2\xB7 8 repeaters"));
  ui::splash(SL("Wi-Fi configurado (liga s\xC3\xB3 quando for preciso)", "Wi-Fi set (connects only when needed)"));
  {  // animação de arranque: o quadro final; BOOT_FRAMES=1 grava também os quadros todos (para um GIF)
    const uint32_t t0 = g_simMs;
    if (getenv("BOOT_FRAMES")) {
      const int keep = g_shot;
      for (int i = 0; i <= 80; i++) {
        g_simMs = t0 + uint32_t(i) * 66;
        ui::splashRedraw();
        char n[16];
        snprintf(n, sizeof(n), "boot-%03d", i);
        savePng(n, 1);
        g_shot = keep;
      }
    }
    g_simMs = t0 + 4600;
    ui::splashRedraw();
    g_simMs = t0;
  }
  savePng("arranque");

  // passagens: tudo calculado antes das capturas
  for (int i = 0; i < 400 && g_sats.busy(); i++) step(20);
  check(!g_sats.busy(), "passagens calculadas");

  // Posição
  ui::tab = ui::T_POS;
  key('l');
  keys("JN18du");
  key('\r');
  shot("posicao");
  check(!strcmp(ui::target, "JN18du"), "locator de destino escrito");

  // Satélites
  ui::tab = ui::T_SAT;
  shot("satelites");
  sat::Db::Item items[20];
  const int n = g_sats.upcoming(platform::epoch(), items, 20);
  check(n >= 5, "várias passagens nas próximas 24 h");
  // avançar o relógio para o meio de uma passagem com transponder linear (ou a melhor)
  int pick = -1;
  for (int i = 0; i < n && pick < 0; i++) {
    const sat::Entry& e = g_sats.at(items[i].sat);
    for (int k = 0; k < e.nTp; k++)
      if (g_sats.tp(e.tp[k]).kind == sat::K_LINEAR && items[i].p.maxEl > 20) pick = i;
  }
  if (pick < 0) pick = 0;
  const sat::Pass p = items[pick].p;
  const char* name = g_sats.at(items[pick].sat).shortName;
  printf("passagem escolhida: %s  máx %.0f°\n", name, p.maxEl);
  g_simEpoch0 = p.tca - 120 - g_simMs / 1000;
  ui::satSel = 0;
  ui::satTop = 0;
  shot("satelites-agora");
  // o primeiro da lista é o geoestacionário; procura a linha da passagem
  for (int i = 0; i < 12; i++) {
    ui::SatRow rows[44];
    const int k = ui::satRows(rows, 44, platform::epoch());
    if (ui::satSel < k && !rows[ui::satSel].geo && rows[ui::satSel].sat == items[pick].sat) break;
    press(IN_DOWN);
  }
  key('\r');
  check(ui::satDetail, "pormenor do satélite");
  const sat::Entry& e = g_sats.at(ui::detSat);
  for (int k = 0; k < e.nTp; k++)
    if (g_sats.tp(e.tp[k]).kind == sat::K_LINEAR) ui::detTp = k;
  press(IN_UP, 25);
  shot("satelite-pormenor");
  key('r');
  check(ui::tab == ui::T_LOG && ui::form.sat[0] && ui::form.rxMHz > 0, "R regista com o satélite e as duas frequências");
  ui::tab = ui::T_SAT;
  ui::satDetail = false;
  ui::satSel = 0;
  key('\r');
  shot("satelite-qo100");
  key(0x08);
  g_simEpoch0 = 1797933600;
  g_simMs = 400000;

  // Sol e Lua
  ui::tab = ui::T_SUN;
  shot("sol-lua");

  // Registo: escrever um QSO
  ui::tab = ui::T_LOG;
  ui::formReset(false);
  ui::logSel = ui::LF_FREQ;
  keys("14.250");
  ui::logSel = ui::LF_MODE;
  press(IN_LEFT);
  while (strcmp(ui::form.mode, "SSB")) press(IN_RIGHT);
  ui::logSel = ui::LF_CALL;
  keys("f5bbb");
  key(' ');
  shot("registo-escrever");
  check(!strcmp(ui::form.call, "F5BBB") || !strcmp(ui::form.call, "f5bbb"), "indicativo escrito");
  ui::logSel = ui::LF_NAME;
  keys("Jean");
  key('\r');
  check(g_log.count() == 7 && !strcmp(g_log.at(6).call, "F5BBB") && fabs(g_log.at(6).freqMHz - 14.25) < 1e-6,
        "Enter regista o QSO");
  ui::toastText[0] = 0;
  ui::logSel = ui::LF_LIST;
  key('\r');
  shot("registo-lista");
  key('\r');
  shot("registo-pormenor");
  key(0x08);
  key('q');
  check(g_log.pendingQrz() == 0, "Q envia os pendentes ao QRZ");
  key(0x08);
  // concurso
  snprintf(c.contest, sizeof(c.contest), "CQ-WW-SSB");
  c.contestStart = platform::epoch() - 60;
  c.contestEnd = 0;
  ui::formReset(false);
  ui::setFreq(14.250);
  ui::setMode("SSB");
  ui::logSel = ui::LF_CALL;
  keys("F5BBB");
  shot("registo-concurso");
  c.contestStart = 0;
  ui::formReset(false);

  // Repetidores
  ui::tab = ui::T_RPT;
  ui::rptSel = 0;
  shot("repetidores");
  key('\r');
  shot("repetidor-pormenor");
  key(0x08);
  key('b');
  shot("repetidores-2m");
  key('b');
  key('b');
  key('b');
  key('b');
  key('b');
  check(ui::rptBand == 0, "B percorre as bandas");

  // DX
  ui::tab = ui::T_DX;
  key('c');
  shot("dx-cluster");
  key('\r');
  check(ui::tab == ui::T_LOG && ui::form.call[0], "Enter num spot preenche o registo");
  ui::tab = ui::T_DX;
  key('c');

  // Ferramentas
  ui::tab = ui::T_TOOLS;
  ui::tool = -1;
  shot("ferramentas");
  ui::openTool(ui::TL_ANT);
  key('1');
  key('4');
  key('5');
  key('.');
  key('5');
  key('\r');
  check(fabs(ui::cFreq - 145.5) < 1e-9, "frequência escrita na calculadora");
  shot("ferramenta-antenas");
  key(0x08);
  ui::openTool(ui::TL_COAX);
  shot("ferramenta-coaxial");
  key(0x08);
  ui::openTool(ui::TL_PATH);
  shot("ferramenta-percurso");
  key(0x08);
  ui::openTool(ui::TL_KOCH);
  key('\r');
  check(g_lastMorse.size() == 5, "Koch toca um grupo de 5");
  keys(g_lastMorse.c_str());
  key('\r');
  shot("ferramenta-koch");
  key(0x08);
  ui::tool = -1;
  ui::openTool(ui::TL_QCODE);
  shot("ferramenta-codigo-q");
  ui::tool = -1;
  ui::openTool(ui::TL_IDTIMER);
  key('\r');
  step(10 * 60 * 1000 + 500);
  shot("ferramenta-id");
  check(g_alerts >= 1, "temporizador de identificação apita aos 10 min");
  key('\r');
  ui::tool = -1;

  // Configuração
  ui::tab = ui::T_CONFIG;
  ui::cfgSel = ui::CF_CALL;
  ui::cfgTop = 0;
  ui::toastText[0] = 0;
  shot("configuracao");
  ui::cfgSel = ui::CF_U_TLE;
  key('\r');
  shot("configuracao-sem-wifi", true);
  ui::toastText[0] = 0;
  ui::cfgSel = ui::CF_CSTART;
  ui::cfgTop = 22;
  shot("configuracao-concurso");

  // sem posição
  g_gps.fix = false;
  ui::tab = ui::T_POS;
  ui::target[0] = 0;
  shot("posicao-sem-gps");
  // Ajuda de teclas: ? no primeiro separador abre-a, qualquer tecla fecha.
  key('1');
  key('?');
  shot("ajuda-teclas");
  key('?');
  printf("%s\n", g_checkFail ? "HOUVE FALHAS" : "tudo OK");
  return g_checkFail ? 1 : 0;
}
