// bootanim.h — animação de arranque das apps FieldDeck.
//
// Segue o estilo do arranque do DashDeck (ESP32-C6): desenho direto no buffer
// do sprite, com o nome formado por pixels que voam até ao lugar e depois se
// fundem no texto nítido (Inter Bold), na cor da app. Cada app tem um elemento
// que mostra o seu propósito:
//   Meshtastic  uma malha de nós por onde corre um pacote em inundação
//   MeshCore    uma mensagem que salta de repetidor em repetidor até ao contacto
//   Cobertura   um percurso no mapa que deixa amostras coloridas pelo sinal
//   Rádio       um satélite que passa, seguido pela Yagi, e CQ em Morse
// Por baixo ficam os créditos e, discretas, as últimas mensagens de arranque.
//
// Uso: splash() em cada passo do arranque (desenha um quadro), splashWait()
// nas pausas (continua a animar) e splashDone() no fim (anima até MIN_S; uma
// tecla salta). Incluído por kit.h dentro do namespace ui: usa cv, txt, W, H.
#pragma once

enum BootApp : uint8_t { BOOT_MESHTASTIC, BOOT_MESHCORE, BOOT_MAPPER, BOOT_RADIO, BOOT_VOICE };

namespace boot {

static constexpr float MIN_S = 5.0f;  // duração mínima
static constexpr int LOGO_Y = 12, LABEL_Y = 54, GRID = 3;
static constexpr int BAND_Y0 = 74, BAND_Y1 = 180;  // faixa do elemento da app
static constexpr int MAXC = 900;
static const char* const LOGO = "FieldDeck";

// ── pixels (RGB888 nas contas; o sprite guarda RGB565 com os bytes trocados) ─
static uint16_t* B = nullptr;

static inline uint16_t c565(uint32_t c) {
  return uint16_t((((c >> 16) & 0xF8) << 8) | (((c >> 8) & 0xFC) << 3) | ((c & 0xFF) >> 3));
}
static inline uint16_t swp(uint16_t c) { return uint16_t((c >> 8) | (c << 8)); }
static inline uint32_t mix(uint32_t a, uint32_t b, int t) {
  if (t <= 0) return a;
  if (t >= 256) return b;
  const int r = int((a >> 16) & 255) + (((int((b >> 16) & 255) - int((a >> 16) & 255)) * t) >> 8);
  const int g = int((a >> 8) & 255) + (((int((b >> 8) & 255) - int((a >> 8) & 255)) * t) >> 8);
  const int bl = int(a & 255) + (((int(b & 255) - int(a & 255)) * t) >> 8);
  return uint32_t(r << 16 | g << 8 | bl);
}
static inline bool inside(int x, int y) { return x >= 0 && y >= 0 && x < W && y < H; }
static inline void put(int x, int y, uint32_t c) {
  if (inside(x, y)) B[y * W + x] = swp(c565(c));
}
static inline uint32_t get(int x, int y) {
  const uint16_t p = swp(B[y * W + x]);
  return uint32_t((((p >> 11) << 3) << 16) | ((((p >> 5) & 0x3F) << 2) << 8) | ((p & 0x1F) << 3));
}
static inline void blend(int x, int y, uint32_t c, int a) {
  if (!inside(x, y) || a <= 0) return;
  B[y * W + x] = swp(c565(mix(get(x, y), c, a > 256 ? 256 : a)));
}
static void rect(int x, int y, int w, int h, uint32_t c, int a = 256) {
  for (int j = y; j < y + h; j++)
    for (int i = x; i < x + w; i++) a >= 256 ? put(i, j, c) : blend(i, j, c, a);
}
static float clampf(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static float ease(float t) {
  t = clampf(t);
  const float u = 1 - t;
  return 1 - u * u * u;
}
// Disco com a borda suavizada.
static void disc(float cx, float cy, float r, uint32_t c, int a = 256) {
  if (r <= 0) return;
  for (int y = int(cy - r - 1); y <= int(cy + r + 1); y++)
    for (int x = int(cx - r - 1); x <= int(cx + r + 1); x++) {
      const float d = sqrtf((x - cx) * (x - cx) + (y - cy) * (y - cy));
      const float cov = clampf(r + 0.5f - d);
      if (cov > 0) blend(x, y, c, int(cov * a));
    }
}
static void ring(float cx, float cy, float r, uint32_t c, int a) {
  if (r <= 0 || a <= 0) return;
  for (int y = int(cy - r - 2); y <= int(cy + r + 2); y++)
    for (int x = int(cx - r - 2); x <= int(cx + r + 2); x++) {
      const float d = fabsf(sqrtf((x - cx) * (x - cx) + (y - cy) * (y - cy)) - r);
      if (d < 1.0f) blend(x, y, c, int((1 - d) * a));
    }
}
// Linha de 1 px; dash > 0 faz tracejado (dash px acesos, dash apagados).
static void line(float x0, float y0, float x1, float y1, uint32_t c, int a = 256, int dash = 0) {
  const float dx = x1 - x0, dy = y1 - y0;
  const int n = int(fmaxf(fabsf(dx), fabsf(dy))) + 1;
  for (int i = 0; i <= n; i++) {
    if (dash && (i / dash) % 2) continue;
    const float f = float(i) / n;
    blend(int(lroundf(x0 + dx * f)), int(lroundf(y0 + dy * f)), c, a);
  }
}

static uint32_t seed = 1;
static float frand() {
  seed = seed * 1664525u + 1013904223u;
  return float(seed >> 8) / 16777216.0f;
}


// ── estado ──────────────────────────────────────────────────────────────────
struct State {
  BootApp app = BOOT_MESHTASTIC;
  const char* label = "";    // nome da app em português
  const char* labelEn = "";  // e em inglês
  uint32_t accent = 0;
  const char* libs = "";
  char ver[16] = "";
  char lines[2][80] = {};
  uint32_t t0 = 0;
  bool on = false, done = false;
  int nlogo = 0;
  int16_t cell[MAXC][2];  // pixels do nome (amostrados da Inter, de GRID em GRID)
  int16_t from[MAXC][2];
  uint8_t dly[MAXC];
  int16_t star[60][3];
  // Meshtastic: nós, saltos e ligações
  int8_t hop[10];
  uint8_t link[32][2];
  int nlinks = 0;
};
static State& S() {  // só serve no arranque: fica na PSRAM
  static State& s = psram::cold<State>();
  return s;
}

// Fundo: azul-noite em gradiente vertical (o do DashDeck, um pouco mais claro ao meio).
static uint32_t bgAt(int y) {
  const int m = y < 120 ? y * 256 / 120 : (240 - y) * 256 / 120;
  return mix(0x060A18, 0x0F1830, m);
}

// ── Meshtastic: malha com inundação ─────────────────────────────────────────
static const int16_t MT_P[10][2] = {{30, 146}, {72, 106}, {104, 162}, {142, 120}, {178, 90},
                                     {186, 160}, {222, 122}, {258, 92}, {266, 158}, {298, 120}};
static constexpr float MT_HOP = 0.42f, MT_START = 1.7f, MT_CYCLE = 2.8f;

static void meshInit() {
  S().nlinks = 0;
  for (int i = 0; i < 10; i++)
    for (int j = i + 1; j < 10; j++) {
      const float dx = MT_P[i][0] - MT_P[j][0], dy = MT_P[i][1] - MT_P[j][1];
      if (dx * dx + dy * dy < 82.0f * 82.0f && S().nlinks < 32) {
        S().link[S().nlinks][0] = uint8_t(i);
        S().link[S().nlinks][1] = uint8_t(j);
        S().nlinks++;
      }
    }
  for (int i = 0; i < 10; i++) S().hop[i] = -1;
  S().hop[0] = 0;  // o T-Deck
  for (int h = 0; h < 10; h++)
    for (int l = 0; l < S().nlinks; l++) {
      const int a = S().link[l][0], b = S().link[l][1];
      if (S().hop[a] == h && S().hop[b] < 0) S().hop[b] = int8_t(h + 1);
      if (S().hop[b] == h && S().hop[a] < 0) S().hop[a] = int8_t(h + 1);
    }
}

static void meshDraw(float t) {
  const uint32_t acc = S().accent;
  for (int l = 0; l < S().nlinks; l++) {
    const int a = S().link[l][0], b = S().link[l][1];
    const float k = clampf((t - 0.8f - 0.08f * (a < b ? a : b)) / 0.4f);
    if (k > 0) line(MT_P[a][0], MT_P[a][1], MT_P[b][0], MT_P[b][1], acc, int(70 * k));
  }
  const float c = t >= MT_START ? fmodf(t - MT_START, MT_CYCLE) : -1;
  if (c >= 0) {
    for (int l = 0; l < S().nlinks; l++) {  // o pacote corre de cada nó para os do salto seguinte
      int a = S().link[l][0], b = S().link[l][1];
      if (S().hop[a] > S().hop[b]) std::swap(a, b);
      if (S().hop[b] != S().hop[a] + 1) continue;
      const float s = (c - S().hop[a] * MT_HOP) / MT_HOP;
      if (s < 0 || s > 1) continue;
      for (int k = 3; k >= 0; k--) {
        const float f = clampf(s - k * 0.07f);
        disc(MT_P[a][0] + (MT_P[b][0] - MT_P[a][0]) * f, MT_P[a][1] + (MT_P[b][1] - MT_P[a][1]) * f,
             k ? 1.4f : 2.4f, k ? acc : 0xE8FFF0, k ? 200 - k * 50 : 256);
      }
    }
    for (int i = 0; i < 10; i++) {  // onda quando o pacote chega
      const float d = c - S().hop[i] * MT_HOP;
      if (S().hop[i] >= 0 && d >= 0 && d < 0.7f) ring(MT_P[i][0], MT_P[i][1], 6 + d * 24, acc, int((1 - d / 0.7f) * 190));
    }
  }
  for (int i = 0; i < 10; i++) {
    const float k = ease((t - 0.35f - i * 0.07f) / 0.35f);
    if (k <= 0) continue;
    const bool me = i == 0;
    const float r = (me ? 6.5f : 5.0f) * k;
    disc(MT_P[i][0], MT_P[i][1], r + 1.5f, 0x0A1A12, 220);
    disc(MT_P[i][0], MT_P[i][1], r, mix(0x0A1A12, acc, 150));
    disc(MT_P[i][0], MT_P[i][1], r * 0.55f, me ? 0xFFFFFF : acc);
  }
}

// ── MeshCore: mensagem por repetidores ──────────────────────────────────────
static float hillFar(float x) { return 158 - 10 * sinf(x * 0.028f + 1.0f) - 6 * sinf(x * 0.071f + 0.3f); }
static float hillNear(float x) { return 172 - 5 * sinf(x * 0.05f + 2.0f) - 3 * sinf(x * 0.13f); }
static const int MC_MAST[3] = {98, 164, 230};
static constexpr float MC_START = 1.4f, MC_HOP = 0.5f, MC_CYCLE = 4.0f;

static void mcPoint(int i, float& x, float& y) {
  if (i == 0 || i == 4) {
    x = i ? 292 : 28;
    y = hillNear(x) - 22;
  } else {
    x = MC_MAST[i - 1];
    y = hillFar(x) - 32;
  }
}

static void device(float x, uint32_t glow) {
  const int bx = int(x) - 5, by = int(hillNear(x)) - 17;
  line(bx + 8, by, bx + 8, by - 6, 0x8090B0);
  rect(bx, by, 10, 16, 0x26304A);
  rect(bx + 2, by + 2, 6, 6, glow);
  for (int i = 0; i < 3; i++) rect(bx + 2 + i * 2, by + 10, 1, 1, 0x6070A0);
}

static void meshcoreDraw(float t) {
  const uint32_t acc = S().accent;
  for (int x = 0; x < W; x++) {  // serras
    const int yf = int(hillFar(x)), yn = int(hillNear(x));
    for (int y = yf; y < BAND_Y1; y++) put(x, y, y >= yn ? 0x0C1424 : 0x17213A);
  }
  const float grow = ease((t - 0.4f) / 0.6f);
  for (int m = 0; m < 3; m++) {  // repetidores em treliça
    const float x = MC_MAST[m], base = hillFar(x) + 2, top = base - 30 * grow;
    if (grow <= 0) continue;
    line(x - 6, base, x, top, 0x8696BA);
    line(x + 6, base, x, top, 0x8696BA);
    for (int k = 1; k < 4; k++) {
      const float yy = base - (base - top) * k / 4.0f, hw = 6 * (1 - k / 4.0f);
      line(x - hw, yy, x + hw, yy, 0x5E6C8E);
    }
    if (grow >= 1) disc(x, top - 1, 1.6f, 0xFF4A4A, int(140 + 110 * sinf(t * 5 + m * 2)));
  }
  device(28, mix(0x26304A, acc, int(clampf(t / 0.6f) * 256)));
  device(292, mix(0x26304A, acc, int(clampf((t - 0.3f) / 0.6f) * 256)));
  if (t > 0.9f) {  // a rota, a pontilhado
    const int a = int(clampf((t - 0.9f) / 0.5f) * 80);
    for (int i = 0; i < 4; i++) {
      float x0, y0, x1, y1;
      mcPoint(i, x0, y0);
      mcPoint(i + 1, x1, y1);
      for (int k = 0; k <= 20; k += 2) {
        const float f = k / 20.0f;
        blend(int(x0 + (x1 - x0) * f), int(y0 + (y1 - y0) * f - sinf(f * 3.14159f) * 16), acc, a);
      }
    }
  }
  if (t < MC_START) return;
  const float c = fmodf(t - MC_START, MC_CYCLE);
  const int hop = int(c / MC_HOP);
  if (hop < 4) {
    const float s = (c - hop * MC_HOP) / MC_HOP;
    float x0, y0, x1, y1;
    mcPoint(hop, x0, y0);
    mcPoint(hop + 1, x1, y1);
    for (int k = 3; k >= 1; k--) {  // rasto
      const float f = clampf(s - k * 0.08f);
      disc(x0 + (x1 - x0) * f, y0 + (y1 - y0) * f - sinf(f * 3.14159f) * 16, 1.3f, acc, 220 - k * 55);
    }
    const float bx = x0 + (x1 - x0) * s, by = y0 + (y1 - y0) * s - sinf(s * 3.14159f) * 16;
    rect(int(bx) - 7, int(by) - 5, 14, 9, 0xFFFFFF);  // balão de conversa
    rect(int(bx) - 6, int(by) - 6, 12, 1, 0xFFFFFF);
    rect(int(bx) - 6, int(by) + 4, 12, 1, 0xFFFFFF);
    rect(int(bx) - 5, int(by) + 5, 3, 2, 0xFFFFFF);
    for (int k = 0; k < 3; k++) rect(int(bx) - 4 + k * 3, int(by) - 1, 2, 2, acc);
  }
  for (int i = 1; i <= 4; i++) {  // onda em cada repetidor e no destino
    const float d = c - i * MC_HOP;
    if (d < 0 || d > 0.6f) continue;
    float x, y;
    mcPoint(i, x, y);
    ring(x, y, 4 + d * 26, acc, int((1 - d / 0.6f) * 200));
  }
  const float ok = c - 4 * MC_HOP;  // entregue: visto verde no contacto
  if (ok > 0 && ok < 1.4f) {
    const int a = int(clampf((1.4f - ok) / 0.3f) * 256);
    float x, y;
    mcPoint(4, x, y);
    x -= 2;
    y -= 14;
    for (int w = 0; w < 2; w++) {
      line(x - 5, y + w, x - 1, y + 4 + w, 0x67EA94, a);
      line(x - 1, y + 4 + w, x + 7, y - 4 + w, 0x67EA94, a);
    }
  }
}

// ── Cobertura: percurso no mapa com amostras ────────────────────────────────
static const int16_t MAP_PATH[9][2] = {{22, 168}, {66, 164}, {94, 140}, {138, 136}, {168, 112},
                                       {212, 118}, {232, 150}, {276, 162}, {302, 132}};
static constexpr int GW_X = 250, GW_Y = 100;

static void pathAt(float s, float& x, float& y, float& total) {
  total = 0;
  x = MAP_PATH[0][0];
  y = MAP_PATH[0][1];
  for (int i = 0; i < 8; i++) {
    const float dx = MAP_PATH[i + 1][0] - MAP_PATH[i][0], dy = MAP_PATH[i + 1][1] - MAP_PATH[i][1];
    const float l = sqrtf(dx * dx + dy * dy);
    if (s >= total && s <= total + l) {
      const float f = (s - total) / l;
      x = MAP_PATH[i][0] + dx * f;
      y = MAP_PATH[i][1] + dy * f;
    }
    total += l;
  }
  if (s > total) {
    x = MAP_PATH[8][0];
    y = MAP_PATH[8][1];
  }
}

static uint32_t sigColor(float d) {
  return d < 50 ? 0x3FD67A : d < 95 ? 0xB8E04A : d < 140 ? 0xF5C542 : d < 190 ? 0xFF9A4D : 0xFF5C5C;
}

static void mapperDraw(float t) {
  const int fadeIn = int(clampf(t / 0.5f) * 256);
  static int16_t riv[TFT_W];  // rio: uma conta por coluna
  for (int x = 0; x < W; x++) riv[x] = int16_t(lroundf(92 + 8 * sinf(x * 0.035f) - x * 0.06f));
  for (int y = BAND_Y0; y < BAND_Y1; y++) {  // folha do mapa, a esbater nas pontas
    const int e = y - BAND_Y0 < 12 ? (y - BAND_Y0) * 256 / 12 : BAND_Y1 - y < 12 ? (BAND_Y1 - y) * 256 / 12 : 256;
    const int a = e * fadeIn / 256;
    for (int x = 0; x < W; x++) {
      uint32_t c = 0x0E1724;
      if (abs(y - riv[x]) <= 3) c = 0x123352;
      else if ((x + 7) % 28 == 0 || (y - BAND_Y0 + 3) % 22 == 0) c = 0x1B2738;  // ruas
      else if (fabsf((y - 176) + x * 0.26f) < 1.6f) c = 0x2A3850;              // avenida
      blend(x, y, c, a);
    }
  }
  float total;
  float hx, hy;
  pathAt(0, hx, hy, total);
  const float head = clampf((t - 0.6f) / 3.4f) * total;
  for (float s = 0; s < head; s += 3) {  // o caminho já feito
    float x, y;
    pathAt(s, x, y, total);
    if (int(s / 3) % 2 == 0) blend(int(x), int(y), 0xFFFFFF, 90);
  }
  for (float s = 0; s <= head; s += 14) {  // amostras: cor pelo sinal (distância à gateway)
    float x, y;
    pathAt(s, x, y, total);
    const float age = (head - s) / 40.0f;
    const float k = ease(age * 2);
    const float d = sqrtf((x - GW_X) * (x - GW_X) + (y - GW_Y) * (y - GW_Y));
    const int r = int(3 + 2 * k);
    rect(int(x) - r, int(y) - r, 2 * r + 1, 2 * r + 1, sigColor(d), int(150 * k));
  }
  const float pulse = fmodf(t, 1.5f);  // gateway
  const int ga = int(clampf((t - 0.3f) / 0.4f) * 256);
  line(GW_X, GW_Y + 10, GW_X - 5, GW_Y + 18, 0xC8D0E0, ga);
  line(GW_X, GW_Y + 10, GW_X + 5, GW_Y + 18, 0xC8D0E0, ga);
  line(GW_X, GW_Y - 4, GW_X, GW_Y + 10, 0xC8D0E0, ga);
  disc(GW_X, GW_Y - 5, 2.2f, S().accent, ga);
  if (t > 0.6f) {
    ring(GW_X, GW_Y - 5, 5 + pulse * 22, S().accent, int((1 - pulse / 1.5f) * 170));
    ring(GW_X, GW_Y - 5, 5 + fmodf(t + 0.75f, 1.5f) * 22, S().accent, int((1 - fmodf(t + 0.75f, 1.5f) / 1.5f) * 120));
  }
  if (t > 0.6f) {  // quem anda com o T-Deck
    pathAt(head, hx, hy, total);
    ring(hx, hy, 5 + 1.5f * sinf(t * 6), 0xFFFFFF, 160);
    disc(hx, hy, 2.6f, 0xFFFFFF);
  }
}

// ── Rádio: satélite, Yagi e Morse ───────────────────────────────────────────
// Voz: um micro, a fala em onda que vira pacotes (com cadeado) e voa até ao
// outro T-Deck, que a devolve em ondas de som.
static float speechEnv(float x) {  // sílabas: envolvente que se mexe com o tempo
  const float a = 0.5f + 0.5f * sinf(x * 0.9f);
  const float b = 0.5f + 0.5f * sinf(x * 2.3f + 1.1f);
  return a * a * (0.35f + 0.65f * b);
}
static void voiceDraw(float t) {
  for (int y = 150; y < BAND_Y1; y++)  // mesa ao fundo
    for (int x = 0; x < W; x++) put(x, y, y > 151 ? 0x0A101C : 0x1A2338);
  // micro (cápsula com grelha, garfo e pé)
  const int mx = 46, my = 104;
  rect(mx - 9, my - 22, 18, 30, 0x2A3550);
  disc(mx, my - 22, 9, 0x2A3550);
  disc(mx, my + 8, 9, 0x2A3550);
  for (int k = 0; k < 5; k++) rect(mx - 6, my - 20 + k * 6, 12, 2, mix(0x2A3550, S().accent, 120));
  const float talk = t > 0.25f ? speechEnv(t * 3.0f + 2.8f) : 0;
  disc(mx, my - 22, 9, S().accent, int(60 * talk));
  for (int a = 0; a <= 180; a += 3) {  // garfo em U
    const float r = a * 3.14159f / 180;
    disc(mx + 14 * cosf(r), my + 4 + 14 * sinf(r), 1.1f, 0x8090B0);
  }
  line(mx, my + 19, mx, 146, 0x8090B0);
  rect(mx - 12, 146, 24, 4, 0x8090B0);
  // onda da fala a sair do micro
  for (int x = 66; x < 150; x++) {
    const float u = x - 66;
    const float e = speechEnv((t * 3.0f + 2.8f) - u * 0.035f) * clampf((t - 0.25f) * 2) * (1 - u / 120.0f);
    const int a = int(26 * e * (0.6f + 0.4f * sinf(u * 0.9f + t * 20)));
    for (int y = -a; y <= a; y++) blend(x, my - 6 + y, S().accent, 70 + 150 * (a - abs(y)) / (a + 1));
  }
  // pacotes cifrados a voar (a cada 0,6 s), com um arco por cima da mesa
  for (int k = 0; k < 4; k++) {
    const float f = fmodf((t - 0.6f) / 1.6f - k * 0.25f, 1.0f);
    if (t < 0.6f + k * 0.4f || f < 0) continue;
    const float px = 150 + f * 110, py = my - 6 - 16 * sinf(f * 3.14159f);
    const int al = int(240 * sinf(f * 3.14159f) + 16);
    rect(int(px) - 5, int(py) - 3, 10, 8, S().accent, al);
    rect(int(px) - 3, int(py) - 7, 6, 4, S().accent, al / 2);  // asa do cadeado
    rect(int(px) - 1, int(py) - 1, 2, 3, 0x0A101C, al);
  }
  // o outro T-Deck: ecrã, teclado e ondas a sair do altifalante
  const int dx = 270, dy = 92;
  rect(dx - 22, dy - 18, 44, 56, 0x2A3550);
  rect(dx - 18, dy - 14, 36, 24, 0x101828);
  for (int k = 0; k < 6; k++) rect(dx - 15 + k * 5, dy + 2 - int(8 * speechEnv(t * 3.0f - 0.2f + k * 0.3f)), 3,
                                    1 + int(8 * speechEnv(t * 3.0f - 0.2f + k * 0.3f)), S().accent);
  for (int r = 0; r < 3; r++)
    for (int c = 0; c < 6; c++) rect(dx - 17 + c * 6, dy + 16 + r * 6, 4, 4, 0x3A4766);
  if (t > 1.6f)
    for (int k = 0; k < 3; k++) {
      const float w = fmodf(t * 0.9f + k / 3.0f, 1.0f);
      ring(dx, dy, 30 + w * 26, S().accent, int((1 - w) * 110));
    }
}

static constexpr int HORIZON = 172, YAGI_X = 160, YAGI_Y = 162;

static void radioDraw(float t) {
  for (int x = 0; x < W; x++) {  // chão com uma serra ao longe
    const int yh = int(HORIZON - 4 - 3 * sinf(x * 0.04f + 1) - 2 * sinf(x * 0.11f));
    for (int y = yh; y < BAND_Y1; y++) put(x, y, y >= HORIZON ? 0x0A101C : 0x141D33);
  }
  for (int k = 0; k <= 60; k++) {  // a órbita, a pontilhado
    const float th = k / 60.0f * 3.14159f;
    blend(int(160 - 150 * cosf(th)), int(HORIZON - 90 * sinf(th)), 0x8B7CFF, 85);
  }
  const float ph = t > 0.3f ? fmodf((t - 0.3f) / 5.2f, 1.0f) : 0;
  const float th = ph * 3.14159f;
  const float sx = 160 - 150 * cosf(th), sy = HORIZON - 90 * sinf(th);
  const bool up = t > 0.3f && ph > 0.02f && ph < 0.98f;
  // Yagi a apontar ao satélite
  line(YAGI_X, HORIZON, YAGI_X, YAGI_Y, 0x8090B0);
  const float a = up ? atan2f(sy - YAGI_Y, sx - YAGI_X) : -1.2f;
  const float ux = cosf(a), uy = sinf(a), px = -uy, py = ux;
  line(YAGI_X - ux * 6, YAGI_Y - uy * 6, YAGI_X + ux * 22, YAGI_Y + uy * 22, 0xC8D0E0);
  const float el[5] = {-4, 3, 9, 15, 21}, hl[5] = {8, 7, 6, 5, 4};
  for (int i = 0; i < 5; i++) {
    const float cx = YAGI_X + ux * el[i], cy = YAGI_Y + uy * el[i];
    line(cx - px * hl[i], cy - py * hl[i], cx + px * hl[i], cy + py * hl[i], 0xC8D0E0);
  }
  if (up) {
    for (int k = 0; k < 4; k++) {  // sinal a descer do satélite
      const float f = fmodf(t * 1.4f + k * 0.25f, 1.0f);
      const float tx = YAGI_X + ux * 24, ty = YAGI_Y + uy * 24;
      disc(sx + (tx - sx) * f, sy + (ty - sy) * f, 1.3f, S().accent, int(200 * sinf(f * 3.14159f)));
    }
    const float w = fmodf(t, 1.0f);
    ring(sx, sy, 6 + w * 12, S().accent, int((1 - w) * 120));
    rect(int(sx) - 13, int(sy) - 2, 9, 5, 0x3A7BD5);  // painéis
    rect(int(sx) + 5, int(sy) - 2, 9, 5, 0x3A7BD5);
    for (int k = 0; k < 2; k++) {
      rect(int(sx) - 10 + k * 3, int(sy) - 2, 1, 5, 0x1F4A8A);
      rect(int(sx) + 8 + k * 3, int(sy) - 2, 1, 5, 0x1F4A8A);
    }
    rect(int(sx) - 4, int(sy) - 3, 8, 7, 0xE8C060);  // corpo
    rect(int(sx) - 3, int(sy) - 2, 6, 2, 0xFFE9A8);
    line(sx, sy + 4, sx, sy + 8, 0xC8D0E0);
  }
  // CQ em Morse: -.-. --.-  (acende o elemento que está a tocar)
  static const char* const CQ = "-.-. --.-";
  const float unit = 0.11f;
  float total = 0;
  for (const char* p = CQ; *p; p++) total += (*p == '-' ? 3 : *p == '.' ? 1 : 2) + 1;
  const float now = fmodf(t / unit, total + 6);
  float at = 0;
  int x = 214;
  const int y = 176;
  for (const char* p = CQ; *p; p++) {
    const int len = *p == '-' ? 3 : *p == '.' ? 1 : 2;
    if (*p != ' ') {
      const bool lit = now >= at && now < at + len;
      rect(x, y, len * 3, 2, lit ? S().accent : mix(0x0A101C, S().accent, 70));
    }
    at += len + 1;
    x += (len + 1) * 3;
  }
}

// ── quadro ──────────────────────────────────────────────────────────────────
static void render(float t) {
  B = static_cast<uint16_t*>(cv.getBuffer());
  for (int y = 0; y < H; y++) {
    const uint16_t c = swp(c565(bgAt(y)));
    for (int x = 0; x < W; x++) B[y * W + x] = c;
  }
  for (int i = 0; i < 60; i++) {
    const int sy = S().star[i][1];
    if (S().app == BOOT_MAPPER && sy >= BAND_Y0 && sy < BAND_Y1) continue;
    blend(S().star[i][0], sy, 0xDCE6FF, int(70 + 60 * sinf(t * 3 + S().star[i][2])));
  }
  switch (S().app) {
    case BOOT_MESHTASTIC: meshDraw(t); break;
    case BOOT_MESHCORE: meshcoreDraw(t); break;
    case BOOT_MAPPER: mapperDraw(t); break;
    case BOOT_RADIO: radioDraw(t); break;
    case BOOT_VOICE: voiceDraw(t); break;
  }
  // FieldDeck: os pixels voam até ao lugar e fundem-se no texto nítido
  const float melt = clampf((t - 1.45f) / 0.45f);
  for (int i = 0; i < S().nlogo && melt < 1; i++) {
    const float e = ease((t - 0.1f - S().dly[i] / 100.0f) / 1.2f);
    const int x = int(lroundf(S().from[i][0] + (S().cell[i][0] - S().from[i][0]) * e));
    const int y = int(lroundf(S().from[i][1] + (S().cell[i][1] - S().from[i][1]) * e));
    const int sz = e < 1 ? 2 : GRID;
    rect(x, y, sz, sz, mix(0xFFFFFF, S().accent, int(e * 256)), int((60 + 196 * e) * (1 - melt)));
  }
  if (melt > 0) txt(W / 2, LOGO_Y, LOGO, c565(mix(bgAt(LOGO_Y + 17), S().accent, int(melt * 256))), F_BIG,
                    textdatum_t::top_center);
  // nome da app: sobe um pouco enquanto aparece
  const float la = clampf((t - 1.7f) / 0.5f);
  if (la > 0 && S().app == BOOT_MESHTASTIC)
    drawMPowered(W / 2 - MPWR_BIG_W / 2, LABEL_Y - 4 + int(6 * (1 - ease(la))), true, int(la * 256));
  else if (la > 0)
    txt(W / 2, LABEL_Y + int(6 * (1 - ease(la))), langEn ? S().labelEn : S().label, c565(mix(bgAt(LABEL_Y + 8), 0xE8EBF0, int(la * 220))),
        F_TITLE, textdatum_t::top_center);
  // créditos
  const int ca = int(clampf((t - 2.2f) / 0.5f) * 256);
  if (ca > 0) {
    char l1[64];
    snprintf(l1, sizeof(l1), "%s CT7BRA \xC2\xB7 v%s \xC2\xB7 LILYGO T-Deck Plus", langEn ? "by" : "por", S().ver);
    txt(W / 2, 183, l1, c565(mix(bgAt(188), 0xC4CCDA, ca)), F_SMALL, textdatum_t::top_center);
    txt(W / 2, 195, S().libs, c565(mix(bgAt(200), 0x707C92, ca)), F_SMALL, textdatum_t::top_center);
  }
  // mensagens de arranque, discretas
  if (S().lines[0][0]) txt(W / 2, 208, S().lines[0], c565(0x3E4860), F_SMALL, textdatum_t::top_center);
  if (S().lines[1][0]) txt(W / 2, 220, S().lines[1], c565(0x66728A), F_SMALL, textdatum_t::top_center);
  const float prog = S().done ? 1.0f : fminf(0.9f, t / MIN_S);
  rect(W / 2 - 60, 237, 120, 2, 0x1A2440);
  rect(W / 2 - 60, 237, int(120 * prog), 2, S().accent);
}

static void start(BootApp app, const char* version) {
  S().app = app;
  switch (app) {
    case BOOT_MESHTASTIC:
      S().label = S().labelEn = "";  // no lugar do nome: o logótipo M-Powered
      S().accent = 0x67EA94;  // verde
      S().libs = "RadioLib \xC2\xB7 LovyanGFX \xC2\xB7 TinyGPS++ \xC2\xB7 NimBLE \xC2\xB7 Inter";
      break;
    case BOOT_MESHCORE:
      S().label = "para MeshCore";
      S().labelEn = "for MeshCore";
      S().accent = 0x4AA3FF;  // azul
      S().libs = "MeshCore \xC2\xB7 RadioLib \xC2\xB7 LovyanGFX \xC2\xB7 NimBLE \xC2\xB7 Inter";
      break;
    case BOOT_MAPPER:
      S().label = "Cobertura";
      S().labelEn = "Coverage";
      S().accent = 0xFF9A4D;  // laranja
      S().libs = "M-Powered + MeshCore \xC2\xB7 RadioLib \xC2\xB7 LovyanGFX \xC2\xB7 Inter";
      break;
    case BOOT_RADIO:
      S().label = "R\xC3\xA1" "dio";
      S().labelEn = "Radio";
      S().accent = 0xB89CFF;  // lilás
      S().libs = "SGP4 \xC2\xB7 CelesTrak \xC2\xB7 REP \xC2\xB7 HamQSL \xC2\xB7 LovyanGFX \xC2\xB7 Inter";
      break;
    case BOOT_VOICE:
      S().label = "Voz";
      S().labelEn = "Voice";
      S().accent = 0xFF7AA2;  // rosa
      S().libs = "Codec2 \xC2\xB7 RadioLib \xC2\xB7 AES-256-CCM \xC2\xB7 LovyanGFX \xC2\xB7 Inter";
      break;
  }
  snprintf(S().ver, sizeof(S().ver), "%s", version);
  S().lines[0][0] = S().lines[1][0] = 0;
  S().done = false;
  // Amostra o nome: desenha-o a branco no sprite e guarda os pontos acesos.
  B = static_cast<uint16_t*>(cv.getBuffer());
  cv.fillRect(0, LOGO_Y - 2, W, 44, TFT_BLACK);
  txt(W / 2, LOGO_Y, LOGO, TFT_WHITE, F_BIG, textdatum_t::top_center);
  S().nlogo = 0;
  for (int y = LOGO_Y - 2; y < LOGO_Y + 42; y += GRID)
    for (int x = 0; x < W && S().nlogo < MAXC; x += GRID)
      if (((get(x + 1, y + 1) >> 8) & 255) >= 128) {
        S().cell[S().nlogo][0] = int16_t(x);
        S().cell[S().nlogo][1] = int16_t(y);
        S().nlogo++;
      }
  seed = 11;
  for (int i = 0; i < S().nlogo; i++) {
    S().from[i][0] = int16_t(frand() * W);
    S().from[i][1] = int16_t(frand() * H);
    S().dly[i] = uint8_t(frand() * 50);
  }
  seed = 5;
  for (auto& s : S().star) {
    s[0] = int16_t(frand() * W);
    s[1] = int16_t(frand() * 200);
    s[2] = int16_t(frand() * 6);
  }
  if (app == BOOT_MESHTASTIC) meshInit();
  S().t0 = millis();
  S().on = true;
}

static void frame() {
  render((millis() - S().t0) / 1000.0f);
  present();
}

static void addLine(const char* line) {
  memcpy(S().lines[0], S().lines[1], sizeof(S().lines[0]));
  snprintf(S().lines[1], sizeof(S().lines[1]), "%s", line);
}

// Continua a animar durante ms (pára se o relógio não andar, como no simulador).
static void wait(uint32_t ms) {
  const uint32_t t0 = millis();
  uint32_t last = t0;
  while (millis() - t0 < ms) {
    frame();
    delay(15);
    const uint32_t now = millis();
    if (now == last) break;
    last = now;
  }
}

}  // namespace boot

// Um passo do arranque: guarda a mensagem e desenha um quadro.
static void splash(BootApp app, const char* version, const char* line) {
  if (!boot::S().on) boot::start(app, version);
  boot::addLine(line);
  boot::frame();
}

static void bootWait(uint32_t ms) {
  if (boot::S().on) boot::wait(ms);
}

// Fim do arranque: anima até MIN_S; qualquer tecla salta.
static void bootDone() {
  if (!boot::S().on) return;
  boot::S().done = true;
  uint32_t last = millis();
  while ((millis() - boot::S().t0) / 1000.0f < boot::MIN_S) {
    InputEvent ev;
    if (input::next(ev)) break;
    boot::frame();
    delay(15);
    const uint32_t now = millis();
    if (now == last) break;
    last = now;
  }
  boot::frame();
  boot::S().on = false;
}

// Só para o simulador: redesenha o quadro do instante atual.
static void bootRedraw() {
  if (boot::S().on) boot::frame();
}
