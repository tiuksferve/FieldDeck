#include "app/spectrum.h"

#include <math.h>
#include <string.h>

namespace spec {

bool isEu(float mhz) { return mhz >= 863.0f && mhz <= 870.0f; }

int spansFor(float mtMHz, float mcMHz, Span* out, int cap) {
  if (cap < 2) return 0;
  const float mid = (mtMHz + mcMHz) / 2;
  // Pormenor (2 MHz) centrado na rede: no meio das duas se couberem, senão na 1.ª.
  // Fica na grelha de 25 kHz para os passos não mudarem de sítio.
  const float c = fabsf(mtMHz - mcMHz) <= 1.6f ? mid : mtMHz;
  const float c25 = lroundf(c * 40.0f) / 40.0f;
  out[1] = Span{c25 - 1.0f, 0.025f, 81, 62.5f};
  if (isEu(mtMHz) || isEu(mcMHz)) out[0] = Span{863.0f, 0.1f, 71, 125};
  else out[0] = Span{mid - 3.5f, 0.1f, 71, 125};
  return 2;
}

int euSubBands(const SubBand** out) {
  // ETSI EN 300 220 / CEPT 70-03: as duas que as redes LoRa usam por cá.
  static const SubBand b[] = {{868.0f, 868.6f, "1%"}, {869.4f, 869.65f, "10%"}};
  *out = b;
  return 2;
}

void Spectrum::configure(const Span& s) {
  span_ = s;
  if (span_.bins > MAX_BINS) span_.bins = MAX_BINS;
  if (span_.bins < 2) span_.bins = 2;
  for (int i = 0; i < MAX_BINS; i++) {
    cur[i] = -200;
    peak[i] = -200;
    floor_[i] = -200;
  }
  memset(rows, -128, sizeof(rows));
  rowHead = rowsFilled = 0;
  sweeps = 0;
  pos = 0;
  primed_ = false;
}

int Spectrum::binOf(float mhz) const {
  const float k = (mhz - span_.startMHz) / span_.stepMHz;
  const int b = int(lroundf(k));
  return b < 0 || b >= span_.bins ? -1 : b;
}

void Spectrum::resetPeaks() {
  for (int i = 0; i < span_.bins; i++) peak[i] = cur[i];
}

bool Spectrum::step(Measure m, int budget) {
  bool done = false;
  while (budget-- > 0) {
    const float v = m(freqOf(pos));
    cur[pos] = v;
    if (v > peak[pos]) peak[pos] = v;
    if (!primed_ || v < floor_[pos]) floor_[pos] = v;
    else floor_[pos] += 0.02f * (v - floor_[pos]);
    const float c = v < -128 ? -128 : v > 0 ? 0 : v;
    rows[rowHead][pos] = int8_t(lroundf(c));
    if (++pos >= span_.bins) {
      pos = 0;
      rowHead = (rowHead + 1) % ROWS;
      if (rowsFilled < ROWS) rowsFilled++;
      sweeps++;
      primed_ = true;
      done = true;
    }
  }
  return done;
}

float Spectrum::noiseFloor() const {
  float v[MAX_BINS];
  const int n = span_.bins;
  for (int i = 0; i < n; i++) v[i] = floor_[i];
  // mediana (inserção: são poucos)
  for (int i = 1; i < n; i++)
    for (int j = i; j > 0 && v[j] < v[j - 1]; j--) {
      const float t = v[j];
      v[j] = v[j - 1];
      v[j - 1] = t;
    }
  return v[n / 2];
}

int Spectrum::strongest() const {
  int b = 0;
  for (int i = 1; i < span_.bins; i++)
    if (cur[i] > cur[b]) b = i;
  return b;
}

void Spectrum::tick(Measure m, int budget, uint32_t nowMs) {
  if (!fixed) {
    step(m, budget);
    return;
  }
  const float v = m(fixedMHz);
  fixedLast = v;
  if (v > winMax_) winMax_ = v;
  if (nowMs - winStart_ >= 50) {
    fixedAdd(winMax_);
    winMax_ = -200;
    winStart_ = nowMs;
  }
}

void Spectrum::fixedReset() {
  winMax_ = -200;
  fixedLast = -200;
  histHead = histN = 0;
  fixedMax = -200;
  fixedFloor = 0;
}

void Spectrum::fixedAdd(float dbm) {
  hist[histHead] = dbm;
  histHead = (histHead + 1) % HIST;
  if (histN < HIST) histN++;
  if (dbm > fixedMax) fixedMax = dbm;
  if (histN == 1 || dbm < fixedFloor) fixedFloor = dbm;
  else fixedFloor += 0.01f * (dbm - fixedFloor);
}

uint32_t tickIntervalMs(float above) {
  if (above < 3) return 0;
  if (above >= 30) return 100;
  // 3 dB → 1 s, 30 dB → 0,1 s (exponencial: cada 3 dB a mais, ~25% mais rápido)
  return uint32_t(1000.0f * powf(0.1f, (above - 3) / 27.0f));
}

bool channelBins(const Spectrum& s, float mhz, float bwKHz, int& b0, int& b1) {
  const int c = s.binOf(mhz);
  if (c < 0) return false;
  const float half = bwKHz / 2000.0f;
  b0 = b1 = c;
  while (b0 > 0 && s.freqOf(b0 - 1) >= mhz - half - 1e-4f) b0--;
  while (b1 + 1 < s.span().bins && s.freqOf(b1 + 1) <= mhz + half + 1e-4f) b1++;
  return true;
}

float channelFloor(const Spectrum& s, float mhz, float bwKHz) {
  int b0, b1;
  if (!channelBins(s, mhz, bwKHz, b0, b1)) return -200;
  float sum = 0;
  for (int b = b0; b <= b1; b++) sum += s.floor_[b];
  return sum / float(b1 - b0 + 1);
}

float channelLevel(const Spectrum& s, float mhz, float bwKHz) {
  int b0, b1;
  if (!channelBins(s, mhz, bwKHz, b0, b1)) return -200;
  float m = -200;
  for (int b = b0; b <= b1; b++)
    if (s.cur[b] > m) m = s.cur[b];
  return m;
}

int strongestOutside(const Spectrum& s, float mhz, float bwKHz) {
  int b0 = -1, b1 = -2;
  channelBins(s, mhz, bwKHz, b0, b1);
  int best = -1;
  for (int b = 0; b < s.span().bins; b++) {
    if (b >= b0 && b <= b1) continue;
    if (best < 0 || s.peak[b] > s.peak[best]) best = b;
  }
  return best;
}

float snrLimitDb(int sf) {
  if (sf < 7) sf = 7;
  if (sf > 12) sf = 12;
  return -7.5f - 2.5f * float(sf - 7);
}

float minSignalDbm(float floorDbm, float measBwKHz, float netBwKHz, int sf) {
  const float bw = netBwKHz > 0 && measBwKHz > 0 ? 10.0f * log10f(netBwKHz / measBwKHz) : 0;
  return floorDbm + bw + snrLimitDb(sf);
}

const SubBand* subBandOf(float mhz) {
  const SubBand* sb;
  const int n = euSubBands(&sb);
  for (int i = 0; i < n; i++)
    if (mhz >= sb[i].lo && mhz <= sb[i].hi) return &sb[i];
  return nullptr;
}

void Occupancy::add(bool busy) {
  const uint8_t m = uint8_t(1u << (head & 7));
  if (busy) bits[head >> 3] |= m;
  else bits[head >> 3] &= uint8_t(~m);
  head = (head + 1) % N;
  if (n < N) n++;
}

int Occupancy::pct() const {
  if (!n) return -1;
  int busy = 0;
  for (int i = 0; i < n; i++) {
    const int k = (head - 1 - i + N) % N;
    if (bits[k >> 3] & (1u << (k & 7))) busy++;
  }
  return (busy * 100 + n / 2) / n;
}

}  // namespace spec
