// sat.h — satélites de radioamador: órbitas (SGP4/SDP4, biblioteca de
// Vallado via hopperpop/Sgp4), azimute/elevação, Doppler e próximas passagens.
//
// Os TLE vêm de um ficheiro no cartão (formato de 3 linhas da Celestrak); as
// frequências de uma tabela própria (sats_default) que o cartão pode substituir.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "sgp4unit.h"

namespace sat {

struct Tle {
  char name[25] = "";
  char l1[72] = "", l2[72] = "";
  uint32_t norad = 0;
  double epochJd = 0;  // da linha 1
};
// Valida o formato e as somas de controlo das duas linhas.
bool parseTle(const char* name, const char* l1, const char* l2, Tle& out);

class Orbit {
 public:
  bool init(const Tle& t);
  bool ok() const { return ok_; }
  // Posição e velocidade TEME (km, km/s) no instante t (segundos Unix).
  bool at(double t, double r[3], double v[3]);
  double periodMin() const { return period_; }
  bool geo() const { return period_ > 1300 && period_ < 1580; }  // geoestacionário (QO-100)
  double epochJd() const { return rec_.jdsatepoch; }

 private:
  elsetrec rec_;
  bool ok_ = false;
  double period_ = 0;
};

struct Site {
  double lat = 0, lon = 0, altM = 0;
};
struct Look {
  double az = 0, el = 0;       // graus
  double rangeKm = 0;
  double rateKmS = 0;          // velocidade radial (+ = a afastar-se)
  double subLat = 0, subLon = 0, altKm = 0;
};
bool look(Orbit& o, const Site& s, double t, Look& out);

// Doppler: o que se ouve (descida) e o que se transmite para chegar certo (subida).
inline double rxHz(double hz, double rateKmS) { return hz * (1.0 - rateKmS / 299792.458); }
inline double txHz(double hz, double rateKmS) { return hz / (1.0 - rateKmS / 299792.458); }

struct Pass {
  uint32_t aos = 0, tca = 0, los = 0;
  float maxEl = 0, azAos = 0, azTca = 0, azLos = 0;
};

// Procura de passagens aos bocados (para não parar o ciclo principal).
class PassFinder {
 public:
  void begin(Orbit* o, const Site& s, uint32_t from, uint32_t to, float minEl);
  // Faz no máximo `budget` propagações; true quando acabou.
  bool run(int budget);
  bool done() const { return done_; }
  int count() const { return n_; }
  const Pass& pass(int i) const { return p_[i]; }
  static constexpr int MAX = 12;

 private:
  double elAt(double t);
  Orbit* o_ = nullptr;
  Site s_;
  uint32_t t_ = 0, to_ = 0;
  float minEl_ = 0;
  double prevEl_ = -90;
  bool started_ = false, done_ = true;
  int budget_ = 0;
  Pass p_[MAX];
  int n_ = 0;
};

// Tabela de frequências.
enum Kind : uint8_t { K_FM, K_LINEAR, K_DIGI, K_BEACON };
struct Transponder {
  char sat[12] = "";       // nome curto (SO-50)
  char match[22] = "";     // parte do nome no TLE da Celestrak: "(SO-50)"
  char label[16] = "";     // "FM", "SSB/CW", "APRS"…
  Kind kind = K_FM;
  double upLo = 0, upHi = 0;  // MHz (0 = só descida)
  double dnLo = 0, dnHi = 0;
  bool inverting = false;
  uint16_t toneDHz = 0;    // CTCSS × 10 (670 = 67,0 Hz)
  char note[40] = "";
};
// Tabela de origem (frequências conhecidas; confirmar no estado AMSAT).
int defaultTransponders(Transponder* out, int cap);
// Linha CSV: sat;match;label;kind;up_lo;up_hi;dn_lo;dn_hi;inv;tone;nota  (MHz, tom em Hz)
bool transponderFromCsv(const char* line, Transponder& t);
extern const char* const TRANSPONDER_CSV_HEADER;

// Banda linear: posição na banda de descida → subida correspondente (MHz, sem Doppler).
double linearUplink(const Transponder& t, double dnMHz);

}  // namespace sat
