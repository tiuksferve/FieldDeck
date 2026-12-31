// engine.h — o motor do FieldDeck Voz (portátil: corre no T-Deck e nos testes).
//
// Falar: talkStart() → talkFrame() a cada trama do codificador → talkStop().
// Dois modos de envio:
//  · gravada (por defeito): nada sai enquanto se fala. Ao largar, a fala vai em
//    pacotes cheios (até 255 bytes), com uma pausa entre eles para os outros
//    nós do canal emitirem, e a escutar o canal antes de cada um.
//  · em direto: um pacote a cada ~1 s de voz, enquanto se fala (só se o canal
//    der para tempo real; senão, vai gravada).
// Sempre dentro do duty cycle da última hora.
// Receber: onPacket() encaixa as tramas na mensagem do emissor; a reprodução
// (pull()) começa logo, com uma pequena reserva, se a fala vem em direto, ou
// quando chega toda, se vem gravada.
// Confirmações (Settings::confirm): no fim de cada fala ouvida, um pacote curto
// diz a quem falou "recebi" e, na gravada, que pacotes faltaram. Quem falou
// mostra quem a ouviu e reenvia uma vez, byte a byte, os pacotes pedidos.
// Emergência: uma fala curta gravada sai com a posição e repete-se a cada X
// minutos (com a posição de agora e um número de fala novo), sempre dentro do
// duty cycle, até ser cancelada. Para quem ouve são falas normais.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "voice/vproto.h"

namespace voice {

constexpr int MAX_MSGS = 24;
constexpr int MAX_SECONDS = 60;
constexpr size_t SLOT_BYTES = 24000;        // 60 s no modo 3200 (8 B a cada 20 ms)
constexpr size_t SLOT_MAP = 3000 / 8;       // um bit por trama (máx. 3000 tramas)
constexpr size_t POOL_BYTES = MAX_MSGS * (SLOT_BYTES + SLOT_MAP);
// Fala gravada: pausa entre pacotes (≥ o tempo do pacote) e espera máxima pelo canal livre.
constexpr uint32_t REC_GAP_MIN_MS = 250, REC_GAP_MAX_MS = 2500, REC_WAIT_MS = 4000;
// Confirmações: saem 0,3–3 s depois de a fala acabar; quem falou junta os pedidos
// durante 1,5 s e aceita-os até 15 s depois do último pacote.
constexpr uint32_t ACK_MIN_MS = 300, ACK_MAX_MS = 3000, RESEND_GATHER_MS = 1500, RESEND_HOLD_MS = 15000;
constexpr int MAX_HEARD = 6;
constexpr int SOS_MAX_S = 15;  // a fala de emergência: curta, para caber muitas vezes no duty

struct Heard {          // quem confirmou uma fala nossa
  uint32_t id = 0;
  char name[NAME_BYTES + 1] = "";
  int8_t snr = 0;
  uint8_t miss = 0;     // pacotes que lhe faltaram (antes do reenvio)
};

struct Message {
  uint32_t id = 0;  // local, cresce
  uint32_t sender = 0, stream = 0;
  char name[NAME_BYTES + 1] = "";
  char call[CALL_MAX + 1] = "";
  bool mine = false, enc = false, done = false, heard = false;
  uint8_t mode = MODE_1200;
  uint32_t epoch = 0;          // hora UTC do início (0 = sem hora)
  uint32_t startMs = 0, lastMs = 0;
  uint16_t frames = 0;         // tramas até à última recebida (inclui perdidas)
  uint16_t got = 0;            // tramas que chegaram
  uint16_t packets = 0;
  int16_t rssi = 0;
  float snr = 0;
  uint32_t airMs = 0;          // tempo no ar (as nossas)
  bool rec = false;            // gravada: enviada (ou a chegar) depois de acabar de falar
  bool hasPos = false;         // a posição do emissor (a nossa, nas que enviámos)
  Position pos;
  uint32_t posMs = 0;          // quando foi o fix (millis local: chegada − idade)
  uint8_t stride = 1;          // gravada intercalada: n.º de pacotes (o passo)
  uint8_t proto = VERSION;     // versão do protocolo de quem falou
  uint8_t sf = 0;              // o SF do canal quando a fala saiu ou chegou (o SNR só vale para esse)
  bool closed = false;         // a receber: acabou de chegar (pode esperar reenvios)
  uint32_t waitUntil = 0;      // até quando espera pelos reenvios
  Heard heardBy[MAX_HEARD];    // as nossas: quem a ouviu
  uint8_t nHeard = 0;
  uint8_t resent = 0;          // as nossas: pacotes reenviados
  bool fav = false;            // favorita: não sai da lista e fica no cartão
  int8_t favSlot = -1;         // o ficheiro fav-NN no cartão (-1 = nenhum)
  bool sos = false;            // a fala de emergência que se repete (também não sai da lista)
  uint8_t* data = nullptr;     // tramas no formato do codec2 (bytes() cada)
  uint8_t* have = nullptr;     // um bit por trama
  uint16_t cap = 0;            // tramas que cabem
  bool has(int i) const { return i >= 0 && i < cap && (have[i >> 3] >> (i & 7)) & 1; }
  uint32_t durationMs() const;
  float lossPct() const { return frames ? 100.0f * (frames - got) / frames : 0; }
};

// Favoritas: até MAX_FAVS (sobram sempre lugares para as falas novas).
constexpr int MAX_FAVS = MAX_MSGS - 4;

class Store {
 public:
  void begin(uint8_t* pool);  // POOL_BYTES
  Message* create(uint8_t mode, uint32_t keepId = 0);  // a mais antiga sai (menos keepId e as favoritas)
  int favCount() const;
  int count() const { return n_; }
  Message* at(int i);  // 0 = a mais recente
  const Message* at(int i) const;
  Message* byId(uint32_t id);
  Message* find(uint32_t sender, uint32_t stream);
  Message* findMine(uint32_t stream);
  void remove(uint32_t id);
  uint32_t version() const { return ver_; }
  void touch() { ver_++; }

 private:
  Message msg_[MAX_MSGS];
  int order_[MAX_MSGS] = {};  // order_[0] = índice da mais recente
  int n_ = 0;
  uint32_t nextId_ = 1, ver_ = 1;
  uint8_t* pool_ = nullptr;
};

struct Settings {
  Radio radio;
  uint8_t mode = MODE_1200;
  bool enc = true;
  Key key;
  char name[NAME_BYTES + 1] = "";
  char call[CALL_MAX + 1] = "";
  bool ham = false;        // radioamador: sem cifra e com o indicativo em cada pacote
  float dutyPct = 10;      // limite por hora (100 = sem limite)
  bool autoPlay = true;
  bool live = false;       // em direto (se o canal der); senão, gravada
  bool sharePos = false;   // a posição do GPS (gravada: em todos os pacotes; em direto: no 1.º e a cada 4)
  bool confirm = true;     // confirmar as falas ouvidas e reenviar o que os outros pedem
};

struct Hooks {
  bool (*send)(const uint8_t* buf, size_t len) = nullptr;  // bloqueia até sair
  bool (*channelBusy)() = nullptr;
  uint32_t (*nowMs)() = nullptr;
  uint32_t (*epoch)() = nullptr;
  void (*finished)(const Message& m) = nullptr;  // mensagem completa (gravar no cartão)
  bool (*position)(Position& out) = nullptr;     // a nossa posição (false = sem fix recente)
  // Tempo no ar de fora (no T-Deck, o do rádio: conta todas as apps e o que se
  // emitiu antes de reiniciar). Quem emite (send) é que o conta; sem ele, o motor
  // conta o seu.
  Airtime* air = nullptr;
};

enum TalkBlock : uint8_t { TB_OK, TB_NO_CALL, TB_NO_KEY, TB_DUTY, TB_BUSY_RX, TB_TALKING };
enum Pull : uint8_t { PULL_FRAME, PULL_GAP, PULL_WAIT, PULL_END };

struct Stats {
  uint32_t txPackets = 0, rxPackets = 0, rxOtherKey = 0, rxAuth = 0, rxBad = 0, rxClear = 0;
  uint32_t txAcks = 0, rxAcks = 0, txResent = 0, rxRecovered = 0;
};

class Engine {
 public:
  // streamBase: número de fala de onde se parte; tem de ser diferente em cada arranque (0 = pelo relógio, só p/ testes)
  void begin(const Hooks& h, Store* store, uint32_t selfId, uint32_t streamBase = 0);
  void configure(const Settings& s);
  const Settings& settings() const { return s_; }
  const Codec& codec() const { return *codec_; }
  uint32_t selfId() const { return self_; }

  // ── falar ──
  TalkBlock canTalk(uint32_t* waitMs = nullptr) const;
  bool talkStart();
  void talkFrame(const uint8_t* frame);  // codec().bytes() bytes
  void talkStop();
  bool talking() const { return talking_; }
  bool sending() const { return tx_ != 0; }  // a falar ou ainda a mandar o resto
  bool autoStopped() const { return autoStop_; }  // a última fala parou no limite
  const Message* txMessage() const;
  uint16_t txSentFrames() const { return sent_; }
  int txPlanned() const { return txPlan_; }  // pacotes da fala gravada a sair
  int txSent() const { return txPkt_; }
  bool liveTx() const;  // a fala sai enquanto se fala
  // Tempo no ar de uma fala com `frames` tramas, no modo atual (e quantos pacotes).
  uint32_t airForFrames(int frames, int* packets = nullptr) const;
  float talkSecondsLeft() const;  // quanto ainda se pode falar nesta hora
  // Daqui a quanto tempo (ms) há tempo no ar para `secs` segundos de voz (0 = já;
  // UINT32_MAX = nunca nesta frequência).
  uint32_t waitForVoiceMs(float secs) const;
  // out[a] = ms no ar emitidos há a minutos (a = 0: o minuto atual), por todas as apps.
  void airMinutes(uint32_t out[60]) const;

  // ── emergência ──
  // sosArm: a próxima fala (gravada, até SOS_MAX_S) é a de emergência. sosStart:
  // repetir uma fala nossa que já saiu (até SOS_MAX_S), começando já. Cada envio
  // leva a posição (mesmo com sharePos desligado) e conta no duty: se não houver
  // tempo no ar, espera.
  void sosArm(uint32_t everyMs);
  bool sosStart(uint32_t msgId, uint32_t everyMs);
  void sosStop();
  bool sosArmed() const { return sos_.state == SOS_ARMED; }
  bool sosActive() const { return sos_.state == SOS_ON; }
  uint32_t sosMsg() const { return sos_.msg; }
  uint16_t sosSent() const { return sos_.sent; }
  uint32_t sosEveryMs() const { return sos_.every; }
  uint32_t sosNextMs() const;      // daqui a quanto sai a próxima (0 = a sair ou à espera do canal)
  bool sosWaitDuty() const { return sos_.duty; }  // a próxima espera pelo tempo no ar

  // ── receber ──
  void onPacket(const uint8_t* buf, size_t len, float snr, int16_t rssi);
  const Message* rxActive() const;  // a chegar agora (a mais recente)
  // Chegou um pacote da Voz há menos de `ms` (também de outro grupo): o RX da barra de cima.
  bool rxRecent(uint32_t ms) const { return lastRx_ && now() - lastRx_ < ms; }

  void service();

  // ── ouvir ──
  bool play(uint32_t id);
  void stopPlay();
  uint32_t playingId() const { return playId_; }
  uint16_t playFrame() const { return playAt_; }
  Pull pull(uint8_t* frame);

  // ── estado ──
  uint32_t airLastHourMs() const;
  uint32_t airLimitMs() const;
  bool realtimeLink() const;
  int framesPerPacket(bool withName) const;
  float airPerSecond() const;  // ms no ar por segundo de voz, no modo atual
  const Stats& stats() const { return st_; }
  Store& store() { return *store_; }

 private:
  Hooks h_;
  Store* store_ = nullptr;
  Settings s_;
  const Codec* codec_ = nullptr;
  uint32_t self_ = 0, nextStream_ = 0;
  Airtime air_;
  Airtime& air() { return h_.air ? *h_.air : air_; }
  const Airtime& air() const { return h_.air ? *h_.air : air_; }
  Stats st_;
  // falar
  bool talking_ = false, autoStop_ = false;
  uint32_t tx_ = 0;            // mensagem a sair
  uint16_t sent_ = 0, maxFrames_ = 0, txPkt_ = 0;
  int txPlan_ = 0;
  bool txLive_ = false;        // esta fala sai em direto
  uint32_t busySince_ = 0, nextAt_ = 0, rnd_ = 1;
  uint32_t lastRx_ = 0;        // quando chegou o último pacote da Voz (0 = nenhum)
  // gravada: o que é preciso para refazer cada pacote byte a byte (reenvios)
  struct RecTx {
    bool active = false;
    uint32_t msg = 0, stream = 0;
    uint8_t stride = 0, mode = MODE_1200;
    bool enc = true, hasPos = false;
    Position pos;
    char name[NAME_BYTES + 1] = "";
    char call[CALL_MAX + 1] = "";
    uint32_t until = 0, notBefore = 0;
    uint8_t req[32] = {}, done[32] = {};  // pacotes pedidos / já reenviados
  } rec_;
  struct PendingAck {
    bool used = false;
    uint32_t msg = 0, at = 0, since = 0;
    uint8_t req[32] = {};  // já pedidos por outros: não se repetem
  } acks_[3];
  // ouvir
  uint32_t playId_ = 0;
  uint16_t playAt_ = 0;
  bool primed_ = false;
  uint32_t now() const { return h_.nowMs ? h_.nowMs() : 0; }
  enum : uint8_t { SOS_OFF, SOS_ARMED, SOS_ON };
  struct Sos {
    uint8_t state = SOS_OFF;
    uint32_t msg = 0, every = 0, next = 0;
    uint16_t sent = 0;
    bool duty = false;
  } sos_;
  bool repeating_ = false;     // a sair uma repetição (não volta a ir para o cartão)
  void serviceSos();
  bool withPos(const Message* m) const { return s_.sharePos || (m && m->sos) || (!m && sos_.state == SOS_ARMED); }
  void sendNext();
  void sendRec(Message& m);
  size_t buildRec(const Message& m, int k, uint8_t* out);
  uint32_t emit(const uint8_t* buf, size_t len);
  void serviceResend();
  void serviceAcks();
  void sendAck(PendingAck& a, Message& m);
  void onCtrl(const Packet& p);
  void closeRx(Message& m);
  void finishRx(Message& m);
  int missing(const Message& m, uint8_t* out, int cap, const uint8_t* skip = nullptr) const;
  uint32_t rnd();
  void finish(Message& m);
  uint32_t stallMs(const Message& m) const;
  bool channelBusy() const;

 public:
  // Uma favorita lida do cartão (saveFav) volta para a lista, com a hora e a posição
  // que tinha. Chama-se no arranque, da mais antiga para a mais recente.
  Message* loadFav(const uint8_t* in, size_t n, int8_t slot);
};

// Favorita no cartão: os dados da fala e as tramas, num ficheiro (formato VFV1).
constexpr size_t FAV_MAX_BYTES = 512 + SLOT_BYTES + SLOT_MAP;
size_t saveFav(const Message& m, uint8_t* out, size_t cap);
bool favEpoch(const uint8_t* in, size_t n, uint32_t& epoch);  // para as pôr por ordem

}  // namespace voice
