// ham_config.h — definições do FieldDeck Rádio (NVS "fd-radio").
#pragma once
#include <stdint.h>

namespace hamcfg {

constexpr uint16_t VERSION = 2;  // 2: + tema (a 1 lê-se como prefixo)

struct Config {
  uint16_t version = VERSION;
  char call[14] = "";
  char locator[11] = "";       // posição sem GPS (ou se useGps = false)
  bool useGps = true;
  int16_t altM = 0;            // altitude sem GPS (satélites)
  // Wi-Fi e serviços
  char ssid[33] = "";
  char pass[65] = "";
  char qrzKey[40] = "";        // chave da API do logbook QRZ
  char cluster[48] = "dxc.ve7cc.net";
  uint16_t clusterPort = 23;
  // satélites
  int8_t minEl = 5;            // elevação mínima das passagens
  uint8_t alarmMin = 2;        // aviso antes do AOS (0 = sem aviso)
  bool allSats = false;        // todos os do ficheiro TLE (não só os da tabela)
  // registo
  char myRef[14] = "";         // a minha referência POTA/SOTA
  uint16_t powerW = 10;
  char contest[24] = "";       // nome Cabrillo (CONTEST:)
  uint8_t contestPower = 1;    // 0 HIGH, 1 LOW, 2 QRP
  uint32_t contestStart = 0;   // 0 = nunca houve concurso
  uint32_t contestEnd = 0;     // 0 = a decorrer (se contestStart)
  double lastFreq = 14.074;
  char lastMode[8] = "FT8";
  // CW e temporizador
  uint8_t wpm = 20, fwpm = 15;
  uint16_t toneHz = 650;
  uint8_t kochLevel = 2;
  uint8_t idMin = 10;          // temporizador de identificação (0 = desligado)
  // sistema
  bool lang = true;            // true = English (por defeito), false = pt-PT
  int16_t tzMin = 0;
  bool euDst = true;
  uint8_t brightness = 12;
  uint16_t screenOffS = 120;
  // ── versão 2 ── (alignas: começa depois do fim da estrutura antiga, com o
  // enchimento; as definições antigas lêem-se como prefixo)
  alignas(8) uint8_t theme = 0;  // 0 = escuro, 1 = claro
};

Config& get();
bool load();
bool save();

}  // namespace hamcfg
