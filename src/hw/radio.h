// radio.h — SX1262 do T-Deck através do RadioLib (partilha o SPI com ecrã e SD).
// Comum às apps: os parâmetros LoRa vêm de cada protocolo.
#pragma once
#include <stddef.h>
#include <stdint.h>

struct LoRaParams {
  float freqMHz = 869.525f;
  float bwKHz = 250;
  uint8_t sf = 11, cr = 5;
  uint8_t syncWord = 0x2B;   // Meshtastic 0x2B; MeshCore 0x12 (rede privada)
  uint16_t preamble = 16;
  int8_t powerDbm = 14;
  bool boostedGain = true;
};

class LoRaRadio {
 public:
  bool begin(const LoRaParams& p);
  bool reconfigure(const LoRaParams& p);
  bool ok() const { return ok_; }
  int16_t lastError() const { return err_; }
  // Um pacote recebido (true) ou nada. minLen: mais curto é ruído.
  bool receive(uint8_t* buf, size_t& len, float& snr, int16_t& rssi, size_t minLen = 1);
  // Chama fn(buf, len, snr, rssi) para cada pacote recebido.
  typedef void (*RxFn)(const uint8_t* buf, size_t len, float snr, int16_t rssi);
  void poll(RxFn fn, size_t minLen = 1);
  bool transmit(const uint8_t* buf, size_t len);  // bloqueia até sair
  bool channelBusy();                             // cabeçalho LoRa a meio
  uint32_t airtimeMs(size_t len);
  // Espectro: fixa o filtro e mede o RSSI instantâneo (dBm) em qualquer
  // frequência. Depois, reconfigure() devolve o rádio a uma rede.
  bool scanBegin(float bwKHz);
  float rssiAt(float mhz);
  uint32_t rxCount() const { return rx_; }
  uint32_t crcErrors() const { return crc_; }

 private:
  bool ok_ = false;
  int16_t err_ = 0;
  uint32_t rx_ = 0, crc_ = 0;
  uint32_t busySinceMs_ = 0;
};
