// voice_config.h — definições do FieldDeck Voz (NVS "fd-voice").
#pragma once
#include <stdint.h>

#include "voice/engine.h"

namespace vcfg {

constexpr uint16_t VERSION = 5;  // 3: posição e bússola; 4: confirmações; 5: emergência (as antigas carregam-se com os valores de origem)

// Perfis do canal: frequência, largura e regras (duty cycle, cifra).
enum Profile : uint8_t { P_EU10, P_EU1, P_HAM, P_CUSTOM, P_COUNT };

struct Config {
  uint16_t version = VERSION;
  char name[voice::NAME_BYTES + 1] = "";  // o que os outros vêem
  char call[voice::CALL_MAX + 1] = "";    // indicativo (radioamador)
  uint8_t profile = P_EU10;
  float freqMHz = 869.525f;  // só no perfil personalizado (os outros têm a sua)
  uint16_t bwKHz = 250;
  uint8_t sf = 7;
  uint8_t cr = 5;
  int8_t powerDbm = 22;
  uint8_t mode = voice::MODE_1200;
  bool live = false;         // em direto (walkie-talkie); senão, gravada e enviada ao largar
  bool enc = true;
  char pass[48] = "";        // senha do grupo (só no NVS; a chave sai dela)
  uint8_t volume = 7;        // 1 … 10
  uint8_t micGain = 2;       // 0 … 6 (×1 … ×64, depois dos 24 dB do ES7210)
  bool roger = true;         // bip no fim de cada fala
  bool autoPlay = true;      // tocar logo o que chega
  bool saveSd = true;        // guardar as falas no cartão (.c2)
  uint32_t selfId = 0;       // id deste T-Deck (aleatório na 1.ª vez)
  // sistema
  bool lang = true;          // true = English (por defeito), false = pt-PT
  uint8_t theme = 0;
  int16_t tzMin = 0;
  bool euDst = true;
  uint8_t brightness = 12;
  uint16_t screenOffS = 120;
  // posição (versão 3)
  bool sharePos = false;     // enviar a posição do GPS com cada fala
  uint8_t compass = 0;       // ponteiro: 0 = cima é o rumo do GPS (em movimento), 1 = norte em cima
  // versão 4 (cabe no enchimento da 3: o mesmo tamanho)
  bool confirm = true;       // confirmar as falas ouvidas e reenviar o que os outros pedem
  // versão 5 (também no enchimento)
  uint8_t sosMin = 5;        // emergência: repetir a cada N minutos
};
constexpr uint8_t SOS_MINUTES[] = {2, 5, 10, 15, 30};

Config& get();
bool load();
bool save();
uint32_t streamBase();  // base dos números de fala deste arranque: nunca se repete (contador na NVS)

// O que o perfil escolhe e o que fica livre.
struct ProfileInfo {
  const char* namePt;
  const char* nameEn;
  float freqMHz;   // 0 = a da configuração (personalizado)
  uint16_t bwKHz;  // 0 = a da configuração
  int8_t maxDbm;   // potência máxima permitida (ERP ≈ saída do SX1262 com a antena do T-Deck)
  bool ham;
};
const ProfileInfo& profile(uint8_t p);
float freqOf(const Config& c);
uint16_t bwOf(const Config& c);
float dutyOf(const Config& c);  // % por hora (100 = sem limite)
// As definições do motor (rádio, codec, chave, identidade, regras).
void toEngine(const Config& c, voice::Settings& s, const voice::Key& key);

}  // namespace vcfg
