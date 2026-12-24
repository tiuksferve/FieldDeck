// messages.h — conversas: canais 0..3 e mensagens directas (core/messages.py).
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "app/persist.h"

constexpr int MAX_MESSAGES = 300;
constexpr int MAX_TEXT = 234;  // 233 bytes de texto + '\0'

enum MsgStatus : uint8_t {
  MSG_RECEIVED,
  MSG_QUEUED,     // à espera de antena / duty cycle
  MSG_SENT,       // saiu; canal sem eco ainda
  MSG_RELAYED,    // canal: ouvimos alguém a retransmitir (confirmado)
  MSG_DELIVERED,  // DM: ACK do destino
  MSG_FAILED,     // DM sem ACK depois das tentativas, ou NAK
};

struct Message {
  uint32_t id = 0;
  uint32_t from = 0, to = 0;
  int8_t channel = 0;        // índice do canal; a conversa de uma DM é o par
  bool isDm = false;
  uint32_t ms = 0, epoch = 0;
  float snr = 0;
  int16_t rssi = 0;
  int8_t hops = -1;
  bool viaMqtt = false;
  bool bot = false;          // resposta automática (🤖 no MeshDeckWeb)
  bool pki = false;          // DM cifrada de ponta a ponta (ocupa o enchimento: o registo não muda)
  uint32_t replyId = 0;
  MsgStatus status = MSG_RECEIVED;
  uint8_t errorReason = 0;
  uint32_t ackMs = 0;        // ms do envio até ao ACK (latência)
  char text[MAX_TEXT] = "";
};

// Uma conversa: canal (peer = 0) ou DM (peer = nó).
struct ConvKey {
  bool dm = false;
  int8_t channel = 0;
  uint32_t peer = 0;
  bool operator==(const ConvKey& o) const { return dm == o.dm && (dm ? peer == o.peer : channel == o.channel); }
};

class MessageStore {
 public:
  Message& add(const Message& m);   // devolve a cópia guardada
  Message* findById(uint32_t id, uint32_t from);
  size_t count() const { return count_; }
  // i = 0 é a mais antiga.
  Message& at(size_t i) { return ring_[(head_ + MAX_MESSAGES - count_ + i) % MAX_MESSAGES]; }
  const Message& at(size_t i) const { return const_cast<MessageStore*>(this)->at(i); }
  ConvKey keyOf(const Message& m, uint32_t localNum) const;

  // Lista das conversas por última actividade (máx. cap) e não lidas.
  size_t conversations(ConvKey* out, size_t cap, uint32_t localNum) const;
  size_t unread(const ConvKey& k, uint32_t localNum) const;
  size_t unreadTotal(uint32_t localNum) const;
  void markRead(const ConvKey& k, uint32_t localNum);
  uint32_t version() const { return version_; }  // muda a cada alteração (redesenhar)
  // Cartão SD: as mensagens e se foram lidas. load devolve quantas, -1 = inválido.
  bool save(persist::Sink& s, uint32_t nowMs, uint32_t epoch) const;
  int load(persist::Source& s, uint32_t nowMs, uint32_t epoch, persist::Pending* pending = nullptr);
  void ageLoaded(uint32_t loadMs, uint32_t extraMs);
  void touch() { version_++; }
  // Apagar: uma conversa inteira, uma mensagem, ou todas as DMs. Devolvem quantas.
  size_t removeConversation(const ConvKey& k, uint32_t localNum);
  size_t remove(uint32_t id, uint32_t from);
  size_t removeAllDms();

 private:
  Message ring_[MAX_MESSAGES];
  bool read_[MAX_MESSAGES] = {false};
  size_t head_ = 0, count_ = 0;
  uint32_t version_ = 0;
  size_t slotOf(size_t i) const { return (head_ + MAX_MESSAGES - count_ + i) % MAX_MESSAGES; }
  template <typename Pred>
  size_t removeWhere(Pred drop);
};
