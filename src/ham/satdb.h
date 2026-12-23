// satdb.h — os satélites do FieldDeck Rádio: TLE do cartão, frequências e as
// passagens das próximas 24 h, calculadas aos poucos no ciclo principal.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "ham/sat.h"

namespace sat {

struct Entry {
  Tle tle;
  Orbit orbit;
  PassFinder pf;
  char shortName[12] = "";  // da tabela de frequências (ou o nome do TLE)
  int8_t tp[4] = {-1, -1, -1, -1};
  uint8_t nTp = 0;
  bool fav = false;         // tem frequências na tabela
  bool computed = false;
  bool started = false;     // a meio do cálculo
  uint32_t from = 0;        // início da janela calculada
};

class Db {
 public:
  static constexpr int MAX_SATS = 120;
  static constexpr int MAX_TP = 40;

  Db(Entry* buf, int cap) : e_(buf), cap_(cap < MAX_SATS ? cap : MAX_SATS) {}
  void clear() { n_ = 0; version_++; }
  // Texto no formato de 3 linhas da Celestrak. Devolve quantos satélites leu.
  int loadTleText(const char* text, size_t len);
  bool addTle(const char* name, const char* l1, const char* l2);
  void setTransponders(const Transponder* t, int n);
  void setSite(const Site& s);
  const Site& site() const { return site_; }
  void setAll(bool all);    // calcular todos ou só os da tabela
  bool all() const { return all_; }
  void setMinEl(float e);

  // Trabalho em segundo plano (no máximo `budget` propagações). true se mudou alguma coisa.
  bool work(uint32_t now, int budget);
  bool busy() const;        // ainda há satélites por calcular

  int count() const { return n_; }
  Entry& at(int i) { return e_[i]; }
  const Entry& at(int i) const { return e_[i]; }
  int tpCount() const { return nTp_; }
  const Transponder& tp(int i) const { return tp_[i]; }
  bool shown(int i) const { return all_ || e_[i].fav; }

  struct Item {
    int sat;
    Pass p;
  };
  // Passagens por ordem de AOS (as que ainda não acabaram), dos satélites mostrados.
  int upcoming(uint32_t now, Item* out, int cap) const;
  // Satélites geoestacionários visíveis (QO-100).
  int geos(int* out, int cap) const;
  double newestTleAgeDays(uint32_t now) const;
  uint32_t version() const { return version_; }

 private:
  void match(Entry& e);
  Entry* e_;
  int cap_;
  int n_ = 0;
  Transponder tp_[MAX_TP];
  int nTp_ = 0;
  Site site_;
  bool all_ = false;
  float minEl_ = 5;
  int next_ = 0;            // próximo satélite a calcular
  uint32_t version_ = 1;
};

}  // namespace sat
