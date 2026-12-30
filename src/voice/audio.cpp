#include "voice/audio.h"

#include <Arduino.h>
#include <Wire.h>
#include <driver/i2s.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <math.h>
#include <string.h>

#include "board.h"
#include "es7210.h"
#include "voice/micdsp.h"

extern "C" {
#include "codec2.h"
}

// Microfone do T-Deck (LILYGO utilities.h)
#define PIN_MIC_MCLK 48
#define PIN_MIC_LRCK 21
#define PIN_MIC_SCK 47
#define PIN_MIC_DIN 14

namespace audio {
namespace {

constexpr i2s_port_t SPK = I2S_NUM_0;
constexpr i2s_port_t MIC = I2S_NUM_1;
constexpr int RATE_IN = 16000;   // o ES7210 não tem coeficientes para 8 kHz com MCLK 256×
constexpr int RATE_OUT = 16000;  // altifalante: 8 kHz do Codec2 com interpolação

struct PlayItem {
  uint8_t kind;  // 0 trama, 1 perdida, 2 bip
  uint8_t data[8];
};

QueueHandle_t g_recQ = nullptr, g_playQ = nullptr;
SemaphoreHandle_t g_codecLock = nullptr;
CODEC2* g_enc = nullptr;
CODEC2* g_dec = nullptr;
uint8_t g_mode = 5;
int g_spf = 320, g_bpf = 6;  // amostras e bytes por trama
volatile bool g_rec = false;
volatile bool g_playing = false;
#ifdef MIC_RAW
constexpr int RAW_PAIRS = 12 * RATE_IN;  // 12 s
int16_t* g_raw = nullptr;
volatile int g_rawN = 0;
#endif
volatile float g_micLevel = 0, g_playLevel = 0;
volatile uint8_t g_volume = 7, g_gain = 3;
bool g_ok = false, g_micOk = false;

void openCodec(uint8_t mode) {
  xSemaphoreTake(g_codecLock, portMAX_DELAY);
  if (g_enc) codec2_destroy(g_enc);
  if (g_dec) codec2_destroy(g_dec);
  g_enc = codec2_create(mode);
  g_dec = codec2_create(mode);
  if (g_enc) {
    g_spf = codec2_samples_per_frame(g_enc);
    g_bpf = codec2_bytes_per_frame(g_enc);
    codec2_set_lpc_post_filter(g_dec, 1, 0, 0.8f, 0.2f);
  }
  g_mode = mode;
  xSemaphoreGive(g_codecLock);
}

void recTask(void*) {
  static int16_t raw[512];  // pares (microfone 1, microfone 2)
  static int16_t pcm[320];
  static MicDown down;
  static VoiceTone tone;
  int n = 0;
  float peak = 0;
  for (;;) {
    if (!g_rec) {
      n = 0;
      down.reset();
      tone.reset();
      g_micLevel *= 0.8f;
      vTaskDelay(pdMS_TO_TICKS(10));
      continue;
    }
    size_t got = 0;
    i2s_read(MIC, raw, sizeof(raw), &got, pdMS_TO_TICKS(50));
    const int k = int(got / 4);
#ifdef MIC_RAW
    if (g_raw && g_rawN + k <= RAW_PAIRS) {
      memcpy(g_raw + 2 * g_rawN, raw, size_t(k) * 4);
      g_rawN = g_rawN + k;
    }
#endif
    const float gain = float(1 << g_gain);
    for (int i = 0; i < k; i++) {
      int16_t y;
      if (!down.feed(raw[2 * i], raw[2 * i + 1], gain, y)) continue;
      y = tone.feed(y);
      const float a = fabsf(y) / 32768.0f;
      if (a > peak) peak = a;
      pcm[n++] = y;
      if (n >= g_spf) {
        n = 0;
        uint8_t frame[8];
        xSemaphoreTake(g_codecLock, portMAX_DELAY);
        if (g_enc) codec2_encode(g_enc, frame, pcm);
        xSemaphoreGive(g_codecLock);
        if (g_rec) xQueueSend(g_recQ, frame, 0);
        g_micLevel = g_micLevel * 0.5f + peak * 0.5f;
        peak = 0;
      }
    }
  }
}

void writeStereo(const int16_t* mono8k, int n, float vol) {
  // 8 → 16 kHz por interpolação linear, estéreo (o MAX98357A soma os dois)
  static int16_t out[2 * 2 * 160];
  static int16_t last = 0;
  for (int done = 0; done < n;) {
    const int k = n - done > 160 ? 160 : n - done;
    for (int i = 0; i < k; i++) {
      const int16_t s = clip16(mono8k[done + i] * vol);  // no volume máximo (×1,6) dava a volta
      const int16_t mid = int16_t((int(last) + s) / 2);
      out[4 * i] = out[4 * i + 1] = mid;
      out[4 * i + 2] = out[4 * i + 3] = s;
      last = s;
    }
    size_t w;
    i2s_write(SPK, out, size_t(k) * 8, &w, portMAX_DELAY);
    done += k;
  }
}

void tone(uint16_t hz, uint16_t ms, float vol) {
  static int16_t buf[160];
  const int total = 8000 * ms / 1000;
  const float step = 2.0f * float(M_PI) * hz / 8000.0f;
  float ph = 0;
  for (int done = 0; done < total;) {
    const int k = total - done > 160 ? 160 : total - done;
    for (int i = 0; i < k; i++) {
      const int s = done + i;
      float env = 1;
      if (s < 32) env = s / 32.0f;
      else if (total - s < 32) env = (total - s) / 32.0f;
      buf[i] = hz ? int16_t(sinf(ph) * 9000 * env) : 0;
      ph += step;
    }
    writeStereo(buf, k, vol);
    done += k;
  }
}

void playTask(void*) {
  static int16_t pcm[320];
  bool on = false;
  for (;;) {
    PlayItem it;
    if (xQueueReceive(g_playQ, &it, pdMS_TO_TICKS(on ? 120 : 1000)) != pdTRUE) {
      if (on) {  // fila vazia: desliga o relógio (o amplificador cala-se, não chia)
        i2s_zero_dma_buffer(SPK);
        i2s_stop(SPK);
        on = false;
      }
      g_playing = false;
      g_playLevel = 0;
      continue;
    }
    g_playing = true;
    if (!on) {
      i2s_start(SPK);
      on = true;
    }
    const float v = g_volume / 10.0f;
    const float vol = v * v * 1.6f;
    if (it.kind == 2) {
      switch (it.data[0]) {
        case BEEP_START: tone(1200, 60, vol); break;
        case BEEP_ROGER: tone(1500, 70, vol); tone(0, 30, vol); tone(1000, 90, vol); break;
        case BEEP_ERROR: tone(400, 120, vol); tone(0, 40, vol); tone(300, 160, vol); break;
        case BEEP_RX: tone(900, 50, vol); break;
      }
      continue;
    }
    int n = g_spf;
    if (it.kind == 0) {
      xSemaphoreTake(g_codecLock, portMAX_DELAY);
      if (g_dec) codec2_decode(g_dec, pcm, it.data);
      xSemaphoreGive(g_codecLock);
    } else {
      // perdida: a última trama a desvanecer (soa melhor do que um corte seco)
      for (int i = 0; i < n; i++) pcm[i] = int16_t(pcm[i] * 0.35f);
    }
    float peak = 0;
    for (int i = 0; i < n; i++) {
      const float a = fabsf(pcm[i]) / 32768.0f;
      if (a > peak) peak = a;
    }
    g_playLevel = g_playLevel * 0.4f + peak * 0.6f;
    writeStereo(pcm, n, vol);
  }
}

bool micBegin() {
  Wire.beginTransmission(ES7210_ADDR);
  if (Wire.endTransmission() != 0) return false;
  audio_hal_codec_config_t cfg = {};
  cfg.adc_input = AUDIO_HAL_ADC_INPUT_ALL;
  cfg.codec_mode = AUDIO_HAL_CODEC_MODE_ENCODE;
  cfg.i2s_iface.mode = AUDIO_HAL_MODE_SLAVE;
  cfg.i2s_iface.fmt = AUDIO_HAL_I2S_NORMAL;
  cfg.i2s_iface.samples = AUDIO_HAL_16K_SAMPLES;
  cfg.i2s_iface.bits = AUDIO_HAL_BIT_LENGTH_16BITS;
  uint32_t r = ESP_OK;
  r |= es7210_adc_init(&Wire, &cfg);
  r |= es7210_adc_config_i2s(cfg.codec_mode, &cfg.i2s_iface);
  r |= es7210_adc_set_gain((es7210_input_mics_t)(ES7210_INPUT_MIC1 | ES7210_INPUT_MIC2), (es7210_gain_value_t)GAIN_24DB);
  r |= es7210_adc_ctrl_state(cfg.codec_mode, AUDIO_HAL_CTRL_START);
  // No T-Deck, SDOUT1 (MIC1/2) e SDOUT2 (MIC3/4) juntam-se no mesmo fio (R7 e R8 no esquema). Com as
  // duas ligadas, cada bit lido é o E lógico dos dois sinais e a voz fica desfeita: SDOUT2 em alta
  // impedância (bit 5; os bits 1:0 a zero mantêm MIC1/2 em SDOUT1).
  Wire.beginTransmission(ES7210_ADDR);
  Wire.write(uint8_t(ES7210_SDP_INTERFACE2_REG12));
  Wire.write(uint8_t(0x20));
  if (Wire.endTransmission() != 0) return false;
  i2s_config_t ic = {};
  ic.mode = i2s_mode_t(I2S_MODE_MASTER | I2S_MODE_RX);
  ic.sample_rate = RATE_IN;
  ic.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  // Dois canais intercalados. (ALL_LEFT também entrega dois; lidos como mono, a voz saía a
  // metade da velocidade e uma oitava abaixo.)
  ic.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  ic.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  ic.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
  ic.dma_buf_count = 8;
  ic.dma_buf_len = 64;
  ic.mclk_multiple = I2S_MCLK_MULTIPLE_256;
  ic.bits_per_chan = I2S_BITS_PER_CHAN_16BIT;
  if (i2s_driver_install(MIC, &ic, 0, nullptr) != ESP_OK) return false;
  i2s_pin_config_t pins = {};
  pins.mck_io_num = PIN_MIC_MCLK;
  pins.bck_io_num = PIN_MIC_SCK;
  pins.ws_io_num = PIN_MIC_LRCK;
  pins.data_out_num = I2S_PIN_NO_CHANGE;
  pins.data_in_num = PIN_MIC_DIN;
  if (i2s_set_pin(MIC, &pins) != ESP_OK) return false;
  i2s_zero_dma_buffer(MIC);
  return r == ESP_OK;
}

bool spkBegin() {
  i2s_config_t cfg = {};
  cfg.mode = i2s_mode_t(I2S_MODE_MASTER | I2S_MODE_TX);
  cfg.sample_rate = RATE_OUT;
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.dma_buf_count = 6;
  cfg.dma_buf_len = 160;
  cfg.tx_desc_auto_clear = true;
  if (i2s_driver_install(SPK, &cfg, 0, nullptr) != ESP_OK) return false;
  i2s_pin_config_t pins = {};
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
  pins.bck_io_num = PIN_I2S_BCK;
  pins.ws_io_num = PIN_I2S_WS;
  pins.data_out_num = PIN_I2S_DOUT;
  pins.data_in_num = I2S_PIN_NO_CHANGE;
  if (i2s_set_pin(SPK, &pins) != ESP_OK) return false;
  i2s_zero_dma_buffer(SPK);
  i2s_stop(SPK);
  return true;
}

}  // namespace

bool begin(uint8_t mode) {
  g_codecLock = xSemaphoreCreateMutex();
  g_recQ = xQueueCreate(64, 8);  // 64 tramas: 1,3–2,6 s de folga se a emissão atrasar o ciclo
  g_playQ = xQueueCreate(12, sizeof(PlayItem));
#ifdef MIC_RAW
  g_raw = static_cast<int16_t*>(heap_caps_malloc(size_t(RAW_PAIRS) * 4, MALLOC_CAP_SPIRAM));
#endif
  openCodec(mode);
  g_micOk = micBegin();
  const bool spk = spkBegin();
  // As duas no núcleo 0 (o ciclo da interface e o rádio ficam no 1). O Codec2 tem vetores
  // grandes na pilha: descodificar gasta até ~17,5 KB (1200, 1300 e 1600) e codificar até ~16 KB (700C).
  // Com 16 KB, o T-Deck reiniciava ao tocar a primeira fala.
  const bool rec = xTaskCreatePinnedToCore(recTask, "vrec", 20480, nullptr, 5, nullptr, 0) == pdPASS;
  const bool play = xTaskCreatePinnedToCore(playTask, "vplay", 24576, nullptr, 4, nullptr, 0) == pdPASS;
  g_micOk = g_micOk && rec;
  g_ok = spk && play && g_enc && g_dec;
  return g_ok;
}

bool micOk() { return g_micOk; }

void setMode(uint8_t mode) {
  if (mode == g_mode || g_rec || g_playing) return;
  openCodec(mode);
}

void setVolume(uint8_t v) { g_volume = v < 1 ? 1 : v > 10 ? 10 : v; }
void setMicGain(uint8_t g) { g_gain = g > 6 ? 6 : g; }

void recStart() {
  if (!g_micOk) return;
  xQueueReset(g_recQ);
  i2s_zero_dma_buffer(MIC);
#ifdef MIC_RAW
  g_rawN = 0;
#endif
  g_rec = true;
}
void recStop() { g_rec = false; }
bool recFrame(uint8_t* out) { return g_recQ && xQueueReceive(g_recQ, out, 0) == pdTRUE; }
#ifdef MIC_RAW
const int16_t* rawData(int& pairs) {
  pairs = g_raw ? g_rawN : 0;
  return g_raw;
}
#endif
float micLevel() { return g_micLevel; }

int playRoom() { return g_playQ ? int(uxQueueSpacesAvailable(g_playQ)) : 0; }
void playFrame(const uint8_t* frame) {
  PlayItem it;
  it.kind = 0;
  memcpy(it.data, frame, g_bpf);
  xQueueSend(g_playQ, &it, 0);
}
void playGap() {
  PlayItem it;
  it.kind = 1;
  xQueueSend(g_playQ, &it, 0);
}
bool playIdle() { return !g_playing && (!g_playQ || uxQueueMessagesWaiting(g_playQ) == 0); }
float playLevel() { return g_playLevel; }
void playStop() {
  if (g_playQ) xQueueReset(g_playQ);
}
void beep(Beep b) {
  if (!g_playQ) return;
  PlayItem it;
  it.kind = 2;
  it.data[0] = b;
  xQueueSend(g_playQ, &it, 0);
}

}  // namespace audio
