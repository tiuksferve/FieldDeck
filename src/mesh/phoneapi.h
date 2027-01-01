// phoneapi.h — o T-Deck visto pela app Meshtastic (Android/iOS/Python).
//
// É o "PhoneAPI" do firmware Meshtastic: a app escreve ToRadio e lê FromRadio
// (protobufs). Ao ligar pede a configuração (want_config_id) e recebe, por esta
// ordem, MyNodeInfo, o próprio NodeInfo, DeviceMetadata, os 8 canais, Config,
// ModuleConfig, os outros nós e config_complete_id. Depois passam pacotes nos
// dois sentidos. A interface do T-Deck continua a funcionar ao mesmo tempo:
// o que se escreve num lado aparece no outro.
//
// Portátil: o transporte (BLE no T-Deck, TCP no simulador) fica de fora.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "mesh/router.h"

struct PhoneHooks {
  void (*applyConfig)() = nullptr;     // guardar as definições e reconfigurar o rádio
  void (*reboot)() = nullptr;
  void (*setTime)(uint32_t epoch) = nullptr;
  uint32_t (*blePin)() = nullptr;
  bool (*setPrivateKey)(const uint8_t key[32]) = nullptr;  // guarda na NVS e aplica
  void (*changedByApp)() = nullptr;    // a app mudou definições: avisar no ecrã
  void (*bye)() = nullptr;             // a app disse que vai desligar
  void (*refusedApp)() = nullptr;      // definições do arranque da app recusadas: avisar no ecrã
  const char* firmwareVersion = "2.7.0.fielddeck";
};

class PhoneApi : public MeshObserver {
 public:
  static constexpr size_t MAX_FRAME = 512;
  // Ao ligar, o rádio manda: as definições que a app envie sozinha até este tempo
  // depois de receber a configuração são recusadas (NOT_AUTHORIZED) e ela volta a
  // receber as do rádio. A partir daí, o que se mudar na app é aceite.
  static constexpr uint32_t SETTLE_MS = 5000;

  PhoneApi(Mesh& mesh, NodeDB& nodes, const PhoneHooks& hooks) : mesh_(mesh), nodes_(nodes), hooks_(hooks) {}
  void begin();

  // Do transporte.
  void handleToRadio(const uint8_t* buf, size_t len);
  size_t getFromRadio(uint8_t* out, size_t cap);  // 0 = nada por agora
  bool available() const;
  uint32_t fromNum() const { return fromNum_; }   // muda quando há coisas novas (notify)
  void onDisconnect();
  void probe() { if (state_ != IDLE) queueQueueStatus(0, true); }  // a app ainda lá está?
  bool configured() const { return state_ == SEND_PACKETS; }
  // As definições mudaram no rádio: a app ligada recebe-as (dono, canais,
  // dispositivo, posição, ecrã, LoRa e telemetria) sem ter de voltar a ligar.
  void configChanged();

  // MeshObserver
  void onPacket(const mesh::Header& h, const mesh::Data& d, int chIdx, float snr, int16_t rssi, bool pki) override;
  void onLocalText(uint32_t id, uint32_t to, int chIdx, const mesh::Data& d) override;
  void onSendResult(uint32_t id, uint32_t to, uint8_t error, bool implicit) override;

 private:
  enum State : uint8_t {
    IDLE, MY_INFO, OWN_NODEINFO, METADATA, CHANNELS, CONFIG, MODULECONFIG, OTHER_NODEINFOS, COMPLETE, SEND_PACKETS
  };
  struct Slot {
    uint16_t len = 0;
    uint8_t buf[360];
  };
  static constexpr int QUEUE = 32;
  static constexpr int TRACKED = 16;

  void startConfig(uint32_t nonce);
  void handlePacket(const uint8_t* p, size_t n);
  // Devolve o erro de encaminhamento a dar à app (0 = aceite).
  uint8_t handleAdmin(uint32_t requestId, const uint8_t* p, size_t n, bool wantResponse);
  void queueNextPush();
  bool settling();  // ainda no arranque desta ligação?
  void queuePacket(uint32_t from, uint32_t to, int ch, const mesh::Data& d, uint32_t id, float snr, int16_t rssi,
                   uint8_t hopLimit, uint8_t hopStart, bool wantAck, bool viaMqtt, uint8_t relay,
                   const uint8_t* pkiKey = nullptr);
  void queueRouting(uint32_t requestId, uint32_t from, uint8_t error);
  void queueQueueStatus(uint32_t id, bool ok);
  void push(const uint8_t* buf, size_t len);
  void untrack(uint32_t id);
  bool tracked(uint32_t id) const;
  size_t nextConfigItem(uint8_t* out, size_t cap);
  static constexpr int PUSH_ITEMS = 16;  // dono + 8 canais + 4 configs + 3 módulos

  Mesh& mesh_;
  NodeDB& nodes_;
  PhoneHooks hooks_;
  State state_ = IDLE;
  uint32_t nonce_ = 0;
  int index_ = 0;          // canal / config / módulo / nó em curso
  uint32_t nextId_ = 1;    // FromRadio.id
  uint32_t fromNum_ = 0;
  Slot queue_[QUEUE];
  int head_ = 0, count_ = 0;
  uint32_t tracked_[TRACKED] = {0};
  uint8_t passkey_[8] = {0};
  bool editing_ = false;
  bool settled_ = false;       // o arranque desta ligação já passou
  uint32_t completeMs_ = 0;    // fim da última configuração enviada
  int push_ = PUSH_ITEMS;  // próxima definição a enviar à app (PUSH_ITEMS = nenhuma)
};
