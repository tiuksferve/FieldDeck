// appinfo.h — onde cada app FieldDeck guarda os seus dados.
//
// Com o Launcher, várias apps partilham a mesma flash (NVS) e o mesmo cartão.
// Cada protocolo usa o seu namespace NVS e a sua pasta no SD, para que trocar
// de app não apague nem misture as definições da outra:
//
//   FieldDeck Meshtastic   NVS "fd-meshtastic"   SD /fielddeck/meshtastic/
//   FieldDeck MeshCore     NVS "fd-meshcore"     SD /fielddeck/meshcore/
//   FieldDeck Cobertura    NVS "fd-mapper"       SD /fielddeck/mapper/
//   FieldDeck Rádio        NVS "fd-radio"        SD /fielddeck/radio/
//   FieldDeck Voz          NVS "fd-voice"        SD /fielddeck/voz/
//
// A Cobertura lê (sem alterar) as definições das outras duas: rádio, canais e
// identidade MeshCore são os mesmos (MD_MT_NVS_NS e MD_MC_NVS_NS).
//
// Os mosaicos do mapa (/maps, e /maps/osm os do mapa online) são comuns a
// todas, tal como a rede Wi-Fi e o estilo do mapa (NVS "fd-shared", tilenet).
// Uma build pode mudar estes valores com -DMD_NVS_NS=... e -DMD_SD_DIR=...
#pragma once

#if defined(MD_VOICE)
#define MD_PROTOCOL "Voz"
#define MD_APP_DIR "/voz"
#ifndef MD_NVS_NS
#define MD_NVS_NS "fd-voice"
#endif
#elif defined(MD_RADIO)
#define MD_PROTOCOL "R\xC3\xA1" "dio"
#define MD_APP_DIR "/radio"
#ifndef MD_NVS_NS
#define MD_NVS_NS "fd-radio"
#endif
#elif defined(MD_MAPPER)
#define MD_PROTOCOL "Cobertura"
#define MD_APP_DIR "/mapper"
#ifndef MD_NVS_NS
#define MD_NVS_NS "fd-mapper"
#endif
#define MD_MT_NVS_NS "fd-meshtastic"
#define MD_MC_NVS_NS "fd-meshcore"
#define MD_MC_SD_DIR "/fielddeck/meshcore"
#elif defined(MD_MESHCORE)
#define MD_PROTOCOL "MeshCore"
#define MD_APP_DIR "/meshcore"
#ifndef MD_NVS_NS
#define MD_NVS_NS "fd-meshcore"
#endif
#else
#define MD_PROTOCOL "M-Powered"
#define MD_APP_DIR "/meshtastic"
#ifndef MD_NVS_NS
#define MD_NVS_NS "fd-meshtastic"  // máximo 15 caracteres (limite do NVS)
#endif
#endif

#ifndef MD_SD_ROOT
#define MD_SD_ROOT "/fielddeck"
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

#ifndef FIELDDECK_VERSION
#define FIELDDECK_VERSION "0.3.0"
#endif
