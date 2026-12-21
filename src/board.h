// board.h — pinos do LILYGO T-Deck / T-Deck Plus (ESP32-S3FN16R8).
// Fonte: Xinyuan-LilyGO/T-Deck utilities.h e meshtastic variants/esp32s3/t-deck.
#pragma once

#define PIN_POWER_ON 10  // tem de ficar HIGH: alimenta teclado, LoRa, GPS, ecrã

#define PIN_I2C_SDA 18
#define PIN_I2C_SCL 8
#define KB_I2C_ADDR 0x55  // ESP32-C3 do teclado
#define PIN_KB_INT 46
#define TOUCH_I2C_ADDR 0x5D  // GT911 (0x14 se o INT estiver alto no arranque)
#define TOUCH_I2C_ADDR2 0x14
#define PIN_TOUCH_INT 16

#define PIN_TB_UP 3
#define PIN_TB_DOWN 15
#define PIN_TB_LEFT 1
#define PIN_TB_RIGHT 2
#define PIN_TB_CLICK 0  // também é o BOOT

#define PIN_SPI_SCK 40
#define PIN_SPI_MISO 38
#define PIN_SPI_MOSI 41

#define PIN_TFT_CS 12
#define PIN_TFT_DC 11
#define PIN_TFT_BL 42
#define TFT_W 320
#define TFT_H 240

#define PIN_SD_CS 39

#define PIN_LORA_CS 9
#define PIN_LORA_BUSY 13
#define PIN_LORA_RST 17
#define PIN_LORA_DIO1 45
#define LORA_TCXO_V 1.8f  // DIO3 alimenta o TCXO; DIO2 comanda o switch RF

// Altifalante: MAX98357A por I2S (o microfone ES7210 usa outros pinos)
#define PIN_I2S_BCK 7
#define PIN_I2S_WS 5
#define PIN_I2S_DOUT 6

#define PIN_BAT_ADC 4  // divisor 100k/100k

#define PIN_GPS_RX 44  // RX do ESP32 (TX do GPS)
#define PIN_GPS_TX 43
