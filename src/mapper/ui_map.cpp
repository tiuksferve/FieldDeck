// ui_map.cpp — os ecrãs da Cobertura no T-Deck.
//
// Separadores (← → ou 1–5): Mapa · Medição · Amostras · Espectro · Configuração.
// R muda de rede (Meshtastic → MeshCore → alternar), P sonda já.
#include "mapper/ui_map.h"

#include "hw/sound.h"
#include "mapper/map_config.h"
#include "ui/kit.h"
#include "ui/specview.h"

namespace ui {

static MapDeps D;

enum Tab : uint8_t { T_MAP, T_LIVE, T_LIST, T_SPECTRUM, T_CONFIG, T_COUNT };
static const char* tabName(int t) {
  static const char* pt[] = {"Mapa", "Medi\xC3\xA7\xC3\xA3o", "Amostras", "Espectro", "Configura\xC3\xA7\xC3\xA3o"};
  static const char* en[] = {"Map", "Live", "Samples", "Spectrum", "Settings"};
  return (langEn ? en : pt)[t];
}

static Tab tab = T_MAP;
static bool dirty = true;
static uint32_t lastDraw = 0;
static bool screenOn = true;
static bool locked = false;        // trava: só o clique do trackball a abre
static uint32_t lockedWakeMs = 0;  // acendeu travado (mensagem nova): apaga-se sozinho
static void lockNow() {
  locked = true;
  screenOn = false;
  backlightSet(0);
  input::keyboardLight(false);  // volta a acender-se com Alt+B
}
static int mapZoom = 0;
static float mapKmPerPx = 0;
static int listSel = 0, listTop = 0;
static int cfgSel = 1, cfgTop = 0;
static bool confirmClear = false;

static uint16_t netColor(uint8_t n) { return n == cov::NET_MC ? C_BLUE : C_ACCENT; }
static uint16_t netColorD(uint8_t n) { return n == cov::NET_MC ? C_BLUE_D : C_ACCENT_D; }
static uint16_t levelColor(float snr) {
  const uint16_t c[] = {C_ACCENT, C_GOLD, C_ORANGE, C_RED};
  return c[cov::snrLevel(snr)];
}
// Uma sonda vale pelo pior dos dois sentidos.
static float sampleSnr(const cov::Sample& s) { return s.hasUp && s.snrUp < s.snr ? s.snrUp : s.snr; }

void toast(const char* text) {
  toastSet(text, 2500);
  dirty = true;
}

static bool showSample(const cov::Sample& s) {
  const mapcfg::Config& c = mapcfg::get();
  if (c.filter == mapcfg::F_MT && s.net != cov::NET_MT) return false;
  if (c.filter == mapcfg::F_MC && s.net != cov::NET_MC) return false;
  if (c.probesOnly && s.kind == cov::K_HEARD) return false;
  return true;
}

static const char* modeName(uint8_t m) {
  if (m == cov::MODE_MT) return "M-Powered";
  if (m == cov::MODE_MC) return "MeshCore";
  return L("Alternar", "Alternate");
}

static void cycleMode() {
  cov::Engine& e = *D.eng;
  const uint8_t m = uint8_t((e.settings.mode + 1) % 3);
  e.setMode(m, millis());
  D.saveCfg();
  char t[48];
  snprintf(t, sizeof(t), "%s: %s", L("Rede", "Network"), modeName(m));
  toast(t);
}

static void fmtAgo(uint32_t ms, char* out, size_t cap) {
  char a[16];
  fmtAge(millis() - ms, a, sizeof(a));
  snprintf(out, cap, "%s", a);
}

// ── moldura ─────────────────────────────────────────────────────────────────
static void drawTopBar() {
  TopBarInfo tb;
  tb.title = tabName(tab);
  tb.tab = tab;
  tb.tabs = T_COUNT;
  static const uint8_t ICONS[T_COUNT] = {TI_MAP, TI_PULSE, TI_LIST, TI_WAVE, TI_GEAR};
  navIcons = ICONS;
  const uint8_t a = D.eng->active();
  if (!D.radioOk()) tb.alert = "LoRa!";
  else if (specRunning()) {
    tb.alert = "ESP";
    tb.alertColor = C_GOLD;
  }
  else if (D.dutyHeld && D.dutyHeld()) {
    tb.alert = "DUTY";
    tb.alertColor = C_ORANGE;
  }
  else {
    tb.alert = cov::netShort(a);
    tb.alertColor = netColor(a);
  }
  drawTopBar(tb);
}

// ── Mapa ────────────────────────────────────────────────────────────────────
static MapPt mapPts[2];
static constexpr int MAP_SEGS = 48;
static MapSeg mapSegs[MAP_SEGS];

static MapScene buildScene() {
  MapScene s;
  const GpsState& g = gps::state();
  s.haveMe = g.fix;
  s.myLat = g.lat;
  s.myLon = g.lon;
  if (!g.fix && D.store->count()) {  // sem GPS: onde estão os dados mais recentes
    s.haveCenter = true;
    s.cLat = D.store->at(0).lat();
    s.cLon = D.store->at(0).lon();
  }
  int n = 0;
  for (uint8_t net = 0; net < cov::NET_COUNT; net++) {  // os alvos das sondas, se tiverem posição
    const uint32_t t = D.eng->settings.target[net];
    double la, lo;
    if (!t || !D.eng->port(net).positionOf(t, la, lo)) continue;
    MapPt& p = mapPts[n++];
    p = MapPt();
    p.lat = la;
    p.lon = lo;
    p.id = t;
    char nm[24];
    D.eng->port(net).nameOf(t, nm, sizeof(nm));
    snprintf(p.label, sizeof(p.label), "%s", nm);
    p.color = netColor(net);
  }
  s.pts = mapPts;
  s.n = n;
  // A rota da última sonda com resposta de cada rede, como no M-Powered: a ida
  // e a volta salto a salto, com o SNR; os nós sem posição ficam tracejados.
  int ns = 0;
  const uint8_t filt = mapcfg::get().filter;
  for (uint8_t net = 0; net < cov::NET_COUNT; net++) {
    if ((filt == mapcfg::F_MT && net != cov::NET_MT) || (filt == mapcfg::F_MC && net != cov::NET_MC)) continue;
    for (int back = 1; back >= 0; back--) {  // a volta primeiro: a ida fica por cima
      cov::RouteHop hop[24];
      const int hn = D.eng->port(net).lastRoute(back, hop, 24);
      if (hn < 2) continue;
      float snr[24];
      for (int i = 0; i < hn; i++) snr[i] = hop[i].hasSnr ? hop[i].snr : NAN;
      auto pos = [&](int i, double& la, double& lo) {
        if (hop[i].me) { la = g.lat; lo = g.lon; return g.fix; }
        la = hop[i].lat;
        lo = hop[i].lon;
        return hop[i].hasPos;
      };
      ns += routeSegs(mapSegs + ns, MAP_SEGS - ns, hn, pos, snr, !back);
    }
  }
  s.segs = mapSegs;
  s.ns = ns;
  return s;
}

static void overlay(const MapProj& proj) {
  const cov::Store& st = *D.store;
  for (size_t i = st.count(); i-- > 0;) {  // as mais antigas primeiro: as recentes ficam por cima
    const cov::Sample& s = st.at(i);
    if (!showSample(s)) continue;
    int x, y;
    if (!proj(s.lat(), s.lon(), x, y) || x < 0 || x >= W || y < MAP_TOP || y >= MAP_BOTTOM) continue;
    if (s.kind == cov::K_PROBE_FAIL) {
      cv.drawLine(x - 3, y - 3, x + 3, y + 3, C_BG);
      cv.drawLine(x - 3, y - 2, x + 2, y + 3, C_RED);
      cv.drawLine(x - 3, y + 3, x + 3, y - 3, C_RED);
      continue;
    }
    const uint16_t col = levelColor(sampleSnr(s));
    const int r = s.kind == cov::K_PROBE_OK ? 4 : 3;
    if (s.net == cov::NET_MC) {
      cv.fillRect(x - r - 1, y - r - 1, 2 * r + 3, 2 * r + 3, C_BG);
      cv.fillRect(x - r, y - r, 2 * r + 1, 2 * r + 1, col);
    } else {
      cv.fillCircle(x, y, r + 1, C_BG);
      cv.fillCircle(x, y, r, col);
    }
    if (s.kind == cov::K_PROBE_OK) cv.drawCircle(x, y, r + 3, C_TEXT);
  }
}

// Zoom automático: que caibam as amostras dos últimos 5 km à volta do centro.
static int fitZoom(double clat, double clon) {
  const uint32_t zooms = mapZooms();
  int best = 0;
  for (int z = MAP_AUTO_MAX_Z; z >= 1; z--) {
    if (!(zooms & (1UL << z))) continue;
    if (!best) best = z;
    double cx, cy;
    mercator(clat, clon, z, cx, cy);
    bool fits = true;
    const size_t n = D.store->count() < 400 ? D.store->count() : 400;
    for (size_t i = 0; i < n && fits; i++) {
      const cov::Sample& s = D.store->at(i);
      if (haversineKm(clat, clon, s.lat(), s.lon()) > 5) continue;
      double x, y;
      mercator(s.lat(), s.lon(), z, x, y);
      fits = fabs(x - cx) < W / 2 - 20 && fabs(y - cy) < (MAP_BOTTOM - MAP_TOP) / 2 - 24;
    }
    if (fits && (n || z <= 15)) return z;
    best = z;
  }
  return best;
}
static float fitKmpp(double clat, double clon) {
  double maxKm = 0.5;
  const size_t n = D.store->count() < 400 ? D.store->count() : 400;
  for (size_t i = 0; i < n; i++) {
    const double km = haversineKm(clat, clon, D.store->at(i).lat(), D.store->at(i).lon());
    if (km < 30 && km > maxKm) maxKm = km;
  }
  return float(maxKm * 1.15 / ((MAP_BOTTOM - MAP_TOP) / 2 - 8));
}

static void statusCard() {
  const cov::Engine& e = *D.eng;
  const uint8_t a = e.active();
  const cov::Engine::Last& lh = e.lastHeard(a);
  char buf[64], f[64];
  const int x = 6, y = MAP_TOP + 5, w = 190, h = 34;
  cv.fillRoundRect(x, y, w, h, 7, C_PANEL);
  cv.drawRoundRect(x, y, w, h, 7, C_LINE);
  badge(x + 6, y + 9, cov::netShort(a), netColor(a), 28, 16);
  if (lh.have) {
    fit(lh.heard.name, 90, f, sizeof(f), F_BOLD);
    txt(x + 40, y + 10, f, C_TEXT, F_BOLD, textdatum_t::middle_left);
    snprintf(buf, sizeof(buf), "%.1f dB", lh.heard.snr);
    txt(x + w - 8, y + 10, buf, levelColor(lh.heard.snr), F_BOLD, textdatum_t::middle_right);
    char ago[16];
    fmtAgo(lh.ms, ago, sizeof(ago));
    snprintf(buf, sizeof(buf), "%d dBm \xC2\xB7 %s", lh.heard.rssi, ago);
  } else {
    txt(x + 40, y + 10, L("\xC3\x80 escuta\xE2\x80\xA6", "Listening\xE2\x80\xA6"), C_DIM, F_BODY, textdatum_t::middle_left);
    buf[0] = 0;
  }
  if (e.probing()) snprintf(buf, sizeof(buf), "%s", L("sonda a caminho\xE2\x80\xA6", "probe out\xE2\x80\xA6"));
  else if (e.settings.mode == cov::MODE_ALT) {
    const size_t l = strlen(buf);
    snprintf(buf + l, sizeof(buf) - l, "%s%s %us", l ? " \xC2\xB7 " : "", L("muda em", "switch in"),
             unsigned((e.switchInMs(millis()) + 999) / 1000));
  }
  txt(x + 40, y + 25, buf, C_DIM, F_SMALL, textdatum_t::middle_left);
  hitAdd(x, y, w, h, HK_KEY, 'r');
}

static void legend() {
  int x = 8;
  const int y = MAP_BOTTOM - 10;
  static const char* lab[] = {"5+", "0", "-10", ""};
  const uint16_t col[] = {C_ACCENT, C_GOLD, C_ORANGE, C_RED};
  cv.fillRoundRect(4, y - 8, 158, 16, 6, C_PANEL);
  for (int i = 0; i < 4; i++) {
    cv.fillCircle(x + 3, y, 3, col[i]);
    x += 9;
    if (lab[i][0]) {
      txt(x, y, lab[i], C_DIM, F_SMALL, textdatum_t::middle_left);
      x += txtW(lab[i], F_SMALL) + 5;
    }
  }
  txt(x + 2, y, "dB", C_FAINT, F_SMALL, textdatum_t::middle_left);
  x += 22;
  cv.fillCircle(x + 3, y, 3, C_TEXT);
  txt(x + 9, y, "MP", C_DIM, F_SMALL, textdatum_t::middle_left);
  x += 28;
  cv.fillRect(x, y - 3, 7, 7, C_TEXT);
  txt(x + 10, y, "MC", C_DIM, F_SMALL, textdatum_t::middle_left);
}

static void drawMap() {
  MapScene s = buildScene();
  mapOverlay = overlay;
  double clat = 0, clon = 0;
  int z = mapZoom;
  float kmpp = mapKmPerPx;
  if (mapFree) { clat = mapFreeLat; clon = mapFreeLon; }
  else mapCenter(s, clat, clon);
  if (!z) z = fitZoom(clat, clon);
  if (kmpp <= 0) kmpp = fitKmpp(clat, clon);
  const bool ok = drawMapScene(s, z, kmpp);
  mapOverlay = nullptr;
  if (!ok) {
    drawHint(L("R|rede;P|sonda;\xC3\xA0 espera de GPS", "R|network;P|probe;waiting for GPS"));
    statusCard();
    return;
  }
  statusCard();
  legend();
  drawHint(L("\xE2\x86\x91\xE2\x86\x93|zoom;R|rede;P|sonda;F|filtro;0|centrar",
             "\xE2\x86\x91\xE2\x86\x93|zoom;R|network;P|probe;F|filter;0|recenter"));
}

static void handleMap(const InputEvent& ev) {
  MapScene s = buildScene();
  if (ev.kind == IN_UP || ev.kind == IN_DOWN) {  // o automático passa a fixo a partir do que se vê
    if (!mapZoom && mapLastZ > 0) mapZoom = mapLastZ;
    if (mapKmPerPx <= 0 && mapLastZ == 0) mapKmPerPx = mapLastKmpp;
  }
  if (handleMapZoom(s, ev, mapZoom, mapKmPerPx)) return;
  if (ev.kind == IN_KEY && (ev.key == 'f' || ev.key == 'F')) {
    mapcfg::Config& c = mapcfg::get();
    c.filter = uint8_t((c.filter + 1) % 3);
    static const char* fpt[] = {"Filtro: as duas redes", "Filtro: s\xC3\xB3 M-Powered", "Filtro: s\xC3\xB3 MeshCore"};
    static const char* fen[] = {"Filter: both networks", "Filter: M-Powered only", "Filter: MeshCore only"};
    toast((langEn ? fen : fpt)[c.filter]);
    D.saveCfg();
  }
}

// ── Medição ─────────────────────────────────────────────────────────────────
static void netCard(uint8_t net, int x, int y, int w, int h) {
  const cov::Engine& e = *D.eng;
  const bool act = e.active() == net;
  char buf[64], f[64];
  cv.fillRoundRect(x, y, w, h, 8, C_PANEL);
  cv.drawRoundRect(x, y, w, h, 8, act ? netColor(net) : C_LINE);
  cv.fillCircle(x + 11, y + 11, 4, act ? netColor(net) : C_FAINT);
  txt(x + 20, y + 11, cov::netName(net), act ? C_TEXT : C_DIM, F_BOLD, textdatum_t::middle_left);
  int yy = y + 26;
  txt(x + 8, yy, L("\xC3\xBAltimo ouvido", "last heard"), C_FAINT, F_SMALL);
  yy += 13;
  const cov::Engine::Last& lh = e.lastHeard(net);
  if (lh.have) {
    fit(lh.heard.name, w - 16, f, sizeof(f), F_BOLD);
    txt(x + 8, yy, f, C_TEXT, F_BOLD);
    yy += 15;
    snprintf(buf, sizeof(buf), "%.1f", lh.heard.snr);
    txt(x + 8, yy, buf, levelColor(lh.heard.snr), F_TITLE);
    const int bw = txtW(buf, F_TITLE);
    txt(x + 10 + bw, yy + 5, "dB", C_DIM, F_SMALL);
    char ago[16];
    fmtAgo(lh.ms, ago, sizeof(ago));
    snprintf(buf, sizeof(buf), "%d dBm \xC2\xB7 %s", lh.heard.rssi, ago);
    txt(x + 8, yy + 19, buf, C_DIM, F_SMALL);
    yy += 34;
  } else {
    txt(x + 8, yy, L("nada ainda", "nothing yet"), C_DIM, F_BODY);
    yy += 49;
  }
  cv.drawFastHLine(x + 8, yy, w - 16, C_LINE);
  yy += 5;
  const uint32_t t = e.settings.target[net];
  char nm[24] = "";
  if (t) D.eng->port(net).nameOf(t, nm, sizeof(nm));
  snprintf(buf, sizeof(buf), "%s %s", L("sonda \xE2\x86\x92", "probe \xE2\x86\x92"), t ? nm : L("sem alvo", "no target"));
  fit(buf, w - 16, f, sizeof(f), F_SMALL);
  txt(x + 8, yy, f, t ? C_TEXT : C_FAINT, F_SMALL);
  yy += 14;
  const cov::Engine::LastProbe& lp = e.lastProbe(net);
  if (act && e.probing()) {
    txt(x + 8, yy, L("\xC3\xA0 espera da resposta\xE2\x80\xA6", "waiting for reply\xE2\x80\xA6"), C_GOLD, F_SMALL);
  } else if (lp.have) {
    if (lp.r.ok) {
      snprintf(buf, sizeof(buf), "\xE2\x86\x93%.1f", lp.r.snrDown);
      txt(x + 8, yy, buf, levelColor(lp.r.snrDown), F_SMALLB);
      int xx = x + 12 + txtW(buf, F_SMALLB);
      if (lp.r.hasUp) {
        snprintf(buf, sizeof(buf), "\xE2\x86\x91%.1f", lp.r.snrUp);
        txt(xx, yy, buf, levelColor(lp.r.snrUp), F_SMALLB);
        xx += txtW(buf, F_SMALLB) + 4;
      }
      txt(xx, yy, "dB", C_DIM, F_SMALL);
    } else {
      txt(x + 8, yy, L("sem resposta", "no reply"), C_RED, F_SMALLB);
    }
  }
  if (lp.sent && !(act && e.probing())) {  // respostas / sondas enviadas
    snprintf(buf, sizeof(buf), "%u/%u", lp.ok, lp.sent);
    txt(x + w - 8, yy, buf, C_DIM, F_SMALL, textdatum_t::top_right);
  }
  hitAdd(x, y, w, h, HK_KEY, net == cov::NET_MT ? 'm' : 'c');
}

static void drawLive() {
  const cov::Engine& e = *D.eng;
  const uint8_t a = e.active();
  char buf[80], info[48];
  int y = TOP + 4;
  cv.fillRoundRect(6, y, W - 12, 30, 8, netColorD(a));
  badge(12, y + 7, cov::netName(a), netColor(a), 0, 16);
  D.radioInfo(a, info, sizeof(info));
  txt(W - 12, y + 9, info, C_TEXT, F_SMALL, textdatum_t::middle_right);
  if (e.settings.mode == cov::MODE_ALT)
    snprintf(buf, sizeof(buf), "%s \xC2\xB7 %s %us", L("alternar", "alternate"), L("muda em", "switch in"),
             unsigned((e.switchInMs(millis()) + 999) / 1000));
  else
    snprintf(buf, sizeof(buf), "%s", L("rede fixa", "fixed network"));
  txt(W - 12, y + 21, buf, C_DIM, F_SMALL, textdatum_t::middle_right);
  hitAdd(6, y, W - 12, 30, HK_KEY, 'r');
  y += 35;
  const int ch = BOTTOM - y - 30, cw = (W - 18) / 2;
  netCard(cov::NET_MT, 6, y, cw, ch);
  netCard(cov::NET_MC, 12 + cw, y, cw, ch);
  AirInfo air;
  if (D.airInfo) D.airInfo(air);
  airStrip(air, 12, BOTTOM - 21, W - 24);
  // GPS
  const GpsState& g = gps::state();
  if (g.fix) snprintf(buf, sizeof(buf), "GPS %u sat \xC2\xB7 %.5f, %.5f \xC2\xB7 %u %s", g.sats, g.lat, g.lon,
                      unsigned(D.store->count()), L("amostras", "samples"));
  else snprintf(buf, sizeof(buf), "%s (%u sat)", L("\xC3\x80 espera de GPS: sem amostras", "Waiting for GPS: no samples"), g.sats);
  txt(W / 2, BOTTOM - 8, buf, g.fix ? C_DIM : C_GOLD, F_SMALL, textdatum_t::middle_center);
  drawHint(L("R|rede;P|sonda agora;M/C|escolher a rede", "R|network;P|probe now;M/C|pick network"));
}

static void handleLive(const InputEvent& ev) {
  if (ev.kind != IN_KEY) return;
  if (ev.key == 'm' || ev.key == 'M') { D.eng->setMode(cov::MODE_MT, millis()); D.saveCfg(); }
  else if (ev.key == 'c' || ev.key == 'C') { D.eng->setMode(cov::MODE_MC, millis()); D.saveCfg(); }
}

// ── Amostras ────────────────────────────────────────────────────────────────
static int listIndex(int* out, int cap) {  // índices no anel das que passam o filtro
  int n = 0;
  for (size_t i = 0; i < D.store->count() && n < cap; i++)
    if (showSample(D.store->at(i))) out[n++] = int(i);
  return n;
}

static void drawList() {
  static int (&idx)[600] = psram::cold<int[600]>();
  const int n = listIndex(idx, 600);
  if (listSel >= n) listSel = n ? n - 1 : 0;
  const int RH = 20, y0 = TOP + 2;
  const int visible = (BOTTOM - y0) / RH;
  char buf[48], f[48];
  const ScrollRows sr = scrollBegin(listSel, listTop, n, 1, RH, y0, BOTTOM);
  for (int i = sr.first; i < sr.last; i++) {
    const cov::Sample& s = D.store->at(size_t(idx[i]));
    const int y = sr.y(i);
    hitAdd(0, y, W, RH, HK_ROW, i, &listSel, HF_DIRECT);
    if (sr.selected(i)) selRow(3, y, W - 9, RH, 5);
    else if (i % 2) cv.fillRect(3, y, W - 9, RH, C_PANEL);
    char clock[16];
    fmtClock(s.epoch ? s.epoch + platform::tzOffsetMin() * 60 : 0, clock, sizeof(clock));
    txt(9, y + 10, clock, C_FAINT, F_SMALL, textdatum_t::middle_left);
    badge(40, y + 3, cov::netShort(s.net), netColor(s.net), 24, 14, C_BG, F_SMALLB);
    // tipo: ponto (ouvido), anel com ponto (sonda), cruz (sem resposta)
    if (s.kind == cov::K_HEARD) cv.fillCircle(76, y + 10, 2, C_DIM);
    else if (s.kind == cov::K_PROBE_OK) {
      cv.drawCircle(76, y + 10, 5, C_TEXT);
      cv.fillCircle(76, y + 10, 2, C_TEXT);
    } else {
      cv.drawLine(72, y + 6, 80, y + 14, C_RED);
      cv.drawLine(72, y + 14, 80, y + 6, C_RED);
    }
    fit(s.name, 120, f, sizeof(f), F_BODY);
    txt(88, y + 10, f, C_TEXT, F_BODY, textdatum_t::middle_left);
    if (s.kind == cov::K_PROBE_FAIL) {
      txt(W - 12, y + 10, L("sem resposta", "no reply"), C_RED, F_SMALL, textdatum_t::middle_right);
      continue;
    }
    int r = W - 12;
    if (s.hasUp) {
      snprintf(buf, sizeof(buf), "\xE2\x86\x91%.1f", s.snrUp);
      txt(r, y + 10, buf, levelColor(s.snrUp), F_SMALL, textdatum_t::middle_right);
      r -= 44;
    } else {
      snprintf(buf, sizeof(buf), "%d", s.rssi);
      txt(r, y + 10, buf, C_DIM, F_SMALL, textdatum_t::middle_right);
      r -= 34;
    }
    snprintf(buf, sizeof(buf), "%s%.1f", s.kind == cov::K_PROBE_OK ? "\xE2\x86\x93" : "", s.snr);
    txt(r, y + 10, buf, levelColor(s.snr), F_SMALLB, textdatum_t::middle_right);
  }
  if (!n)
    txt(W / 2, 100, L("Sem amostras: precisam de GPS.", "No samples: they need GPS."), C_DIM, F_BODY,
        textdatum_t::top_center);
  scrollEnd(sr);
  drawHint(L("OK|ver no mapa;F|filtro;" MD_SD_DIR "/samples.csv", "OK|show on map;F|filter;" MD_SD_DIR "/samples.csv"));
}

static void handleList(const InputEvent& ev) {
  static int (&idx)[600] = psram::cold<int[600]>();
  const int n = listIndex(idx, 600);
  if (ev.kind == IN_UP && listSel > 0) listSel--;
  else if (ev.kind == IN_DOWN && listSel + 1 < n) listSel++;
  else if ((ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) && n) {
    const cov::Sample& s = D.store->at(size_t(idx[listSel]));
    mapFree = true;
    mapFreeLat = s.lat();
    mapFreeLon = s.lon();
    tab = T_MAP;
  } else if (ev.kind == IN_KEY && (ev.key == 'f' || ev.key == 'F')) {
    mapcfg::Config& c = mapcfg::get();
    c.filter = uint8_t((c.filter + 1) % 3);
    D.saveCfg();
  }
}

// ── Espectro (ui/specview.h) ────────────────────────────────────────────────
static SpecDeps specDeps() {
  SpecDeps d;
  d.sp = D.spectrum;
  d.scan = D.scan;
  d.nMarks = 2;
  for (uint8_t net = 0; net < 2; net++) {
    d.marks[net].mhz = D.netFreq(net);
    d.marks[net].color = netColor(net);
    d.marks[net].label = cov::netShort(net);
    d.marks[net].key = net == cov::NET_MT ? 'm' : 'c';
  }
  d.paused1 = L("Enquanto varre, as redes M-Powered", "While sweeping, M-Powered and");
  d.paused2 = L("e MeshCore ficam paradas.", "MeshCore are paused.");
  d.keysHint = L("M C|redes", "M C|nets");
  return d;
}
static void drawSpectrum() { drawSpectrumView(specDeps()); }
static void handleSpectrum(const InputEvent& ev) { handleSpectrumView(specDeps(), ev); }

// ── Configuração ────────────────────────────────────────────────────────────
enum CfgField {
  CF_H_NET, CF_MODE, CF_ALT, CF_MT_INFO, CF_MC_INFO,
  CF_H_PROBE, CF_PROBES, CF_T_MT, CF_T_MC, CF_EVERY_M, CF_EVERY_S, CF_PROBE_NOW, CF_SND, CF_VOL,
  CF_H_SAMPLES, CF_HEARD, CF_PROBES_ONLY, CF_SAVE_SD, CF_COUNT_INFO, CF_EXPORT, CF_CLEAR,
  CF_MAP, CF_MAP_LAST = CF_MAP + MAPCF_ROWS - 1,
  CF_H_SYS, CF_LANG, CF_THEME, CF_TZ, CF_DST, CF_BRIGHT, CF_SCREEN, CF_TOUCH, CF_REBOOT, CF_LAUNCHER,
  CF_H_ABOUT, CF_NOTE_FIRST, CF_NOTE_LAST = CF_NOTE_FIRST + NOTE_LINES - 1,
  CF_COUNT
};

static void targetText(uint8_t net, char* out, size_t cap) {
  const uint32_t t = D.eng->settings.target[net];
  if (!t) { snprintf(out, cap, "%s", L("nenhum (s\xC3\xB3 ouvir)", "none (listen only)")); return; }
  D.eng->port(net).nameOf(t, out, cap);
}

// ← → percorre os candidatos (os mais recentes primeiro) e "nenhum".
static void cycleTarget(uint8_t net, int dir) {
  static cov::Candidate (&c)[48] = psram::cold<cov::Candidate[48]>();
  const int n = D.eng->port(net).candidates(c, 48);
  uint32_t& t = D.eng->settings.target[net];
  int cur = -1;
  for (int i = 0; i < n; i++)
    if (c[i].id == t) cur = i;
  int next = cur + dir;  // -1 = nenhum
  if (next < -1) next = n - 1;
  if (next >= n) next = -1;
  t = next < 0 ? 0 : c[next].id;
  if (!n) toast(net == cov::NET_MT ? L("Ainda n\xC3\xA3o ouvimos n\xC3\xB3s M-Powered", "No M-Powered nodes heard yet")
                                   : L("Sem repetidores MeshCore nos contactos", "No MeshCore repeaters in contacts"));
}

static void cfgGet(int i, FieldView& fv) {
  mapcfg::Config& c = mapcfg::get();
  const cov::Settings& s = D.eng->settings;
  fv.value[0] = 0;
  fv.type = FT_ENUM;
  auto yes = [&](bool b) { fv.type = FT_BOOL; snprintf(fv.value, sizeof(fv.value), "%s", b ? L("sim", "on") : L("n\xC3\xA3o", "off")); };
  auto lab = [&](const char* pt, const char* en) { snprintf(fv.label, sizeof(fv.label), "%s", L(pt, en)); };
  auto num = [&](long v, const char* suffix = "") { fv.type = FT_NUM; snprintf(fv.value, sizeof(fv.value), "%ld%s", v, suffix); };
  if (i == CF_H_ABOUT) { fv.type = FT_HEADER; lab("Aviso", "Notice"); return; }
  if (i >= CF_NOTE_FIRST && i <= CF_NOTE_LAST) { noteGet(i - CF_NOTE_FIRST, fv); return; }
  if (i >= CF_MAP && i <= CF_MAP_LAST) { mapCfgGet(i - CF_MAP, fv); return; }
  switch (i) {
    case CF_H_NET: fv.type = FT_HEADER; lab("Redes (um r\xC3\xA1" "dio: uma de cada vez)", "Networks (one radio: one at a time)"); break;
    case CF_MODE: lab("Rede", "Network"); snprintf(fv.value, sizeof(fv.value), "%s", modeName(s.mode)); break;
    case CF_ALT: lab("  Alternar a cada (s)", "  Alternate every (s)"); num(s.altSec); break;
    case CF_MT_INFO: fv.type = FT_INFO; lab("  M-Powered", "  M-Powered"); D.radioInfo(cov::NET_MT, fv.value, sizeof(fv.value)); break;
    case CF_MC_INFO: fv.type = FT_INFO; lab("  MeshCore", "  MeshCore"); D.radioInfo(cov::NET_MC, fv.value, sizeof(fv.value)); break;
    case CF_H_PROBE: fv.type = FT_HEADER; lab("Sondas (ida e volta)", "Probes (round trip)"); break;
    case CF_PROBES: lab("Sondas autom\xC3\xA1ticas", "Automatic probes"); yes(s.probes); break;
    case CF_T_MT: lab("  Alvo M-Powered", "  M-Powered target"); targetText(cov::NET_MT, fv.value, sizeof(fv.value)); break;
    case CF_T_MC: lab("  Alvo MeshCore", "  MeshCore target"); targetText(cov::NET_MC, fv.value, sizeof(fv.value)); break;
    case CF_EVERY_M: lab("  A cada (m, 0 = n\xC3\xA3o)", "  Every (m, 0 = off)"); num(s.plan.everyM); break;
    case CF_EVERY_S: lab("  Ou a cada (s, 0 = n\xC3\xA3o)", "  Or every (s, 0 = off)"); num(s.plan.everyS); break;
    case CF_PROBE_NOW: fv.type = FT_ACTION; lab("Sondar agora", "Probe now");
      snprintf(fv.value, sizeof(fv.value), "%s", D.eng->probing() ? L("a caminho\xE2\x80\xA6", "on its way\xE2\x80\xA6") : "P"); break;
    case CF_SND: lab("Som em cada sonda", "Sound on each probe"); yes(sound::settings().on); break;
    case CF_VOL: lab("  Volume", "  Volume"); num(sound::settings().volume, " / 10"); break;
    case CF_H_SAMPLES: fv.type = FT_HEADER; lab("Amostras", "Samples"); break;
    case CF_HEARD: lab("Registar tudo o que se ouve", "Log everything heard"); yes(s.heard); break;
    case CF_PROBES_ONLY: lab("Mapa e lista: s\xC3\xB3 sondas", "Map and list: probes only"); yes(c.probesOnly); break;
    case CF_SAVE_SD: lab("Guardar no cart\xC3\xA3o (CSV)", "Save to SD (CSV)"); yes(c.saveSd); break;
    case CF_COUNT_INFO: fv.type = FT_INFO; lab("  Em mem\xC3\xB3ria", "  In memory");
      snprintf(fv.value, sizeof(fv.value), "%u", unsigned(D.store->count())); break;
    case CF_EXPORT: fv.type = FT_ACTION; lab("Exportar KML", "Export KML");
      snprintf(fv.value, sizeof(fv.value), "%s", MD_SD_DIR "/cobertura.kml"); break;
    case CF_CLEAR: fv.type = FT_ACTION; lab("Apagar todas as amostras", "Delete all samples");
      snprintf(fv.value, sizeof(fv.value), "%s", confirmClear ? L("OK outra vez para apagar", "OK again to delete") : ""); break;
    case CF_H_SYS: fv.type = FT_HEADER; lab("Sistema", "System"); break;
    case CF_LANG: lab("Idioma", "Language"); snprintf(fv.value, sizeof(fv.value), "%s", c.lang ? "English" : "Portugu\xC3\xAAs"); break;
    case CF_THEME: lab("Tema", "Theme"); snprintf(fv.value, sizeof(fv.value), "%s", c.theme ? L("claro", "light") : L("escuro", "dark")); break;
    case CF_TZ: lab("Fuso (min)", "Timezone (min)"); num(c.tzMin); break;
    case CF_DST: lab("Hora de ver\xC3\xA3o UE", "EU summer time"); yes(c.euDst); break;
    case CF_BRIGHT: lab("Brilho (1\xE2\x80\x93" "16)", "Brightness (1\xE2\x80\x93" "16)"); num(c.brightness); break;
    case CF_SCREEN: lab("Desligar ecr\xC3\xA3 (s, 0 = nunca)", "Screen off (s, 0 = never)"); num(c.screenOffS); break;
    case CF_TOUCH: lab("Ecr\xC3\xA3 t\xC3\xA1til", "Touchscreen"); yes(D.touchEnabled && D.touchEnabled()); break;
    case CF_REBOOT: fv.type = FT_ACTION; lab("Reiniciar", "Reboot"); break;
    case CF_LAUNCHER: fv.type = FT_ACTION; lab("Voltar ao Launcher", "Back to Launcher"); break;
  }
}

template <typename T>
static void clampAdd(T& v, int delta, int lo, int hi) {
  int x = int(v) + delta;
  v = T(x < lo ? lo : x > hi ? hi : x);
}

static void handleConfig(const InputEvent& ev) {
  mapcfg::Config& c = mapcfg::get();
  cov::Settings& s = D.eng->settings;
  const bool mapRow = cfgSel >= CF_MAP && cfgSel <= CF_MAP_LAST;
  if (editing) {  // só as linhas do mapa têm texto
    if (mapRow) mapCfgHandle(cfgSel - CF_MAP, ev);
    else editing = false;
    return;
  }
  { FieldView af; cfgGet(cfgSel, af); if (adjustFilter(ev, af.type)) return; }
  FieldView fv;
  auto step = [&](int dir) {
    int k = cfgSel;
    do { k += dir; } while (k > 0 && k < CF_COUNT && (cfgGet(k, fv), fv.type == FT_HEADER));
    if (k >= 1 && k < CF_COUNT) cfgSel = k;
  };
  if (ev.kind == IN_UP) { step(-1); confirmClear = false; return; }
  if (ev.kind == IN_DOWN) { step(1); confirmClear = false; return; }
  if (mapRow) { mapCfgHandle(cfgSel - CF_MAP, ev); return; }
  const bool click = ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r');
  const int delta = ev.kind == IN_RIGHT ? 1 : ev.kind == IN_LEFT ? -1 : (click ? 1 : 0);
  if (!delta && !click) return;
  if (cfgSel >= CF_H_ABOUT) return;  // o aviso é só texto
  switch (cfgSel) {
    case CF_MODE: {
      const uint8_t m = uint8_t((s.mode + 3 + delta) % 3);
      D.eng->setMode(m, millis());
      break;
    }
    case CF_ALT: clampAdd(s.altSec, delta * 10, 20, 600); break;
    case CF_PROBES: s.probes = !s.probes; break;
    case CF_T_MT: cycleTarget(cov::NET_MT, delta); break;
    case CF_T_MC: cycleTarget(cov::NET_MC, delta); break;
    case CF_EVERY_M: clampAdd(s.plan.everyM, delta * 50, 0, 5000); break;
    case CF_EVERY_S: clampAdd(s.plan.everyS, delta * 30, 0, 1800); break;
    case CF_PROBE_NOW:
      if (!click) return;
      if (!s.target[D.eng->active()]) toast(L("Escolha um alvo para esta rede", "Pick a target for this network"));
      else { D.eng->probeNow(); toast(L("Sonda a sair\xE2\x80\xA6", "Probe going out\xE2\x80\xA6")); }
      return;
    case CF_SND:
      sound::settings().on = !sound::settings().on;
      sound::saveSettings();
      if (sound::settings().on) sound::play(sound::TONE_OK);
      return;
    case CF_VOL:
      if (click) return;
      clampAdd(sound::settings().volume, delta, 1, 10);
      sound::saveSettings();
      sound::play(sound::TONE_OK);
      return;
    case CF_HEARD: s.heard = !s.heard; break;
    case CF_PROBES_ONLY: c.probesOnly = !c.probesOnly; break;
    case CF_SAVE_SD: c.saveSd = !c.saveSd; break;
    case CF_EXPORT: {
      if (!click) return;
      char msg[64];
      D.exportKml(msg, sizeof(msg));
      toast(msg);
      return;
    }
    case CF_CLEAR:
      if (!click) return;
      if (!confirmClear) { confirmClear = true; return; }
      confirmClear = false;
      D.clearSamples();
      toast(L("Amostras apagadas", "Samples deleted"));
      return;
    case CF_LANG: c.lang = !c.lang; break;
    case CF_THEME: c.theme = c.theme ? 0 : 1; break;
    case CF_TZ: clampAdd(c.tzMin, delta * 30, -720, 840); break;
    case CF_DST: c.euDst = !c.euDst; break;
    case CF_BRIGHT: clampAdd(c.brightness, delta, 1, 16); backlightSet(c.brightness); break;
    case CF_SCREEN: clampAdd(c.screenOffS, delta * 30, 0, 3600); break;
    case CF_TOUCH:
      if (D.setTouch) D.setTouch(!(D.touchEnabled && D.touchEnabled()));
      return;
    case CF_REBOOT:
      if (!click) return;
      D.reboot();
      return;
    case CF_LAUNCHER:
      if (!click) return;
      if (!D.rebootToLauncher()) toast(L("Launcher n\xC3\xA3o encontrado", "Launcher not found"));
      return;
    default: return;
  }
  D.saveCfg();  // tudo fica guardado logo
}

static void drawConfig() {
  drawFieldList(CF_COUNT, cfgSel, cfgTop, cfgGet, BOTTOM);
  drawHint(editing ? L("Enter|confirmar;Del|apagar;Esc|cancelar", "Enter|confirm;Del|delete;Esc|cancel")
           : adjusting ? L("\xE2\x86\x90\xE2\x86\x92|mudar;OK|confirmar", "\xE2\x86\x90\xE2\x86\x92|change;OK|done")
                     : L("OK|mudar/executar;fica guardado logo", "OK|change/run;saved at once"));
}

// ── ciclo ───────────────────────────────────────────────────────────────────
static bool arrowsChangeValues() {
  if (tab == T_SPECTRUM) return true;
  if (tab != T_CONFIG) return false;
  return adjusting || touchAdjust;  // só depois de OK (modo de ajuste)
}

static void setTab(int t) {
  tab = Tab(t);
  adjusting = false;
  dirty = true;
}
static void goBack() { adjusting = false; editing = false; dirty = true; }

void handle(const InputEvent& ev) {
  if (ev.kind == IN_NONE) return;
  noteUiInput();
  langEn = mapcfg::get().lang;
  // Trava: carregar no trackball ~1 s apaga o ecrã e a luz do teclado. Com o
  // ecrã apagado (pela trava ou pelo repouso) só o clique do trackball o acorda.
  if (ev.kind == IN_LOCK) {
    if (screenOn && !locked) lockNow();
    return;
  }
  if (!screenOn || locked) {
    if (ev.kind != IN_CLICK) return;
    locked = false;
    screenOn = true;
    backlightSet(mapcfg::get().brightness);
    dirty = true;
    return;
  }
  dirty = true;
  tabGrid = false;
  if (tab == T_CONFIG && editing) { handleConfig(ev); return; }  // a escrever: as letras são texto
  if (helpOpen) { helpOpen = false; return; }  // a ajuda de teclas fecha com qualquer tecla
  if (ev.kind == IN_KEY && ev.key == '?') { helpOpen = true; return; }
  if (scrollWake(ev)) return;  // lista rolada com o dedo: primeiro volta a escolha
  if ((ev.kind == IN_LEFT || ev.kind == IN_RIGHT) && !arrowsChangeValues()) {
    const int nt = tab + (ev.kind == IN_RIGHT ? 1 : -1);  // sem dar a volta: pára no primeiro e no último
    if (nt >= 0 && nt < T_COUNT) tab = Tab(nt);
    return;
  }
  if (ev.kind == IN_KEY && ev.key >= '1' && ev.key <= '5') { tab = Tab(ev.key - '1'); adjusting = false; return; }
  if (ev.kind == IN_KEY && (ev.key == 'r' || ev.key == 'R')) { cycleMode(); return; }
  if (ev.kind == IN_KEY && (ev.key == 'p' || ev.key == 'P')) {
    if (!D.eng->settings.target[D.eng->active()]) toast(L("Sem alvo nesta rede (Configura\xC3\xA7\xC3\xA3o)", "No target on this network (Settings)"));
    else { D.eng->probeNow(); toast(L("Sonda a sair\xE2\x80\xA6", "Probe going out\xE2\x80\xA6")); }
    return;
  }
  switch (tab) {
    case T_MAP: handleMap(ev); break;
    case T_LIVE: handleLive(ev); break;
    case T_LIST: handleList(ev); break;
    case T_SPECTRUM: handleSpectrum(ev); break;
    case T_CONFIG: handleConfig(ev); break;
    default: break;
  }
}

static const TouchHooks touchHooks = {
    handle,
    setTab,
    goBack,
    [] { return tab == T_MAP; },
    [](int) {},
    [](int dx, int dy) { mapPanBy(dx, dy, mapZoom, mapKmPerPx); dirty = true; },
    nullptr,
};

void touch(uint8_t n, const int16_t* xs, const int16_t* ys) {
  langEn = mapcfg::get().lang;
  if (!screenOn || locked) {  // travado: o ecrã tátil não faz nada (só o clique do trackball)
    gestures = GestureDetector();
    return;
  }
  if (touchFeed(touchHooks, millis(), n, xs, ys)) dirty = true;
}

static uint32_t lastStoreVersion = 0;

bool animating() { return uiAnim; }

void loop() {
  const uint32_t now = millis();
  const mapcfg::Config& c = mapcfg::get();
  langEn = c.lang;
  if (useTheme(c.theme)) dirty = true;
  if (screenOn && !locked && c.screenOffS && now - input::lastActivityMs() > c.screenOffS * 1000UL) {
    lockNow();  // o repouso também trava
  }
  if (touchTick(touchHooks, now)) dirty = true;
  if (tab != T_SPECTRUM) specStop(specDeps());  // fora do separador, o rádio volta às redes
  if (spectrumTick(specDeps(), now)) dirty = true;  // a cascata anda sozinha
  if (D.store->version() != lastStoreVersion) { lastStoreVersion = D.store->version(); dirty = true; }
  if (toastText[0] && now > toastUntil) { toastText[0] = 0; dirty = true; }
  if (locked && screenOn && now - lockedWakeMs > 8000) {  // espreitar travado: 8 s e apaga
    screenOn = false;
    backlightSet(0);
  }
  if (!screenOn) return;
  if (!frameDue(now, lastDraw, dirty, 150)) return;
  dirty = false;
  lastDraw = now;
  cv.fillScreen(C_BG);
  hitReset();
  touchUi = D.touchEnabled && D.touchEnabled();
  switch (tab) {
    case T_MAP: drawMap(); break;
    case T_LIVE: drawLive(); break;
    case T_LIST: drawList(); break;
    case T_SPECTRUM: drawSpectrum(); break;
    case T_CONFIG: drawConfig(); break;
    default: break;
  }
  drawTopBar();
  if (tabGrid) drawTabGrid(T_COUNT, tab, tabName);
  drawToast();
  present();
}

void splash(const char* line) {
  langEn = mapcfg::get().lang;
  ui::splash(BOOT_MAPPER, FIELDDECK_VERSION, line);
}

void splashWait(uint32_t ms) { bootWait(ms); }
void splashDone() { bootDone(); }
void splashRedraw() { bootRedraw(); }

void begin(const MapDeps& deps) {
  D = deps;
  langEn = mapcfg::get().lang;
  useTheme(mapcfg::get().theme);
  initDisplay(mapcfg::get().brightness);
}

}  // namespace ui
