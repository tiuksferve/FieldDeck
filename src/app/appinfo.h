// appinfo.h — onde cada app MeshDeck guarda os seus dados.
//
// Com o Launcher, várias apps partilham a mesma flash (NVS) e o mesmo cartão.
// Cada protocolo usa o seu namespace NVS e a sua pasta no SD, para que trocar
// de app não apague nem misture as definições da outra:
//
//   MeshDeck Meshtastic   NVS "md-meshtastic"   SD /meshdeck/meshtastic/
//   MeshDeck MeshCore     NVS "md-meshcore"     SD /meshdeck/meshcore/
//
// Os mosaicos do mapa (/maps) são comuns a todas.
// Uma build pode mudar estes valores com -DMD_NVS_NS=... e -DMD_SD_DIR=...
#pragma once

#ifdef MD_MESHCORE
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

#define MD_MAPS_DIR "/maps"

#ifndef MESHDECK_VERSION
#define MESHDECK_VERSION "0.2.0"
#endif
