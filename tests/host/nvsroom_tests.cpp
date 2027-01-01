// Restos do MeshDeck e lugar livre na NVS, com uma NVS simulada.
#include <map>
#include <string>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <nvs.h>  // nvs_sim/nvs.h
#include "hw/nvsroom.h"

int bad = 0, good = 0;
#define CHECK(c, w) do { if (c) good++; else { bad++; printf("FALHOU: %s\n", w); } } while (0)
int main() {
  auto& m = sim();
  m = {{"meshdeck", 20}, {"md-meshcore", 30}, {"fd-meshtastic", 9}, {"fd-meshcore", 40}, {"airguard", 6}};
  uint32_t f, t;
  nvsroom::usable(f, t);
  CHECK(t == 504 && f == 504 - 105, "livre sem contar a página de reserva");
  CHECK(nvsroom::oldEntries() == 50, "conta só os nomes antigos");
  CHECK(nvsroom::clearOld() && nvsroom::oldEntries() == 0, "apaga-os");
  CHECK(m["fd-meshtastic"] == 9 && m["fd-meshcore"] == 40 && m["airguard"] == 6, "e não toca no resto");
  CHECK(!m.count("md-radio"), "nem cria os que não existiam");
  m["x"] = 600 - 55;
  nvsroom::usable(f, t);
  CHECK(f == 0, "só a reserva: 0 livres");
  printf("nvsroom: %d passaram, %d falharam\n", good, bad);
  return bad != 0;
}
