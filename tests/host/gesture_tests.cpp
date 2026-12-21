// gesture_tests.cpp — reconhecimento de gestos do ecrã tátil (ui/gesture.h).
#include <stdio.h>

#include <vector>

#include "ui/gesture.h"

static int g_fail = 0, g_pass = 0;
#define CHECK(c)                                                 \
  do {                                                           \
    if (c) g_pass++;                                             \
    else { g_fail++; printf("FALHOU %s:%d  %s\n", __FILE__, __LINE__, #c); } \
  } while (0)

struct Rec {
  GestureDetector d;
  std::vector<Gesture> out;
  uint32_t t = 0;
  void one(int x, int y, uint32_t dt = 15) {
    t += dt;
    int16_t xs[1] = {int16_t(x)}, ys[1] = {int16_t(y)};
    d.feed(t, 1, xs, ys, [&](const Gesture& g) { out.push_back(g); });
  }
  void two(int x0, int y0, int x1, int y1, uint32_t dt = 15) {
    t += dt;
    int16_t xs[2] = {int16_t(x0), int16_t(x1)}, ys[2] = {int16_t(y0), int16_t(y1)};
    d.feed(t, 2, xs, ys, [&](const Gesture& g) { out.push_back(g); });
  }
  void up(uint32_t dt = 15) {
    t += dt;
    d.feed(t, 0, nullptr, nullptr, [&](const Gesture& g) { out.push_back(g); });
  }
  void idle(uint32_t dt) {
    t += dt;
    d.tick(t, [&](const Gesture& g) { out.push_back(g); });
  }
  int count(GestureKind k) const {
    int n = 0;
    for (auto& g : out) n += g.kind == k;
    return n;
  }
};

int main() {
  {  // toque simples, com um pequeno tremor do dedo
    Rec r;
    r.one(100, 80);
    r.one(103, 82);
    r.up();
    CHECK(r.out.size() == 1 && r.out[0].kind == G_TAP && r.out[0].x == 100 && r.out[0].y == 80);
  }
  {  // duplo toque
    Rec r;
    r.one(50, 50);
    r.up();
    r.one(55, 52, 150);
    r.up();
    CHECK(r.count(G_TAP) == 1 && r.count(G_DOUBLE_TAP) == 1);
    // um terceiro toque logo a seguir volta a ser simples
    r.one(55, 52, 100);
    r.up();
    CHECK(r.count(G_TAP) == 2);
  }
  {  // dois toques afastados não são duplo toque
    Rec r;
    r.one(20, 50);
    r.up();
    r.one(200, 50, 100);
    r.up();
    CHECK(r.count(G_TAP) == 2 && r.count(G_DOUBLE_TAP) == 0);
  }
  {  // toques demasiado espaçados
    Rec r;
    r.one(20, 50);
    r.up();
    r.one(20, 50, 600);
    r.up();
    CHECK(r.count(G_DOUBLE_TAP) == 0);
  }
  {  // toque longo: sai pelo tempo e o levantar já não dá toque
    Rec r;
    r.one(70, 90);
    r.idle(300);
    CHECK(r.out.empty());
    r.idle(400);
    CHECK(r.count(G_LONG) == 1 && r.out[0].x == 70);
    r.up();
    CHECK(r.count(G_TAP) == 0 && r.out.size() == 1);
  }
  {  // arrastar: deltas somam o movimento e o fim dá o total
    Rec r;
    r.one(200, 100);
    for (int i = 1; i <= 10; i++) r.one(200 - 10 * i, 100 + i);
    r.up();
    int sx = 0, sy = 0;
    for (auto& g : r.out)
      if (g.kind == G_DRAG) { sx += g.dx; sy += g.dy; }
    CHECK(sx == -100 && sy == 10);
    CHECK(r.count(G_TAP) == 0 && r.count(G_SWIPE) == 1);
    const Gesture& sw = r.out.back();
    CHECK(sw.kind == G_SWIPE && sw.dx == -100 && sw.dy == 10 && sw.x == 200 && sw.y == 100);
  }
  {  // pinça a abrir de 20 para 60 px: escala total ≈ 3
    Rec r;
    r.two(150, 120, 170, 120);
    for (int i = 1; i <= 10; i++) r.two(150 - 2 * i, 120, 170 + 2 * i, 120);
    r.up();
    float sc = 1;
    for (auto& g : r.out)
      if (g.kind == G_PINCH) sc *= g.scale;
    CHECK(sc > 2.9f && sc < 3.1f);
    CHECK(r.count(G_TAP) == 0 && r.count(G_SWIPE) == 0);
  }
  {  // pinça que acaba com um dedo: não vira arrasto nem toque
    Rec r;
    r.one(100, 100);
    r.two(100, 100, 160, 100);
    r.two(90, 100, 170, 100);
    r.one(90, 100);
    r.one(40, 100);
    r.up();
    CHECK(r.count(G_DRAG) == 0 && r.count(G_TAP) == 0 && r.count(G_SWIPE) == 0);
  }
  printf("gestos: %d passaram, %d falharam\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
