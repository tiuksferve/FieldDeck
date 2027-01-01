// ui_ham.cpp — os ecrãs do FieldDeck Rádio no T-Deck.
//
// Separadores (← → ou 1–8 fora dos campos de texto): Posição · Satélites ·
// Sol e Lua · Registo · Repetidores · DX · Ferramentas · Configuração.
// Del volta atrás nos pormenores; U actualiza pela Internet onde faz sentido.
#include "ham/ui_ham.h"

#include "ham/astro.h"
#include "ham/bands.h"
#include "ham/calc.h"
#include "ham/ham_config.h"
#include "ham/locator.h"
#include "ham/morse.h"
#include "hw/sound.h"
#include "ui/kit.h"

namespace ui {

static HamDeps D;

enum Tab : uint8_t { T_POS, T_SAT, T_SUN, T_LOG, T_RPT, T_DX, T_TOOLS, T_CONFIG, T_COUNT };
static const char* tabName(int t) {
  static const char* pt[] = {"Posi\xC3\xA7\xC3\xA3o", "Sat\xC3\xA9lites", "Sol e Lua", "Registo", "Repetidores",
                             "DX cluster", "Ferramentas", "Configura\xC3\xA7\xC3\xA3o"};
  static const char* en[] = {"Position", "Satellites", "Sun & Moon", "Log", "Repeaters", "DX cluster", "Tools", "Settings"};
  return (langEn ? en : pt)[t];
}

static Tab tab = T_POS;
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

void toast(const char* text) {
  toastSet(text, 2800);
  dirty = true;
}

// ── utilidades ──────────────────────────────────────────────────────────────
static bool myPos(double& lat, double& lon, double& alt, bool& gps) {
  return D.position && D.position(lat, lon, alt, gps);
}

static void fmtUtc(uint32_t e, char* out, size_t cap, const char* fmt) {
  if (!e) { snprintf(out, cap, "--:--"); return; }
  time_t t = time_t(e);
  struct tm tmv;
  gmtime_r(&t, &tmv);
  strftime(out, cap, fmt, &tmv);
}
static void fmtLocal(uint32_t e, char* out, size_t cap, const char* fmt = "%H:%M") {
  fmtUtc(e ? e + platform::tzOffsetMin() * 60 : 0, out, cap, fmt);
}
static void fmtCountdown(int32_t s, char* out, size_t cap) {
  if (s < 0) s = -s;
  if (s >= 3600) snprintf(out, cap, "%dh%02d", int(s / 3600), int(s / 60 % 60));
  else snprintf(out, cap, "%d:%02d", int(s / 60), int(s % 60));
}
static const char* compass8(double brg) {
  static const char* pt[] = {"N", "NE", "E", "SE", "S", "SO", "O", "NO"};
  static const char* en[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  return (langEn ? en : pt)[int((brg + 22.5) / 45) % 8];
}
static void fmtMHz(double mhz, char* out, size_t cap, int dec = 3) { snprintf(out, cap, "%.*f", dec, mhz); }

// Cartão com título.
static void card(int x, int y, int w, int h, const char* title) {
  cv.fillRoundRect(x, y, w, h, 7, C_PANEL);
  if (title) txt(x + 8, y + 5, title, C_DIM, F_SMALLB);
}

static void busyCard(const char* text) {
  const int w = txtW(text, F_BOLD) + 40, h = 40, x = (W - w) / 2, y = (H - h) / 2;
  cv.fillRoundRect(x, y, w, h, 10, C_PANEL2);
  cv.drawRoundRect(x, y, w, h, 10, C_GOLD);
  txt(W / 2, y + h / 2, text, C_TEXT, F_BOLD, textdatum_t::middle_center);
}

void busy(const char* text) {
  busyCard(text);
  present();
}

// Acção pela Internet: mensagem de espera, faz, mostra o resultado.
static void netAction(Update what, const char* waiting) {
  if (!D.update) return;
  busy(waiting);
  char msg[64];
  D.update(what, msg, sizeof(msg));
  toast(msg);
}

// ── Posição ─────────────────────────────────────────────────────────────────
static char target[11] = "";
static bool targetEdit = false;

static void drawPos() {
  double lat, lon, alt;
  bool gps;
  const bool have = myPos(lat, lon, alt, gps);
  char buf[64], loc6[12], loc10[12];
  const uint32_t now = platform::epoch();
  // relógios
  card(W - 112, TOP + 4, 106, 66, nullptr);
  fmtUtc(now, buf, sizeof(buf), "%H:%M:%S");
  txt(W - 59, TOP + 20, buf, C_TEXT, F_TITLE, textdatum_t::middle_center);
  txt(W - 59, TOP + 34, "UTC", C_GOLD, F_SMALLB, textdatum_t::middle_center);
  fmtLocal(now, buf, sizeof(buf), "%H:%M");
  char d[24];
  fmtLocal(now, d, sizeof(d), "%d/%m/%Y");
  char l2[40];
  snprintf(l2, sizeof(l2), "%s %s", L("local", "local"), buf);
  txt(W - 59, TOP + 49, l2, C_DIM, F_SMALL, textdatum_t::middle_center);
  txt(W - 59, TOP + 61, now ? d : L("sem hora", "no time"), C_FAINT, F_SMALL, textdatum_t::middle_center);
  // locator
  card(6, TOP + 4, W - 124, 66, nullptr);
  if (have && loc::toLocator(lat, lon, 6, loc6, sizeof(loc6))) {
    txt(16, TOP + 8, loc6, C_ACCENT, F_BIG);
    loc::toLocator(lat, lon, 10, loc10, sizeof(loc10));
    txt(18, TOP + 48, loc10, C_DIM, F_BOLD);
    const GpsState& g = gps::state();
    if (gps) snprintf(buf, sizeof(buf), "GPS \xC2\xB7 %u sat", g.sats);
    else snprintf(buf, sizeof(buf), "%s", L("locator manual", "manual locator"));
    txt(W - 126, TOP + 56, buf, gps ? C_ACCENT : C_GOLD, F_SMALL, textdatum_t::middle_right);
  } else {
    txt(16, TOP + 22, L("Sem posi\xC3\xA7\xC3\xA3o", "No position"), C_RED, F_TITLE, textdatum_t::middle_left);
    txt(16, TOP + 46, L("\xC3\x80 espera do GPS ou defina o", "Waiting for GPS, or set the"), C_DIM, F_SMALL,
        textdatum_t::middle_left);
    txt(16, TOP + 58, L("locator em Configura\xC3\xA7\xC3\xA3o.", "locator in Settings."), C_DIM, F_SMALL,
        textdatum_t::middle_left);
  }
  // coordenadas
  card(6, TOP + 76, 150, 64, L("Coordenadas", "Coordinates"));
  if (have) {
    auto dms = [](double v, bool latp, char* out, size_t cap) {
      const char h = latp ? (v >= 0 ? 'N' : 'S') : (v >= 0 ? 'E' : (langEn ? 'W' : 'O'));
      v = fabs(v);
      const int dd = int(v);
      const double mm = (v - dd) * 60;
      snprintf(out, cap, "%d\xC2\xB0%06.3f' %c", dd, mm, h);
    };
    char a[24], b[24];
    snprintf(buf, sizeof(buf), "%.5f  %.5f", lat, lon);
    txt(14, TOP + 98, buf, C_TEXT, F_BODY, textdatum_t::middle_left);
    dms(lat, true, a, sizeof(a));
    dms(lon, false, b, sizeof(b));
    snprintf(buf, sizeof(buf), "%s  %s", a, b);
    char f[48];
    fit(buf, 138, f, sizeof(f), F_SMALL);
    txt(14, TOP + 114, f, C_DIM, F_SMALL, textdatum_t::middle_left);
    snprintf(buf, sizeof(buf), "%s %.0f m", L("Altitude", "Altitude"), alt);
    txt(14, TOP + 128, buf, C_DIM, F_SMALL, textdatum_t::middle_left);
  }
  // destino
  const int tx = 162, tw = W - tx - 6;
  card(tx, TOP + 76, tw, BOTTOM - TOP - 80, L("Destino (locator)", "Target (locator)"));
  hitAdd(tx, TOP + 76, tw, 24, HK_KEY, 'l');
  const int bx = tx + 8, by = TOP + 92;
  cv.fillRoundRect(bx, by, tw - 16, 20, 5, targetEdit ? C_BLUE_D : C_PANEL2);
  cv.drawRoundRect(bx, by, tw - 16, 20, 5, targetEdit ? C_BLUE : C_LINE);
  txt(bx + 6, by + 10, target[0] ? target : (targetEdit ? "" : L("L para escrever", "L to type")),
      target[0] ? C_TEXT : C_FAINT, F_BOLD, textdatum_t::middle_left);
  if (targetEdit) cv.fillRect(bx + 8 + txtW(target, F_BOLD), by + 4, 2, 12, C_ACCENT);
  double tlat, tlon;
  if (have && loc::fromLocator(target, tlat, tlon) && strlen(target) >= 4) {
    const double km = haversineKm(lat, lon, tlat, tlon), brg = bearingDeg(lat, lon, tlat, tlon);
    char dist[24];
    fmtDist(km, dist, sizeof(dist));
    txt(bx, by + 34, dist, C_TEXT, F_TITLE, textdatum_t::middle_left);
    snprintf(buf, sizeof(buf), "%.0f\xC2\xB0 %s", brg, compass8(brg));
    txt(bx, by + 54, buf, C_ACCENT, F_BOLD, textdatum_t::middle_left);
    const double lp = fmod(brg + 180, 360);
    snprintf(buf, sizeof(buf), "%s %.0f\xC2\xB0 \xC2\xB7 %.0f km", L("percurso longo", "long path"), lp, 40030 - km);
    txt(bx, by + 76, buf, C_FAINT, F_SMALL, textdatum_t::middle_left);
    // rosa pequena
    const int cx = tx + tw - 28, cy = by + 44, R = 20;
    cv.drawCircle(cx, cy, R, C_LINE);
    txt(cx, cy - R + 6, "N", C_RED, F_SMALLB, textdatum_t::middle_center);
    const float a = float(brg * M_PI / 180);
    cv.drawLine(cx, cy, cx + int(sinf(a) * (R - 3)), cy - int(cosf(a) * (R - 3)), C_ACCENT);
    cv.fillCircle(cx + int(sinf(a) * (R - 3)), cy - int(cosf(a) * (R - 3)), 3, C_ACCENT);
    cv.fillCircle(cx, cy, 2, C_TEXT);
  } else if (target[0] && !loc::valid(target)) {
    txt(bx, by + 34, L("locator inv\xC3\xA1lido", "invalid locator"), C_RED, F_SMALL, textdatum_t::middle_left);
  }
  drawHint(targetEdit ? L("Enter|confirmar;Del|apagar", "Enter|confirm;Del|delete")
                      : L("L|destino;\xE2\x86\x90\xE2\x86\x92|separadores", "L|target;\xE2\x86\x90\xE2\x86\x92|tabs"));
}

static void handlePos(const InputEvent& ev) {
  if (targetEdit) {
    if (ev.kind == IN_KEY && ev.key == '\r') targetEdit = false;
    else if (ev.kind == IN_KEY && ev.key == 0x08) backspaceUtf8(target);
    else if (ev.kind == IN_KEY && isalnum((unsigned char)ev.key)) {
      const size_t n = strlen(target);
      if (n < 10) {
        char c = ev.key;
        c = (n < 2) ? char(toupper((unsigned char)c)) : (n >= 4 && n < 6) || n >= 8 ? char(tolower((unsigned char)c)) : c;
        target[n] = c;
        target[n + 1] = 0;
      }
    }
    return;
  }
  if ((ev.kind == IN_KEY && (ev.key == 'l' || ev.key == 'L' || ev.key == '\r')) || ev.kind == IN_CLICK) targetEdit = true;
}

// ── Satélites ───────────────────────────────────────────────────────────────
static int satSel = 0, satTop = 0;
static bool satDetail = false;
static int detSat = -1;             // índice no Db
static sat::Pass detPass;           // passagem escolhida (aos = 0: geoestacionário)
static int detTp = 0;
static double tuneOff[sat::Db::MAX_TP];  // posição na banda linear (MHz acima de dnLo)
static uint32_t alarmed[8];
static int nAlarmed = 0;

struct SatRow {
  int sat;
  sat::Pass p;
  bool geo;
};
static int satRows(SatRow* out, int cap, uint32_t now) {
  int n = 0;
  int g[4];
  const int ng = D.sats->geos(g, 4);
  for (int i = 0; i < ng && n < cap; i++) out[n++] = SatRow{g[i], sat::Pass(), true};
  static sat::Db::Item (&items)[40] = psram::cold<sat::Db::Item[40]>();
  const int k = D.sats->upcoming(now, items, 40);
  for (int i = 0; i < k && n < cap; i++) out[n++] = SatRow{items[i].sat, items[i].p, false};
  return n;
}

static bool satLook(int i, uint32_t t, sat::Look& l) {
  sat::Entry& e = D.sats->at(i);
  return sat::look(e.orbit, D.sats->site(), t, l);
}

static void drawSatList() {
  const uint32_t now = platform::epoch();
  char buf[80];
  sat::Db& db = *D.sats;
  if (!db.count()) {
    card(10, TOP + 30, W - 20, 70, nullptr);
    txt(W / 2, TOP + 48, L("Sem TLE no cart\xC3\xA3o", "No TLE on the SD card"), C_TEXT, F_BOLD, textdatum_t::middle_center);
    txt(W / 2, TOP + 66, L("U descarrega da Celestrak (Wi-Fi)", "U downloads from Celestrak (Wi-Fi)"), C_DIM, F_SMALL,
        textdatum_t::middle_center);
    txt(W / 2, TOP + 80, MD_SD_DIR "/amateur.tle", C_FAINT, F_SMALL, textdatum_t::middle_center);
    drawHint(L("U|descarregar TLE", "U|download TLE"));
    return;
  }
  if (!now) {
    txt(W / 2, TOP + 60, L("\xC3\x80 espera da hora (GPS ou Wi-Fi)", "Waiting for the time (GPS or Wi-Fi)"), C_GOLD, F_BOLD,
        textdatum_t::middle_center);
    drawHint(L("U|descarregar TLE", "U|download TLE"));
    return;
  }
  const double age = db.newestTleAgeDays(now);
  snprintf(buf, sizeof(buf), "%s \xC2\xB7 %s %d\xC2\xB0 \xC2\xB7 TLE %s %.0f d", db.all() ? L("todos", "all") : L("da tabela", "listed"),
           L("m\xC3\xADn", "min"), hamcfg::get().minEl, L("h\xC3\xA1", "age"), age < 0 ? 0 : age);
  txt(8, TOP + 9, buf, age > 14 ? C_ORANGE : C_DIM, F_SMALL, textdatum_t::middle_left);
  if (db.busy()) txt(W - 8, TOP + 9, L("a calcular\xE2\x80\xA6", "computing\xE2\x80\xA6"), C_GOLD, F_SMALL, textdatum_t::middle_right);
  static SatRow (&rows)[44] = psram::cold<SatRow[44]>();
  const int n = satRows(rows, 44, now);
  const int RH = 20, y0 = TOP + 18, visible = (BOTTOM - y0) / RH;
  if (satSel >= n) satSel = n ? n - 1 : 0;
  const ScrollRows sr = scrollBegin(satSel, satTop, n, 1, RH, y0, BOTTOM);
  for (int idx = sr.first; idx < sr.last; idx++) {
    const SatRow& row = rows[idx];
    const sat::Entry& e = db.at(row.sat);
    const int y = sr.y(idx);
    const bool sel = sr.selected(idx);
    hitAdd(0, y, W, RH, HK_ROW, idx, &satSel);
    if (sel) selRow(3, y, W - 8, RH, 5);
    const bool live = row.geo || (now >= row.p.aos && now <= row.p.los);
    if (row.geo) {
      badge(9, y + 3, L("SEMPRE", "ALWAYS"), C_BLUE, 54, 14);
    } else if (live) {
      badge(9, y + 3, L("AGORA", "NOW"), C_GOLD, 54, 14);
    } else {
      fmtLocal(row.p.aos, buf, sizeof(buf));
      const bool today = (row.p.aos + platform::tzOffsetMin() * 60) / 86400 == (now + platform::tzOffsetMin() * 60) / 86400;
      txt(12, y + RH / 2, buf, today ? C_TEXT : C_DIM, F_BOLD, textdatum_t::middle_left);
    }
    txt(68, y + RH / 2, e.shortName, e.fav ? C_TEXT : C_DIM, F_BOLD, textdatum_t::middle_left);
    if (row.geo) {
      sat::Look l;
      if (satLook(row.sat, now, l)) {
        snprintf(buf, sizeof(buf), "az %.0f\xC2\xB0 el %.0f\xC2\xB0", l.az, l.el);
        txt(W - 13, y + RH / 2, buf, l.el > 0 ? C_ACCENT : C_RED, F_BODY, textdatum_t::middle_right);
      }
      continue;
    }
    snprintf(buf, sizeof(buf), "%.0f\xC2\xB0", row.p.maxEl);
    const uint16_t ec = row.p.maxEl >= 45 ? C_ACCENT : row.p.maxEl >= 20 ? C_GOLD : C_DIM;
    txt(158, y + RH / 2, buf, ec, F_BOLD, textdatum_t::middle_right);
    if (live) {
      sat::Look l;
      if (satLook(row.sat, now, l)) {
        char cd[12];
        fmtCountdown(int32_t(row.p.los - now), cd, sizeof(cd));
        snprintf(buf, sizeof(buf), "el %.0f\xC2\xB0 \xC2\xB7 LOS %s", l.el, cd);
        txt(W - 13, y + RH / 2, buf, C_GOLD, F_SMALL, textdatum_t::middle_right);
      }
    } else {
      snprintf(buf, sizeof(buf), "%u min \xC2\xB7 %s\xE2\x86\x92%s", unsigned((row.p.los - row.p.aos + 30) / 60),
               compass8(row.p.azAos), compass8(row.p.azLos));
      txt(W - 13, y + RH / 2, buf, C_DIM, F_SMALL, textdatum_t::middle_right);
    }
  }
  if (!n) txt(W / 2, TOP + 70, db.busy() ? L("A calcular passagens\xE2\x80\xA6", "Computing passes\xE2\x80\xA6")
                                         : L("Sem passagens nas pr\xC3\xB3ximas 24 h", "No passes in the next 24 h"),
              C_DIM, F_BODY, textdatum_t::middle_center);
  scrollEnd(sr);
  drawHint(L("OK|pormenor;T|todos/tabela;U|TLE", "OK|detail;T|all/listed;U|TLE"));
}

static void polarXY(double az, double el, int cx, int cy, int R, int& x, int& y) {
  const double r = R * (90 - (el < 0 ? 0 : el)) / 90;
  x = cx + int(lround(r * sin(az * M_PI / 180)));
  y = cy - int(lround(r * cos(az * M_PI / 180)));
}

static void drawSatDetail() {
  const uint32_t now = platform::epoch();
  sat::Db& db = *D.sats;
  if (detSat < 0 || detSat >= db.count()) { satDetail = false; return; }
  sat::Entry& e = db.at(detSat);
  char buf[80], f[24];
  // gráfico polar
  const int cx = 72, cy = TOP + 82, R = 64;
  cv.fillCircle(cx, cy, R, C_PANEL);
  cv.drawCircle(cx, cy, R, C_LINE);
  cv.drawCircle(cx, cy, R * 2 / 3, C_LINE);
  cv.drawCircle(cx, cy, R / 3, C_LINE);
  cv.drawFastHLine(cx - R, cy, 2 * R, C_LINE);
  cv.drawFastVLine(cx, cy - R, 2 * R, C_LINE);
  txt(cx, cy - R + 7, "N", C_RED, F_SMALLB, textdatum_t::middle_center);
  txt(cx + R - 6, cy, "E", C_FAINT, F_SMALL, textdatum_t::middle_center);
  txt(cx, cy + R - 6, "S", C_FAINT, F_SMALL, textdatum_t::middle_center);
  txt(cx - R + 6, cy, langEn ? "W" : "O", C_FAINT, F_SMALL, textdatum_t::middle_center);
  if (detPass.aos) {
    int px = 0, py = 0;
    for (int i = 0; i <= 40; i++) {
      const uint32_t t = detPass.aos + uint32_t(uint64_t(detPass.los - detPass.aos) * i / 40);
      sat::Look l;
      if (!satLook(detSat, t, l)) continue;
      int x, y;
      polarXY(l.az, l.el, cx, cy, R, x, y);
      if (i) {
        cv.drawLine(px, py, x, y, C_ACCENT);
        cv.drawLine(px + 1, py, x + 1, y, C_ACCENT);
      }
      if (i == 0) cv.fillCircle(x, y, 3, C_ACCENT);
      px = x;
      py = y;
    }
  }
  sat::Look now_;
  const bool haveNow = now && satLook(detSat, now, now_);
  if (haveNow && now_.el > 0) {
    int x, y;
    polarXY(now_.az, now_.el, cx, cy, R, x, y);
    cv.fillCircle(x, y, 5, C_GOLD);
    cv.drawCircle(x, y, 6, C_BG);
  }
  // à direita
  const int rx = 146, rw = W - rx - 6;
  txt(rx, TOP + 10, e.shortName, C_TEXT, F_TITLE, textdatum_t::middle_left);
  if (detPass.aos) {
    snprintf(buf, sizeof(buf), "%s %.0f\xC2\xB0", L("m\xC3\xA1x", "max"), detPass.maxEl);
    txt(W - 8, TOP + 10, buf, C_ACCENT, F_BOLD, textdatum_t::middle_right);
    char a[8], b[8], c[8];
    fmtLocal(detPass.aos, a, sizeof(a));
    fmtLocal(detPass.tca, b, sizeof(b));
    fmtLocal(detPass.los, c, sizeof(c));
    snprintf(buf, sizeof(buf), "%s %s  %s  %s %s", a, compass8(detPass.azAos), b, c, compass8(detPass.azLos));
    txt(rx, TOP + 27, buf, C_DIM, F_SMALL, textdatum_t::middle_left);
    char cd[12];
    if (now < detPass.aos) {
      fmtCountdown(int32_t(detPass.aos - now), cd, sizeof(cd));
      snprintf(buf, sizeof(buf), "AOS %s %s", L("em", "in"), cd);
    } else if (now <= detPass.los) {
      fmtCountdown(int32_t(detPass.los - now), cd, sizeof(cd));
      snprintf(buf, sizeof(buf), "LOS %s %s", L("em", "in"), cd);
    } else {
      snprintf(buf, sizeof(buf), "%s", L("terminou", "over"));
    }
    txt(rx, TOP + 42, buf, now >= detPass.aos && now <= detPass.los ? C_GOLD : C_TEXT, F_BOLD, textdatum_t::middle_left);
  } else {
    txt(rx, TOP + 27, L("geoestacion\xC3\xA1rio", "geostationary"), C_BLUE, F_SMALL, textdatum_t::middle_left);
  }
  if (haveNow) {
    snprintf(buf, sizeof(buf), "az %.1f\xC2\xB0  el %.1f\xC2\xB0", now_.az, now_.el);
    txt(rx, TOP + 58, buf, now_.el > 0 ? C_TEXT : C_DIM, F_BODY, textdatum_t::middle_left);
    snprintf(buf, sizeof(buf), "%.0f km \xC2\xB7 %+.2f km/s \xC2\xB7 %.0f km alt", now_.rangeKm, now_.rateKmS, now_.altKm);
    char fb[64];
    fit(buf, rw, fb, sizeof(fb), F_SMALL);
    txt(rx, TOP + 73, fb, C_FAINT, F_SMALL, textdatum_t::middle_left);
  }
  // frequências com Doppler
  const int ty = TOP + 86;
  cv.fillRoundRect(rx - 4, ty, rw + 4, BOTTOM - ty - 4, 7, C_PANEL);
  if (!e.nTp) {
    txt(rx + 4, ty + 14, L("Sem frequ\xC3\xAAncias na tabela", "No frequencies listed"), C_DIM, F_SMALL,
        textdatum_t::middle_left);
    txt(rx + 4, ty + 28, "satelites.csv", C_FAINT, F_SMALL, textdatum_t::middle_left);
  } else {
    if (detTp >= e.nTp) detTp = 0;
    const int ti = e.tp[detTp];
    const sat::Transponder& tr = db.tp(ti);
    snprintf(buf, sizeof(buf), "%s", tr.label);
    txt(rx + 4, ty + 11, buf, C_GOLD, F_BOLD, textdatum_t::middle_left);
    if (e.nTp > 1) {
      snprintf(buf, sizeof(buf), "%d/%d \xE2\x86\x94", detTp + 1, e.nTp);
      txt(W - 12, ty + 11, buf, C_FAINT, F_SMALL, textdatum_t::middle_right);
    }
    const bool lin = tr.kind == sat::K_LINEAR && tr.dnHi > tr.dnLo;
    double dn = lin ? tr.dnLo + tuneOff[ti] : tr.dnLo;
    double up = lin ? sat::linearUplink(tr, dn) : tr.upLo;
    const double rate = haveNow ? now_.rateKmS : 0;
    fmtMHz(sat::rxHz(dn, rate), f, sizeof(f), 4);
    snprintf(buf, sizeof(buf), "\xE2\x86\x93 %s", f);
    txt(rx + 4, ty + 30, buf, C_ACCENT, F_TITLE, textdatum_t::middle_left);
    if (up > 0) {
      fmtMHz(sat::txHz(up, rate), f, sizeof(f), 4);
      snprintf(buf, sizeof(buf), "\xE2\x86\x91 %s", f);
      txt(rx + 4, ty + 50, buf, C_BLUE, F_TITLE, textdatum_t::middle_left);
    }
    buf[0] = 0;
    if (tr.toneDHz) snprintf(buf, sizeof(buf), "PL %.1f \xC2\xB7 ", tr.toneDHz / 10.0);
    size_t l = strlen(buf);
    snprintf(buf + l, sizeof(buf) - l, "Doppler %+.1f kHz", (sat::rxHz(dn, rate) - dn) * 1000);
    txt(rx + 4, ty + 68, buf, C_DIM, F_SMALL, textdatum_t::middle_left);
    if (lin) {
      snprintf(buf, sizeof(buf), "%s %.3f\xE2\x80\x93%.3f %s", L("banda", "band"), tr.dnLo, tr.dnHi,
               tr.inverting ? L("inv.", "inv.") : "");
      txt(rx + 4, ty + 82, buf, C_FAINT, F_SMALL, textdatum_t::middle_left);
      // posição na banda
      const int bx = rx + 4, bw = rw - 12, by = ty + 94;
      cv.drawRoundRect(bx, by, bw, 6, 3, C_LINE);
      const int px = bx + int(bw * tuneOff[ti] / (tr.dnHi - tr.dnLo));
      cv.fillRect(px - 1, by - 2, 3, 10, C_GOLD);
    } else if (tr.note[0]) {
      txt(rx + 4, ty + 82, tr.note, C_FAINT, F_SMALL, textdatum_t::middle_left);
    }
  }
  drawHint(L("\xE2\x86\x90\xE2\x86\x92|modo;\xE2\x86\x91\xE2\x86\x93|sintonia;R|registar;Del|voltar",
             "\xE2\x86\x90\xE2\x86\x92|mode;\xE2\x86\x91\xE2\x86\x93|tune;R|log;Del|back"));
}

static void prefillLog(double txMHz, double rxMHz, const char* call, const char* mode, const char* satName,
                       const char* note);

static void handleSat(const InputEvent& ev) {
  sat::Db& db = *D.sats;
  const uint32_t now = platform::epoch();
  if (satDetail) {
    if (ev.kind == IN_KEY && ev.key == 0x08) { satDetail = false; return; }
    sat::Entry& e = db.at(detSat);
    if (ev.kind == IN_LEFT || ev.kind == IN_RIGHT) {
      if (e.nTp) detTp = (detTp + (ev.kind == IN_RIGHT ? 1 : e.nTp - 1)) % e.nTp;
      return;
    }
    if ((ev.kind == IN_UP || ev.kind == IN_DOWN) && e.nTp) {
      const int ti = e.tp[detTp];
      const sat::Transponder& tr = db.tp(ti);
      if (tr.kind == sat::K_LINEAR && tr.dnHi > tr.dnLo) {
        double& o = tuneOff[ti];
        o += ev.kind == IN_UP ? 0.001 : -0.001;
        if (o < 0) o = 0;
        if (o > tr.dnHi - tr.dnLo) o = tr.dnHi - tr.dnLo;
      }
      return;
    }
    if (ev.kind == IN_KEY && (ev.key == 'r' || ev.key == 'R') && e.nTp) {
      const int ti = e.tp[detTp];
      const sat::Transponder& tr = db.tp(ti);
      const bool lin = tr.kind == sat::K_LINEAR && tr.dnHi > tr.dnLo;
      const double dn = lin ? tr.dnLo + tuneOff[ti] : tr.dnLo;
      const double up = lin ? sat::linearUplink(tr, dn) : tr.upLo;
      prefillLog(up > 0 ? up : dn, dn, "", lin ? "SSB" : tr.kind == sat::K_DIGI ? "PKT" : "FM", e.shortName, "");
    }
    return;
  }
  static SatRow (&rows)[44] = psram::cold<SatRow[44]>();
  const int n = now ? satRows(rows, 44, now) : 0;
  if (ev.kind == IN_UP) { if (satSel > 0) satSel--; return; }
  if (ev.kind == IN_DOWN) { if (satSel + 1 < n) satSel++; return; }
  if (ev.kind == IN_KEY && (ev.key == 'u' || ev.key == 'U')) {
    netAction(UPD_TLE, L("A descarregar TLE\xE2\x80\xA6", "Downloading TLE\xE2\x80\xA6"));
    return;
  }
  if (ev.kind == IN_KEY && (ev.key == 't' || ev.key == 'T')) {
    hamcfg::get().allSats = !hamcfg::get().allSats;
    db.setAll(hamcfg::get().allSats);
    D.saveCfg();
    toast(hamcfg::get().allSats ? L("Todos os sat\xC3\xA9lites do TLE", "All satellites in the TLE")
                                : L("S\xC3\xB3 os da tabela de frequ\xC3\xAAncias", "Only listed satellites"));
    return;
  }
  if ((ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) && satSel < n) {
    detSat = rows[satSel].sat;
    detPass = rows[satSel].geo ? sat::Pass() : rows[satSel].p;
    detTp = 0;
    satDetail = true;
  }
}

// Avisos: antes do AOS dos satélites mostrados.
static void satAlarms(uint32_t now) {
  const uint8_t m = hamcfg::get().alarmMin;
  if (!m || !now || !D.sats->count()) return;
  static uint32_t lastCheck = 0;
  if (now == lastCheck) return;
  lastCheck = now;
  static sat::Db::Item (&items)[12] = psram::cold<sat::Db::Item[12]>();
  const int n = D.sats->upcoming(now, items, 12);
  for (int i = 0; i < n; i++) {
    const sat::Pass& p = items[i].p;
    if (p.aos <= now || p.aos - now > uint32_t(m) * 60) continue;
    bool done = false;
    for (int k = 0; k < nAlarmed; k++) done = done || alarmed[k] == p.aos;
    if (done) continue;
    alarmed[nAlarmed++ % 8] = p.aos;
    if (nAlarmed > 8) nAlarmed = 8;
    char t[64];
    snprintf(t, sizeof(t), "%s %s %u min (%.0f\xC2\xB0)", D.sats->at(items[i].sat).shortName, L("em", "in"),
             unsigned((p.aos - now + 30) / 60), p.maxEl);
    toast(t);
    if (D.alert) D.alert();
  }
}

// ── Sol e Lua ───────────────────────────────────────────────────────────────
static void drawSun() {
  double lat, lon, alt;
  bool gps;
  const uint32_t now = platform::epoch();
  char buf[64], a[8], b[8];
  if (!myPos(lat, lon, alt, gps) || !now) {
    txt(W / 2, TOP + 50, !now ? L("\xC3\x80 espera da hora", "Waiting for the time") : L("Sem posi\xC3\xA7\xC3\xA3o", "No position"),
        C_GOLD, F_BOLD, textdatum_t::middle_center);
  } else {
    // dia local
    const int32_t tz = platform::tzOffsetMin() * 60;
    const uint32_t d0 = uint32_t((int64_t(now) + tz) / 86400 * 86400 - tz);
    const int cw = (W - 18) / 2, ch = 98, y = TOP + 3;
    // Sol
    card(6, y, cw, ch, L("Sol", "Sun"));
    astro::Pos s;
    astro::sun(now, lat, lon, s);
    snprintf(buf, sizeof(buf), "az %.0f\xC2\xB0 el %.1f\xC2\xB0", s.az, s.el);
    txt(6 + cw - 8, y + 9, buf, s.el > 0 ? C_GOLD : C_FAINT, F_SMALL, textdatum_t::middle_right);
    const astro::RiseSet rs = astro::sunRiseSet(d0, d0 + 86400, lat, lon);
    const astro::RiseSet civ = astro::sunCross(d0, d0 + 86400, lat, lon, -6);
    const astro::RiseSet g6 = astro::sunCross(d0, d0 + 86400, lat, lon, 6);
    fmtLocal(rs.rise, a, sizeof(a));
    fmtLocal(rs.set, b, sizeof(b));
    snprintf(buf, sizeof(buf), "%s  \xE2\x86\x93 %s", a, b);
    txt(14, y + 30, "\xE2\x86\x91", C_GOLD, F_BOLD, textdatum_t::middle_left);
    txt(26, y + 30, buf, C_TEXT, F_TITLE, textdatum_t::middle_left);
    fmtLocal(civ.rise, a, sizeof(a));
    fmtLocal(civ.set, b, sizeof(b));
    snprintf(buf, sizeof(buf), "%s %s\xE2\x80\x93%s", L("civil", "civil"), a, b);
    txt(14, y + 52, buf, C_DIM, F_SMALL, textdatum_t::middle_left);
    txt(14, y + 68, L("Linha cinzenta", "Grey line"), C_DIM, F_SMALLB, textdatum_t::middle_left);
    char c[8], d[8];
    fmtLocal(civ.rise, a, sizeof(a));
    fmtLocal(g6.rise, b, sizeof(b));
    fmtLocal(g6.set, c, sizeof(c));
    fmtLocal(civ.set, d, sizeof(d));
    snprintf(buf, sizeof(buf), "%s\xE2\x80\x93%s  %s\xE2\x80\x93%s", a, b, c, d);
    const bool grey = s.el > -6 && s.el < 6;
    txt(14, y + 83, buf, grey ? C_ACCENT : C_TEXT, F_SMALL, textdatum_t::middle_left);
    // Lua
    const int mx = 12 + cw;
    card(mx, y, cw, ch, L("Lua", "Moon"));
    astro::MoonInfo m;
    astro::moon(now, lat, lon, m);
    snprintf(buf, sizeof(buf), "az %.0f\xC2\xB0 el %.1f\xC2\xB0", m.p.az, m.p.el);
    txt(mx + cw - 8, y + 9, buf, m.p.el > 0 ? C_TEXT : C_FAINT, F_SMALL, textdatum_t::middle_right);
    const astro::RiseSet mr = astro::moonRiseSet(d0, d0 + 86400, lat, lon);
    fmtLocal(mr.rise, a, sizeof(a));
    fmtLocal(mr.set, b, sizeof(b));
    txt(mx + 8, y + 30, "\xE2\x86\x91", C_TEXT, F_BOLD, textdatum_t::middle_left);
    snprintf(buf, sizeof(buf), "%s  \xE2\x86\x93 %s", mr.rise ? a : "--:--", mr.set ? b : "--:--");
    txt(mx + 20, y + 30, buf, C_TEXT, F_TITLE, textdatum_t::middle_left);
    static const char* phPt[] = {"Nova", "Crescente", "Quarto crescente", "Gibosa crescente",
                                 "Cheia", "Gibosa minguante", "Quarto minguante", "Minguante"};
    static const char* phEn[] = {"New", "Waxing crescent", "First quarter", "Waxing gibbous",
                                 "Full", "Waning gibbous", "Last quarter", "Waning crescent"};
    const int ph = astro::moonPhaseIndex(m.illum, m.waxing);
    txt(mx + 8, y + 52, (langEn ? phEn : phPt)[ph], C_DIM, F_SMALL, textdatum_t::middle_left);
    snprintf(buf, sizeof(buf), "%.0f%% \xC2\xB7 %.0f km", m.illum * 100, m.p.distKm);
    txt(mx + 8, y + 66, buf, C_DIM, F_SMALL, textdatum_t::middle_left);
    // perda no percurso EME a 144 MHz (radar: Lua com refletividade 0,065)
    const double lam = 299.792458 / 144.0, dm = m.p.distKm * 1000, rm = 1737.4e3;
    const double eme = 10 * log10(pow(4 * M_PI, 3) * pow(dm, 4) / (0.065 * M_PI * rm * rm * lam * lam));
    snprintf(buf, sizeof(buf), "EME 2 m: %.1f dB", eme);
    txt(mx + 8, y + 80, buf, C_FAINT, F_SMALL, textdatum_t::middle_left);
    // fase desenhada
    const int px = mx + cw - 20, py = y + 80, pr = 10;
    cv.fillCircle(px, py, pr, C_LINE);
    const float k = float(m.illum * 2 - 1);  // −1 nova … 1 cheia
    for (int dy = -pr; dy <= pr; dy++) {
      const float hw = sqrtf(float(pr * pr - dy * dy));
      const float term = hw * k;
      int x0, x1;
      if (m.waxing) { x0 = int(px - term); x1 = int(px + hw); }
      else { x0 = int(px - hw); x1 = int(px + term); }
      if (x1 > x0) cv.drawFastHLine(x0, py + dy, x1 - x0, C_TEXT);
    }
  }
  // propagação
  const int py = TOP + 106, ph = BOTTOM - py - 3;
  card(6, py, W - 12, ph, L("Propaga\xC3\xA7\xC3\xA3o (hamqsl.com)", "Propagation (hamqsl.com)"));
  const solar::Data& s = *D.solar;
  const uint32_t at = D.solarEpoch ? D.solarEpoch() : 0;
  if (!s.valid) {
    txt(W / 2, py + 40, L("U descarrega os \xC3\xADndices (Wi-Fi)", "U downloads the indices (Wi-Fi)"), C_DIM, F_BODY,
        textdatum_t::middle_center);
  } else {
    if (at && now) {
      char ago[16];
      fmtAge((now - at) * 1000, ago, sizeof(ago));
      snprintf(buf, sizeof(buf), "%s %s", L("h\xC3\xA1", "age"), ago);
      txt(W - 14, py + 9, buf, now - at > 6 * 3600 ? C_ORANGE : C_FAINT, F_SMALL, textdatum_t::middle_right);
    }
    struct K {
      const char* k;
      char v[12];
      uint16_t c;
    } ks[5];
    auto setK = [&](int i, const char* k, uint16_t c, const char* fmt, int v) {
      ks[i].k = k;
      ks[i].c = c;
      snprintf(ks[i].v, sizeof(ks[i].v), fmt, v);
    };
    setK(0, "SFI", s.sfi >= 150 ? C_ACCENT : s.sfi >= 90 ? C_GOLD : C_ORANGE, "%d", s.sfi);
    setK(1, "SSN", C_TEXT, "%d", s.sunspots);
    setK(2, "A", s.a < 10 ? C_ACCENT : s.a < 30 ? C_GOLD : C_RED, "%d", s.a);
    setK(3, "K", s.k <= 2 ? C_ACCENT : s.k <= 4 ? C_GOLD : C_RED, "%d", s.k);
    ks[4].k = L("Raios X", "X-ray");
    ks[4].c = C_TEXT;
    snprintf(ks[4].v, sizeof(ks[4].v), "%s", s.xray);
    const int kw = (W - 28) / 5;
    for (int i = 0; i < 5; i++) {
      const int x = 14 + i * kw;
      txt(x, py + 23, ks[i].k, C_FAINT, F_SMALL, textdatum_t::middle_left);
      txt(x, py + 37, ks[i].v, ks[i].c, F_TITLE, textdatum_t::middle_left);
    }
    // bandas: uma linha de dia e outra de noite
    static const char* gl[] = {"80-40", "30-20", "17-15", "12-10"};
    auto col = [](solar::Cond c) {
      return c == solar::C_GOOD ? C_ACCENT : c == solar::C_FAIR ? C_GOLD : c == solar::C_POOR ? C_RED : C_FAINT;
    };
    const int lx = 58, bw = (W - 14 - lx) / 4, by = py + 51;
    txt(14, by + 11, L("dia", "day"), C_FAINT, F_SMALL, textdatum_t::middle_left);
    txt(14, by + 20, L("noite", "night"), C_FAINT, F_SMALL, textdatum_t::middle_left);
    for (int i = 0; i < 4; i++) {
      const int x = lx + i * bw;
      txt(x, by, gl[i], C_DIM, F_SMALLB, textdatum_t::middle_left);
      cv.fillRoundRect(x, by + 8, bw - 12, 7, 3, col(s.day[i]));
      cv.fillRoundRect(x, by + 17, bw - 12, 7, 3, col(s.night[i]));
    }
    if (s.esEurope || s.es6m || s.es4m || s.aurora) {
      snprintf(buf, sizeof(buf), "%s%s%s", s.esEurope || s.es6m || s.es4m ? "Es " : "", s.es6m ? "6m " : "",
               s.aurora ? L("aurora", "aurora") : "");
      txt(176, py + 9, buf, C_ACCENT, F_SMALLB, textdatum_t::middle_left);
    }
  }
  drawHint(L("U|actualizar propaga\xC3\xA7\xC3\xA3o (Wi-Fi)", "U|update propagation (Wi-Fi)"));
}

static void handleSun(const InputEvent& ev) {
  if (ev.kind == IN_KEY && (ev.key == 'u' || ev.key == 'U'))
    netAction(UPD_SOLAR, L("A descarregar propaga\xC3\xA7\xC3\xA3o\xE2\x80\xA6", "Downloading propagation\xE2\x80\xA6"));
}

// ── Registo ─────────────────────────────────────────────────────────────────
enum LogField { LF_CALL, LF_FREQ, LF_MODE, LF_RSTS, LF_RSTR, LF_STX, LF_SRX, LF_GRID, LF_REF, LF_NAME, LF_SAT, LF_NOTE,
                LF_LIST, LF_COUNT };
static hamlog::Qso form;
static bool stxTyped = false;
static int logSel = LF_CALL;
static bool logList = false, logDetail = false;
static int listSel = 0, listTop = 0;  // 0 = o mais recente
static bool confirmDelete = false;

static char* fieldBuf(int f, size_t& cap) {
  switch (f) {
    case LF_CALL: cap = sizeof(form.call); return form.call;
    case LF_RSTS: cap = sizeof(form.rstS); return form.rstS;
    case LF_RSTR: cap = sizeof(form.rstR); return form.rstR;
    case LF_STX: cap = sizeof(form.stx); return form.stx;
    case LF_SRX: cap = sizeof(form.srx); return form.srx;
    case LF_GRID: cap = sizeof(form.grid); return form.grid;
    case LF_REF: cap = sizeof(form.ref); return form.ref;
    case LF_NAME: cap = sizeof(form.name); return form.name;
    case LF_SAT: cap = sizeof(form.sat); return form.sat;
    case LF_NOTE: cap = sizeof(form.note); return form.note;
    default: cap = 0; return nullptr;
  }
}

static char freqText[14] = "";
static bool freqTyped = false;

static void setMode(const char* m) {
  const hamlog::ModeDef* old = hamlog::modeByName(form.mode);
  const hamlog::ModeDef* nw = hamlog::modeByName(m);
  // RST por omissão acompanha o modo, se não foi mudado à mão
  if (nw) {
    if (!form.rstS[0] || (old && !strcmp(form.rstS, old->rst))) snprintf(form.rstS, sizeof(form.rstS), "%s", nw->rst);
    if (!form.rstR[0] || (old && !strcmp(form.rstR, old->rst))) snprintf(form.rstR, sizeof(form.rstR), "%s", nw->rst);
  }
  snprintf(form.mode, sizeof(form.mode), "%s", m);
}

static void setFreq(double mhz) {
  form.freqMHz = mhz;
  snprintf(freqText, sizeof(freqText), "%.4f", mhz);
  // tira zeros à direita (mantém 3 casas)
  const char* dot = strchr(freqText, '.');
  if (dot) {
    size_t n = strlen(freqText);
    while (n > size_t(dot - freqText) + 4 && freqText[n - 1] == '0') freqText[--n] = 0;
  }
  freqTyped = false;
}

static void formReset(bool keepRadio) {
  const double f = form.freqMHz, rx = form.rxMHz;
  char mode[8], sat[10];
  snprintf(mode, sizeof(mode), "%s", form.mode);
  snprintf(sat, sizeof(sat), "%s", form.sat);
  form = hamlog::Qso();
  stxTyped = false;
  if (keepRadio) {
    setFreq(f);
    form.rxMHz = rx;
    snprintf(form.sat, sizeof(form.sat), "%s", sat);
    setMode(mode);
  } else {
    setFreq(hamcfg::get().lastFreq);
    setMode(hamcfg::get().lastMode[0] ? hamcfg::get().lastMode : "SSB");
  }
}

static void prefillLog(double txMHz, double rxMHz, const char* call, const char* mode, const char* satName,
                       const char* note) {
  formReset(false);
  setFreq(txMHz);
  form.rxMHz = rxMHz != txMHz ? rxMHz : 0;
  snprintf(form.call, sizeof(form.call), "%s", call);
  setMode(mode);
  snprintf(form.sat, sizeof(form.sat), "%s", satName);
  snprintf(form.note, sizeof(form.note), "%s", note);
  tab = T_LOG;
  logList = logDetail = false;
  logSel = LF_CALL;
  dirty = true;
}

static bool contestOn() { return hamcfg::get().contestStart != 0 && !hamcfg::get().contestEnd; }

static void autoSerial() {
  if (!contestOn() || stxTyped) return;
  snprintf(form.stx, sizeof(form.stx), "%03d", D.log->nextSerial(hamcfg::get().contestStart));
}

static void saveQso() {
  hamcfg::Config& c = hamcfg::get();
  hamlog::upper(form.call);
  if (!hamlog::validCall(form.call)) {
    toast(L("Indicativo inv\xC3\xA1lido", "Invalid callsign"));
    logSel = LF_CALL;
    return;
  }
  if (freqTyped) form.freqMHz = atof(freqText);
  if (form.freqMHz <= 0) {
    toast(L("Falta a frequ\xC3\xAAncia", "Frequency missing"));
    logSel = LF_FREQ;
    return;
  }
  const uint32_t now = platform::epoch();
  if (!now) {
    toast(L("Sem hora (GPS ou Wi-Fi)", "No time (GPS or Wi-Fi)"));
    return;
  }
  autoSerial();
  form.epoch = now;
  form.powerW = c.powerW;
  double lat, lon, alt;
  bool gps;
  if (myPos(lat, lon, alt, gps)) loc::toLocator(lat, lon, 6, form.myGrid, sizeof(form.myGrid));
  char msg[64];
  if (!D.logAdd(form, msg, sizeof(msg))) {
    toast(msg);
    return;
  }
  char t[48];
  snprintf(t, sizeof(t), "%s %s", L("Registado", "Logged"), form.call);
  toast(t);
  c.lastFreq = form.freqMHz;
  snprintf(c.lastMode, sizeof(c.lastMode), "%s", form.mode);
  D.saveCfg();
  formReset(true);
  logSel = LF_CALL;
}

struct Box {
  int x, y, w, h;
  const char* pt;
  const char* en;
};
static Box boxOf(int f) {
  const int y0 = TOP + 3;
  switch (f) {
    case LF_CALL: return {6, y0, 196, 32, "Indicativo", "Callsign"};
    case LF_FREQ: return {6, y0 + 36, 94, 26, "MHz", "MHz"};
    case LF_MODE: return {104, y0 + 36, 82, 26, "Modo", "Mode"};
    case LF_RSTS: return {190, y0 + 36, 60, 26, "RST env.", "RST sent"};
    case LF_RSTR: return {254, y0 + 36, 60, 26, "RST rec.", "RST rcvd"};
    case LF_STX: return {6, y0 + 66, 60, 26, "N.\xC2\xBA env.", "Sent #"};
    case LF_SRX: return {70, y0 + 66, 86, 26, "Troca rec.", "Rcvd exch"};
    case LF_GRID: return {160, y0 + 66, 72, 26, "Locator", "Grid"};
    case LF_REF: return {236, y0 + 66, 78, 26, "POTA/SOTA", "POTA/SOTA"};
    case LF_NAME: return {6, y0 + 96, 110, 26, "Nome", "Name"};
    case LF_SAT: return {120, y0 + 96, 64, 26, "Sat\xC3\xA9lite", "Satellite"};
    case LF_NOTE: return {188, y0 + 96, 126, 26, "Notas", "Notes"};
    default: return {6, BOTTOM - 21, W - 12, 19, "", ""};
  }
}

static void drawLogForm() {
  char buf[96];
  const uint32_t now = platform::epoch();
  autoSerial();
  for (int f = 0; f < LF_LIST; f++) {
    const Box b = boxOf(f);
    const bool sel = f == logSel;
    hitAdd(b.x, b.y, b.w, b.h, HK_ROW, f, &logSel);
    cv.fillRoundRect(b.x, b.y, b.w, b.h, 5, sel ? C_SEL : C_PANEL);
    if (sel) cv.drawRoundRect(b.x, b.y, b.w, b.h, 5, C_ACCENT);
    txt(b.x + 5, b.y + 6, L(b.pt, b.en), C_FAINT, F_SMALL, textdatum_t::middle_left);
    const char* v = "";
    if (f == LF_FREQ) v = freqText;
    else if (f == LF_MODE) v = form.mode;
    else {
      size_t cap;
      v = fieldBuf(f, cap);
    }
    const lgfx::IFont* font = f == LF_CALL ? F_TITLE : F_BOLD;
    char fv[48];
    fit(v, b.w - 12, fv, sizeof(fv), font);
    const int vy = f == LF_CALL ? b.y + 21 : b.y + 17;
    uint16_t col = C_TEXT;
    if (f == LF_STX && contestOn() && !stxTyped) col = C_DIM;
    txt(b.x + 5, vy, fv, col, font, textdatum_t::middle_left);
    if (sel && f != LF_MODE) cv.fillRect(b.x + 6 + txtW(fv, font), vy - 6, 2, 12, C_ACCENT);
    if (f == LF_MODE || f == LF_FREQ) txt(b.x + b.w - 5, b.y + 6, "\xE2\x86\x94", C_FAINT, F_SMALL, textdatum_t::middle_right);
  }
  // relógio UTC e banda
  const int cx = 206, cy = TOP + 3;
  cv.fillRoundRect(cx, cy, W - cx - 6, 32, 5, C_PANEL);
  fmtUtc(now, buf, sizeof(buf), "%H:%M:%S");
  txt(cx + 6, cy + 11, buf, C_TEXT, F_BOLD, textdatum_t::middle_left);
  txt(W - 12, cy + 11, "UTC", C_GOLD, F_SMALLB, textdatum_t::middle_right);
  const double mhz = freqTyped ? atof(freqText) : form.freqMHz;
  const bands::Band* bd = bands::byFreq(mhz);
  snprintf(buf, sizeof(buf), "%s%s%s", bd ? bd->adif : L("fora de banda", "out of band"), contestOn() ? " \xC2\xB7 " : "",
           contestOn() ? L("concurso", "contest") : "");
  txt(cx + 6, cy + 24, buf, bd ? C_DIM : C_RED, F_SMALL, textdatum_t::middle_left);
  // estado do indicativo
  const int sy = TOP + 129;
  char call[14];
  snprintf(call, sizeof(call), "%s", form.call);
  hamlog::upper(call);
  if (call[0]) {
    const hamlog::Log::Dupe d = D.log->check(call, mhz, form.mode, contestOn() ? hamcfg::get().contestStart : 0);
    if (d.sameBandMode && contestOn()) {
      txt(8, sy + 7, L("DUPLICADO no concurso (banda e modo)", "DUPE in contest (band and mode)"), C_RED, F_SMALLB,
          textdatum_t::middle_left);
    } else if (d.times) {
      const hamlog::Qso& q = D.log->at(d.last);
      char when[16];
      fmtLocal(q.epoch, when, sizeof(when), "%d/%m/%y");
      const bands::Band* qb = bands::byFreq(q.freqMHz);
      snprintf(buf, sizeof(buf), "%s %d\xC3\x97 \xC2\xB7 %s %s %s %s", L("J\xC3\xA1 trabalhado", "Worked"), d.times,
               L("\xC3\xBAltimo", "last"), when, qb ? qb->adif : "", q.mode);
      txt(8, sy + 7, buf, C_GOLD, F_SMALL, textdatum_t::middle_left);
    } else {
      txt(8, sy + 7, L("Novo indicativo", "New callsign"), C_ACCENT, F_SMALL, textdatum_t::middle_left);
    }
  }
  // botão (toque)
  const int bw = 74;
  cv.fillRoundRect(W - bw - 6, sy, bw, 15, 7, C_ACCENT_D);
  txt(W - 6 - bw / 2, sy + 8, L("Registar", "Log it"), C_ACCENT, F_SMALLB, textdatum_t::middle_center);
  hitAdd(W - bw - 6, sy - 2, bw, 19, HK_KEY, '\r');
  // últimos QSOs e entrada para a lista
  const Box lb = boxOf(LF_LIST);
  const int n = D.log->count();
  for (int k = 0; k < 2 && k < n; k++) {
    const hamlog::Qso& q = D.log->at(n - 1 - k);
    const int y = sy + 18 + k * 13;
    if (y + 13 > lb.y) break;  // só os que cabem por cima da entrada da lista
    char t[8];
    fmtUtc(q.epoch, t, sizeof(t), "%H:%M");
    const bands::Band* qb = bands::byFreq(q.freqMHz);
    snprintf(buf, sizeof(buf), "%s  %s  %s %s  %s/%s", t, q.call, qb ? qb->adif : "", q.mode, q.rstS, q.rstR);
    txt(10, y + 6, buf, C_DIM, F_SMALL, textdatum_t::middle_left);
  }
  const bool ls = logSel == LF_LIST;
  hitAdd(lb.x, lb.y, lb.w, lb.h, HK_ROW, LF_LIST, &logSel);
  cv.fillRoundRect(lb.x, lb.y, lb.w, lb.h, 5, ls ? C_SEL : C_PANEL);
  if (ls) cv.drawRoundRect(lb.x, lb.y, lb.w, lb.h, 5, C_ACCENT);
  snprintf(buf, sizeof(buf), "%s: %d QSO \xC2\xB7 %d %s", L("Registo", "Log"), n, D.log->pendingQrz(),
           L("por enviar ao QRZ", "not on QRZ"));
  txt(lb.x + 8, lb.y + lb.h / 2, buf, C_TEXT, F_SMALL, textdatum_t::middle_left);
  txt(lb.x + lb.w - 8, lb.y + lb.h / 2, L("ver lista", "open list"), C_FAINT, F_SMALL, textdatum_t::middle_right);
  drawHint(L("\xE2\x86\x91\xE2\x86\x93|campo;Enter|registar;\xE2\x86\x90\xE2\x86\x92|freq./modo",
             "\xE2\x86\x91\xE2\x86\x93|field;Enter|log;\xE2\x86\x90\xE2\x86\x92|freq./mode"));
}

static void drawLogList() {
  const int n = D.log->count();
  char buf[96];
  const int RH = 18, y0 = TOP + 2, visible = (BOTTOM - y0) / RH;
  if (listSel >= n) listSel = n ? n - 1 : 0;
  const ScrollRows sr = scrollBegin(listSel, listTop, n, 1, RH, y0, BOTTOM);
  for (int idx = sr.first; idx < sr.last; idx++) {
    const hamlog::Qso& q = D.log->at(n - 1 - idx);
    const int y = sr.y(idx);
    hitAdd(0, y, W, RH, HK_ROW, idx, &listSel);
    if (sr.selected(idx)) selRow(3, y, W - 8, RH - 1, 5);
    char t[16];
    fmtUtc(q.epoch, t, sizeof(t), "%d/%m %H:%M");
    txt(8, y + RH / 2, t, C_DIM, F_SMALL, textdatum_t::middle_left);
    txt(78, y + RH / 2, q.call, C_TEXT, F_BOLD, textdatum_t::middle_left);
    const bands::Band* qb = bands::byFreq(q.freqMHz);
    snprintf(buf, sizeof(buf), "%s %s", qb ? qb->adif : "?", q.mode);
    txt(176, y + RH / 2, buf, C_DIM, F_SMALL, textdatum_t::middle_left);
    if (q.flags & hamlog::F_QRZ) icCheck(W - 20, y + 5, C_ACCENT);
    else txt(W - 12, y + RH / 2, "QRZ", C_FAINT, F_SMALL, textdatum_t::middle_right);
  }
  if (!n) txt(W / 2, TOP + 60, L("Registo vazio", "Empty log"), C_DIM, F_BODY, textdatum_t::middle_center);
  scrollEnd(sr);
  drawHint(L("OK|ver;Q|enviar QRZ;C|Cabrillo;Del|voltar", "OK|view;Q|send QRZ;C|Cabrillo;Del|back"));
}

static void drawLogDetail() {
  const int n = D.log->count();
  if (listSel >= n) { logDetail = false; return; }
  const hamlog::Qso& q = D.log->at(n - 1 - listSel);
  char buf[64], t[32];
  txt(8, TOP + 12, q.call, C_TEXT, F_TITLE, textdatum_t::middle_left);
  fmtUtc(q.epoch, t, sizeof(t), "%d/%m/%Y %H:%M:%S UTC");
  txt(W - 8, TOP + 12, t, C_DIM, F_SMALL, textdatum_t::middle_right);
  const int x = 6, w = W - 12;
  int y = TOP + 26;
  cv.fillRoundRect(x, y, w, BOTTOM - y - 3, 7, C_PANEL);
  y += 2;
  auto row = [&](const char* k, const char* v) {
    if (!v[0]) return;
    kvRow(x, y, w, k, v, C_TEXT, true);
    y += 20;
  };
  const bands::Band* qb = bands::byFreq(q.freqMHz);
  snprintf(buf, sizeof(buf), "%.4f MHz \xC2\xB7 %s \xC2\xB7 %s", q.freqMHz, qb ? qb->adif : "?", q.mode);
  row(L("Frequ\xC3\xAAncia", "Frequency"), buf);
  if (q.rxMHz > 0) {
    snprintf(buf, sizeof(buf), "%.4f MHz", q.rxMHz);
    row(L("Rece\xC3\xA7\xC3\xA3o", "Receive"), buf);
  }
  snprintf(buf, sizeof(buf), "%s / %s", q.rstS, q.rstR);
  row("RST", buf);
  if (q.stx[0] || q.srx[0]) {
    snprintf(buf, sizeof(buf), "%s / %s", q.stx, q.srx);
    row(L("Troca", "Exchange"), buf);
  }
  row(L("Nome", "Name"), q.name);
  row("Locator", q.grid);
  row("POTA/SOTA", q.ref);
  row(L("Sat\xC3\xA9lite", "Satellite"), q.sat);
  row(L("Notas", "Notes"), q.note);
  snprintf(buf, sizeof(buf), "%s \xC2\xB7 %u W \xC2\xB7 QRZ %s", q.myGrid, q.powerW,
           (q.flags & hamlog::F_QRZ) ? L("enviado", "sent") : L("por enviar", "pending"));
  if (y < BOTTOM - 22) row(L("Eu", "Me"), buf);
  drawHint(confirmDelete ? L("D|outra vez para apagar;Del|cancelar", "D|again to delete;Del|cancel")
                         : L("D|apagar;Del|voltar", "D|delete;Del|back"));
}

static void handleLog(const InputEvent& ev) {
  if (logDetail) {
    if (ev.kind == IN_KEY && ev.key == 0x08) { logDetail = confirmDelete = false; return; }
    if (ev.kind == IN_KEY && (ev.key == 'd' || ev.key == 'D')) {
      if (!confirmDelete) { confirmDelete = true; return; }
      confirmDelete = false;
      D.log->remove(D.log->count() - 1 - listSel);
      char msg[64];
      D.logRewrite(msg, sizeof(msg));
      toast(msg);
      logDetail = false;
    }
    return;
  }
  if (logList) {
    const int n = D.log->count();
    if (ev.kind == IN_KEY && ev.key == 0x08) { logList = false; return; }
    if (ev.kind == IN_UP) { if (listSel > 0) listSel--; return; }
    if (ev.kind == IN_DOWN) { if (listSel + 1 < n) listSel++; return; }
    if ((ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) && n) { logDetail = true; confirmDelete = false; return; }
    if (ev.kind == IN_KEY && (ev.key == 'q' || ev.key == 'Q')) {
      busy(L("A enviar para o QRZ\xE2\x80\xA6", "Sending to QRZ\xE2\x80\xA6"));
      char msg[64];
      D.qrzUpload(msg, sizeof(msg));
      toast(msg);
      return;
    }
    if (ev.kind == IN_KEY && (ev.key == 'c' || ev.key == 'C')) {
      char msg[64];
      D.exportCabrillo(msg, sizeof(msg));
      toast(msg);
    }
    return;
  }
  // formulário
  auto next = [&](int d) { logSel = (logSel + d + LF_COUNT) % LF_COUNT; };
  if (ev.kind == IN_UP) { next(-1); return; }
  if (ev.kind == IN_DOWN) { next(1); return; }
  if (ev.kind == IN_LEFT || ev.kind == IN_RIGHT) {
    const int d = ev.kind == IN_RIGHT ? 1 : -1;
    if (logSel == LF_MODE) {
      int i = hamlog::modeIndex(form.mode);
      i = (i + d + hamlog::modeCount()) % hamlog::modeCount();
      setMode(hamlog::modeAt(i).name);
    } else if (logSel == LF_FREQ) {  // frequências habituais
      const double cur = freqTyped ? atof(freqText) : form.freqMHz;
      const int np = bands::presetCount();
      int k = -1;
      if (d > 0) { for (int i = 0; i < np; i++) if (bands::preset(i) > cur + 1e-6) { k = i; break; } }
      else { for (int i = np - 1; i >= 0; i--) if (bands::preset(i) < cur - 1e-6) { k = i; break; } }
      if (k < 0) k = d > 0 ? 0 : np - 1;
      setFreq(bands::preset(k));
    }
    return;
  }
  if (ev.kind == IN_CLICK) {
    size_t cap;
    char* b = fieldBuf(logSel, cap);
    if ((logSel == LF_NAME || logSel == LF_NOTE) && b) cycleAccent(b, cap);
    else if (logSel == LF_LIST) { logList = true; listSel = 0; }
    else saveQso();
    return;
  }
  if (ev.kind != IN_KEY) return;
  const char k = ev.key;
  if (k == '\r') {
    if (logSel == LF_LIST) { logList = true; listSel = 0; }
    else saveQso();
    return;
  }
  if (logSel == LF_LIST || logSel == LF_MODE) {
    if (k == ' ') next(1);
    return;
  }
  if (logSel == LF_FREQ) {
    if (k == 0x08) { if (!freqTyped) { freqText[0] = 0; freqTyped = true; } else backspaceUtf8(freqText); return; }
    if (k == ' ') { next(1); return; }
    if ((k >= '0' && k <= '9') || k == '.' || k == ',') {
      if (!freqTyped) { freqText[0] = 0; freqTyped = true; }
      appendKey(freqText, sizeof(freqText), k == ',' ? '.' : k, 11);
      form.freqMHz = atof(freqText);
    }
    return;
  }
  size_t cap;
  char* b = fieldBuf(logSel, cap);
  if (!b) return;
  const bool spaces = logSel == LF_NAME || logSel == LF_NOTE || logSel == LF_SRX;
  if (k == ' ' && !spaces) { next(1); return; }
  if (k == 0x08) { backspaceUtf8(b); if (logSel == LF_STX) stxTyped = b[0] != 0; return; }
  char c = k;
  if (logSel == LF_CALL || logSel == LF_REF || logSel == LF_SAT) c = char(toupper((unsigned char)c));
  if (logSel == LF_GRID) {
    const size_t n = strlen(b);
    c = n < 2 ? char(toupper((unsigned char)c)) : n >= 4 ? char(tolower((unsigned char)c)) : c;
  }
  if (logSel == LF_STX && !stxTyped) { b[0] = 0; stxTyped = true; }
  appendKey(b, cap, c, cap - 1);
}

// ── Repetidores ─────────────────────────────────────────────────────────────
static int rptSel = 0, rptTop = 0;
static bool rptDetail = false;
static int rptDetIdx = -1;
static uint8_t rptBand = 0;   // 0 todas, 1 2 m, 2 70 cm, 3 6 m, 4 10 m, 5 23 cm
static uint8_t rptMode = 0;   // 0 todos, 1 + bit
static bool rptOnAir = true;
static const char* rptBandName(int b) {
  static const char* n[] = {"todas", "2 m", "70 cm", "6 m", "10 m", "23 cm"};
  static const char* e[] = {"all", "2 m", "70 cm", "6 m", "10 m", "23 cm"};
  return (langEn ? e : n)[b];
}
static bool rptBandOk(const rpt::Repeater& r) {
  const double f = r.outMHz;
  switch (rptBand) {
    case 1: return f >= 144 && f <= 148;
    case 2: return f >= 420 && f <= 450;
    case 3: return f >= 50 && f <= 54;
    case 4: return f >= 28 && f <= 29.7;
    case 5: return f >= 1240 && f <= 1300;
    default: return true;
  }
}

static int rptOrder[400];
static double rptDist[400];
static int buildRpt() {
  const int total = D.rptCount ? D.rptCount() : 0;
  double lat = 0, lon = 0, alt;
  bool gps;
  const bool have = myPos(lat, lon, alt, gps);
  int n = 0;
  for (int i = 0; i < total && n < 400; i++) {
    const rpt::Repeater& r = D.rpts[i];
    if (rptOnAir && !r.onAir) continue;
    if (!rptBandOk(r)) continue;
    if (rptMode && !(r.modes & (1 << (rptMode - 1)))) continue;
    rptDist[i] = have ? haversineKm(lat, lon, r.lat(), r.lon()) : 0;
    rptOrder[n++] = i;
  }
  // por distância (inserção: poucas centenas)
  for (int i = 1; i < n; i++) {
    const int v = rptOrder[i];
    int j = i;
    while (j > 0 && (have ? rptDist[rptOrder[j - 1]] > rptDist[v] : D.rpts[rptOrder[j - 1]].outMHz > D.rpts[v].outMHz)) {
      rptOrder[j] = rptOrder[j - 1];
      j--;
    }
    rptOrder[j] = v;
  }
  return n;
}

static void modesText(uint8_t m, char* out, size_t cap) {
  out[0] = 0;
  for (int b = 0; b < rpt::MODE_COUNT; b++) {
    if (!(m & (1 << b))) continue;
    const size_t l = strlen(out);
    snprintf(out + l, cap - l, "%s%s", l ? "+" : "", rpt::modeName(b));
  }
}

static void drawRptList() {
  char buf[80];
  const int total = D.rptCount ? D.rptCount() : 0;
  if (!total) {
    card(10, TOP + 30, W - 20, 70, nullptr);
    txt(W / 2, TOP + 48, L("Sem lista de repetidores", "No repeater list"), C_TEXT, F_BOLD, textdatum_t::middle_center);
    txt(W / 2, TOP + 66, L("U descarrega de repetidores.rep.pt", "U downloads from repetidores.rep.pt"), C_DIM, F_SMALL,
        textdatum_t::middle_center);
    txt(W / 2, TOP + 80, MD_SD_DIR "/repetidores.csv", C_FAINT, F_SMALL, textdatum_t::middle_center);
    drawHint(L("U|descarregar (Wi-Fi)", "U|download (Wi-Fi)"));
    return;
  }
  const int n = buildRpt();
  snprintf(buf, sizeof(buf), "%d/%d \xC2\xB7 %s %s \xC2\xB7 %s %s%s", n, total, L("banda", "band"), rptBandName(rptBand),
           L("modo", "mode"), rptMode ? rpt::modeName(rptMode - 1) : L("todos", "all"),
           rptOnAir ? L(" \xC2\xB7 no ar", " \xC2\xB7 on air") : "");
  txt(8, TOP + 9, buf, C_DIM, F_SMALL, textdatum_t::middle_left);
  const int RH = 20, y0 = TOP + 18, visible = (BOTTOM - y0) / RH;
  if (rptSel >= n) rptSel = n ? n - 1 : 0;
  double lat, lon, alt;
  bool gps;
  const bool have = myPos(lat, lon, alt, gps);
  const ScrollRows sr = scrollBegin(rptSel, rptTop, n, 1, RH, y0, BOTTOM);
  for (int idx = sr.first; idx < sr.last; idx++) {
    const rpt::Repeater& p = D.rpts[rptOrder[idx]];
    const int y = sr.y(idx);
    hitAdd(0, y, W, RH, HK_ROW, idx, &rptSel);
    if (sr.selected(idx)) selRow(3, y, W - 8, RH - 1, 5);
    txt(8, y + RH / 2, p.call, p.onAir ? C_TEXT : C_FAINT, F_BOLD, textdatum_t::middle_left);
    snprintf(buf, sizeof(buf), "%.3f", double(p.outMHz));
    txt(72, y + RH / 2, buf, C_ACCENT, F_BODY, textdatum_t::middle_left);
    const float off = p.offset();
    if (fabsf(off) > 0.0005f) snprintf(buf, sizeof(buf), "%+.1f", double(off));
    else snprintf(buf, sizeof(buf), "simp");
    txt(134, y + RH / 2, buf, C_DIM, F_SMALL, textdatum_t::middle_left);
    if (p.pl > 0) snprintf(buf, sizeof(buf), "%.1f", double(p.pl));
    else snprintf(buf, sizeof(buf), "%s", p.pl < 0 ? "?" : "");
    txt(162, y + RH / 2, buf, C_DIM, F_SMALL, textdatum_t::middle_left);
    char m[24];
    modesText(p.modes, m, sizeof(m));
    char fm[24];
    fit(m, 54, fm, sizeof(fm), F_SMALL);
    txt(192, y + RH / 2, fm, p.modes & rpt::M_FM ? C_GOLD : C_BLUE, F_SMALL, textdatum_t::middle_left);
    if (have) {
      char d[16];
      fmtDist(rptDist[rptOrder[idx]], d, sizeof(d));
      snprintf(buf, sizeof(buf), "%s %s", d, compass8(bearingDeg(lat, lon, p.lat(), p.lon())));
      txt(W - 10, y + RH / 2, buf, C_TEXT, F_SMALL, textdatum_t::middle_right);
    }
  }
  scrollEnd(sr);
  drawHint(L("B|banda;M|modo;O|no ar;U|actualizar", "B|band;M|mode;O|on air;U|update"));
}

static void drawRptDetail() {
  const int total = D.rptCount ? D.rptCount() : 0;
  if (rptDetIdx < 0 || rptDetIdx >= total) { rptDetail = false; return; }
  const rpt::Repeater& p = D.rpts[rptDetIdx];
  char buf[80];
  txt(8, TOP + 13, p.call, C_TEXT, F_TITLE, textdatum_t::middle_left);
  pill(8 + txtW(p.call, F_TITLE) + 8, TOP + 5, p.onAir ? L("no ar", "on air") : L("fora do ar", "off air"),
       p.onAir ? C_ACCENT : C_RED, p.onAir ? C_ACCENT_D : C_PANEL2);
  const int x = 6, w = 186;
  int y = TOP + 28;
  cv.fillRoundRect(x, y, w, BOTTOM - y - 3, 7, C_PANEL);
  y += 2;
  snprintf(buf, sizeof(buf), "%.4f MHz", double(p.outMHz));
  kvRow(x, y, w, L("Sa\xC3\xAD" "da", "Output"), buf, C_ACCENT);
  y += 20;
  snprintf(buf, sizeof(buf), "%.4f (%+.3f)", double(p.inMHz), double(p.offset()));
  kvRow(x, y, w, L("Entrada", "Input"), buf);
  y += 20;
  if (p.pl > 0) snprintf(buf, sizeof(buf), "%.1f Hz", double(p.pl));
  else snprintf(buf, sizeof(buf), "%s", p.pl < 0 ? L("reservado", "restricted") : L("nenhum", "none"));
  kvRow(x, y, w, "CTCSS", buf);
  y += 20;
  char m[40];
  modesText(p.modes, m, sizeof(m));
  if (p.modes & rpt::M_DMR) {
    const size_t l = strlen(m);
    snprintf(m + l, sizeof(m) - l, " CC%u", p.dmrCC);
  }
  kvRow(x, y, w, L("Modos", "Modes"), m);
  y += 20;
  kvRow(x, y, w, L("Local", "Place"), p.city);
  y += 20;
  char site[40];
  fit(p.site, w - 16, site, sizeof(site), F_SMALL);
  txt(x + 8, y + 10, site, C_DIM, F_SMALL, textdatum_t::middle_left);
  y += 18;
  snprintf(buf, sizeof(buf), "%s%s %s", p.emergency ? L("emerg\xC3\xAAncia \xC2\xB7 ", "emergency \xC2\xB7 ") : "",
           L("actualizado", "updated"), p.updated);
  txt(x + 8, y + 8, buf, p.emergency ? C_GOLD : C_FAINT, F_SMALL, textdatum_t::middle_left);
  // bússola
  double lat, lon, alt;
  bool gps;
  if (myPos(lat, lon, alt, gps)) {
    const int cx = 256, cy = TOP + 96, R = 56;
    drawCompass(cx, cy, R, 0);
    const double brg = bearingDeg(lat, lon, p.lat(), p.lon());
    drawNeedle(cx, cy, R, float(brg), C_ACCENT);
    char d[16];
    fmtDist(haversineKm(lat, lon, p.lat(), p.lon()), d, sizeof(d));
    snprintf(buf, sizeof(buf), "%s \xC2\xB7 %.0f\xC2\xB0", d, brg);
    txt(cx, cy + R + 12, buf, C_TEXT, F_BOLD, textdatum_t::middle_center);
  }
  drawHint(L("R|registar QSO;Del|voltar", "R|log QSO;Del|back"));
}

static void handleRpt(const InputEvent& ev) {
  if (rptDetail) {
    if (ev.kind == IN_KEY && ev.key == 0x08) { rptDetail = false; return; }
    if (ev.kind == IN_KEY && (ev.key == 'r' || ev.key == 'R')) {
      const rpt::Repeater& p = D.rpts[rptDetIdx];
      const char* mode = (p.modes & rpt::M_FM) ? "FM" : (p.modes & rpt::M_DMR) ? "DMR" : (p.modes & rpt::M_DSTAR) ? "DSTAR"
                         : (p.modes & rpt::M_C4FM) ? "C4FM" : "FM";
      char note[48];
      snprintf(note, sizeof(note), "via %s", p.call);
      prefillLog(p.inMHz, p.outMHz, "", mode, "", note);
    }
    return;
  }
  const int n = buildRpt();
  if (ev.kind == IN_UP) { if (rptSel > 0) rptSel--; return; }
  if (ev.kind == IN_DOWN) { if (rptSel + 1 < n) rptSel++; return; }
  if ((ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) && rptSel < n) {
    rptDetIdx = rptOrder[rptSel];
    rptDetail = true;
    return;
  }
  if (ev.kind != IN_KEY) return;
  switch (ev.key) {
    case 'b': case 'B': rptBand = uint8_t((rptBand + 1) % 6); rptSel = 0; break;
    case 'm': case 'M': {
      static const uint8_t order[] = {0, 1, 2, 3, 4, 7, 8};  // todos, FM, DMR, D-STAR, C4FM, M17, TETRA
      int i = 0;
      while (i < 7 && order[i] != rptMode) i++;
      rptMode = order[(i + 1) % 7];
      rptSel = 0;
      break;
    }
    case 'o': case 'O': rptOnAir = !rptOnAir; rptSel = 0; break;
    case 'u': case 'U': netAction(UPD_RPT, L("A descarregar repetidores\xE2\x80\xA6", "Downloading repeaters\xE2\x80\xA6")); break;
    default: break;
  }
}

// ── DX cluster ──────────────────────────────────────────────────────────────
static int dxSel = 0, dxTop = 0;
static uint8_t dxBand = 0;  // 0 = todas; senão índice+1 em DX_BANDS
static const char* const DX_BANDS[] = {"160m", "80m", "60m", "40m", "30m", "20m", "17m", "15m", "12m", "10m", "6m", "2m"};
static constexpr int DX_NB = 12;
static int dxRows[dx::List::CAP];
static int buildDx() {
  int n = 0;
  for (int i = 0; i < D.spots->count(); i++) {
    if (dxBand) {
      const bands::Band* b = bands::byFreq(D.spots->at(i).kHz / 1000.0);
      if (!b || strcmp(b->adif, DX_BANDS[dxBand - 1])) continue;
    }
    dxRows[n++] = i;
  }
  return n;
}

static void drawDx() {
  char buf[80];
  const int8_t st = D.clusterState ? D.clusterState() : CL_OFF;
  const char* stTxt = st == CL_ON ? L("ligado", "connected") : st == CL_CONNECTING ? L("a ligar\xE2\x80\xA6", "connecting\xE2\x80\xA6")
                      : st == CL_ERROR ? L("erro", "error") : L("desligado", "off");
  const uint16_t stCol = st == CL_ON ? C_ACCENT : st == CL_CONNECTING ? C_GOLD : st == CL_ERROR ? C_RED : C_FAINT;
  snprintf(buf, sizeof(buf), "%s:%u", hamcfg::get().cluster, hamcfg::get().clusterPort);
  char fb[48];
  fit(buf, 150, fb, sizeof(fb), F_SMALL);
  txt(8, TOP + 9, fb, C_DIM, F_SMALL, textdatum_t::middle_left);
  pill(W - 6 - txtW(stTxt, F_SMALL) - 12, TOP + 2, stTxt, stCol, C_PANEL2);
  snprintf(buf, sizeof(buf), "%s %s", L("banda", "band"), dxBand ? DX_BANDS[dxBand - 1] : L("todas", "all"));
  txt(170, TOP + 9, buf, C_DIM, F_SMALL, textdatum_t::middle_left);
  const int n = buildDx();
  const int RH = 18, y0 = TOP + 18, visible = (BOTTOM - y0) / RH;
  if (dxSel >= n) dxSel = n ? n - 1 : 0;
  const ScrollRows sr = scrollBegin(dxSel, dxTop, n, 1, RH, y0, BOTTOM);
  for (int idx = sr.first; idx < sr.last; idx++) {
    const dx::Spot& s = D.spots->at(dxRows[idx]);
    const int y = sr.y(idx);
    hitAdd(0, y, W, RH, HK_ROW, idx, &dxSel);
    if (sr.selected(idx)) selRow(3, y, W - 8, RH - 1, 5);
    if (s.hhmm != 0xFFFF) {
      snprintf(buf, sizeof(buf), "%02u%02u", s.hhmm / 100, s.hhmm % 100);
      txt(8, y + RH / 2, buf, C_FAINT, F_SMALL, textdatum_t::middle_left);
    }
    snprintf(buf, sizeof(buf), "%.1f", s.kHz);
    txt(36, y + RH / 2, buf, C_ACCENT, F_BODY, textdatum_t::middle_left);
    const hamlog::Log::Dupe d = D.log->check(s.call, s.kHz / 1000.0, dx::guessMode(s), 0);
    txt(98, y + RH / 2, s.call, d.times ? C_DIM : C_TEXT, F_BOLD, textdatum_t::middle_left);
    char cm[40];
    fit(s.comment, W - 186, cm, sizeof(cm), F_SMALL);
    txt(178, y + RH / 2, cm, C_DIM, F_SMALL, textdatum_t::middle_left);
  }
  if (!n) {
    txt(W / 2, TOP + 70,
        st == CL_ON ? L("\xC3\x80 espera de spots\xE2\x80\xA6", "Waiting for spots\xE2\x80\xA6")
                    : L("C liga ao cluster (Wi-Fi)", "C connects to the cluster (Wi-Fi)"),
        C_DIM, F_BODY, textdatum_t::middle_center);
    if (!hamcfg::get().call[0])
      txt(W / 2, TOP + 90, L("Precisa do indicativo (Configura\xC3\xA7\xC3\xA3o)", "Needs your callsign (Settings)"),
          C_GOLD, F_SMALL, textdatum_t::middle_center);
  }
  scrollEnd(sr);
  drawHint(L("OK|registar;C|ligar/desligar;B|banda;X|limpar", "OK|log;C|connect;B|band;X|clear"));
}

static void handleDx(const InputEvent& ev) {
  const int n = buildDx();
  if (ev.kind == IN_UP) { if (dxSel > 0) dxSel--; return; }
  if (ev.kind == IN_DOWN) { if (dxSel + 1 < n) dxSel++; return; }
  if ((ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) && dxSel < n) {
    const dx::Spot& s = D.spots->at(dxRows[dxSel]);
    prefillLog(s.kHz / 1000.0, s.kHz / 1000.0, s.call, dx::guessMode(s), "", "");
    return;
  }
  if (ev.kind != IN_KEY) return;
  switch (ev.key) {
    case 'c': case 'C': {
      const int8_t st = D.clusterState();
      if (st == CL_ON || st == CL_CONNECTING) D.clusterSet(false);
      else if (!hamcfg::get().call[0]) toast(L("Defina o indicativo primeiro", "Set your callsign first"));
      else {
        busy(L("A ligar ao cluster\xE2\x80\xA6", "Connecting to the cluster\xE2\x80\xA6"));
        D.clusterSet(true);
      }
      break;
    }
    case 'b': case 'B': dxBand = uint8_t((dxBand + 1) % (DX_NB + 1)); dxSel = 0; break;
    case 'x': case 'X': D.spots->clear(); break;
    default: break;
  }
}

// ── Ferramentas ─────────────────────────────────────────────────────────────
enum Tool : uint8_t { TL_ANT, TL_SWR, TL_COAX, TL_PATH, TL_BANDS, TL_CTCSS, TL_QCODE, TL_KOCH, TL_CWTX, TL_IDTIMER, TL_COUNT };
static const char* toolName(int t) {
  static const char* pt[] = {"Antenas (comprimentos)", "ROE e pot\xC3\xAAncia", "Cabo coaxial", "Percurso r\xC3\xA1" "dio",
                             "Plano de bandas", "Tons CTCSS", "C\xC3\xB3" "digo Q e fon\xC3\xA9tico", "Treino de CW (Koch)",
                             "Emissor de CW", "Temporizador de identifica\xC3\xA7\xC3\xA3o"};
  static const char* en[] = {"Antennas (lengths)", "SWR and power", "Coax cable", "Radio path", "Band plan",
                             "CTCSS tones", "Q codes and phonetics", "CW trainer (Koch)", "CW sender", "ID timer"};
  return (langEn ? en : pt)[t];
}
static int toolSel = 0, toolTop = 0;
static int tool = -1;   // aberta
static int calcSel = 0, calcTop = 0;
// valores das calculadoras
static double cFreq = 14.2, cSwr = 1.5, cDbm = 37, cLen = 20, cPow = 100, cH1 = 10, cH2 = 10, cDist = 20, cPathF = 145;
static int cCoax = 0;
static double bandFreq = 145.5;
static int scroll = 0;
// CW
static char kochSent[16] = "", kochTyped[16] = "";
static int kochOk = 0, kochTotal = 0;
static bool kochShow = false;
static char cwText[64] = "CQ CQ DE CT7BRA K";
// temporizador
static uint32_t idStart = 0;
static bool idRunning = false;

static uint32_t rnd32() { return platform::random32(); }

struct CalcRow {
  FieldType type;
  const char* pt;
  const char* en;
  double* v;
  double step, lo, hi;
  int dec;
};

static int calcRows(CalcRow* r) {
  int n = 0;
  auto num = [&](const char* pt, const char* en, double* v, double step, double lo, double hi, int dec) {
    r[n++] = CalcRow{FT_NUM, pt, en, v, step, lo, hi, dec};
  };
  auto info = [&](const char* pt, const char* en) { r[n++] = CalcRow{FT_INFO, pt, en, nullptr, 0, 0, 0, 0}; };
  auto head = [&](const char* pt, const char* en) { r[n++] = CalcRow{FT_HEADER, pt, en, nullptr, 0, 0, 0, 0}; };
  switch (tool) {
    case TL_ANT:
      head("Entrada", "Input");
      num("Frequ\xC3\xAAncia (MHz)", "Frequency (MHz)", &cFreq, 0.1, 0.1, 3000, 3);
      head("Resultado (fio, k = 0,95)", "Result (wire, k = 0.95)");
      info("Comprimento de onda", "Wavelength");
      info("Dipolo 1/2 onda (total)", "Half-wave dipole (total)");
      info("  cada bra\xC3\xA7o", "  each leg");
      info("Vertical 1/4 de onda", "Quarter-wave vertical");
      info("Vertical 5/8 de onda", "5/8-wave vertical");
      info("Radiais (1/4, k = 1)", "Radials (1/4, k = 1)");
      break;
    case TL_SWR:
      head("ROE", "SWR");
      num("ROE", "SWR", &cSwr, 0.1, 1.0, 20, 2);
      info("Perda de retorno", "Return loss");
      info("Pot\xC3\xAAncia refletida", "Reflected power");
      info("Perda por desadapta\xC3\xA7\xC3\xA3o", "Mismatch loss");
      head("Pot\xC3\xAAncia", "Power");
      num("dBm", "dBm", &cDbm, 1, -140, 70, 1);
      info("Watts", "Watts");
      info("Unidades S (HF / VHF)", "S units (HF / VHF)");
      break;
    case TL_COAX:
      head("Entrada", "Input");
      r[n++] = CalcRow{FT_ENUM, "Cabo", "Cable", nullptr, 0, 0, 0, 0};
      num("Frequ\xC3\xAAncia (MHz)", "Frequency (MHz)", &cFreq, 1, 1, 3000, 1);
      num("Comprimento (m)", "Length (m)", &cLen, 1, 1, 500, 0);
      num("Pot\xC3\xAAncia (W)", "Power (W)", &cPow, 5, 1, 2000, 0);
      head("Resultado (aproximado)", "Result (approximate)");
      info("Perda", "Loss");
      info("Pot\xC3\xAAncia na antena", "Power at the antenna");
      info("Comprimento el\xC3\xA9trico 1/4", "Electrical 1/4 length");
      break;
    case TL_PATH:
      head("Entrada", "Input");
      num("Altura da antena A (m)", "Antenna A height (m)", &cH1, 1, 0, 3000, 0);
      num("Altura da antena B (m)", "Antenna B height (m)", &cH2, 1, 0, 3000, 0);
      num("Dist\xC3\xA2ncia (km)", "Distance (km)", &cDist, 1, 0.1, 2000, 1);
      num("Frequ\xC3\xAAncia (MHz)", "Frequency (MHz)", &cPathF, 5, 1, 10000, 0);
      head("Resultado", "Result");
      info("Horizonte r\xC3\xA1" "dio (k = 4/3)", "Radio horizon (k = 4/3)");
      info("Zona de Fresnel (meio)", "Fresnel zone (middle)");
      info("Perda em espa\xC3\xA7o livre", "Free-space loss");
      break;
    case TL_BANDS:
      num("Frequ\xC3\xAAncia (MHz)", "Frequency (MHz)", &bandFreq, 0.005, 0.1, 11000, 3);
      info("Banda", "Band");
      info("Segmento", "Segment");
      break;
    default: break;
  }
  return n;
}

static void calcGet(int i, FieldView& fv) {
  static CalcRow (&rows)[16] = psram::cold<CalcRow[16]>();
  calcRows(rows);
  const CalcRow& r = rows[i];
  fv.type = r.type;
  snprintf(fv.label, sizeof(fv.label), "%s", L(r.pt, r.en));
  fv.value[0] = 0;
  if (r.type == FT_NUM) { snprintf(fv.value, sizeof(fv.value), "%.*f", r.dec, *r.v); return; }
  if (r.type == FT_ENUM) {
    int nc;
    const calc::Coax* t = calc::coaxTable(nc);
    snprintf(fv.value, sizeof(fv.value), "%s", t[cCoax % nc].name);
    return;
  }
  if (r.type != FT_INFO) return;
  char* v = fv.value;
  const size_t cap = sizeof(fv.value);
  auto len = [&](double m) {
    if (m >= 1) snprintf(v, cap, "%.2f m", m);
    else snprintf(v, cap, "%.1f cm", m * 100);
  };
  switch (tool) {
    case TL_ANT:
      switch (i) {
        case 3: len(calc::wavelengthM(cFreq)); break;
        case 4: len(calc::dipoleM(cFreq)); break;
        case 5: len(calc::dipoleM(cFreq) / 2); break;
        case 6: len(calc::quarterM(cFreq)); break;
        case 7: len(calc::fiveEighthM(cFreq)); break;
        case 8: len(calc::quarterM(cFreq, 1.0)); break;
      }
      break;
    case TL_SWR:
      switch (i) {
        case 2: snprintf(v, cap, "%.1f dB", calc::returnLossDb(cSwr)); break;
        case 3: snprintf(v, cap, "%.1f %%", calc::reflectedPct(cSwr)); break;
        case 4: snprintf(v, cap, "%.2f dB", calc::mismatchLossDb(cSwr)); break;
        case 7: {
          const double w = calc::wattsFromDbm(cDbm);
          if (w >= 1) snprintf(v, cap, "%.2f W", w);
          else if (w >= 1e-3) snprintf(v, cap, "%.2f mW", w * 1e3);
          else if (w >= 1e-6) snprintf(v, cap, "%.2f \xC2\xB5W", w * 1e6);
          else snprintf(v, cap, "%.3g W", w);
          break;
        }
        case 8: {
          auto s = [](double su, char* o, size_t c) {
            if (su <= 9) snprintf(o, c, "S%d", su < 0 ? 0 : int(lround(su)));
            else snprintf(o, c, "S9+%d", int(lround((su - 9) * 6)));
          };
          char a[16], b[16];
          s(calc::sUnits(cDbm, 14), a, sizeof(a));
          s(calc::sUnits(cDbm, 145), b, sizeof(b));
          snprintf(v, cap, "%s / %s", a, b);
          break;
        }
      }
      break;
    case TL_COAX: {
      int nc;
      const calc::Coax* t = calc::coaxTable(nc);
      const calc::Coax& c = t[cCoax % nc];
      const double loss = calc::coaxLossDb(c, cFreq, cLen);
      switch (i) {
        case 6: snprintf(v, cap, "%.2f dB", loss); break;
        case 7: snprintf(v, cap, "%.1f W", cPow * pow(10, -loss / 10)); break;
        case 8: len(calc::wavelengthM(cFreq) / 4 * c.vf); break;
      }
      break;
    }
    case TL_PATH:
      switch (i) {
        case 6: snprintf(v, cap, "%.1f km", calc::radioHorizonKm(cH1, cH2)); break;
        case 7: snprintf(v, cap, "%.1f m", calc::fresnelMidM(cDist, cPathF)); break;
        case 8: snprintf(v, cap, "%.1f dB", calc::fsplDb(cDist, cPathF)); break;
      }
      break;
    case TL_BANDS: {
      if (i == 1) {
        const bands::Band* b = bands::byFreq(bandFreq);
        snprintf(v, cap, "%s", b ? b->adif : L("fora das bandas", "outside bands"));
      } else if (i == 2) {
        const bands::Segment* s = bands::segment(bandFreq);
        snprintf(v, cap, "%s", s ? L(s->pt, s->en) : "\xE2\x80\x94");
      }
      break;
    }
    default: break;
  }
}

static void drawToolMenu() {
  const int RH = 20, y0 = TOP + 3, visible = (BOTTOM - y0) / RH;
  const ScrollRows sr = scrollBegin(toolSel, toolTop, TL_COUNT, 1, RH, y0, BOTTOM);
  for (int i = sr.first; i < sr.last; i++) {
    const int y = sr.y(i);
    hitAdd(0, y, W, RH, HK_ROW, i, &toolSel, HF_DIRECT);
    cv.fillRoundRect(6, y, W - 14, RH - 2, 6, sr.selected(i) ? C_SEL : C_PANEL);
    if (sr.selected(i)) cv.drawRoundRect(6, y, W - 14, RH - 2, 6, C_ACCENT);
    txt(16, y + RH / 2 - 1, toolName(i), C_TEXT, F_BODY, textdatum_t::middle_left);
    if (i == TL_IDTIMER && idRunning && hamcfg::get().idMin) {
      const uint32_t left = hamcfg::get().idMin * 60 - (millis() - idStart) / 1000 % (hamcfg::get().idMin * 60u);
      char cd[12];
      fmtCountdown(int32_t(left), cd, sizeof(cd));
      txt(W - 30, y + RH / 2 - 1, cd, C_GOLD, F_BOLD, textdatum_t::middle_right);
    }
    const int ax = W - 20, ay = y + RH / 2 - 1;  // seta ›
    cv.drawLine(ax, ay - 4, ax + 4, ay, C_FAINT);
    cv.drawLine(ax + 4, ay, ax, ay + 4, C_FAINT);
  }
  scrollEnd(sr);
  drawHint(L("OK|abrir", "OK|open"));
}

static void drawLines(const char* const* lines, int n) {
  const int RH = 15, y0 = TOP + 4, visible = (BOTTOM - y0) / RH;
  if (scroll > n - visible) scroll = n - visible;
  if (scroll < 0) scroll = 0;
  for (int r = 0; r < visible && scroll + r < n; r++) {
    const char* l = lines[scroll + r];
    const char* tab_ = strchr(l, '\t');
    if (tab_) {
      char k[24];
      size_t kn = size_t(tab_ - l);
      if (kn >= sizeof(k)) kn = sizeof(k) - 1;
      memcpy(k, l, kn);
      k[kn] = 0;
      txt(10, y0 + r * RH + 7, k, C_ACCENT, F_BOLD, textdatum_t::middle_left);
      txt(74, y0 + r * RH + 7, tab_ + 1, C_TEXT, F_SMALL, textdatum_t::middle_left);
    } else {
      txt(10, y0 + r * RH + 7, l, C_DIM, F_SMALLB, textdatum_t::middle_left);
    }
  }
  scrollbar(scroll, visible, n, y0, BOTTOM);
  drawHint(L("\xE2\x86\x91\xE2\x86\x93|deslizar;Del|voltar", "\xE2\x86\x91\xE2\x86\x93|scroll;Del|back"));
}

static void drawCtcss() {
  static const float tones[] = {67.0, 69.3, 71.9, 74.4, 77.0, 79.7, 82.5, 85.4, 88.5, 91.5, 94.8, 97.4, 100.0,
                                103.5, 107.2, 110.9, 114.8, 118.8, 123.0, 127.3, 131.8, 136.5, 141.3, 146.2, 151.4,
                                156.7, 159.8, 162.2, 165.5, 167.9, 171.3, 173.8, 177.3, 179.9, 183.5, 186.2, 189.9,
                                192.8, 196.6, 199.5, 203.5, 206.5, 210.7, 218.1, 225.7, 229.1, 233.6, 241.8, 250.3, 254.1};
  const int n = int(sizeof(tones) / sizeof(tones[0]));
  const int cols = 5, cw = (W - 12) / cols, rh = 16;
  for (int i = 0; i < n; i++) {
    const int x = 6 + (i % cols) * cw, y = TOP + 6 + (i / cols) * rh;
    char b[12];
    snprintf(b, sizeof(b), "%.1f", double(tones[i]));
    const bool common = tones[i] == 67.0f || tones[i] == 74.4f || tones[i] == 88.5f || tones[i] == 71.9f ||
                        tones[i] == 82.5f || tones[i] == 141.3f;
    txt(x + cw - 12, y + 7, b, common ? C_GOLD : C_TEXT, common ? F_BOLD : F_BODY, textdatum_t::middle_right);
  }
  txt(W / 2, BOTTOM - 8, L("Hz \xC2\xB7 a dourado: os mais usados em Portugal e nos sat\xC3\xA9lites",
                           "Hz \xC2\xB7 gold: common in Portugal and on satellites"),
      C_FAINT, F_SMALL, textdatum_t::middle_center);
  drawHint(L("Del|voltar", "Del|back"));
}

static void drawQCodes() {
  static const char* const pt[] = {
      "C\xC3\xB3" "digo Q",
      "QRA\tnome da esta\xC3\xA7\xC3\xA3o", "QRG\tfrequ\xC3\xAAncia exacta", "QRK\tinteligibilidade (1\xE2\x80\x93" "5)",
      "QRL\tfrequ\xC3\xAAncia ocupada?", "QRM\tinterfer\xC3\xAAncia (artificial)", "QRN\tru\xC3\xAD" "do (atmosf\xC3\xA9rico)",
      "QRO\taumentar pot\xC3\xAAncia", "QRP\tbaixa pot\xC3\xAAncia", "QRQ\tmais depressa", "QRS\tmais devagar",
      "QRT\tterminar emiss\xC3\xA3o", "QRV\tpronto", "QRX\taguarde", "QRZ\tquem me chama?", "QSB\tdesvanecimento",
      "QSL\tconfirmo", "QSO\tcontacto", "QSY\tmudar de frequ\xC3\xAAncia", "QTH\tlocalidade", "QTR\thora exacta",
      "Alfabeto fon\xC3\xA9tico",
      "A\tAlfa", "B\tBravo", "C\tCharlie", "D\tDelta", "E\tEcho", "F\tFoxtrot", "G\tGolf", "H\tHotel", "I\tIndia",
      "J\tJuliett", "K\tKilo", "L\tLima", "M\tMike", "N\tNovember", "O\tOscar", "P\tPapa", "Q\tQuebec", "R\tRomeo",
      "S\tSierra", "T\tTango", "U\tUniform", "V\tVictor", "W\tWhiskey", "X\tX-ray", "Y\tYankee", "Z\tZulu",
      "RST",
      "R\tlegibilidade 1\xE2\x80\x93" "5", "S\tsinal 1\xE2\x80\x93" "9", "T\ttom (CW) 1\xE2\x80\x93" "9"};
  static const char* const en[] = {
      "Q codes",
      "QRA\tstation name", "QRG\texact frequency", "QRK\treadability (1\xE2\x80\x93" "5)", "QRL\tis the frequency busy?",
      "QRM\tman-made interference", "QRN\tstatic noise", "QRO\tincrease power", "QRP\tlow power", "QRQ\tsend faster",
      "QRS\tsend slower", "QRT\tstop sending", "QRV\tready", "QRX\tstand by", "QRZ\twho is calling me?", "QSB\tfading",
      "QSL\tI confirm", "QSO\tcontact", "QSY\tchange frequency", "QTH\tlocation", "QTR\texact time",
      "Phonetic alphabet",
      "A\tAlfa", "B\tBravo", "C\tCharlie", "D\tDelta", "E\tEcho", "F\tFoxtrot", "G\tGolf", "H\tHotel", "I\tIndia",
      "J\tJuliett", "K\tKilo", "L\tLima", "M\tMike", "N\tNovember", "O\tOscar", "P\tPapa", "Q\tQuebec", "R\tRomeo",
      "S\tSierra", "T\tTango", "U\tUniform", "V\tVictor", "W\tWhiskey", "X\tX-ray", "Y\tYankee", "Z\tZulu",
      "RST",
      "R\treadability 1\xE2\x80\x93" "5", "S\tstrength 1\xE2\x80\x93" "9", "T\ttone (CW) 1\xE2\x80\x93" "9"};
  drawLines(langEn ? en : pt, int(sizeof(pt) / sizeof(pt[0])));
}

static void kochNew() {
  morse::kochGroup(hamcfg::get().kochLevel, 5, rnd32, kochSent, sizeof(kochSent));
  kochTyped[0] = 0;
  kochShow = false;
  if (D.morse) D.morse(kochSent);
}

static void drawKoch() {
  hamcfg::Config& c = hamcfg::get();
  char buf[64];
  card(6, TOP + 4, W - 12, 44, nullptr);
  snprintf(buf, sizeof(buf), "%s %d \xC2\xB7 %d/%d WPM \xC2\xB7 %u Hz", L("N\xC3\xADvel", "Level"), c.kochLevel, c.wpm, c.fwpm,
           c.toneHz);
  txt(14, TOP + 15, buf, C_TEXT, F_BOLD, textdatum_t::middle_left);
  char letters[48];
  snprintf(letters, sizeof(letters), "%.*s", c.kochLevel, morse::KOCH);
  txt(14, TOP + 34, letters, C_GOLD, F_BOLD, textdatum_t::middle_left);
  // o que se escreveu
  card(6, TOP + 54, W - 12, 70, L("O que ouviu", "What you heard"));
  txt(16, TOP + 84, kochTyped[0] ? kochTyped : "_", C_TEXT, F_BIG, textdatum_t::middle_left);
  if (kochShow) {
    const int ok = morse::score(kochSent, kochTyped);
    txt(W - 16, TOP + 74, kochSent, ok == 5 ? C_ACCENT : C_ORANGE, F_TITLE, textdatum_t::middle_right);
    snprintf(buf, sizeof(buf), "%d/5", ok);
    txt(W - 16, TOP + 96, buf, ok == 5 ? C_ACCENT : C_ORANGE, F_BOLD, textdatum_t::middle_right);
  }
  if (kochTotal) {
    const int pct = kochOk * 100 / kochTotal;
    snprintf(buf, sizeof(buf), "%s %d%% (%d/%d)%s", L("Acertos", "Score"), pct, kochOk, kochTotal,
             pct >= 90 && kochTotal >= 50 ? L(" \xE2\x80\x94 pode subir de n\xC3\xADvel", " \xE2\x80\x94 ready for next level") : "");
    txt(14, TOP + 136, buf, pct >= 90 ? C_ACCENT : C_DIM, F_SMALL, textdatum_t::middle_left);
  }
  txt(14, TOP + 152, L("Ou\xC3\xA7" "a o grupo e escreva as 5 letras.", "Listen to the group and type the 5 letters."), C_FAINT,
      F_SMALL, textdatum_t::middle_left);
  drawHint(L("Enter|novo/ver;Espa\xC3\xA7o|repetir;\xE2\x86\x90\xE2\x86\x92|n\xC3\xADvel;Del|voltar",
             "Enter|new/check;Space|repeat;\xE2\x86\x90\xE2\x86\x92|level;Del|back"));
}

static void handleKoch(const InputEvent& ev) {
  hamcfg::Config& c = hamcfg::get();
  if (ev.kind == IN_LEFT || ev.kind == IN_RIGHT) {
    int l = c.kochLevel + (ev.kind == IN_RIGHT ? 1 : -1);
    const int max = int(strlen(morse::KOCH));
    c.kochLevel = uint8_t(l < 2 ? 2 : l > max ? max : l);
    kochOk = kochTotal = 0;
    D.saveCfg();
    return;
  }
  if (ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) {
    if (kochSent[0] && !kochShow && kochTyped[0]) {
      kochShow = true;
      kochOk += morse::score(kochSent, kochTyped);
      kochTotal += 5;
    } else {
      kochNew();
    }
    return;
  }
  if (ev.kind != IN_KEY) return;
  if (ev.key == ' ') { if (kochSent[0] && D.morse) D.morse(kochSent); return; }
  if (ev.key == 0x08) { backspaceUtf8(kochTyped); return; }
  if (!kochShow) appendKey(kochTyped, sizeof(kochTyped), char(toupper((unsigned char)ev.key)), 5);
}

static void drawCwTx() {
  hamcfg::Config& c = hamcfg::get();
  char buf[64];
  card(6, TOP + 4, W - 12, 92, L("Texto", "Text"));
  char lines[4][120];
  const int n = wrap(cwText, W - 32, lines, 4, F_BOLD);
  for (int i = 0; i < n; i++) txt(14, TOP + 28 + i * 16, lines[i], C_TEXT, F_BOLD, textdatum_t::middle_left);
  const int lx = n ? 14 + txtW(lines[n - 1], F_BOLD) : 14;
  cv.fillRect(lx + 2, TOP + 22 + (n ? n - 1 : 0) * 16, 2, 12, C_ACCENT);
  snprintf(buf, sizeof(buf), "%d/%d WPM \xC2\xB7 %u Hz \xC2\xB7 %s", c.wpm, c.fwpm, c.toneHz,
           D.morseBusy && D.morseBusy() ? L("a tocar\xE2\x80\xA6", "playing\xE2\x80\xA6") : "");
  txt(14, TOP + 110, buf, C_DIM, F_SMALL, textdatum_t::middle_left);
  // o Morse do texto (para ver)
  char codes[200] = "";
  for (const char* p = cwText; *p && strlen(codes) < 180; p++) {
    const char* m = morse::code(*p);
    const size_t l = strlen(codes);
    snprintf(codes + l, sizeof(codes) - l, "%s ", *p == ' ' ? "/" : m ? m : "");
  }
  char cl[3][120];
  const int k = wrap(codes, W - 28, cl, 3, F_SMALL);
  for (int i = 0; i < k; i++) txt(14, TOP + 128 + i * 13, cl[i], C_FAINT, F_SMALL, textdatum_t::middle_left);
  drawHint(L("Enter|tocar/parar;Del|apagar (vazio: voltar)", "Enter|play/stop;Del|delete (empty: back)"));
}

static void drawIdTimer() {
  hamcfg::Config& c = hamcfg::get();
  char buf[48];
  const uint32_t period = uint32_t(c.idMin ? c.idMin : 10) * 60;
  const uint32_t el = idRunning ? (millis() - idStart) / 1000 : 0;
  const uint32_t left = period - el % period;
  fmtCountdown(int32_t(left), buf, sizeof(buf));
  txt(W / 2, TOP + 60, buf, idRunning ? C_TEXT : C_FAINT, F_BIG, textdatum_t::middle_center);
  snprintf(buf, sizeof(buf), "%s %u min \xC2\xB7 %s", L("Identificar a cada", "Identify every"), c.idMin,
           idRunning ? L("a contar", "running") : L("parado", "stopped"));
  txt(W / 2, TOP + 96, buf, C_DIM, F_BODY, textdatum_t::middle_center);
  if (c.call[0]) {
    snprintf(buf, sizeof(buf), "%s", c.call);
    txt(W / 2, TOP + 122, buf, C_GOLD, F_TITLE, textdatum_t::middle_center);
  }
  txt(W / 2, TOP + 150, L("Apita quando for altura de dizer o indicativo.", "Beeps when it is time to say your call."),
      C_FAINT, F_SMALL, textdatum_t::middle_center);
  drawHint(L("Enter|iniciar/parar;R|recome\xC3\xA7" "ar;\xE2\x86\x90\xE2\x86\x92|min;Del|voltar",
             "Enter|start/stop;R|restart;\xE2\x86\x90\xE2\x86\x92|minutes;Del|back"));
}

static void drawTools() {
  switch (tool) {
    case -1: drawToolMenu(); return;
    case TL_CTCSS: drawCtcss(); return;
    case TL_QCODE: drawQCodes(); return;
    case TL_KOCH: drawKoch(); return;
    case TL_CWTX: drawCwTx(); return;
    case TL_IDTIMER: drawIdTimer(); return;
    default: {
      static CalcRow (&rows)[16] = psram::cold<CalcRow[16]>();
      const int n = calcRows(rows);
      if (calcSel >= n) calcSel = 0;
      drawFieldList(n, calcSel, calcTop, calcGet, BOTTOM);
      drawHint(editing ? L("Enter|confirmar;Del|apagar", "Enter|confirm;Del|delete")
                       : L("\xE2\x86\x90\xE2\x86\x92|mudar;OK|escrever;Del|voltar", "\xE2\x86\x90\xE2\x86\x92|change;OK|type;Del|back"));
    }
  }
}

static void openTool(int t) {
  tool = t;
  calcTop = 0;
  scroll = 0;
  editing = false;
  static CalcRow (&rows)[16] = psram::cold<CalcRow[16]>();
  const int n = (t <= TL_BANDS) ? calcRows(rows) : 0;
  calcSel = 0;
  for (int i = 0; i < n; i++)
    if (rows[i].type != FT_HEADER) { calcSel = i; break; }
}

static void handleTools(const InputEvent& ev) {
  if (tool < 0) {
    if (ev.kind == IN_UP) { if (toolSel > 0) toolSel--; return; }
    if (ev.kind == IN_DOWN) { if (toolSel + 1 < TL_COUNT) toolSel++; return; }
    if (ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) openTool(toolSel);
    return;
  }
  const bool back = ev.kind == IN_KEY && ev.key == 0x08;
  switch (tool) {
    case TL_CTCSS:
      if (back) tool = -1;
      return;
    case TL_QCODE:
      if (back) tool = -1;
      else if (ev.kind == IN_UP) scroll -= 3;
      else if (ev.kind == IN_DOWN) scroll += 3;
      return;
    case TL_KOCH:
      if (back && !kochTyped[0]) { tool = -1; if (D.morseStop) D.morseStop(); }
      else handleKoch(ev);
      return;
    case TL_CWTX:
      if (back) {
        if (!cwText[0]) tool = -1;
        else backspaceUtf8(cwText);
        return;
      }
      if (ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) {
        if (D.morseBusy && D.morseBusy()) { if (D.morseStop) D.morseStop(); }
        else if (D.morse) D.morse(cwText);
        return;
      }
      if (ev.kind == IN_KEY) appendKey(cwText, sizeof(cwText), char(toupper((unsigned char)ev.key)), sizeof(cwText) - 1);
      return;
    case TL_IDTIMER: {
      hamcfg::Config& c = hamcfg::get();
      if (back) { tool = -1; return; }
      if (ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) { idRunning = !idRunning; idStart = millis(); return; }
      if (ev.kind == IN_KEY && (ev.key == 'r' || ev.key == 'R')) { idStart = millis(); idRunning = true; return; }
      if (ev.kind == IN_LEFT || ev.kind == IN_RIGHT) {
        int m = c.idMin + (ev.kind == IN_RIGHT ? 1 : -1);
        c.idMin = uint8_t(m < 1 ? 1 : m > 60 ? 60 : m);
        D.saveCfg();
      }
      return;
    }
    default: break;
  }
  // calculadoras
  static CalcRow (&rows)[16] = psram::cold<CalcRow[16]>();
  const int n = calcRows(rows);
  if (editing) {
    if (ev.kind == IN_KEY && ev.key == '\r') {
      editing = false;
      const CalcRow& r = rows[calcSel];
      if (r.v && editBuf[0]) {
        for (char* p = editBuf; *p; p++) if (*p == ',') *p = '.';
        double v = atof(editBuf);
        *r.v = v < r.lo ? r.lo : v > r.hi ? r.hi : v;
      }
    } else if (back) backspaceUtf8(editBuf);
    else if (ev.kind == IN_KEY && ((ev.key >= '0' && ev.key <= '9') || ev.key == '.' || ev.key == ',' || ev.key == '-'))
      appendKey(editBuf, sizeof(editBuf), ev.key, 12);
    return;
  }
  if (back) { tool = -1; return; }
  auto step = [&](int d) {
    int k = calcSel;
    do { k += d; } while (k >= 0 && k < n && (rows[k].type == FT_HEADER || rows[k].type == FT_INFO));
    if (k >= 0 && k < n) calcSel = k;
  };
  if (ev.kind == IN_UP) { step(-1); return; }
  if (ev.kind == IN_DOWN) { step(1); return; }
  const CalcRow& r = rows[calcSel];
  if (ev.kind == IN_LEFT || ev.kind == IN_RIGHT) {
    const int d = ev.kind == IN_RIGHT ? 1 : -1;
    if (r.type == FT_ENUM) {
      int nc;
      calc::coaxTable(nc);
      cCoax = (cCoax + d + nc) % nc;
    } else if (r.v) {
      double v = *r.v + d * r.step;
      *r.v = v < r.lo ? r.lo : v > r.hi ? r.hi : v;
    }
    return;
  }
  if ((ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) && r.v) {
    editing = true;
    editBuf[0] = 0;
    return;
  }
  // escrever directamente um número começa a edição
  if (ev.kind == IN_KEY && r.v && ((ev.key >= '0' && ev.key <= '9') || ev.key == '.')) {
    editing = true;
    editBuf[0] = 0;
    appendKey(editBuf, sizeof(editBuf), ev.key, 12);
  }
}

static void idTimerTick() {
  if (!idRunning || !hamcfg::get().idMin) return;
  static uint32_t lastPeriod = 0;
  const uint32_t period = (millis() - idStart) / 1000 / (uint32_t(hamcfg::get().idMin) * 60);
  if (period != lastPeriod) {
    lastPeriod = period;
    if (period > 0) {
      char t[48];
      snprintf(t, sizeof(t), "%s %s", L("Identifique-se:", "Identify:"), hamcfg::get().call);
      toast(t);
      if (D.alert) D.alert();
    }
  }
}

// ── Configuração ────────────────────────────────────────────────────────────
enum CfgField {
  CF_H_ST, CF_CALL, CF_LOC, CF_GPS, CF_ALT,
  CF_H_WIFI, CF_SSID, CF_PASS, CF_WSTATE, CF_WCONNECT,
  CF_H_UPD, CF_U_TLE, CF_U_RPT, CF_U_SOLAR, CF_U_TIME,
  CF_H_SRV, CF_QRZKEY, CF_QRZSEND, CF_CLUSTER, CF_CPORT,
  CF_H_SAT, CF_MINEL, CF_ALARM, CF_ALL,
  CF_H_LOG, CF_POWER, CF_MYREF, CF_CONTEST, CF_CPOWER, CF_CSTART, CF_CEXPORT,
  CF_H_CW, CF_WPM, CF_FWPM, CF_TONE, CF_IDMIN,
  CF_H_SND, CF_SND, CF_VOL,
  CF_H_SYS, CF_LANG, CF_THEME, CF_TZ, CF_DST, CF_BRIGHT, CF_SCREEN, CF_TOUCH, CF_REBOOT, CF_LAUNCHER,
  CF_H_ABOUT, CF_NOTE_FIRST, CF_NOTE_LAST = CF_NOTE_FIRST + NOTE_LINES - 1,
  CF_COUNT
};
static int cfgSel = 1, cfgTop = 0;

static const char* powerName(uint8_t p) {
  static const char* n[] = {"HIGH", "LOW", "QRP"};
  return n[p % 3];
}

static void cfgGet(int i, FieldView& fv) {
  hamcfg::Config& c = hamcfg::get();
  fv.value[0] = 0;
  fv.type = FT_ENUM;
  auto yes = [&](bool b) { fv.type = FT_BOOL; snprintf(fv.value, sizeof(fv.value), "%s", b ? L("sim", "on") : L("n\xC3\xA3o", "off")); };
  auto lab = [&](const char* pt, const char* en) { snprintf(fv.label, sizeof(fv.label), "%s", L(pt, en)); };
  auto num = [&](long v, const char* suffix = "") { fv.type = FT_NUM; snprintf(fv.value, sizeof(fv.value), "%ld%s", v, suffix); };
  auto text = [&](const char* v, bool secret = false) {
    fv.type = FT_TEXT;
    if (!v[0]) snprintf(fv.value, sizeof(fv.value), "%s", L("(vazio)", "(empty)"));
    else if (secret) {
      const size_t n = strlen(v);
      snprintf(fv.value, sizeof(fv.value), "%.*s\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2", n > 8 ? 2 : 0, v);
    } else snprintf(fv.value, sizeof(fv.value), "%s", v);
  };
  if (i == CF_H_ABOUT) { fv.type = FT_HEADER; lab("Aviso", "Notice"); return; }
  if (i >= CF_NOTE_FIRST && i <= CF_NOTE_LAST) { noteGet(i - CF_NOTE_FIRST, fv); return; }
  switch (i) {
    case CF_H_ST: fv.type = FT_HEADER; lab("Esta\xC3\xA7\xC3\xA3o", "Station"); break;
    case CF_CALL: lab("Indicativo", "Callsign"); text(c.call); break;
    case CF_LOC: lab("Locator (sem GPS)", "Locator (no GPS)"); text(c.locator); break;
    case CF_GPS: lab("Usar o GPS", "Use GPS"); yes(c.useGps); break;
    case CF_ALT: lab("  Altitude sem GPS (m)", "  Altitude without GPS (m)"); num(c.altM); break;
    case CF_H_WIFI: fv.type = FT_HEADER; lab("Wi-Fi (comum \xC3\xA0s apps)", "Wi-Fi (shared by the apps)"); break;
    case CF_SSID: lab("Rede", "Network"); text(c.ssid); break;
    case CF_PASS: lab("Palavra-passe", "Password"); text(c.pass, true); break;
    case CF_WSTATE: fv.type = FT_INFO; lab("  Estado", "  Status");
      if (D.wifiInfo) D.wifiInfo(fv.value, sizeof(fv.value));
      break;
    case CF_WCONNECT: fv.type = FT_ACTION; lab("Ligar e acertar a hora", "Connect and set the time"); break;
    case CF_H_UPD: fv.type = FT_HEADER; lab("Actualizar pela Internet", "Update from the Internet"); break;
    case CF_U_TLE: {
      fv.type = FT_ACTION;
      lab("TLE dos sat\xC3\xA9lites (Celestrak)", "Satellite TLE (Celestrak)");
      const double age = D.sats->newestTleAgeDays(platform::epoch());
      if (D.sats->count() && age >= 0) snprintf(fv.value, sizeof(fv.value), "%d \xC2\xB7 %.0f d", D.sats->count(), age);
      break;
    }
    case CF_U_RPT: fv.type = FT_ACTION; lab("Repetidores (REP)", "Repeaters (REP)");
      snprintf(fv.value, sizeof(fv.value), "%d", D.rptCount ? D.rptCount() : 0); break;
    case CF_U_SOLAR: fv.type = FT_ACTION; lab("Propaga\xC3\xA7\xC3\xA3o (hamqsl)", "Propagation (hamqsl)"); break;
    case CF_U_TIME: fv.type = FT_ACTION; lab("Hora (NTP)", "Time (NTP)"); break;
    case CF_H_SRV: fv.type = FT_HEADER; lab("QRZ e DX cluster", "QRZ and DX cluster"); break;
    case CF_QRZKEY: lab("Chave da API do QRZ", "QRZ API key"); text(c.qrzKey, true); break;
    case CF_QRZSEND: fv.type = FT_ACTION; lab("Enviar QSOs ao QRZ", "Send QSOs to QRZ");
      snprintf(fv.value, sizeof(fv.value), "%d %s", D.log->pendingQrz(), L("por enviar", "pending")); break;
    case CF_CLUSTER: lab("Cluster", "Cluster"); text(c.cluster); break;
    case CF_CPORT: lab("  Porta", "  Port"); num(c.clusterPort); break;
    case CF_H_SAT: fv.type = FT_HEADER; lab("Sat\xC3\xA9lites", "Satellites"); break;
    case CF_MINEL: lab("Eleva\xC3\xA7\xC3\xA3o m\xC3\xADnima (\xC2\xB0)", "Minimum elevation (\xC2\xB0)"); num(c.minEl); break;
    case CF_ALARM: lab("Aviso antes do AOS (min)", "Alert before AOS (min)"); num(c.alarmMin); break;
    case CF_ALL: lab("Todos os sat\xC3\xA9lites do TLE", "All satellites in the TLE"); yes(c.allSats); break;
    case CF_H_LOG: fv.type = FT_HEADER; lab("Registo e concursos", "Log and contests"); break;
    case CF_POWER: lab("Pot\xC3\xAAncia (W)", "Power (W)"); num(c.powerW); break;
    case CF_MYREF: lab("Minha ref. POTA/SOTA", "My POTA/SOTA ref."); text(c.myRef); break;
    case CF_CONTEST: lab("Concurso (Cabrillo)", "Contest (Cabrillo)"); text(c.contest); break;
    case CF_CPOWER: lab("  Categoria de pot\xC3\xAAncia", "  Power category"); snprintf(fv.value, sizeof(fv.value), "%s", powerName(c.contestPower)); break;
    case CF_CSTART: {
      fv.type = FT_ACTION;
      lab(contestOn() ? "Terminar o concurso" : "Iniciar o concurso", contestOn() ? "End the contest" : "Start the contest");
      if (contestOn()) {
        char t[16];
        fmtUtc(c.contestStart, t, sizeof(t), "%d/%m %H:%M");
        snprintf(fv.value, sizeof(fv.value), "%s \xC2\xB7 %d QSO", t, D.log->countSince(c.contestStart));
      }
      break;
    }
    case CF_CEXPORT: fv.type = FT_ACTION; lab("Exportar Cabrillo", "Export Cabrillo");
      snprintf(fv.value, sizeof(fv.value), "%s", "concurso.log"); break;
    case CF_H_CW: fv.type = FT_HEADER; lab("CW", "CW"); break;
    case CF_WPM: lab("Velocidade (WPM)", "Speed (WPM)"); num(c.wpm); break;
    case CF_FWPM: lab("  Efectiva (Farnsworth)", "  Effective (Farnsworth)"); num(c.fwpm); break;
    case CF_TONE: lab("  Tom (Hz)", "  Tone (Hz)"); num(c.toneHz); break;
    case CF_IDMIN: lab("Temporizador de identifica\xC3\xA7\xC3\xA3o (min)", "ID timer (min)"); num(c.idMin); break;
    case CF_H_SND: fv.type = FT_HEADER; lab("Som", "Sound"); break;
    case CF_SND: lab("Avisos sonoros", "Sound alerts"); yes(sound::settings().on); break;
    case CF_VOL: lab("  Volume", "  Volume"); num(sound::settings().volume, " / 10"); break;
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

static void cfgCommitEdit() {
  hamcfg::Config& c = hamcfg::get();
  switch (cfgSel) {
    case CF_CALL: snprintf(c.call, sizeof(c.call), "%s", editBuf); hamlog::upper(c.call); break;
    case CF_LOC:
      if (editBuf[0] && !loc::valid(editBuf)) { toast(L("Locator inv\xC3\xA1lido", "Invalid locator")); return; }
      snprintf(c.locator, sizeof(c.locator), "%s", editBuf);
      break;
    case CF_SSID:  // a rede é comum a todas as apps (o mapa online usa-a)
      snprintf(c.ssid, sizeof(c.ssid), "%s", editBuf);
      snprintf(tilenet::prefs().ssid, sizeof(tilenet::prefs().ssid), "%s", editBuf);
      tilenet::savePrefs();
      break;
    case CF_PASS:
      snprintf(c.pass, sizeof(c.pass), "%s", editBuf);
      snprintf(tilenet::prefs().pass, sizeof(tilenet::prefs().pass), "%s", editBuf);
      tilenet::savePrefs();
      break;
    case CF_QRZKEY: snprintf(c.qrzKey, sizeof(c.qrzKey), "%s", editBuf); break;
    case CF_CLUSTER: snprintf(c.cluster, sizeof(c.cluster), "%s", editBuf); break;
    case CF_MYREF: snprintf(c.myRef, sizeof(c.myRef), "%s", editBuf); hamlog::upper(c.myRef); break;
    case CF_CONTEST: snprintf(c.contest, sizeof(c.contest), "%s", editBuf); hamlog::upper(c.contest); break;
    default: return;
  }
  D.saveCfg();
}

static void handleConfig(const InputEvent& ev) {
  hamcfg::Config& c = hamcfg::get();
  if (editing) {
    if (ev.kind == IN_KEY && ev.key == '\r') { editing = false; cfgCommitEdit(); }
    else if (ev.kind == IN_KEY && ev.key == 0x08) backspaceUtf8(editBuf);
    else if (ev.kind == IN_KEY) appendKey(editBuf, sizeof(editBuf), ev.key, 63);
    else if (ev.kind == IN_CLICK) cycleAccent(editBuf, sizeof(editBuf));
    return;
  }
  { FieldView af; cfgGet(cfgSel, af); if (adjustFilter(ev, af.type)) return; }
  FieldView fv;
  auto step = [&](int dir) {
    int k = cfgSel;
    do { k += dir; } while (k > 0 && k < CF_COUNT && (cfgGet(k, fv), fv.type == FT_HEADER));
    if (k >= 1 && k < CF_COUNT) cfgSel = k;
  };
  if (ev.kind == IN_UP) { step(-1); return; }
  if (ev.kind == IN_DOWN) { step(1); return; }
  const bool click = ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r');
  const int delta = ev.kind == IN_RIGHT ? 1 : ev.kind == IN_LEFT ? -1 : (click ? 1 : 0);
  if (!delta && !click) return;
  if (cfgSel >= CF_H_ABOUT) return;  // o aviso é só texto
  char msg[64];
  cfgGet(cfgSel, fv);
  if (fv.type == FT_TEXT) {
    if (!click) return;
    editing = true;
    const char* cur = cfgSel == CF_CALL ? c.call : cfgSel == CF_LOC ? c.locator : cfgSel == CF_SSID ? c.ssid
                      : cfgSel == CF_PASS ? "" : cfgSel == CF_QRZKEY ? "" : cfgSel == CF_CLUSTER ? c.cluster
                      : cfgSel == CF_MYREF ? c.myRef : c.contest;
    snprintf(editBuf, sizeof(editBuf), "%s", cur);
    return;
  }
  switch (cfgSel) {
    case CF_GPS: c.useGps = !c.useGps; break;
    case CF_ALT: clampAdd(c.altM, delta * 10, -400, 9000); break;
    case CF_WCONNECT:
      if (!click) return;
      busy(L("A ligar ao Wi-Fi\xE2\x80\xA6", "Connecting to Wi-Fi\xE2\x80\xA6"));
      D.wifiConnect(msg, sizeof(msg));
      toast(msg);
      return;
    case CF_U_TLE: if (!click) return; netAction(UPD_TLE, L("A descarregar TLE\xE2\x80\xA6", "Downloading TLE\xE2\x80\xA6")); return;
    case CF_U_RPT: if (!click) return; netAction(UPD_RPT, L("A descarregar repetidores\xE2\x80\xA6", "Downloading repeaters\xE2\x80\xA6")); return;
    case CF_U_SOLAR: if (!click) return; netAction(UPD_SOLAR, L("A descarregar propaga\xC3\xA7\xC3\xA3o\xE2\x80\xA6", "Downloading propagation\xE2\x80\xA6")); return;
    case CF_U_TIME: if (!click) return; netAction(UPD_TIME, L("A acertar a hora\xE2\x80\xA6", "Setting the time\xE2\x80\xA6")); return;
    case CF_QRZSEND:
      if (!click) return;
      busy(L("A enviar para o QRZ\xE2\x80\xA6", "Sending to QRZ\xE2\x80\xA6"));
      D.qrzUpload(msg, sizeof(msg));
      toast(msg);
      return;
    case CF_CPORT: clampAdd(c.clusterPort, delta, 1, 65535); break;
    case CF_MINEL: clampAdd(c.minEl, delta, 0, 60); D.sats->setMinEl(c.minEl); break;
    case CF_ALARM: clampAdd(c.alarmMin, delta, 0, 30); break;
    case CF_ALL: c.allSats = !c.allSats; D.sats->setAll(c.allSats); break;
    case CF_POWER: clampAdd(c.powerW, delta * (c.powerW >= 100 ? 10 : c.powerW >= 10 ? 5 : 1), 1, 2000); break;
    case CF_CPOWER: c.contestPower = uint8_t((c.contestPower + 3 + delta) % 3); break;
    case CF_CSTART:
      if (!click) return;
      if (contestOn()) {
        c.contestEnd = platform::epoch() ? platform::epoch() : c.contestStart + 1;
        toast(L("Concurso terminado (pode exportar)", "Contest ended (you can export)"));
      } else if (!platform::epoch()) {
        toast(L("Sem hora (GPS ou Wi-Fi)", "No time (GPS or Wi-Fi)"));
        return;
      } else {
        c.contestStart = platform::epoch();
        c.contestEnd = 0;
        toast(L("Concurso iniciado: n.\xC2\xBA 001", "Contest started: #001"));
      }
      break;
    case CF_CEXPORT:
      if (!click) return;
      D.exportCabrillo(msg, sizeof(msg));
      toast(msg);
      return;
    case CF_WPM: clampAdd(c.wpm, delta, 5, 40); if (c.fwpm > c.wpm) c.fwpm = c.wpm; break;
    case CF_FWPM: clampAdd(c.fwpm, delta, 5, c.wpm); break;
    case CF_TONE: clampAdd(c.toneHz, delta * 50, 300, 1200); break;
    case CF_IDMIN: clampAdd(c.idMin, delta, 0, 60); break;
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
    case CF_LANG: c.lang = !c.lang; break;
    case CF_THEME: c.theme = c.theme ? 0 : 1; break;
    case CF_TZ: clampAdd(c.tzMin, delta * 30, -720, 840); break;
    case CF_DST: c.euDst = !c.euDst; break;
    case CF_BRIGHT: clampAdd(c.brightness, delta, 1, 16); backlightSet(c.brightness); break;
    case CF_SCREEN: clampAdd(c.screenOffS, delta * 30, 0, 3600); break;
    case CF_TOUCH: if (D.setTouch) D.setTouch(!(D.touchEnabled && D.touchEnabled())); return;
    case CF_REBOOT: if (!click) return; D.reboot(); return;
    case CF_LAUNCHER:
      if (!click) return;
      if (!D.rebootToLauncher()) toast(L("Launcher n\xC3\xA3o encontrado", "Launcher not found"));
      return;
    default: return;
  }
  D.saveCfg();
}

static void drawConfig() {
  drawFieldList(CF_COUNT, cfgSel, cfgTop, cfgGet, BOTTOM);
  drawHint(editing ? L("Enter|confirmar;Del|apagar;OK|acento", "Enter|confirm;Del|delete;OK|accent")
           : adjusting ? L("\xE2\x86\x90\xE2\x86\x92|mudar;OK|confirmar", "\xE2\x86\x90\xE2\x86\x92|change;OK|done")
           : L("OK|mudar/editar;fica guardado logo", "OK|change/edit;saved at once"));
}

// ── ciclo ───────────────────────────────────────────────────────────────────
// Separadores onde as letras e os algarismos são texto (não mudam de separador).
static bool textEntryActive() {
  if (editing || targetEdit) return true;
  if (tab == T_LOG && !logList && !logDetail) return true;
  if (tab == T_TOOLS && (tool == TL_KOCH || tool == TL_CWTX)) return true;
  return false;
}

static bool arrowsChangeValues() {
  if (editing) return true;
  switch (tab) {
    case T_SAT: return satDetail;
    case T_LOG: return !logList && !logDetail && (logSel == LF_MODE || logSel == LF_FREQ);
    case T_RPT: return rptDetail;
    case T_TOOLS: return tool >= 0;
    case T_CONFIG: return adjusting || touchAdjust;  // só depois de OK (modo de ajuste)
    default: return false;
  }
}

static void setTab(int t) {
  adjusting = false;
  tab = Tab(t);
  satDetail = rptDetail = logDetail = false;
  targetEdit = false;
  editing = false;
  dirty = true;
}

static void goBack() {
  if (adjusting) { adjusting = false; dirty = true; return; }
  if (editing) editing = false;
  else if (targetEdit) targetEdit = false;
  else if (tab == T_SAT) satDetail = false;
  else if (tab == T_RPT) rptDetail = false;
  else if (tab == T_LOG) { if (logDetail) logDetail = false; else logList = false; }
  else if (tab == T_TOOLS) { tool = -1; if (D.morseStop) D.morseStop(); }
  dirty = true;
}

void handle(const InputEvent& ev) {
  if (ev.kind == IN_NONE) return;
  noteUiInput();
  langEn = hamcfg::get().lang;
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
    backlightSet(hamcfg::get().brightness);
    dirty = true;
    return;
  }
  dirty = true;
  tabGrid = false;
  if (helpOpen) { helpOpen = false; return; }  // a ajuda de teclas fecha com qualquer tecla
  if (ev.kind == IN_KEY && ev.key == '?' && !textEntryActive()) { helpOpen = true; return; }
  if (scrollWake(ev)) return;  // lista rolada com o dedo: primeiro volta a escolha
  if ((ev.kind == IN_LEFT || ev.kind == IN_RIGHT) && !arrowsChangeValues()) {
    const int nt = tab + (ev.kind == IN_RIGHT ? 1 : -1);  // sem dar a volta: pára no primeiro e no último
    if (nt >= 0 && nt < T_COUNT) setTab(nt);
    return;
  }
  if (ev.kind == IN_KEY && ev.key >= '1' && ev.key <= '8' && !textEntryActive() &&
      !(tab == T_TOOLS && tool >= 0 && tool <= TL_BANDS) && !(tab == T_CONFIG && editing)) {
    setTab(ev.key - '1');
    return;
  }
  switch (tab) {
    case T_POS: handlePos(ev); break;
    case T_SAT: handleSat(ev); break;
    case T_SUN: handleSun(ev); break;
    case T_LOG: handleLog(ev); break;
    case T_RPT: handleRpt(ev); break;
    case T_DX: handleDx(ev); break;
    case T_TOOLS: handleTools(ev); break;
    case T_CONFIG: handleConfig(ev); break;
    default: break;
  }
}

static const TouchHooks touchHooks = {
    handle, setTab, goBack, [] { return false; }, [](int) {}, [](int, int) {}, nullptr,
};

void touch(uint8_t n, const int16_t* xs, const int16_t* ys) {
  langEn = hamcfg::get().lang;
  if (!screenOn || locked) {  // travado: o ecrã tátil não faz nada (só o clique do trackball)
    gestures = GestureDetector();
    return;
  }
  if (touchFeed(touchHooks, millis(), n, xs, ys)) dirty = true;
}

static uint32_t seenLog = 0, seenSats = 0, seenSpots = 0, lastSec = 0;

bool animating() { return uiAnim; }

void loop() {
  const uint32_t now = millis();
  const hamcfg::Config& c = hamcfg::get();
  langEn = c.lang;
  if (useTheme(c.theme)) dirty = true;
  if (screenOn && !locked && c.screenOffS && now - input::lastActivityMs() > c.screenOffS * 1000UL &&
      !(tab == T_SAT && satDetail)) {  // a seguir um satélite o ecrã fica ligado
    lockNow();  // o repouso também trava
  }
  if (touchTick(touchHooks, now)) dirty = true;
  const uint32_t ep = platform::epoch();
  satAlarms(ep);
  idTimerTick();
  if (D.log->version() != seenLog) { seenLog = D.log->version(); dirty = true; }
  if (D.sats->version() != seenSats) { seenSats = D.sats->version(); dirty = true; }
  if (D.spots->version() != seenSpots) { seenSpots = D.spots->version(); if (tab == T_DX) dirty = true; }
  if (ep != lastSec && (tab == T_POS || tab == T_LOG || (tab == T_SAT) || (tab == T_TOOLS && tool == TL_IDTIMER))) {
    lastSec = ep;
    dirty = true;
  }
  if (toastText[0] && now > toastUntil) { toastText[0] = 0; dirty = true; }
  if (locked && screenOn && now - lockedWakeMs > 8000) {  // espreitar travado: 8 s e apaga
    screenOn = false;
    backlightSet(0);
  }
  if (!screenOn) return;
  if (!frameDue(now, lastDraw, dirty)) return;
  dirty = false;
  lastDraw = now;
  cv.fillScreen(C_BG);
  hitReset();
  touchUi = D.touchEnabled && D.touchEnabled();
  switch (tab) {
    case T_POS: drawPos(); break;
    case T_SAT: if (satDetail) drawSatDetail(); else drawSatList(); break;
    case T_SUN: drawSun(); break;
    case T_LOG: if (logDetail) drawLogDetail(); else if (logList) drawLogList(); else drawLogForm(); break;
    case T_RPT: if (rptDetail) drawRptDetail(); else drawRptList(); break;
    case T_DX: drawDx(); break;
    case T_TOOLS: drawTools(); break;
    case T_CONFIG: drawConfig(); break;
    default: break;
  }
  TopBarInfo tb;
  tb.title = tabName(tab);
  tb.tab = tab;
  tb.tabs = T_COUNT;
  static const uint8_t ICONS[T_COUNT] = {TI_TARGET, TI_SAT, TI_SUN, TI_BOOK, TI_TOWER, TI_GLOBE, TI_TOOLS, TI_GEAR};
  navIcons = ICONS;
  tb.back = (tab == T_SAT && satDetail) || (tab == T_RPT && rptDetail) || (tab == T_LOG && (logList || logDetail)) ||
            (tab == T_TOOLS && tool >= 0);
  if (D.wifiUp && D.wifiUp()) { tb.alert = "WiFi"; tb.alertColor = C_BLUE; }
  if (idRunning) { tb.alert = "ID"; tb.alertColor = C_GOLD; }
  drawTopBar(tb);
  if (tabGrid) drawTabGrid(T_COUNT, tab, tabName);
  drawToast();
  present();
}

void splash(const char* line) {
  langEn = hamcfg::get().lang;
  ui::splash(BOOT_RADIO, FIELDDECK_VERSION, line);
}

void splashWait(uint32_t ms) { bootWait(ms); }
void splashDone() { bootDone(); }
void splashRedraw() { bootRedraw(); }

void begin(const HamDeps& deps) {
  D = deps;
  langEn = hamcfg::get().lang;
  formReset(false);
  useTheme(hamcfg::get().theme);
  initDisplay(hamcfg::get().brightness);
}

}  // namespace ui
