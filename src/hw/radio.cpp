#include "hw/radio.h"

#include <Arduino.h>
#include <RadioLib.h>
#include <SPI.h>

#include "board.h"

static SX1262 g_lora = new Module(PIN_LORA_CS, PIN_LORA_DIO1, PIN_LORA_RST, PIN_LORA_BUSY, SPI);
static volatile bool g_irq = false;
static volatile bool g_txActive = false;

static void IRAM_ATTR onDio1() {
  if (!g_txActive) g_irq = true;
}

bool LoRaRadio::begin(const LoRaParams& p) {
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
  if (!ok_) return begin(p);
  g_lora.standby();
  bool good = g_lora.setFrequency(p.freqMHz) == RADIOLIB_ERR_NONE && g_lora.setBandwidth(p.bwKHz) == RADIOLIB_ERR_NONE &&
              g_lora.setSpreadingFactor(p.sf) == RADIOLIB_ERR_NONE && g_lora.setCodingRate(p.cr) == RADIOLIB_ERR_NONE &&
              g_lora.setSyncWord(p.syncWord) == RADIOLIB_ERR_NONE && g_lora.setOutputPower(p.powerDbm) == RADIOLIB_ERR_NONE;
  g_lora.setRxBoostedGainMode(p.boostedGain);
  g_irq = false;
  err_ = g_lora.startReceive();
  return good && err_ == RADIOLIB_ERR_NONE;
}

bool LoRaRadio::receive(uint8_t* buf, size_t& len, float& snr, int16_t& rssi, size_t minLen) {
  if (!ok_ || !g_irq) return false;
  g_irq = false;
  busySinceMs_ = 0;
  len = g_lora.getPacketLength();
  int16_t st = len > 0 && len <= 255 ? g_lora.readData(buf, len) : RADIOLIB_ERR_PACKET_TOO_LONG;
  snr = g_lora.getSNR();
  rssi = int16_t(g_lora.getRSSI());
  g_lora.startReceive();
  if (st == RADIOLIB_ERR_CRC_MISMATCH) { crc_++; return false; }
  if (st != RADIOLIB_ERR_NONE || len < minLen) return false;
  rx_++;
  return true;
}

void LoRaRadio::poll(RxFn fn, size_t minLen) {
  uint8_t buf[256];
  size_t len;
  float snr;
  int16_t rssi;
  if (receive(buf, len, snr, rssi, minLen)) fn(buf, len, snr, rssi);
}

uint32_t LoRaRadio::airtimeMs(size_t len) { return ok_ ? uint32_t(g_lora.getTimeOnAir(len) / 1000) : 0; }

bool LoRaRadio::transmit(const uint8_t* buf, size_t len) {
  if (!ok_) return false;
  g_txActive = true;
  int16_t st = g_lora.transmit(buf, len);
  g_txActive = false;
  g_irq = false;
  g_lora.startReceive();
  return st == RADIOLIB_ERR_NONE;
}

bool LoRaRadio::channelBusy() {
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
  g_lora.standby();
  return g_lora.setBandwidth(bwKHz) == RADIOLIB_ERR_NONE;
}

float LoRaRadio::rssiAt(float mhz) {
  if (!ok_) return -200;
  g_lora.standby();
  // Sem recalibrar a imagem: dentro da mesma banda a calibração do arranque serve.
  if (g_lora.setFrequency(mhz, true) != RADIOLIB_ERR_NONE) return -200;
  g_lora.startReceive();
  delayMicroseconds(500);  // PLL e AGC
  // O pior caso de um pacote LoRa é passar entre leituras: fica o máximo de 4.
  float best = -200;
  for (int i = 0; i < 4; i++) {
    const float v = g_lora.getRSSI(false);
    if (v > best) best = v;
    delayMicroseconds(120);
  }
  return best;
}
