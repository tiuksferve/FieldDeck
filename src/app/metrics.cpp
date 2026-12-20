#include "app/metrics.h"

#include <algorithm>
#include <string.h>

static constexpr uint32_t HOUR_MS = 3600UL * 1000;
static constexpr uint32_t TEN_S = 10000;

HourBucket& Metrics::bucket(uint32_t nowMs) {
  uint32_t id = nowMs / HOUR_MS;
  HourBucket& b = hours[id % HOURS];
  if (b.hourId != id) {
    b = HourBucket();
    b.hourId = id;
  }
  return b;
}

const HourBucket* Metrics::hour(uint32_t nowMs, int ago) const {
  uint32_t id = nowMs / HOUR_MS;
  if (uint32_t(ago) > id) return nullptr;
  const HourBucket& b = hours[(id - ago) % HOURS];
  return b.hourId == id - ago ? &b : nullptr;
}

static void addAir(uint32_t* ids, uint32_t* air, uint32_t nowMs, uint32_t ms) {
  uint32_t id = nowMs / TEN_S;
  int i = id % 6;
  if (ids[i] != id) { ids[i] = id; air[i] = 0; }
  air[i] += ms;
}

void Metrics::onRx(uint32_t nowMs, uint32_t airMs, float snr, int16_t rssi, int hops, uint8_t hopLimit, bool viaMqtt,
                   bool decoded, uint16_t port, uint8_t relayNode) {
  rxTotal++;
  HourBucket& b = bucket(nowMs);
  b.rx++;
  b.rxAirMs += airMs;
  addAir(minBucketId_, minAir_, nowMs, airMs);
  if (decoded) rxDecoded++;
  else rxUndecodable++;
  if (viaMqtt) { rxMqtt++; return; }  // sinal e saltos de MQTT não dizem nada do RF
  b.snrSum += snr;
  b.snrN++;
  snrSum += snr;
  snrN++;
  int si = int((snr + 20) / 2);
  snrHist[si < 0 ? 0 : si >= SNR_BINS ? SNR_BINS - 1 : si]++;
  int ri = (rssi + 130) / 10;
  rssiHist[ri < 0 ? 0 : ri >= RSSI_BINS ? RSSI_BINS - 1 : ri]++;
  if (hops >= 0) {
    hopsHist[hops > 7 ? 7 : hops]++;
    hopsSum += hops;
    hopsN++;
    if (hops == 0) rxDirect++;
    else rxRelayed++;
  }
  if (hopLimit == 0) hopExhausted++;
  if (relayNode) relayCount[relayNode]++;
  if (!decoded || !port) return;  // port 0: eco nosso, não decifrado aqui
  for (int i = 0; i < PORT_SLOTS; i++) {
    if (portCount[i] && portId[i] == port) { portCount[i]++; return; }
  }
  for (int i = 0; i < PORT_SLOTS; i++) {
    if (!portCount[i]) { portId[i] = port; portCount[i] = 1; return; }
  }
}

void Metrics::onDuplicate(uint32_t nowMs) {
  rxDup++;
  bucket(nowMs).dup++;
}

void Metrics::onTx(uint32_t nowMs, uint32_t airMs, bool rebroadcast) {
  txTotal++;
  if (rebroadcast) txRebroadcast++;
  HourBucket& b = bucket(nowMs);
  b.tx++;
  b.txAirMs += airMs;
  addAir(minBucketId_, minAir_, nowMs, airMs);
}

void Metrics::onDmResult(bool ok, uint32_t rttMs) {
  if (!ok) { dmFailed++; return; }
  dmAcked++;
  rtt[rttHead] = rttMs;
  rttHead = uint8_t((rttHead + 1) % RTT_SAMPLES);
  if (rttCount < RTT_SAMPLES) rttCount++;
}

void Metrics::onLink(uint32_t a, uint32_t b, float snr, uint32_t nowMs) {
  for (uint8_t i = 0; i < linkCount; i++) {
    if (links[i].a == a && links[i].b == b) { links[i].snr = snr; links[i].ms = nowMs; return; }
  }
  uint8_t slot = linkCount;
  if (linkCount < MAX_LINKS) linkCount++;
  else {
    slot = 0;
    for (uint8_t i = 1; i < MAX_LINKS; i++)
      if (int32_t(links[slot].ms - links[i].ms) > 0) slot = i;
  }
  links[slot] = Link{a, b, snr, nowMs};
}

float Metrics::channelUtilization(uint32_t nowMs) const {
  uint32_t id = nowMs / TEN_S, sum = 0;
  for (int i = 0; i < 6; i++)
    if (id - minBucketId_[i] < 6) sum += minAir_[i];
  return sum * 100.0f / 60000.0f;
}

uint32_t Metrics::txAirLastHourMs(uint32_t nowMs) const {
  // Hora actual inteira + a fracção da anterior que ainda cabe na janela.
  const HourBucket* cur = hour(nowMs, 0);
  const HourBucket* prev = hour(nowMs, 1);
  uint32_t into = nowMs % HOUR_MS;
  uint32_t ms = cur ? cur->txAirMs : 0;
  if (prev) ms += uint32_t(uint64_t(prev->txAirMs) * (HOUR_MS - into) / HOUR_MS);
  return ms;
}

float Metrics::airUtilTx(uint32_t nowMs) const { return txAirLastHourMs(nowMs) * 100.0f / HOUR_MS; }

void Metrics::tick(uint32_t nowMs) {
  if (lastSampleMs_ && nowMs - lastSampleMs_ < 600000) return;
  lastSampleMs_ = nowMs ? nowMs : 1;
  chutil[chutilHead] = channelUtilization(nowMs);
  chutilHead = uint16_t((chutilHead + 1) % CHUTIL_SAMPLES);
  if (chutilCount < CHUTIL_SAMPLES) chutilCount++;
}

bool Metrics::latency(uint32_t& avg, uint32_t& median, uint32_t& p90) const {
  if (!rttCount) return false;
  uint32_t v[RTT_SAMPLES];
  uint64_t sum = 0;
  for (uint8_t i = 0; i < rttCount; i++) { v[i] = rtt[i]; sum += rtt[i]; }
  std::sort(v, v + rttCount);
  avg = uint32_t(sum / rttCount);
  median = v[rttCount / 2];
  p90 = v[std::min<int>(rttCount - 1, (rttCount * 9) / 10)];
  return true;
}
