// tilenet.h — mapa online: mosaicos do OpenStreetMap pelo Wi-Fi, guardados no
// cartão para se usarem depois sem rede. Comum a todas as apps com mapa.
//
// O mapa pede o mosaico que lhe falta (want); uma tarefa à parte liga-se ao
// Wi-Fi e descarrega-o para a PSRAM; o loop (poll) grava-o no cartão em
// /maps/osm/{z}/{x}/{y}.png. A tarefa nunca mexe no cartão: o SPI é o mesmo do
// rádio LoRa e do ecrã, e só o loop o usa.
//
// Regras do tile.openstreetmap.org (operations.osmfoundation.org/policies/tiles):
// User-Agent próprio, só o que alguém está a ver (nunca zonas inteiras de
// antemão) e cada mosaico guardado (aqui, para sempre: apague /maps/osm para
// os voltar a descarregar).
//
// As preferências (Wi-Fi, mapa online e estilo) estão num NVS comum a todas as
// apps ("fd-shared"): configura-se uma vez e serve em todas, Rádio incluído.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define MD_TILES_DIR "/maps/osm"

namespace tilenet {

enum Style : uint8_t { STYLE_DARK, STYLE_LIGHT };

struct Prefs {
  bool online = false;      // descarregar os mosaicos em falta pelo Wi-Fi
  uint8_t style = STYLE_DARK;  // independente do tema da app
  char ssid[33] = "";
  char pass[65] = "";
};
Prefs& prefs();
void loadPrefs();
void savePrefs();

enum State : uint8_t {
  ST_OFF,         // mapa online desligado (ou sem rede configurada)
  ST_IDLE,        // ligado, nada para descarregar (o Wi-Fi desliga-se sozinho)
  ST_CONNECTING,  // a ligar ao Wi-Fi
  ST_FETCHING,    // a descarregar
  ST_NO_WIFI,     // a rede não respondeu: tenta outra vez daqui a pouco
  ST_ERROR,       // a internet ou o servidor falharam: tenta outra vez daqui a pouco
};
State state();
const char* stateText(bool en);  // "a descarregar (3)", "sem Wi-Fi"…

bool active();  // mapa online ligado e com rede configurada
// Falta este mosaico (pede-o; repetir não faz mal). Só os pedidos dos últimos
// segundos contam: o que saiu do ecrã deixa de se descarregar.
void want(int z, uint32_t x, uint32_t y);
int pending();  // pedidos por descarregar
// No loop: grava no cartão o que chegou. true = há um mosaico novo (z, x, y).
bool poll(int& z, uint32_t& x, uint32_t& y);
uint32_t savedThisSession();
// O Wi-Fi liga-se no primeiro pedido e desliga-se sozinho 90 s depois do último.

}  // namespace tilenet

// No simulador (capturas de ecrã) não há rede: o mapa usa só o cartão.
#if defined(LGFX_LINUX_FB)
namespace tilenet {
inline Prefs& prefs() {
  static Prefs p;
  return p;
}
inline void loadPrefs() {}
inline void savePrefs() {}
inline State& simState() {
  static State s = ST_OFF;
  return s;
}
inline State state() { return prefs().online ? simState() : ST_OFF; }
inline bool active() { return prefs().online && prefs().ssid[0]; }
inline void want(int, uint32_t, uint32_t) {}
inline int pending() { return 0; }
inline bool poll(int&, uint32_t&, uint32_t&) { return false; }
inline uint32_t savedThisSession() { return 0; }
}  // namespace tilenet
#endif

namespace tilenet {
// Texto do estado (o mesmo no T-Deck e no simulador).
inline const char* stateTextOf(State s, bool en) {
  switch (s) {
    case ST_OFF: return en ? "off" : "desligado";
    case ST_IDLE: return en ? "ready" : "pronto";
    case ST_CONNECTING: return en ? "connecting to Wi-Fi\xE2\x80\xA6" : "a ligar ao Wi-Fi\xE2\x80\xA6";
    case ST_FETCHING: return en ? "downloading\xE2\x80\xA6" : "a descarregar\xE2\x80\xA6";
    case ST_NO_WIFI: return en ? "no Wi-Fi" : "sem Wi-Fi";
    case ST_ERROR: return en ? "no internet" : "sem internet";
  }
  return "";
}
#if defined(LGFX_LINUX_FB)
inline const char* stateText(bool en) { return stateTextOf(state(), en); }
#endif
}  // namespace tilenet
