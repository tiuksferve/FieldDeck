// FieldDeck Voz — voz por LoRa entre T-Decks (protótipo).
//
// Segurar o trackball grava; o Codec2 comprime a voz (700–3200 bps) e cada
// ~1 s segue num pacote LoRa cifrado com AES-256-CCM (senha do grupo). Num
// canal rápido (SF7/250 kHz) ouve-se quase em direto; num lento chega como
// mensagem. O duty cycle europeu conta-se numa janela de uma hora.
//
// Cartão: /fielddeck/voz/AAAAMMDD-HHMMSS-nome.c2 (as falas; tocam no c2dec) e
// /fielddeck/voz/falas.csv (uma linha por fala: quem, posição, codec, sinal).
#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <esp_ota_ops.h>
#include <esp_random.h>
#include <sys/time.h>
#include <time.h>

#include "app/appinfo.h"
#include "app/platform.h"
#include "app/tz.h"
#include "board.h"
#include "hw/clock.h"
#include "hw/tilenet.h"
#include "hw/gps.h"
#include "hw/input.h"
#include "hw/power.h"
#include "hw/airguard.h"
#include "hw/radio.h"
#include "hw/storage.h"
#include "hw/touch.h"
#include "voice/audio.h"
#include "voice/engine.h"
#include "voice/ui_voice.h"
#include "voice/voice_config.h"
#include "codec2.h"

#define TR(pt, en) (vcfg::get().lang ? (en) : (pt))

SET_LOOP_TASK_STACK_SIZE(16 * 1024);

static constexpr uint8_t SYNC_WORD = 0x56;  // nem Meshtastic (0x2B), nem MeshCore (0x12), nem LoRaWAN (0x34)

// ── relógio ─────────────────────────────────────────────────────────────────
static bool clockValid() { return time(nullptr) > 1700000000; }
uint32_t platform::millis32() { return millis(); }
uint32_t platform::epoch() { return clockValid() ? uint32_t(time(nullptr)) : 0; }
uint32_t platform::random32() { return esp_random(); }
int16_t platform::tzOffsetMin() {
  const vcfg::Config& c = vcfg::get();
  return tz::offsetMin(c.tzMin, c.euDst, epoch());
}

// ── estado ──────────────────────────────────────────────────────────────────
static LoRaRadio g_radio;
static voice::Store g_store;
static voice::Engine g_eng;
static voice::Key g_key;
static char g_keyPass[48] = "\x01";  // a senha de onde saiu g_key (\x01 = nenhuma ainda)
static int g_saved = 0;
static uint32_t g_lastPlaying = 0;

static bool send(const uint8_t* buf, size_t len) { return g_radio.transmit(buf, len); }
static bool channelBusy() { return g_radio.channelBusy(); }
static uint32_t nowMs() { return millis(); }
static uint32_t epochNow() { return platform::epoch(); }
// A nossa posição para os pacotes (só com fix e com menos de 2 min).
static bool myPosition(voice::Position& out) {
  const GpsState& g = gps::state();
  return g.fix && voice::makePosition(g.lat, g.lon, g.hasAlt, g.altM, g.fixAgeMs, out);
}

static LoRaParams loraParams() {
  const vcfg::Config& c = vcfg::get();
  LoRaParams p;
  p.freqMHz = vcfg::freqOf(c);
  p.bwKHz = vcfg::bwOf(c);
  p.sf = c.sf;
  p.cr = c.cr;
  p.syncWord = SYNC_WORD;
  p.preamble = 12;
  p.powerDbm = c.powerDbm;
  p.dutyPct = vcfg::dutyOf(c);                    // o rádio obriga a cumprir (hw/airguard)
  p.licensed = vcfg::profile(c.profile).ham;      // radioamador: sem o limite da banda ETSI
  return p;
}

// Rádio, codec, chave e identidade a partir das definições.
static void applyCfg() {
  vcfg::Config& c = vcfg::get();
  if (strcmp(g_keyPass, c.pass)) {  // PBKDF2: só quando a senha muda (demora)
    voice::keyFromPassphrase(c.pass, g_key);
    snprintf(g_keyPass, sizeof(g_keyPass), "%s", c.pass);
  }
  voice::Settings s;
  vcfg::toEngine(c, s, g_key);
  g_eng.configure(s);
  audio::setMode(c.mode);
  audio::setVolume(c.volume);
  audio::setMicGain(c.micGain);
  g_radio.reconfigure(loraParams());
}

static void saveCfg() { vcfg::save(); }

// ── falas no cartão ─────────────────────────────────────────────────────────
// /fielddeck/voz/20261230-101502-Rui.<ext> (sem hora: sem-hora-<fluxo>-Rui.<ext>)
static void speechPath(const voice::Message& m, const char* ext, char* path, size_t cap) {
  const vcfg::Config& c = vcfg::get();
  char name[24] = "";
  size_t k = 0;
  const char* who = m.mine ? (c.name[0] ? c.name : "eu") : m.name[0] ? m.name : m.call;
  for (const char* p = who; *p && k + 1 < sizeof(name); p++)  // só letras e algarismos no nome do ficheiro
    if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '-') name[k++] = *p;
  name[k] = 0;
  const time_t t = m.epoch ? time_t(m.epoch) : 0;
  struct tm tmv;
  gmtime_r(&t, &tmv);
  if (m.epoch)
    snprintf(path, cap, MD_SD_DIR "/%04d%02d%02d-%02d%02d%02d-%s.%s", tmv.tm_year + 1900, tmv.tm_mon + 1, tmv.tm_mday,
             tmv.tm_hour, tmv.tm_min, tmv.tm_sec, name[0] ? name : "voz", ext);
  else snprintf(path, cap, MD_SD_DIR "/sem-hora-%08X-%s.%s", unsigned(m.stream), name[0] ? name : "voz", ext);
}

static void onFinished(const voice::Message& m) {
  const vcfg::Config& c = vcfg::get();
  if (!c.saveSd || !storage::ok() || !m.frames) return;
  const voice::Codec* cd = voice::codecById(m.mode);
  const char* who = m.mine ? (c.name[0] ? c.name : "eu") : m.name[0] ? m.name : m.call;
  char path[96];
  speechPath(m, "c2", path, sizeof(path));
  if (!storage::writeBegin(path)) return;
  uint8_t h[voice::C2_HEADER];
  voice::c2Header(m.mode, h);
  bool ok = storage::writeChunk(h, sizeof(h));
  static uint8_t zero[8];
  const uint8_t* prev = zero;
  for (int i = 0; i < m.frames && ok; i++) {
    const uint8_t* f = m.has(i) ? m.data + size_t(i) * cd->bytes() : prev;  // perdida: repete a anterior
    ok = storage::writeChunk(f, cd->bytes());
    prev = f;
  }
  if (!(storage::writeEnd(ok) && ok)) return;
  g_saved++;
  // falas.csv: uma linha por fala, com a posição de quem falou (vazia se não veio)
  char line[200], pos[64] = ",,";
  if (m.hasPos) {
    if (m.pos.hasAlt()) snprintf(pos, sizeof(pos), "%.7f,%.7f,%d", m.pos.lat(), m.pos.lon(), int(m.pos.altM));
    else snprintf(pos, sizeof(pos), "%.7f,%.7f,", m.pos.lat(), m.pos.lon());
  }
  char quem[48];  // sem vírgulas nem aspas (CSV)
  snprintf(quem, sizeof(quem), "%s", who);
  for (char* p = quem; *p; p++)
    if (*p == ',' || *p == '"') *p = ' ';
  snprintf(line, sizeof(line), "%s,%s,%s,%s,%s,%d,%.1f", strrchr(path, '/') + 1, m.mine ? "enviada" : "recebida", quem, pos,
           voice::codecById(m.mode) ? voice::codecById(m.mode)->name : "?", m.mine ? 0 : int(m.rssi), m.mine ? 0.0 : double(m.snr));
  storage::appendLine(MD_SD_DIR "/falas.csv", "ficheiro,sentido,quem,lat,lon,alt_m,codec,rssi_dbm,snr_db", line);
}

// ── favoritas: /fielddeck/voz/fav-NN.vfav, voltam à lista no arranque ───────
static uint8_t* g_favBuf = nullptr;
static uint8_t* favBuf() {
  if (!g_favBuf) g_favBuf = static_cast<uint8_t*>(heap_caps_malloc(voice::FAV_MAX_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  return g_favBuf;
}
static void favPath(int slot, char* out, size_t cap) { snprintf(out, cap, MD_SD_DIR "/fav-%02d.vfav", slot); }

static int setFav(uint32_t id, bool on) {
  voice::Message* m = g_store.byId(id);
  if (!m || !m->done) return -1;
  char path[48];
  if (!on) {
    if (m->favSlot >= 0 && storage::ok()) {
      favPath(m->favSlot, path, sizeof(path));
      storage::remove(path);
    }
    m->fav = false;
    m->favSlot = -1;
    g_store.touch();
    return 1;
  }
  if (m->fav) return 1;
  if (g_store.favCount() >= voice::MAX_FAVS) return 0;
  m->fav = true;
  g_store.touch();
  if (!storage::ok() || !favBuf()) return 2;
  bool used[voice::MAX_FAVS] = {};
  for (int i = 0; i < g_store.count(); i++) {
    const int8_t s = g_store.at(i)->favSlot;
    if (s >= 0 && s < voice::MAX_FAVS) used[s] = true;
  }
  int slot = 0;
  while (slot < voice::MAX_FAVS && used[slot]) slot++;
  const size_t n = voice::saveFav(*m, favBuf(), voice::FAV_MAX_BYTES);
  favPath(slot, path, sizeof(path));
  if (slot >= voice::MAX_FAVS || !n || !storage::writeFile(path, favBuf(), n)) return 2;
  m->favSlot = int8_t(slot);
  return 1;
}

static void loadFavs() {
  if (!storage::ok() || !favBuf()) return;
  struct E {
    uint32_t ep;
    int8_t slot;
  } e[voice::MAX_FAVS];
  int n = 0;
  char path[48];
  for (int s = 0; s < voice::MAX_FAVS; s++) {
    favPath(s, path, sizeof(path));
    if (!storage::exists(path)) continue;
    const size_t len = storage::readFile(path, favBuf(), voice::FAV_MAX_BYTES);
    uint32_t ep = 0;
    if (len && voice::favEpoch(favBuf(), len, ep)) e[n++] = {ep, int8_t(s)};
  }
  for (int i = 1; i < n; i++)  // da mais antiga para a mais recente (a lista põe a última em cima)
    for (int j = i; j > 0 && e[j].ep < e[j - 1].ep; j--) std::swap(e[j], e[j - 1]);
  for (int i = 0; i < n; i++) {
    favPath(e[i].slot, path, sizeof(path));
    const size_t len = storage::readFile(path, favBuf(), voice::FAV_MAX_BYTES);
    if (len) g_eng.loadFav(favBuf(), len, e[i].slot);
  }
}

// ── exportar em WAV (8 kHz, 16 bits, mono) ──────────────────────────────────
// O Codec2 descodifica numa tarefa à parte para a PSRAM; o ficheiro escreve-se
// aqui no ciclo principal, aos bocados (o cartão só é usado daqui).
enum : int { EX_IDLE, EX_DECODE, EX_WRITE };
static volatile int g_exState = EX_IDLE, g_exPct = 0;
static uint8_t* g_exIn = nullptr;   // tramas e mapa das que chegaram (cópia: a fala pode sair da lista)
static int16_t* g_exPcm = nullptr;
static uint8_t g_exMode = 0;
static uint16_t g_exFrames = 0;
static size_t g_exSamples = 0, g_exDone = 0;
static char g_exPath[96];

static void exportTask(void*) {
  CODEC2* c2 = codec2_create(g_exMode);
  if (c2) {
    codec2_set_lpc_post_filter(c2, 1, 0, 0.8f, 0.2f);  // como ao tocar
    const int spf = codec2_samples_per_frame(c2), bpf = codec2_bytes_per_frame(c2);
    const uint8_t* have = g_exIn + size_t(g_exFrames) * bpf;
    for (int i = 0; i < g_exFrames; i++) {
      int16_t* out = g_exPcm + size_t(i) * spf;
      if ((have[i >> 3] >> (i & 7)) & 1) codec2_decode(c2, out, g_exIn + size_t(i) * bpf);
      else if (i) for (int k = 0; k < spf; k++) out[k] = int16_t(out[k - spf] * 0.35f);  // perdida: a anterior a desvanecer
      else memset(out, 0, size_t(spf) * 2);
      g_exPct = 80 * (i + 1) / g_exFrames;
    }
    codec2_destroy(c2);
  }
  g_exDone = 0;
  g_exState = c2 ? EX_WRITE : EX_IDLE;
  vTaskDelete(nullptr);
}

static bool exportWav(uint32_t id) {
  const voice::Message* m = g_store.byId(id);
  const voice::Codec* cd = m ? voice::codecById(m->mode) : nullptr;
  if (g_exState != EX_IDLE || !m || !cd || !m->frames || !m->done || !storage::ok()) return false;
  const int spf = cd->ms * 8;  // 8 kHz
  g_exMode = m->mode;
  g_exFrames = m->frames;
  g_exSamples = size_t(m->frames) * spf;
  const size_t fb = size_t(m->frames) * cd->bytes(), hb = (size_t(m->frames) + 7) / 8;
  g_exIn = static_cast<uint8_t*>(heap_caps_malloc(fb + hb, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  g_exPcm = static_cast<int16_t*>(heap_caps_malloc(g_exSamples * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!g_exIn || !g_exPcm) {
    free(g_exIn);
    free(g_exPcm);
    g_exIn = nullptr;
    g_exPcm = nullptr;
    return false;
  }
  memcpy(g_exIn, m->data, fb);
  memcpy(g_exIn + fb, m->have, hb);
  speechPath(*m, "wav", g_exPath, sizeof(g_exPath));
  g_exPct = 0;
  g_exState = EX_DECODE;
  if (xTaskCreatePinnedToCore(exportTask, "vwav", 24576, nullptr, 1, nullptr, 0) != pdPASS) {
    g_exState = EX_IDLE;
    free(g_exIn);
    free(g_exPcm);
    g_exIn = nullptr;
    g_exPcm = nullptr;
    return false;
  }
  return true;
}

static int exportPct() { return g_exState == EX_IDLE ? -1 : g_exPct; }

static void exportPoll() {
  if (g_exState != EX_WRITE) return;
  const size_t bytes = g_exSamples * 2;
  bool ok = true;
  if (!g_exDone) {
    const uint32_t riff = uint32_t(bytes) + 36, fmt = 16, rate = 8000, bps = 16000, data = uint32_t(bytes);
    const uint16_t pcm = 1, ch = 1, align = 2, bits = 16;
    uint8_t h[44];
    memcpy(h, "RIFF", 4); memcpy(h + 4, &riff, 4); memcpy(h + 8, "WAVEfmt ", 8); memcpy(h + 16, &fmt, 4);
    memcpy(h + 20, &pcm, 2); memcpy(h + 22, &ch, 2); memcpy(h + 24, &rate, 4); memcpy(h + 28, &bps, 4);
    memcpy(h + 32, &align, 2); memcpy(h + 34, &bits, 2); memcpy(h + 36, "data", 4); memcpy(h + 40, &data, 4);
    ok = storage::writeBegin(g_exPath) && storage::writeChunk(h, sizeof(h));
  }
  // 32 KB por volta: a interface continua a responder
  const size_t n = bytes - g_exDone < 32768 ? bytes - g_exDone : 32768;
  if (ok && n) ok = storage::writeChunk(reinterpret_cast<const uint8_t*>(g_exPcm) + g_exDone, n);
  g_exDone += n;
  g_exPct = 80 + int(20 * g_exDone / (bytes ? bytes : 1));
  if (ok && g_exDone < bytes) return;
  ok = storage::writeEnd(ok) && ok;
  free(g_exIn);
  free(g_exPcm);
  g_exIn = nullptr;
  g_exPcm = nullptr;
  g_exState = EX_IDLE;
  char t[96];
  if (ok) snprintf(t, sizeof(t), TR("Exportada: %s", "Exported: %s"), strrchr(g_exPath, '/') + 1);
  else snprintf(t, sizeof(t), "%s", TR("N\xC3\xA3o deu para escrever no cart\xC3\xA3o", "Could not write to the SD card"));
  ui::toast(t);
}

static int clearMsgs() {
  int n = 0;
  for (int i = g_store.count() - 1; i >= 0; i--) {
    const voice::Message* m = g_store.at(i);
    if (m->fav || !m->done) continue;
    if (g_eng.playingId() == m->id) {
      g_eng.stopPlay();
      audio::playStop();
    }
    g_store.remove(m->id);
    n++;
  }
  return n;
}

#ifdef MIC_RAW
// Diagnóstico: o som do microfone tal como chegou, antes do tratamento e do Codec2.
static void saveRaw() {
  int n = 0;
  const uint8_t* d = reinterpret_cast<const uint8_t*>(audio::rawData(n));
  if (!n || !storage::ok()) return;
  const uint32_t bytes = uint32_t(n) * 4, riff = bytes + 36, fmt = 16, rate = 16000, bps = 64000;
  const uint16_t pcm = 1, ch = 2, align = 4, bits = 16;
  uint8_t h[44];
  memcpy(h, "RIFF", 4); memcpy(h + 4, &riff, 4); memcpy(h + 8, "WAVEfmt ", 8); memcpy(h + 16, &fmt, 4);
  memcpy(h + 20, &pcm, 2); memcpy(h + 22, &ch, 2); memcpy(h + 24, &rate, 4); memcpy(h + 28, &bps, 4);
  memcpy(h + 32, &align, 2); memcpy(h + 34, &bits, 2); memcpy(h + 36, "data", 4); memcpy(h + 40, &bytes, 4);
  if (!storage::writeBegin(MD_SD_DIR "/mic-bruto.wav")) return;
  bool ok = storage::writeChunk(h, sizeof(h));
  for (uint32_t o = 0; ok && o < bytes; o += 4096) ok = storage::writeChunk(d + o, bytes - o < 4096 ? bytes - o : 4096);
  storage::writeEnd(ok);
}
#endif

// ── ligações à interface ────────────────────────────────────────────────────
static bool talk(bool on) {
  if (!on) {
    audio::recStop();
    // as tramas que ainda estão na fila entram antes de fechar
    uint8_t f[8];
    while (audio::recFrame(f)) g_eng.talkFrame(f);
    g_eng.talkStop();
#ifdef MIC_RAW
    saveRaw();
#endif
    return true;
  }
  if (!g_eng.talkStart()) return false;
  audio::playStop();
  audio::recStart();
  return true;
}
static void play(uint32_t id) {
  audio::playStop();
  g_eng.play(id);
}
static void stopPlay() {
  g_eng.stopPlay();
  audio::playStop();
}
static void removeMsg(uint32_t id) {
  if (g_eng.playingId() == id) stopPlay();
  if (const voice::Message* m = g_store.byId(id))
    if (m->fav) setFav(id, false);  // o ficheiro da favorita também sai
  g_store.remove(id);
}
static float micLevel() { return audio::micLevel(); }
static float playLevel() { return audio::playLevel(); }
static bool micOk() { return audio::micOk(); }
static bool radioOk() { return g_radio.ok(); }
static bool sdOk() { return storage::ok(); }
static int savedCount() { return g_saved; }
static bool touchEnabled() { return touch::ok() && touch::enabled(); }

static void reboot() {
  storage::flush();
  delay(100);
  ESP.restart();
}

static bool rebootToLauncher() {
  const esp_partition_t* running = esp_ota_get_running_partition();
  const esp_partition_t* target =
      esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, nullptr);
  if (!target) target = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_TEST, nullptr);
  if (!target || target == running) return false;
  if (esp_ota_set_boot_partition(target) != ESP_OK) return false;
  reboot();
  return true;
}

// ── consola série ───────────────────────────────────────────────────────────
static void runCommand(char* line) {
  if (!strcmp(line, "info")) {
    const voice::Settings& s = g_eng.settings();
    char fp[12];
    voice::keyFingerprint(s.key, fp, sizeof(fp));
    Serial.printf("FieldDeck Voz %s  id %08X  %.3f MHz SF%u BW%.0f  Codec2 %s  %s  chave %s\n", FIELDDECK_VERSION,
                  unsigned(g_eng.selfId()), s.radio.freqMHz, s.radio.sf, s.radio.bwKHz, g_eng.codec().name,
                  s.enc ? "cifrado" : "sem cifra", fp);
    Serial.printf("micro %s  r\xC3\xA1" "dio %s  tempo real %s  no ar (1 h) %u ms de %u  mensagens %d\n",
                  audio::micOk() ? "ok" : "-", g_radio.ok() ? "ok" : "-", g_eng.realtimeLink() ? "sim" : "n\xC3\xA3o",
                  unsigned(g_eng.airLastHourMs()), unsigned(g_eng.airLimitMs()), g_store.count());
    const voice::Stats& st = g_eng.stats();
    Serial.printf("pacotes: enviados %u recebidos %u outro grupo %u falsos %u maus %u sem cifra %u\n", unsigned(st.txPackets),
                  unsigned(st.rxPackets), unsigned(st.rxOtherKey), unsigned(st.rxAuth), unsigned(st.rxBad), unsigned(st.rxClear));
  } else if (!strcmp(line, "beep")) {
    audio::beep(audio::BEEP_ROGER);
  } else if (!strcmp(line, "reboot")) {
    reboot();
  } else if (!strcmp(line, "launcher")) {
    if (!rebootToLauncher()) Serial.println("Launcher n\xC3\xA3o encontrado");
  } else {
    Serial.println("comandos: info | beep | reboot | launcher");
  }
}

static void serialConsole() {
  static char line[96];
  static size_t n = 0;
  while (Serial.available()) {
    char c = char(Serial.read());
    if (c == '\n' || c == '\r') {
      if (n) {
        line[n] = 0;
        runCommand(line);
        n = 0;
      }
    } else if (n < sizeof(line) - 1) {
      line[n++] = c;
    }
  }
}

static void onRx(const uint8_t* buf, size_t len, float snr, int16_t rssi) { g_eng.onPacket(buf, len, snr, rssi); }

// ── arranque ────────────────────────────────────────────────────────────────
void setup() {
  pinMode(PIN_POWER_ON, OUTPUT);
  digitalWrite(PIN_POWER_ON, HIGH);
  Serial.begin(115200);
  clk::begin();
  for (int cs : {PIN_TFT_CS, PIN_SD_CS, PIN_LORA_CS}) {
    pinMode(cs, OUTPUT);
    digitalWrite(cs, HIGH);
  }
  SPI.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI);
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);

  const bool hadCfg = vcfg::load();
  tilenet::loadPrefs();  // mapa online e Wi-Fi: comuns a todas as apps
  vcfg::Config& c = vcfg::get();
  if (!c.selfId) {
    do c.selfId = esp_random(); while (!c.selfId);
    vcfg::save();
  }
  uint8_t* pool = static_cast<uint8_t*>(heap_caps_malloc(voice::POOL_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  g_store.begin(pool);
  voice::Hooks h;
  h.send = send;
  h.channelBusy = channelBusy;
  h.nowMs = nowMs;
  h.epoch = epochNow;
  h.finished = onFinished;
  h.position = myPosition;
  h.air = &airguard::ledger();  // o tempo no ar do rádio: todas as apps, também antes de reiniciar
  g_eng.begin(h, &g_store, c.selfId, vcfg::streamBase());

  ui::VoiceDeps deps{};
  deps.eng = &g_eng;
  deps.talk = talk;
  deps.play = play;
  deps.stopPlay = stopPlay;
  deps.remove = removeMsg;
  deps.micLevel = micLevel;
  deps.playLevel = playLevel;
  deps.micOk = micOk;
  deps.radioOk = radioOk;
  deps.applyCfg = applyCfg;
  deps.saveCfg = saveCfg;
  deps.reboot = reboot;
  deps.rebootToLauncher = rebootToLauncher;
  deps.sdOk = sdOk;
  deps.savedCount = savedCount;
  deps.touchEnabled = touchEnabled;
  deps.setTouch = touch::setEnabled;
  deps.setFav = setFav;
  deps.exportWav = exportWav;
  deps.exportPct = exportPct;
  deps.clearMsgs = clearMsgs;
  ui::begin(deps);
  ui::splash(hadCfg ? (c.name[0] ? c.name : TR("Defini\xC3\xA7\xC3\xB5" "es carregadas", "Settings loaded"))
                    : TR("Primeira vez: escolha o nome e a senha do grupo", "First run: set your name and group passphrase"));

  power::begin();
  ui::splash(input::begin() ? TR("Teclado OK", "Keyboard OK") : TR("Teclado n\xC3\xA3o responde (0x55)", "Keyboard not responding (0x55)"));
  touch::loadSettings();
  touch::begin();
  {
    const bool snd = audio::begin(c.mode);
    char l[80];
    snprintf(l, sizeof(l), TR("Microfone %s \xC2\xB7 altifalante %s \xC2\xB7 Codec2 %s", "Microphone %s \xC2\xB7 speaker %s \xC2\xB7 Codec2 %s"),
             audio::micOk() ? "OK" : TR("n\xC3\xA3o responde", "not responding"), snd ? "OK" : TR("erro", "error"),
             voice::codecById(c.mode) ? voice::codecById(c.mode)->name : "?");
    ui::splash(l);
  }
  {
    char l[80];
    const bool ok = g_radio.begin(loraParams());
    if (ok) snprintf(l, sizeof(l), "LoRa %.3f MHz \xC2\xB7 SF%u \xC2\xB7 %u kHz", double(vcfg::freqOf(c)), unsigned(c.sf), unsigned(vcfg::bwOf(c)));
    else snprintf(l, sizeof(l), TR("LoRa n\xC3\xA3o arrancou (erro %d)", "LoRa failed (error %d)"), g_radio.lastError());
    ui::splash(l);
  }
  ui::splash(c.pass[0] ? TR("A preparar a chave do grupo\xE2\x80\xA6", "Deriving the group key\xE2\x80\xA6")
                       : TR("Sem senha do grupo (Configura\xC3\xA7\xC3\xA3o)", "No group passphrase (Settings)"));
  applyCfg();
  ui::splash(storage::begin() ? TR("SD OK (as falas ficam em /fielddeck/voz)", "SD OK (messages go to /fielddeck/voz)")
                              : TR("Sem cart\xC3\xA3o SD (falas s\xC3\xB3 em mem\xC3\xB3ria)", "No SD card (messages in memory only)"));
  loadFavs();
  gps::begin(true);
  Serial.printf("FieldDeck Voz %s\n", FIELDDECK_VERSION);
  ui::splashDone();
}

void loop() {
  serialConsole();
  gps::poll();
  clk::poll();
  input::setHoldToTalk(ui::holdToTalk());
  InputEvent ev;
  for (int i = 0; i < 4 && input::next(ev); i++) ui::handle(ev);
  ui::ptt(input::clickDown(), input::clickDownMs());
  touch::Report tr;
  if (touch::poll(tr)) {
    input::noteActivity();
    ui::touch(tr.n, tr.x, tr.y);
  }
  g_radio.poll(onRx, voice::HEADER_V1 + 2);
  // tramas do micro para o motor
  uint8_t f[8];
  while (audio::recFrame(f)) g_eng.talkFrame(f);
  if (g_eng.autoStopped() && !g_eng.talking()) audio::recStop();
  g_eng.service();
  // tramas do motor para o altifalante (a fila tem ~0,4 s)
  while (audio::playRoom() > 1) {
    const voice::Pull r = g_eng.pull(f);
    if (r == voice::PULL_FRAME) audio::playFrame(f);
    else if (r == voice::PULL_GAP) audio::playGap();
    else break;
  }
  if (g_lastPlaying && !g_eng.playingId() && vcfg::get().roger) audio::beep(audio::BEEP_ROGER);
  g_lastPlaying = g_eng.playingId();
  exportPoll();
  power::update();
  ui::loop();
  delay(1);
}
