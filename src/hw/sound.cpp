#include "hw/sound.h"

#include <Arduino.h>
#include <Preferences.h>
#include <driver/i2s.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <math.h>

#include "app/appinfo.h"
#include "board.h"

namespace sound {
namespace {

constexpr i2s_port_t PORT = I2S_NUM_0;
constexpr int RATE = 16000;
constexpr int CHUNK = 128;  // tramas estéreo por escrita

struct Note {
  uint16_t hz;  // 0 = pausa
  uint16_t ms;
};
// Duas notas para os canais; três a subir para as diretas (dá para distinguir
// sem olhar para o ecrã).
const Note MEL_CHANNEL[] = {{1319, 70}, {0, 35}, {1760, 90}, {0, 0}};
const Note MEL_DM[] = {{988, 75}, {0, 30}, {1319, 75}, {0, 30}, {1976, 130}, {0, 0}};
const Note MEL_OK[] = {{2093, 45}, {0, 0}};                    // um "tic" agudo
const Note MEL_FAIL[] = {{392, 90}, {0, 40}, {330, 120}, {0, 0}};  // dois graves a descer

Settings g_settings;
QueueHandle_t g_queue = nullptr;
bool g_ok = false;
constexpr uint8_t SEQ = 0xFE;     // na fila: tocar g_seq
constexpr int SEQ_CAP = 640;
Note g_seq[SEQ_CAP];
volatile int g_seqN = 0;
volatile bool g_abort = false;
volatile bool g_busy = false;

void writeNote(const Note& n, float amp) {
  static int16_t buf[CHUNK * 2];
  const int total = RATE * n.ms / 1000;
  const int ramp = RATE * 4 / 1000;  // 4 ms de subida e descida: sem estalidos
  const float step = 2.0f * float(M_PI) * n.hz / RATE;
  float ph = 0;
  for (int done = 0; done < total;) {
    const int k = min(CHUNK, total - done);
    for (int i = 0; i < k; i++) {
      const int s = done + i;
      float env = 1.0f;
      if (s < ramp) env = float(s) / ramp;
      else if (total - s < ramp) env = float(total - s) / ramp;
      const int16_t v = n.hz ? int16_t(sinf(ph) * amp * env) : 0;
      ph += step;
      if (ph > 2 * float(M_PI)) ph -= 2 * float(M_PI);
      buf[2 * i] = buf[2 * i + 1] = v;
    }
    size_t w;
    i2s_write(PORT, buf, size_t(k) * 4, &w, portMAX_DELAY);
    done += k;
  }
}

void task(void*) {
  uint8_t t;
  for (;;) {
    if (xQueueReceive(g_queue, &t, portMAX_DELAY) != pdTRUE) continue;
    g_busy = true;
    if (t == SEQ) {
      const float v = g_settings.volume / 10.0f;
      i2s_start(PORT);
      for (int i = 0; i < g_seqN && !g_abort; i++) writeNote(g_seq[i], 16000.0f * v * v);
      writeNote({0, 20}, 0);
      i2s_zero_dma_buffer(PORT);
      i2s_stop(PORT);
      g_busy = false;
      continue;
    }
    const Note* mel = t == TONE_DM ? MEL_DM : t == TONE_OK ? MEL_OK : t == TONE_FAIL ? MEL_FAIL : MEL_CHANNEL;
    const float v = g_settings.volume / 10.0f;
    const float amp = 16000.0f * v * v;  // o ouvido é logarítmico
    i2s_start(PORT);
    for (const Note* n = mel; n->ms; n++) writeNote(*n, amp);
    writeNote({0, 30}, 0);
    i2s_zero_dma_buffer(PORT);
    i2s_stop(PORT);  // sem relógio o amplificador desliga-se (não chia)
    g_busy = false;
  }
}

}  // namespace

Settings& settings() { return g_settings; }

void loadSettings() {
  Preferences p;
  if (!p.begin(MD_NVS_NS, true)) return;
  g_settings.on = p.getBool("snd_on", true);
  g_settings.volume = p.getUChar("snd_vol", 6);
  g_settings.dm = p.getBool("snd_dm", true);
  g_settings.room = p.getBool("snd_room", true);
  // "snd_ch" (8 bits) era o das versões com 8 canais: os novos ficam com som
  if (p.isKey("snd_ch32")) g_settings.channels = p.getUInt("snd_ch32", 0xFFFFFFFF);
  else g_settings.channels = 0xFFFFFF00u | p.getUChar("snd_ch", 0xFF);
  p.end();
  if (g_settings.volume < 1 || g_settings.volume > 10) g_settings.volume = 6;
}

void saveSettings() {
  Preferences p;
  if (!p.begin(MD_NVS_NS, false)) return;
  p.putBool("snd_on", g_settings.on);
  p.putUChar("snd_vol", g_settings.volume);
  p.putBool("snd_dm", g_settings.dm);
  p.putBool("snd_room", g_settings.room);
  p.putUInt("snd_ch32", g_settings.channels);
  p.end();
}

bool begin() {
  i2s_config_t cfg = {};
  cfg.mode = i2s_mode_t(I2S_MODE_MASTER | I2S_MODE_TX);
  cfg.sample_rate = RATE;
  cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  cfg.dma_buf_count = 4;
  cfg.dma_buf_len = CHUNK;
  cfg.tx_desc_auto_clear = true;
  if (i2s_driver_install(PORT, &cfg, 0, nullptr) != ESP_OK) return false;
  i2s_pin_config_t pins = {};
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
  pins.bck_io_num = PIN_I2S_BCK;
  pins.ws_io_num = PIN_I2S_WS;
  pins.data_out_num = PIN_I2S_DOUT;
  pins.data_in_num = I2S_PIN_NO_CHANGE;
  if (i2s_set_pin(PORT, &pins) != ESP_OK) return false;
  i2s_zero_dma_buffer(PORT);
  i2s_stop(PORT);
  g_queue = xQueueCreate(4, 1);
  g_ok = g_queue && xTaskCreatePinnedToCore(task, "sound", 3072, nullptr, 2, nullptr, 0) == pdPASS;
  return g_ok;
}

void stop() {
  if (!g_ok) return;
  g_abort = true;
  xQueueReset(g_queue);
  for (int i = 0; i < 50 && g_busy; i++) delay(2);  // acaba a nota que está a tocar
  g_abort = false;
}

bool busy() { return g_busy || (g_ok && uxQueueMessagesWaiting(g_queue)); }

void playSequence(const Beep* seq, int n) {
  if (!g_ok) return;
  stop();
  if (n > SEQ_CAP) n = SEQ_CAP;
  for (int i = 0; i < n; i++) g_seq[i] = Note{seq[i].hz, seq[i].ms};
  g_seqN = n;
  uint8_t v = SEQ;
  xQueueSend(g_queue, &v, 0);
}

void play(Tone t) {
  if (!g_ok || (t != TONE_TEST && !g_settings.on)) return;
  uint8_t v = t;
  xQueueSend(g_queue, &v, 0);
}

}  // namespace sound
