// ble.h — Bluetooth LE para a app do telemóvel (NimBLE).
//
// Dois perfis, um por firmware:
//  · MESHTASTIC: o serviço da app Meshtastic (ToRadio / FromRadio / FromNum).
//  · NUS: o "Nordic UART" que a app MeshCore usa para os frames do Companion.
// Emparelhamento com PIN de 6 dígitos (mostrado no ecrã do T-Deck, nunca à app)
// e ligação cifrada; só um telemóvel de cada vez. Os callbacks do NimBLE correm
// noutra tarefa: tudo passa por filas, e o protocolo trata-se no loop().
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace ble {

enum Profile : uint8_t { MESHTASTIC, NUS };
enum State : uint8_t { OFF, ADVERTISING, PAIRING, CONNECTED };

struct Settings {
  bool enabled = false;
  uint32_t pin = 0;  // 100000 … 999999
};
Settings& settings();
void loadSettings();  // NVS da app (MD_NVS_NS); cria um PIN aleatório na 1.ª vez
void saveSettings();
uint32_t newPin();
// PIN novo e esquecer os telemóveis emparelhados (terão de emparelhar outra vez).
void resetPairing();

bool begin(const char* deviceName, Profile p);  // liga o rádio BT e anuncia
void setEnabled(bool on);                       // em funcionamento (sem reiniciar)
State state();
void poll();  // no loop(): envios em espera, anúncio

// Entrada: ToRadio (Meshtastic) ou frame do Companion (NUS).
size_t read(uint8_t* out, size_t cap);
// Meshtastic: o loop vai enchendo a fila que a app lê em FromRadio.
bool fromRadioSpace();
void pushFromRadio(const uint8_t* buf, size_t len);
// O loop diz se ainda há coisas por pôr na fila: uma leitura que a apanhe vazia
// a meio da configuração espera um pouco em vez de responder "não há mais".
void setMore(bool more);
// NUS: um frame para a app (notify).
bool notifyFull();
bool notify(const uint8_t* buf, size_t len);

// Acontecimentos para o loop (cada um devolve true uma vez).
bool takeDisconnected();
bool takePairing();    // alguém começou a ligar: mostrar o PIN
bool takeConnected();  // emparelhado e cifrado
bool takeProbe();      // a app está calada há muito: mandar-lhe qualquer coisa
bool takeWrongPin();   // o PIN escrito no telemóvel não é o desta app
bool takeBadKey();     // o telemóvel tem outra chave: é preciso eliminá-lo e emparelhar de novo
void note(const char* text);  // acrescenta uma linha ao registo
bool takeNotSaved();   // a chave do telemóvel não coube na NVS
// A app disse que ia desligar: se não fechar a ligação, fechamos nós.
void bye();
// Uma linha do registo (ligações, cifra, motivos) para o cartão; false = não há mais.
bool takeLog(char* out, size_t cap);

}  // namespace ble
