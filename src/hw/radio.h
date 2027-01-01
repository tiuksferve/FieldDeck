// radio.h — SX1262 do T-Deck através do RadioLib (partilha o SPI com ecrã e SD).
// Comum às apps: os parâmetros LoRa vêm de cada protocolo.
#pragma once
#include "app/airledger.h"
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
  // Duty cycle (hw/airguard): vale o mais apertado entre dutyPct e o da banda
  // ETSI da frequência; licensed (radioamador) dispensa o da banda.
  float dutyPct = 100;
  bool licensed = false;
};

// % por hora que o rádio vai obrigar a cumprir com estes parâmetros.
float dutyLimitPct(const LoRaParams& p);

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
  // Bloqueia até sair. false sem emitir se o pacote passa do duty cycle da
  // última hora (contado por todas as apps, também antes de reiniciar).
  bool transmit(const uint8_t* buf, size_t len);
  bool txAllowed(size_t len);  // este pacote cabe agora no duty cycle?
  bool dutyHeld();             // ficou um pacote de fora há pouco, ou a hora está cheia
  bool channelBusy();                             // cabeçalho LoRa a meio
  uint32_t airtimeMs(size_t len);
  void airInfo(AirInfo& out);  // duty cycle da última hora, para o ecrã
  // Espectro: fixa o filtro e mede o RSSI instantâneo (dBm) em qualquer
  // frequência. Depois, reconfigure() devolve o rádio a uma rede. Enquanto
  // varre, não emite nem recebe (transmit() falha, channelBusy() fica true).
  bool scanBegin(float bwKHz);
  float rssiAt(float mhz);
  bool scanning() const { return scanning_; }
  uint32_t rxCount() const { return rx_; }
  uint32_t crcErrors() const { return crc_; }
  // Tira o pacote que esteja à espera no rádio para a fila (rxpump::run).
  void service();
  // Diagnóstico: maior atraso entre o rádio avisar e o lermos, quantas vezes
  // isso passou de 100 ms (com tráfego, um 2.º pacote podia ter-se perdido) e
  // quantos pacotes a fila salvou.
  uint32_t maxReadDelayMs() const { return maxDelay_; }
  uint32_t lateReads() const { return late_; }
  uint32_t queuedReads() const { return queued_; }

 private:
  bool ok_ = false;
  bool scanning_ = false;
  float scanBwKHz_ = 125;  // filtro da medição (escolhe o SF e o tempo de espera)
  int16_t err_ = 0;
  uint32_t rx_ = 0, crc_ = 0;
  uint32_t maxDelay_ = 0, late_ = 0, queued_ = 0;
  bool readChip();
  uint32_t busySinceMs_ = 0;
};
