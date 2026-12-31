// ui_voice.cpp — os ecrãs do FieldDeck Voz no T-Deck.
//
// Separadores (← → ou 1–4): Falar · Mensagens · Tempo no ar · Configuração.
// Falar: segurar o trackball (ou o botão no ecrã) fala; largar envia. Espaço
// começa e acaba sem ter de segurar.
#include "voice/ui_voice.h"

#include "voice/voice_config.h"
#include "ui/kit.h"

namespace ui {

static VoiceDeps D;

enum Tab : uint8_t { T_TALK, T_MSGS, T_MAP, T_AIR, T_CONFIG, T_COUNT };
static const char* tabName(int t) {
  static const char* pt[] = {"Falar", "Mensagens", "Mapa", "Tempo no ar", "Configura\xC3\xA7\xC3\xA3o"};
  static const char* en[] = {"Talk", "Messages", "Map", "Airtime", "Settings"};
  return (langEn ? en : pt)[t];
}

static Tab tab = T_TALK;
static bool dirty = true;
static uint32_t lastDraw = 0;
static bool screenOn = true;
static bool locked = false;
static void lockNow() {
  locked = true;
  screenOn = false;
  backlightSet(0);
  input::keyboardLight(false);
}

void toast(const char* text) {
  toastSet(text, 2800);
  dirty = true;
}

void busy(const char* text) {
  cv.fillRoundRect(40, H / 2 - 22, W - 80, 44, 10, C_PANEL2);
  cv.drawRoundRect(40, H / 2 - 22, W - 80, 44, 10, C_LINE);
  txt(W / 2, H / 2 + 1, text, C_TEXT, F_BOLD, textdatum_t::middle_center);
  present();
}

// ── utilidades ──────────────────────────────────────────────────────────────
static voice::Engine& E() { return *D.eng; }

// Números com vírgula em português.
static void fmtDec(char* out, size_t cap, double v, int dec) {
  snprintf(out, cap, "%.*f", dec, v);
  if (!langEn)
    for (char* p = out; *p; p++)
      if (*p == '.') *p = ',';
}

static void fmtDur(uint32_t ms, char* out, size_t cap) {
  const uint32_t s = (ms + 500) / 1000;
  snprintf(out, cap, "%u:%02u", unsigned(s / 60), unsigned(s % 60));
}

static void fmtMinutes(float secs, char* out, size_t cap) {
  if (secs >= 90) snprintf(out, cap, "~%d min", int(secs / 60 + 0.5f));
  else snprintf(out, cap, "~%d s", int(secs));
}

static const char* senderName(const voice::Message& m, char* buf, size_t cap) {
  if (m.mine) return L("Eu", "Me");
  if (m.name[0] && m.call[0] && strcmp(m.name, m.call)) snprintf(buf, cap, "%s \xC2\xB7 %s", m.name, m.call);
  else if (m.name[0]) snprintf(buf, cap, "%s", m.name);
  else if (m.call[0]) snprintf(buf, cap, "%s", m.call);
  else snprintf(buf, cap, "#%08X", unsigned(m.sender));
  return buf;
}

// ── posição de quem fala ────────────────────────────────────────────────────
// A posição desta fala; se não veio, a mais recente do mesmo emissor (noutra fala).
static const voice::Message* posOf(const voice::Message& m) {
  if (m.hasPos) return &m;
  if (m.mine) return nullptr;
  voice::Store& st = E().store();
  for (int i = 0; i < st.count(); i++) {
    const voice::Message* o = st.at(i);
    if (!o->mine && o->sender == m.sender && o->hasPos) return o;
  }
  return nullptr;
}

static void fmtCoord(double v, bool lat, char* out, size_t cap) {
  char d[16];
  fmtDec(d, sizeof(d), fabs(v), 5);
  const char* h = lat ? (v < 0 ? "S" : "N") : (v < 0 ? L("O", "W") : "E");
  snprintf(out, cap, "%s %s", d, h);
}

static void fmtKm(double km, char* out, size_t cap) {
  char d[16];
  if (km < 1) snprintf(out, cap, "%d m", int(km * 1000 + 0.5));
  else {
    fmtDec(d, sizeof(d), km, km < 100 ? 1 : 0);
    snprintf(out, cap, "%s km", d);
  }
}

// Seta num círculo a apontar para o emissor. Com o norte em cima, um ponto
// vermelho marca o norte; a seguir o rumo do GPS, fica a verde quando está à frente.
static void pointer(int cx, int cy, float relDeg, bool northUp, bool ahead) {
  const int R = 8;
  cv.fillCircle(cx, cy, R, C_PANEL2);
  cv.drawCircle(cx, cy, R, C_LINE);
  if (northUp) cv.fillCircle(cx, cy - R, 2, C_RED);
  const float a = relDeg * float(M_PI) / 180.0f, sn = sinf(a), cs = cosf(a);
  const int tx = cx + int(lroundf(sn * (R - 1))), ty = cy - int(lroundf(cs * (R - 1)));
  const int bx = cx - int(lroundf(sn * (R - 3))), by = cy + int(lroundf(cs * (R - 3)));
  const int lx = bx + int(lroundf(cs * 4)), ly = by + int(lroundf(sn * 4));
  const int rx = bx - int(lroundf(cs * 4)), ry = by - int(lroundf(sn * 4));
  const int mx = cx - int(lroundf(sn * 1)), my = cy + int(lroundf(cs * 1));
  const uint16_t col = ahead ? C_ACCENT : C_BLUE;
  cv.fillTriangle(tx, ty, lx, ly, mx, my, col);
  cv.fillTriangle(tx, ty, rx, ry, mx, my, col);
}

// Micro desenhado (cápsula com grelha, garfo e pé), escala s (1 = 20 px de altura).
static void micGlyph(int cx, int cy, float s, uint16_t c, uint16_t bg) {
  const int w = int(8 * s), h = int(13 * s);
  cv.fillRoundRect(cx - w / 2, cy - h + int(2 * s), w + 1, h, w / 2, c);
  for (int k = 1; k <= 2; k++) cv.drawFastHLine(cx - w / 2 + 2, cy - h + int(2 * s) + k * h / 3, w - 3, bg);
  const int r = int(7.5f * s);
  for (int t = 0; t < int(s + 0.5f); t++) cv.drawArc(cx, cy - int(1 * s), r - t, r - t - 1, 0, 180, c);
  cv.fillRect(cx - int(s / 2), cy + int(6 * s), int(s) + 1, int(3 * s), c);
  cv.fillRoundRect(cx - int(5 * s), cy + int(9 * s), int(10 * s) + 1, int(2 * s) + 1, 1, c);
}

static const char* blockText(voice::TalkBlock b, uint32_t waitMs, char* buf, size_t cap) {
  switch (b) {
    case voice::TB_NO_CALL: return L("Defina o indicativo (Configura\xC3\xA7\xC3\xA3o)", "Set your callsign (Settings)");
    case voice::TB_NO_KEY: return L("Defina a senha do grupo (Configura\xC3\xA7\xC3\xA3o)", "Set the group passphrase (Settings)");
    case voice::TB_BUSY_RX: return L("Canal ocupado: espere que acabe", "Channel busy: wait for the end");
    case voice::TB_DUTY:
      snprintf(buf, cap, L("Sem tempo no ar: volta daqui a %u min", "No airtime left: back in %u min"),
               unsigned((waitMs + 59999) / 60000));
      return buf;
    default: return "";
  }
}

static bool talkNow(bool on) {
  if (!on) {
    D.talk(false);
    dirty = true;
    return true;
  }
  if (D.micOk && !D.micOk()) {
    toast(L("O microfone n\xC3\xA3o responde", "The microphone is not responding"));
    return false;
  }
  uint32_t w = 0;
  const voice::TalkBlock b = E().canTalk(&w);
  if (b == voice::TB_TALKING) return false;
  if (b != voice::TB_OK) {
    char buf[64];
    toast(blockText(b, w, buf, sizeof(buf)));
    return false;
  }
  const bool ok = D.talk(true);
  dirty = true;
  return ok;
}

// ── emergência ──────────────────────────────────────────────────────────────
static uint32_t sosEvery() { return uint32_t(vcfg::get().sosMin) * 60000; }

static void sosToggle() {
  if (E().sosArmed() || E().sosActive()) {
    E().sosStop();
    toast(L("Emerg\xC3\xAAncia cancelada", "Emergency cancelled"));
  } else {
    E().sosArm(sosEvery());
    char b[96];
    snprintf(b, sizeof(b), L("Emerg\xC3\xAAncia: grave at\xC3\xA9 %d s; repete a cada %d min com a posi\xC3\xA7\xC3\xA3o",
                             "Emergency: record up to %d s; repeats every %d min with your position"),
             voice::SOS_MAX_S, int(vcfg::get().sosMin));
    toast(b);
  }
  dirty = true;
}

// "4:59" (m:ss)
static void fmtMinSec(uint32_t ms, char* out, size_t cap) {
  const uint32_t s = (ms + 999) / 1000;
  snprintf(out, cap, "%u:%02u", unsigned(s / 60), unsigned(s % 60));
}

// ── Falar ───────────────────────────────────────────────────────────────────
static constexpr int BTN_X = W / 2, BTN_Y = 104, BTN_R = 40;
static float levels[12];      // histórico do nível (0 = o mais recente)
static uint32_t levelMs = 0;
static bool pttHold = false;  // a falar porque o trackball está carregado
static bool pttRefused = false;
static bool pttTouch = false;  // a falar porque o dedo está no botão

static void chipsRow(int y) {
  const vcfg::Config& c = vcfg::get();
  char f[24], b[48];
  fmtDec(f, sizeof(f), vcfg::freqOf(c), 3);
  snprintf(b, sizeof(b), "%s MHz", f);
  int x = 6;
  x += pill(x, y, b, C_TEXT, C_PANEL2) + 4;
  snprintf(b, sizeof(b), "SF%u \xC2\xB7 %u kHz", c.sf, vcfg::bwOf(c));
  x += pill(x, y, b, C_DIM, C_PANEL2) + 4;
  snprintf(b, sizeof(b), "%s bps", E().codec().name);
  x += pill(x, y, b, C_DIM, C_PANEL2) + 4;
  const voice::Settings& s = E().settings();
  if (s.ham) {
    snprintf(b, sizeof(b), "%s", s.call[0] ? s.call : "?");
    const int w = txtW(b, F_SMALL) + 12;
    pill(W - 6 - w, y, b, C_GOLD, C_GOLD_D);
  } else if (s.enc && s.key.set) {
    char fp[12];
    voice::keyFingerprint(s.key, fp, sizeof(fp));
    const int w = txtW(fp, F_SMALL) + 24;
    cv.fillRoundRect(W - 6 - w, y, w, 15, 7, C_ACCENT_D);
    icLock(W - 6 - w + 6, y + 2, C_ACCENT);
    txt(W - 6 - w + 17, y + 8, fp, C_ACCENT, F_SMALL, textdatum_t::middle_left);
  } else {
    const char* t = s.enc ? L("sem senha", "no passphrase") : L("sem cifra", "no encryption");
    const int w = txtW(t, F_SMALL) + 12;
    pill(W - 6 - w, y, t, C_ORANGE, C_ORANGE_D);
  }
}

// Cartão do tempo no ar da última hora, no fundo do separador Falar.
static void airCard(int y) {
  const voice::Settings& s = E().settings();
  const int x = 6, w = W - 12, h = 27;
  cv.fillRoundRect(x, y, w, h, 7, C_PANEL);
  char a[24], b[64], m[16];
  const uint32_t used = E().airLastHourMs();
  if (s.dutyPct >= 100) {
    txt(x + 8, y + 9, L("Tempo no ar \xC2\xB7 \xC3\xBAltima hora", "Airtime \xC2\xB7 last hour"), C_DIM, F_SMALL, textdatum_t::middle_left);
    fmtDec(a, sizeof(a), used / 1000.0, used < 10000 ? 1 : 0);
    snprintf(b, sizeof(b), L("%s s \xC2\xB7 sem limite", "%s s \xC2\xB7 no limit"), a);
    txt(x + w - 8, y + 9, b, C_TEXT, F_SMALLB, textdatum_t::middle_right);
    txt(x + 8, y + 20, L("Radioamador: o indicativo vai em cada pacote", "Amateur: the callsign goes in every packet"), C_FAINT,
        F_SMALL, textdatum_t::middle_left);
    return;
  }
  const uint32_t lim = E().airLimitMs();
  const float pct = lim ? 100.0f * used / lim : 0;
  const bool out = E().canTalk() == voice::TB_DUTY;
  const uint16_t dc = out ? C_RED : dutyColor(pct * s.dutyPct / 100, s.dutyPct);
  txt(x + 8, y + 9, L("Tempo no ar \xC2\xB7 \xC3\xBAltima hora", "Airtime \xC2\xB7 last hour"), C_DIM, F_SMALL, textdatum_t::middle_left);
  fmtDec(a, sizeof(a), used / 1000.0, used < 10000 ? 1 : 0);
  fmtMinutes(E().talkSecondsLeft(), m, sizeof(m));
  snprintf(b, sizeof(b), L("%s de %u s \xC2\xB7 fala %s", "%s of %u s \xC2\xB7 talk %s"), a, unsigned(lim / 1000), m);
  txt(x + w - 8, y + 9, b, dc, F_SMALLB, textdatum_t::middle_right);
  const int bw = w - 16;
  cv.fillRoundRect(x + 8, y + 18, bw, 4, 2, C_LINE);
  int fw = int(bw * (pct > 100 ? 100 : pct) / 100);
  if (used && fw < 3) fw = 3;
  if (fw) cv.fillRoundRect(x + 8, y + 18, fw, 4, 2, dc);
}

static void drawTalk() {
  const uint32_t now = millis();
  chipsRow(TOP + 4);
  const voice::Message* tx = E().txMessage();
  const voice::Message* rx = E().rxActive();
  const voice::Message* pl = E().playingId() ? E().store().byId(E().playingId()) : nullptr;
  const bool talking = E().talking(), sending = E().sending() && !talking;
  const bool hearing = !talking && !sending && (pl || rx);
  // nível: micro a falar, altifalante a ouvir
  if (now - levelMs >= 45) {
    levelMs = now;
    memmove(levels + 1, levels, sizeof(levels) - sizeof(float));
    levels[0] = talking ? (D.micLevel ? D.micLevel() : 0) : hearing && pl ? (D.playLevel ? D.playLevel() : 0) : 0;
  }
  uint32_t waitMs = 0;
  const voice::TalkBlock blk = E().canTalk(&waitMs);
  const bool ready = blk == voice::TB_OK && (!D.micOk || D.micOk());
  const bool sosArmed = E().sosArmed() && ready;  // o botão grava a de emergência
  const uint16_t col = talking ? C_RED : sending ? C_ORANGE : hearing ? C_BLUE : sosArmed ? C_RED : ready ? C_ACCENT : C_FAINT;
  const uint16_t colD = talking ? C_RED_D : sending ? C_ORANGE_D : hearing ? C_BLUE_D : sosArmed ? C_RED_D : ready ? C_ACCENT_D : C_PANEL2;
  // barras do nível dos dois lados do botão (as mais recentes junto dele)
  for (int i = 0; i < 12; i++) {
    const float lv = levels[i] > 1 ? 1 : levels[i];
    const int bh = 4 + int(lv * 56 * (1.0f - i * 0.045f));
    const uint16_t c = (talking || hearing) && lv > 0.01f ? mix565(col, C_BG, i * 14) : C_LINE;
    for (int side = -1; side <= 1; side += 2) {
      const int x = BTN_X + side * (BTN_R + 14 + i * 9) - 2;
      cv.fillRoundRect(x, BTN_Y - bh / 2, 5, bh, 2, c);
    }
  }
  // botão
  const float lv0 = talking || hearing ? (levels[0] > 1 ? 1 : levels[0]) : 0;
  if (talking || hearing) {
    const int pr = BTN_R + 4 + int(lv0 * 7);
    cv.fillCircle(BTN_X, BTN_Y, pr, mix565(col, C_BG, 190));
  }
  cv.fillCircle(BTN_X, BTN_Y, BTN_R, colD);
  for (int k = 0; k < 3; k++) cv.drawCircle(BTN_X, BTN_Y, BTN_R - k, col);
  micGlyph(BTN_X, BTN_Y - 6, 1.35f, col, colD);
  char b1[80], b2[96], d[16];
  if (talking && tx) fmtDur(tx->durationMs(), d, sizeof(d));
  else if (hearing && pl) fmtDur(uint32_t(E().playFrame()) * voice::codecById(pl->mode)->ms, d, sizeof(d));
  else if (hearing && rx) fmtDur(rx->durationMs(), d, sizeof(d));
  else if (sending && tx && tx->rec)
    snprintf(d, sizeof(d), "%d/%d", E().txSent() < E().txPlanned() ? E().txSent() + 1 : E().txPlanned(), E().txPlanned());
  else snprintf(d, sizeof(d), "%s", talking ? "0:00" : sosArmed ? "SOS" : L("FALAR", "TALK"));
  txt(BTN_X, BTN_Y + 24, d, col, F_SMALLB, textdatum_t::middle_center);
  hitAdd(BTN_X - BTN_R, BTN_Y - BTN_R, 2 * BTN_R, 2 * BTN_R, HK_KEY, ' ');
  // estado
  uint16_t c1 = C_TEXT;
  char nb[48];
  b2[0] = 0;
  if (talking && tx) {
    c1 = C_RED;
    if (tx->rec) {
      // gravada: ainda nada saiu; quanto vai ocupar o canal
      snprintf(b1, sizeof(b1), "%s", L("A gravar \xC2\xB7 largue para enviar", "Recording \xC2\xB7 release to send"));
      int np = 0;
      const uint32_t am = E().airForFrames(tx->frames, &np);
      char a[12];
      fmtDec(a, sizeof(a), am / 1000.0, 1);
      const float left = E().talkSecondsLeft() - tx->durationMs() / 1000.0f;  // voz que ainda cabe nesta hora
      if (left < voice::MAX_SECONDS - tx->durationMs() / 1000.0f && left < 30) {
        if (left < 10) c1 = C_GOLD;
        snprintf(b2, sizeof(b2), L("Vai ocupar ~%s s no ar Â· restam ~%d s de voz nesta hora",
                                   "Will take ~%s s of airtime Â· ~%d s of speech left this hour"),
                 a, left > 0 ? int(left) : 0);
      } else if (np <= 1)
        snprintf(b2, sizeof(b2), L("Vai ocupar ~%s s no ar, num pacote", "Will take ~%s s of airtime, in one packet"), a);
      else
        snprintf(b2, sizeof(b2), L("Vai ocupar ~%s s no ar, em %d pacotes", "Will take ~%s s of airtime, in %d packets"), a, np);
    } else {
    snprintf(b1, sizeof(b1), L("A falar \xC2\xB7 largue para acabar", "Talking \xC2\xB7 release to finish"));
    if (E().realtimeLink()) {
      char a[12];
      fmtDec(a, sizeof(a), tx->airMs / 1000.0, 1);
      snprintf(b2, sizeof(b2), L("%u pacotes enviados \xC2\xB7 %s s no ar \xC2\xB7 ouvem quase j\xC3\xA1", "%u packets sent \xC2\xB7 %s s airtime \xC2\xB7 heard almost live"),
               tx->packets, a);
    } else
      snprintf(b2, sizeof(b2), "%s", L("Canal lento: chega quando acabar de falar", "Slow channel: arrives after you finish"));
    }
  } else if (sending && tx && tx->rec) {
    c1 = C_ORANGE;
    snprintf(b1, sizeof(b1), L("A enviar %d de %d", "Sending %d of %d"), E().txSent() < E().txPlanned() ? E().txSent() + 1 : E().txPlanned(),
             E().txPlanned());
    char a[12], dd[12];
    fmtDec(a, sizeof(a), tx->airMs / 1000.0, 1);
    fmtDur(tx->durationMs(), dd, sizeof(dd));
    snprintf(b2, sizeof(b2), L("%s de voz \xC2\xB7 %s s no ar \xC2\xB7 com pausas para os outros", "%s of speech \xC2\xB7 %s s airtime \xC2\xB7 pausing for others"),
             dd, a);
  } else if (sending && tx) {
    c1 = C_ORANGE;
    const int pct = tx->frames ? 100 * E().txSentFrames() / tx->frames : 100;
    snprintf(b1, sizeof(b1), L("A enviar o resto\xE2\x80\xA6 %d %%", "Sending the rest\xE2\x80\xA6 %d %%"), pct);
    char a[12];
    fmtDec(a, sizeof(a), tx->airMs / 1000.0, 1);
    snprintf(b2, sizeof(b2), L("%u pacotes \xC2\xB7 %s s no ar", "%u packets \xC2\xB7 %s s airtime"), tx->packets, a);
  } else if (hearing) {
    const voice::Message& m = pl ? *pl : *rx;
    c1 = C_BLUE;
    senderName(m, nb, sizeof(nb));
    if (!m.done) snprintf(b1, sizeof(b1), L("%s a falar", "%s talking"), nb);
    else snprintf(b1, sizeof(b1), L("A ouvir %s", "Playing %s"), nb);
    char sn[12];
    fmtDec(sn, sizeof(sn), m.snr, 1);
    if (m.mine) snprintf(b2, sizeof(b2), "%s", L("A sua fala, como saiu", "Your own message, as sent"));
    else if (m.lossPct() >= 0.5f)
      snprintf(b2, sizeof(b2), L("%d dBm \xC2\xB7 SNR %s dB \xC2\xB7 %d %% perdido", "%d dBm \xC2\xB7 SNR %s dB \xC2\xB7 %d %% lost"), m.rssi, sn,
               int(m.lossPct() + 0.5f));
    else snprintf(b2, sizeof(b2), "%d dBm \xC2\xB7 SNR %s dB", m.rssi, sn);
  } else if (E().sosActive()) {
    c1 = C_RED;
    if (E().sosSent() == 1) snprintf(b1, sizeof(b1), "%s", L("EMERG\xC3\x8ANCIA \xC2\xB7 enviada 1 vez", "EMERGENCY \xC2\xB7 sent once"));
    else snprintf(b1, sizeof(b1), L("EMERG\xC3\x8ANCIA \xC2\xB7 enviada %u vezes", "EMERGENCY \xC2\xB7 sent %u times"), unsigned(E().sosSent()));
    char t[12];
    fmtMinSec(E().sosNextMs(), t, sizeof(t));
    if (E().sosWaitDuty())
      snprintf(b2, sizeof(b2), L("Sem tempo no ar: a pr\xC3\xB3xima daqui a %s \xC2\xB7 E cancela", "No airtime left: next in %s \xC2\xB7 E cancels"), t);
    else if (E().sosNextMs())
      snprintf(b2, sizeof(b2), L("A pr\xC3\xB3xima daqui a %s, com a posi\xC3\xA7\xC3\xA3o \xC2\xB7 E cancela", "Next in %s, with your position \xC2\xB7 E cancels"), t);
    else snprintf(b2, sizeof(b2), "%s", L("A sair assim que o canal ficar livre \xC2\xB7 E cancela", "Going out when the channel is free \xC2\xB7 E cancels"));
    uiAnim = true;
  } else if (sosArmed) {
    c1 = C_RED;
    snprintf(b1, sizeof(b1), L("EMERG\xC3\x8ANCIA: segure e diga o que se passa", "EMERGENCY: hold and say what happened"));
    snprintf(b2, sizeof(b2), L("At\xC3\xA9 %d s \xC2\xB7 repete a cada %d min com a posi\xC3\xA7\xC3\xA3o \xC2\xB7 E cancela",
                               "Up to %d s \xC2\xB7 repeats every %d min with position \xC2\xB7 E cancels"),
             voice::SOS_MAX_S, int(vcfg::get().sosMin));
  } else if (D.micOk && !D.micOk()) {
    c1 = C_GOLD;
    snprintf(b1, sizeof(b1), "%s", L("O microfone n\xC3\xA3o responde", "The microphone is not responding"));
    snprintf(b2, sizeof(b2), "%s", L("ES7210 (I2C 0x40): d\xC3\xA1 s\xC3\xB3 para ouvir", "ES7210 (I2C 0x40): listen only"));
  } else if (blk != voice::TB_OK) {
    c1 = C_GOLD;
    char tb[64];
    snprintf(b1, sizeof(b1), "%s", blockText(blk, waitMs, tb, sizeof(tb)));
    if (blk == voice::TB_NO_KEY)
      snprintf(b2, sizeof(b2), "%s", L("A mesma senha em todos os T-Deck do grupo", "The same passphrase on every T-Deck in the group"));
    else if (blk == voice::TB_DUTY) {
      // a janela desliza: daqui a mais um bocado dá para uma fala maior
      const uint32_t w30 = E().waitForVoiceMs(30);
      if (w30 != UINT32_MAX && w30 > waitMs + 5 * 60000)
        snprintf(b2, sizeof(b2), L("Daqui a %u min d\xC3\xA1 para 30 s de voz \xC2\xB7 limite de %d %% por hora",
                                   "30 s of speech in %u min \xC2\xB7 %d %% per hour limit"),
                 unsigned((w30 + 59999) / 60000), int(E().settings().dutyPct));
      else
        snprintf(b2, sizeof(b2), L("Limite europeu: %d %% do tempo por hora nesta frequ\xC3\xAAncia", "EU limit: %d %% of each hour on this frequency"),
                 int(E().settings().dutyPct));
    }
    else if (blk == voice::TB_NO_CALL)
      snprintf(b2, sizeof(b2), "%s", L("Em radioamador cada pacote leva o indicativo", "On amateur bands every packet carries the callsign"));
  } else {
    snprintf(b1, sizeof(b1), "%s", touchUi ? L("Segure o trackball ou o bot\xC3\xA3o para falar", "Hold the trackball or the button to talk")
                                           : L("Segure o trackball para falar", "Hold the trackball to talk"));
    // até 60 s, ou o que o tempo no ar desta hora ainda deixar
    const float left = E().talkSecondsLeft();
    const int maxS = left < voice::MAX_SECONDS ? int(left) : voice::MAX_SECONDS;
    if (E().liveTx())
      snprintf(b2, sizeof(b2), L("Em direto \xC2\xB7 Espa\xC3\xA7o come\xC3\xA7" "a e acaba \xC2\xB7 at\xC3\xA9 %d s", "Live \xC2\xB7 Space starts and stops \xC2\xB7 up to %d s"),
               maxS);
    else
      snprintf(b2, sizeof(b2), L("Sai quando largar \xC2\xB7 Espa\xC3\xA7o come\xC3\xA7" "a e acaba \xC2\xB7 at\xC3\xA9 %d s",
                                 "Sent when you release \xC2\xB7 Space starts and stops \xC2\xB7 up to %d s"),
               maxS);
    if (maxS < voice::MAX_SECONDS) {
      snprintf(b2 + strlen(b2), sizeof(b2) - strlen(b2), "%s", L(" (tempo no ar)", " (airtime)"));
      if (maxS < 10) c1 = C_GOLD;
    }
  }
  char f[96];
  fit(b1, W - 16, f, sizeof(f), F_BOLD);
  txt(W / 2, 157, f, c1, F_BOLD, textdatum_t::middle_center);
  fit(b2, W - 16, f, sizeof(f), F_SMALL);
  txt(W / 2, 172, f, C_DIM, F_SMALL, textdatum_t::middle_center);
  airCard(BOTTOM - 29);
  if (talking || hearing || sending) uiAnim = true;
  drawHint(L("Trackball|segurar para falar;Espa\xC3\xA7o|come\xC3\xA7" "ar/acabar;P|ouvir a \xC3\xBAltima;S|parar de ouvir;"
             "E|emerg\xC3\xAAncia (repete com a posi\xC3\xA7\xC3\xA3o)",
             "Trackball|hold to talk;Space|start/stop;P|play the last one;S|stop playing;E|emergency (repeats with position)"));
}

static void handleTalk(const InputEvent& ev) {
  if (ev.kind == IN_KEY && ev.key == ' ') {
    if (E().talking()) talkNow(false);
    else talkNow(true);
    return;
  }
  if (ev.kind == IN_KEY && (ev.key == 'p' || ev.key == 'P')) {
    if (E().store().count()) D.play(E().store().at(0)->id);
    return;
  }
  if (ev.kind == IN_KEY && (ev.key == 's' || ev.key == 'S')) D.stopPlay();
  if (ev.kind == IN_KEY && (ev.key == 'e' || ev.key == 'E') && !E().talking()) sosToggle();
}

void ptt(bool down, uint32_t heldMs) {
  if (tab != T_TALK || !screenOn || locked) {
    if (pttHold && !down) {
      talkNow(false);
      pttHold = false;
    }
    return;
  }
  if (down && heldMs >= 250 && !pttHold && !pttRefused) {
    noteUiInput();
    if (talkNow(true)) pttHold = true;
    else pttRefused = true;
  }
  if (!down) {
    if (pttHold) talkNow(false);
    pttHold = false;
    pttRefused = false;
  }
}

bool holdToTalk() { return tab == T_TALK && screenOn && !locked; }

// ── Mensagens ───────────────────────────────────────────────────────────────
static int msgSel = 0, msgTop = 0;
static uint32_t delArm = 0, delArmMs = 0;

// estrela de cinco pontas (favorita)
static void star(int cx, int cy, int r, uint16_t c) {
  int px[10], py[10];
  for (int k = 0; k < 10; k++) {
    const float a = float(M_PI) * (k / 5.0f) - float(M_PI) / 2, rr = k % 2 ? r * 0.45f : float(r);
    px[k] = cx + int(lroundf(cosf(a) * rr));
    py[k] = cy + int(lroundf(sinf(a) * rr));
  }
  for (int k = 0; k < 10; k++) cv.fillTriangle(cx, cy, px[k], py[k], px[(k + 1) % 10], py[(k + 1) % 10], c);
}

static void toggleFav(const voice::Message& m) {
  if (!D.setFav) return;
  if (m.fav) {
    D.setFav(m.id, false);
    toast(L("Deixou de ser favorita", "No longer a favourite"));
    return;
  }
  char b[80];
  switch (D.setFav(m.id, true)) {
    case 1: toast(L("Favorita: fica na lista e no cart\xC3\xA3o", "Favourite: stays in the list and on the SD card")); break;
    case 2: toast(L("Favorita s\xC3\xB3 at\xC3\xA9 desligar (sem cart\xC3\xA3o)", "Favourite until power-off only (no SD card)")); break;
    case 0:
      snprintf(b, sizeof(b), L("J\xC3\xA1 h\xC3\xA1 %d favoritas: tire uma primeiro", "Already %d favourites: remove one first"), voice::MAX_FAVS);
      toast(b);
      break;
    default: toast(L("Espere que a fala acabe", "Wait for the message to finish")); break;
  }
}

static void exportMsg(const voice::Message& m) {
  if (!D.exportWav) return;
  if (D.sdOk && !D.sdOk()) toast(L("Sem cart\xC3\xA3o SD", "No SD card"));
  else if (D.exportPct && D.exportPct() >= 0) toast(L("J\xC3\xA1 est\xC3\xA1 a exportar outra", "Already exporting another one"));
  else if (!m.done) toast(L("Espere que a fala acabe", "Wait for the message to finish"));
  else if (!D.exportWav(m.id)) toast(L("N\xC3\xA3o deu para exportar (mem\xC3\xB3ria)", "Could not export (memory)"));
}

static void drawMsgs() {
  voice::Store& st = E().store();
  const int n = st.count();
  if (!n) {
    micGlyph(W / 2, 86, 1.6f, C_LINE, C_BG);
    txt(W / 2, 128, L("Ainda n\xC3\xA3o h\xC3\xA1 mensagens de voz", "No voice messages yet"), C_DIM, F_BOLD, textdatum_t::middle_center);
    txt(W / 2, 146, L("O que falar e o que ouvir fica aqui", "What you say and hear stays here"), C_FAINT, F_SMALL,
        textdatum_t::middle_center);
    drawHint(L("1|falar", "1|talk"));
    return;
  }
  if (msgSel >= n) msgSel = n - 1;
  const int RH = 52;  // nome e hora · duração e sinal · posição, seta e distância
  const GpsState& g = gps::state();
  const bool moving = g.fix && g.speedKmh > 3;
  const bool courseUp = moving && !vcfg::get().compass;
  const ScrollRows sr = scrollBegin(msgSel, msgTop, n, 1, RH, TOP + 2, BOTTOM);
  char nb[48], b[96], f[96], clk[16];
  for (int i = sr.first; i < sr.last; i++) {
    const voice::Message& m = *st.at(i);
    const int y = sr.y(i);
    hitAdd(0, y, W, RH, HK_ROW, i, &msgSel, HF_DIRECT);
    if (sr.selected(i)) selRow(3, y, W - 8, RH - 1, 8);
    const bool playing = E().playingId() == m.id;
    const uint16_t ic = m.mine ? C_ACCENT : C_BLUE, icD = m.mine ? C_ACCENT_D : C_BLUE_D;
    cv.fillCircle(22, y + 20, 13, icD);
    if (playing) {
      const float lv = D.playLevel ? D.playLevel() : 0.5f;
      for (int k = 0; k < 4; k++) {
        const int bh = 3 + int((lv > 1 ? 1 : lv) * 14 * (0.6f + 0.4f * sinf(millis() / 90.0f + k * 1.7f)));
        cv.fillRoundRect(14 + k * 5, y + 20 - bh / 2, 3, bh, 1, ic);
      }
      uiAnim = true;
    } else micGlyph(22, y + 19, 0.75f, ic, icD);
    if (!m.mine && m.done && !m.heard) cv.fillCircle(32, y + 9, 3, C_GOLD);
    if (m.fav) star(33, y + 31, 5, C_GOLD);
    // direita: hora e cifra
    const uint32_t ep = m.epoch ? m.epoch + uint32_t(platform::tzOffsetMin()) * 60 : 0;
    if (ep) fmtClock(ep, clk, sizeof(clk));
    else fmtAge(millis() - m.startMs, clk, sizeof(clk));
    txt(W - 10, y + 10, clk, C_FAINT, F_SMALL, textdatum_t::middle_right);
    if (m.enc) icLock(W - 18, y + 19, C_ACCENT);
    else txt(W - 10, y + 25, m.call[0] ? m.call : L("aberto", "open"), C_GOLD, F_SMALL, textdatum_t::middle_right);
    const int right = W - 10 - (m.enc ? 14 : txtW(m.call[0] ? m.call : L("aberto", "open"), F_SMALL) + 6);
    fit(senderName(m, nb, sizeof(nb)), W - 44 - 60 - (m.sos ? 34 : 0), f, sizeof(f), F_BOLD);
    txt(42, y + 10, f, C_TEXT, F_BOLD, textdatum_t::middle_left);
    if (m.sos) pill(42 + txtW(f, F_BOLD) + 6, y + 3, "SOS", C_TEXT, C_RED);
    char d[12];
    fmtDur(m.durationMs(), d, sizeof(d));
    if (!m.done && !m.mine) snprintf(b, sizeof(b), L("%s \xC2\xB7 a chegar\xE2\x80\xA6", "%s \xC2\xB7 arriving\xE2\x80\xA6"), d);
    else if (m.mine) {
      char a[12];
      fmtDec(a, sizeof(a), m.airMs / 1000.0, 1);
      const uint32_t lim = E().airLimitMs();
      if (lim != UINT32_MAX && lim) {  // quanto do limite da hora gastou
        char pc[12];
        const float p = 100.0f * m.airMs / lim;
        fmtDec(pc, sizeof(pc), p, p < 10 ? 1 : 0);
        snprintf(b, sizeof(b), L("%s \xC2\xB7 %u pacotes \xC2\xB7 %s s no ar (%s %%)", "%s \xC2\xB7 %u packets \xC2\xB7 %s s airtime (%s %%)"), d,
                 m.packets, a, pc);
      } else
        snprintf(b, sizeof(b), L("%s \xC2\xB7 %u pacotes \xC2\xB7 %s s no ar", "%s \xC2\xB7 %u packets \xC2\xB7 %s s airtime"), d, m.packets, a);
    } else {
      char sn[12];
      fmtDec(sn, sizeof(sn), m.snr, 1);
      if (m.lossPct() >= 0.5f)
        snprintf(b, sizeof(b), L("%s \xC2\xB7 %d dBm \xC2\xB7 SNR %s \xC2\xB7 %d %% perdido", "%s \xC2\xB7 %d dBm \xC2\xB7 SNR %s \xC2\xB7 %d %% lost"), d,
                 m.rssi, sn, int(m.lossPct() + 0.5f));
      else snprintf(b, sizeof(b), "%s \xC2\xB7 %d dBm \xC2\xB7 SNR %s", d, m.rssi, sn);
    }
    fit(b, right - 42 - 4, f, sizeof(f), F_SMALL);
    txt(42, y + 25, f, !m.done && !m.mine ? C_BLUE : (!m.mine && m.lossPct() >= 20 ? C_ORANGE : C_DIM), F_SMALL,
        textdatum_t::middle_left);
    // 3.ª linha: as nossas, quem as ouviu; as dos outros, a posição e, à direita, a seta e a distância
    if (m.mine && m.nHeard) {
      int k = snprintf(b, sizeof(b), "%s", L("ouvida por ", "heard by "));
      for (int h = 0; h < m.nHeard && k < int(sizeof(b)) - 1; h++) {
        const voice::Heard& hd = m.heardBy[h];
        char who[24];
        if (hd.name[0]) snprintf(who, sizeof(who), "%s", hd.name);
        else snprintf(who, sizeof(who), "%04X", unsigned(hd.id & 0xFFFF));
        k += snprintf(b + k, sizeof(b) - k, "%s%s %+d dB", h ? " Â· " : "", who, int(hd.snr));
      }
      if (m.resent && k < int(sizeof(b)) - 1)
        snprintf(b + k, sizeof(b) - k, L(" Â· %u reenviado%s", " Â· %u resent"), m.resent, m.resent > 1 ? "s" : "");
      fit(b, W - 10 - 42, f, sizeof(f), F_SMALL);
      txt(42, y + 40, f, C_ACCENT, F_SMALL, textdatum_t::middle_left);
    } else if (const voice::Message* pm = posOf(m)) {
      const voice::Position& ps = pm->pos;
      int pr = W - 10;
      if (!m.mine && g.fix) {
        const double km = haversineKm(g.lat, g.lon, ps.lat(), ps.lon());
        const double brg = bearingDeg(g.lat, g.lon, ps.lat(), ps.lon());
        const float rel = float(brg) - (courseUp ? g.courseDeg : 0);
        const float relCourse = float(brg) - (moving ? g.courseDeg : 0);
        const bool ahead = moving && fabsf(fmodf(relCourse + 540.0f, 360.0f) - 180.0f) < 15;
        char dk[16];
        fmtKm(km, dk, sizeof(dk));
        txt(pr, y + 40, dk, C_TEXT, F_SMALLB, textdatum_t::middle_right);
        pr -= txtW(dk, F_SMALLB) + 4;
        pointer(pr - 8, y + 40, rel, !courseUp, ahead);
        pr -= 22;
      } else if (!m.mine) {
        txt(pr, y + 40, L("sem GPS", "no GPS"), C_FAINT, F_SMALL, textdatum_t::middle_right);
        pr -= txtW(L("sem GPS", "no GPS"), F_SMALL) + 6;
      }
      char la[24], lo[24], pb[96];
      fmtCoord(ps.lat(), true, la, sizeof(la));
      fmtCoord(ps.lon(), false, lo, sizeof(lo));
      int k = snprintf(pb, sizeof(pb), "%s  %s", la, lo);
      if (ps.hasAlt()) k += snprintf(pb + k, sizeof(pb) - k, " \xC2\xB7 %d m", int(ps.altM));
      const uint32_t age = millis() - pm->posMs;
      if (pm != &m || age > 5 * 60000) {
        char ag[16];
        fmtAge(age, ag, sizeof(ag));
        snprintf(pb + k, sizeof(pb) - k, " \xC2\xB7 %s", ag);
      }
      fit(pb, pr - 42 - 4, f, sizeof(f), F_SMALL);
      txt(42, y + 40, f, pm == &m ? C_DIM : C_FAINT, F_SMALL, textdatum_t::middle_left);
    } else {
      txt(42, y + 40, m.mine ? (vcfg::get().sharePos ? L("sem fix do GPS", "no GPS fix") : L("posi\xC3\xA7\xC3\xA3o n\xC3\xA3o partilhada", "position not shared"))
                             : L("sem posi\xC3\xA7\xC3\xA3o", "no position"),
          C_FAINT, F_SMALL, textdatum_t::middle_left);
    }
    if (playing && m.frames) {
      const int bw = W - 52;
      cv.fillRect(42, y + RH - 3, bw, 2, C_LINE);
      cv.fillRect(42, y + RH - 3, bw * E().playFrame() / m.frames, 2, C_BLUE);
    }
  }
  scrollEnd(sr);
  if (D.exportPct && D.exportPct() >= 0) {  // a exportar: uma barra por cima da ajuda
    char e[40];
    snprintf(e, sizeof(e), L("A exportar WAV\xE2\x80\xA6 %d %%", "Exporting WAV\xE2\x80\xA6 %d %%"), D.exportPct());
    pill(W / 2 - txtW(e, F_SMALL) / 2 - 6, BOTTOM - 20, e, C_ACCENT, C_ACCENT_D);
    uiAnim = true;
  }
  drawHint(courseUp ? L("OK|ouvir/parar;Del|apagar;R|responder;M|mapa;F / W|favorita / exportar WAV;E|emerg\xC3\xAAncia;seta|cima = o seu rumo",
                       "OK|play/stop;Del|delete;R|reply;M|map;F / W|favourite / export WAV;E|emergency;arrow|up = your course")
                     : L("OK|ouvir/parar;Del|apagar;R|responder;M|mapa;F / W|favorita / exportar WAV;E|emerg\xC3\xAAncia;seta|ponto vermelho = norte",
                         "OK|play/stop;Del|delete;R|reply;M|map;F / W|favourite / export WAV;E|emergency;arrow|red dot = north"));
}

static void showOnMap(const voice::Message& m);

static void handleMsgs(const InputEvent& ev) {
  voice::Store& st = E().store();
  const int n = st.count();
  if (ev.kind == IN_UP) { if (msgSel > 0) msgSel--; return; }
  if (ev.kind == IN_DOWN) { if (msgSel + 1 < n) msgSel++; return; }
  if (!n) return;
  const voice::Message* m = st.at(msgSel);
  const bool click = ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r');
  if (click) {
    if (E().playingId() == m->id) D.stopPlay();
    else D.play(m->id);
    return;
  }
  if (ev.kind != IN_KEY) return;
  if (ev.key == 0x08) {
    if (delArm == m->id && millis() - delArmMs < 3000) {
      D.remove(m->id);
      delArm = 0;
      toast(L("Mensagem apagada", "Message deleted"));
    } else {
      delArm = m->id;
      delArmMs = millis();
      toast(L("Del outra vez para apagar", "Del again to delete"));
    }
  } else if (ev.key == 'r' || ev.key == 'R') {
    tab = T_TALK;
  } else if (ev.key == 'm' || ev.key == 'M') {
    showOnMap(*m);
  } else if (ev.key == 'e' || ev.key == 'E') {
    if (E().sosMsg() == m->id && (E().sosActive() || E().sosArmed())) {
      E().sosStop();
      toast(L("Emerg\xC3\xAAncia cancelada", "Emergency cancelled"));
    } else if (!m->mine) toast(L("S\xC3\xB3 as suas falas se repetem em emerg\xC3\xAAncia", "Only your own messages repeat as an emergency"));
    else if (!E().sosStart(m->id, sosEvery())) {
      char b[80];
      snprintf(b, sizeof(b), L("Para emerg\xC3\xAAncia: uma fala sua at\xC3\xA9 %d s", "For an emergency: one of yours up to %d s"), voice::SOS_MAX_S);
      toast(b);
    } else {
      char b[80];
      snprintf(b, sizeof(b), L("Emerg\xC3\xAAncia: repete a cada %d min com a posi\xC3\xA7\xC3\xA3o", "Emergency: repeats every %d min with position"),
               int(vcfg::get().sosMin));
      toast(b);
    }
  } else if (ev.key == 'f' || ev.key == 'F') {
    toggleFav(*m);
  } else if (ev.key == 'w' || ev.key == 'W') {
    exportMsg(*m);
  }
}

// ── Mapa: quem falou, na última posição que mandou ──────────────────────────
static MapPt mapPts[voice::MAX_MSGS];
static uint32_t mapIds[voice::MAX_MSGS];  // a fala mais recente com posição de cada um
static uint32_t mapFocus = 0;                 // emissor escolhido
static int mapZoom = 0;
static float mapKmPerPx = 0;

static void shortName(const char* name, char* out, size_t cap) {
  size_t n = 0;  // a 1.ª palavra, sem partir um carácter UTF-8
  while (name[n] && name[n] != ' ' && n + 1 < cap) n++;
  while (n && (uint8_t(name[n]) & 0xC0) == 0x80) n--;
  memcpy(out, name, n);
  out[n] = 0;
}

static MapScene buildScene() {
  MapScene s;
  const GpsState& g = gps::state();
  s.haveMe = g.fix;
  s.myLat = g.lat;
  s.myLon = g.lon;
  voice::Store& st = E().store();
  const voice::Message* rx = E().rxActive();
  int n = 0;
  for (int i = 0; i < st.count(); i++) {  // da mais recente para a mais antiga: a 1.ª com posição de cada um
    const voice::Message& m = *st.at(i);
    if (m.mine || !m.hasPos) continue;
    bool seen = false;
    for (int k = 0; k < n && !seen; k++) seen = mapPts[k].id == m.sender;
    if (seen) continue;
    MapPt& p = mapPts[n];
    p = MapPt();
    p.lat = m.pos.lat();
    p.lon = m.pos.lon();
    p.id = m.sender;
    char nb[48];
    shortName(m.name[0] ? m.name : m.call[0] ? m.call : senderName(m, nb, sizeof(nb)), p.label, sizeof(p.label));
    p.focus = m.sender == mapFocus;
    if (p.focus) { p.color = C_ACCENT; s.focus = n; }
    else if ((rx && rx->sender == m.sender) || E().playingId() == m.id) p.color = C_CYAN;  // a falar / a tocar
    else p.color = nodeColor(m.sender);
    mapIds[n] = m.id;
    n++;
  }
  s.pts = mapPts;
  s.n = n;
  return s;
}

static const voice::Message* mapFocusMsg(const MapScene& s) {
  return s.focus >= 0 ? E().store().byId(mapIds[s.focus]) : nullptr;
}

static void drawMap() {
  MapScene s = buildScene();
  if (!s.n && !s.haveMe) {
    txt(W / 2, TOP + 70, L("Ainda ningu\xC3\xA9m mandou a posi\xC3\xA7\xC3\xA3o", "Nobody has sent a position yet"), C_DIM, F_BOLD,
        textdatum_t::middle_center);
    txt(W / 2, TOP + 90, L("Aparece quem falar com \"Enviar a posi\xC3\xA7\xC3\xA3o\" ligado", "Shows who talks with \"Send position\" on"),
        C_FAINT, F_SMALL, textdatum_t::middle_center);
    drawHint(L("1|falar", "1|talk"));
    return;
  }
  if (!drawMapScene(s, mapZoom, mapKmPerPx)) {
    drawHint(L("\xE2\x86\x91\xE2\x86\x93|zoom;OK|pr\xC3\xB3ximo", "\xE2\x86\x91\xE2\x86\x93|zoom;OK|next"));
    return;
  }
  const voice::Message* m = mapFocusMsg(s);
  if (m) {
    const GpsState& g = gps::state();
    char nb[48], sub[96], clk[16];
    distBearingAge(g.fix, g.lat, g.lon, true, m->pos.lat(), m->pos.lon(), millis() - m->posMs, sub, sizeof(sub));
    const uint32_t ep = m->epoch ? m->epoch + uint32_t(platform::tzOffsetMin()) * 60 : 0;
    if (ep) {
      fmtClock(ep, clk, sizeof(clk));
      snprintf(sub + strlen(sub), sizeof(sub) - strlen(sub), L(" \xC2\xB7 falou \xC3\xA0s %s", " \xC2\xB7 spoke at %s"), clk);
    }
    mapCard(m->sender, s.pts[s.focus].label, senderName(*m, nb, sizeof(nb)), sub);
  } else if (!s.n) {
    pill(6, TOP + 6, L("ningu\xC3\xA9m com posi\xC3\xA7\xC3\xA3o", "nobody with a position"), C_DIM, C_PANEL);
  }
  drawHint(m ? L("\xE2\x86\x91\xE2\x86\x93|zoom;0|auto;OK|pr\xC3\xB3ximo;Enter|ouvir;R|responder",
                 "\xE2\x86\x91\xE2\x86\x93|zoom;0|auto;OK|next;Enter|play;R|reply")
             : L("\xE2\x86\x91\xE2\x86\x93|zoom;0|auto;OK|escolher quem falou", "\xE2\x86\x91\xE2\x86\x93|zoom;0|auto;OK|pick a speaker"));
}

static void mapNext(const MapScene& s) {
  if (!s.n) return;
  mapFocus = s.pts[s.focus < 0 ? 0 : (s.focus + 1) % s.n].id;
  mapFree = false;  // centra no escolhido
}

static void mapPlay(const MapScene& s) {
  const voice::Message* m = mapFocusMsg(s);
  if (!m) return;
  if (E().playingId() == m->id) D.stopPlay();
  else D.play(m->id);
}

static void handleMap(const InputEvent& ev) {
  MapScene s = buildScene();
  if (handleMapZoom(s, ev, mapZoom, mapKmPerPx)) return;
  if (ev.kind == IN_CLICK) mapNext(s);
  else if (ev.kind == IN_KEY && ev.key == '\r') mapPlay(s);
  else if (ev.kind == IN_KEY && (ev.key == 'r' || ev.key == 'R')) tab = T_TALK;
}

// Das Mensagens (M): o mapa, com quem falou escolhido.
static void showOnMap(const voice::Message& m) {
  if (!m.mine && !posOf(m)) {
    toast(L("Esta pessoa ainda n\xC3\xA3o mandou a posi\xC3\xA7\xC3\xA3o", "This person has not sent a position yet"));
    return;
  }
  mapFocus = m.mine ? 0 : m.sender;
  mapFree = false;
  mapZoom = 0;
  mapKmPerPx = 0;
  tab = T_MAP;
}

// ── Tempo no ar ─────────────────────────────────────────────────────────────
static int airSel = 0;

// SF sugerido: o pior SNR da última meia hora no SF atual, nas falas ouvidas e
// nas confirmações das nossas (o SNR com que os outros nos ouviram).
struct SfAdvice {
  int sf = 0;      // 0 = sem sugestão (poucas amostras, ou o atual está bem)
  float worst = 0;
  int n = 0;
};
static SfAdvice sfAdvice() {
  SfAdvice a;
  const int cur = E().settings().radio.sf;
  voice::Store& st = E().store();
  bool any = false;
  for (int i = 0; i < st.count(); i++) {
    const voice::Message& m = *st.at(i);
    if (m.sf != cur || millis() - m.startMs > 30 * 60000UL) continue;
    auto take = [&](float snr) {
      if (!any || snr < a.worst) a.worst = snr;
      any = true;
      a.n++;
    };
    if (m.mine)
      for (int h = 0; h < m.nHeard; h++) take(m.heardBy[h].snr);
    else if (m.packets)
      take(m.snr);
  }
  if (a.n >= 2) {
    const int s = voice::suggestSf(cur, a.worst);
    if (s != cur) a.sf = s;
  }
  return a;
}

static void drawAir() {
  const vcfg::Config& c = vcfg::get();
  const voice::Settings& s = E().settings();
  const voice::Codec& cd = E().codec();
  const bool unl = s.dutyPct >= 100;
  char a[24], b[48], m[16];
  const int kw = (W - 12 - 8) / 3, ky = TOP + 4, kh = 48;
  const uint32_t used = E().airLastHourMs();
  fmtDec(a, sizeof(a), used / 1000.0, used < 10000 ? 1 : 0);
  snprintf(b, sizeof(b), "%s s", a);
  char sub[40];
  if (unl) snprintf(sub, sizeof(sub), "%s", L("sem limite", "no limit"));
  else {
    char dp[8];
    fmtDec(dp, sizeof(dp), s.dutyPct, s.dutyPct < 1 ? 1 : 0);
    snprintf(sub, sizeof(sub), L("de %u s (%s %%)", "of %u s (%s %%)"), unsigned(E().airLimitMs() / 1000), dp);
  }
  kpi(6, ky, kw, kh, L("\xC3\x9altima hora", "Last hour"), b, sub,
      unl ? C_GOLD : dutyColor(E().airLimitMs() ? 100.0f * used / E().airLimitMs() * s.dutyPct / 100 : 0, s.dutyPct));
  if (unl) kpi(10 + kw, ky, kw, kh, L("Pode falar", "You can talk"), L("\xC3\xA0 vontade", "freely"), s.call[0] ? s.call : "", C_GOLD);
  else {
    fmtMinutes(E().talkSecondsLeft(), m, sizeof(m));
    snprintf(sub, sizeof(sub), L("a %s bps", "at %s bps"), cd.name);
    kpi(10 + kw, ky, kw, kh, L("Pode falar", "You can talk"), m, sub, C_ACCENT);
  }
  const float aps = E().airPerSecond();
  snprintf(b, sizeof(b), "%d ms", int(aps + 0.5f));
  kpi(14 + 2 * kw, ky, kw, kh, L("No ar por 1 s", "Air per 1 s"), b, L("de voz", "of speech"), C_BLUE);
  const SfAdvice adv = sfAdvice();
  // tabela por spreading factor (com o codec e a largura atuais)
  const int ty = ky + kh + 7, RH = 15;
  txt(12, ty, "SF", C_FAINT, F_SMALL, textdatum_t::middle_left);
  txt(44, ty, L("alcance", "range"), C_FAINT, F_SMALL, textdatum_t::middle_left);
  txt(118, ty, L("no ar", "on air"), C_FAINT, F_SMALL, textdatum_t::middle_right);
  txt(188, ty, L("voz / hora", "voice / hour"), C_FAINT, F_SMALL, textdatum_t::middle_right);
  txt(W - 12, ty, L("em direto", "live"), C_FAINT, F_SMALL, textdatum_t::middle_right);
  for (int k = 0; k < 6; k++) {
    const int sf = 7 + k, y = ty + 7 + k * RH;
    voice::Radio r = s.radio;
    r.sf = uint8_t(sf);
    hitAdd(0, y, W, RH, HK_ROW, k, &airSel);
    if (k == airSel) selRow(3, y, W - 8, RH, 6);
    const bool cur = sf == c.sf, sug = sf == adv.sf;
    snprintf(b, sizeof(b), "SF%d", sf);
    if (sug) cv.fillCircle(7, y + RH / 2, 2, C_GOLD);
    txt(12, y + RH / 2, b, cur ? C_ACCENT : sug ? C_GOLD : C_TEXT, cur || sug ? F_SMALLB : F_SMALL, textdatum_t::middle_left);
    // alcance em espaço livre: +2,5 dB por SF → ×1,33 na distância
    fmtDec(a, sizeof(a), powf(10.0f, 2.5f * k / 20.0f), 1);
    snprintf(b, sizeof(b), "\xC3\x97%s", a);
    txt(44, y + RH / 2, b, C_DIM, F_SMALL, textdatum_t::middle_left);
    const bool rt = voice::realtime(r, cd, s.enc, s.enc ? 0 : strlen(s.call));
    const float ap = voice::airPerSecondMs(r, cd, s.enc, s.enc ? 0 : strlen(s.call), !(s.live && rt));
    snprintf(b, sizeof(b), "%d %%", int(ap / 10 + 0.5f));
    txt(118, y + RH / 2, b, ap < 1000 ? C_TEXT : C_ORANGE, F_SMALL, textdatum_t::middle_right);
    if (unl) snprintf(b, sizeof(b), "%s", L("sem limite", "no limit"));
    else fmtMinutes(s.dutyPct * 36000.0f / ap, b, sizeof(b));
    txt(188, y + RH / 2, b, C_TEXT, F_SMALL, textdatum_t::middle_right);
    txt(W - 12, y + RH / 2, rt ? L("d\xC3\xA1", "possible") : L("s\xC3\xB3 gravada", "recorded only"), rt ? C_ACCENT : C_GOLD, F_SMALL,
        textdatum_t::middle_right);
  }
  // a última hora, minuto a minuto (todas as apps): o que sai da janela a seguir
  const voice::Stats& stt = E().stats();
  uint32_t mins[60];
  E().airMinutes(mins);
  const int cy = ty + 7 + 6 * RH + 4, cl = 12, cw = W - 24, ch = BOTTOM - 3 - (cy + 11);
  int oldest = -1;
  uint32_t peak = 0;
  for (int k = 0; k < 60; k++) {
    if (mins[k]) oldest = k;
    if (mins[k] > peak) peak = mins[k];
  }
  if (!unl && oldest >= 0) {
    fmtDec(a, sizeof(a), mins[oldest] / 1000.0, mins[oldest] < 10000 ? 1 : 0);
    snprintf(b, sizeof(b), L("liberta %s s daqui a %d min", "%s s frees up in %d min"), a, 60 - oldest);
  } else
    snprintf(b, sizeof(b), "%s", oldest < 0 ? L("nada emitido na \xC3\xBAltima hora", "nothing sent in the last hour") : "");
  if (stt.rxOtherKey) {  // há quem fale com outra senha (ou outro grupo no mesmo canal)
    snprintf(b, sizeof(b), L("outro grupo: %u", "other group: %u"), unsigned(stt.rxOtherKey));
    txt(cl, cy + 4, b, C_ORANGE, F_SMALL, textdatum_t::middle_left);
  } else
    txt(cl, cy + 4, b, C_DIM, F_SMALL, textdatum_t::middle_left);
  if (adv.sf) {
    char sn[12], sg[48];
    fmtDec(sn, sizeof(sn), adv.worst, 1);
    snprintf(sg, sizeof(sg), L("sugerido SF%d \xC2\xB7 pior SNR %s dB", "suggested SF%d \xC2\xB7 worst SNR %s dB"), adv.sf, sn);
    txt(cl + cw, cy + 4, sg, C_GOLD, F_SMALL, textdatum_t::middle_right);
  }
  const int by = cy + 11;
  cv.drawFastHLine(cl, by + ch, cw, C_LINE);
  // escala: o minuto mais cheio, ou o que caberia num minuto se o limite se gastasse por igual
  const uint32_t ref = unl ? peak : max<uint32_t>(peak, E().airLimitMs() / 60);
  for (int k = 0; k < 60 && ref; k++) {
    if (!mins[k]) continue;
    const int x = cl + cw - 1 - (k + 1) * cw / 60 + 1, bw = cw / 60 - 1;
    int h = int(int64_t(ch) * mins[k] / ref);
    if (h < 1) h = 1;
    cv.fillRect(x, by + ch - h, bw > 1 ? bw : 1, h, k == oldest && !unl ? C_GOLD : C_BLUE);
  }
  drawHint(L("\xE2\x86\x91\xE2\x86\x93|ver;OK|usar este SF (o grupo muda junto);mais SF|mais alcance, mais tempo no ar;alcance|relativo, em espa\xC3\xA7o livre;barras|cada minuto da \xC3\xBAltima hora (dourada: a pr\xC3\xB3xima a sair);ponto dourado|SF sugerido pelo pior SNR",
             "\xE2\x86\x91\xE2\x86\x93|browse;OK|use this SF (the group changes together);higher SF|more range, more airtime;range|relative, in free space;bars|each minute of the last hour (gold: next to leave);gold dot|SF suggested by the worst SNR"));
}

static void handleAir(const InputEvent& ev) {
  if (ev.kind == IN_UP) { if (airSel > 0) airSel--; return; }
  if (ev.kind == IN_DOWN) { if (airSel < 5) airSel++; return; }
  const bool click = ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r');
  if (click && !E().sending()) {
    vcfg::get().sf = uint8_t(7 + airSel);
    D.saveCfg();
    D.applyCfg();
    char b[40];
    snprintf(b, sizeof(b), L("SF%d em uso (todos no grupo t\xC3\xAAm de usar o mesmo)", "SF%d in use (the whole group must match)"), 7 + airSel);
    toast(b);
  }
}

// ── Configuração ────────────────────────────────────────────────────────────
enum CfgField {
  CF_H_ID, CF_NAME, CF_CALL,
  CF_H_CH, CF_PROFILE, CF_FREQ, CF_BW, CF_SF, CF_CODEC, CF_POWER, CF_DUTY, CF_SEND, CF_RT, CF_CONFIRM,
  CF_H_SEC, CF_ENC, CF_PASS, CF_NEWPASS, CF_FP,
  CF_H_POS, CF_SHAREPOS, CF_COMPASS, CF_SOS,
  CF_H_SND, CF_VOL, CF_GAIN, CF_ROGER, CF_AUTO, CF_SAVE, CF_CLEAR,
  CF_MAP, CF_MAP_LAST = CF_MAP + MAPCF_ROWS - 1,
  CF_H_SYS, CF_LANG, CF_THEME, CF_TZ, CF_DST, CF_BRIGHT, CF_SCREEN, CF_TOUCH, CF_REBOOT, CF_LAUNCHER,
  CF_H_ABOUT, CF_NOTE_FIRST, CF_NOTE_LAST = CF_NOTE_FIRST + NOTE_LINES - 1,
  CF_COUNT
};
static int cfgSel = 1, cfgTop = 0;
static bool showPass = false;  // senha acabada de gerar: à vista para a ditar

static void cfgGet(int i, FieldView& fv) {
  vcfg::Config& c = vcfg::get();
  const bool ham = vcfg::profile(c.profile).ham, custom = c.profile == vcfg::P_CUSTOM;
  fv.value[0] = 0;
  fv.type = FT_ENUM;
  auto yes = [&](bool b) { fv.type = FT_BOOL; snprintf(fv.value, sizeof(fv.value), "%s", b ? L("sim", "on") : L("n\xC3\xA3o", "off")); };
  auto lab = [&](const char* pt, const char* en) { snprintf(fv.label, sizeof(fv.label), "%s", L(pt, en)); };
  auto num = [&](long v, const char* suffix = "") { fv.type = FT_NUM; snprintf(fv.value, sizeof(fv.value), "%ld%s", v, suffix); };
  auto text = [&](const char* v, bool secret = false) {
    fv.type = FT_TEXT;
    if (!v[0]) snprintf(fv.value, sizeof(fv.value), "%s", L("(vazio)", "(empty)"));
    else if (secret) snprintf(fv.value, sizeof(fv.value), "\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2");
    else snprintf(fv.value, sizeof(fv.value), "%s", v);
  };
  if (i == CF_H_ABOUT) { fv.type = FT_HEADER; lab("Aviso", "Notice"); return; }
  if (i >= CF_NOTE_FIRST && i <= CF_NOTE_LAST) { noteGet(i - CF_NOTE_FIRST, fv); return; }
  if (i >= CF_MAP && i <= CF_MAP_LAST) { mapCfgGet(i - CF_MAP, fv); return; }
  char a[16];
  switch (i) {
    case CF_H_ID: fv.type = FT_HEADER; lab("Identidade", "Identity"); break;
    case CF_NAME: lab("Nome (o que os outros v\xC3\xAA" "em)", "Name (what others see)"); text(c.name); break;
    case CF_CALL: lab(ham ? "Indicativo (obrigat\xC3\xB3rio)" : "Indicativo", ham ? "Callsign (required)" : "Callsign"); text(c.call); break;
    case CF_H_CH: fv.type = FT_HEADER; lab("Canal de voz", "Voice channel"); break;
    case CF_PROFILE: lab("Perfil", "Profile");
      snprintf(fv.value, sizeof(fv.value), "%s", langEn ? vcfg::profile(c.profile).nameEn : vcfg::profile(c.profile).namePt); break;
    case CF_FREQ:
      lab("  Frequ\xC3\xAAncia (MHz)", "  Frequency (MHz)");
      fmtDec(a, sizeof(a), vcfg::freqOf(c), 3);
      if (custom) { fv.type = FT_NUM; snprintf(fv.value, sizeof(fv.value), "%s", a); }
      else { fv.type = FT_INFO; snprintf(fv.value, sizeof(fv.value), "%s", a); }
      break;
    case CF_BW:
      lab("  Largura de banda", "  Bandwidth");
      snprintf(fv.value, sizeof(fv.value), "%u kHz", vcfg::bwOf(c));
      if (!custom) fv.type = FT_INFO;
      break;
    case CF_SF: lab("  Spreading factor", "  Spreading factor"); num(c.sf); break;
    case CF_CODEC: lab("  Codec2 (bps)", "  Codec2 (bps)");
      snprintf(fv.value, sizeof(fv.value), "%s", voice::codecById(c.mode) ? voice::codecById(c.mode)->name : "?"); break;
    case CF_POWER: lab("  Pot\xC3\xAAncia (dBm)", "  Power (dBm)"); num(c.powerDbm); break;
    case CF_DUTY: {
      fv.type = FT_INFO;
      lab("  Tempo no ar permitido", "  Airtime allowed");
      const float d = vcfg::dutyOf(c);
      if (ham) snprintf(fv.value, sizeof(fv.value), "%s", L("sem limite \xC2\xB7 T-Deck de 433 MHz", "no limit \xC2\xB7 433 MHz T-Deck"));
      else if (d >= 100) snprintf(fv.value, sizeof(fv.value), "%s", L("sem limite", "no limit"));
      else { fmtDec(a, sizeof(a), d, d < 1 ? 1 : 0); snprintf(fv.value, sizeof(fv.value), L("%s %% \xC2\xB7 %u s por hora", "%s %% \xC2\xB7 %u s per hour"), a, unsigned(d * 36)); }
      break;
    }
    case CF_SEND: lab("  Envio", "  Sending");
      snprintf(fv.value, sizeof(fv.value), "%s", c.live ? L("em direto", "live") : L("gravada, ao largar", "recorded, on release")); break;
    case CF_RT: fv.type = FT_INFO; lab("  Em direto neste canal", "  Live on this channel");
      snprintf(fv.value, sizeof(fv.value), "%s",
               E().realtimeLink() ? L("d\xC3\xA1", "possible")
               : c.live ? L("n\xC3\xA3o d\xC3\xA1: vai gravada", "not possible: sent recorded") : L("n\xC3\xA3o d\xC3\xA1", "not possible")); break;
    case CF_CONFIRM: lab("Confirmar as falas recebidas", "Confirm received messages"); yes(c.confirm); break;
    case CF_H_SEC: fv.type = FT_HEADER; lab("Cifra", "Encryption"); break;
    case CF_ENC:
      lab("Cifrar a voz (AES-256)", "Encrypt voice (AES-256)");
      if (ham) { fv.type = FT_INFO; snprintf(fv.value, sizeof(fv.value), "%s", L("n\xC3\xA3o (radioamador)", "no (amateur)")); }
      else yes(c.enc);
      break;
    case CF_PASS: lab("  Senha do grupo", "  Group passphrase"); text(c.pass, !showPass); break;
    case CF_NEWPASS: fv.type = FT_ACTION; lab("  Gerar senha nova", "  New random passphrase"); break;
    case CF_FP: {
      fv.type = FT_INFO;
      lab("  Impress\xC3\xA3o da chave", "  Key fingerprint");
      voice::keyFingerprint(E().settings().key, fv.value, sizeof(fv.value));
      if (!E().settings().key.set) snprintf(fv.value, sizeof(fv.value), "%s", L("sem chave", "no key"));
      break;
    }
    case CF_H_POS: fv.type = FT_HEADER; lab("Posi\xC3\xA7\xC3\xA3o", "Position"); break;
    case CF_SHAREPOS: lab("Enviar a posi\xC3\xA7\xC3\xA3o (GPS)", "Send position (GPS)"); yes(c.sharePos); break;
    case CF_COMPASS: lab("B\xC3\xBAssola na seta", "Pointer compass");
      snprintf(fv.value, sizeof(fv.value), "%s", c.compass ? L("norte em cima", "north up") : L("segue o rumo (GPS)", "course up (GPS)")); break;
    case CF_SOS: lab("Emerg\xC3\xAAncia: repetir a cada", "Emergency: repeat every"); num(c.sosMin, " min"); break;
    case CF_H_SND: fv.type = FT_HEADER; lab("Som", "Sound"); break;
    case CF_VOL: lab("Volume", "Volume"); num(c.volume, " / 10"); break;
    case CF_GAIN: lab("Ganho do micro", "Microphone gain"); num(c.micGain, " / 6"); break;
    case CF_ROGER: lab("Bip no fim de cada fala", "Beep at the end of each message"); yes(c.roger); break;
    case CF_AUTO: lab("Tocar logo o que chega", "Play what arrives at once"); yes(c.autoPlay); break;
    case CF_SAVE: lab("Guardar no cart\xC3\xA3o (.c2)", "Save to SD card (.c2)"); yes(c.saveSd);
      if (c.saveSd && D.savedCount) snprintf(fv.value, sizeof(fv.value), L("sim \xC2\xB7 %d", "on \xC2\xB7 %d"), D.savedCount());
      break;
    case CF_H_SYS: fv.type = FT_HEADER; lab("Sistema", "System"); break;
    case CF_LANG: lab("Idioma", "Language"); snprintf(fv.value, sizeof(fv.value), "%s", c.lang ? "English" : "Portugu\xC3\xAAs"); break;
    case CF_THEME: lab("Tema", "Theme"); snprintf(fv.value, sizeof(fv.value), "%s", c.theme ? L("claro", "light") : L("escuro", "dark")); break;
    case CF_TZ: lab("Fuso (min)", "Timezone (min)"); num(c.tzMin); break;
    case CF_DST: lab("Hora de ver\xC3\xA3o UE", "EU summer time"); yes(c.euDst); break;
    case CF_BRIGHT: lab("Brilho (1\xE2\x80\x93" "16)", "Brightness (1\xE2\x80\x93" "16)"); num(c.brightness); break;
    case CF_SCREEN: lab("Desligar ecr\xC3\xA3 (s, 0 = nunca)", "Screen off (s, 0 = never)"); num(c.screenOffS); break;
    case CF_TOUCH: lab("Ecr\xC3\xA3 t\xC3\xA1til", "Touchscreen"); yes(D.touchEnabled && D.touchEnabled()); break;
    case CF_CLEAR: fv.type = FT_ACTION; lab("Apagar as falas (ficam as favoritas)", "Delete messages (keeps favourites)"); break;
    case CF_REBOOT: fv.type = FT_ACTION; lab("Reiniciar", "Reboot"); break;
    case CF_LAUNCHER: fv.type = FT_ACTION; lab("Voltar ao Launcher", "Back to Launcher"); break;
  }
}

template <typename T>
static void clampAdd(T& v, int delta, int lo, int hi) {
  int x = int(v) + delta;
  v = T(x < lo ? lo : x > hi ? hi : x);
}

static void applyNow() {
  D.saveCfg();
  D.applyCfg();
}

static void cfgCommitEdit() {
  vcfg::Config& c = vcfg::get();
  switch (cfgSel) {
    case CF_NAME: snprintf(c.name, sizeof(c.name), "%s", editBuf); break;
    case CF_CALL:
      snprintf(c.call, sizeof(c.call), "%s", editBuf);
      for (char* p = c.call; *p; p++)
        if (*p >= 'a' && *p <= 'z') *p = char(*p - 32);
      break;
    case CF_PASS:
      if (editBuf[0] && strlen(editBuf) < 8) {
        toast(L("Senha curta: use pelo menos 8 letras", "Too short: use at least 8 characters"));
        return;
      }
      snprintf(c.pass, sizeof(c.pass), "%s", editBuf);
      showPass = false;
      busy(L("A preparar a chave\xE2\x80\xA6", "Deriving the key\xE2\x80\xA6"));
      break;
    default: return;
  }
  applyNow();
}

static void handleConfig(const InputEvent& ev) {
  vcfg::Config& c = vcfg::get();
  const bool mapRow = cfgSel >= CF_MAP && cfgSel <= CF_MAP_LAST;  // o bloco do mapa (kit)
  if (editing && mapRow) { mapCfgHandle(cfgSel - CF_MAP, ev); return; }
  if (editing) {
    if (ev.kind == IN_KEY && ev.key == '\r') { editing = false; cfgCommitEdit(); }
    else if (ev.kind == IN_KEY && ev.key == 0x08) backspaceUtf8(editBuf);
    else if (ev.kind == IN_KEY) {
      const size_t cap = cfgSel == CF_CALL ? voice::CALL_MAX : cfgSel == CF_NAME ? voice::NAME_BYTES : sizeof(c.pass) - 1;
      appendKey(editBuf, sizeof(editBuf), ev.key, cap);
    } else if (ev.kind == IN_CLICK && cfgSel == CF_NAME) cycleAccent(editBuf, sizeof(editBuf));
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
  if (mapRow) { mapCfgHandle(cfgSel - CF_MAP, ev); return; }
  const bool click = ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r');
  const int delta = ev.kind == IN_RIGHT ? 1 : ev.kind == IN_LEFT ? -1 : (click ? 1 : 0);
  if (!delta && !click) return;
  if (cfgSel >= CF_H_ABOUT) return;
  cfgGet(cfgSel, fv);
  if (fv.type == FT_INFO) return;
  if (E().sending() && cfgSel >= CF_PROFILE && cfgSel <= CF_FP) {
    toast(L("Espere: ainda a enviar", "Wait: still sending"));
    return;
  }
  if (fv.type == FT_TEXT) {
    if (!click) return;
    editing = true;
    const char* cur = cfgSel == CF_NAME ? c.name : cfgSel == CF_CALL ? c.call : "";
    snprintf(editBuf, sizeof(editBuf), "%s", cur);
    return;
  }
  static const uint16_t BWS[] = {125, 250, 500};
  switch (cfgSel) {
    case CF_PROFILE:
      c.profile = uint8_t((c.profile + vcfg::P_COUNT + delta) % vcfg::P_COUNT);
      if (c.powerDbm > vcfg::profile(c.profile).maxDbm) c.powerDbm = vcfg::profile(c.profile).maxDbm;
      if (vcfg::profile(c.profile).ham) c.sf = c.sf < 7 ? 7 : c.sf;
      break;
    case CF_FREQ: {
      double f = c.freqMHz + delta * 0.025;
      if (f < 150) f = 150;
      if (f > 960) f = 960;
      c.freqMHz = float(f);
      break;
    }
    case CF_BW: {
      int k = 0;
      while (k < 2 && BWS[k] != c.bwKHz) k++;
      c.bwKHz = BWS[(k + 3 + delta) % 3];
      break;
    }
    case CF_SF: clampAdd(c.sf, delta, 7, 12); break;
    case CF_CODEC: {
      int k = 0;
      while (k < voice::codecCount() && voice::codecAt(k)->id != c.mode) k++;
      k = (k + voice::codecCount() + delta) % voice::codecCount();
      c.mode = voice::codecAt(k)->id;
      break;
    }
    case CF_POWER: clampAdd(c.powerDbm, delta, -9, vcfg::profile(c.profile).maxDbm); break;
    case CF_ENC: c.enc = !c.enc; break;
    case CF_SEND: c.live = !c.live; break;
    case CF_CONFIRM: c.confirm = !c.confirm; break;
    case CF_SHAREPOS: c.sharePos = !c.sharePos; break;
    case CF_COMPASS: c.compass = c.compass ? 0 : 1; break;
    case CF_SOS: {
      constexpr int N = int(sizeof(vcfg::SOS_MINUTES));
      int k = 0;
      while (k < N - 1 && vcfg::SOS_MINUTES[k] < c.sosMin) k++;
      c.sosMin = vcfg::SOS_MINUTES[(k + N + (delta ? delta : 1)) % N];
      break;
    }
    case CF_NEWPASS:
      if (!click) return;
      voice::randomPassphrase(c.pass, sizeof(c.pass), platform::random32);
      showPass = true;
      busy(L("A preparar a chave\xE2\x80\xA6", "Deriving the key\xE2\x80\xA6"));
      applyNow();
      toast(L("Dite a senha aos outros do grupo", "Read the passphrase out to the group"));
      return;
    case CF_VOL: clampAdd(c.volume, delta, 1, 10); break;
    case CF_GAIN: clampAdd(c.micGain, delta, 0, 6); break;
    case CF_ROGER: c.roger = !c.roger; break;
    case CF_AUTO: c.autoPlay = !c.autoPlay; break;
    case CF_SAVE: c.saveSd = !c.saveSd; break;
    case CF_LANG: c.lang = !c.lang; break;
    case CF_THEME: c.theme = c.theme ? 0 : 1; break;
    case CF_TZ: clampAdd(c.tzMin, delta * 30, -720, 840); break;
    case CF_DST: c.euDst = !c.euDst; break;
    case CF_BRIGHT: clampAdd(c.brightness, delta, 1, 16); backlightSet(c.brightness); break;
    case CF_SCREEN: clampAdd(c.screenOffS, delta * 30, 0, 3600); break;
    case CF_TOUCH: if (D.setTouch) D.setTouch(!(D.touchEnabled && D.touchEnabled())); return;
    case CF_CLEAR: {
      if (!click || !D.clearMsgs) return;
      static uint32_t armMs = 0;
      if (!armMs || millis() - armMs > 3000) {
        armMs = millis();
        toast(L("OK outra vez para apagar", "OK again to delete"));
        return;
      }
      armMs = 0;
      char b[64];
      snprintf(b, sizeof(b), L("%d falas apagadas", "%d messages deleted"), D.clearMsgs());
      msgSel = 0;
      toast(b);
      return;
    }
    case CF_REBOOT: if (!click) return; D.reboot(); return;
    case CF_LAUNCHER:
      if (!click) return;
      if (!D.rebootToLauncher()) toast(L("Launcher n\xC3\xA3o encontrado", "Launcher not found"));
      return;
    default: return;
  }
  applyNow();
}

static void drawConfig() {
  drawFieldList(CF_COUNT, cfgSel, cfgTop, cfgGet, BOTTOM);
  drawHint(editing ? L("Enter|confirmar;Del|apagar", "Enter|confirm;Del|delete")
           : adjusting ? L("\xE2\x86\x90\xE2\x86\x92|mudar;OK|confirmar", "\xE2\x86\x90\xE2\x86\x92|change;OK|done")
           : L("OK|mudar/editar;fica guardado logo;o grupo usa o mesmo canal e a mesma senha",
               "OK|change/edit;saved at once;the group shares channel and passphrase"));
}

// ── ciclo ───────────────────────────────────────────────────────────────────
static bool textEntryActive() { return editing; }

static bool arrowsChangeValues() {
  if (editing) return true;
  return tab == T_CONFIG && (adjusting || touchAdjust);
}

static void setTab(int t) {
  adjusting = false;
  editing = false;
  if (tab == T_CONFIG && t != T_CONFIG) showPass = false;
  tab = Tab(t);
  dirty = true;
}

static void goBack() {
  if (adjusting) { adjusting = false; dirty = true; return; }
  if (editing) editing = false;
  dirty = true;
}

void handle(const InputEvent& ev) {
  if (ev.kind == IN_NONE) return;
  noteUiInput();
  langEn = vcfg::get().lang;
  if (ev.kind == IN_LOCK) {
    if (screenOn && !locked) lockNow();
    return;
  }
  if (!screenOn || locked) {
    if (ev.kind != IN_CLICK) return;
    locked = false;
    screenOn = true;
    backlightSet(vcfg::get().brightness);
    dirty = true;
    return;
  }
  dirty = true;
  tabGrid = false;
  if (helpOpen) { helpOpen = false; return; }
  if (ev.kind == IN_KEY && ev.key == '?' && !textEntryActive()) { helpOpen = true; return; }
  if (scrollWake(ev)) return;
  if ((ev.kind == IN_LEFT || ev.kind == IN_RIGHT) && !arrowsChangeValues()) {
    const int nt = tab + (ev.kind == IN_RIGHT ? 1 : -1);
    if (nt >= 0 && nt < T_COUNT) setTab(nt);
    return;
  }
  if (ev.kind == IN_KEY && ev.key >= '1' && ev.key < '1' + T_COUNT && !textEntryActive()) {
    setTab(ev.key - '1');
    return;
  }
  switch (tab) {
    case T_TALK: handleTalk(ev); break;
    case T_MSGS: handleMsgs(ev); break;
    case T_MAP: handleMap(ev); break;
    case T_AIR: handleAir(ev); break;
    case T_CONFIG: handleConfig(ev); break;
    default: break;
  }
}

static const TouchHooks touchHooks = {
    handle,
    setTab,
    goBack,
    [] { return tab == T_MAP; },
    [](int idx) {
      MapScene s = buildScene();
      if (idx < 0 || idx >= s.n) return;
      if (mapFocus == s.pts[idx].id) mapPlay(s);  // segundo toque: ouve a última fala
      else mapFocus = s.pts[idx].id;
      dirty = true;
    },
    [](int dx, int dy) { mapPanBy(dx, dy, mapZoom, mapKmPerPx); dirty = true; },
    [](const Hit* h) {  // toque longo numa fala: favorita
      if (tab != T_MSGS || h->kind != HK_ROW || h->sel != &msgSel) return;
      if (const voice::Message* m = E().store().at(h->value)) {
        msgSel = h->value;
        toggleFav(*m);
        dirty = true;
      }
    },
};

void touch(uint8_t n, const int16_t* xs, const int16_t* ys) {
  langEn = vcfg::get().lang;
  if (!screenOn || locked) {
    gestures = GestureDetector();
    return;
  }
  // o botão de falar: falar enquanto o dedo lá estiver
  if (tab == T_TALK && !helpOpen && !tabGrid) {
    if (n && !pttTouch) {
      const int dx = xs[0] - BTN_X, dy = ys[0] - BTN_Y;
      if (dx * dx + dy * dy <= (BTN_R + 6) * (BTN_R + 6)) {
        noteUiInput();
        pttTouch = true;
        if (!talkNow(true)) pttTouch = true;  // fica preso até largar (não vira toque)
        gestures = GestureDetector();
        return;
      }
    }
    if (pttTouch) {
      if (!n) {
        pttTouch = false;
        if (E().talking()) talkNow(false);
      }
      return;
    }
  }
  if (touchFeed(touchHooks, millis(), n, xs, ys)) dirty = true;
}

static uint32_t seenStore = 0, lastSec = 0;
static bool wasTalking = false;

bool animating() { return uiAnim; }

void loop() {
  const uint32_t now = millis();
  const vcfg::Config& c = vcfg::get();
  langEn = c.lang;
  if (useTheme(c.theme)) dirty = true;
  const bool active = E().talking() || E().sending() || E().playingId() || E().rxActive();
  if (screenOn && !locked && c.screenOffS && !active && now - input::lastActivityMs() > c.screenOffS * 1000UL) lockNow();
  // chega uma fala com o ecrã apagado: acende (sem destravar)
  if (!screenOn && E().rxActive()) {
    screenOn = true;
    backlightSet(c.brightness);
    dirty = true;
  }
  if (touchTick(touchHooks, now)) dirty = true;
  if (E().store().version() != seenStore) { seenStore = E().store().version(); dirty = true; }
  const uint32_t sec = now / 1000;
  if (sec != lastSec) { lastSec = sec; dirty = true; }
  if (wasTalking && !E().talking() && E().autoStopped()) {
    const voice::Message* m = E().txMessage();
    toast(m && m->durationMs() + 500 >= uint32_t(voice::MAX_SECONDS) * 1000
              ? L("M\xC3\xA1ximo de 60 s: a fala segue assim", "60 s maximum: sending what you said")
              : L("Acabou o tempo no ar desta hora: a fala segue assim", "Out of airtime for this hour: sending what you said"));
  }
  wasTalking = E().talking();
  if (toastText[0] && now > toastUntil) { toastText[0] = 0; dirty = true; }
  if (!screenOn) return;
  if (!frameDue(now, lastDraw, dirty)) return;
  dirty = false;
  lastDraw = now;
  cv.fillScreen(C_BG);
  hitReset();
  touchUi = D.touchEnabled && D.touchEnabled();
  switch (tab) {
    case T_TALK: drawTalk(); break;
    case T_MSGS: drawMsgs(); break;
    case T_MAP: drawMap(); break;
    case T_AIR: drawAir(); break;
    case T_CONFIG: drawConfig(); break;
    default: break;
  }
  TopBarInfo tb;
  tb.title = tabName(tab);
  tb.tab = tab;
  tb.tabs = T_COUNT;
  static const uint8_t ICONS[T_COUNT] = {TI_MIC, TI_LIST, TI_MAP, TI_CHART, TI_GEAR};
  navIcons = ICONS;
  int unheard = 0;
  for (int i = 0; i < E().store().count(); i++) {
    const voice::Message* m = E().store().at(i);
    if (!m->mine && m->done && !m->heard) unheard++;
  }
  navUnread = unsigned(unheard);
  tb.unread = unsigned(unheard);
  if (E().talking() || E().sending()) { tb.alert = "TX"; tb.alertColor = C_RED; }
  else if (E().rxActive() || E().rxRecent(1500)) { tb.alert = "RX"; tb.alertColor = C_BLUE; }  // fica 1,5 s depois do último pacote
  else if (E().sosActive() || E().sosArmed()) { tb.alert = "SOS"; tb.alertColor = C_RED; }
  else if (E().canTalk() == voice::TB_DUTY) { tb.alert = "DUTY"; tb.alertColor = C_ORANGE; }
  else if (D.radioOk && !D.radioOk()) { tb.alert = "LoRa!"; tb.alertColor = C_RED; }
  drawTopBar(tb);
  if (tabGrid) drawTabGrid(T_COUNT, tab, tabName);
  drawToast();
  present();
}

void splash(const char* line) {
  langEn = vcfg::get().lang;
  ui::splash(BOOT_VOICE, FIELDDECK_VERSION, line);
}

void splashWait(uint32_t ms) { bootWait(ms); }
void splashDone() { bootDone(); }
void splashRedraw() { bootRedraw(); }

void begin(const VoiceDeps& deps) {
  D = deps;
  langEn = vcfg::get().lang;
  useTheme(vcfg::get().theme);
  initDisplay(vcfg::get().brightness);
}

}  // namespace ui
