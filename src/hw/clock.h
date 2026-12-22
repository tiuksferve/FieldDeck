// clock.h — se a hora do sistema é de confiança.
//
// "Válida" (depois de 2023) não chega: sem GPS a app MeshCore usa a hora da
// compilação, e essa hora sobrevive a um reinício (também a troca de app pelo
// Launcher). De confiança é a do GPS ou a do telemóvel; a marca fica numa zona
// de memória que sobrevive ao reinício (não a um corte de energia).
#pragma once
#include <stdint.h>

namespace clk {

void begin();             // no arranque, antes de alguém mexer no relógio
void poll();              // marca quando o GPS acertar a hora
void markTrusted();       // o telemóvel deu a hora
bool trusted();
uint32_t trustedEpoch();  // 0 = ainda não se sabe

}  // namespace clk
