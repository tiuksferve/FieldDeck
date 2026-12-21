// gesture.h — gestos a partir das leituras do ecrã tátil (portátil, testado no PC).
//
// Toque, duplo toque, toque longo, arrastar (com deltas), fim de arrasto
// (deslize) e pinça com dois dedos. Quem usa decide o que cada gesto faz.
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdlib.h>

enum GestureKind : uint8_t { G_TAP, G_DOUBLE_TAP, G_LONG, G_DRAG, G_SWIPE, G_PINCH };

struct Gesture {
  GestureKind kind;
  int16_t x = 0, y = 0;    // TAP/LONG: onde; DRAG/SWIPE: onde começou
  int16_t dx = 0, dy = 0;  // DRAG: desde a leitura anterior; SWIPE: total
  float scale = 1;         // PINCH: distância entre os dedos / a anterior
};

class GestureDetector {
 public:
  static constexpr int SLOP = 10;           // px até contar como arrasto
  static constexpr uint32_t LONG_MS = 600;
  static constexpr uint32_t DOUBLE_MS = 350;
  static constexpr int DOUBLE_PX = 30;

  // Uma leitura (n = dedos, 0 = levantou). emit(const Gesture&) por cada gesto.
  template <typename F>
  void feed(uint32_t now, uint8_t n, const int16_t* xs, const int16_t* ys, F&& emit) {
    if (n == 0) {
      release(now, emit);
      return;
    }
    if (n >= 2) {
      const float d = hypotf(float(xs[1] - xs[0]), float(ys[1] - ys[0]));
      if (state_ != PINCH) {
        state_ = PINCH;
        lastDist_ = d;
        return;
      }
      if (lastDist_ > 1 && fabsf(d / lastDist_ - 1) > 0.03f) {
        Gesture g{G_PINCH};
        g.x = int16_t((xs[0] + xs[1]) / 2);
        g.y = int16_t((ys[0] + ys[1]) / 2);
        g.scale = d / lastDist_;
        lastDist_ = d;
        emit(g);
      }
      return;
    }
    const int16_t x = xs[0], y = ys[0];
    switch (state_) {
      case IDLE:
        state_ = DOWN;
        sx_ = lx_ = x;
        sy_ = ly_ = y;
        downMs_ = now;
        break;
      case DOWN:
        if (abs(x - sx_) > SLOP || abs(y - sy_) > SLOP) {
          state_ = DRAG;
          Gesture g{G_DRAG};
          g.x = sx_;
          g.y = sy_;
          g.dx = int16_t(x - sx_);
          g.dy = int16_t(y - sy_);
          lx_ = x;
          ly_ = y;
          emit(g);
        } else {
          tick(now, emit);
        }
        break;
      case DRAG:
        if (x != lx_ || y != ly_) {
          Gesture g{G_DRAG};
          g.x = sx_;
          g.y = sy_;
          g.dx = int16_t(x - lx_);
          g.dy = int16_t(y - ly_);
          lx_ = x;
          ly_ = y;
          emit(g);
        }
        break;
      default: break;  // LONG_DONE / PINCH: espera que se levantem os dedos
    }
  }

  // Sem leituras novas (dedo parado): o toque longo sai pelo tempo.
  template <typename F>
  void tick(uint32_t now, F&& emit) {
    if (state_ == DOWN && now - downMs_ >= LONG_MS) {
      state_ = LONG_DONE;
      Gesture g{G_LONG};
      g.x = sx_;
      g.y = sy_;
      emit(g);
    }
  }

  bool active() const { return state_ != IDLE; }

 private:
  enum State : uint8_t { IDLE, DOWN, DRAG, LONG_DONE, PINCH };
  State state_ = IDLE;
  int16_t sx_ = 0, sy_ = 0, lx_ = 0, ly_ = 0;
  uint32_t downMs_ = 0, lastTapMs_ = 0;
  bool haveTap_ = false;  // há um toque simples que pode virar duplo
  int16_t tapX_ = -1000, tapY_ = -1000;
  float lastDist_ = 0;

  template <typename F>
  void release(uint32_t now, F&& emit) {
    if (state_ == DOWN) {
      const bool dbl =
          haveTap_ && now - lastTapMs_ < DOUBLE_MS && abs(sx_ - tapX_) < DOUBLE_PX && abs(sy_ - tapY_) < DOUBLE_PX;
      Gesture g{dbl ? G_DOUBLE_TAP : G_TAP};
      g.x = sx_;
      g.y = sy_;
      haveTap_ = !dbl;
      lastTapMs_ = now;
      tapX_ = sx_;
      tapY_ = sy_;
      emit(g);
    } else if (state_ == DRAG) {
      Gesture g{G_SWIPE};
      g.x = sx_;
      g.y = sy_;
      g.dx = int16_t(lx_ - sx_);
      g.dy = int16_t(ly_ - sy_);
      emit(g);
    }
    state_ = IDLE;
  }
};
