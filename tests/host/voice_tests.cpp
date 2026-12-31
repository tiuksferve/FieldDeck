// voice_tests.cpp — o protocolo e o motor do FieldDeck Voz no Linux, com o
// Codec2 verdadeiro (a mesma biblioteca do T-Deck, sh123/esp32_codec2).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <deque>
#include <vector>

extern "C" {
#include "codec2.h"
}
#include "voice/engine.h"
#include "voice/micdsp.h"
#include "voice/vproto.h"

using namespace voice;

static int g_fail = 0, g_pass = 0;
#define CHECK(c)                                                    \
  do {                                                              \
    if (c) g_pass++;                                                \
    else {                                                          \
      g_fail++;                                                     \
      printf("FALHOU %s:%d  %s\n", __FILE__, __LINE__, #c);         \
    }                                                               \
  } while (0)

static uint32_t g_now = 1000;
static uint32_t nowMs() { return g_now; }
static uint32_t epochNow() { return 1767225600 + g_now / 1000; }
static uint32_t g_rnd = 12345;
static uint32_t rnd() { return g_rnd = g_rnd * 1103515245u + 12345u; }

// Voz sintética: vogais com tom a variar (100–180 Hz), formantes simples e pausas.
static void speech(int16_t* out, int n, int t0) {
  for (int i = 0; i < n; i++) {
    const double t = (t0 + i) / 8000.0;
    const double f0 = 140 + 40 * sin(2 * M_PI * 0.7 * t);
    const double env = 0.5 + 0.5 * sin(2 * M_PI * 1.3 * t);
    double s = 0;
    for (int h = 1; h <= 20; h++) {
      const double fh = f0 * h;
      if (fh > 3600) break;
      const double formant = exp(-pow((fh - 700) / 300, 2)) + 0.6 * exp(-pow((fh - 1200) / 350, 2)) + 0.3 * exp(-pow((fh - 2500) / 500, 2));
      s += formant * sin(2 * M_PI * fh * t + h);
    }
    out[i] = int16_t(6000 * env * s);
  }
}

static double rms(const int16_t* s, int n) {
  double a = 0;
  for (int i = 0; i < n; i++) a += double(s[i]) * s[i];
  return sqrt(a / n);
}

static void testCodecTable() {
  for (int i = 0; i < codecCount(); i++) {
    const Codec* c = codecAt(i);
    CODEC2* c2 = codec2_create(c->id);
    CHECK(c2 != nullptr);
    if (!c2) continue;
    CHECK(codec2_bits_per_frame(c2) == c->bits);
    CHECK(codec2_samples_per_frame(c2) == c->ms * 8);
    CHECK(codec2_bytes_per_frame(c2) == c->bytes());
    CHECK(c->bps == c->bits * 1000 / c->ms);
    codec2_destroy(c2);
  }
  CHECK(codecById(MODE_700C)->bits == 28);
  CHECK(codecById(99) == nullptr);
}

static void testBits() {
  for (int i = 0; i < codecCount(); i++) {
    const Codec& c = *codecAt(i);
    uint8_t in[40 * 8], packed[40 * 8], out[40 * 8];
    // tramas ao acaso com os bits de enchimento a zero (como o codec2 as dá)
    for (int f = 0; f < 40; f++)
      for (int b = 0; b < c.bytes(); b++) {
        uint8_t v = uint8_t(rnd() >> 8);
        if (b == c.bytes() - 1 && c.bits % 8) v &= uint8_t(0xFF << (8 - c.bits % 8));
        in[f * c.bytes() + b] = v;
      }
    packBits(in, 40, c, packed);
    unpackBits(packed, 40, c, out);
    CHECK(memcmp(in, out, 40 * c.bytes()) == 0);
  }
}

static void testSuggestSf() {
  CHECK(sfSnrLimit(7) == -7.5f && sfSnrLimit(12) == -20);
  CHECK(suggestSf(7, 8) == 7);      // já no mais baixo
  CHECK(suggestSf(10, -4.5f) == 9); // SF9: −4,5 − (−12,5) = 8 dB de folga
  CHECK(suggestSf(10, 2) == 7);     // muita folga: o mais baixo
  CHECK(suggestSf(9, -6) == 9);     // 6,5 dB: está bem
  CHECK(suggestSf(9, -10) == 12);   // 2,5 dB: no limite; só o SF12 dá 8 dB (10)
  CHECK(suggestSf(8, -8) == 11);    // 2 dB: o 1.º com 8 dB é o SF11 (9,5)
  CHECK(suggestSf(12, -19) == 12);  // já no mais alto
}

static void testAirtime() {
  Radio r;
  r.sf = 7;
  r.bwKHz = 125;
  r.preamble = 8;
  // calculadora da Semtech: SF7/125, CR 4/5, preâmbulo 8, 10 bytes → 41,2 ms
  CHECK(airtimeMs(r, 10) == 42);
  r.sf = 11;
  r.bwKHz = 250;
  r.preamble = 16;
  const uint32_t lf = airtimeMs(r, 50);
  CHECK(lf > 600 && lf < 720);  // LongFast, 50 bytes ≈ 0,66 s
  // tempo real com SF7/250 a 1200 bps; não com SF11/250
  Radio fast;
  CHECK(realtime(fast, *codecById(MODE_1200), true, 0));
  CHECK(!realtime(r, *codecById(MODE_1200), true, 0));
  CHECK(realtime(r, *codecById(MODE_700C), true, 0) == false);
  const float a = airPerSecondMs(fast, *codecById(MODE_1200), true, 0);
  CHECK(a > 100 && a < 180);  // ~14 % do tempo de voz
  printf("  SF7/250 a 1200 bps: %.0f ms no ar por segundo de voz (10 %%/h: %.0f min de voz)\n", a, 360000 / a / 60);
  CHECK(snrFloor(7) == -7.5f && snrFloor(12) == -20.0f);
}

static void testAirtimeWindow() {
  Airtime w;
  CHECK(w.lastHourMs(0) == 0);
  w.add(10 * 60000, 1000);
  w.add(10 * 60000 + 5000, 500);
  w.add(30 * 60000, 2000);
  CHECK(w.lastHourMs(31 * 60000) == 3500);
  CHECK(w.lastHourMs(69 * 60000 + 59000) == 3500);
  CHECK(w.lastHourMs(70 * 60000) == 2000);  // o minuto 10 saiu
  CHECK(w.lastHourMs(90 * 60000) == 0);
  // com limite de 3 s e 3,5 s usados: 1 s livre só quando sair o minuto 10
  CHECK(w.waitForMs(31 * 60000, 3000, 1000) == 39 * 60000);
  CHECK(w.waitForMs(31 * 60000, 5000, 1000) == 0);
  CHECK(w.waitForMs(31 * 60000, 3000, 4000) == UINT32_MAX);
  // dá a volta ao balde: o mesmo índice uma hora depois começa do zero
  w.add(70 * 60000, 100);
  CHECK(w.lastHourMs(70 * 60000) == 2100);
}

// O tempo no ar guardado na NVS (hw/airguard): reiniciar não o apaga.
static void testAirLedgerRestore() {
  const uint32_t LIM = 360000;  // 10 %
  AirLedger a;
  a.add(5 * 60000, 20000);   // ao minuto 5 deste arranque
  a.add(40 * 60000, 15000);  // ao minuto 40
  CHECK(a.lastHourMs(41 * 60000) == 35000);
  AirRecord r;
  r.fill(a, 41 * 60000, 1800000000);  // guarda-se ao minuto 41, com hora
  CHECK(r.valid() && !r.empty() && r.epoch == 1800000000);
  CHECK(r.ms[36] == 20000 && r.ms[1] == 15000);

  // 1) reinício sem hora (corte de energia): conta tudo como recente
  AirLedger b;
  r.restoreInto(b, AirRecord::shiftMin(r.epoch, 0));
  CHECK(b.shift() == 0 && b.lastHourMs(0) == 35000);
  b.add(0, 1000);  // e o que se emite agora soma-se
  CHECK(b.lastHourMs(1000) == 36000);
  // o de há 36 min sai ao fim de 24 (+1 por cautela) minutos de arranque
  CHECK(b.lastHourMs(24 * 60000) == 36000);
  CHECK(b.lastHourMs(25 * 60000) == 16000);
  CHECK(b.lastHourMs(61 * 60000) == 0);

  // 2) com hora: os 30 min desligado descontam-se logo
  AirLedger d;
  r.restoreInto(d, AirRecord::shiftMin(r.epoch, r.epoch + 30 * 60 + 15));
  CHECK(d.shift() == 30);
  CHECK(d.lastHourMs(0) == 15000);  // 36 + 30 = 66 min: já saiu; 1 + 30 = 31: conta
  // 3) hora para trás, ou guardado sem hora: conta tudo (por cautela)
  CHECK(AirRecord::shiftMin(1800000000, 1700000000) == 0);
  CHECK(AirRecord::shiftMin(0, 1800000000) == 0);
  // 4) arranca sem hora e acerta quando ela chega (setShift)
  AirLedger e;
  r.restoreInto(e, 0);
  CHECK(e.lastHourMs(60000) == 35000);
  e.setShift(30);
  CHECK(e.lastHourMs(60000) == 15000);
  // 5) reinícios seguidos, sem hora: a idade continua a contar e acaba por sair
  AirLedger f;
  r.restoreInto(f, 0);
  for (int boot = 0; boot < 70; boot++) {
    AirRecord k;
    k.fill(f, 60000, 0);  // um minuto em cada arranque
    f = AirLedger();
    k.restoreInto(f, 0);
  }
  CHECK(f.lastHourMs(0) == 0);
  // 6) hora cheia de antes: não se emite até sair o primeiro minuto
  AirLedger g;
  uint32_t in[AirLedger::N] = {};
  for (int k = 0; k < 6; k++) in[k] = 60000;  // 6 min seguidos = 360 s
  g.restore(in, 0);
  CHECK(g.lastHourMs(0) == LIM);
  CHECK(g.waitForMs(0, LIM, 1) == 56 * 60000);  // o de há 5 min faz 61 daqui a 56
  CHECK(g.waitForMs(0, LIM, 60001) == 56 * 60000 + 60000);
  AirRecord gr;
  gr.fill(g, 0, 0);
  CHECK(gr.ms[0] == 60000 && gr.ms[5] == 60000 && gr.ms[6] == 0);
}

static void testKeys() {
  Key a, b, c, none;
  keyFromPassphrase("pato-bravo-azul", a);
  keyFromPassphrase("pato-bravo-azul", b);
  keyFromPassphrase("pato-bravo-azuL", c);
  keyFromPassphrase("", none);
  CHECK(a.set && b.set && c.set && !none.set);
  CHECK(memcmp(a.k, b.k, 32) == 0 && a.hash == b.hash);
  CHECK(memcmp(a.k, c.k, 32) != 0);
  CHECK(a.hash != 0);
  char fa[16], fc[16];
  keyFingerprint(a, fa, sizeof(fa));
  keyFingerprint(c, fc, sizeof(fc));
  CHECK(strlen(fa) == 9 && fa[4] == ' ' && strcmp(fa, fc) != 0);
  char p1[24], p2[24];
  randomPassphrase(p1, sizeof(p1), rnd);
  randomPassphrase(p2, sizeof(p2), rnd);
  CHECK(strlen(p1) == 19 && p1[4] == '-' && p1[9] == '-' && strcmp(p1, p2) != 0);
  for (const char* s = p1; *s; s++) CHECK(*s != '0' && *s != 'o' && *s != '1' && *s != 'l');
}

static void testPackets() {
  Key k, other;
  // chaves ao acaso nos testes (nunca chaves de canais verdadeiros)
  char pass[24];
  randomPassphrase(pass, sizeof(pass), rnd);
  keyFromPassphrase(pass, k);
  randomPassphrase(pass, sizeof(pass), rnd);
  keyFromPassphrase(pass, other);
  const Codec& c = *codecById(MODE_1200);
  uint8_t frames[25 * 6], back[25 * 8];
  for (auto& b : frames) b = uint8_t(rnd() >> 7);
  Packet p;
  p.enc = true;
  p.mode = MODE_1200;
  p.sender = 0xA1B2C3D4;
  p.stream = 77;
  p.first = 300;
  p.nFrames = 25;
  p.hasName = true;
  snprintf(p.name, sizeof(p.name), "Rui \xF0\x9F\x93\xA1");
  uint8_t buf[MAX_PACKET];
  const size_t n = buildPacket(p, frames, &k, buf, sizeof(buf));
  CHECK(n == packetSize(p, c) && n == HEADER + 1 + 1 + strlen(p.name) + 150 + TAG);
  // o nome e a voz não aparecem em claro
  CHECK(!memmem(buf, n, "Rui", 3));
  Packet q;
  CHECK(parsePacket(buf, n, &k, q, back, sizeof(back)) == PR_OK);
  CHECK(q.enc && !q.last && q.hasName && q.sender == p.sender && q.stream == 77 && q.first == 300 && q.nFrames == 25);
  CHECK(!strcmp(q.name, p.name));
  CHECK(memcmp(frames, back, sizeof(frames)) == 0);
  CHECK(parsePacket(buf, n, &other, q, back, sizeof(back)) == PR_OTHER_KEY);
  CHECK(parsePacket(buf, n, nullptr, q, back, sizeof(back)) == PR_NO_KEY);
  uint8_t bad[MAX_PACKET];
  memcpy(bad, buf, n);
  bad[30] ^= 1;  // um bit da voz
  CHECK(parsePacket(bad, n, &k, q, back, sizeof(back)) == PR_AUTH);
  memcpy(bad, buf, n);
  bad[11] ^= 1;  // o cabeçalho também está autenticado (não se muda a posição)
  CHECK(parsePacket(bad, n, &k, q, back, sizeof(back)) == PR_AUTH);
  CHECK(parsePacket(buf, 5, &k, q, back, sizeof(back)) == PR_NOT_VOICE);
  buf[0] = 0x94;  // um pacote Meshtastic qualquer
  CHECK(parsePacket(buf, n, &k, q, back, sizeof(back)) == PR_NOT_VOICE);
  // sem chave, sem cifra: radioamador, com o indicativo
  Packet h;
  h.enc = false;
  h.mode = MODE_700C;
  h.sender = 5;
  h.stream = 6;
  h.nFrames = 25;
  h.last = true;
  snprintf(h.call, sizeof(h.call), "CT7BRA");
  const Codec& c7 = *codecById(MODE_700C);
  uint8_t f7[25 * 4];
  for (int i = 0; i < 25; i++) {
    for (int b = 0; b < 4; b++) f7[i * 4 + b] = uint8_t(rnd() >> 9);
    f7[i * 4 + 3] &= 0xF0;  // 28 bits
  }
  const size_t hn = buildPacket(h, f7, nullptr, buf, sizeof(buf));
  CHECK(hn == HEADER + 1 + 6 + 1 + (25 * 28 + 7) / 8);
  CHECK(memmem(buf, hn, "CT7BRA", 6) != nullptr);  // identificação em claro
  CHECK(parsePacket(buf, hn, &k, q, back, sizeof(back)) == PR_OK);  // quem tem chave também ouve
  CHECK(!q.enc && q.last && !strcmp(q.call, "CT7BRA") && memcmp(back, f7, sizeof(f7)) == 0);
  (void)c7;
  // tramas por pacote: ~1 s, sem passar dos 255 bytes
  for (int i = 0; i < codecCount(); i++) {
    const Codec& ci = *codecAt(i);
    Packet x;
    x.enc = true;
    x.mode = ci.id;
    x.hasName = true;
    memset(x.name, 'n', NAME_BYTES);
    x.nFrames = uint8_t(framesPerPacket(ci, true, true, 0));
    if (packetSize(x, ci) > MAX_PACKET || x.nFrames * ci.ms > 1000) printf("  %s: %d tramas, %zu B\n", ci.name, x.nFrames, packetSize(x, ci));
    CHECK(packetSize(x, ci) <= MAX_PACKET);
    CHECK(x.nFrames * ci.ms <= 1000);
  }
  CHECK(framesPerPacket(c, true, false, 0) == 25);
  CHECK(framesPerPacket(*codecById(MODE_3200), true, false, 0) < 50);  // 3200: não cabe 1 s
}

// ── dois T-Deck ligados por um "ar" simulado ────────────────────────────────
struct Air {
  struct Pkt {
    std::vector<uint8_t> b;
    int from;
  };
  std::deque<Pkt> q;
  double loss = 0;
  int dropEvery = 0, n = 0;
  bool busy = false;
};
static Air g_air;
static Engine* g_eng[2];
static bool sendA(const uint8_t* b, size_t n) {
  g_air.q.push_back({std::vector<uint8_t>(b, b + n), 0});
  g_now += airtimeMs(g_eng[0]->settings().radio, n);
  return true;
}
static bool sendB(const uint8_t* b, size_t n) {
  g_air.q.push_back({std::vector<uint8_t>(b, b + n), 1});
  g_now += airtimeMs(g_eng[1]->settings().radio, n);
  return true;
}
static bool busyFn() { return g_air.busy; }
static void deliver() {
  while (!g_air.q.empty()) {
    Air::Pkt p = g_air.q.front();
    g_air.q.pop_front();
    g_air.n++;
    if (g_air.dropEvery && g_air.n % g_air.dropEvery == 0) continue;
    g_eng[1 - p.from]->onPacket(p.b.data(), p.b.size(), 6.5f, -95);
  }
}
static int g_finished = 0;
static void onFinished(const Message&) { g_finished++; }

static uint8_t* pool() { return static_cast<uint8_t*>(calloc(1, POOL_BYTES)); }

static Settings baseSettings(const char* name, const char* pass) {
  Settings s;
  snprintf(s.name, sizeof(s.name), "%s", name);
  keyFromPassphrase(pass, s.key);
  s.live = true;  // os testes 1–8 são do modo em direto; o 9 é o da fala gravada
  return s;
}

// Fala `secs` segundos em A (codificada a sério), com o motor a correr.
static void talk(Engine& a, CODEC2* enc, double secs, bool deliverLive = true) {
  const Codec& c = a.codec();
  const int spf = codec2_samples_per_frame(enc);
  std::vector<int16_t> pcm(spf);
  std::vector<uint8_t> fr(c.bytes());
  CHECK(a.talkStart());
  const int nFrames = int(secs * 1000 / c.ms);
  uint32_t audioMs = g_now;
  for (int i = 0; i < nFrames && a.talking(); i++) {
    speech(pcm.data(), spf, i * spf);
    codec2_encode(enc, fr.data(), pcm.data());
    audioMs += c.ms;
    if (g_now < audioMs) g_now = audioMs;  // o micro dita o ritmo (a emissão bloqueia e atrasa)
    a.talkFrame(fr.data());
    a.service();
    if (deliverLive) deliver();
  }
  a.talkStop();
  for (int i = 0; i < 40000 && a.sending(); i++) {
    a.service();
    g_now += 5;
    if (deliverLive) deliver();
  }
  deliver();
}

// Pacotes emitidos (de A), com o instante em que começou cada um.
static std::vector<std::pair<uint32_t, size_t>> g_txLog;
static bool sendLogA(const uint8_t* b, size_t n) {
  g_txLog.push_back({g_now, n});
  return sendA(b, n);
}

static void testEngine() {
  uint8_t *pa = pool(), *pb = pool();
  Store sa, sb;
  sa.begin(pa);
  sb.begin(pb);
  Engine A, B;
  g_eng[0] = &A;
  g_eng[1] = &B;
  char pass[24];
  randomPassphrase(pass, sizeof(pass), rnd);
  Hooks ha;
  ha.send = sendA;
  ha.channelBusy = busyFn;
  ha.nowMs = nowMs;
  ha.epoch = epochNow;
  ha.finished = onFinished;
  Hooks hb = ha;
  hb.send = sendB;
  A.begin(ha, &sa, 0x11111111);
  B.begin(hb, &sb, 0x22222222);
  A.configure(baseSettings("CT7BRA T-Deck", pass));
  B.configure(baseSettings("Rui", pass));
  CHECK(A.realtimeLink());
  CHECK(A.canTalk() == TB_OK);

  CODEC2* enc = codec2_create(MODE_1200);
  CODEC2* dec = codec2_create(MODE_1200);
  // 1) 5 s sem perdas, em tempo real
  g_finished = 0;
  talk(A, enc, 5.0);
  CHECK(!A.sending());
  CHECK(sa.count() == 1 && sa.at(0)->mine && sa.at(0)->done && sa.at(0)->frames == 125);
  CHECK(sb.count() == 1);
  const Message* m = sb.at(0);
  CHECK(m->done && m->frames == 125 && m->got == 125 && m->lossPct() == 0);
  CHECK(!strcmp(m->name, "CT7BRA T-Deck") && m->enc);
  CHECK(memcmp(m->data, sa.at(0)->data, 125 * 6) == 0);  // as tramas chegam iguais
  CHECK(m->packets == 5 || m->packets == 6);
  CHECK(g_finished == 2);  // a de A (enviada) e a de B (recebida)
  printf("  5 s de voz: %u pacotes, %u ms no ar (%.0f %%)\n", sa.at(0)->packets, unsigned(sa.at(0)->airMs),
         sa.at(0)->airMs / 50.0);
  // tocou sozinha em B (tempo real): tira as tramas e descodifica
  CHECK(B.playingId() == m->id);
  {
    uint8_t fr[8];
    std::vector<int16_t> out(320);
    int frames = 0, gaps = 0;
    double energy = 0;
    for (int i = 0; i < 400; i++) {
      Pull r = B.pull(fr);
      if (r == PULL_END) break;
      if (r == PULL_FRAME) {
        codec2_decode(dec, out.data(), fr);
        energy += rms(out.data(), 320);
        frames++;
      } else if (r == PULL_GAP) gaps++;
    }
    CHECK(frames == 125 && gaps == 0);
    CHECK(energy / frames > 300);  // a voz sai (não é silêncio)
    CHECK(B.playingId() == 0 && sb.at(0)->heard);
  }
  // a voz descodificada parece-se com a original (Codec2 não guarda a forma de
  // onda, mas a energia por trama segue a original)
  {
    CODEC2* e2 = codec2_create(MODE_1200);
    CODEC2* d2 = codec2_create(MODE_1200);
    std::vector<int16_t> pcm(320), out(320);
    uint8_t fr[8];
    double corr = 0, aa = 0, bb = 0, ma = 0, mb = 0;
    std::vector<double> ea, eb;
    for (int i = 0; i < 100; i++) {
      speech(pcm.data(), 320, i * 320);
      codec2_encode(e2, fr, pcm.data());
      codec2_decode(d2, out.data(), fr);
      ea.push_back(rms(pcm.data(), 320));
      eb.push_back(rms(out.data(), 320));
    }
    for (int i = 2; i < 100; i++) { ma += ea[i]; mb += eb[i]; }
    ma /= 98; mb /= 98;
    for (int i = 2; i < 100; i++) { corr += (ea[i] - ma) * (eb[i] - mb); aa += pow(ea[i] - ma, 2); bb += pow(eb[i] - mb, 2); }
    const double r = corr / sqrt(aa * bb);
    printf("  correla\xC3\xA7\xC3\xA3o da energia original/descodificada: %.2f\n", r);
    CHECK(r > 0.8);
    codec2_destroy(e2);
    codec2_destroy(d2);
  }

  // 2) perde-se um pacote em cada três: B fica com buracos e toca silêncio neles
  g_now += 10000;
  g_air.dropEvery = 3;
  g_air.n = 0;
  talk(A, enc, 6.0);
  g_air.dropEvery = 0;
  const Message* m2 = sb.at(0);
  CHECK(m2->id != m->id);
  CHECK(m2->got < m2->frames && m2->lossPct() >= 15 && m2->lossPct() < 45);
  // o último pacote pode ter-se perdido: acaba por tempo
  if (!m2->done) {
    g_now += 10000;
    B.service();
  }
  CHECK(m2->done);
  {
    B.play(m2->id);
    uint8_t fr[8];
    int frames = 0, gaps = 0;
    for (int i = 0; i < 400; i++) {
      Pull r = B.pull(fr);
      if (r == PULL_END) break;
      if (r == PULL_FRAME) frames++;
      else if (r == PULL_GAP) gaps++;
    }
    CHECK(frames == m2->got && frames + gaps == m2->frames);
  }

  // 3) chave diferente: B não ouve nada
  g_now += 10000;
  Settings other = baseSettings("Rui", "outra-senha-qualquer");
  B.configure(other);
  const int before = sb.count();
  talk(A, enc, 2.0);
  CHECK(sb.count() == before && B.stats().rxOtherKey > 0);

  // 4) radioamador: sem cifra, com o indicativo; quem tem chave também ouve
  g_now += 10000;
  Settings ham = baseSettings("CT7BRA", "");
  ham.ham = true;
  ham.dutyPct = 100;
  A.configure(ham);
  CHECK(A.canTalk() == TB_NO_CALL);
  snprintf(ham.call, sizeof(ham.call), "CT7BRA");
  A.configure(ham);
  CHECK(!A.settings().enc && A.canTalk() == TB_OK);
  talk(A, enc, 2.0);
  CHECK(sb.count() == before + 1 && !sb.at(0)->enc && !strcmp(sb.at(0)->call, "CT7BRA"));
  CHECK(B.stats().rxClear > 0);

  // 5) canal ocupado por outra fala: A espera (meio-duplex)
  g_now += 10000;
  A.configure(baseSettings("CT7BRA T-Deck", pass));
  B.configure(baseSettings("Rui", pass));
  CHECK(B.talkStart());
  {
    const Codec& c = B.codec();
    std::vector<int16_t> pcm(320);
    uint8_t fr[8];
    for (int i = 0; i < 30; i++) {
      speech(pcm.data(), 320, i * 320);
      codec2_encode(enc, fr, pcm.data());
      g_now += c.ms;
      B.talkFrame(fr);
      B.service();
      deliver();
    }
  }
  CHECK(A.canTalk() == TB_BUSY_RX);
  B.talkStop();
  for (int i = 0; i < 50 && B.sending(); i++) { B.service(); deliver(); }
  g_now += 3000;
  CHECK(A.canTalk() == TB_OK);

  // 6) duty cycle: SF11 e 1 %/h → pouco tempo; a fala pára sozinha no limite
  g_now += 3600000;
  Settings slow = baseSettings("CT7BRA T-Deck", pass);
  slow.radio.sf = 11;
  slow.radio.bwKHz = 250;
  slow.dutyPct = 1;
  A.configure(slow);
  B.configure(slow);
  CHECK(!A.realtimeLink());
  const float left = A.talkSecondsLeft();
  printf("  SF11/250 com 1 %%/h: %.0f s de voz por hora\n", left);
  CHECK(left > 15 && left < 40);
  talk(A, enc, 50.0);
  CHECK(A.autoStopped());
  // os 10 % de margem ainda podem dar para uma fala curta: fala até não dar
  for (int k = 0; k < 3 && A.canTalk() == TB_OK; k++) talk(A, enc, 50.0);
  CHECK(A.airLastHourMs() <= A.airLimitMs());
  CHECK(A.canTalk() == TB_DUTY);
  uint32_t wait = 0;
  A.canTalk(&wait);
  CHECK(wait > 0 && wait <= 3600000);
  {  // previsões: 2 s de voz voltam primeiro do que 15 s; o histórico por minuto soma a hora
    const uint32_t w2 = A.waitForVoiceMs(2), w15 = A.waitForVoiceMs(15);
    CHECK(w2 > 0 && w2 <= w15 && w15 <= 3600000 + 120000 && A.waitForVoiceMs(3600) == UINT32_MAX);
    uint32_t mins[60], sum = 0;
    A.airMinutes(mins);
    for (uint32_t v : mins) sum += v;
    CHECK(sum == A.airLastHourMs() && mins[0] > 0);
  }
  // sem tempo real: B só toca no fim (a mensagem chegou toda)
  CHECK(sb.at(0)->done && B.playingId() == sb.at(0)->id);
  g_now += 3600000;
  CHECK(A.canTalk() == TB_OK);

  // 7) toque acidental (< 0,2 s): não sai nada
  const int na = sa.count();
  const uint32_t tx = A.stats().txPackets;
  A.configure(baseSettings("CT7BRA T-Deck", pass));
  CHECK(A.talkStart());
  uint8_t fr[8] = {};
  A.talkFrame(fr);
  A.talkStop();
  A.service();
  CHECK(sa.count() == na && A.stats().txPackets == tx && !A.sending());

  // 8) a loja dá a volta: fica com as MAX_MSGS mais recentes
  for (int i = 0; i < MAX_MSGS + 3; i++) {
    g_now += 5000;
    talk(A, enc, 0.5);
  }
  CHECK(sa.count() == MAX_MSGS);
  CHECK(sa.at(0)->id > sa.at(MAX_MSGS - 1)->id);

  // 9) fala gravada (o modo por defeito): nada sai enquanto se fala; ao largar,
  //    pacotes cheios com pausas entre eles; quem recebe toca quando chega toda
  g_now += 3600000;
  {
    Settings rs = baseSettings("CT7BRA T-Deck", pass);
    rs.live = false;
    Settings rb = baseSettings("Rui", pass);
    rb.live = false;
    Hooks hl = ha;
    hl.send = sendLogA;
    A.begin(hl, &sa, 0x11111111);
    A.configure(rs);
    B.configure(rb);
    CHECK(!A.liveTx() && A.realtimeLink());
    B.stopPlay();  // B ainda tinha a última fala do teste 8 em reprodução
    // o tempo no ar de 5 s: gravada gasta menos (menos pacotes, menos cabeçalhos)
    int npRec = 0, npLive = 0;
    const uint32_t airRec = messageAirMs(rs.radio, A.codec(), true, 0, true, 125, &npRec);
    const uint32_t airLive = messageAirMs(rs.radio, A.codec(), true, 0, false, 125, &npLive);
    printf("  5 s de voz: gravada %d pacotes / %u ms no ar; em direto %d pacotes / %u ms\n", npRec, unsigned(airRec), npLive,
           unsigned(airLive));
    CHECK(npRec < npLive && airRec < airLive);
    CHECK(airRec < 1000);  // 5 s de voz em menos de 1 s no ar
    g_txLog.clear();
    g_finished = 0;
    const uint32_t tx0 = A.stats().txPackets;
    // fala 5 s, a ver que nada sai até largar
    {
      const Codec& c = A.codec();
      std::vector<int16_t> pcm(320);
      uint8_t f8[8];
      CHECK(A.talkStart());
      for (int i = 0; i < 125; i++) {
        speech(pcm.data(), 320, i * 320);
        codec2_encode(enc, f8, pcm.data());
        g_now += c.ms;
        A.talkFrame(f8);
        A.service();
        deliver();
      }
      CHECK(A.stats().txPackets == tx0 && sb.at(0)->rec == false);  // ainda nada no ar
      int np = 0;
      A.airForFrames(sa.at(0)->frames, &np);
      CHECK(np == npRec);
      const uint32_t t0 = g_now;
      A.talkStop();
      CHECK(A.sending() && A.txPlanned() == npRec);
      bool playedEarly = false;
      for (int i = 0; i < 40000 && A.sending(); i++) {
        A.service();
        g_now += 5;
        deliver();
        if (B.playingId() && B.playingId() == sb.at(0)->id && !sb.at(0)->done) playedEarly = true;
      }
      CHECK(!playedEarly);  // B não toca a meio
      printf("  gravada: %d pacotes em %u ms depois de largar\n", int(g_txLog.size()), unsigned(g_now - t0));
    }
    CHECK(int(g_txLog.size()) == npRec);
    for (auto& p : g_txLog) CHECK(p.second <= MAX_PACKET);
    // entre pacotes, o canal fica livre pelo menos o tempo do pacote anterior
    for (size_t i = 1; i < g_txLog.size(); i++) {
      const uint32_t at = airtimeMs(rs.radio, g_txLog[i - 1].second);
      const uint32_t idle = g_txLog[i].first - g_txLog[i - 1].first - at;
      CHECK(idle >= (at < REC_GAP_MIN_MS ? REC_GAP_MIN_MS : at));
    }
    const Message* r9 = sb.at(0);
    CHECK(r9->rec && r9->done && r9->frames == 125 && r9->got == 125);
    CHECK(memcmp(r9->data, sa.at(0)->data, 125 * 6) == 0);
    CHECK(B.playingId() == r9->id);  // tocou sozinha quando chegou toda
    B.stopPlay();
    CHECK(sa.at(0)->airMs == airRec || sa.at(0)->airMs + 20 >= airRec);

    // canal ocupado por outro nó (um pacote Meshtastic): A espera, sem pressa
    g_now += 10000;
    g_txLog.clear();
    {
      std::vector<int16_t> pcm(320);
      uint8_t f8[8];
      CHECK(A.talkStart());
      for (int i = 0; i < 100; i++) {
        speech(pcm.data(), 320, i * 320);
        codec2_encode(enc, f8, pcm.data());
        g_now += 40;
        A.talkFrame(f8);
      }
      A.talkStop();
      g_air.busy = true;
      const uint32_t t0 = g_now;
      for (int i = 0; i < 300; i++) { A.service(); g_now += 5; }  // 1,5 s ocupado
      CHECK(g_txLog.empty());
      g_air.busy = false;
      for (int i = 0; i < 40000 && A.sending(); i++) { A.service(); g_now += 5; deliver(); }
      CHECK(!g_txLog.empty() && g_txLog[0].first >= t0 + 1500);
    }
    // ocupado para sempre: ao fim de REC_WAIT_MS sai na mesma
    g_now += 10000;
    g_txLog.clear();
    {
      uint8_t f8[8] = {1, 2, 3, 4, 5, 6};
      CHECK(A.talkStart());
      for (int i = 0; i < 30; i++) { g_now += 40; A.talkFrame(f8); }
      A.talkStop();
      g_air.busy = true;
      const uint32_t t0 = g_now;
      for (int i = 0; i < 2000 && A.sending(); i++) { A.service(); g_now += 5; }
      g_air.busy = false;
      CHECK(!A.sending() && g_txLog.size() == 1 && g_txLog[0].first >= t0 + REC_WAIT_MS);
      deliver();
    }
    // B a receber uma fala gravada: A não começa a falar até ela acabar (pausas incluídas)
    g_now += 10000;
    {
      B.configure(rb);
      std::vector<int16_t> pcm(320);
      uint8_t f8[8];
      CHECK(B.talkStart());
      for (int i = 0; i < 200; i++) {
        speech(pcm.data(), 320, i * 320);
        codec2_encode(enc, f8, pcm.data());
        g_now += 40;
        B.talkFrame(f8);
      }
      B.talkStop();
      bool sawFree = false;
      for (int i = 0; i < 40000 && B.sending(); i++) {
        B.service();
        g_now += 5;
        deliver();
        if (sa.at(0)->rec && !sa.at(0)->done && !sa.at(0)->mine && A.canTalk() == TB_OK) sawFree = true;
      }
      CHECK(!sawFree);
      CHECK(sa.at(0)->done && !sa.at(0)->mine && sa.at(0)->got == 200);
      A.stopPlay();
    }
  }

  codec2_destroy(enc);
  codec2_destroy(dec);
  free(pa);
  free(pb);
}

static void testC2File() {
  uint8_t h[C2_HEADER];
  c2Header(MODE_700C, h);
  uint8_t mode = 0;
  CHECK(c2Parse(h, sizeof(h), mode) && mode == MODE_700C);
  h[0] = 0;
  CHECK(!c2Parse(h, sizeof(h), mode));
}

// O microfone dá pares a 16 kHz: 1 s tem de dar 1 s de som a 8 kHz, com a mesma altura.
static void testMic() {
  audio::MicDown d;
  int16_t y, prev = 0;
  int n = 0, up = 0, peak = 0;
  for (int i = 0; i < 16000; i++) {
    const int16_t s = int16_t(4000 * sin(2 * M_PI * 440 * i / 16000.0) + 500);  // com componente contínua
    if (!d.feed(s, s, 2, y)) continue;
    n++;
    if (n > 4000) {  // depois de a componente contínua sair
      if (prev < 0 && y >= 0) up++;
      if (y > peak) peak = y;
    }
    prev = y;
  }
  CHECK(n == 8000);
  CHECK(up >= 219 && up <= 221);          // 440 Hz em meio segundo
  CHECK(peak > 15000 && peak < 17000);    // os dois microfones somam-se
  d.reset();
  for (int i = 0; i < 100; i++) d.feed(32767, 32767, 64, y);
  CHECK(y == 32767);                      // satura, não dá a volta
}

static double toneGain(double hz, double amp) {
  audio::VoiceTone t;
  std::vector<int16_t> out;
  for (int i = 0; i < 24000; i++) out.push_back(t.feed(int16_t(amp * sin(2 * M_PI * hz * i / 8000.0))));
  return rms(out.data() + 16000, 8000) / (amp / sqrt(2));
}

static void testVoiceTone() {
  CHECK(toneGain(60, 200) < 0.3);                              // graves fora
  CHECK(toneGain(2500, 100) / toneGain(400, 100) > 1.4);        // agudos levantados (abaixo do nivelador)
  const double q = toneGain(500, 1500) * 1500, l = toneGain(500, 12000) * 12000;
  CHECK(l / q < 1.6);                                          // 18 dB de diferença ficam em menos de 4
  CHECK(toneGain(500, 100) < 2);                               // o ruído das pausas não sobe
  {  // 1 s de ruído, 1 s de voz, 3 s de ruído: o ruído não pode encher as pausas
    audio::VoiceTone n;
    std::vector<int16_t> out;
    for (int i = 0; i < 40000; i++) {
      const double hiss = (int(rnd() >> 16) % 801 - 400);
      const double v = i >= 8000 && i < 16000 ? 6000 * sin(2 * M_PI * 500 * i / 8000.0) : 0;
      out.push_back(n.feed(int16_t(hiss + v)));
    }
    CHECK(rms(out.data() + 32000, 8000) < 0.7 * 231);       // nas pausas sai menos ruído do que entrou (231)
    CHECK(rms(out.data() + 12000, 3000) > 30 * rms(out.data() + 32000, 8000));  // entrou a 18
  }
  // quem começa logo a falar, baixo e sem pausa, não é tomado por ruído
  CHECK(toneGain(500, 1500) > 1);
  audio::VoiceTone t;
  int top = 0;
  for (int i = 0; i < 8000; i++) {
    const int v = t.feed(i % 40 < 20 ? 32767 : -32768);
    if (abs(v) > top) top = abs(v);
  }
  CHECK(top <= 32767 && top > 5000);
}

// Dois arranques com o mesmo relógio não podem repetir números de fala (nem o nonce da cifra).
static uint32_t firstStream(uint32_t base) {
  Store st;
  uint8_t* p = pool();
  st.begin(p);
  Engine e;
  Hooks h;
  h.send = [](const uint8_t*, size_t) { return true; };
  h.nowMs = [] { return uint32_t(1234); };
  e.begin(h, &st, 0x11111111, base);
  char pass[24];
  randomPassphrase(pass, sizeof(pass), rnd);
  e.configure(baseSettings("A", pass));
  CHECK(e.talkStart());
  const uint32_t s = st.at(0)->stream;
  free(p);
  return s;
}

static void testStreams() {
  CHECK(firstStream(1u << 16) == (1u << 16) + 1);
  CHECK(firstStream(2u << 16) == (2u << 16) + 1);
}

// ── posição do emissor (PF_POS) ─────────────────────────────────────────────
static bool g_fix = true;
static bool posA(Position& out) { return g_fix && makePosition(38.7071234, -9.1355678, true, 85.4f, 3500, out); }

static void testPosition() {
  Position ps;
  CHECK(makePosition(38.7071234, -9.1355678, true, 85.4f, 3500, ps));
  CHECK(ps.latE7 == 387071234 && ps.lonE7 == -91355678 && ps.altM == 85 && ps.ageS == 3 && ps.hasAlt());
  CHECK(makePosition(-33.9, 151.2, false, 0, 0, ps) && !ps.hasAlt());
  CHECK(!makePosition(0, 0, true, 10, 0, ps));                   // sem fix (0, 0)
  CHECK(!makePosition(91, 10, true, 10, 0, ps));                 // fora dos limites
  CHECK(!makePosition(38.7, -9.1, true, 10, 121000, ps));        // fix velho de mais
  CHECK(makePosition(38.7, -9.1, true, 10, 120000, ps) && ps.ageS == 120);
  // pacote cifrado com nome e posição: tudo dentro da cifra
  char pass[24];
  randomPassphrase(pass, sizeof(pass), rnd);
  Key k;
  keyFromPassphrase(pass, k);
  const Codec& c = *codecById(MODE_2400);
  Packet p;
  p.enc = true;
  p.mode = MODE_2400;
  p.sender = 9;
  p.stream = 10;
  p.hasName = true;
  snprintf(p.name, sizeof(p.name), "Rui");
  p.hasPos = posA(p.pos);
  CHECK(p.hasPos);
  p.nFrames = uint8_t(framesPerPacket(c, true, true, 0, true, true));
  std::vector<uint8_t> fr(size_t(p.nFrames) * c.bytes()), back(fr.size());
  for (auto& b : fr) b = uint8_t(rnd() >> 7);
  uint8_t buf[MAX_PACKET];
  const size_t n = buildPacket(p, fr.data(), &k, buf, sizeof(buf));
  CHECK(n && n <= MAX_PACKET && n == packetSize(p, c));
  CHECK(buf[1] & PF_POS);
  Packet q;
  CHECK(parsePacket(buf, n, &k, q, back.data(), back.size()) == PR_OK);
  CHECK(q.hasPos && q.pos.latE7 == p.pos.latE7 && q.pos.lonE7 == p.pos.lonE7 && q.pos.altM == 85 && q.pos.ageS == 3);
  CHECK(!strcmp(q.name, "Rui") && q.nFrames == p.nFrames && back == fr);
  // sem a posição cabem mais tramas; com ela, os pacotes cheios nunca passam dos 255 bytes
  for (int i = 0; i < codecCount(); i++) {
    const Codec& ci = *codecAt(i);
    for (int enc = 0; enc < 2; enc++) {
      Packet x;
      x.enc = enc;
      x.mode = ci.id;
      x.hasName = x.hasPos = true;
      memset(x.name, 'n', NAME_BYTES);
      if (!enc) memset(x.call, 'C', CALL_MAX);
      x.nFrames = uint8_t(framesPerPacket(ci, enc, true, enc ? 0 : CALL_MAX, true, true));
      CHECK(packetSize(x, ci) <= MAX_PACKET);
      CHECK(x.nFrames <= framesPerPacket(ci, enc, true, enc ? 0 : CALL_MAX, true, false));
    }
  }
  // radioamador (em claro), sem altitude
  Packet h;
  h.mode = MODE_2400;
  h.sender = 1;
  h.stream = 2;
  snprintf(h.call, sizeof(h.call), "CT7BRA");
  h.hasPos = makePosition(41.1, -8.6, false, 0, 0, h.pos);
  h.nFrames = 10;
  const size_t hn = buildPacket(h, fr.data(), nullptr, buf, sizeof(buf));
  CHECK(hn == HEADER + 1 + 6 + POS_BYTES + 1 + 60);
  CHECK(parsePacket(buf, hn, nullptr, q, back.data(), back.size()) == PR_OK && q.hasPos && !q.pos.hasAlt() &&
        q.pos.latE7 == 411000000);
  // um pacote com a bandeira mas sem os bytes da posição é rejeitado
  buf[1] |= PF_POS;
  Packet t = h;
  t.hasPos = false;
  const size_t tn = buildPacket(t, fr.data(), nullptr, buf, sizeof(buf));
  buf[1] |= PF_POS;
  CHECK(parsePacket(buf, tn, nullptr, q, back.data(), back.size()) == PR_BAD);
  // latitude fora dos limites: rejeitado
  h.pos.latE7 = 950000000;
  const size_t bn = buildPacket(h, fr.data(), nullptr, buf, sizeof(buf));
  CHECK(parsePacket(buf, bn, nullptr, q, back.data(), back.size()) == PR_BAD);

  // dois T-Deck: A partilha a posição, B recebe-a (fala gravada de 20 s: vários pacotes)
  uint8_t *pa = pool(), *pb = pool();
  Store sa, sb;
  sa.begin(pa);
  sb.begin(pb);
  Engine A, B;
  g_eng[0] = &A;
  g_eng[1] = &B;
  Hooks ha;
  ha.send = sendA;
  ha.channelBusy = busyFn;
  ha.nowMs = nowMs;
  ha.epoch = epochNow;
  ha.position = posA;
  Hooks hb = ha;
  hb.send = sendB;
  hb.position = nullptr;
  A.begin(ha, &sa, 0x31313131, 5u << 16);
  B.begin(hb, &sb, 0x42424242, 6u << 16);
  Settings s = baseSettings("CT7BRA", pass);
  s.live = false;
  s.mode = MODE_2400;
  s.sharePos = true;
  A.configure(s);
  Settings sbs = baseSettings("Rui", pass);
  sbs.mode = MODE_2400;
  B.configure(sbs);
  g_air = Air();
  CODEC2* enc = codec2_create(MODE_2400);
  talk(A, enc, 20.0);
  CHECK(sa.count() == 1 && sa.at(0)->hasPos && sa.at(0)->pos.latE7 == 387071234);
  CHECK(sb.count() == 1 && sb.at(0)->done && sb.at(0)->got == sb.at(0)->frames);
  CHECK(sb.at(0)->hasPos && sb.at(0)->pos.latE7 == 387071234 && sb.at(0)->pos.lonE7 == -91355678);
  CHECK(sb.at(0)->pos.altM == 85 && int32_t(g_now - sb.at(0)->posMs) >= 3000);
  // o 1.º pacote perde-se: a posição chega no 5.º
  g_air = Air();
  g_air.dropEvery = 1000;
  g_air.n = 999;  // o próximo (o 1.º desta fala) perde-se
  talk(A, enc, 20.0);
  CHECK(sb.count() == 2 && sb.at(0)->hasPos && sb.at(0)->got < sb.at(0)->frames);
  // sem fix: sai sem posição (e B não inventa nenhuma)
  g_fix = false;
  g_air = Air();
  talk(A, enc, 5.0);
  CHECK(sb.count() == 3 && !sb.at(0)->hasPos && sb.at(0)->done);
  g_fix = true;
  // sem partilhar: nenhum pacote leva a posição, e cabe a mesma voz de antes
  s.sharePos = false;
  A.configure(s);
  g_air = Air();
  talk(A, enc, 5.0);
  CHECK(sb.count() == 4 && !sb.at(0)->hasPos && !sa.at(0)->hasPos);
  // RX na barra de cima: aceso logo depois de um pacote, apaga-se 1,5 s depois
  CHECK(B.rxRecent(1500));
  g_now += 1600;
  CHECK(!B.rxRecent(1500));
  {  // um pacote de outro grupo também acende o RX (o canal está a ser usado)
    Engine C;
    Store sc;
    uint8_t* pc = pool();
    sc.begin(pc);
    Hooks hc;
    hc.nowMs = nowMs;
    C.begin(hc, &sc, 0x77777777, 7u << 16);
    C.configure(baseSettings("C", "outra-senha-longa"));
    CHECK(!C.rxRecent(1500));
    Packet op;
    op.enc = true;
    op.mode = MODE_2400;
    op.sender = 1;
    op.stream = 2;
    op.nFrames = 3;
    uint8_t ob[MAX_PACKET], fr3[3 * 6] = {};
    const size_t on = buildPacket(op, fr3, &A.settings().key, ob, sizeof(ob));
    C.onPacket(ob, on, 5, -100);
    CHECK(C.stats().rxOtherKey == 1 && C.rxRecent(1500) && sc.count() == 0);
    free(pc);
  }
  codec2_destroy(enc);
  free(pa);
  free(pb);
}

// ── versão 2: intercalada, confirmações e reenvios ─────────────────────────
static Engine* g_e3[3];
static std::vector<std::vector<uint8_t>> g_sentBy[3];
static bool (*g_drop3)(int from, int to, const std::vector<uint8_t>& b) = nullptr;
static std::deque<std::pair<int, std::vector<uint8_t>>> g_q3;
static bool send3(int i, const uint8_t* b, size_t n) {
  g_sentBy[i].emplace_back(b, b + n);
  g_q3.push_back({i, std::vector<uint8_t>(b, b + n)});
  g_now += airtimeMs(g_e3[i]->settings().radio, n);
  return true;
}
static bool send30(const uint8_t* b, size_t n) { return send3(0, b, n); }
static bool send31(const uint8_t* b, size_t n) { return send3(1, b, n); }
static bool send32(const uint8_t* b, size_t n) { return send3(2, b, n); }
static void deliver3() {
  while (!g_q3.empty()) {
    auto p = g_q3.front();
    g_q3.pop_front();
    for (int to = 0; to < 3; to++)
      if (to != p.first && g_e3[to] && !(g_drop3 && g_drop3(p.first, to, p.second)))
        g_e3[to]->onPacket(p.second.data(), p.second.size(), -3.4f, -101);
  }
}
static void run3(uint32_t ms) {
  const uint32_t end = g_now + ms;
  while (int32_t(g_now - end) < 0) {
    for (Engine* e : g_e3)
      if (e) e->service();
    deliver3();
    g_now += 5;
  }
}
// Fala de n tramas de teste (trama i = i, i>>8, 0xA5…): dá para ver se cada uma chegou ao sítio certo.
static void fakeFrame(int i, uint8_t* f, int bytes) {
  for (int b = 0; b < bytes; b++) f[b] = uint8_t(b == 0 ? i : b == 1 ? i >> 8 : 0xA5 ^ b);
}
static void talk3(Engine& a, int n) {
  const Codec& c = a.codec();
  uint8_t f[16];
  CHECK(a.talkStart());
  for (int i = 0; i < n; i++) {
    fakeFrame(i, f, c.bytes());
    a.talkFrame(f);
    g_now += c.ms;
    a.service();
  }
  a.talkStop();
  for (int i = 0; i < 200000 && a.sending(); i++) run3(5);
}
static bool sameFrames(const Message& m, int n) {
  const Codec* c = codecById(m.mode);
  uint8_t f[16];
  for (int i = 0; i < n; i++) {
    if (!m.has(i)) return false;
    fakeFrame(i, f, c->bytes());
    if (memcmp(m.data + size_t(i) * c->bytes(), f, c->bytes())) return false;
  }
  return true;
}
static int g_dropK = -1, g_dropTo = -1, g_dropped = 0;
static bool dropOnce(int from, int to, const std::vector<uint8_t>& b) {
  // a primeira vez que passa o pacote k da fala de A, para `to` (−1 = todos): os reenvios passam
  if (from != 0 || (g_dropTo >= 0 && to != g_dropTo) || b.size() < HEADER || b[2] == MODE_CTRL) return false;
  const int first = b[11] | b[12] << 8;
  if (first != g_dropK) return false;
  if (g_dropped >= (g_dropTo >= 0 ? 1 : 2)) return false;  // 2 receptores: o original perde-se nos dois
  g_dropped++;
  return true;
}

static void testInterleaveAndAcks() {
  // ── protocolo ──
  Key k;
  keyFromPassphrase("teste-versao-dois", k);
  const Codec& c = *codecById(MODE_1200);
  uint8_t fr[40 * 6], out[MAX_PACKET * 8], buf[MAX_PACKET];
  for (int i = 0; i < 40; i++) fakeFrame(i, fr + i * 6, 6);
  Packet p;
  p.enc = true;
  p.mode = MODE_1200;
  p.sender = 7;
  p.stream = 9;
  p.first = 3;
  p.stride = 11;
  p.nFrames = 30;
  p.rec = true;
  size_t n = buildPacket(p, fr, &k, buf, sizeof(buf));
  Packet q;
  CHECK(n == HEADER + 1 + 30 * 6 + TAG && buf[14] == 11 && (buf[1] >> 5) == 2);
  CHECK(parsePacket(buf, n, &k, q, out, sizeof(out)) == PR_OK && q.stride == 11 && q.first == 3 && q.version == 2);
  CHECK(!memcmp(out, fr, 30 * 6));
  buf[14] = 12;  // o passo vai autenticado
  CHECK(parsePacket(buf, n, &k, q, out, sizeof(out)) == PR_AUTH);
  p.stride = 0;
  CHECK(!buildPacket(p, fr, &k, buf, sizeof(buf)));
  // versão 1 (sem o byte do passo): ainda se lê
  p = Packet();
  p.mode = MODE_1200;
  p.sender = 7;
  p.stream = 9;
  p.nFrames = 4;
  p.hasName = true;
  snprintf(p.name, sizeof(p.name), "Velho");
  n = buildPacket(p, fr, nullptr, buf, sizeof(buf));
  CHECK(n);
  memmove(buf + 14, buf + 15, n - 15);
  buf[1] = uint8_t((buf[1] & 0x1F) | (1 << 5));
  CHECK(parsePacket(buf, n - 1, nullptr, q, out, sizeof(out)) == PR_OK && q.version == 1 && q.stride == 1 && q.nFrames == 4);
  CHECK(!strcmp(q.name, "Velho") && !memcmp(out, fr, 4 * 6));
  // controlo: cifrado e às claras, com os pacotes em falta
  Packet a;
  a.enc = true;
  a.mode = MODE_CTRL;
  a.sender = 5;
  a.stream = 77;
  a.ctrlType = CTRL_HEARD;
  a.ofSender = 0x31313131;
  a.ofStream = 0x50001;
  a.snr = -12;
  a.nMiss = 3;
  a.miss[0] = 1, a.miss[1] = 4, a.miss[2] = 200;
  a.hasName = true;
  snprintf(a.name, sizeof(a.name), "Rui");
  n = buildPacket(a, nullptr, &k, buf, sizeof(buf));
  CHECK(n == HEADER + 1 + 3 + 11 + 3 + TAG && buf[2] == MODE_CTRL && buf[14] == 0);
  CHECK(parsePacket(buf, n, &k, q, out, sizeof(out)) == PR_OK && q.ctrl() && q.ctrlType == CTRL_HEARD);
  CHECK(q.ofSender == 0x31313131 && q.ofStream == 0x50001 && q.snr == -12 && q.nMiss == 3 && q.miss[2] == 200);
  CHECK(!strcmp(q.name, "Rui"));
  a.enc = false;
  snprintf(a.call, sizeof(a.call), "CT7BRA");
  n = buildPacket(a, nullptr, nullptr, buf, sizeof(buf));
  CHECK(n && parsePacket(buf, n, nullptr, q, out, sizeof(out)) == PR_OK && q.ctrl() && !strcmp(q.call, "CT7BRA"));
  a.nMiss = MAX_MISS + 1;
  CHECK(!buildPacket(a, nullptr, nullptr, buf, sizeof(buf)));
  CHECK(ctrlAirMs(Radio(), true, 0, 0) < ctrlAirMs(Radio(), true, 0, 10) && ctrlAirMs(Radio(), true, 0, 0) < 80);
  // tamanhos: gravada com P pacotes iguais
  const int P = interleavePackets(c, true, 0, 1000, true);
  CHECK(P == (1000 + framesPerPacket(c, true, true, 0, true, true) - 1) / framesPerPacket(c, true, true, 0, true, true));
  int sum = 0, mx = 0, mn = 999;
  for (int i = 0; i < P; i++) {
    const int f = interleaveFrames(1000, P, i);
    sum += f;
    mx = f > mx ? f : mx;
    mn = f < mn ? f : mn;
  }
  CHECK(sum == 1000 && mx - mn <= 1);
  int pk = 0;
  messageAirMs(Radio(), c, true, 0, true, 1000, &pk, true);
  CHECK(pk == P);

  // ── três T-Deck: A fala, B e C ouvem ──
  uint8_t* pa = pool();
  uint8_t* pb = pool();
  uint8_t* pc = pool();
  Store sa, sb, sc;
  sa.begin(pa);
  sb.begin(pb);
  sc.begin(pc);
  Engine A, B, C;
  g_e3[0] = &A, g_e3[1] = &B, g_e3[2] = &C;
  for (auto& v : g_sentBy) v.clear();
  Hooks h;
  h.nowMs = nowMs;
  h.epoch = epochNow;
  h.send = send30;
  A.begin(h, &sa, 0x31313131, 11u << 16);
  h.send = send31;
  B.begin(h, &sb, 0x42424242, 12u << 16);
  h.send = send32;
  C.begin(h, &sc, 0x53535353, 13u << 16);
  const char* pass = "grupo-de-teste-v2";
  Settings s = baseSettings("CT7BRA", pass);
  s.live = false;
  A.configure(s);
  B.configure(baseSettings("Rui", pass));
  C.configure(baseSettings("Ana", pass));
  g_q3.clear();

  // 1) sem perdas: intercalada, chega toda, e A fica a saber que B e C a ouviram
  g_drop3 = nullptr;
  talk3(A, 600);  // 24 s a 1200
  run3(6000);
  const int P1 = sa.at(0)->stride;
  CHECK(P1 > 2 && P1 == interleavePackets(c, true, 0, 600, false) && int(g_sentBy[0].size()) == P1);
  for (int i = 0; i < P1; i++) {  // o pacote i leva as tramas i, i+P, i+2P…
    CHECK(parsePacket(g_sentBy[0][i].data(), g_sentBy[0][i].size(), &s.key, q, out, sizeof(out)) == PR_OK);
    CHECK(q.first == i && q.stride == P1 && q.hasName && q.nFrames == interleaveFrames(600, P1, i) && q.last == (i == P1 - 1));
    uint8_t f[6];
    fakeFrame(i + P1, f, 6);
    CHECK(q.nFrames < 2 || !memcmp(out + 6, f, 6));
  }
  CHECK(sb.at(0)->done && sb.at(0)->got == 600 && sameFrames(*sb.at(0), 600));
  CHECK(sc.at(0)->done && sameFrames(*sc.at(0), 600));
  CHECK(sa.at(0)->nHeard == 2 && sa.at(0)->resent == 0);
  {
    bool rui = false, ana = false;
    for (int i = 0; i < sa.at(0)->nHeard; i++) {
      const Heard& hd = sa.at(0)->heardBy[i];
      rui |= hd.id == 0x42424242 && !strcmp(hd.name, "Rui") && hd.snr == -3 && hd.miss == 0;
      ana |= hd.id == 0x53535353 && !strcmp(hd.name, "Ana");
    }
    CHECK(rui && ana);
  }
  CHECK(B.stats().txAcks == 1 && C.stats().txAcks == 1 && A.stats().rxAcks == 2 && A.stats().txResent == 0);

  // 2) B perde o pacote 2: pede-o, A reenvia-o igual, byte a byte, e B fica completa antes de tocar
  g_drop3 = dropOnce;
  g_dropK = 2, g_dropTo = 1, g_dropped = 0;
  const size_t before = g_sentBy[0].size();
  talk3(A, 600);
  CHECK(sb.at(0)->closed && !sb.at(0)->done);  // à espera do reenvio
  run3(12000);
  CHECK(g_dropped == 1 && A.stats().txResent == 1 && B.stats().rxRecovered == 1);
  CHECK(sb.at(0)->done && sb.at(0)->got == 600 && sameFrames(*sb.at(0), 600));
  CHECK(g_sentBy[0].size() > before + size_t(P1) && g_sentBy[0][before + 2] == g_sentBy[0].back() ? true : false);
  {
    bool found = false;  // o reenvio é o mesmo pacote (o mesmo nonce, o mesmo conteúdo)
    for (size_t i = before + P1; i < g_sentBy[0].size(); i++) found |= g_sentBy[0][i] == g_sentBy[0][before + 2];
    CHECK(found);
  }
  CHECK(sa.at(0)->resent == 1);
  {
    int missB = -1;
    for (int i = 0; i < sa.at(0)->nHeard; i++)
      if (sa.at(0)->heardBy[i].id == 0x42424242) missB = sa.at(0)->heardBy[i].miss;
    CHECK(missB == 1);
  }

  // 3) B e C perdem o mesmo pacote: um só reenvio serve os dois
  g_dropK = 3, g_dropTo = -1, g_dropped = 0;
  talk3(A, 600);
  run3(12000);
  CHECK(g_dropped == 2 && A.stats().txResent == 2);
  CHECK(sb.at(0)->done && sameFrames(*sb.at(0), 600) && sc.at(0)->done && sameFrames(*sc.at(0), 600));

  // 4) perde-se o último pacote: B só dá pela fala parada, pede-o, e A ainda o reenvia
  g_dropK = P1 - 1, g_dropTo = 1, g_dropped = 0;
  talk3(A, 600);
  run3(20000);
  CHECK(g_dropped == 1 && A.stats().txResent == 3 && sb.at(0)->done && sameFrames(*sb.at(0), 600));

  // 5) B sem confirmações: não emite nada; a perda são cortes de uma trama espalhados, não um buraco
  Settings sbs = baseSettings("Rui", pass);
  sbs.confirm = false;
  B.configure(sbs);
  g_dropK = 1, g_dropTo = 1, g_dropped = 0;
  const uint32_t acksB = B.stats().txAcks;
  talk3(A, 600);
  run3(12000);
  const Message& mb = *sb.at(0);
  CHECK(B.stats().txAcks == acksB && mb.done && mb.got == 600 - interleaveFrames(600, P1, 1));
  bool scattered = true;
  for (int i = 1; i + 1 < 600; i++)
    if (!mb.has(i)) scattered &= mb.has(i - 1) && mb.has(i + 1);
  CHECK(scattered && !mb.has(1) && !mb.has(1 + P1) && mb.has(2));
  B.configure(baseSettings("Rui", pass));

  // 6) em direto: passo 1, confirmação sem pedidos nem reenvios
  Settings sl = s;
  sl.live = true;
  A.configure(sl);
  g_drop3 = nullptr;
  const uint32_t resent = A.stats().txResent;
  talk3(A, 150);
  run3(6000);
  CHECK(sb.at(0)->done && sb.at(0)->stride == 1 && sa.at(0)->nHeard == 2 && A.stats().txResent == resent);
  for (int i = 0; i < 3; i++) g_e3[i] = nullptr;
  g_drop3 = nullptr;
  free(pa);
  free(pb);
  free(pc);
}

// ── favoritas: no cartão e de volta; não saem da lista ──────────────────────
static void testFavourites() {
  uint8_t* pa = pool();
  Store sa;
  sa.begin(pa);
  Engine A;
  Hooks h;
  h.nowMs = nowMs;
  h.epoch = epochNow;
  h.send = [](const uint8_t*, size_t) { return true; };
  A.begin(h, &sa, 0x31313131, 21u << 16);
  Settings s = baseSettings("CT7BRA", "senha-das-favoritas");
  s.live = false;
  s.dutyPct = 100;
  A.configure(s);
  // uma fala "recebida" à mão, com tudo preenchido e uma trama perdida
  Message* m = sa.create(MODE_1200);
  m->sender = 0x42424242;
  m->stream = 77;
  snprintf(m->name, sizeof(m->name), "Ana \xF0\x9F\x8F\x95");
  m->enc = m->rec = m->done = m->closed = m->heard = true;
  m->epoch = epochNow() - 120;
  m->frames = 50;
  m->got = 49;
  m->packets = 3;
  m->rssi = -101;
  m->snr = -4.5f;
  m->hasPos = true;
  m->pos.latE7 = 386180000;
  m->pos.lonE7 = -91650000;
  m->pos.altM = 41;
  m->pos.ageS = 4;
  m->nHeard = 1;
  m->heardBy[0].id = 9;
  snprintf(m->heardBy[0].name, sizeof(m->heardBy[0].name), "Rui");
  m->heardBy[0].snr = 6;
  for (int i = 0; i < 50; i++) {
    for (int b = 0; b < 6; b++) m->data[i * 6 + b] = uint8_t(i * 7 + b);
    if (i != 13) m->have[i >> 3] |= uint8_t(1 << (i & 7));
  }
  std::vector<uint8_t> buf(FAV_MAX_BYTES);
  const size_t n = saveFav(*m, buf.data(), buf.size());
  uint32_t ep = 0;
  CHECK(n > 300 && n < 600 && favEpoch(buf.data(), n, ep) && ep == m->epoch);
  CHECK(!saveFav(*m, buf.data(), n - 1));  // não cabe: nada
  // noutro arranque: volta igual
  uint8_t* pb = pool();
  Store sb;
  sb.begin(pb);
  Engine B;
  B.begin(h, &sb, 0x31313131, 22u << 16);
  B.configure(s);
  Message* r = B.loadFav(buf.data(), n, 5);
  CHECK(r && r->fav && r->favSlot == 5 && r->done && sb.count() == 1);
  CHECK(r->sender == m->sender && r->stream == 77 && !strcmp(r->name, m->name) && r->epoch == m->epoch);
  CHECK(r->frames == 50 && r->got == 49 && r->rssi == -101 && r->snr == -4.5f && r->rec && r->enc && !r->mine);
  CHECK(r->hasPos && r->pos.latE7 == 386180000 && r->pos.altM == 41 && r->pos.ageS == 4);
  CHECK(r->nHeard == 1 && !strcmp(r->heardBy[0].name, "Rui") && r->heardBy[0].snr == 6);
  CHECK(!memcmp(r->data, m->data, 300) && !r->has(13) && r->has(12) && r->has(49));
  CHECK(r->sf == 0 && int32_t(g_now - r->startMs) >= 119000);  // a idade vem da hora
  // estragado ou de outro formato: não entra
  CHECK(!B.loadFav(buf.data(), n - 1, 6) && sb.count() == 1);
  buf[0] = 'X';
  CHECK(!B.loadFav(buf.data(), n, 6) && sb.count() == 1);
  // a lista cheia: as favoritas ficam, sai a mais antiga das outras
  sa.begin(pa);
  for (int i = 0; i < MAX_MSGS; i++) {
    Message* x = sa.create(MODE_1200);
    x->done = true;
    x->stream = uint32_t(i);
    x->fav = i < 3;  // as 3 mais antigas são favoritas
  }
  CHECK(sa.favCount() == 3);
  for (int i = 0; i < 10; i++) {
    Message* x = sa.create(MODE_1200);
    x->done = true;
    x->stream = uint32_t(1000 + i);
  }
  int favs = 0, oldestOther = 1000;
  for (int i = 0; i < sa.count(); i++) {
    favs += sa.at(i)->fav;
    if (!sa.at(i)->fav && sa.at(i)->stream < 1000 && int(sa.at(i)->stream) < oldestOther) oldestOther = int(sa.at(i)->stream);
  }
  CHECK(sa.count() == MAX_MSGS && favs == 3 && oldestOther == 13);  // saíram as 3..12
  free(pa);
  free(pb);
}

// ── emergência: a fala repete-se com a posição, dentro do duty ──────────────
static int g_finishedA = 0;
static void testEmergency() {
  uint8_t *pa = pool(), *pb = pool();
  Store sa, sb;
  sa.begin(pa);
  sb.begin(pb);
  Engine A, B;
  g_e3[0] = &A, g_e3[1] = &B, g_e3[2] = nullptr;
  for (auto& v : g_sentBy) v.clear();
  g_q3.clear();
  g_drop3 = nullptr;
  g_fix = true;
  g_finishedA = 0;
  Hooks h;
  h.nowMs = nowMs;
  h.epoch = epochNow;
  h.send = send30;
  h.position = posA;
  h.finished = [](const Message&) { g_finishedA++; };
  A.begin(h, &sa, 0x31313131, 31u << 16);
  h.send = send31;
  h.position = nullptr;
  h.finished = nullptr;
  B.begin(h, &sb, 0x42424242, 32u << 16);
  const char* pass = "grupo-da-emergencia";
  Settings s = baseSettings("CT7BRA", pass);
  s.live = true;        // mesmo em direto, a de emergência vai gravada
  s.sharePos = false;   // e leva a posição na mesma
  s.dutyPct = 100;
  A.configure(s);
  B.configure(baseSettings("Rui", pass));
  const uint32_t EVERY = 5 * 60000;
  // 1) armar: a próxima fala é a de emergência, cortada em SOS_MAX_S
  A.sosArm(EVERY);
  CHECK(A.sosArmed() && !A.sosActive());
  talk3(A, 600);  // 24 s: fica em 15
  run3(3000);
  const Message* m = sa.at(0);
  CHECK(m && m->sos && m->rec && m->frames == SOS_MAX_S * 1000 / 40 && A.autoStopped());
  CHECK(A.sosActive() && A.sosSent() == 1 && g_finishedA == 1);
  CHECK(A.sosNextMs() > EVERY - 10000 && A.sosNextMs() <= EVERY);
  CHECK(sb.count() == 1 && sb.at(0)->done && sb.at(0)->hasPos && sameFrames(*sb.at(0), m->frames));
  Packet q;
  static uint8_t out[MAX_PACKET * 8];
  size_t voice1 = 0;
  for (auto& b : g_sentBy[0])
    if (b[2] != MODE_CTRL) {
      CHECK(parsePacket(b.data(), b.size(), &s.key, q, out, sizeof(out)) == PR_OK && q.hasPos && q.rec);
      voice1++;
    }
  CHECK(voice1 == m->stride && voice1 > 0);
  // a lista enche: a de emergência fica
  for (int i = 0; i < MAX_MSGS + 3; i++) sa.create(MODE_1200)->done = true;
  CHECK(sa.byId(m->id) && sa.byId(m->id)->sos);
  // 2) passados 5 min sai outra vez: a mesma voz, um número de fala novo
  const uint32_t stream1 = m->stream;
  run3(EVERY + 2000);
  m = A.store().byId(A.sosMsg());
  CHECK(m && A.sosSent() == 2 && m->stream != stream1 && g_finishedA == 1);  // não volta para o cartão
  CHECK(sb.count() == 2 && sb.at(0)->stream == m->stream && sb.at(0)->done && sb.at(0)->hasPos);
  CHECK(sameFrames(*sb.at(0), m->frames) && sb.at(1)->stream == stream1);
  CHECK(m->nHeard == 1);  // B confirmou a nova
  {
    std::vector<uint32_t> streams;  // o nonce nunca se repete
    for (auto& b : g_sentBy[0]) {
      const uint32_t st = uint32_t(b[7] | b[8] << 8 | b[9] << 16 | uint32_t(b[10]) << 24);
      const uint16_t first = uint16_t(b[11] | b[12] << 8);
      for (size_t i = 0; i + 1 < streams.size(); i += 2) CHECK(!(streams[i] == st && streams[i + 1] == first));
      streams.push_back(st);
      streams.push_back(first);
    }
  }
  // 3) sem tempo no ar: espera e não passa do limite
  s.dutyPct = A.airLastHourMs() / 36000.0f;  // o limite é o que já gastou
  A.configure(s);
  const size_t sentBefore = g_sentBy[0].size();
  run3(EVERY + 2000);
  CHECK(A.sosWaitDuty() && A.sosSent() == 2 && g_sentBy[0].size() == sentBefore && A.sosNextMs() > 0);
  CHECK(A.airLastHourMs() <= A.airLimitMs());
  // 4) cancelar: acaba e a fala volta a poder sair da lista
  A.sosStop();
  CHECK(!A.sosActive() && !A.sosArmed() && !sa.byId(m->id)->sos);
  s.dutyPct = 100;
  A.configure(s);
  run3(2 * EVERY);
  CHECK(g_sentBy[0].size() == sentBefore);
  // 5) repetir uma fala já enviada: começa logo; uma longa ou alheia não
  const uint32_t mid = m->id;
  CHECK(A.sosStart(mid, EVERY) && A.sosActive());
  run3(100);
  CHECK(A.sending());
  for (int i = 0; i < 1000 && A.sending(); i++) run3(100);
  run3(5000);  // as confirmações
  CHECK(A.sosSent() == 1 && g_sentBy[0].size() > sentBefore && sb.at(0)->hasPos);
  talk3(A, 500);  // 20 s, normal (sem posição: sharePos desligado)
  run3(3000);
  CHECK(!sa.at(0)->sos && !sb.at(0)->hasPos && sb.at(0)->frames == 500);
  CHECK(!A.sosStart(sa.at(0)->id, EVERY));  // > 15 s
  CHECK(A.sosActive() && A.sosMsg() == mid);
  // 6) apagar a de emergência: acaba
  sa.remove(mid);
  run3(100);
  CHECK(!A.sosActive());
  // 7) armar e só tocar no botão (sem voz): fica armada
  A.sosArm(EVERY);
  CHECK(A.talkStart());
  A.talkStop();
  run3(100);
  CHECK(A.sosArmed() && !A.sending());
  A.sosStop();
  g_e3[0] = g_e3[1] = nullptr;
  free(pa);
  free(pb);
}

int main() {
  testMic();
  testStreams();
  testVoiceTone();
  testCodecTable();
  testBits();
  testSuggestSf();
  testAirtime();
  testAirtimeWindow();
  testAirLedgerRestore();
  testKeys();
  testPackets();
  testEngine();
  testPosition();
  testInterleaveAndAcks();
  testFavourites();
  testEmergency();
  testC2File();
  printf("voice_tests: %d passaram, %d falharam\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
