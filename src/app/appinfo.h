// appinfo.h — onde cada app MeshDeck guarda os seus dados.
//
// Com o Launcher, várias apps partilham a mesma flash (NVS) e o mesmo cartão.
// Cada protocolo usa o seu namespace NVS e a sua pasta no SD, para que trocar
// de app não apague nem misture as definições da outra:
//
//   MeshDeck Meshtastic   NVS "md-meshtastic"   SD /meshdeck/meshtastic/
//   MeshDeck MeshCore     NVS "md-meshcore"     SD /meshdeck/meshcore/
//   MeshDeck Cobertura    NVS "md-mapper"       SD /meshdeck/mapper/
//   MeshDeck Rádio        NVS "md-radio"        SD /meshdeck/radio/
//
// A Cobertura lê (sem alterar) as definições das outras duas: rádio, canais e
// identidade MeshCore são os mesmos (MD_MT_NVS_NS e MD_MC_NVS_NS).
//
// Os mosaicos do mapa (/maps) são comuns a todas.
// Uma build pode mudar estes valores com -DMD_NVS_NS=... e -DMD_SD_DIR=...
#pragma once

#if defined(MD_RADIO)
#define MD_PROTOCOL "R\xC3\xA1" "dio"
#define MD_APP_DIR "/radio"
#ifndef MD_NVS_NS
#define MD_NVS_NS "md-radio"
#endif
#elif defined(MD_MAPPER)
#define MD_PROTOCOL "Cobertura"
#define MD_APP_DIR "/mapper"
#ifndef MD_NVS_NS
#define MD_NVS_NS "md-mapper"
#endif
#define MD_MT_NVS_NS "md-meshtastic"
#define MD_MC_NVS_NS "md-meshcore"
#define MD_MC_SD_DIR "/meshdeck/meshcore"
#elif defined(MD_MESHCORE)
#define MD_PROTOCOL "MeshCore"
#define MD_APP_DIR "/meshcore"
#ifndef MD_NVS_NS
#define MD_NVS_NS "md-meshcore"
#endif
#else
#define MD_PROTOCOL "Meshtastic"
#define MD_APP_DIR "/meshtastic"
#ifndef MD_NVS_NS
#define MD_NVS_NS "md-meshtastic"  // máximo 15 caracteres (limite do NVS)
#endif
#endif

#ifndef MD_SD_ROOT
#define MD_SD_ROOT "/meshdeck"
#endif

#ifndef MD_SD_DIR
#define MD_SD_DIR MD_SD_ROOT MD_APP_DIR
#endif

// Definições de cada protocolo: na app desse protocolo, o NVS dela.
#ifndef MD_MT_NVS_NS
#define MD_MT_NVS_NS MD_NVS_NS
#endif
#ifndef MD_MC_NVS_NS
#define MD_MC_NVS_NS MD_NVS_NS
#endif
#ifndef MD_MC_SD_DIR
#define MD_MC_SD_DIR MD_SD_DIR
#endif

#define MD_MAPS_DIR "/maps"

#ifndef MESHDECK_VERSION
#define MESHDECK_VERSION "0.2.0"
#endif
