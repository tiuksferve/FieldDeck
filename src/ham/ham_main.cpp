// FieldDeck Rádio — ferramentas de radioamador para o LILYGO T-Deck Plus.
//
// Posição e locator pelo GPS, satélites (SGP4) com Doppler, Sol e Lua,
// registo de QSOs (ADIF no cartão, envio ao QRZ, Cabrillo), repetidores da
// REP, DX cluster por telnet, contas de antena e treino de CW. O Wi-Fi só se
// liga quando é preciso (actualizar dados, QRZ, cluster).
//
// Cartão: /fielddeck/radio/  amateur.tle · repetidores.csv · registo.adi ·
//         solar.xml · satelites.csv (opcional) · concurso.log
#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <esp_ota_ops.h>
#include <esp_random.h>
#include <sys/time.h>
#include <time.h>

#include "app/appinfo.h"
#include "app/psram.h"
#include "app/platform.h"
#include "app/tz.h"
#include "board.h"
#include "ham/dxspots.h"
#include "ham/ham_config.h"
#include "ham/locator.h"
#include "ham/logbook.h"
#include "ham/morse.h"
#include "ham/qrz.h"
#include "ham/repeaters.h"
#include "ham/satdb.h"
#include "ham/solar.h"
#include "ham/ui_ham.h"
#include "hw/clock.h"
#include "hw/tilenet.h"
#include "hw/gps.h"
#include "hw/input.h"
#include "hw/net.h"
#include "hw/net_roots.h"
#include "hw/power.h"
#include "hw/sound.h"
#include "hw/storage.h"
#include "hw/touch.h"

// Textos do arranque e avisos no idioma das definições.
#define TR(pt, en) (hamcfg::get().lang ? (en) : (pt))

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

static constexpr const char* TLE_FILE = MD_SD_DIR "/amateur.tle";
static constexpr const char* RPT_FILE = MD_SD_DIR "/repetidores.csv";
static constexpr const char* LOG_FILE = MD_SD_DIR "/registo.adi";
static constexpr const char* SOLAR_FILE = MD_SD_DIR "/solar.xml";
static constexpr const char* SATS_FILE = MD_SD_DIR "/satelites.csv";
static constexpr const char* SATS_EXAMPLE = MD_SD_DIR "/satelites-exemplo.csv";
static constexpr const char* CAB_FILE = MD_SD_DIR "/concurso.log";

static constexpr const char* TLE_URL = "https://celestrak.org/NORAD/elements/gp.php?GROUP=amateur&FORMAT=tle";
static constexpr const char* RPT_URL = "https://www.repetidores.rep.pt/wp/wp-json/rbm/v1/repeaters?country=Portugal";
static constexpr const char* SOLAR_URL = "https://www.hamqsl.com/solarxml.php";

static constexpr int LOG_CAP = 5000;
static constexpr int SAT_CAP = 120;
static constexpr int RPT_CAP = 400;

// ── relógio ─────────────────────────────────────────────────────────────────
static bool clockValid() { return time(nullptr) > 1700000000; }
uint32_t platform::millis32() { return millis(); }
uint32_t platform::epoch() { return clockValid() ? uint32_t(time(nullptr)) : 0; }
uint32_t platform::random32() { return esp_random(); }
int16_t platform::tzOffsetMin() {
  const hamcfg::Config& c = hamcfg::get();
  return tz::offsetMin(c.tzMin, c.euDst, epoch());
}

template <typename T>
static T* psramAlloc(size_t n) {
  void* p = heap_caps_malloc(sizeof(T) * n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) p = malloc(sizeof(T) * n);
  return static_cast<T*>(p);
}

// ── dados ───────────────────────────────────────────────────────────────────
static hamlog::Log* g_log;
static sat::Db* g_sats;
static rpt::Repeater* g_rpts;
static int g_nRpts = 0;
static dx::List* g_spots;
static solar::Data g_solar;
static uint32_t g_solarEpoch = 0;
static char g_ver[16] = FIELDDECK_VERSION;

static bool position(double& lat, double& lon, double& alt, bool& fromGps) {
  const hamcfg::Config& c = hamcfg::get();
  const GpsState& g = gps::state();
  if (c.useGps && g.fix) {
    lat = g.lat;
    lon = g.lon;
    alt = g.hasAlt ? g.altM : c.altM;
    fromGps = true;
    return true;
  }
  fromGps = false;
  alt = c.altM;
  return c.locator[0] && loc::fromLocator(c.locator, lat, lon);
}

// ── registo no cartão ───────────────────────────────────────────────────────
static hamlog::Station station() {
  hamlog::Station st;
  st.call = hamcfg::get().call;
  st.myRef = hamcfg::get().myRef;
  return st;
}

static void onLoadQso(const hamlog::Qso& q, void*) { g_log->add(q); }

static int loadLog() {
  if (!storage::readBegin(LOG_FILE)) return 0;
  hamlog::AdifReader r;
  r.onQso = onLoadQso;
  static char (&buf)[2048] = psram::cold<char[2048]>();
  size_t n;
  while ((n = storage::readChunk(buf, sizeof(buf))) > 0) r.feed(buf, n);
  storage::readEnd();
  return g_log->count();
}

static bool logAdd(const hamlog::Qso& q, char* msg, size_t cap) {
  if (!g_log->add(q)) {
    snprintf(msg, cap, TR("Registo cheio (%d QSO)", "Log full (%d QSO)"), LOG_CAP);
    return false;
  }
  if (!storage::ok()) {
    snprintf(msg, cap, TR("Sem cart\xC3\xA3o: QSO s\xC3\xB3 em mem\xC3\xB3ria", "No SD card: QSO in memory only"));
    return true;
  }
  char hdr[160], rec[1024];
  hamlog::adifHeader(hdr, sizeof(hdr), g_ver);
  hamlog::adifRecord(q, station(), rec, sizeof(rec));
  const bool ok = storage::appendLine(LOG_FILE, hdr, rec);
  storage::flush();  // um QSO não se perde num corte de energia
  if (!ok) snprintf(msg, cap, TR("Erro a escrever no cart\xC3\xA3o", "SD card write error"));
  return true;
}

static bool logRewrite(char* msg, size_t cap) {
  if (!storage::ok()) { snprintf(msg, cap, TR("Sem cart\xC3\xA3o SD", "No SD card")); return false; }
  storage::flush();
  if (!storage::writeBegin(LOG_FILE)) { snprintf(msg, cap, TR("Erro a escrever no cart\xC3\xA3o", "SD card write error")); return false; }
  static char (&rec)[1024] = psram::cold<char[1024]>();
  size_t n = hamlog::adifHeader(rec, sizeof(rec), g_ver);
  bool ok = storage::writeChunk(rec, n) && storage::writeChunk("\n", 1);
  const hamlog::Station st = station();
  for (int i = 0; i < g_log->count() && ok; i++) {
    n = hamlog::adifRecord(g_log->at(i), st, rec, sizeof(rec));
    ok = storage::writeChunk(rec, n) && storage::writeChunk("\n", 1);
  }
  ok = storage::writeEnd(ok) && ok;
  snprintf(msg, cap, "%s", ok ? TR("Registo guardado", "Log saved") : TR("Erro a escrever o registo", "Log write error"));
  return ok;
}

static bool exportCabrillo(char* msg, size_t cap) {
  const hamcfg::Config& c = hamcfg::get();
  if (!c.contestStart) { snprintf(msg, cap, TR("Inicie um concurso primeiro", "Start a contest first")); return false; }
  if (!c.contest[0]) { snprintf(msg, cap, TR("Falta o nome do concurso", "Contest name missing")); return false; }
  if (!storage::ok()) { snprintf(msg, cap, TR("Sem cart\xC3\xA3o SD", "No SD card")); return false; }
  const uint32_t from = c.contestStart, to = c.contestEnd ? c.contestEnd : 0xFFFFFFFF;
  static const char* powers[] = {"HIGH", "LOW", "QRP"};
  char grid[8] = "";
  double lat, lon, alt;
  bool gps;
  if (position(lat, lon, alt, gps)) loc::toLocator(lat, lon, 4, grid, sizeof(grid));
  hamlog::Contest ct;
  ct.name = c.contest;
  ct.call = c.call;
  ct.power = powers[c.contestPower % 3];
  ct.grid = grid;
  ct.version = g_ver;
  storage::flush();
  if (!storage::writeBegin(CAB_FILE)) { snprintf(msg, cap, TR("Erro a escrever no cart\xC3\xA3o", "SD card write error")); return false; }
  static char (&buf)[1024] = psram::cold<char[1024]>();
  bool ok = storage::writeChunk(buf, hamlog::cabrilloHeader(ct, hamlog::cabrilloCategoryMode(*g_log, from), buf, sizeof(buf)));
  int n = 0;
  for (int i = 0; i < g_log->count() && ok; i++) {
    const hamlog::Qso& q = g_log->at(i);
    if (q.epoch < from || q.epoch > to) continue;
    ok = storage::writeChunk(buf, hamlog::cabrilloQso(q, c.call, buf, sizeof(buf)));
    n++;
  }
  ok = ok && storage::writeChunk(buf, hamlog::cabrilloFooter(buf, sizeof(buf)));
  ok = storage::writeEnd(ok) && ok;
  if (ok) snprintf(msg, cap, "Cabrillo: %d QSO (concurso.log)", n);
  else snprintf(msg, cap, TR("Erro a escrever o Cabrillo", "Cabrillo write error"));
  return ok;
}

// ── Wi-Fi ───────────────────────────────────────────────────────────────────
static int8_t g_cluster = ui::CL_OFF;

static void netDone() {
  if (g_cluster == ui::CL_OFF || g_cluster == ui::CL_ERROR) net::disconnect();  // poupa bateria
}

static bool netUp(char* msg, size_t cap) {
  const hamcfg::Config& c = hamcfg::get();
  if (!c.ssid[0]) { snprintf(msg, cap, TR("Configure a rede Wi-Fi primeiro", "Set up Wi-Fi first")); return false; }
  net::configure(c.ssid, c.pass, c.lang);
  if (!net::connect(12000)) { snprintf(msg, cap, TR("Sem liga\xC3\xA7\xC3\xA3o Wi-Fi", "No Wi-Fi connection")); return false; }
  if (!clk::trusted()) net::syncTime(4000);
  return true;
}

static bool wifiConnect(char* msg, size_t cap) {
  if (!netUp(msg, cap)) return false;
  const bool t = net::syncTime(6000);
  char ip[20];
  net::localIp(ip, sizeof(ip));
  snprintf(msg, cap, "Wi-Fi %s \xC2\xB7 %s", ip, t ? TR("hora certa", "clock set") : TR("sem NTP", "no NTP"));
  netDone();
  return true;
}

static bool wifiUp() { return net::up(); }

static void wifiInfo(char* out, size_t cap) {
  if (!hamcfg::get().ssid[0]) { snprintf(out, cap, TR("sem rede", "no network")); return; }
  if (!net::up()) { snprintf(out, cap, TR("desligado", "off")); return; }
  char ip[20];
  net::localIp(ip, sizeof(ip));
  snprintf(out, cap, "%s \xC2\xB7 %d dBm", ip, net::rssi());
}

static void loadTransponders() {
  static sat::Transponder (&tp)[sat::Db::MAX_TP] = psram::cold<sat::Transponder[sat::Db::MAX_TP]>();
  int n = 0;
  struct Ctx {
    sat::Transponder* tp;
    int* n;
  } ctx{tp, &n};
  if (storage::exists(SATS_FILE))
    storage::forEachLine(SATS_FILE, [](const char* line, void* p) {
      Ctx& c = *static_cast<Ctx*>(p);
      if (*c.n < sat::Db::MAX_TP && sat::transponderFromCsv(line, c.tp[*c.n])) (*c.n)++;
      return true;
    }, &ctx);
  if (!n) n = sat::defaultTransponders(tp, sat::Db::MAX_TP);
  g_sats->setTransponders(tp, n);
}

static void writeSatsExample() {
  if (!storage::ok() || storage::exists(SATS_EXAMPLE)) return;
  static sat::Transponder (&tp)[sat::Db::MAX_TP] = psram::cold<sat::Transponder[sat::Db::MAX_TP]>();
  const int n = sat::defaultTransponders(tp, sat::Db::MAX_TP);
  if (!storage::writeBegin(SATS_EXAMPLE)) return;
  char line[200];
  int k = snprintf(line, sizeof(line), "# Copy to satelites.csv and edit / copie e altere. Frequencies in MHz; kind FM|LIN|DIGI|BCN.\n%s\n",
                   sat::TRANSPONDER_CSV_HEADER);
  bool ok = storage::writeChunk(line, size_t(k));
  static const char* kinds[] = {"FM", "LIN", "DIGI", "BCN"};
  for (int i = 0; i < n && ok; i++) {
    const sat::Transponder& t = tp[i];
    k = snprintf(line, sizeof(line), "%s;%s;%s;%s;%.3f;%.3f;%.3f;%.3f;%d;%.1f;%s\n", t.sat, t.match, t.label, kinds[t.kind],
                 t.upLo, t.upHi, t.dnLo, t.dnHi, t.inverting ? 1 : 0, t.toneDHz / 10.0, t.note);
    ok = storage::writeChunk(line, size_t(k));
  }
  storage::writeEnd(ok);
}

static int loadTle() {
  const size_t cap = 160 * 1024;
  char* buf = psramAlloc<char>(cap);
  if (!buf) return 0;
  const size_t n = storage::readFile(TLE_FILE, (uint8_t*)buf, cap);
  g_sats->clear();
  if (n) g_sats->loadTleText(buf, n);
  free(buf);
  return g_sats->count();
}

static int loadRpts() {
  g_nRpts = 0;
  storage::forEachLine(RPT_FILE, [](const char* line, void*) {
    if (g_nRpts < RPT_CAP && rpt::fromCsv(line, g_rpts[g_nRpts])) g_nRpts++;
    return g_nRpts < RPT_CAP;
  }, nullptr);
  return g_nRpts;
}

static void loadSolar() {
  static char (&buf)[8192] = psram::cold<char[8192]>();
  if (!storage::readText(SOLAR_FILE, buf, sizeof(buf))) return;
  const char* mark = strstr(buf, "<!-- fielddeck ");
  if (mark) g_solarEpoch = uint32_t(strtoul(mark + 14, nullptr, 10));
  solar::parse(buf, strlen(buf), g_solar);
}

static bool update(ui::Update what, char* msg, size_t cap) {
  if (!netUp(msg, cap)) return false;
  char err[48] = "";
  bool ok = false;
  switch (what) {
    case ui::UPD_TIME: {
      ok = net::syncTime(8000);
      snprintf(msg, cap, "%s", ok ? TR("Hora acertada (NTP)", "Clock set (NTP)") : TR("NTP sem resposta", "NTP: no reply"));
      break;
    }
    case ui::UPD_TLE: {
      const size_t cap2 = 128 * 1024;
      char* buf = psramAlloc<char>(cap2);
      const long n = buf ? net::get(TLE_URL, buf, cap2, err, sizeof(err)) : -1;
      int sats = 0;
      if (n > 0) {
        // valida antes de substituir o ficheiro
        static sat::Entry* tmp = nullptr;
        if (!tmp) tmp = psramAlloc<sat::Entry>(4);
        sat::Db test(tmp, 4);
        if (test.loadTleText(buf, size_t(n)) > 0) {
          g_sats->clear();
          sats = g_sats->loadTleText(buf, size_t(n));
          ok = true;
          if (storage::ok() && !storage::writeFile(TLE_FILE, (const uint8_t*)buf, size_t(n)))
            snprintf(err, sizeof(err), TR(" (n\xC3\xA3o gravado no cart\xC3\xA3o)", " (not saved to SD)"));
        } else {
          snprintf(err, sizeof(err), TR("TLE inv\xC3\xA1lido", "Invalid TLE"));
        }
      }
      free(buf);
      if (ok) snprintf(msg, cap, TR("TLE: %d sat\xC3\xA9lites%s", "TLE: %d satellites%s"), sats, err);
      else snprintf(msg, cap, "TLE: %s", err);
      break;
    }
    case ui::UPD_RPT: {
      const size_t cap2 = 768 * 1024;
      char* buf = psramAlloc<char>(cap2);
      const long n = buf ? net::get(RPT_URL, buf, cap2, err, sizeof(err)) : -1;
      if (n > 0) {
        rpt::Repeater* tmp = psramAlloc<rpt::Repeater>(RPT_CAP);
        const int k = tmp ? rpt::parseRepJson(buf, size_t(n), tmp, RPT_CAP) : 0;
        if (k > 0) {
          memcpy(g_rpts, tmp, sizeof(rpt::Repeater) * size_t(k));
          g_nRpts = k;
          ok = true;
          if (storage::ok() && storage::writeBegin(RPT_FILE)) {
            char line[256];
            bool w = storage::writeChunk(rpt::CSV_HEADER, strlen(rpt::CSV_HEADER)) && storage::writeChunk("\n", 1);
            for (int i = 0; i < k && w; i++) {
              const size_t l = rpt::toCsv(g_rpts[i], line, sizeof(line) - 1);
              line[l] = '\n';
              w = storage::writeChunk(line, l + 1);
            }
            storage::writeEnd(w);
          }
        } else {
          snprintf(err, sizeof(err), TR("resposta inesperada", "unexpected reply"));
        }
        free(tmp);
      }
      free(buf);
      if (ok) snprintf(msg, cap, TR("Repetidores: %d", "Repeaters: %d"), g_nRpts);
      else snprintf(msg, cap, TR("Repetidores: %s", "Repeaters: %s"), err);
      break;
    }
    case ui::UPD_SOLAR: {
      static char (&buf)[8192] = psram::cold<char[8192]>();
      const size_t room = sizeof(buf) - 40;
      const long n = net::get(SOLAR_URL, buf, room, err, sizeof(err));
      solar::Data d;
      if (n > 0 && solar::parse(buf, size_t(n), d)) {
        g_solar = d;
        g_solarEpoch = platform::epoch();
        ok = true;
        if (storage::ok()) {
          char mark[40];
          const int m = snprintf(mark, sizeof(mark), "\n<!-- fielddeck %lu -->\n", (unsigned long)g_solarEpoch);
          memcpy(buf + n, mark, size_t(m) + 1);
          storage::writeFile(SOLAR_FILE, (const uint8_t*)buf, size_t(n) + size_t(m));
        }
        snprintf(msg, cap, TR("Propaga\xC3\xA7\xC3\xA3o: SFI %d \xC2\xB7 K %d", "Propagation: SFI %d \xC2\xB7 K %d"), d.sfi, d.k);
      } else {
        snprintf(msg, cap, TR("Propaga\xC3\xA7\xC3\xA3o: %s", "Propagation: %s"), err[0] ? err : TR("resposta inv\xC3\xA1lida", "invalid reply"));
      }
      break;
    }
  }
  netDone();
  return ok;
}

static bool qrzUpload(char* msg, size_t cap) {
  const hamcfg::Config& c = hamcfg::get();
  if (!c.qrzKey[0]) { snprintf(msg, cap, TR("Falta a chave da API do QRZ", "QRZ API key missing")); return false; }
  if (!g_log->pendingQrz()) { snprintf(msg, cap, TR("Nada por enviar ao QRZ", "Nothing to send to QRZ")); return true; }
  if (!netUp(msg, cap)) return false;
  static char (&rec)[1024] = psram::cold<char[1024]>();
  static char (&body)[3200] = psram::cold<char[3200]>();
  static char (&resp)[512] = psram::cold<char[512]>();
  char why[96] = "", err[48] = "";
  int sent = 0, failed = 0, fails = 0;
  bool auth = false;
  const hamlog::Station st = station();
  for (int i = 0; i < g_log->count() && sent + failed < 50; i++) {
    if (g_log->at(i).flags & hamlog::F_QRZ) continue;
    hamlog::adifRecord(g_log->at(i), st, rec, sizeof(rec));
    if (!qrz::insertBody(c.qrzKey, rec, body, sizeof(body))) { failed++; continue; }
    const int code = net::post(qrz::URL, body, QRZ_ROOT_CA, resp, sizeof(resp), err, sizeof(err));
    const qrz::Result r = code == 200 ? qrz::parse(resp, why, sizeof(why)) : qrz::Q_FAIL;
    if (r == qrz::Q_OK || r == qrz::Q_DUPLICATE) {
      g_log->edit(i).flags |= hamlog::F_QRZ;
      sent++;
      fails = 0;
    } else if (r == qrz::Q_AUTH) {
      auth = true;
      break;
    } else {
      failed++;
      if (++fails >= 3) break;  // o QRZ não está a aceitar: não insistir
    }
  }
  netDone();
  char tmp[64];
  if (sent) logRewrite(tmp, sizeof(tmp));  // guarda as marcas de enviado
  if (auth) snprintf(msg, cap, TR("QRZ recusou a chave da API", "QRZ rejected the API key"));
  else if (failed) snprintf(msg, cap, TR("QRZ: %d enviados, %d falharam %s", "QRZ: %d sent, %d failed %s"), sent, failed, err[0] ? err : why);
  else snprintf(msg, cap, TR("QRZ: %d enviados", "QRZ: %d sent"), sent);
  return sent > 0 && !failed;
}

// ── DX cluster ──────────────────────────────────────────────────────────────
static char g_clLine[256];
static size_t g_clLen = 0;
static bool g_clLogged = false;
static uint32_t g_clSince = 0;

static void clusterSet(bool on) {
  if (!on) {
    net::tcpClose();
    g_cluster = ui::CL_OFF;
    net::disconnect();
    return;
  }
  char msg[64];
  if (!netUp(msg, sizeof(msg))) { ui::toast(msg); g_cluster = ui::CL_ERROR; return; }
  const hamcfg::Config& c = hamcfg::get();
  if (!net::tcpOpen(c.cluster, c.clusterPort, 8000)) {
    ui::toast(TR("Cluster n\xC3\xA3o responde", "Cluster not responding"));
    g_cluster = ui::CL_ERROR;
    net::disconnect();
    return;
  }
  g_cluster = ui::CL_CONNECTING;
  g_clLen = 0;
  g_clLogged = false;
  g_clSince = millis();
}

static int8_t clusterState() { return g_cluster; }

static void clusterLogin() {
  char s[24];
  snprintf(s, sizeof(s), "%s\r\n", hamcfg::get().call);
  net::tcpWrite(s);
  g_clLogged = true;
  g_cluster = ui::CL_ON;
  net::tcpWrite("sh/dx 30\r\n");  // os mais recentes, para não começar vazio
}

static void clusterLoop() {
  if (g_cluster != ui::CL_CONNECTING && g_cluster != ui::CL_ON) return;
  char buf[256];
  const int n = net::tcpRead(buf, sizeof(buf));
  if (n < 0) {
    g_cluster = ui::CL_ERROR;
    ui::toast(TR("Cluster desligou", "Cluster disconnected"));
    net::disconnect();
    return;
  }
  for (int i = 0; i < n; i++) {
    const char ch = buf[i];
    if (ch == '\n' || ch == '\r') {
      if (!g_clLen) continue;
      g_clLine[g_clLen] = 0;
      dx::Spot s;
      if (dx::parseLine(g_clLine, s)) {
        s.rxMs = millis();
        g_spots->add(s);
      }
      g_clLen = 0;
    } else if (g_clLen + 1 < sizeof(g_clLine)) {
      g_clLine[g_clLen++] = ch;
    }
  }
  // pedido do indicativo (sem fim de linha): "login:", "Please enter your call:"
  if (!g_clLogged) {
    g_clLine[g_clLen] = 0;
    char low[64];
    snprintf(low, sizeof(low), "%s", g_clLen > 40 ? g_clLine + g_clLen - 40 : g_clLine);
    for (char* p = low; *p; p++) *p = char(tolower((unsigned char)*p));
    if (strstr(low, "login") || strstr(low, "call") || millis() - g_clSince > 15000) clusterLogin();
  }
}

// ── Morse e avisos ──────────────────────────────────────────────────────────
static void playMorse(const char* text) {
  const hamcfg::Config& c = hamcfg::get();
  static morse::Seg (&seg)[600] = psram::cold<morse::Seg[600]>();
  static sound::Beep (&beeps)[600] = psram::cold<sound::Beep[600]>();
  const int n = morse::toSegments(text, morse::timing(c.wpm, c.fwpm), seg, 600);
  for (int i = 0; i < n; i++) beeps[i] = sound::Beep{uint16_t(seg[i].on ? c.toneHz : 0), seg[i].ms};
  sound::playSequence(beeps, n);
}

static void alert() {
  if (!sound::settings().on) return;
  static const sound::Beep b[] = {{1760, 90}, {0, 70}, {1760, 90}, {0, 70}, {2093, 160}};
  sound::playSequence(b, 5);
}

// ── sistema ─────────────────────────────────────────────────────────────────
static void reboot() {
  storage::flush();
  net::disconnect();
  delay(100);
  ESP.restart();
}

static bool rebootToLauncher() {
  const esp_partition_t* running = esp_ota_get_running_partition();
  const esp_partition_t* target =
      esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, nullptr);
  if (!target) target = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_TEST, nullptr);
  if (!target || target == running) return false;
  if (esp_ota_set_boot_partition(target) != ESP_OK) return false;
  reboot();
  return true;
}

static void saveCfg() { hamcfg::save(); }
static bool sdOk() { return storage::ok(); }
static bool touchEnabled() { return touch::ok() && touch::enabled(); }
static int rptCount() { return g_nRpts; }
static uint32_t solarEpoch() { return g_solarEpoch; }

// ── consola série ───────────────────────────────────────────────────────────
static void runCommand(char* line) {
  char* arg = strchr(line, ' ');
  if (arg) *arg++ = 0;
  char msg[96];
  if (!strcmp(line, "info")) {
    const GpsState& g = gps::state();
    double lat = 0, lon = 0, alt = 0;
    bool fromGps = false;
    char l[12] = "-";
    if (position(lat, lon, alt, fromGps)) loc::toLocator(lat, lon, 6, l, sizeof(l));
    Serial.printf("%s %s  GPS fix=%d sats=%u  SD %s  hora %s\n", hamcfg::get().call, l, g.fix, g.sats,
                  storage::ok() ? "ok" : "-", clk::trusted() ? "certa" : "?");
    Serial.printf("QSO %d (%d por enviar)  TLE %d  repetidores %d  spots %d\n", g_log->count(), g_log->pendingQrz(),
                  g_sats->count(), g_nRpts, g_spots->count());
  } else if (!strcmp(line, "tle")) {
    update(ui::UPD_TLE, msg, sizeof(msg));
    Serial.println(msg);
  } else if (!strcmp(line, "rpt")) {
    update(ui::UPD_RPT, msg, sizeof(msg));
    Serial.println(msg);
  } else if (!strcmp(line, "solar")) {
    update(ui::UPD_SOLAR, msg, sizeof(msg));
    Serial.println(msg);
  } else if (!strcmp(line, "ntp")) {
    update(ui::UPD_TIME, msg, sizeof(msg));
    Serial.println(msg);
  } else if (!strcmp(line, "qrz")) {
    qrzUpload(msg, sizeof(msg));
    Serial.println(msg);
  } else if (!strcmp(line, "cw")) {
    playMorse(arg && *arg ? arg : "CQ DE FIELDDECK");
  } else if (!strcmp(line, "beep")) {
    alert();
  } else if (!strcmp(line, "reboot")) {
    reboot();
  } else if (!strcmp(line, "launcher")) {
    if (!rebootToLauncher()) Serial.println("Launcher n\xC3\xA3o encontrado");
  } else {
    Serial.println("comandos: info | tle | rpt | solar | ntp | qrz | cw <texto> | beep | reboot | launcher");
  }
}

static void serialConsole() {
  static char line[128];
  static size_t n = 0;
  while (Serial.available()) {
    char c = char(Serial.read());
    if (c == '\n' || c == '\r') {
      if (n) {
        line[n] = 0;
        runCommand(line);
        n = 0;
      }
    } else if (n < sizeof(line) - 1) {
      line[n++] = c;
    }
  }
}

// ── arranque ────────────────────────────────────────────────────────────────
void setup() {
  pinMode(PIN_POWER_ON, OUTPUT);
  digitalWrite(PIN_POWER_ON, HIGH);
  Serial.begin(115200);
  clk::begin();
  for (int cs : {PIN_TFT_CS, PIN_SD_CS, PIN_LORA_CS}) {
    pinMode(cs, OUTPUT);
    digitalWrite(cs, HIGH);
  }
  SPI.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI);
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);

  const bool hadCfg = hamcfg::load();
  // A rede Wi-Fi é a mesma em todas as apps (NVS comum, ver tilenet): a comum
  // ganha; uma rede só do Rádio (versões antigas) passa a ser a comum.
  tilenet::loadPrefs();
  {
    hamcfg::Config& hc = hamcfg::get();
    tilenet::Prefs& tp = tilenet::prefs();
    if (tp.ssid[0]) {
      snprintf(hc.ssid, sizeof(hc.ssid), "%s", tp.ssid);
      snprintf(hc.pass, sizeof(hc.pass), "%s", tp.pass);
    } else if (hc.ssid[0]) {
      snprintf(tp.ssid, sizeof(tp.ssid), "%s", hc.ssid);
      snprintf(tp.pass, sizeof(tp.pass), "%s", hc.pass);
      tilenet::savePrefs();
    }
  }
  g_log = new hamlog::Log(psramAlloc<hamlog::Qso>(LOG_CAP), LOG_CAP);
  sat::Entry* se = psramAlloc<sat::Entry>(SAT_CAP);
  for (int i = 0; i < SAT_CAP; i++) new (&se[i]) sat::Entry();
  g_sats = new sat::Db(se, SAT_CAP);
  g_rpts = psramAlloc<rpt::Repeater>(RPT_CAP);
  g_spots = new (psramAlloc<dx::List>(1)) dx::List();
  const hamcfg::Config& c = hamcfg::get();
  g_sats->setAll(c.allSats);
  g_sats->setMinEl(c.minEl);

  ui::HamDeps deps{};
  deps.log = g_log;
  deps.sats = g_sats;
  deps.rpts = g_rpts;
  deps.rptCount = rptCount;
  deps.spots = g_spots;
  deps.solar = &g_solar;
  deps.solarEpoch = solarEpoch;
  deps.logAdd = logAdd;
  deps.logRewrite = logRewrite;
  deps.exportCabrillo = exportCabrillo;
  deps.qrzUpload = qrzUpload;
  deps.update = update;
  deps.wifiConnect = wifiConnect;
  deps.wifiUp = wifiUp;
  deps.wifiInfo = wifiInfo;
  deps.clusterSet = clusterSet;
  deps.clusterState = clusterState;
  deps.position = position;
  deps.morse = playMorse;
  deps.morseStop = sound::stop;
  deps.morseBusy = sound::busy;
  deps.alert = alert;
  deps.saveCfg = saveCfg;
  deps.reboot = reboot;
  deps.rebootToLauncher = rebootToLauncher;
  deps.sdOk = sdOk;
  deps.touchEnabled = touchEnabled;
  deps.setTouch = touch::setEnabled;
  ui::begin(deps);
  ui::splash(hadCfg ? (c.call[0] ? c.call : TR("Defini\xC3\xA7\xC3\xB5" "es carregadas", "Settings loaded")) : TR("Primeira vez: defina o indicativo", "First run: set your callsign"));

  power::begin();
  ui::splash(input::begin() ? TR("Teclado OK", "Keyboard OK") : TR("Teclado n\xC3\xA3o responde (0x55)", "Keyboard not responding (0x55)"));
  touch::loadSettings();
  sound::loadSettings();
  {
    const bool tp = touch::begin(), snd = sound::begin();
    char l[80];
    snprintf(l, sizeof(l), TR("Ecr\xC3\xA3 t\xC3\xA1til %s \xC2\xB7 som %s", "Touchscreen %s \xC2\xB7 sound %s"), tp ? "OK" : TR("n\xC3\xA3o encontrado", "not found"), snd ? "OK" : TR("erro", "error"));
    ui::splash(l);
  }
  char line[96];
  if (storage::begin()) {
    loadTransponders();
    writeSatsExample();
    const int nt = loadTle();
    const int nr = loadRpts();
    const int nq = loadLog();
    loadSolar();
    snprintf(line, sizeof(line), TR("SD OK \xC2\xB7 %d QSO \xC2\xB7 %d sat\xC3\xA9lites \xC2\xB7 %d repetidores", "SD OK \xC2\xB7 %d QSO \xC2\xB7 %d satellites \xC2\xB7 %d repeaters"), nq, nt, nr);
  } else {
    loadTransponders();
    snprintf(line, sizeof(line), TR("Sem cart\xC3\xA3o SD (registo s\xC3\xB3 em mem\xC3\xB3ria)", "No SD card (log in memory only)"));
  }
  ui::splash(line);
  gps::begin(true);
  net::configure(c.ssid, c.pass, c.lang);
  ui::splash(c.ssid[0] ? TR("Wi-Fi configurado (liga s\xC3\xB3 quando for preciso)", "Wi-Fi set (connects only when needed)") : TR("Wi-Fi por configurar", "Wi-Fi not set up"));
  Serial.printf("FieldDeck R\xC3\xA1" "dio %s\n", FIELDDECK_VERSION);
  ui::splashDone();
}

void loop() {
  serialConsole();
  gps::poll();
  clk::poll();
  InputEvent ev;
  for (int i = 0; i < 4 && input::next(ev); i++) ui::handle(ev);
  touch::Report tr;
  if (touch::poll(tr)) {
    input::noteActivity();
    ui::touch(tr.n, tr.x, tr.y);
  }
  // satélites: a posição muda pouco; as passagens calculam-se aos poucos
  static uint32_t lastSite = 0;
  if (!lastSite || millis() - lastSite > 10000) {
    lastSite = millis();
    double lat, lon, alt;
    bool fromGps;
    if (position(lat, lon, alt, fromGps)) g_sats->setSite(sat::Site{lat, lon, alt});
  }
  double lat, lon, alt;
  bool fromGps;
  if (position(lat, lon, alt, fromGps)) g_sats->work(platform::epoch(), 12);
  clusterLoop();
  power::update();
  ui::loop();
  delay(2);
}
