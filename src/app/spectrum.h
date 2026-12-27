// spectrum.h — analisador de espectro com o SX1262 (separador Espectro de cada app).
//
// O rádio mede o RSSI instantâneo numa frequência de cada vez: percorre-se a
// faixa, uma linha da cascata por varrimento. Portátil: a medição entra por
// uma função, por isso testa-se no PC com sinais inventados.
#pragma once
#include <stdint.h>

namespace spec {

constexpr int MAX_BINS = 96;
constexpr int ROWS = 112;   // linhas da cascata
constexpr int HIST = 256;   // modo fixo: últimas medições

struct Span {
  float startMHz = 863.0f;
  float stepMHz = 0.1f;
  int bins = 71;
  float bwKHz = 125;        // filtro do rádio durante a medição
  float endMHz() const { return startMHz + stepMHz * (bins - 1); }
};

// Faixas para a região: [0] a banda toda, [1] o pormenor à volta das redes.
// Na UE (863–870 MHz) as faixas são fixas; fora dela centram-se nas redes.
int spansFor(float mtMHz, float mcMHz, Span* out, int cap);
bool isEu(float mhz);
// Sub-bandas da UE com regras próprias (para sombrear o gráfico).
struct SubBand {
  float lo, hi;
  const char* label;
};
int euSubBands(const SubBand** out);

typedef float (*Measure)(float mhz);

class Spectrum {
 public:
  void configure(const Span& s);
  const Span& span() const { return span_; }
  float freqOf(int bin) const { return span_.startMHz + span_.stepMHz * bin; }
  int binOf(float mhz) const;   // -1 fora da faixa

  // Mede até `budget` frequências; true quando acabou um varrimento.
  bool step(Measure m, int budget);
  void resetPeaks();

  float cur[MAX_BINS];     // último varrimento (dBm)
  float peak[MAX_BINS];    // máximo desde o último X
  float floor_[MAX_BINS];  // ruído de fundo: desce logo, sobe devagar
  int8_t rows[ROWS][MAX_BINS];
  int rowHead = 0;         // a próxima a escrever
  int rowsFilled = 0;
  uint32_t sweeps = 0;
  int pos = 0;             // próxima frequência a medir
  float noiseFloor() const;  // mediana dos fundos
  int strongest() const;     // bin com o valor mais alto no último varrimento
  // linha i da cascata, 0 = a mais recente
  const int8_t* row(int i) const { return rows[(rowHead - 1 - i + 2 * ROWS) % ROWS]; }

  // ── modo fixo: uma frequência só, medida sem parar ──
  bool fixed = false;
  float fixedMHz = 0;
  float fixedLast = -200;
  // Uma volta do ciclo: varre `budget` frequências, ou (fixo) mede uma e guarda
  // o máximo de cada 50 ms no histórico.
  void tick(Measure m, int budget, uint32_t nowMs);
  void fixedReset();
  void fixedAdd(float dbm);
  float hist[HIST];
  int histHead = 0, histN = 0;
  float fixedMax = -200, fixedFloor = 0;
  float histAt(int i) const { return hist[(histHead - 1 - i + 2 * HIST) % HIST]; }  // 0 = a última

 private:
  Span span_;
  bool primed_ = false;
  float winMax_ = -200;
  uint32_t winStart_ = 0;
};

// Toque do "contador Geiger": intervalo entre tiques para um sinal `above`
// dB acima do fundo (0 = calado).
uint32_t tickIntervalMs(float above);

// ── indicadores do canal da nossa rede ──
// Bins dentro do canal [mhz ± bw/2] (pelo menos o mais próximo); false fora da faixa.
bool channelBins(const Spectrum& s, float mhz, float bwKHz, int& b0, int& b1);
float channelFloor(const Spectrum& s, float mhz, float bwKHz);  // média dos fundos (dBm)
float channelLevel(const Spectrum& s, float mhz, float bwKHz);  // máximo do último varrimento
// O sinal mais forte fora do canal desde o último X (máximos; -1 se não há).
int strongestOutside(const Spectrum& s, float mhz, float bwKHz);
// SNR mínimo para o LoRa descodificar (SF7 −7,5 dB … SF12 −20 dB).
float snrLimitDb(int sf);
// Sinal mais fraco que ainda se descodifica: o ruído medido (com o filtro de
// medBwKHz) passado para a largura da rede, mais o SNR mínimo do SF.
float minSignalDbm(float floorDbm, float measBwKHz, float netBwKHz, int sf);
// Sub-banda da UE onde a frequência cai (nullptr = nenhuma das duas).
const SubBand* subBandOf(float mhz);

// Ocupação: em quantas das últimas medições o canal estava acima do fundo.
struct Occupancy {
  static constexpr int N = 128;
  uint8_t bits[N / 8] = {};
  int head = 0, n = 0;
  void reset() { *this = Occupancy(); }
  void add(bool busy);
  int pct() const;  // 0–100, -1 sem medições
};
constexpr float BUSY_DB = 6;  // acima do fundo = alguém a emitir

}  // namespace spec
