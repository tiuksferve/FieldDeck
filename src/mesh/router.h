// router.h — o nó Meshtastic: recebe, decifra, despacha, responde e envia.
//
// Portátil: o rádio entra por RadioIface e a hora por platform.h, por isso os
// testes no Linux põem dois Mesh a falar um com o outro.
//
// O que faz (como o firmware 2.x, papel CLIENT/CLIENT_MUTE):
//  · deduplicação por (from, id); ACK de rotas às DMs com want_ack
//  · DMs com até 3 tentativas e estado ACK/NAK; mensagens de canal
//    confirmadas quando ouvimos alguém a retransmiti-las
//  · traceroute (origem, destino e, como CLIENT, intermediário)
//  · inundação gerida: espera ponderada pelo SNR e cancela se outro
//    retransmitir primeiro (só no papel CLIENT)
//  · NodeInfo/posição/telemetria periódicas e respostas a want_response
//  · limite de duty cycle da região (EU_868: 10 % por hora)
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "app/automations.h"
#include "app/config.h"
#include "app/messages.h"
#include "app/metrics.h"
#include "app/nodedb.h"
#include "mesh/meshproto.h"
#include "mesh/pki.h"

class RadioIface {
 public:
  virtual ~RadioIface() {}
  virtual bool transmit(const uint8_t* buf, size_t len) = 0;  // bloqueia até sair
  virtual bool channelBusy() { return false; }                // a receber algo agora
  // O duty cycle que o rádio obriga a cumprir (também o de antes de reiniciar).
  virtual bool txAllowed(size_t len) { return true; }
};

// O que o nó sabe de si próprio (GPS, bateria), lido a pedido.
struct LocalInfo {
  bool hasPos = false;
  int32_t latI = 0, lonI = 0, alt = 0;
  bool hasAlt = false;
  uint8_t sats = 0;
  uint32_t pdop = 0;
  float speedKmh = 0, courseDeg = 0;
  int batteryPct = -1;  // 101 = USB
  float voltage = 0;
};
typedef void (*LocalInfoFn)(LocalInfo& out);

// Uma linha do "sniffer" (e do CSV no cartão).
struct PacketLog {
  uint32_t ms = 0, epoch = 0;
  uint32_t from = 0, to = 0, id = 0;
  uint16_t port = 0xFFFF;  // 0xFFFF = não decifrado
  int8_t channel = -1;
  float snr = 0;
  int16_t rssi = 0;
  int8_t hops = -1;
  uint8_t hopLimit = 0, hopStart = 0, relayNode = 0, len = 0;
  bool viaMqtt = false, duplicate = false, tx = false, wantAck = false;
  char summary[48] = "";
};
typedef void (*PacketLogFn)(const PacketLog& p);

struct TraceState {
  enum Phase : uint8_t { IDLE, WAITING, DONE, TIMEOUT } phase = IDLE;
  uint32_t target = 0, requestId = 0, startedMs = 0, doneMs = 0;
  mesh::RouteDiscovery rd;
  float snrBackLocal = 0;  // o SNR com que ouvimos a resposta
};

// Quem quer ver o tráfego: a ligação à app Meshtastic do telemóvel (phoneapi).
class MeshObserver {
 public:
  virtual ~MeshObserver() {}
  // Pacote decifrado para nós ou para todos (não duplicado).
  // pki = DM que chegou cifrada com a nossa chave (PKI).
  virtual void onPacket(const mesh::Header& h, const mesh::Data& d, int chIdx, float snr, int16_t rssi, bool pki) {}
  // Texto escrito no próprio T-Deck (ecrã, consola, automações).
  virtual void onLocalText(uint32_t id, uint32_t to, int chIdx, const mesh::Data& d) {}
  // Confirmação implícita (ouvimos o nosso pacote retransmitido) ou falha
  // depois das tentativas (error 5 = MAX_RETRANSMIT).
  virtual void onSendResult(uint32_t id, uint32_t to, uint8_t error, bool implicit) {}
};

class Mesh {
 public:
  Mesh(NodeDB& nodes, MessageStore& msgs, Metrics& metrics, autom::Engine& bot)
      : nodes_(nodes), msgs_(msgs), metrics_(metrics), bot_(bot) {}

  void begin(uint32_t localNum, RadioIface* radio, LocalInfoFn localInfo);
  // Par de chaves PKI (Curve25519). Sem chave as DMs não saem (como o firmware 2.7).
  bool setPrivateKey(const uint8_t priv[32]);
  bool hasKey() const { return haveKey_; }
  const uint8_t* publicKey() const { return pub_; }
  const uint8_t* privateKey() const { return priv_; }
  // As DMs saem cifradas de ponta a ponta? (há chave e não estamos em modo radioamador)
  bool pkiActive() const;
  // Razão (Routing.Error) do último envio recusado: 7 TOO_LARGE, 39 sem chave pública…
  uint8_t lastSendError() const { return lastSendError_; }
  void applyConfig();  // depois de mudar canais, nome ou rádio
  uint32_t localNum() const { return local_; }

  // Do rádio (fora de interrupções).
  void onReceive(const uint8_t* buf, size_t len, float snr, int16_t rssi);
  void loop();

  void setObserver(MeshObserver* o) { observer_ = o; }
  // Pacote pedido pela app: o id e o hop_limit são dela (0 = escolhe o nó).
  bool sendFromApp(uint32_t to, int chIdx, mesh::Data& d, bool wantAck, uint32_t id, uint8_t hopLimit);

  // ── acções do utilizador ──
  Message* sendText(const ConvKey& conv, const char* text, uint32_t replyId = 0);
  // Quanto texto cabe numa mensagem para este destino (bytes).
  size_t maxTextLen(uint32_t to, bool reply) const;
  bool startTraceroute(uint32_t dest);
  void sendNodeInfo(uint32_t dest = mesh::BROADCAST, bool wantResponse = false);
  bool sendPosition(uint32_t dest = mesh::BROADCAST, bool wantResponse = false);
  void sendTelemetry();
  // Os nós ouvidos diretamente: sempre para a app; pelo rádio só se estiver
  // ligado e o canal o permitir (neighborLoraOk). false = ainda não há vizinhos.
  bool sendNeighborInfo();
  // Como no firmware: no canal público com a frequência de origem não sai.
  bool neighborLoraOk() const;
  void requestPosition(uint32_t dest) { sendPosition(dest, true); }
  void requestNodeInfo(uint32_t dest) { sendNodeInfo(dest, true); }

  // ── estado para a interface ──
  const TraceState& trace() const { return trace_; }
  size_t logCount() const { return logCount_; }
  const PacketLog& log(size_t i) const;  // 0 = mais recente
  uint32_t logVersion() const { return logVersion_; }
  size_t queueLength() const;
  bool dutyCycleBlocked() const { return dutyBlocked_; }
  const mesh::Preset& preset() const { return *preset_; }
  const mesh::Region& region() const { return *region_; }
  float frequency() const { return freq_; }
  int channelCount() const;
  const char* channelName(int idx) const { return chName_[idx]; }
  void setPacketLogger(PacketLogFn fn) { logger_ = fn; }
  uint32_t uptimeS() const;

  // Para os testes: corre o tempo até ao próximo envio.
  void forceQueueNow();

 private:
  struct Outgoing {
    bool used = false;
    uint8_t buf[mesh::MAX_PACKET];
    uint8_t len = 0;
    uint32_t notBeforeMs = 0;
    uint32_t from = 0, id = 0;
    bool rebroadcast = false;
    bool own = false;  // nosso, conta para o duty cycle e para o retry
  };
  struct PendingAck {
    bool used = false;
    uint32_t id = 0, to = 0;
    uint32_t firstSentMs = 0, nextRetryMs = 0;
    uint8_t attempts = 0;
    bool heardRelay = false;
    uint8_t frame[mesh::MAX_PACKET];
    uint8_t len = 0;
  };
  struct Seen {
    uint32_t from = 0, id = 0, ms = 0;
  };

  // receber
  bool isDuplicate(uint32_t from, uint32_t id, uint32_t now);
  int findChannelByHash(uint8_t hash, int start) const;
  void dispatch(const mesh::Header& h, const mesh::Data& d, int chIdx, float snr, int16_t rssi, PacketLog& pl);
  void handleText(const mesh::Header& h, const mesh::Data& d, int chIdx, float snr, int16_t rssi);
  void handleRouting(const mesh::Header& h, const mesh::Data& d);
  void handleTraceroute(const mesh::Header& h, const mesh::Data& d, int chIdx, float snr);
  void handleOwnEcho(const mesh::Header& h);
  void maybeRebroadcast(const mesh::Header& h, const uint8_t* buf, size_t len, float snr, int chIdx,
                        const mesh::Data* d);
  // enviar
  uint32_t newId();
  bool sendData(uint32_t to, int chIdx, mesh::Data& d, bool wantAck, uint32_t* outId = nullptr,
                uint32_t delayMs = 0, uint8_t hopLimit = 0, uint32_t fixedId = 0);
  Message* recordText(uint32_t id, uint32_t to, int chIdx, const mesh::Data& d, uint32_t replyId);
  bool enqueue(const uint8_t* buf, size_t len, uint32_t from, uint32_t id, uint32_t delayMs, bool rebroadcast,
               bool own);
  void cancelQueued(uint32_t from, uint32_t id);
  void sendAck(const mesh::Header& h, int chIdx, uint8_t error = 0);
  uint32_t txDelayMs(float snr) const;
  uint32_t ackTimeoutMs() const;
  void updateLocalNode();
  void addLog(const PacketLog& p);
  int decrypt(const mesh::Header& h, const uint8_t* buf, size_t len, mesh::Data& d) const;
  bool decryptPki(const mesh::Header& h, const uint8_t* buf, size_t len, mesh::Data& d);
  bool usePki(uint32_t to, uint16_t port) const;
  bool peerKey(uint32_t num, uint8_t key[32]);
  void sendNak(const mesh::Header& h, uint8_t error);
  void periodic(uint32_t now);
  bool canTransmit(size_t len, uint32_t now);

  NodeDB& nodes_;
  MessageStore& msgs_;
  Metrics& metrics_;
  autom::Engine& bot_;
  RadioIface* radio_ = nullptr;
  MeshObserver* observer_ = nullptr;
  LocalInfoFn localInfo_ = nullptr;
  PacketLogFn logger_ = nullptr;
  uint32_t local_ = 0;
  uint8_t priv_[32] = {0}, pub_[32] = {0};
  bool haveKey_ = false;
  uint8_t lastSendError_ = 0;
  struct SharedKey {
    uint32_t num = 0;
    uint8_t pub[32];
    uint8_t key[32];
  };
  SharedKey shared_[6];
  uint8_t sharedNext_ = 0;

  mesh::ChannelKey key_[MAX_CHANNELS];
  uint8_t hash_[MAX_CHANNELS] = {0};
  bool chOn_[MAX_CHANNELS] = {false};
  char chName_[MAX_CHANNELS][16];
  const mesh::Region* region_ = nullptr;
  const mesh::Preset* preset_ = nullptr;
  float freq_ = 0;

  Outgoing queue_[12];
  PendingAck pending_[8];
  Seen seen_[128];
  uint8_t seenHead_ = 0;
  PacketLog log_[64];
  size_t logHead_ = 0, logCount_ = 0;
  uint32_t logVersion_ = 0;
  TraceState trace_;
  bool dutyBlocked_ = false;
  uint32_t bootMs_ = 0;
  uint32_t nextNodeInfoMs_ = 0, nextPositionMs_ = 0, nextTelemetryMs_ = 0, nextNeighborMs_ = 0;
  uint32_t lastNodeInfoReplyMs_ = 0, lastUnknownProbeMs_ = 0;
  uint32_t lastTraceMs_ = 0;
};
