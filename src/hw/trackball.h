// trackball.h — filtro dos impulsos do trackball (portátil, testado no PC).
//
// O rolo do T-Deck dá impulsos nos quatro sentidos e, ao rolar na vertical,
// escapam quase sempre alguns na horizontal (e vice-versa). Sem filtro isso
// muda de separador a meio de uma lista. Regras:
//  · um passo pede vários impulsos (mais na horizontal, que muda de separador);
//  · impulsos soltos esquecem-se ao fim de IDLE_MS;
//  · enquanto se roda num eixo, o outro precisa de CROSS vezes mais impulsos,
//    e o que se juntou no outro eixo deita-se fora a cada passo dado.
#pragma once
#include <stdint.h>

#include "hw/input.h"

class TrackballFilter {
 public:
  static constexpr int16_t STEP_V = 3;      // impulsos por passo ↑↓
  static constexpr int16_t STEP_H = 4;      // impulsos por passo ←→
  static constexpr int16_t CROSS = 3;       // multiplicador para o outro eixo
  static constexpr uint32_t LOCK_MS = 350;  // quanto dura a preferência pelo eixo em uso
  static constexpr uint32_t IDLE_MS = 400;  // impulsos sem continuação esquecem-se

  // Impulsos novos desde a última chamada (UP, DOWN, LEFT, RIGHT).
  void add(const int16_t pulses[4], uint32_t now) {
    for (int i = 0; i < 4; i++) {
      if (!pulses[i]) continue;
      if (now - last_[i] > IDLE_MS) acc_[i] = 0;
      acc_[i] = int16_t(acc_[i] + pulses[i]);
      last_[i] = now;
    }
  }

  InputKind next(uint32_t now) {
    static const InputKind KIND[4] = {IN_UP, IN_DOWN, IN_LEFT, IN_RIGHT};
    for (int i = 0; i < 4; i++)
      if (acc_[i] && now - last_[i] > IDLE_MS) acc_[i] = 0;
    const bool locked = lockMs_ && now - lockMs_ < LOCK_MS;
    for (int i = 0; i < 4; i++) {
      const int axis = i < 2 ? 0 : 1;
      int16_t need = axis == 0 ? STEP_V : STEP_H;
      if (locked && axis != axis_) need = int16_t(need * CROSS);
      if (acc_[i] < need) continue;
      acc_[i] = int16_t(acc_[i] - need);
      acc_[i ^ 1] = 0;  // o sentido oposto do mesmo eixo
      const int o = axis == 0 ? 2 : 0;  // o outro eixo: deita fora
      acc_[o] = acc_[o + 1] = 0;
      axis_ = axis;
      lockMs_ = now ? now : 1;
      return KIND[i];
    }
    return IN_NONE;
  }

 private:
  int16_t acc_[4] = {0, 0, 0, 0};
  uint32_t last_[4] = {0, 0, 0, 0};
  int axis_ = 0;
  uint32_t lockMs_ = 0;
};
