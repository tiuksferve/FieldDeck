// config.h — definições do FieldDeck T-Deck (persistidas na NVS como um blob).
// Os nomes seguem o config.proto do Meshtastic, para quem vem do MeshDeckWeb.
#pragma once
#include <stdint.h>
#include <string.h>

constexpr uint16_t CONFIG_VERSION = 8;  // 5: + MQTT; 6: + MQTT por canal; 7: + tema e bússola; 8: + módulos MQTT e vizinhos (as antigas lêem-se como prefixo)
constexpr int MAX_CHANNELS = 8;  // como o firmware (índices 0–7)
constexpr int AUTO_BUILTINS = 8;
constexpr int AUTO_CUSTOM = 8;
constexpr int AUTO_TPL_LEN = 160;
constexpr int MAX_FAVORITES = 32;

struct ChannelCfg {
  bool enabled = false;
  char name[12] = "";      // vazio = nome do preset (LongFast, …)
  uint8_t psk[32] = {0};
  uint8_t pskLen = 0;      // 1 = AQ== (chave por defeito)
  uint8_t positionPrecision = 32;  // 0 = não partilhar posição neste canal
};

// Módulo MQTT (ModuleConfig.mqtt). O T-Deck não se liga ao servidor: guarda as
// definições, mostra-as e devolve-as à app. Valores por defeito do firmware.
struct MqttCfg {
  bool enabled = false;
  char address[64] = "mqtt.meshtastic.org";
  char username[64] = "meshdev";
  char password[32] = "large4cats";
  char root[32] = "msh";
  bool encryption = true, json = false, tls = false, proxy = false;
  bool mapReport = false, mapLocation = false;
  uint8_t mapPrecision = 14;
  uint32_t mapSecs = 3600;
};

// Módulo NeighborInfo: a lista dos nós que ouvimos diretamente.
constexpr uint32_t NEIGHBOR_MIN_SECS = 4 * 3600, NEIGHBOR_DEFAULT_SECS = 6 * 3600;
struct NeighborCfg {
  bool enabled = false;
  bool overLora = false;
  uint32_t secs = NEIGHBOR_DEFAULT_SECS;
};

enum Who : uint8_t { WHO_ALL = 0, WHO_FAVORITES = 1 };

struct AutoCmdCfg {
  bool enabled = true;
  uint8_t who = WHO_ALL;
  char tpl[AUTO_TPL_LEN] = "";  // vazio = modelo por defeito do idioma
};

struct AutoCustomCfg {
  bool enabled = false;
  uint8_t who = WHO_ALL;
  char word[25] = "";
  char reply[AUTO_TPL_LEN] = "";
};

struct AutomationsCfg {
  bool enabled = false;     // como no MeshDeckWeb: vem desligado
  bool dm = true;
  uint8_t channelMask = 0;  // bit i = responder no canal i
  uint16_t cooldownS = 30;
  uint8_t maxPerMin = 5;
  bool ignoreMqtt = true;
  AutoCmdCfg cmd[AUTO_BUILTINS];
  AutoCustomCfg custom[AUTO_CUSTOM];
};

struct Config {
  uint16_t version = CONFIG_VERSION;
  // Utilizador
  char longName[40] = "";   // vazio = "FieldDeck xxxx"
  char shortName[5] = "";   // vazio = últimos 4 hex do ID
  bool isLicensed = false;
  // LoRa
  uint8_t region = 3;       // EU_868
  uint8_t preset = 0;       // LONG_FAST
  uint16_t slot = 0;        // 0 = pelo hash do nome do canal
  int8_t txPower = 22;      // dBm (o SX1262 dá no máximo 22)
  uint8_t hopLimit = 3;
  uint8_t role = 1;         // CLIENT_MUTE: não retransmite (CLIENT = 0)
  bool rxBoostedGain = true;
  ChannelCfg channel[MAX_CHANNELS];
  // Difusões periódicas (minutos; 0 = nunca)
  uint16_t nodeInfoMin = 180;
  uint16_t positionMin = 15;
  uint16_t telemetryMin = 30;
  bool gpsEnabled = true;
  // Ecrã e sistema
  uint8_t lang = 1;         // 0 = pt, 1 = en (por defeito)
  int16_t tzMin = 0;        // Portugal continental
  bool euDst = true;        // hora de verão da UE
  uint8_t brightness = 12;  // 1–16 (o controlador do T-Deck tem 16 níveis)
  uint16_t screenOffS = 120;
  bool sdLog = true;        // pacotes em CSV no cartão
  bool kbBeep = false;
  // Automações
  AutomationsCfg automations;
  // Favoritos (o MeshDeckWeb guarda-os no firmware do nó; aqui somos o nó)
  uint32_t favorites[MAX_FAVORITES] = {0};
  // ── versão 5 (sempre no fim, para as definições antigas continuarem a ler-se) ──
  bool ignoreMqtt = false;  // descarta o que chega via MQTT (via_mqtt)
  bool okToMqtt = false;    // deixa outros nós pôr as nossas mensagens no MQTT (bitfield)
  // ── versão 6 ──
  // MQTT por canal (ChannelSettings uplink/downlink), um bit por canal: enviar
  // = o gateway (ou a app, como proxy) publica o canal; receber = traz do MQTT.
  uint8_t chUplink = 0, chDownlink = 0;
  bool uplink(int ch) const { return chUplink >> ch & 1; }
  bool downlink(int ch) const { return chDownlink >> ch & 1; }
  void setMqtt(int ch, bool up, bool down) {
    chUplink = uint8_t(up ? chUplink | 1 << ch : chUplink & ~(1 << ch));
    chDownlink = uint8_t(down ? chDownlink | 1 << ch : chDownlink & ~(1 << ch));
  }
  // ── versão 7 ── (alignas: começa depois do fim da estrutura antiga, com o
  // enchimento; as definições antigas lêem-se como prefixo)
  alignas(8) uint8_t theme = 0;  // 0 = escuro, 1 = claro
  uint8_t compass = 0;           // Navegação: 0 = cima é o rumo do GPS, 1 = norte em cima
  // ── versão 8 ──
  alignas(8) MqttCfg mqtt;
  NeighborCfg neighbor;

  Config() {
    channel[0].enabled = true;
    channel[0].psk[0] = 1;  // AQ==
    channel[0].pskLen = 1;
    automations.cmd[5].who = WHO_FAVORITES;  // dist
    automations.cmd[6].who = WHO_FAVORITES;  // pos
  }
  bool isFavorite(uint32_t n) const {
    for (uint32_t f : favorites)
      if (f == n) return true;
    return false;
  }
  bool toggleFavorite(uint32_t n) {
    for (uint32_t& f : favorites)
      if (f == n) { f = 0; return false; }
    for (uint32_t& f : favorites)
      if (!f) { f = n; return true; }
    return false;
  }
};

namespace config {
Config& get();
// Aplica um URL de canais do Meshtastic à configuração (não guarda).
// Devolve o número de canais importados, ou -1 com a razão em err.
int importChannelUrl(const char* url, char* err, size_t errCap);
// Junta um canal pelo nome: se já existe muda-lhe a PSK, senão ocupa o primeiro
// lugar livre. psk em Base64 (1, 16 ou 32 bytes), "default" (AQ==) ou "none".
// Devolve o índice, ou -1 com a razão em err.
int addChannel(const char* name, const char* psk, char* err, size_t errCap);
// Texto com uma entrada por linha (o channels.txt do cartão):
//   https://meshtastic.org/e/#…           substitui os canais (o 1.º URL)
//   https://meshtastic.org/e/?add=true#…  junta os canais do URL
//   Nome;PSK  (ou Nome,PSK)                junta um canal
//   # comentário
// Devolve quantos canais foram importados, ou -1 com a razão em err.
int importChannelText(const char* text, char* err, size_t errCap);
bool load();   // false = usou os valores por defeito
bool save();
void reset();
// Chave privada PKI: fora do blob das definições, por isso "repor valores
// por defeito" não muda a identidade do nó. false = ainda não há.
bool loadPrivateKey(uint8_t key[32]);
bool savePrivateKey(const uint8_t key[32]);
}  // namespace config
