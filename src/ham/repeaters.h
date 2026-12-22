// repeaters.h — lista de repetidores (Rede Nacional de Repetidores, REP).
//
// O site repetidores.rep.pt carrega a lista em JSON (dados RepeaterBook);
// o T-Deck descarrega-a por Wi-Fi e guarda só o que interessa num CSV no
// cartão (repetidores.csv), que também se pode fazer no PC (tools/rep_csv.py).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace rpt {

enum Mode : uint8_t { M_FM = 1, M_DMR = 2, M_DSTAR = 4, M_C4FM = 8, M_NXDN = 16, M_P25 = 32, M_M17 = 64, M_TETRA = 128 };
constexpr int MODE_COUNT = 8;
const char* modeName(int bit);  // bit 0 … 7

struct Repeater {
  char call[10] = "";
  float outMHz = 0, inMHz = 0;   // saída (o que se ouve) e entrada
  float pl = 0;                  // CTCSS (0 = nenhum, -1 = reservado)
  uint8_t modes = 0;
  uint8_t dmrCC = 0;
  bool onAir = true;
  bool emergency = false;
  int32_t latE7 = 0, lonE7 = 0;
  char city[24] = "";
  char site[36] = "";
  char updated[11] = "";         // AAAA-MM-DD
  double lat() const { return latE7 / 1e7; }
  double lon() const { return lonE7 / 1e7; }
  float offset() const { return inMHz - outMHz; }
};

// JSON do repetidores.rep.pt (lista de objectos). Devolve quantos leu.
int parseRepJson(const char* json, size_t len, Repeater* out, int cap);

extern const char* const CSV_HEADER;
size_t toCsv(const Repeater& r, char* out, size_t cap);
bool fromCsv(const char* line, Repeater& r);

}  // namespace rpt
