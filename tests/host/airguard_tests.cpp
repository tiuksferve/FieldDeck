// hw/airguard com NVS e relógio simulados: a conta do tempo no ar entre arranques.
// O módulo é incluído inteiro, para boot() o poder repor como num reinício.
#include <math.h>
#include <stdio.h>
#include "Preferences.h"
#include "app/airledger.h"
#include "hw/clock.h"

static uint32_t g_ms = 0, g_epoch = 0;
static uint32_t millis() { return g_ms; }
static void (*g_shutdown)() = nullptr;
static int esp_register_shutdown_handler(void (*f)()) { g_shutdown = f; return 0; }
uint32_t clk::trustedEpoch() { return g_epoch; }

#include "../../src/hw/airguard.cpp"

static int g_ok = 0, g_bad = 0;
#define CHECK(c, w) do { if (c) g_ok++; else { g_bad++; printf("FALHOU: %s (linha %d)\n", w, __LINE__); } } while (0)

// Recomeça o módulo como depois de um reinício.
static void boot(uint32_t epoch) {
  using namespace airguard;
  g_led.clear();
  g_begun = g_needShift = g_stored = g_txSinceBoot = false;
  g_savedEpoch = g_unsavedMs = g_lastSaveMs = g_refusedMs = 0;
  g_ms = 0;
  g_epoch = epoch;
  setLimitPct(10);
  begin();
}
// Ligado durante `min` minutos, a chamar poll() como o rádio.
static void run(uint32_t min) {
  for (uint32_t i = 0; i < min * 6; i++) {
    g_ms += 10000;
    if (g_epoch) g_epoch += 10;
    airguard::poll();
  }
}

int main() {
  using namespace airguard;
  // 1) ligado sem parar: sai tudo ao fim de uma hora
  boot(0);
  onTx(300000);
  CHECK(usedMs() == 300000, "conta");
  CHECK(!allows(70000) && allows(60000), "limite de 360 s");
  run(59);
  CHECK(usedMs() == 300000, "59 min: ainda conta");
  run(2);
  CHECK(usedMs() == 0, "61 min: zerou");

  // 2) cortes de energia sem hora, sem emitir: a idade não volta ao início
  fakeNvs().ns.clear();
  boot(0);
  onTx(60000);
  for (int k = 0; k < 7; k++) {
    boot(0);
    run(11);  // 11 min de cada vez; perdem-se no máximo 5 por corte
  }
  boot(0);
  CHECK(usedMs() == 0, "sem hora, 77 min ligado aos bocados: zerou");

  // 3) reiniciar logo a seguir não apaga nada
  fakeNvs().ns.clear();
  boot(0);
  onTx(60000);
  for (int k = 0; k < 5; k++) boot(0);
  CHECK(usedMs() == 60000, "reinicios seguidos: conta toda");

  // 4) reinício pedido (mudar de app) grava a idade certa
  run(3);
  g_shutdown();
  boot(0);
  run(3);
  g_shutdown();
  boot(0);
  AirInfo a;
  info(a, 2000);
  CHECK(a.oldest() == 6, "idade guardada ao reiniciar");

  // 5) guardado com hora, arranca sem ela: regravar não perde o tempo desligado
  fakeNvs().ns.clear();
  boot(1800000000);
  onTx(60000);
  boot(0);  // esteve desligado 50 min, mas ainda não o sabe
  run(6);   // regravou aos 5 min
  CHECK(usedMs() == 60000, "sem hora conta tudo");
  boot(1800000000 + 56 * 60);
  CHECK(usedMs() == 60000, "56 min: ainda conta");
  boot(1800000000 + 63 * 60);
  CHECK(usedMs() == 0, "63 min: saiu");

  // 6) o mesmo, mas emitiu: o que é novo nunca fica mais velho do que é
  fakeNvs().ns.clear();
  boot(1800000000);
  onTx(30000);
  boot(0);
  run(1);
  onTx(60000);
  run(6);
  boot(1800000000 + 65 * 60);
  CHECK(usedMs() >= 60000, "o que se emitiu sem hora continua a contar");

  // 7) o que se mostra no ecrã
  fakeNvs().ns.clear();
  boot(0);
  onTx(359000);
  info(a, 2000);
  CHECK(a.limitMs == 360000 && a.usedMs == 359000 && a.freeMs() == 1000, "usado, limite e livre");
  CHECK(a.waitMs > 0 && a.waitMs <= 61 * 60000, "quanto falta");
  setLimitPct(100);
  info(a, 2000);
  CHECK(a.unlimited() && a.waitMs == 0, "sem limite");

  printf("airguard: %d passaram, %d falharam\n", g_ok, g_bad);
  return g_bad ? 1 : 0;
}
