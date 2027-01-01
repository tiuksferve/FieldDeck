// notifyanim.h — aviso de mensagem direta, no estilo do DashDeck (anim.c).
//
// Ondas em blocos fecham sobre o centro, os blocos de um envelope de 8 bits
// voam de um anel à volta até ao lugar, o envelope balança com um brilho a
// pulsar e saem ondas; o nome de quem escreveu aparece letra a letra por baixo.
// Na cor da app. Incluído por kit.h dentro do namespace ui, depois de
// bootanim.h (usa os píxeis de boot::).
#pragma once

namespace notify {

using boot::B;
using boot::clampf;
using boot::ease;
using boot::mix;

static constexpr int NP = 3;               // píxeis por bloco
static constexpr int SW = 36, SH = 24;     // envelope em blocos
static constexpr int GL = 3;               // alcance do brilho (blocos)
static constexpr float FORM = 1.25f;       // os blocos chegam até aqui
static constexpr float DURATION = 6.0f;    // depois disto o aviso fecha-se sozinho
static constexpr uint32_t BG = 0x0D1015;

static uint32_t C[4];                      // principal, claro, escuro, tinta
struct Blocks {
  uint32_t grid[SH][SW];  // 0 = vazio; senão cor | 1 << 24
  int16_t from[SH][SW][2];
};
static Blocks& bk() {
  static Blocks& b = psram::cold<Blocks>();
  return b;
}
static uint8_t delay[SH][SW];
static uint8_t glow[SH + 2 * GL][SW + 2 * GL];
static char who[40];
static char sub[72];
static uint32_t startMs = 0;
static bool active = false;

static inline void rect(int x, int y, int w, int h, uint32_t c) { boot::rect(x, y, w, h, c); }
static inline void blendRect(int x, int y, int w, int h, uint32_t c, int a) { boot::rect(x, y, w, h, c, a); }
static inline bool on(int x, int y) { return x >= 0 && y >= 0 && x < SW && y < SH && bk().grid[y][x]; }

// envelope fechado: corpo, aba mais clara com o bico a 3/5 da altura, dobras, selo e contorno
static void buildMail() {
  memset(bk().grid, 0, sizeof(bk().grid));
  const float half = SW / 2.0f, my = SH * 0.6f, fy = SH * 0.5f;
  const uint32_t body = C[0], flap = mix(C[0], C[1], 120), fold = mix(C[0], C[2], 90), shade = mix(C[0], C[2], 50);
  for (int j = 0; j < SH; j++)
    for (int i = 0; i < SW; i++) {
      const float u = 1 - fabsf(i + 0.5f - half) / half;
      const float f = my * u;
      const float g = (SH - 1) - ((SH - 1) - fy) * u;
      uint32_t c = j >= SH - 4 ? shade : body;
      if (j > f + 1 && fabsf(j - g) < 0.7f) c = fold;
      if (j < f) c = j <= 2 ? mix(flap, 0xFFFFFF, 60) : flap;
      if (fabsf(j + 0.5f - f) < 0.9f) c = C[2];
      if (i == 0 || j == 0 || i == SW - 1 || j == SH - 1) c = C[2];
      bk().grid[j][i] = (1u << 24) | c;
    }
  for (int i = 1; i < SW - 1; i++)
    if ((bk().grid[1][i] & 0xFFFFFF) != C[2]) bk().grid[1][i] = (1u << 24) | mix(C[1], 0xFFFFFF, 90);
  const int sx = SW / 2, sy = int(my);
  for (int y = -2; y <= 2; y++)
    for (int x = -2; x <= 2; x++) {
      const int d = x * x + y * y;
      if (d <= 5) bk().grid[sy + y][sx + x] = (1u << 24) | (d >= 4 ? C[2] : d <= 1 ? 0xFFFFFF : C[1]);
    }
  for (int y = 0; y < SH + 2 * GL; y++)
    for (int x = 0; x < SW + 2 * GL; x++) {
      int best = 0;
      if (!on(x - GL, y - GL))
        for (int j = -GL; j <= GL; j++)
          for (int i = -GL; i <= GL; i++) {
            const int d = abs(i) > abs(j) ? abs(i) : abs(j);
            if (d && on(x - GL + i, y - GL + j) && (!best || d < best)) best = d;
          }
      glow[y][x] = uint8_t(best);
    }
  boot::seed = 41;
  for (int y = 0; y < SH; y++)
    for (int x = 0; x < SW; x++) {
      const float an = boot::frand() * 6.2831853f, r = 90 + boot::frand() * 50;
      bk().from[y][x][0] = int16_t(cosf(an) * r);
      bk().from[y][x][1] = int16_t(sinf(an) * r);
      delay[y][x] = uint8_t(boot::frand() * 35);
    }
}

// Começa o aviso. color: cor da app (RGB888).
static void start(const char* name, const char* subtitle, uint32_t color) {
  C[0] = color;
  C[1] = mix(color, 0xFFFFFF, 110);
  C[2] = mix(color, 0x000000, 190);
  C[3] = mix(color, 0xFFFFFF, 225);
  snprintf(who, sizeof(who), "%s", name ? name : "");
  snprintf(sub, sizeof(sub), "%s", subtitle ? subtitle : "");
  buildMail();
  startMs = millis();
  if (!startMs) startMs = 1;
  active = true;
}
static void stop() { active = false; }
static float elapsed() { return (millis() - startMs) / 1000.0f; }
static bool running() {
  if (active && elapsed() > DURATION) active = false;
  return active;
}

// círculo em blocos de 4 px (ondas de 8 bits)
static void ring8(int cx, int cy, int r, uint32_t c, int a) {
  if (r < 2 || a <= 0) return;
  const int n = int(r * 1.6f) + 8;
  int lx = -99, ly = -99;
  for (int k = 0; k < n; k++) {
    const float t = float(k) / n * 6.2831853f;
    const int x = (cx + int(lroundf(cosf(t) * r))) & ~3, y = (cy + int(lroundf(sinf(t) * r))) & ~3;
    if (x == lx && y == ly) continue;
    lx = x;
    ly = y;
    blendRect(x, y, 4, 4, c, a);
  }
}

// Desenha o quadro do instante t (segundos desde start) no ecrã inteiro.
static void draw(float t) {
  B = static_cast<uint16_t*>(cv.getBuffer());
  rect(0, 0, W, H, BG);
  const int cx = W / 2, cy = H * 40 / 100;
  for (int k = 0; k < 3; k++) {  // ondas a fechar sobre o centro
    const float p = clampf((t - k * 0.15f) / 0.8f);
    if (p > 0 && p < 1) ring8(cx, cy, int(130 - 105 * ease(p)), C[1], int(205 * (1 - p * 0.5f)));
  }
  int ox = cx - SW * NP / 2, oy = cy - SH * NP / 2;
  if (t < FORM) {
    for (int y = 0; y < SH; y++)
      for (int x = 0; x < SW; x++) {
        const uint32_t c = bk().grid[y][x];
        if (!c) continue;
        const float e = ease((t - 0.35f - delay[y][x] / 100.0f) / 0.55f);
        if (e <= 0) continue;
        const int tx = ox + x * NP, ty = oy + y * NP;
        const int px = int(lroundf(cx + bk().from[y][x][0] + (tx - cx - bk().from[y][x][0]) * e));
        const int py = int(lroundf(cy + bk().from[y][x][1] + (ty - cy - bk().from[y][x][1]) * e));
        rect(px, py, NP, NP, mix(C[1], c & 0xFFFFFF, int(e * 256)));
      }
  } else {
    const float kt = t - FORM;
    oy += int(lroundf(sinf(kt * 3.2f) * 1.4f)) * NP;  // balança
    const float pulse = 0.5f + 0.5f * sinf(kt * 4);
    for (int y = 0; y < SH + 2 * GL; y++)  // brilho com a forma do envelope
      for (int x = 0; x < SW + 2 * GL; x++) {
        const int d = glow[y][x];
        if (!d) continue;
        const int a = int((70 + 50 * pulse) * (GL + 1 - d) / (GL + 1));
        blendRect(ox + (x - GL) * NP, oy + (y - GL) * NP, NP, NP, C[1], a);
      }
    for (int y = 0; y < SH; y++)
      for (int x = 0; x < SW; x++)
        if (bk().grid[y][x]) rect(ox + x * NP, oy + y * NP, NP, NP, bk().grid[y][x] & 0xFFFFFF);
    for (int j = 0; j < 2; j++) {  // ondas a sair
      const float r = fmodf(kt * 60 + j * 30, 60);
      ring8(cx, cy, 72 + int(r), C[1], int(clampf(1 - r / 60) * 170));
    }
  }
  // o nome escreve-se letra a letra por baixo (Inter, na tinta da app)
  if (t > 1.3f && who[0]) {
    char part[40];
    int shown = int((t - 1.3f) / 0.07f), n = 0, chars = 0;
    for (const char* p = who; *p && n < int(sizeof(part)) - 1; p++) {
      if ((*p & 0xC0) != 0x80) {  // início de um carácter UTF-8
        if (chars == shown) break;
        chars++;
      }
      part[n++] = *p;
    }
    part[n] = 0;
    const uint16_t ink = lgfx::color565((C[3] >> 16) & 255, (C[3] >> 8) & 255, C[3] & 255);
    const lgfx::IFont* f = txtW(who, F_BIG) <= W - 16 ? F_BIG : F_TITLE;
    txt(W / 2, H - 66, part, ink, f, textdatum_t::middle_center);
  }
  if (t > 1.6f && sub[0]) {  // "Mensagem direta · dica": a dica vai numa linha à parte, mais discreta
    const uint16_t dim = lgfx::color565((C[1] >> 16) & 255, (C[1] >> 8) & 255, C[1] & 255);
    char a[72];
    snprintf(a, sizeof(a), "%s", sub);
    const char* hint = nullptr;
    if (char* dot = strstr(a, " \xC2\xB7 ")) {
      *dot = 0;
      hint = dot + 4;
    }
    txt(W / 2, H - 34, a, dim, F_BODY, textdatum_t::middle_center);
    if (hint) txt(W / 2, H - 16, hint, C_DIM, F_SMALL, textdatum_t::middle_center);
  }
}

}  // namespace notify
