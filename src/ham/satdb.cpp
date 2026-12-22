#include "ham/satdb.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "app/geo.h"

namespace sat {

namespace {
constexpr uint32_t WINDOW = 24 * 3600;
constexpr uint32_t REFRESH = 3 * 3600;  // recalcular quando a janela envelhece

// Próxima linha (sem o fim de linha). Devolve o início da seguinte.
const char* line(const char* p, const char* end, char* out, size_t cap) {
  size_t o = 0;
  while (p < end && *p != '\n') {
    if (*p != '\r' && o + 1 < cap) out[o++] = *p;
    p++;
  }
  out[o] = 0;
  return p < end ? p + 1 : end;
}
}  // namespace

bool Db::addTle(const char* name, const char* l1, const char* l2) {
  if (n_ >= cap_) return false;
  Entry& e = e_[n_];
  e = Entry();
  if (!parseTle(name, l1, l2, e.tle) || !e.orbit.init(e.tle)) return false;
  for (int i = 0; i < n_; i++)  // o mesmo satélite outra vez: fica o TLE mais recente
    if (e_[i].tle.norad == e.tle.norad) {
      if (e.tle.epochJd > e_[i].tle.epochJd) {
        e_[i] = e;
        match(e_[i]);
      }
      return true;
    }
  match(e);
  n_++;
  version_++;
  return true;
}

int Db::loadTleText(const char* text, size_t len) {
  const char* p = text;
  const char* end = text + len;
  char a[80], b[80], c[80];
  int n = 0;
  a[0] = 0;
  while (p < end) {
    p = line(p, end, b, sizeof(b));
    if (b[0] == '1' && b[1] == ' ') {
      p = line(p, end, c, sizeof(c));
      if (addTle(a, b, c)) n++;
      a[0] = 0;
    } else {
      snprintf(a, sizeof(a), "%s", b);
    }
  }
  return n;
}

void Db::match(Entry& e) {
  e.nTp = 0;
  e.fav = false;
  // "SAUDISAT 1C (SO-50)" → "SO-50"; sem parênteses, o nome do TLE
  const char* src = e.tle.name;
  size_t len = strlen(src);
  const char* open = strchr(src, '(');
  const char* close = open ? strchr(open, ')') : nullptr;
  if (open && close && close > open + 1) {
    src = open + 1;
    len = size_t(close - src);
  }
  if (len >= sizeof(e.shortName)) len = sizeof(e.shortName) - 1;
  memcpy(e.shortName, src, len);
  e.shortName[len] = 0;
  for (int i = 0; i < nTp_ && e.nTp < 4; i++) {
    if (!strstr(e.tle.name, tp_[i].match)) continue;
    e.tp[e.nTp++] = int8_t(i);
    e.fav = true;
    snprintf(e.shortName, sizeof(e.shortName), "%s", tp_[i].sat);
  }
}

void Db::setTransponders(const Transponder* t, int n) {
  nTp_ = n < MAX_TP ? n : MAX_TP;
  for (int i = 0; i < nTp_; i++) tp_[i] = t[i];
  for (int i = 0; i < n_; i++) {
    match(e_[i]);
    e_[i].computed = e_[i].started = false;
  }
  version_++;
}

void Db::setSite(const Site& s) {
  // só recalcula se mudou mais de 5 km
  if (haversineKm(s.lat, s.lon, site_.lat, site_.lon) < 5 && fabs(s.altM - site_.altM) < 500) {
    site_.altM = s.altM;
    return;
  }
  site_ = s;
  for (int i = 0; i < n_; i++) e_[i].computed = e_[i].started = false;
  version_++;
}

void Db::setAll(bool all) {
  if (all == all_) return;
  all_ = all;
  version_++;
}

void Db::setMinEl(float e) {
  if (e == minEl_) return;
  minEl_ = e;
  for (int i = 0; i < n_; i++) e_[i].computed = e_[i].started = false;
  version_++;
}

bool Db::busy() const {
  for (int i = 0; i < n_; i++)
    if (shown(i) && !e_[i].computed) return true;
  return false;
}

bool Db::work(uint32_t now, int budget) {
  if (!n_ || !now) return false;
  bool changed = false;
  for (int tries = 0; tries < n_ && budget > 0; tries++) {
    if (next_ >= n_) next_ = 0;
    Entry& e = e_[next_];
    const bool stale = e.computed && now - e.from >= REFRESH;
    if (!shown(next_) || (e.computed && !stale)) {
      next_++;
      continue;
    }
    if (stale || !e.started) {  // começar (ou recomeçar) a janela de 24 h
      e.computed = false;
      e.started = true;
      e.from = now;
      e.pf.begin(&e.orbit, site_, now, now + WINDOW, minEl_);
    }
    if (e.pf.run(budget)) {
      e.computed = true;
      e.started = false;
      changed = true;
      next_++;
    }
    budget = 0;  // um satélite por chamada
  }
  if (changed) version_++;
  return changed;
}

int Db::upcoming(uint32_t now, Item* out, int cap) const {
  int n = 0;
  for (int i = 0; i < n_; i++) {
    if (!shown(i) || !e_[i].computed) continue;
    const PassFinder& pf = e_[i].pf;
    for (int k = 0; k < pf.count(); k++) {
      const Pass& p = pf.pass(k);
      if (p.los < now) continue;
      // inserção por ordem de AOS
      int j = n < cap ? n : cap - 1;
      if (n >= cap && p.aos >= out[cap - 1].p.aos) continue;
      while (j > 0 && out[j - 1].p.aos > p.aos) {
        out[j] = out[j - 1];
        j--;
      }
      out[j] = Item{i, p};
      if (n < cap) n++;
    }
  }
  return n;
}

int Db::geos(int* out, int cap) const {
  int n = 0;
  for (int i = 0; i < n_ && n < cap; i++)
    if (shown(i) && e_[i].orbit.geo()) out[n++] = i;
  return n;
}

double Db::newestTleAgeDays(uint32_t now) const {
  double newest = 0;
  for (int i = 0; i < n_; i++)
    if (e_[i].tle.epochJd > newest) newest = e_[i].tle.epochJd;
  if (!newest) return -1;
  return now / 86400.0 + 2440587.5 - newest;
}

}  // namespace sat
