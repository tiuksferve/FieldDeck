#include "hw/radio.h"

#include <Arduino.h>
#include <RadioLib.h>
#include <SPI.h>
#include <string.h>

#include "app/etsi.h"
#include "board.h"
#include "hw/airguard.h"

float dutyLimitPct(const LoRaParams& p) {
  const float band = p.licensed ? 100 : etsi::dutyPercent(p.freqMHz, p.bwKHz);
  return p.dutyPct < band ? p.dutyPct : band;
}

static SX1262 g_lora = new Module(PIN_LORA_CS, PIN_LORA_DIO1, PIN_LORA_RST, PIN_LORA_BUSY, SPI);
static volatile bool g_irq = false;
static volatile bool g_txActive = false;
static volatile uint32_t g_irqMs = 0;

static void IRAM_ATTR onDio1() {
  if (g_txActive) return;
  if (!g_irq) g_irqMs = millis();
  g_irq = true;
}

// Fila de pacotes já tirados do rádio (rxpump: durante o SD e o mapa).
struct RxSlot {
  uint8_t len;
  int16_t rssi;
  float snr;
  uint8_t buf[256];
};
static constexpr int RX_FIFO = 8;
static RxSlot g_fifo[RX_FIFO];
static uint8_t g_head = 0, g_count = 0;

bool LoRaRadio::begin(const LoRaParams& p) {
  airguard::begin();
  airguard::setLimitPct(dutyLimitPct(p));
  err_ = g_lora.begin(p.freqMHz, p.bwKHz, p.sf, p.cr, p.syncWord, p.powerDbm, p.preamble, LORA_TCXO_V, false);
  if (err_ != RADIOLIB_ERR_NONE) {
    ok_ = false;
    return false;
  }
  g_lora.setDio2AsRfSwitch(true);
  g_lora.setCurrentLimit(140);
  g_lora.setCRC(2);  // CRC de 2 bytes, como os dois firmwares
  g_lora.setRxBoostedGainMode(p.boostedGain);
  g_lora.setPacketReceivedAction(onDio1);
  err_ = g_lora.startReceive();
  ok_ = err_ == RADIOLIB_ERR_NONE;
  return ok_;
}

bool LoRaRadio::reconfigure(const LoRaParams& p) {
  scanning_ = false;
  airguard::setLimitPct(dutyLimitPct(p));
  if (!ok_) return begin(p);
  g_lora.standby();
  bool good = g_lora.setFrequency(p.freqMHz) == RADIOLIB_ERR_NONE && g_lora.setBandwidth(p.bwKHz) == RADIOLIB_ERR_NONE &&
              g_lora.setSpreadingFactor(p.sf) == RADIOLIB_ERR_NONE && g_lora.setCodingRate(p.cr) == RADIOLIB_ERR_NONE &&
              g_lora.setSyncWord(p.syncWord) == RADIOLIB_ERR_NONE && g_lora.setOutputPower(p.powerDbm) == RADIOLIB_ERR_NONE;
  g_lora.setRxBoostedGainMode(p.boostedGain);
  g_irq = false;
  g_count = 0;  // o que estava na fila era da configuração anterior
  err_ = g_lora.startReceive();
  return good && err_ == RADIOLIB_ERR_NONE;
}

// Lê o pacote que o rádio tem (se o avisou) para o fim da fila.
bool LoRaRadio::readChip() {
  if (!ok_ || !g_irq || g_txActive || scanning_) return false;
  const uint32_t d = millis() - g_irqMs;
  g_irq = false;
  busySinceMs_ = 0;
  if (d > maxDelay_) maxDelay_ = d;
  if (d > 100) late_++;
  RxSlot& s = g_fifo[(g_head + g_count) % RX_FIFO];
  size_t len = g_lora.getPacketLength();
  int16_t st = len > 0 && len <= 255 ? g_lora.readData(s.buf, len) : RADIOLIB_ERR_PACKET_TOO_LONG;
  s.snr = g_lora.getSNR();
  s.rssi = int16_t(g_lora.getRSSI());
  g_lora.startReceive();
  if (st == RADIOLIB_ERR_CRC_MISMATCH) { crc_++; return false; }
  if (st != RADIOLIB_ERR_NONE) return false;
  s.len = uint8_t(len);
  if (g_count < RX_FIFO) g_count++;
  else g_head = (g_head + 1) % RX_FIFO;  // cheia: perde-se o mais antigo
  return true;
}

void LoRaRadio::service() {
  if (readChip()) queued_++;
}

bool LoRaRadio::receive(uint8_t* buf, size_t& len, float& snr, int16_t& rssi, size_t minLen) {
  airguard::poll();  // grava o tempo no ar e acerta-lhe a idade quando houver hora
  readChip();
  while (g_count) {
    const RxSlot& s = g_fifo[g_head];
    g_head = (g_head + 1) % RX_FIFO;
    g_count--;
    if (s.len < minLen) continue;
    len = s.len;
    memcpy(buf, s.buf, s.len);
    snr = s.snr;
    rssi = s.rssi;
    rx_++;
    return true;
  }
  return false;
}

void LoRaRadio::poll(RxFn fn, size_t minLen) {
  airguard::poll();
  uint8_t buf[256];
  size_t len;
  float snr;
  int16_t rssi;
  if (receive(buf, len, snr, rssi, minLen)) fn(buf, len, snr, rssi);
}

uint32_t LoRaRadio::airtimeMs(size_t len) { return ok_ ? uint32_t(g_lora.getTimeOnAir(len) / 1000) : 0; }

bool LoRaRadio::transmit(const uint8_t* buf, size_t len) {
  // A varrer o espectro, o rádio está noutra frequência e noutro filtro:
  // emitir aí seria fora do canal da rede.
  if (!ok_ || scanning_) return false;
  const uint32_t air = airtimeMs(len);
  if (!airguard::allows(air)) {  // duty cycle: nenhuma app passa daqui
    airguard::refused();
    return false;
  }
  readChip();  // um pacote acabado de chegar não se perde com a emissão
  g_txActive = true;
  int16_t st = g_lora.transmit(buf, len);
  g_txActive = false;
  airguard::onTx(air);  // conta também se falhou a meio: pode ter saído
  g_irq = false;
  g_lora.startReceive();
  return st == RADIOLIB_ERR_NONE;
}

bool LoRaRadio::txAllowed(size_t len) { return ok_ && airguard::allows(airtimeMs(len)); }
void LoRaRadio::airInfo(AirInfo& out) { airguard::info(out, airtimeMs(255)); }
bool LoRaRadio::dutyHeld() { return ok_ && (airguard::held() || !txAllowed(255)); }  // nem o maior pacote cabe

bool LoRaRadio::channelBusy() {
  airguard::poll();
  if (scanning_) return true;  // quem quer emitir espera
  if (!ok_) return false;
  // Cabeçalho LoRa válido = alguém está a meio de um pacote. Se o estado
  // ficar preso (pacote que nunca acaba), reinicia a recepção.
  bool busy = g_lora.getIrqFlags() & RADIOLIB_SX126X_IRQ_HEADER_VALID;
  if (!busy) { busySinceMs_ = 0; return false; }
  uint32_t now = millis();
  if (!busySinceMs_) busySinceMs_ = now;
  if (now - busySinceMs_ > 3000) {
    busySinceMs_ = 0;
    g_lora.standby();
    g_lora.startReceive();
    return false;
  }
  return true;
}

bool LoRaRadio::scanBegin(float bwKHz) {
  if (!ok_) return false;
  readChip();  // um pacote que tenha acabado de chegar fica na fila
  scanning_ = true;
  g_lora.standby();
  // SF12 durante a medição: com SF baixo (o MeshCore usa SF8) o rádio "deteta"
  // preâmbulos no ruído muitas vezes e, a cada um, fixa o ganho (AGC): o nível
  // medido passava a depender do momento e a cascata ficava às riscas.
  // reconfigure() repõe o SF da rede.
  // Com filtro estreito usa-se SF11: SF12 a 62,5 kHz (símbolos de 65 ms) deixava
  // o RSSI sempre no mínimo (−128); SF11 a 62,5 tem o símbolo do SF12 a 125 kHz.
  scanBwKHz_ = bwKHz;
  const int sf = bwKHz < 100 ? 11 : 12;
  return g_lora.setBandwidth(bwKHz) == RADIOLIB_ERR_NONE && g_lora.setSpreadingFactor(sf) == RADIOLIB_ERR_NONE;
}

float LoRaRadio::rssiAt(float mhz) {
  if (!ok_ || !scanning_) return -200;
  g_lora.standby();
  // Sem recalibrar a imagem: dentro da mesma banda a calibração do arranque serve.
  if (g_lora.setFrequency(mhz, true) != RADIOLIB_ERR_NONE) return -200;
  g_lora.startReceive();
  // PLL e AGC; com o filtro mais estreito o recetor demora mais a assentar.
  delayMicroseconds(scanBwKHz_ < 100 ? 1000 : 500);
  // O pior caso de um pacote LoRa é passar entre leituras: fica o máximo de 4.
  // −127,5 (0xFF) é "ainda sem medição": não conta, tenta-se mais vezes.
  float best = -200;
  int got = 0;
  for (int i = 0; i < 12 && got < 4; i++) {
    const float v = g_lora.getRSSI(false);
    if (v > -127.4f) {
      got++;
      if (v > best) best = v;
    }
    delayMicroseconds(120);
  }
  return got ? best : -127.5f;
}
