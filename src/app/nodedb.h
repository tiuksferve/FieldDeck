// nodedb.h — os nós ouvidos (equivalente ao core/node_store.py do MeshDeckWeb).
#pragma once
#include "app/geo.h"
#include <stddef.h>
#include <stdint.h>

#include "app/persist.h"
#include "mesh/meshproto.h"

constexpr int MAX_NODES = 250;
constexpr int SIGNAL_SAMPLES = 8;
constexpr uint32_t SIGNAL_WINDOW_MS = 3600UL * 1000;

struct SignalSample {
  uint32_t ms = 0;
  float snr = 0;
  int16_t rssi = 0;
};

struct Node {
  uint32_t num = 0;
  bool hasUser = false;
  char longName[40] = "";
  char shortName[8] = "";
  uint8_t hwModel = 0, role = 0;
  bool hasPublicKey = false;

  uint32_t firstHeardMs = 0, lastHeardMs = 0;
  uint32_t lastHeardEpoch = 0;
  float snr = 0;
  int16_t rssi = 0;
  int8_t hops = -1;           // -1 = desconhecido
  bool viaMqtt = false;
  uint16_t lastPort = 0;
  uint32_t packets = 0;
  uint32_t lastPacketId = 0;

  bool hasPos = false;
  int32_t latI = 0, lonI = 0, alt = 0;
  uint32_t posMs = 0;
  uint8_t sats = 0;

  bool hasMetrics = false;
  mesh::DeviceMetrics metrics;
  uint32_t metricsMs = 0;
  bool hasEnv = false;
  mesh::EnvMetrics env;

  SignalSample signal[SIGNAL_SAMPLES];  // pacotes directos (0 saltos, RF)
  uint8_t signalHead = 0;

  // Chave pública Curve25519 (PKI). No fim da estrutura para os ficheiros
  // antigos (versão 1) se lerem como prefixo.
  uint8_t publicKey[32] = {0};
  bool keyMismatch = false;  // anunciou outra chave: fica a primeira (como o firmware)

  double lat() const { return latI * 1e-7; }
  double lon() const { return lonI * 1e-7; }
  // Nome para mostrar: curto, longo ou o fim do ID.
  const char* label() const;
};

struct SignalSummary {
  uint8_t count = 0;
  float snr = 0;
  float rssi = 0;
  bool hasRssi = false;
};

class NodeDB {
 public:
  void setLocal(uint32_t num) { local_ = num; }
  uint32_t localNum() const { return local_; }

  Node* get(uint32_t num);
  const Node* get(uint32_t num) const;
  // Devolve o nó, criando-o (e despejando o mais antigo se a tabela encher).
  Node* touch(uint32_t num, uint32_t nowMs);
  // Nós que nunca se despejam enquanto houver outros (favoritos, conversas
  // diretas): com eles iria a chave PKI e as DMs deixavam de sair.
  void setKeep(bool (*keep)(uint32_t num)) { keep_ = keep; }
  size_t count() const { return count_; }
  Node& at(size_t i) { return nodes_[i]; }
  const Node& at(size_t i) const { return nodes_[i]; }
  void clear();
  // Cartão SD: todos os nós (o local também). load devolve quantos, -1 = ficheiro inválido.
  bool save(persist::Sink& s, uint32_t nowMs, uint32_t epoch) const;
  int load(persist::Source& s, uint32_t nowMs, uint32_t epoch, persist::Pending* pending = nullptr);
  // Correcção adiada: envelhece em `extra` ms o que veio do cartão.
  void ageLoaded(uint32_t loadMs, uint32_t extraMs);

  // Pacote ouvido: sinal, saltos, contadores.
  void heard(Node& n, uint32_t nowMs, uint32_t epoch, float snr, int16_t rssi, int hops, bool viaMqtt,
             uint16_t port, uint32_t packetId);
  void setUser(Node& n, const mesh::User& u);
  // Esquece a chave guardada: a próxima NodeInfo do nó traz a nova.
  void resetKey(Node& n);
  void setPosition(Node& n, const mesh::Position& p, uint32_t nowMs);
  void setTelemetry(Node& n, const mesh::Telemetry& t, uint32_t nowMs);

  SignalSummary signalSummary(uint32_t num, uint32_t nowMs) const;
  // Contagens para o comando "nos" e para as métricas.
  size_t heardWithin(uint32_t nowMs, uint32_t windowMs, bool directOnly = false) const;

  // Ordem de mostrar: favoritos, depois ouvido há menos tempo.
  // ONLY_RF / ONLY_MQTT: só os ouvidos por rádio / via MQTT, por ouvido há menos tempo.
  enum Sort : uint8_t { BY_LAST_HEARD, BY_SNR, BY_DISTANCE, BY_NAME, ONLY_RF, ONLY_MQTT, SORT_COUNT };
  // search: só os que têm o texto no nome longo, no curto ou no ID (sem
  // distinguir maiúsculas); nullptr ou "" = todos.
  size_t sorted(uint16_t* out, size_t cap, Sort by, bool (*isFav)(uint32_t), double myLat, double myLon,
                bool hasMyPos, const char* search = nullptr) const;
  static bool matches(const Node& n, const char* search);

 private:
  Node nodes_[MAX_NODES];
  size_t count_ = 0;
  uint32_t local_ = 0;
  bool (*keep_)(uint32_t) = nullptr;
};

// Geodesia (graus, km), como no core/automations.py.
