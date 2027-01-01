// mc_config.h — definições do FieldDeck MeshCore (NVS "fd-meshcore").
#pragma once
#include <stddef.h>
#include <stdint.h>

#ifndef MAX_GROUP_CHANNELS
#define MAX_GROUP_CHANNELS 8  // vem do platformio.ini / Makefile dos testes
#endif

namespace mc {

constexpr int CHANNELS = MAX_GROUP_CHANNELS;  // 8 (a versão 5 teve 20)
// 2: + tema e bússola (a 1 lê-se como prefixo); 3: + hash de rota; 4: + região;
// 5: 20 canais; 6: grava-se em duas chaves, "cfgh" (tudo menos os canais) e
// "cfgc" (só os canais em uso), para ocupar pouco do NVS partilhado;
// 7: de volta a 8 canais (os que estavam do 9.º em diante passam para lugares livres).
constexpr uint16_t CONFIG_VERSION = 7;

// Canal de grupo: público (chave conhecida), #hashtag (chave = SHA-256 do nome)
// ou privado (chave aleatória partilhada à parte).
struct ChannelCfg {
  bool enabled = false;
  char name[32] = "";
  uint8_t secret[16] = {0};
};

// Sugestões da comunidade MeshCore (a app vai buscá-las a api.meshcore.nz).
struct RadioPreset {
  const char* name;
  float freqMHz, bwKHz;
  uint8_t sf, cr;
};
const RadioPreset* presetAt(int i);  // nullptr no fim
int presetCount();

// N = número de canais: Config usa CHANNELS; ConfigT<8> é a disposição até à
// versão 4, para o load() converter as definições antigas.
template <int N>
struct ConfigT {
  uint16_t version = CONFIG_VERSION;
  char name[32] = "";   // vazio = "FieldDeck" + 4 hex da chave
  uint8_t preset = 0;   // índice em presetAt(); presetCount() = personalizado
  float freqMHz = 869.618f;
  float bwKHz = 62.5f;
  uint8_t sf = 7, cr = 6;
  int8_t txPower = 14;
  bool boostedGain = true;
  bool gpsEnabled = true;
  bool shareLocation = true;   // posição nos anúncios (adverts)
  uint8_t advertHours = 12;    // anúncio em inundação a cada N h (0 = só à mão)
  bool autoAdd = true;         // adicionar contactos ao ouvir anúncios
  uint8_t lang = 1;            // 0 = português, 1 = English (por defeito)
  int16_t tzMin = 0;
  bool euDst = true;
  uint8_t brightness = 12;
  uint16_t screenOffS = 60;
  bool sdLog = true;
  ChannelCfg channel[N];
  // ── versão 2 ── (alignas: começa depois do fim da estrutura antiga, com o
  // enchimento; as definições antigas lêem-se como prefixo)
  alignas(8) uint8_t theme = 0;  // 0 = escuro, 1 = claro
  uint8_t compass = 0;           // Navegação: 0 = cima é o rumo do GPS, 1 = norte em cima
  // ── versão 3 ── (cabe no enchimento da versão 2: o load() põe o valor por defeito)
  // Bytes por salto no caminho das inundações que originamos (1–3). Com 1 byte
  // há muitas colisões entre repetidores; 2 é o que a rede usa agora.
  uint8_t pathHashSize = 2;
  // ── versão 4 ── Região (flood scope) por defeito das inundações que originamos.
  // Nome vazio = sem região. Chave = SHA-256("#nome")[0..15], como no MeshCore
  // (ou a que a app mandar, para regiões privadas).
  char scopeName[31] = "";
  uint8_t scopeKey[16] = {0};
};
using Config = ConfigT<CHANNELS>;
using ConfigV4 = ConfigT<8>;   // versões 1 a 4
using ConfigV5 = ConfigT<20>;  // versões 5 e 6

Config& config();
uint8_t pathHashSize();  // config().pathHashSize, sempre 1–3
// Região pública: "pt", "#pt" → chave SHA-256("#pt") (16 bytes); "" → zeros.
void regionKey(const char* name, uint8_t out[16]);
void setRegion(Config& c, const char* name);  // nome normalizado (sem '#') e chave
void defaults(Config& c);
bool load();   // false = valores por defeito
bool save();
bool lastSaveOk();  // a última gravação no NVS correu bem
// Ocupação do NVS (partilhado por todas as apps, Launcher e emparelhamentos BLE).
void nvsStats(uint32_t& used, uint32_t& total);
// Chave privada (64 bytes) + pública (32): a identidade do nó.
bool loadIdentity(uint8_t* buf, size_t cap, size_t& len);
bool saveIdentity(const uint8_t* buf, size_t len);

// Base64 (as chaves dos canais vêm assim da app).
size_t base64Decode(const char* in, uint8_t* out, size_t cap);
size_t base64Encode(const uint8_t* in, size_t len, char* out, size_t cap);
// #nome → primeiros 16 bytes de SHA-256("#nome").
void hashtagKey(const char* name, uint8_t out[16]);

}  // namespace mc
