// mc_companion.h — o T-Deck como "companion radio" da app MeshCore.
//
// Fala o protocolo de frames do firmware Companion oficial
// (examples/companion_radio do MeshCore): a app do telemóvel liga-se por BLE
// (Nordic UART) e vê os mesmos contactos, canais e mensagens que o ecrã do
// T-Deck. As duas interfaces funcionam ao mesmo tempo sobre o mesmo nó.
//
// O transporte fica de fora (FrameLink): BLE no T-Deck, TCP no simulador do PC,
// onde os testes usam a biblioteca Python oficial (meshcore).
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "mc/mc_node.h"

namespace mc {

constexpr size_t FRAME_MAX = 176;  // como MAX_FRAME_SIZE do MeshCore

class FrameLink {
 public:
  virtual ~FrameLink() {}
  virtual bool connected() const = 0;
  virtual bool writeBusy() const { return false; }
  virtual bool writeFrame(const uint8_t* buf, size_t len) = 0;
  virtual size_t readFrame(uint8_t* dest) = 0;  // 0 = nada à espera
};

struct CompanionHooks {
  void (*applyConfig)() = nullptr;   // guardar as definições e reconfigurar o rádio
  void (*refusedApp)(uint8_t cmd) = nullptr;  // definições do arranque da app recusadas: avisar no ecrã
  void (*reboot)() = nullptr;
  uint16_t (*batteryMv)() = nullptr;
  void (*storageKb)(uint32_t& used, uint32_t& total) = nullptr;
  const char* firmwareVersion = "FieldDeck";
  const char* manufacturer = "LILYGO T-Deck Plus";
  const char* buildDate = "";
};

class Companion : public NodeListener {
 public:
  // Ao ligar, o rádio manda: as definições que a app envie sozinha até este tempo
  // depois de se apresentar (APP_START) são recusadas. Depois, são aceites.
  static constexpr uint32_t SETTLE_MS = 5000;

  Companion(Node& node, FrameLink& link, const CompanionHooks& hooks) : node_(node), link_(link), hooks_(hooks) {}

  void begin();  // regista-se no nó
  void loop();   // comandos da app, contactos em curso

  size_t pendingMessages() const { return queueLen_; }
  bool appConnected() const { return link_.connected(); }
  const char* appName() const { return appName_; }

  // NodeListener
  void onContactMessage(const ContactInfo& c, const mesh::Packet* pkt, uint32_t ts, uint8_t txtType,
                        const uint8_t* extra, int extraLen, const char* text) override;
  void onChannelMessage(int idx, const mesh::Packet* pkt, uint32_t ts, const char* text) override;
  void onAckReceived(const uint8_t* ack) override;
  void onAdvert(const ContactInfo& c, bool isNew) override;
  void onPathUpdated(const ContactInfo& c) override;
  void onResponse(const ContactInfo& c, const uint8_t* data, uint8_t len) override;
  void onRawRx(float snr, float rssi, const uint8_t* raw, int len) override;
  void onTrace(const mesh::Packet* pkt, uint32_t tag, uint32_t auth, uint8_t flags, const uint8_t* snrs,
               const uint8_t* hashes, uint8_t pathLen) override;
  bool onPathResponse(const ContactInfo& c, const uint8_t* inPath, uint8_t inLen, const uint8_t* outPath,
                      uint8_t outLen, uint8_t extraType, const uint8_t* extra, uint8_t extraLen) override;

 private:
  struct Frame {
    uint8_t len = 0;
    uint8_t buf[FRAME_MAX];
    bool isChannel() const;
  };
  struct AckEntry {
    uint32_t ack = 0;
    uint32_t sentMs = 0;
  };
  static constexpr int QUEUE_SIZE = 32;
  static constexpr int ACK_TABLE = 8;

  void handle(size_t len);
  void writeOk();
  void writeErr(uint8_t code);
  void write(const uint8_t* buf, size_t len) { link_.writeFrame(buf, len); }
  void writeContact(uint8_t code, const ContactInfo& c);
  void contactFromFrame(ContactInfo& c, uint32_t& lastMod, const uint8_t* f, size_t len);
  void enqueue(const uint8_t* buf, size_t len);
  void tickle();
  void sentFrame(int result, uint32_t tag, uint32_t est);
  void clearPending() { pendingLogin_ = pendingStatus_ = pendingTelemetry_ = pendingReq_ = pendingDiscovery_ = 0; }
  void commitConfig();
  bool settling() const { return !started_ || now() - startMs_ < SETTLE_MS; }
  uint32_t now() const;

  Node& node_;
  FrameLink& link_;
  CompanionHooks hooks_;
  uint8_t cmd_[FRAME_MAX + 1];
  uint8_t out_[FRAME_MAX];
  uint8_t appVer_ = 0;
  char appName_[24] = "";

  Frame queue_[QUEUE_SIZE];
  int queueLen_ = 0;
  AckEntry acks_[ACK_TABLE];
  int nextAck_ = 0;

  bool iterating_ = false;
  int iterIdx_ = 0;
  uint32_t iterSince_ = 0, iterNewest_ = 0;

  uint32_t pendingLogin_ = 0, pendingStatus_ = 0, pendingTelemetry_ = 0, pendingReq_ = 0, pendingDiscovery_ = 0;
  bool wasConnected_ = false;
  bool started_ = false;    // esta ligação já teve APP_START
  uint32_t startMs_ = 0;    // primeiro APP_START desta ligação
};

}  // namespace mc
