// persist.h — guardar e repor o estado entre reinícios (nós, mensagens…).
//
// Formato: cabeçalho (magia, versão, tamanho do registo, quantos, e o relógio
// na altura) e depois os registos em bruto. Um ficheiro de outra versão ou com
// outro tamanho de registo é ignorado: perde-se o histórico, nunca se lê lixo.
//
// Os instantes em millis() deixam de fazer sentido depois de reiniciar. Ao
// repor, desloca-se cada um para a nova base, juntando o tempo em que o
// T-Deck esteve desligado (quando a hora é conhecida): a idade "agora - t"
// continua certa. Portátil (testado no PC).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace persist {

struct Sink {
  virtual ~Sink() {}
  virtual bool write(const void* data, size_t len) = 0;
};
struct Source {
  virtual ~Source() {}
  virtual size_t read(void* data, size_t len) = 0;  // devolve o que leu
};

struct Header {
  uint32_t magic = 0;
  uint16_t version = 0;
  uint16_t recSize = 0;
  uint32_t count = 0;
  uint32_t savedMs = 0;     // millis() ao guardar
  uint32_t savedEpoch = 0;  // hora UTC ao guardar (0 = desconhecida)
};

constexpr uint32_t MAX_AGE_MS = 20UL * 24 * 3600 * 1000;  // mais velho do que isto conta como 20 dias

bool writeHeader(Sink& s, uint32_t magic, uint16_t version, uint16_t recSize, uint32_t count, uint32_t nowMs,
                 uint32_t epoch);
// false se a magia, a versão ou o tamanho não baterem certo.
bool readHeader(Source& s, uint32_t magic, uint16_t version, uint16_t recSize, Header& h);

// Deslocação dos instantes: t' = t + shift (0 continua 0 = "nunca").
struct Rebase {
  uint32_t shift = 0;
  uint32_t nowMs = 0;
  Rebase() {}
  Rebase(const Header& h, uint32_t nowMs, uint32_t epochNow);
  uint32_t operator()(uint32_t t) const;
};

// Reposto sem saber a hora (T-Deck desligado e ainda sem GPS): o tempo em que
// esteve desligado fica por somar. Quando a hora chegar, missingMs() diz quanto
// envelhecer o que veio do cartão (os instantes anteriores a loadMs).
struct Pending {
  uint32_t savedEpoch = 0, loadMs = 0;
  bool active() const { return savedEpoch != 0; }
  void set(const Header& h, uint32_t nowMs, uint32_t epochNow) {
    savedEpoch = (!epochNow && h.savedEpoch) ? h.savedEpoch : 0;
    loadMs = nowMs;
  }
  uint32_t missingMs(uint32_t epochNow, uint32_t nowMs) const;
};
// t veio do cartão (é anterior ao arranque) e ainda não foi actualizado?
inline bool loadedBefore(uint32_t t, uint32_t loadMs) { return t && int32_t(t - loadMs) < 0; }
inline uint32_t older(uint32_t t, uint32_t loadMs, uint32_t extra) {
  if (!loadedBefore(t, loadMs)) return t;
  const uint32_t r = t - extra;
  return r ? r : 1;
}

// Para testes e para quem tem o ficheiro todo em memória.
struct MemSink : Sink {
  uint8_t* buf;
  size_t cap, len = 0;
  MemSink(uint8_t* b, size_t c) : buf(b), cap(c) {}
  bool write(const void* data, size_t n) override;
};
struct MemSource : Source {
  const uint8_t* buf;
  size_t len, pos = 0;
  MemSource(const uint8_t* b, size_t l) : buf(b), len(l) {}
  size_t read(void* data, size_t n) override;
};

}  // namespace persist
