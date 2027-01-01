// airledger.h — tempo no ar emitido na última hora (duty cycle), comum às apps.
//
// Janela deslizante de uma hora em 60 baldes de um minuto (pelo millis). Um
// balde conta até começar o minuto em que faz uma hora.
//
// O que se emitiu antes de reiniciar (ou de mudar de app pelo Launcher) volta
// com restore(): uma fotografia por idade em minutos, `shiftMin` minutos mais
// velha do que quando se guardou. Sem saber quanto tempo passou (corte de
// energia, sem GPS), shift = 0: conta como se tivesse sido agora, por cautela;
// setShift() corrige quando a hora ficar de confiança. Por cautela também, o que
// vem de antes conta mais um minuto (os minutos do millis não batem com os da
// hora em que se guardou).
//
// Portátil e só com cabeçalho: corre no T-Deck, nos testes e no simulador do VoxDeck.
#pragma once
#include <stdint.h>
#include <string.h>

class AirLedger {
 public:
  static constexpr int N = 60;  // minutos

  void add(uint32_t nowMs, uint32_t ms) {
    const uint32_t m = minuteOf(nowMs);
    const int i = int(m % N);
    if (minute_[i] != m || !ms_[i]) {
      minute_[i] = m;
      ms_[i] = 0;
    }
    ms_[i] += ms;
  }

  uint32_t lastHourMs(uint32_t nowMs) const { return usedAt(minuteOf(nowMs)); }

  // Quanto falta até haver `needMs` livres dentro do limite (ms; 0 = já há;
  // UINT32_MAX = nunca, needMs passa do limite).
  uint32_t waitForMs(uint32_t nowMs, uint32_t limitMs, uint32_t needMs) const {
    if (needMs > limitMs) return UINT32_MAX;
    const uint32_t m = minuteOf(nowMs);
    if (usedAt(m) + needMs <= limitMs) return 0;
    for (uint32_t k = 1; k <= N + 2; k++)
      if (usedAt(m + k) + needMs <= limitMs) return (m + k - N) * 60000u - nowMs;
    return UINT32_MAX;
  }

  void clear() {
    memset(ms_, 0, sizeof(ms_));
    memset(minute_, 0, sizeof(minute_));
    memset(carry_, 0, sizeof(carry_));
    shift_ = 0;
  }

  // out[a] = ms emitidos há a minutos (a = 0: o minuto atual).
  void snapshot(uint32_t nowMs, uint32_t out[N]) const {
    memset(out, 0, sizeof(uint32_t) * N);
    const uint32_t m = minuteOf(nowMs);
    for (int i = 0; i < N; i++)
      if (ms_[i] && m - minute_[i] < uint32_t(N)) out[m - minute_[i]] += ms_[i];
    for (int k = 0; k < N; k++) {
      if (!carry_[k]) continue;
      const uint32_t a = carryAge(k, m);
      if (a < uint32_t(N)) out[a] += carry_[k];  // o que já passou da hora não volta a ser guardado
    }
  }

  // O que se guardou antes deste arranque (in = snapshot()), `shiftMin` minutos
  // mais velho. Chama-se logo no arranque (o millis ainda perto de 0).
  void restore(const uint32_t in[N], uint32_t shiftMin) {
    memcpy(carry_, in, sizeof(carry_));
    shift_ = shiftMin;
  }
  void setShift(uint32_t shiftMin) { shift_ = shiftMin; }
  uint32_t shift() const { return shift_; }

 private:
  // +N: o arranque é o minuto N (as idades do que vem de antes nunca ficam negativas)
  static uint32_t minuteOf(uint32_t ms) { return ms / 60000u + N; }
  uint32_t carryAge(int k, uint32_t m) const { return uint32_t(k) + shift_ + (m - N); }
  uint32_t usedAt(uint32_t m) const {
    uint32_t s = 0;
    for (int i = 0; i < N; i++)
      if (ms_[i] && m - minute_[i] < uint32_t(N)) s += ms_[i];
    for (int k = 0; k < N; k++)
      if (carry_[k] && carryAge(k, m) < uint32_t(N) + 1) s += carry_[k];
    return s;
  }

  uint32_t ms_[N] = {};
  uint32_t minute_[N] = {};
  uint32_t carry_[N] = {};  // de antes deste arranque, por idade quando se guardou
  uint32_t shift_ = 0;
};

// O estado do duty cycle, para mostrar no ecrã (todas as apps somadas).
struct AirInfo {
  uint32_t usedMs = 0;              // emitido na última hora
  uint32_t limitMs = UINT32_MAX;    // UINT32_MAX = sem limite
  float limitPct = 100;
  uint32_t waitMs = 0;              // até caber o maior pacote (0 = já cabe)
  uint32_t mins[AirLedger::N] = {}; // ms emitidos há a minutos

  void from(const AirLedger& l, uint32_t nowMs, float pct, uint32_t biggestMs) {
    usedMs = l.lastHourMs(nowMs);
    limitPct = pct;
    limitMs = pct >= 100 ? UINT32_MAX : uint32_t(pct * 36000.0f);
    waitMs = limitMs == UINT32_MAX ? 0 : l.waitForMs(nowMs, limitMs, biggestMs);
    l.snapshot(nowMs, mins);
  }
  bool unlimited() const { return limitMs == UINT32_MAX; }
  float pct() const { return usedMs / 36000.0f; }  // % da hora
  uint32_t freeMs() const { return unlimited() ? UINT32_MAX : usedMs < limitMs ? limitMs - usedMs : 0; }
  int oldest() const {  // o minuto mais antigo com emissões (o próximo a sair), -1 = nenhum
    for (int a = AirLedger::N - 1; a >= 0; a--)
      if (mins[a]) return a;
    return -1;
  }
};

// O que fica na NVS (comum às apps: a NVS é a mesma em todas as partições).
struct AirRecord {
  static constexpr uint32_t MAGIC = 0x41495231;  // "AIR1"
  uint32_t magic = MAGIC;
  uint32_t epoch = 0;                // hora (de confiança) em que se guardou; 0 = sem hora
  uint16_t ms[AirLedger::N] = {};    // ms emitidos há a minutos (≤ 60 000 por minuto)

  void fill(const AirLedger& l, uint32_t nowMs, uint32_t epochNow) {
    uint32_t snap[AirLedger::N];
    l.snapshot(nowMs, snap);
    magic = MAGIC;
    epoch = epochNow;
    for (int a = 0; a < AirLedger::N; a++) ms[a] = uint16_t(snap[a] > 65535 ? 65535 : snap[a]);
  }
  bool valid() const { return magic == MAGIC; }
  bool empty() const {
    for (uint16_t v : ms)
      if (v) return false;
    return true;
  }
  // Minutos que passaram entre guardar e este arranque. Sem as duas horas, ou com
  // a hora para trás, 0 (conta tudo como recente).
  static uint32_t shiftMin(uint32_t savedEpoch, uint32_t bootEpoch) {
    if (!savedEpoch || !bootEpoch || bootEpoch < savedEpoch) return 0;
    const uint32_t m = (bootEpoch - savedEpoch) / 60;
    return m > 100000 ? 100000 : m;
  }
  void restoreInto(AirLedger& l, uint32_t shift) const {
    uint32_t in[AirLedger::N];
    for (int a = 0; a < AirLedger::N; a++) in[a] = ms[a];
    l.restore(in, shift);
  }
};
