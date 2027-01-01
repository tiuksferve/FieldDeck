// meshproto.h — formato Meshtastic pelo ar (camada portátil, sem hardware).
//
//  ┌──────────── 16 bytes, little-endian ────────────┐┌── AES-CTR(PSK) ──┐
//  dest(4) from(4) id(4) flags(1) chHash(1) next(1) relay(1) │ protobuf Data │
//
// flags: bits 0-2 hop_limit · bit 3 want_ack · bit 4 via_mqtt · bits 5-7 hop_start
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace mesh {

constexpr uint32_t BROADCAST = 0xFFFFFFFF;
constexpr size_t HEADER_LEN = 16;
constexpr size_t MAX_PACKET = 255;
constexpr size_t MAX_PAYLOAD = MAX_PACKET - HEADER_LEN;  // 239
constexpr size_t MAX_DATA_PAYLOAD = 233;                 // Data.payload (texto)
constexpr uint8_t SYNC_WORD = 0x2B;
constexpr uint16_t PREAMBLE_LEN = 16;
constexpr uint8_t HW_MODEL_T_DECK = 50;

enum PortNum : uint16_t {
  PORT_UNKNOWN = 0,
  PORT_TEXT = 1,
  PORT_POSITION = 3,
  PORT_NODEINFO = 4,
  PORT_ROUTING = 5,
  PORT_ADMIN = 6,
  PORT_WAYPOINT = 8,
  PORT_RANGE_TEST = 66,
  PORT_TELEMETRY = 67,
  PORT_TRACEROUTE = 70,
  PORT_NEIGHBORINFO = 71,
  PORT_MAP_REPORT = 73,
};
const char* portName(uint16_t port);

enum Role : uint8_t { ROLE_CLIENT = 0, ROLE_CLIENT_MUTE = 1 };

// ── cabeçalho ───────────────────────────────────────────────────────────────
struct Header {
  uint32_t to = BROADCAST;
  uint32_t from = 0;
  uint32_t id = 0;
  uint8_t hopLimit = 3;
  bool wantAck = false;
  bool viaMqtt = false;
  uint8_t hopStart = 3;
  uint8_t channelHash = 0;
  uint8_t nextHop = 0;
  uint8_t relayNode = 0;

  uint8_t flags() const;
  void setFlags(uint8_t f);
  // Saltos já percorridos; -1 se o emissor é antigo e não preencheu hop_start.
  int hopsTaken() const { return hopStart >= hopLimit && hopStart ? hopStart - hopLimit : -1; }
};
void packHeader(const Header& h, uint8_t* out);
bool unpackHeader(const uint8_t* in, size_t len, Header& h);

// ── canal: chave, hash e cifra ──────────────────────────────────────────────
struct ChannelKey {
  uint8_t key[32];
  uint8_t len = 0;  // 0 = sem cifra, 16 = AES-128, 32 = AES-256
};
// PSK como o Meshtastic a guarda: 0 bytes = sem cifra; 1 byte = chave por
// defeito com o último byte somado (índice-1); 16/32 bytes = a própria chave.
bool expandPsk(const uint8_t* psk, size_t n, ChannelKey& out);
uint8_t channelHash(const char* name, const ChannelKey& key);
// AES-CTR in-place; cifrar e decifrar são a mesma operação.
bool cryptPayload(const ChannelKey& key, uint32_t from, uint32_t packetId, uint8_t* buf, size_t n);
// Base64 (normal ou URL-safe) → bytes. Devolve o tamanho ou -1.
int base64Decode(const char* in, uint8_t* out, size_t cap);
size_t base64Encode(const uint8_t* in, size_t n, char* out, size_t cap);

// ── rádio: região e preset → parâmetros LoRa ────────────────────────────────
struct Region {
  uint8_t code;          // config.proto RegionCode
  const char* name;
  float freqStart, freqEnd;  // MHz
  float dutyCycle;           // % por hora (100 = sem limite)
  float spacing;             // MHz entre canais
  int8_t powerLimit;         // dBm
};
struct Preset {
  uint8_t code;          // config.proto ModemPreset
  const char* name;      // nome de mostrar, usado no hash do canal sem nome
  float bwKHz;
  uint8_t sf, cr;
};
const Region* regionByCode(uint8_t code);
const Region* regionAt(size_t i);  // nullptr no fim
const Preset* presetByCode(uint8_t code);
const Preset* presetAt(size_t i);
uint32_t djb2(const char* s);
// Frequência central como no firmware (RadioInterface::applyModemConfig).
// slot: 0 = automático pelo hash do nome; 1..N = escolhido.
float channelFrequency(const Region& r, const Preset& p, const char* channelName, uint16_t slot = 0);
uint32_t numChannels(const Region& r, const Preset& p);
// Tempo no ar (ms) de um pacote LoRa, para medir channel utilization.
uint32_t airtimeMs(const Preset& p, size_t len);

// ── mensagens ───────────────────────────────────────────────────────────────
struct Data {
  uint16_t portnum = 0;
  uint8_t payload[MAX_PAYLOAD];
  uint16_t payloadLen = 0;
  bool wantResponse = false;
  uint32_t dest = 0, source = 0;
  uint32_t requestId = 0, replyId = 0, emoji = 0;
  uint32_t bitfield = 0;
  bool hasBitfield = false;
};
size_t encodeData(const Data& d, uint8_t* out, size_t cap);
bool decodeData(const uint8_t* in, size_t n, Data& d);

struct User {
  char id[16] = "";
  char longName[40] = "";
  char shortName[8] = "";
  uint8_t hwModel = 0;
  uint8_t role = 0;
  bool isLicensed = false;
  uint8_t publicKey[32];
  uint8_t publicKeyLen = 0;
};
size_t encodeUser(const User& u, uint8_t* out, size_t cap);
bool decodeUser(const uint8_t* in, size_t n, User& u);

struct Position {
  int32_t latI = 0, lonI = 0;  // graus × 1e7
  bool hasLatLon = false;
  int32_t altitude = 0;
  bool hasAltitude = false;
  uint32_t time = 0;
  uint32_t satsInView = 0;
  uint32_t groundSpeed = 0;   // m/s
  uint32_t groundTrack = 0;   // graus × 1e5
  uint32_t pdop = 0;          // × 100
  uint32_t precisionBits = 0;
  double lat() const { return latI * 1e-7; }
  double lon() const { return lonI * 1e-7; }
};
size_t encodePosition(const Position& p, uint8_t* out, size_t cap);
bool decodePosition(const uint8_t* in, size_t n, Position& p);

struct DeviceMetrics {
  bool hasBattery = false, hasVoltage = false, hasChUtil = false, hasAirTx = false, hasUptime = false;
  uint32_t batteryLevel = 0;  // 101 = alimentado por USB
  float voltage = 0, channelUtilization = 0, airUtilTx = 0;
  uint32_t uptimeSeconds = 0;
};
struct EnvMetrics {
  bool hasTemp = false, hasHum = false, hasPress = false;
  float temperature = 0, humidity = 0, pressure = 0;
};
struct Telemetry {
  uint32_t time = 0;
  enum Kind : uint8_t { NONE, DEVICE, ENVIRONMENT, OTHER } kind = NONE;
  DeviceMetrics device;
  EnvMetrics env;
};
size_t encodeTelemetry(const Telemetry& t, uint8_t* out, size_t cap);
bool decodeTelemetry(const uint8_t* in, size_t n, Telemetry& t);

struct Routing {
  enum Kind : uint8_t { REQUEST, REPLY, ERROR } kind = ERROR;
  uint8_t errorReason = 0;
};
size_t encodeRoutingAck(uint8_t errorReason, uint8_t* out, size_t cap);
bool decodeRouting(const uint8_t* in, size_t n, Routing& r);

constexpr size_t MAX_ROUTE = 8;
struct RouteDiscovery {
  uint32_t route[MAX_ROUTE];
  int8_t snrTowards[MAX_ROUTE + 1];  // SNR × 4
  uint8_t routeLen = 0, snrTowardsLen = 0;
  uint32_t routeBack[MAX_ROUTE];
  int8_t snrBack[MAX_ROUTE + 1];
  uint8_t routeBackLen = 0, snrBackLen = 0;
};
size_t encodeRouteDiscovery(const RouteDiscovery& r, uint8_t* out, size_t cap);
bool decodeRouteDiscovery(const uint8_t* in, size_t n, RouteDiscovery& r);

constexpr size_t MAX_NEIGHBORS = 10;
struct NeighborInfo {
  uint32_t nodeId = 0;
  uint8_t count = 0;
  uint32_t neighbor[MAX_NEIGHBORS];
  float snr[MAX_NEIGHBORS];
};
size_t encodeNeighborInfo(const NeighborInfo& ni, uint32_t intervalSecs, uint8_t* out, size_t cap);
bool decodeNeighborInfo(const uint8_t* in, size_t n, NeighborInfo& ni);

// URL de canais do Meshtastic (https://meshtastic.org/e/#…): ChannelSet com
// os canais e, opcionalmente, a configuração LoRa.
constexpr int MAX_URL_CHANNELS = 8;
struct UrlChannel {
  char name[12] = "";
  uint8_t psk[32];
  uint8_t pskLen = 0;
  bool hasPrecision = false;
  uint8_t positionPrecision = 0;
  bool uplink = false, downlink = false;
};
struct ChannelSet {
  UrlChannel ch[MAX_URL_CHANNELS];
  uint8_t count = 0;
  bool hasLora = false;
  bool usePreset = true;
  uint8_t modemPreset = 0, region = 0, hopLimit = 0;
  uint16_t channelNum = 0;
  int8_t txPower = 0;
  bool rxBoostedGain = false;
};
bool decodeChannelUrl(const char* url, ChannelSet& out);

// "!a1b2c3d4"
void nodeIdString(uint32_t num, char out[10]);
bool parseNodeId(const char* s, uint32_t& num);

}  // namespace mesh
