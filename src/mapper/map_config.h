// map_config.h — definições da Cobertura (NVS "fd-mapper").
// As do rádio, canais e identidade vêm das apps Meshtastic e MeshCore.
#pragma once
#include <stdint.h>

#include "mapper/engine.h"

namespace mapcfg {

constexpr uint16_t VERSION = 1;

enum Filter : uint8_t { F_ALL, F_MT, F_MC };

struct Config {
  uint16_t version = VERSION;
  cov::Settings eng;
  bool saveSd = true;
  uint8_t filter = F_ALL;       // o que se vê no mapa e na lista
  bool probesOnly = false;
  bool lang = false;            // false = pt-PT
  int16_t tzMin = 0;
  bool euDst = true;
  uint8_t brightness = 12;      // 1–16
  uint16_t screenOffS = 0;      // 0 = nunca (num percurso o ecrã fica ligado)
};

Config& get();
bool load();   // false = primeira vez (valores por omissão)
bool save();

}  // namespace mapcfg
