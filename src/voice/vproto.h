// vproto.h — o protocolo do FieldDeck Voz: voz Codec2 em pacotes LoRa.
//
// Uma fala (premir, falar, largar) é um "fluxo": vários pacotes com tramas
// Codec2 empacotadas bit a bit (no 700C, 28 bits por trama em vez dos 4 bytes
// do codec2_encode). Cada pacote leva a primeira trama e o passo: as tramas
// first, first+passo, first+2·passo… Quem recebe sabe onde encaixar cada uma.
//  · em direto: passo 1 (tramas seguidas); o nome e a posição no 1.º pacote e a cada 4.
//  · gravada: intercalada. Com P pacotes, o pacote k leva as tramas k, k+P,
//    k+2P… (passo P): um pacote perdido são cortes de uma trama espalhados, não
//    um buraco. Todos os pacotes levam o mesmo n.º de tramas, o nome e a posição.
//
//  0     0xFD                   (FieldDeck Voz)
//  1     bandeiras: b0 cifrado · b1 último · b2 leva nome · b3 gravada (enviada
//        depois de acabar de falar: tocar só quando chegar toda) · b4 leva
//        posição · b5–7 versão (2)
//  2     modo Codec2 (CODEC2_MODE_*); 0xFF = controlo (confirmação, sem voz)
//  3–6   emissor (u32 LE, aleatório na 1.ª vez, fica no NVS)
//  7–10  fluxo (u32 LE, cresce a cada fala e a cada confirmação)
//  11–12 primeira trama (u16 LE)
//  13    hash da chave (1.º byte do SHA-256; 0 sem cifra)
//  14    passo (1 em direto; P na gravada; 0 no controlo)
//  sem cifra: tamanho do indicativo (0–10) e o indicativo (radioamador)
//  corpo de voz: [nome: tamanho + UTF-8, só com b2] · [posição, só com b4:
//  latitude e longitude (i32 LE, 1e-7 °), altitude (i16 LE, m; −32768 = sem
//  altitude), idade do fix (u8, s)] · n.º de tramas · bits das tramas
//  corpo de controlo: [nome, b2] · tipo (1 = recebida) · emissor e fluxo da
//  fala (u32 LE) · SNR (i8, dB) · n.º de pacotes em falta · os índices (u8)
//  cifrado: o corpo vai em AES-256-CCM, com o cabeçalho (0–14) autenticado e
//  4 bytes de etiqueta no fim. Nonce = emissor · fluxo · primeira trama · passo
//  · versão · 0. Único: o fluxo nunca se repete para o mesmo emissor e a mesma
//  chave, e numa fala cada pacote tem a sua primeira trama. Um reenvio é o
//  mesmo pacote, byte a byte.
//  Versão 1 (antes da intercalação): sem o byte 14, passo 1, sem controlo. Ainda
//  se lê; as versões antigas não leem a 2: o grupo atualiza junto.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "app/airledger.h"

namespace voice {

// ── Codec2 ──────────────────────────────────────────────────────────────────
struct Codec {
  uint8_t id;        // CODEC2_MODE_*
  const char* name;  // "1200"
  uint16_t bps;
  uint8_t bits;      // por trama
  uint8_t ms;        // duração da trama
  uint8_t bytes() const { return uint8_t((bits + 7) / 8); }  // como o codec2_encode as dá
};
int codecCount();
const Codec* codecAt(int i);
const Codec* codecById(uint8_t id);
constexpr uint8_t MODE_3200 = 0, MODE_2400 = 1, MODE_1600 = 2, MODE_1300 = 4, MODE_1200 = 5, MODE_700C = 8;

// ── rádio ───────────────────────────────────────────────────────────────────
struct Radio {
  float freqMHz = 869.525f;
  float bwKHz = 250;
  uint8_t sf = 7, cr = 5;
  uint16_t preamble = 12;
};
uint32_t airtimeMs(const Radio& r, size_t len);  // um pacote LoRa com CRC e cabeçalho explícito
// Menor SNR que o LoRa ainda descodifica (datasheet SX1262): −7,5 dB em SF7 e −2,5 dB por SF.
float snrFloor(uint8_t sf);

// ── chave do grupo ──────────────────────────────────────────────────────────
struct Key {
  uint8_t k[32] = {};
  bool set = false;
  uint8_t hash = 0;  // 1.º byte do SHA-256 da chave (nunca 0 com chave)
};
// PBKDF2-HMAC-SHA256 (4096 voltas, sal fixo): a mesma senha dá a mesma chave
// em todos os T-Deck. Senha vazia = sem chave.
void keyFromPassphrase(const char* pass, Key& out);
void keyFingerprint(const Key& k, char* out, size_t cap);  // "3FA1 C2D0" para comparar de boca
// Senha forte aleatória para partilhar: 4 grupos de 4 letras e algarismos sem confusões (0/O, 1/l).
void randomPassphrase(char* out, size_t cap, uint32_t (*rnd)());

// ── pacote ──────────────────────────────────────────────────────────────────
constexpr uint8_t MAGIC = 0xFD;
constexpr uint8_t VERSION = 2;
constexpr size_t HEADER = 15;      // versão 2 (a 1 tinha 14)
constexpr size_t HEADER_V1 = 14;
constexpr uint8_t MODE_CTRL = 0xFF;  // pacote de controlo
constexpr uint8_t CTRL_HEARD = 1;    // "recebi a fala S de X; faltam estes pacotes"
constexpr int MAX_MISS = 64;         // índices de pacotes em falta numa confirmação
constexpr size_t TAG = 4;
constexpr size_t MAX_PACKET = 255;
constexpr size_t NAME_BYTES = 20;  // bytes UTF-8
constexpr size_t CALL_MAX = 10;
enum : uint8_t { PF_ENC = 1, PF_LAST = 2, PF_NAME = 4, PF_REC = 8, PF_POS = 16 };

// Posição do emissor (GPS), no 1.º pacote e a cada 4.
constexpr size_t POS_BYTES = 11;
constexpr int16_t NO_ALT = -32768;
constexpr uint32_t POS_MAX_AGE_S = 120;  // um fix mais velho do que isto não se envia
struct Position {
  int32_t latE7 = 0, lonE7 = 0;  // graus × 10⁷
  int16_t altM = NO_ALT;
  uint8_t ageS = 0;              // idade do fix quando o pacote saiu
  double lat() const { return latE7 / 1e7; }
  double lon() const { return lonE7 / 1e7; }
  bool hasAlt() const { return altM != NO_ALT; }
};
// GPS → posição a enviar (false = sem fix, fora dos limites ou velho de mais).
bool makePosition(double lat, double lon, bool hasAlt, float altM, uint32_t ageMs, Position& out);

struct Packet {
  bool enc = false, last = false;
  bool rec = false;        // gravada: sai depois de acabar de falar
  uint8_t mode = MODE_1200;
  uint32_t sender = 0, stream = 0;
  uint16_t first = 0;      // índice da primeira trama
  uint8_t stride = 1;      // passo entre as tramas (gravada: n.º de pacotes da fala)
  uint8_t version = VERSION;
  uint8_t keyHash = 0;
  char call[CALL_MAX + 1] = "";  // só sem cifra
  char name[NAME_BYTES + 1] = "";  // só com PF_NAME
  bool hasName = false;
  bool hasPos = false;     // PF_POS
  Position pos;
  uint8_t nFrames = 0;
  // controlo (mode == MODE_CTRL)
  bool ctrl() const { return mode == MODE_CTRL; }
  uint8_t ctrlType = 0;
  uint32_t ofSender = 0, ofStream = 0;  // a fala de que se fala
  int8_t snr = 0;
  uint8_t nMiss = 0;
  uint8_t miss[MAX_MISS] = {};
};

// Quantos bytes ocupa o pacote (para escolher quantas tramas cabem).
size_t packetSize(const Packet& p, const Codec& c);
// Monta o pacote; frames = nFrames tramas no formato do codec2_encode
// (c.bytes() cada). Devolve o tamanho ou 0 (não cabe, chave em falta).
size_t buildPacket(const Packet& p, const uint8_t* frames, const Key* key, uint8_t* out, size_t cap);

enum ParseResult : uint8_t { PR_OK, PR_NOT_VOICE, PR_BAD, PR_OTHER_KEY, PR_AUTH, PR_NO_KEY };
// Lê um pacote; as tramas saem em frames (c.bytes() cada, até cap bytes).
ParseResult parsePacket(const uint8_t* in, size_t n, const Key* key, Packet& p, uint8_t* frames, size_t cap);

// Bits: trama i (bytes do codec2) ↔ posição i·bits no fluxo de bits.
void packBits(const uint8_t* frames, int n, const Codec& c, uint8_t* out);    // out: (n·bits+7)/8 bytes
void unpackBits(const uint8_t* in, int n, const Codec& c, uint8_t* frames);

// Quantas tramas por pacote, sem passar dos 255 bytes. Em direto, até ~1 s de
// voz (quem ouve não espera mais do que isso); gravada (full), o pacote vai
// cheio: menos pacotes, menos cabeçalhos e preâmbulos. withName = um pacote com
// o nome (em direto o 1.º e a cada 4; gravada, todos); withPos = esses pacotes
// levam também a posição.
int framesPerPacket(const Codec& c, bool enc, bool withName, size_t callLen, bool full = false, bool withPos = false);
// Tempo no ar por segundo de voz (ms), com pacotes cheios.
float airPerSecondMs(const Radio& r, const Codec& c, bool enc, size_t callLen, bool full = false);
// Tempo no ar de uma fala com `frames` tramas (em direto, o nome no 1.º e a cada
// 4 pacotes; gravada, intercalada, com o nome em todos).
// Gravada: quantos pacotes (o passo P) e quantas tramas leva o pacote k.
int interleavePackets(const Codec& c, bool enc, size_t callLen, int frames, bool withPos);
inline int interleaveFrames(int frames, int packets, int k) { return k < frames ? (frames - k + packets - 1) / packets : 0; }
// Tempo no ar de um pacote de controlo com n índices em falta.
uint32_t ctrlAirMs(const Radio& r, bool enc, size_t callLen, int nMiss);
uint32_t messageAirMs(const Radio& r, const Codec& c, bool enc, size_t callLen, bool full, int frames, int* packets = nullptr,
                      bool withPos = false);
// Dá para ouvir enquanto se fala? (cada pacote sai mais depressa do que dura,
// com folga para esperar pelo canal livre).
bool realtime(const Radio& r, const Codec& c, bool enc, size_t callLen);

// ── SF sugerido a partir do SNR ──
// O SNR mínimo que o SX1262 ainda descodifica em cada SF (−7,5 dB no SF7, menos
// 2,5 dB por SF). A folga é o pior SNR ouvido acima desse mínimo.
inline float sfSnrLimit(int sf) { return -7.5f - 2.5f * float(sf - 7); }
constexpr float SF_GOOD_MARGIN = 8, SF_LOW_MARGIN = 3;  // dB
// O SF a sugerir com o pior SNR `worstSnr` medido no SF `cur`: um mais baixo se
// sobrar folga (>= 8 dB), um mais alto se estiver no limite (< 3 dB); `cur` se
// estiver bem.
int suggestSf(int cur, float worstSnr);

// ── tempo no ar (duty cycle) ────────────────────────────────────────────────
// Janela deslizante de uma hora, em 60 baldes de um minuto: a mesma do rádio
// (app/airledger.h), que no T-Deck também guarda o que se emitiu antes de reiniciar.
using Airtime = AirLedger;

// ── ficheiro .c2 (como o c2enc/c2dec do Codec2) ─────────────────────────────
// Cabeçalho de 7 bytes: C0 DE C2, versão 1.0, modo, bandeiras.
constexpr size_t C2_HEADER = 7;
void c2Header(uint8_t mode, uint8_t out[C2_HEADER]);
bool c2Parse(const uint8_t* in, size_t n, uint8_t& mode);

}  // namespace voice
