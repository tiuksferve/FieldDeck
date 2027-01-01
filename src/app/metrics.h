// metrics.h — métricas da rede, das secções do MeshDeckWeb que fazem sentido
// num nó só: visão geral, nó local, canal e airtime, qualidade RF, tráfego,
// fiabilidade, latência, vizinhança e alcance. Tudo em RAM; o histórico longo
// fica no CSV do cartão SD.
#pragma once
#include "app/airledger.h"
#include <stddef.h>
#include <stdint.h>

constexpr int HOURS = 24;
constexpr int CHUTIL_SAMPLES = 144;   // 24 h a cada 10 min
constexpr int SNR_BINS = 16;          // -20 … +12 dB, 2 dB cada
constexpr int RSSI_BINS = 10;         // -130 … -30 dBm, 10 dB cada
constexpr int PORT_SLOTS = 12;
constexpr int RTT_SAMPLES = 32;
constexpr int MAX_LINKS = 48;

struct HourBucket {
  uint32_t hourId = 0xFFFFFFFF;  // ms / 3 600 000 a que este balde pertence
  uint16_t rx = 0, tx = 0, dup = 0;
  uint32_t rxAirMs = 0, txAirMs = 0;
  float snrSum = 0;
  uint16_t snrN = 0;
};

struct Link {
  uint32_t a = 0, b = 0;
  float snr = 0;
  uint32_t ms = 0;
};

class Metrics {
 public:
  // ── registo ──
  void onRx(uint32_t nowMs, uint32_t airMs, float snr, int16_t rssi, int hops, uint8_t hopLimit, bool viaMqtt,
            bool decoded, uint16_t port, uint8_t relayNode);
  void onDuplicate(uint32_t nowMs);
  void onTx(uint32_t nowMs, uint32_t airMs, bool rebroadcast);
  void onDmSent() { dmSent++; }
  void onDmResult(bool ok, uint32_t rttMs);
  void onChannelSent() { chSent++; }
  void onChannelConfirmed() { chConfirmed++; }
  void onLink(uint32_t a, uint32_t b, float snr, uint32_t nowMs);
  void tick(uint32_t nowMs);  // amostra o channel utilization a cada 10 min

  // ── airtime (como o firmware: janela de 1 min para ChU, 1 h para TX) ──
  float channelUtilization(uint32_t nowMs) const;  // %
  float airUtilTx(uint32_t nowMs) const;           // % da última hora
  uint32_t txAirLastHourMs(uint32_t nowMs) const { return txAir_.lastHourMs(nowMs); }

  // ── leitura ──
  uint32_t rxTotal = 0, rxDecoded = 0, rxUndecodable = 0, rxMqtt = 0, rxDirect = 0, rxRelayed = 0;
  uint32_t rxDup = 0, txTotal = 0, txRebroadcast = 0, hopExhausted = 0;
  uint32_t dmSent = 0, dmAcked = 0, dmFailed = 0, chSent = 0, chConfirmed = 0;
  uint32_t snrHist[SNR_BINS] = {0};
  uint32_t rssiHist[RSSI_BINS] = {0};
  uint32_t hopsHist[8] = {0};
  uint16_t portId[PORT_SLOTS] = {0};
  uint32_t portCount[PORT_SLOTS] = {0};
  uint32_t relayCount[256] = {0};  // pelo byte relay_node do cabeçalho
  float snrSum = 0;
  uint32_t snrN = 0;
  uint32_t hopsSum = 0, hopsN = 0;

  HourBucket hours[HOURS];
  float chutil[CHUTIL_SAMPLES] = {0};
  uint16_t chutilHead = 0, chutilCount = 0;
  uint32_t rtt[RTT_SAMPLES] = {0};
  uint8_t rttCount = 0, rttHead = 0;
  Link links[MAX_LINKS];
  uint8_t linkCount = 0;

  // RTT: média, mediana e P90 (ms); false sem amostras.
  bool latency(uint32_t& avg, uint32_t& median, uint32_t& p90) const;
  float avgSnr() const { return snrN ? snrSum / snrN : 0; }
  float avgHops() const { return hopsN ? float(hopsSum) / hopsN : 0; }
  const HourBucket* hour(uint32_t nowMs, int ago) const;  // ago = 0 é a hora actual

 private:
  HourBucket& bucket(uint32_t nowMs);
  // Janela de 1 min para a ChU: 6 baldes de 10 s.
  uint32_t minBucketId_[6] = {0};
  uint32_t minAir_[6] = {0};
  uint32_t lastSampleMs_ = 0;
  AirLedger txAir_;  // a mesma janela deslizante do rádio (hw/airguard)
};
