// radio.h — SX1262 do T-Deck através do RadioLib (partilha o SPI com ecrã e SD).
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "mesh/meshproto.h"
#include "mesh/router.h"

class LoRaRadio : public RadioIface {
 public:
  bool begin(float freqMHz, const mesh::Preset& p, int8_t powerDbm, bool boostedGain);
  bool reconfigure(float freqMHz, const mesh::Preset& p, int8_t powerDbm, bool boostedGain);
  bool ok() const { return ok_; }
  int16_t lastError() const { return err_; }
  // Chama fn(buf, len, snr, rssi) para cada pacote recebido.
  typedef void (*RxFn)(const uint8_t* buf, size_t len, float snr, int16_t rssi);
  void poll(RxFn fn);
  bool transmit(const uint8_t* buf, size_t len) override;
  bool channelBusy() override;
  uint32_t rxCount() const { return rx_; }
  uint32_t crcErrors() const { return crc_; }

 private:
  bool ok_ = false;
  int16_t err_ = 0;
  uint32_t rx_ = 0, crc_ = 0;
  uint32_t busySinceMs_ = 0;
};
