// automations.h — respostas automáticas a comandos (porte do core/automations.py).
//
// Alguém manda "ping" e o T-Deck responde sozinho com os saltos e o sinal.
// Um comando é a mensagem inteira, uma palavra ("Ping!", "sinal?"); uma frase
// nunca é. Vem desligado e, ligado, tem travões: intervalo mínimo por nó,
// limite por minuto, pausa com o airtime de TX ≥ 8 % na última hora, pedidos
// via MQTT ignorados e nunca responde a uma resposta (reply_id), para dois
// bots não ficarem a conversar para sempre.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "app/config.h"
#include "app/nodedb.h"

namespace autom {

constexpr size_t MAX_REPLY_BYTES = 200;
constexpr float AIRTIME_LIMIT_PCT = 8.0f;
constexpr int LOG_MAX = 20;

enum Builtin : uint8_t { PING, HELP, INFO, SIGNAL, NODES, DIST, POS, TIME };
const char* builtinLabel(int key, uint8_t lang);
const char* defaultTemplate(int key, uint8_t lang);

enum Outcome : uint8_t { SENT, COOLDOWN, LIMIT, AIRTIME, DENIED, MQTT };
const char* outcomeLabel(Outcome o, uint8_t lang);

// "palavra=resposta" ou "palavra: resposta" (o teclado do T-Deck não tem "=").
// Separa no primeiro "=" ou, sem ele, no primeiro ":"; tira os espaços à volta.
// Devolve false sem separador ou sem palavra.
bool splitCustomRule(const char* in, char* word, size_t wordCap, char* reply, size_t replyCap);

struct Request {
  uint32_t from = 0;
  const char* text = "";
  int channel = -1;       // -1 = DM
  uint32_t packetId = 0;
  uint32_t replyId = 0;
  bool viaMqtt = false;
  int hops = -1;
  float snr = 0;
  int16_t rssi = 0;
};

// O que as respostas precisam de saber do nó local e da rede.
struct View {
  const NodeDB* nodes = nullptr;
  const Config* cfg = nullptr;
  uint32_t nowMs = 0;
  uint32_t localEpoch = 0;  // hora local (já com fuso) em s; 0 = desconhecida
  bool hasMyPos = false;
  double lat = 0, lon = 0;
  bool hasAlt = false;
  int32_t alt = 0;
  int batteryPct = -1;      // 101 = USB
  float voltage = 0;
  uint32_t uptimeS = 0;
  float chUtil = -1, airTx = -1;
};

struct Decision {
  char command[25] = "";
  Outcome outcome = SENT;
  char reply[MAX_REPLY_BYTES + 4] = "";
  int channel = -1;
  uint32_t to = 0;
  uint32_t replyId = 0;
};

struct LogEntry {
  uint32_t epoch = 0, ms = 0;
  uint32_t from = 0;
  char command[25] = "";
  int8_t channel = -1;
  Outcome outcome = SENT;
  char reply[MAX_REPLY_BYTES + 4] = "";
};

// Reduz a mensagem à forma de comparação: minúsculas, sem acentos, sem
// "/" ou "!" à frente nem "?!." no fim. "" se não for uma palavra só.
bool normalize(const char* text, char* out, size_t cap);
// Preenche {variáveis}; as vazias somem com o " · " que ficaria sozinho.
typedef const char* (*Lookup)(const char* name, void* ctx, bool* known);
void render(const char* tpl, Lookup lookup, void* ctx, char* out, size_t cap);
void truncateUtf8(char* s, size_t maxBytes);

class Engine {
 public:
  // false = não é com o bot (desligado, não é comando, canal não ouvido).
  bool handle(const Request& req, const View& view, Decision& out);
  // Texto que o comando daria agora, para a pré-visualização nas definições.
  // key < 0: resposta personalizada (tpl é só a resposta).
  void preview(int key, const char* tpl, const View& view, char* out, size_t cap);
  size_t logCount() const { return logCount_; }
  const LogEntry& log(size_t i) const;  // 0 = mais recente
  uint32_t version() const { return version_; }

 private:
  int match(const char* word, const AutomationsCfg& cfg, int* customIdx) const;
  void replyText(int key, int customIdx, const Request& req, const View& view, char* out, size_t cap);
  uint32_t lastReplyFrom_[32] = {0};
  uint32_t lastReplyMs_[32] = {0};
  uint32_t recent_[30] = {0};  // ms das respostas no último minuto
  uint8_t recentCount_ = 0;
  LogEntry log_[LOG_MAX];
  size_t logHead_ = 0, logCount_ = 0;
  uint32_t version_ = 0;
};

}  // namespace autom
