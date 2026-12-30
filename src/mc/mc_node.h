// mc_node.h — o nó MeshCore do FieldDeck.
//
// Assenta na camada de chat oficial (BaseChatMesh, em lib/MeshCore): contactos
// com chave pública, mensagens diretas cifradas ponta a ponta com ACK, canais
// de grupo, caminhos aprendidos e login em repetidores e room servers. Aqui
// junta-se o que a interface precisa: histórico de mensagens, novas tentativas,
// sessões, registo de pacotes (sniffer) e métricas.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include <helpers/BaseChatMesh.h>
#include <helpers/SimpleMeshTables.h>

#include "app/persist.h"
#include "mc/mc_config.h"

namespace mc {

// Histórico (PSRAM, ~250 B cada). Cheio, sai primeiro a mensagem de canal
// mais antiga: as diretas e as rooms não são empurradas por um canal movimentado.
constexpr int MAX_MSGS = 800;
constexpr int LOG_SIZE = 128;
constexpr int HOURS = 24;
constexpr int MAX_DISCOVERED = 16;
constexpr int MAX_SESSIONS = 8;
constexpr int DM_ATTEMPTS = 3;

enum ConvKind : uint8_t { CONV_CHANNEL, CONV_DM, CONV_ROOM };

// Conversa: um canal (key = índice) ou um contacto (key = 4 primeiros bytes
// da chave pública, que é como os nós MeshCore se reconhecem).
struct ConvKey {
  uint8_t kind = CONV_CHANNEL;
  uint32_t key = 0;
  bool operator==(const ConvKey& o) const { return kind == o.kind && key == o.key; }
};

enum MsgStatus : uint8_t {
  ST_RECEIVED,
  ST_SENT,       // enviada, à espera
  ST_REPEATED,   // ouvimos um repetidor a retransmiti-la
  ST_DELIVERED,  // ACK do destinatário
  ST_FAILED,
};

struct Message {
  uint32_t id = 0;
  ConvKey conv;
  bool mine = false;
  bool unread = false;
  bool cli = false;            // resposta de linha de comandos de um repetidor
  uint32_t author = 0;         // prefixo de quem escreveu (0 = desconhecido)
  char authorName[32] = "";    // canais: o nome antes de ":"
  char text[MAX_TEXT_LEN + 1] = "";
  uint32_t epoch = 0;          // hora de quem enviou
  uint32_t ms = 0;             // millis() quando chegou ou saiu
  float snr = 0;
  int8_t hops = -1;            // -1 = desconhecido (rota direta)
  uint8_t status = ST_RECEIVED;
  uint8_t attempt = 0;
  bool flood = false;          // saiu em inundação (sem caminho conhecido)
  bool app = false;            // enviada pela app do telemóvel (é ela que repete)
  uint8_t repeats = 0;         // ecos ouvidos
  uint32_t expectedAck[DM_ATTEMPTS] = {0};
  uint32_t timeoutAt = 0;
  uint32_t ackMs = 0;          // latência até ao ACK
  uint8_t pktHash[4] = {0};    // para reconhecer o eco do nosso pacote
};

// O que ouvimos de cada contacto, além do que o MeshCore guarda.
struct ContactExtra {
  uint32_t key = 0;
  uint32_t heardMs = 0;
  float snr = 0;
  int16_t rssi = 0;
  int8_t hops = -1;           // saltos do último anúncio
  uint32_t advertMs = 0;
  uint8_t advertPath[8] = {0};
  uint8_t advertPathLen = 0;  // como o path_len do MeshCore: bits 6–7 = tamanho do hash − 1, 0–5 = saltos guardados
  uint8_t advertHashSize() const { return uint8_t((advertPathLen >> 6) + 1); }
  uint8_t advertHopsKept() const { return advertPathLen & 63; }
  // Primeiro byte do hash do último salto guardado (o repetidor que nos entregou o anúncio).
  uint8_t advertLastHop() const { return advertPath[(advertHopsKept() - 1) * advertHashSize()]; }
};

enum SessionState : uint8_t { SS_NONE, SS_LOGGING_IN, SS_OK, SS_FAILED, SS_TIMEOUT };

// Estatísticas de um repetidor (resposta a REQ_TYPE_GET_STATUS, como no
// examples/simple_repeater do MeshCore).
struct RepeaterStats {
  uint16_t batt_milli_volts;
  uint16_t curr_tx_queue_len;
  int16_t noise_floor;
  int16_t last_rssi;
  uint32_t n_packets_recv;
  uint32_t n_packets_sent;
  uint32_t total_air_time_secs;
  uint32_t total_up_time_secs;
  uint32_t n_sent_flood, n_sent_direct;
  uint32_t n_recv_flood, n_recv_direct;
  uint16_t err_events;
  int16_t last_snr;  // × 4
  uint16_t n_direct_dups, n_flood_dups;
  uint32_t total_rx_air_time_secs;
  uint32_t n_recv_errors;
};

struct Session {
  uint32_t key = 0;
  uint8_t state = SS_NONE;
  uint8_t perms = 0;         // bit 0: administrador
  uint32_t sinceMs = 0;
  uint32_t timeoutAt = 0;
  bool statusPending = false;
  uint32_t statusTimeoutAt = 0;
  bool hasStatus = false;
  uint32_t statusMs = 0;
  RepeaterStats st = {};
};

struct PacketLog {
  uint32_t ms = 0, epoch = 0;
  bool tx = false;
  bool dup = false;
  uint8_t type = 0, route = 0;
  uint8_t hops = 0;
  uint8_t len = 0;
  uint8_t src = 0, dst = 0;  // hashes de 1 byte (quando o tipo os tem)
  float snr = 0;
  int16_t rssi = 0;
  uint8_t path[8] = {0};  // um byte por salto (prefixo do hash)
  uint8_t pathN = 0;
  char summary[56] = "";
};

struct HourBucket {
  uint32_t hour = 0;
  uint16_t rx = 0, tx = 0;
};

struct Metrics {
  uint32_t rxTotal = 0, rxDup = 0, txTotal = 0;
  uint32_t rxByType[16] = {0};
  uint32_t txByType[16] = {0};
  uint32_t rxFlood = 0, rxDirect = 0;
  uint16_t snrHist[16] = {0};   // -20 … +12 dB, 2 dB por coluna
  uint16_t rssiHist[10] = {0};  // -130 … -30 dBm
  uint16_t hopsHist[8] = {0};
  double snrSum = 0;
  uint32_t snrN = 0;
  uint32_t dmSent = 0, dmAcked = 0, dmFailed = 0;
  uint32_t chSent = 0, chHeard = 0;
  uint32_t advertsHeard = 0, pathUpdates = 0;
  uint32_t lat[32] = {0};
  uint8_t latN = 0, latHead = 0;
  HourBucket hours[HOURS];
  uint16_t relayCount[256] = {0};  // último salto (hash de 1 byte) dos pacotes ouvidos
  float avgSnr() const { return snrN ? float(snrSum / snrN) : 0; }
  bool latency(uint32_t& avg, uint32_t& med, uint32_t& p90) const;
};

// Canal de grupo ouvido no ar. Cada pacote só traz 1 byte de hash do canal;
// o nome descobre-se testando chaves (#hashtag = SHA-256 do nome) contra o MAC
// do último pacote guardado, sem falsos positivos.
constexpr int MAX_HEARD_CHANNELS = 16;
struct HeardChannel {
  uint8_t hash = 0;
  uint16_t packets = 0;
  uint32_t lastMs = 0;
  float snr = 0;
  int8_t slot = -1;          // canal configurado que o decifra (-1 = nenhum)
  bool known = false;        // nome descoberto (configurado ou não)
  char name[32] = "";
  char text[72] = "";        // exemplo decifrado ("autor: texto")
  uint8_t sampleLen = 0;     // MAC + dados cifrados do último pacote
  uint8_t sample[MAX_PACKET_PAYLOAD] = {0};
};

// Quem quer saber do que chega (a ligação Companion à app do telemóvel).
class NodeListener {
 public:
  virtual ~NodeListener() {}
  virtual void onContactMessage(const ContactInfo& c, const mesh::Packet* pkt, uint32_t ts, uint8_t txtType,
                                const uint8_t* extra, int extraLen, const char* text) {}
  virtual void onChannelMessage(int idx, const mesh::Packet* pkt, uint32_t ts, const char* text) {}
  virtual void onAckReceived(const uint8_t* ack) {}
  virtual void onAdvert(const ContactInfo& c, bool isNew) {}
  virtual void onPathUpdated(const ContactInfo& c) {}
  virtual void onResponse(const ContactInfo& c, const uint8_t* data, uint8_t len) {}
  virtual void onRawRx(float snr, float rssi, const uint8_t* raw, int len) {}
  virtual void onTrace(const mesh::Packet* pkt, uint32_t tag, uint32_t auth, uint8_t flags, const uint8_t* snrs,
                       const uint8_t* hashes, uint8_t pathLen) {}
  // true = a resposta era para a app (não devolver o caminho)
  virtual bool onPathResponse(const ContactInfo& c, const uint8_t* inPath, uint8_t inLen, const uint8_t* outPath,
                              uint8_t outLen, uint8_t extraType, const uint8_t* extra, uint8_t extraLen) { return false; }
};

class Companion;

class Node : public BaseChatMesh {
  friend class Companion;

 public:
  Node(mesh::Radio& radio, mesh::MillisecondClock& ms, mesh::RNG& rng, mesh::RTCClock& rtc, mesh::PacketManager& mgr,
       SimpleMeshTables& tables);

  // Arranque: identidade (nova se buf for vazio), canais e anúncio.
  void begin(const uint8_t* identity, size_t idLen);
  size_t exportIdentity(uint8_t* out, size_t cap);
  void applyConfig();   // nome, canais
  void loop();          // chamar sempre: rádio, tentativas, sessões
  // Duty cycle do rádio esgotado: o envio espera em vez de forçar ao fim de 4 s
  // de "canal ocupado" (o rádio recusava e o pacote perdia-se).
  bool (*txHold)() = nullptr;

  const char* name() const { return name_; }
  void setName(const char* n);   // sobrepõe-se ao nome das definições (simulador)
  uint32_t selfKey() const;
  static uint32_t keyOf(const uint8_t* pub);
  static void keyHex(uint32_t key, char* out);   // "a1b2c3d4"

  // Contactos
  int contactCount() const { return getNumContacts(); }
  bool contactAt(int i, ContactInfo& out);       // 0 … contactCount()-1
  ContactInfo* contactByKey(uint32_t key);
  const ContactExtra* extra(uint32_t key) const;
  bool removeContactByKey(uint32_t key);
  bool setFavorite(uint32_t key, bool fav);
  void resetPath(uint32_t key);
  const char* contactName(uint32_t key);          // nome ou hex
  const char* nameForHash(uint8_t hash);          // repetidor com este 1.º byte, ou nullptr
  int discoveredCount() const { return nDiscovered_; }
  const ContactInfo& discoveredAt(int i) const { return discovered_[i]; }
  bool addDiscovered(int i);
  uint32_t contactsVersion() const { return contactsVersion_; }
  bool contactsDirty() const { return contactsDirty_; }
  void clearContactsDirty() { contactsDirty_ = false; }
  // Guardar/repor no cartão (lista de ContactInfo sem o segredo partilhado).
  size_t exportContacts(uint8_t* out, size_t cap);
  int importContacts(const uint8_t* in, size_t len);

  // Cartão SD: mensagens e o que ouvimos de cada contacto (os contactos em si
  // vão em exportContacts). load devolve quantos, -1 = ficheiro inválido.
  bool saveMessages(persist::Sink& s, uint32_t nowMs, uint32_t epoch) const;
  int loadMessages(persist::Source& s, uint32_t nowMs, uint32_t epoch, persist::Pending* pending = nullptr);
  bool saveExtras(persist::Sink& s, uint32_t nowMs, uint32_t epoch) const;
  int loadExtras(persist::Source& s, uint32_t nowMs, uint32_t epoch, persist::Pending* pending = nullptr);
  void ageLoadedMessages(uint32_t loadMs, uint32_t extraMs);
  void ageLoadedExtras(uint32_t loadMs, uint32_t extraMs);
  uint32_t extrasVersion() const { return logVersion_; }  // muda a cada pacote

  // Mensagens
  bool sendDm(uint32_t key, const char* text);
  bool sendChannel(int idx, const char* text, uint32_t epoch = 0);
  // DM pedida pela app: as novas tentativas são dela (attempt), aqui só se regista.
  int sendDmFromApp(ContactInfo& c, uint32_t epoch, uint8_t attempt, const char* text, uint32_t& expectedAck,
                    uint32_t& estTimeout);
  void setListener(NodeListener* l) { listener_ = l; }
  void markContactsChanged() { contactsVersion_++; contactsDirty_ = true; }
  bool sendCli(uint32_t key, const char* command);   // repetidor (administrador)
  size_t messageCount() const { return nMsgs_; }
  const Message& messageAt(size_t i) const;           // 0 = mais antiga
  uint32_t messagesVersion() const { return msgsVersion_; }
  size_t unread(const ConvKey& k) const;
  size_t unreadTotal() const;
  void markRead(const ConvKey& k);
  // Apaga as mensagens de uma conversa (direta e room saem da lista; o canal fica,
  // vazio). Devolve quantas apagou.
  size_t deleteConversation(const ConvKey& k);
  size_t conversations(ConvKey* out, size_t cap);     // canais activos e depois as mais recentes
  const Message* lastOf(const ConvKey& k) const;
  const char* channelName(int idx) const;

  // Repetidores e rooms
  bool login(uint32_t key, const char* password);
  int login(ContactInfo& c, const char* password, uint32_t& estTimeout);
  // Trace por um caminho de repetidores (hashes de 1 byte): cada um junta o SNR
  // com que o recebeu; a resposta chega por onTrace do listener. 0 = erro.
  uint32_t sendTrace(const uint8_t* path, uint8_t n, uint32_t tag);
  bool requestStatus(uint32_t key);
  const Session* session(uint32_t key) const;
  void logout(uint32_t key);

  // Anúncio (advert): flood = toda a rede; senão só os vizinhos diretos.
  bool advertise(bool flood);
  uint32_t lastAdvertMs() const { return lastAdvertMs_; }
  void setLocation(bool has, double lat, double lon);
  bool hasLocation() const { return hasLoc_; }
  double latitude() const { return lat_; }
  double longitude() const { return lon_; }

  // Região das inundações. A app pode impor uma (só nesta ligação) ou pedir
  // envio sem região; senão vale a de config().scopeKey.
  void setSendScope(const uint8_t* key);  // nullptr = volta à região das definições
  void setSendUnscoped() { sendUnscoped_ = true; }
  static uint16_t transportCode(const uint8_t key[16], const mesh::Packet* pkt);

  // Sniffer e métricas
  size_t logCount() const { return nLog_; }
  const PacketLog& logAt(size_t i) const;   // 0 = mais recente
  uint32_t logVersion() const { return logVersion_; }
  const Metrics& metrics() const { return metrics_; }
  const HourBucket* hour(uint32_t nowMs, int ago) const;
  uint32_t airTxMs() const { return getTotalAirTime(); }
  uint32_t airRxMs() const { return getReceiveAirTime(); }
  uint32_t queueLength() const { return uint32_t(_mgr->getOutboundTotal()); }
  uint32_t floodDups() const { return tables_.getNumFloodDups(); }
  uint32_t directDups() const { return tables_.getNumDirectDups(); }
  static const char* typeName(uint8_t payloadType);

  // Canais ouvidos (separador Canais)
  int heardChannelCount() const { return nHeardCh_; }
  const HeardChannel& heardChannel(int i) const { return heardCh_[i]; }   // sem ordem
  uint32_t heardChannelsVersion() const { return heardChVersion_; }
  // Testa um nome (#hashtag ou "Public") contra os canais ouvidos ainda sem
  // nome. Devolve quantos passaram a ter este nome.
  int tryChannelName(const char* name);
  // Nomes extra a testar (um por linha, como no cartão); fica com uma cópia.
  void setCandidateNames(const char* text, size_t len);
  // Chave de um nome: #hashtag → SHA-256 do nome; "Public" → chave pública.
  static bool keyForName(const char* name, uint8_t secret[16]);

 protected:
  // BaseChatMesh
  bool isAutoAddEnabled() const override;
  bool shouldAutoAddContactType(uint8_t type) const override;
  bool shouldOverwriteWhenFull() const override { return true; }
  void onDiscoveredContact(ContactInfo& contact, bool is_new, uint8_t path_len, const uint8_t* path) override;
  ContactInfo* processAck(const uint8_t* data) override;
  void onContactPathUpdated(const ContactInfo& contact) override;
  void onMessageRecv(const ContactInfo& contact, mesh::Packet* pkt, uint32_t sender_timestamp, const char* text) override;
  void onCommandDataRecv(const ContactInfo& contact, mesh::Packet* pkt, uint32_t sender_timestamp, const char* text) override;
  void onCLICommandRecv(const ContactInfo& contact, mesh::Packet* pkt, uint32_t sender_timestamp, const char* text,
                        char* reply) override {}
  void onSignedMessageRecv(const ContactInfo& contact, mesh::Packet* pkt, uint32_t sender_timestamp,
                           const uint8_t* sender_prefix, const char* text) override;
  // Duty cycle: o MeshCore deixa emitir até 50 % por hora (fator 1,0); nas
  // bandas europeias aplica-se o limite ETSI (869,4–869,65 MHz: 10 %).
  float getAirtimeBudgetFactor() const override;
  uint32_t getCADFailMaxDuration() const override { return txHold && txHold() ? 0x7FFFFFFF : 4000; }
  uint32_t calcFloodTimeoutMillisFor(uint32_t pkt_airtime_millis) const override;
  uint32_t calcDirectTimeoutMillisFor(uint32_t pkt_airtime_millis, uint8_t path_len) const override;
  void onSendTimeout() override {}
  bool onContactPathRecv(ContactInfo& from, uint8_t* in_path, uint8_t in_path_len, uint8_t* out_path,
                         uint8_t out_path_len, uint8_t extra_type, uint8_t* extra, uint8_t extra_len) override;
  void onTraceRecv(mesh::Packet* packet, uint32_t tag, uint32_t auth_code, uint8_t flags, const uint8_t* path_snrs,
                   const uint8_t* path_hashes, uint8_t path_len) override;
  // Decifrou-se uma direta/pedido de um contacto: o sniffer deixa de dizer "sem a chave".
  void onPeerDataRecv(mesh::Packet* packet, uint8_t type, int sender_idx, const uint8_t* secret, uint8_t* data,
                      size_t len) override;
  bool onPeerPathRecv(mesh::Packet* packet, int sender_idx, const uint8_t* secret, uint8_t* path, uint8_t path_len,
                      uint8_t extra_type, uint8_t* extra, uint8_t extra_len) override;
  void onChannelMessageRecv(const mesh::GroupChannel& channel, mesh::Packet* pkt, uint32_t timestamp,
                            const char* text) override;
  uint8_t onContactRequest(const ContactInfo& contact, uint32_t sender_timestamp, const uint8_t* data, uint8_t len,
                           uint8_t* reply) override { return 0; }
  void onContactResponse(const ContactInfo& contact, const uint8_t* data, uint8_t len) override;
  void sendFloodScoped(const ContactInfo& recipient, mesh::Packet* pkt, uint32_t delay_millis) override;
  void sendFloodScoped(const mesh::GroupChannel& channel, mesh::Packet* pkt, uint32_t delay_millis) override;
  // Dispatcher
  int calcRxDelay(float score, uint32_t air_time) const override { return 0; }  // não somos repetidor
  void logRxRaw(float snr, float rssi, const uint8_t raw[], int len) override;
  void logRx(mesh::Packet* pkt, int len, float score) override;
  void logTx(mesh::Packet* pkt, int len) override;

 private:
  SimpleMeshTables& tables_;
  NodeListener* listener_ = nullptr;
  char name_[32] = "";
  char nameOverride_[32] = "";
  bool hasLoc_ = false;
  double lat_ = 0, lon_ = 0;
  uint8_t sendScope_[16] = {0};
  bool sendUnscoped_ = false;
  void floodScoped(mesh::Packet* pkt, uint32_t delay_millis);

  Message* msgs_ = nullptr;  // anel de MAX_MSGS
  size_t nMsgs_ = 0, headMsg_ = 0;
  uint32_t nextMsgId_ = 1;
  uint32_t msgsVersion_ = 0;
  Message& pushMessage();
  Message* findMessage(uint32_t id);
  bool isDuplicate(const ConvKey& k, uint32_t author, uint32_t epoch, const char* text) const;
  void resend(Message& m);

  ContactExtra extras_[MAX_CONTACTS + MAX_ANON_CONTACTS];
  int nExtras_ = 0;
  ContactExtra& extraFor(uint32_t key);
  uint32_t contactsVersion_ = 0;
  bool contactsDirty_ = false;
  ContactInfo discovered_[MAX_DISCOVERED];
  int nDiscovered_ = 0;

  Session sessions_[MAX_SESSIONS];
  Session& sessionFor(uint32_t key);
  uint32_t pendingLogin_ = 0, pendingStatus_ = 0;

  PacketLog log_[LOG_SIZE];
  size_t nLog_ = 0, headLog_ = 0;
  uint32_t logVersion_ = 0;
  PacketLog* curRx_ = nullptr;   // pacote a ser processado agora
  float lastSnr_ = 0;
  int16_t lastRssi_ = 0;
  PacketLog& pushLog();

  HeardChannel heardCh_[MAX_HEARD_CHANNELS];
  int nHeardCh_ = 0;
  uint32_t heardChVersion_ = 0;
  char* extraNames_ = nullptr;
  void noteGroupPacket(const mesh::Packet* pkt);
  bool identifyChannel(HeardChannel& h);
  static bool decodeSample(const HeardChannel& h, const uint8_t secret[16], char* text, size_t cap);
  Metrics metrics_;
  void countHour(bool tx);
  uint32_t lastAdvertMs_ = 0;
  uint32_t sendingMsgId_ = 0;    // a mensagem cujo pacote está a ser criado
};

}  // namespace mc
