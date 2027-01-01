// airguard.h — duty cycle obrigatório para todas as apps.
//
// Todas as emissões LoRa passam por LoRaRadio::transmit, que pergunta aqui
// antes de emitir: se o pacote não cabe no limite da última hora, não sai.
// Nenhuma app (nem a sua configuração) consegue passar por cima.
//
// O limite é o mais apertado entre o da app e o da banda ETSI da frequência
// (app/etsi.h); só a licença de radioamador dispensa o da banda.
//
// O tempo emitido fica guardado na NVS (comum a todas as apps do FieldDeck), por
// isso desligar, reiniciar ou mudar de app pelo Launcher não o apaga. A conta é
// uma só para todas as apps: o mesmo T-Deck nunca passa do limite.
//  · grava-se logo que haja 3 s por guardar, e de resto no máximo a cada minuto
//    (num corte de energia perdem-se no máximo uns 3 s);
//  · com hora de confiança (GPS, telemóvel, reinício sem corte) desconta-se o
//    tempo que passou desligado; sem ela conta tudo como recente, até a hora
//    ficar de confiança;
//  · enquanto houver tempo emitido na conta, regrava-se de 5 em 5 minutos mesmo
//    sem emitir: assim a conta também envelhece quando se reinicia sem hora.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "app/airledger.h"

namespace airguard {

void begin();                 // lê o que ficou guardado (uma vez; o rádio chama-o)
void setLimitPct(float pct);  // % por hora (100 = sem limite)
float limitPct();
uint32_t limitMs();           // UINT32_MAX sem limite
bool allows(uint32_t airMs);  // cabe agora?
void onTx(uint32_t airMs);    // emitiu
void refused();               // um pacote ficou de fora
bool held();                  // recusou há menos de 30 s, ou a hora está cheia
uint32_t usedMs();            // na última hora (também o que veio de antes)
uint32_t waitMs(uint32_t needMs);
void info(AirInfo& out, uint32_t biggestMs);  // para o ecrã
AirLedger& ledger();
void poll();                  // grava quando é preciso e acerta a idade com a hora
void flush();                 // grava já (antes de reiniciar)

}  // namespace airguard
