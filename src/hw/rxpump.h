// rxpump.h — recolher o rádio durante trabalho demorado.
//
// O SX1262 só guarda um pacote: se chegar outro antes de o lermos, o primeiro
// perde-se. Gravar no cartão ou desenhar mosaicos do mapa pode demorar
// centenas de ms, por isso esse código chama rxpump::run() pelo meio e a app
// liga aqui a função que tira o pacote do rádio para uma fila.
#pragma once

namespace rxpump {
inline void (*hook)() = nullptr;
inline void run() {
  if (hook) hook();
}
}  // namespace rxpump
