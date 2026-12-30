// micdsp.h — do microfone (16 kHz, dois canais) para o Codec2 (8 kHz, mono). Portátil: os testes usam-no.
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>

namespace audio {

inline int16_t clip16(float v) { return int16_t(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }

class MicDown {
 public:
  void reset() { *this = MicDown(); }
  // Um par de amostras (os dois microfones do ES7210) entra; de dois em dois pares sai uma amostra.
  bool feed(int16_t a, int16_t b, float gain, int16_t& out) {
    // Meia-banda de 11 coeficientes (corte a ~3,4 kHz) para passar de 16 para 8 kHz.
    static const float HB[11] = {0.0110f, 0, -0.0510f, 0, 0.2950f, 0.5000f, 0.2950f, 0, -0.0510f, 0, 0.0110f};
    const float x = float(a) + float(b);
    dc_ += (x - dc_) * 0.002f;  // tira a componente contínua
    memmove(hist_, hist_ + 1, sizeof(float) * 10);
    hist_[10] = x - dc_;
    odd_ = !odd_;
    if (odd_) return false;
    float y = 0;
    for (int t = 0; t < 11; t++) y += HB[t] * hist_[t];
    y *= gain;
    out = clip16(y);
    return true;
  }

 private:
  float hist_[11] = {}, dc_ = 0;
  bool odd_ = false;
};

// Voz mais clara para o Codec2 (8 kHz):
//  · corta abaixo de 150 Hz (ruído e proximidade)
//  · levanta até ~6 dB acima de ~1,2 kHz (consoantes)
//  · nivela o volume devagar (−6 a +12 dB), só quando há voz (12 dB acima do ruído de fundo, que
//    vai medindo); nas pausas baixa, para o ruído não encher o codec
//  · arredonda os picos em vez de os cortar
class VoiceTone {
 public:
  void reset() { *this = VoiceTone(); }
  int16_t feed(int16_t in) {
    const float x = in;
    const float h = 0.920066f * (x + x2_) + -1.840132f * x1_ - (-1.833733f) * y1_ - 0.846532f * y2_;
    x2_ = x1_;
    x1_ = x;
    y2_ = y1_;
    y1_ = h;
    lp_ += (h - lp_) * 0.6103f;
    const float t = h + 1.0f * (h - lp_);
    pow_ += (t * t - pow_) * 0.004f;  // ~30 ms
    if (++n_ > 400) {  // o filtro já assentou
      if (pow_ < noise_) noise_ += (pow_ - noise_) * 0.01f;
      else noise_ *= 1.00003f;  // sobe devagar (o dobro em ~3 s)
      if (noise_ < 100) noise_ = 100;
      if (noise_ > NOISE_MAX) noise_ = NOISE_MAX;  // uma vogal longa não passa por ruído
    }
    const bool voice = pow_ > GATE * GATE && pow_ > 16 * noise_;
    if (voice) {
      float want = TARGET / sqrtf(pow_);
      want = want > 4.0f ? 4.0f : want < 0.5f ? 0.5f : want;
      gain_ += (want - gain_) * (want < gain_ ? 0.01f : 0.0004f);  // desce em ~12 ms, sobe em ~300 ms
      hold_ = 1600;                                               // 200 ms: não corta o fim das palavras
    } else if (hold_) hold_--;
    const float open = hold_ ? 1.0f : 0.25f;
    gate_ += (open - gate_) * (open > gate_ ? 0.02f : 0.001f);
    float y = t * gain_ * gate_;
    const float a = fabsf(y);
    if (a > KNEE) y = copysignf(KNEE + (32767 - KNEE) * (1 - expf(-(a - KNEE) / (32767 - KNEE))), y);
    return clip16(y);
  }

 private:
  static constexpr float TARGET = 5000, GATE = 200, KNEE = 20000, NOISE_MAX = 200.0f * 200.0f;
  float x1_ = 0, x2_ = 0, y1_ = 0, y2_ = 0, lp_ = 0, pow_ = 0, gain_ = 1, noise_ = NOISE_MAX, gate_ = 1;
  int n_ = 0, hold_ = 0;
};

}  // namespace audio
