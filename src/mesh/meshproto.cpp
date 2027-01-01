#include "mesh/meshproto.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "mbedtls/aes.h"
#include "mesh/pb.h"

namespace mesh {

const char* portName(uint16_t port) {
  switch (port) {
    case PORT_TEXT: return "TEXT";
    case 2: return "REMOTE_HW";
    case PORT_POSITION: return "POSITION";
    case PORT_NODEINFO: return "NODEINFO";
    case PORT_ROUTING: return "ROUTING";
    case PORT_ADMIN: return "ADMIN";
    case 7: return "TEXT_COMP";
    case PORT_WAYPOINT: return "WAYPOINT";
    case 9: return "AUDIO";
    case 10: return "DETECTION";
    case 11: return "ALERT";
    case 12: return "KEY_VERIFY";
    case 32: return "REPLY";
    case 34: return "PAXCOUNTER";
    case 64: return "SERIAL";
    case 65: return "STORE_FWD";
    case PORT_RANGE_TEST: return "RANGE_TEST";
    case PORT_TELEMETRY: return "TELEMETRY";
    case PORT_TRACEROUTE: return "TRACEROUTE";
    case PORT_NEIGHBORINFO: return "NEIGHBORS";
    case 72: return "ATAK";
    case PORT_MAP_REPORT: return "MAP_REPORT";
    default: return "?";
  }
}

// ── cabeçalho ───────────────────────────────────────────────────────────────
uint8_t Header::flags() const {
  return (hopLimit & 7) | (wantAck ? 0x08 : 0) | (viaMqtt ? 0x10 : 0) | ((hopStart & 7) << 5);
}
void Header::setFlags(uint8_t f) {
  hopLimit = f & 7;
  wantAck = f & 0x08;
  viaMqtt = f & 0x10;
  hopStart = (f >> 5) & 7;
}

static void put32(uint8_t* p, uint32_t v) {
  for (int i = 0; i < 4; i++) p[i] = uint8_t(v >> (8 * i));
}
static uint32_t get32(const uint8_t* p) {
  return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}

void packHeader(const Header& h, uint8_t* out) {
  put32(out, h.to);
  put32(out + 4, h.from);
  put32(out + 8, h.id);
  out[12] = h.flags();
  out[13] = h.channelHash;
  out[14] = h.nextHop;
  out[15] = h.relayNode;
}

bool unpackHeader(const uint8_t* in, size_t len, Header& h) {
  if (len < HEADER_LEN) return false;
  h.to = get32(in);
  h.from = get32(in + 4);
  h.id = get32(in + 8);
  h.setFlags(in[12]);
  h.channelHash = in[13];
  h.nextHop = in[14];
  h.relayNode = in[15];
  return true;
}

// ── canal ───────────────────────────────────────────────────────────────────
static const uint8_t DEFAULT_PSK[16] = {0xd4, 0xf1, 0xbb, 0x3a, 0x20, 0x29, 0x07, 0x59,
                                        0xf0, 0xbc, 0xff, 0xab, 0xcf, 0x4e, 0x69, 0x01};

bool expandPsk(const uint8_t* psk, size_t n, ChannelKey& out) {
  memset(out.key, 0, sizeof(out.key));
  if (n == 0) { out.len = 0; return true; }
  if (n == 1) {
    if (psk[0] == 0) { out.len = 0; return true; }  // índice 0 = sem cifra
    memcpy(out.key, DEFAULT_PSK, 16);
    out.key[15] = uint8_t(out.key[15] + psk[0] - 1);
    out.len = 16;
    return true;
  }
  if (n == 16 || n == 32) {
    memcpy(out.key, psk, n);
    out.len = uint8_t(n);
    return true;
  }
  // Como o firmware: chaves curtas são completadas com zeros até 16/32.
  if (n < 16) { memcpy(out.key, psk, n); out.len = 16; return true; }
  if (n < 32) { memcpy(out.key, psk, n); out.len = 32; return true; }
  return false;
}

uint8_t channelHash(const char* name, const ChannelKey& key) {
  uint8_t h = 0;
  for (const char* c = name; *c; c++) h ^= uint8_t(*c);
  for (uint8_t i = 0; i < key.len; i++) h ^= key.key[i];
  return h;
}

bool cryptPayload(const ChannelKey& key, uint32_t from, uint32_t packetId, uint8_t* buf, size_t n) {
  if (key.len == 0) return true;
  // Nonce: packetId (64 bits LE) · from (32 bits LE) · 4 bytes a zero (contador).
  uint8_t nonce[16] = {0};
  uint64_t pid = packetId;
  for (int i = 0; i < 8; i++) nonce[i] = uint8_t(pid >> (8 * i));
  put32(nonce + 8, from);
  uint8_t stream[16];
  size_t off = 0;
  mbedtls_aes_context ctx;
  mbedtls_aes_init(&ctx);
  bool ok = mbedtls_aes_setkey_enc(&ctx, key.key, key.len * 8) == 0 &&
            mbedtls_aes_crypt_ctr(&ctx, n, &off, nonce, stream, buf, buf) == 0;
  mbedtls_aes_free(&ctx);
  return ok;
}

static int b64val(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+' || c == '-') return 62;
  if (c == '/' || c == '_') return 63;
  return -1;
}

int base64Decode(const char* in, uint8_t* out, size_t cap) {
  uint32_t acc = 0;
  int bits = 0;
  size_t n = 0;
  for (const char* p = in; *p; p++) {
    if (*p == '=' || *p == ' ' || *p == '\n' || *p == '\r') continue;
    int v = b64val(*p);
    if (v < 0) return -1;
    acc = (acc << 6) | uint32_t(v);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      if (n >= cap) return -1;
      out[n++] = uint8_t(acc >> bits);
    }
  }
  return int(n);
}

size_t base64Encode(const uint8_t* in, size_t n, char* out, size_t cap) {
  static const char* T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  size_t o = 0;
  for (size_t i = 0; i < n; i += 3) {
    uint32_t v = uint32_t(in[i]) << 16;
    if (i + 1 < n) v |= uint32_t(in[i + 1]) << 8;
    if (i + 2 < n) v |= in[i + 2];
    char q[4] = {T[(v >> 18) & 63], T[(v >> 12) & 63], i + 1 < n ? T[(v >> 6) & 63] : '=',
                 i + 2 < n ? T[v & 63] : '='};
    for (char c : q) {
      if (o + 1 >= cap) { out[o] = 0; return o; }
      out[o++] = c;
    }
  }
  out[o] = 0;
  return o;
}

// ── regiões e presets (RadioInterface.cpp / DisplayFormatters.cpp) ─────────
static const Region REGIONS[] = {
    {3, "EU_868", 869.4f, 869.65f, 10, 0, 27},
    {2, "EU_433", 433.0f, 434.0f, 10, 0, 10},
    {1, "US", 902.0f, 928.0f, 100, 0, 30},
    {6, "ANZ", 915.0f, 928.0f, 100, 0, 30},
    {10, "IN", 865.0f, 867.0f, 100, 0, 30},
    {9, "RU", 868.7f, 869.2f, 100, 0, 20},
    {15, "UA_868", 868.0f, 868.6f, 1, 0, 14},
    {7, "KR", 920.0f, 923.0f, 100, 0, 23},
    {5, "JP", 920.8f, 927.8f, 100, 0, 16},
    {8, "TW", 920.0f, 925.0f, 100, 0, 27},
    {4, "CN", 470.0f, 510.0f, 100, 0, 19},
    {11, "NZ_865", 864.0f, 868.0f, 100, 0, 36},
    {12, "TH", 920.0f, 925.0f, 100, 0, 16},
    {17, "MY_919", 919.0f, 924.0f, 100, 0, 27},
    {18, "SG_923", 917.0f, 925.0f, 100, 0, 20},
};
static const Preset PRESETS[] = {
    {0, "LongFast", 250, 11, 5},     {7, "LongMod", 125, 11, 8},     {1, "LongSlow", 125, 12, 8},
    {3, "MediumSlow", 250, 10, 5},   {4, "MediumFast", 250, 9, 5},   {5, "ShortSlow", 250, 8, 5},
    {6, "ShortFast", 250, 7, 5},     {8, "ShortTurbo", 500, 7, 5},
};

const Region* regionByCode(uint8_t code) {
  for (const auto& r : REGIONS)
    if (r.code == code) return &r;
  return nullptr;
}
const Region* regionAt(size_t i) { return i < sizeof(REGIONS) / sizeof(REGIONS[0]) ? &REGIONS[i] : nullptr; }
const Preset* presetByCode(uint8_t code) {
  for (const auto& p : PRESETS)
    if (p.code == code) return &p;
  return nullptr;
}
const Preset* presetAt(size_t i) { return i < sizeof(PRESETS) / sizeof(PRESETS[0]) ? &PRESETS[i] : nullptr; }

uint32_t djb2(const char* s) {
  uint32_t h = 5381;
  for (; *s; s++) h = ((h << 5) + h) + uint8_t(*s);
  return h;
}

uint32_t numChannels(const Region& r, const Preset& p) {
  uint32_t n = uint32_t(floorf((r.freqEnd - r.freqStart) / (r.spacing + p.bwKHz / 1000.0f)));
  return n ? n : 1;
}

float channelFrequency(const Region& r, const Preset& p, const char* channelName, uint16_t slot) {
  uint32_t n = numChannels(r, p);
  uint32_t ch = (slot ? uint32_t(slot - 1) : djb2(channelName)) % n;
  return r.freqStart + p.bwKHz / 2000.0f + ch * (p.bwKHz / 1000.0f);
}

uint32_t airtimeMs(const Preset& p, size_t len) {
  const float tsym = float(1u << p.sf) / p.bwKHz;  // ms
  const int de = tsym > 16.0f ? 1 : 0;
  const float tpre = (PREAMBLE_LEN + 4.25f) * tsym;
  const float num = 8.0f * len - 4.0f * p.sf + 28 + 16;  // CRC ligado, cabeçalho explícito
  float sym = ceilf(num / (4.0f * (p.sf - 2 * de)));
  if (sym < 0) sym = 0;
  sym = 8 + sym * p.cr;  // cr = denominador (5 = 4/5)
  return uint32_t(tpre + sym * tsym + 0.5f);
}

// ── Data ────────────────────────────────────────────────────────────────────
size_t encodeData(const Data& d, uint8_t* out, size_t cap) {
  pb::Writer w(out, cap);
  w.u32(1, d.portnum);
  if (d.payloadLen) w.bytes(2, d.payload, d.payloadLen);
  if (d.wantResponse) w.boolean(3, true);
  if (d.dest) w.fixed32(4, d.dest);
  if (d.source) w.fixed32(5, d.source);
  if (d.requestId) w.fixed32(6, d.requestId);
  if (d.replyId) w.fixed32(7, d.replyId);
  if (d.emoji) w.fixed32(8, d.emoji);
  if (d.hasBitfield) w.u32(9, d.bitfield);
  return w.ok() ? w.size() : 0;
}

bool decodeData(const uint8_t* in, size_t n, Data& d) {
  d = Data();
  pb::Reader r(in, n);
  pb::Field f;
  bool sawPort = false;
  while (r.next(f)) {
    switch (f.num) {
      case 1: d.portnum = uint16_t(f.v); sawPort = true; break;
      case 2:
        if (f.wt != pb::LEN || f.n > sizeof(d.payload)) return false;
        memcpy(d.payload, f.p, f.n);
        d.payloadLen = uint16_t(f.n);
        break;
      case 3: d.wantResponse = f.v != 0; break;
      case 4: d.dest = f.u32(); break;
      case 5: d.source = f.u32(); break;
      case 6: d.requestId = f.u32(); break;
      case 7: d.replyId = f.u32(); break;
      case 8: d.emoji = f.u32(); break;
      case 9: d.bitfield = f.u32(); d.hasBitfield = true; break;
      default: break;
    }
  }
  // Uma chave errada dá lixo que raramente passa por protobuf válido com portnum.
  return !r.error() && sawPort;
}

// ── User ────────────────────────────────────────────────────────────────────
size_t encodeUser(const User& u, uint8_t* out, size_t cap) {
  pb::Writer w(out, cap);
  w.str(1, u.id);
  w.str(2, u.longName);
  w.str(3, u.shortName);
  if (u.hwModel) w.u32(5, u.hwModel);
  if (u.isLicensed) w.boolean(6, true);
  if (u.role) w.u32(7, u.role);
  if (u.publicKeyLen) w.bytes(8, u.publicKey, u.publicKeyLen);
  return w.ok() ? w.size() : 0;
}

bool decodeUser(const uint8_t* in, size_t n, User& u) {
  u = User();
  pb::Reader r(in, n);
  pb::Field f;
  while (r.next(f)) {
    if (f.wt == pb::LEN) {
      if (f.num == 1) f.str(u.id, sizeof(u.id));
      else if (f.num == 2) f.str(u.longName, sizeof(u.longName));
      else if (f.num == 3) f.str(u.shortName, sizeof(u.shortName));
      else if (f.num == 8 && f.n <= 32) { memcpy(u.publicKey, f.p, f.n); u.publicKeyLen = uint8_t(f.n); }
    } else if (f.num == 5) u.hwModel = uint8_t(f.v);
    else if (f.num == 6) u.isLicensed = f.v != 0;
    else if (f.num == 7) u.role = uint8_t(f.v);
  }
  return !r.error();
}

// ── Position ────────────────────────────────────────────────────────────────
size_t encodePosition(const Position& p, uint8_t* out, size_t cap) {
  pb::Writer w(out, cap);
  if (p.hasLatLon) {
    w.sfixed32(1, p.latI);
    w.sfixed32(2, p.lonI);
  }
  if (p.hasAltitude) w.i32(3, p.altitude);
  if (p.time) w.fixed32(4, p.time);
  if (p.pdop) w.u32(11, p.pdop);
  if (p.groundSpeed) w.u32(15, p.groundSpeed);
  if (p.groundTrack) w.u32(16, p.groundTrack);
  if (p.satsInView) w.u32(19, p.satsInView);
  if (p.precisionBits) w.u32(23, p.precisionBits);
  return w.ok() ? w.size() : 0;
}

bool decodePosition(const uint8_t* in, size_t n, Position& p) {
  p = Position();
  pb::Reader r(in, n);
  pb::Field f;
  bool lat = false, lon = false;
  while (r.next(f)) {
    switch (f.num) {
      case 1: p.latI = f.i32(); lat = true; break;
      case 2: p.lonI = f.i32(); lon = true; break;
      case 3: p.altitude = f.i32(); p.hasAltitude = true; break;
      case 4: p.time = f.u32(); break;
      case 11: p.pdop = f.u32(); break;
      case 15: p.groundSpeed = f.u32(); break;
      case 16: p.groundTrack = f.u32(); break;
      case 19: p.satsInView = f.u32(); break;
      case 23: p.precisionBits = f.u32(); break;
      default: break;
    }
  }
  p.hasLatLon = lat && lon && (p.latI || p.lonI);
  return !r.error();
}

// ── Telemetry ───────────────────────────────────────────────────────────────
size_t encodeTelemetry(const Telemetry& t, uint8_t* out, size_t cap) {
  uint8_t inner[64];
  pb::Writer m(inner, sizeof(inner));
  if (t.kind == Telemetry::DEVICE) {
    const DeviceMetrics& d = t.device;
    if (d.hasBattery) m.u32(1, d.batteryLevel);
    if (d.hasVoltage) m.f32(2, d.voltage);
    if (d.hasChUtil) m.f32(3, d.channelUtilization);
    if (d.hasAirTx) m.f32(4, d.airUtilTx);
    if (d.hasUptime) m.u32(5, d.uptimeSeconds);
  }
  pb::Writer w(out, cap);
  if (t.time) w.fixed32(1, t.time);
  w.bytes(t.kind == Telemetry::DEVICE ? 2 : 3, inner, m.size());
  return w.ok() && m.ok() ? w.size() : 0;
}

bool decodeTelemetry(const uint8_t* in, size_t n, Telemetry& t) {
  t = Telemetry();
  pb::Reader r(in, n);
  pb::Field f;
  while (r.next(f)) {
    if (f.num == 1) { t.time = f.u32(); continue; }
    if (f.wt != pb::LEN) continue;
    pb::Reader m(f.p, f.n);
    pb::Field g;
    if (f.num == 2) {
      t.kind = Telemetry::DEVICE;
      DeviceMetrics& d = t.device;
      while (m.next(g)) {
        switch (g.num) {
          case 1: d.batteryLevel = g.u32(); d.hasBattery = true; break;
          case 2: d.voltage = g.f32(); d.hasVoltage = true; break;
          case 3: d.channelUtilization = g.f32(); d.hasChUtil = true; break;
          case 4: d.airUtilTx = g.f32(); d.hasAirTx = true; break;
          case 5: d.uptimeSeconds = g.u32(); d.hasUptime = true; break;
        }
      }
    } else if (f.num == 3) {
      t.kind = Telemetry::ENVIRONMENT;
      EnvMetrics& e = t.env;
      while (m.next(g)) {
        switch (g.num) {
          case 1: e.temperature = g.f32(); e.hasTemp = true; break;
          case 2: e.humidity = g.f32(); e.hasHum = true; break;
          case 3: e.pressure = g.f32(); e.hasPress = true; break;
        }
      }
    } else if (t.kind == Telemetry::NONE) {
      t.kind = Telemetry::OTHER;
    }
    if (m.error()) return false;
  }
  return !r.error();
}

// ── Routing ─────────────────────────────────────────────────────────────────
size_t encodeRoutingAck(uint8_t errorReason, uint8_t* out, size_t cap) {
  pb::Writer w(out, cap);
  w.u32(3, errorReason);  // NONE (0) também vai explícito, como o firmware
  return w.ok() ? w.size() : 0;
}

bool decodeRouting(const uint8_t* in, size_t n, Routing& rt) {
  rt = Routing();
  pb::Reader r(in, n);
  pb::Field f;
  while (r.next(f)) {
    if (f.num == 1) rt.kind = Routing::REQUEST;
    else if (f.num == 2) rt.kind = Routing::REPLY;
    else if (f.num == 3) { rt.kind = Routing::ERROR; rt.errorReason = uint8_t(f.v); }
  }
  return !r.error();
}

// ── RouteDiscovery (campos repetidos: aceita packed e não-packed) ───────────
template <typename T, typename Get>
static void readRepeated(const pb::Field& f, T* arr, uint8_t& len, uint8_t max, Get get, pb::WireType scalar) {
  if (f.wt == pb::LEN) {
    // Reconstrói campos escalares dentro do bloco packed.
    const uint8_t* p = f.p;
    const uint8_t* end = f.p + f.n;
    while (p < end && len < max) {
      pb::Field g;
      g.wt = scalar;
      if (scalar == pb::I32) {
        if (end - p < 4) break;
        g.v = uint64_t(p[0]) | uint64_t(p[1]) << 8 | uint64_t(p[2]) << 16 | uint64_t(p[3]) << 24;
        p += 4;
      } else {
        uint64_t v = 0;
        int shift = 0;
        while (p < end) {
          uint8_t b = *p++;
          v |= uint64_t(b & 0x7F) << shift;
          shift += 7;
          if (!(b & 0x80)) break;
        }
        g.v = v;
      }
      arr[len++] = get(g);
    }
  } else if (len < max) {
    arr[len++] = get(f);
  }
}

size_t encodeRouteDiscovery(const RouteDiscovery& rd, uint8_t* out, size_t cap) {
  pb::Writer w(out, cap);
  auto packedFixed = [&](uint32_t field, const uint32_t* a, uint8_t n) {
    if (!n) return;
    w.tag(field, pb::LEN);
    w.varint(n * 4u);
    for (uint8_t i = 0; i < n; i++) {
      uint8_t b[4] = {uint8_t(a[i]), uint8_t(a[i] >> 8), uint8_t(a[i] >> 16), uint8_t(a[i] >> 24)};
      w.raw(b, 4);
    }
  };
  auto packedInt = [&](uint32_t field, const int8_t* a, uint8_t n) {
    if (!n) return;
    uint8_t tmp[(MAX_ROUTE + 1) * 10];
    pb::Writer t(tmp, sizeof(tmp));
    for (uint8_t i = 0; i < n; i++) t.varint(uint64_t(int64_t(a[i])));
    w.bytes(field, tmp, t.size());
  };
  packedFixed(1, rd.route, rd.routeLen);
  packedInt(2, rd.snrTowards, rd.snrTowardsLen);
  packedFixed(3, rd.routeBack, rd.routeBackLen);
  packedInt(4, rd.snrBack, rd.snrBackLen);
  return w.ok() ? w.size() : 0;
}

bool decodeRouteDiscovery(const uint8_t* in, size_t n, RouteDiscovery& rd) {
  rd = RouteDiscovery();
  pb::Reader r(in, n);
  pb::Field f;
  auto u = [](const pb::Field& g) { return g.u32(); };
  auto s = [](const pb::Field& g) { return int8_t(int32_t(uint32_t(g.v))); };
  while (r.next(f)) {
    switch (f.num) {
      case 1: readRepeated(f, rd.route, rd.routeLen, MAX_ROUTE, u, pb::I32); break;
      case 2: readRepeated(f, rd.snrTowards, rd.snrTowardsLen, MAX_ROUTE + 1, s, pb::VARINT); break;
      case 3: readRepeated(f, rd.routeBack, rd.routeBackLen, MAX_ROUTE, u, pb::I32); break;
      case 4: readRepeated(f, rd.snrBack, rd.snrBackLen, MAX_ROUTE + 1, s, pb::VARINT); break;
    }
  }
  return !r.error();
}

size_t encodeNeighborInfo(const NeighborInfo& ni, uint32_t intervalSecs, uint8_t* out, size_t cap) {
  pb::Writer w(out, cap);
  w.u32(1, ni.nodeId);
  w.u32(3, intervalSecs);
  for (uint8_t i = 0; i < ni.count; i++) {
    uint8_t tmp[16];
    pb::Writer s(tmp, sizeof(tmp));
    s.u32(1, ni.neighbor[i]);
    s.f32(2, ni.snr[i]);
    w.bytes(4, tmp, s.size());
  }
  return w.ok() ? w.size() : 0;
}

bool decodeNeighborInfo(const uint8_t* in, size_t n, NeighborInfo& ni) {
  ni = NeighborInfo();
  pb::Reader r(in, n);
  pb::Field f;
  while (r.next(f)) {
    if (f.num == 1) ni.nodeId = f.u32();
    else if (f.num == 4 && f.wt == pb::LEN && ni.count < MAX_NEIGHBORS) {
      pb::Reader m(f.p, f.n);
      pb::Field g;
      uint32_t id = 0;
      float snr = 0;
      while (m.next(g)) {
        if (g.num == 1) id = g.u32();
        else if (g.num == 2) snr = g.f32();
      }
      ni.neighbor[ni.count] = id;
      ni.snr[ni.count] = snr;
      ni.count++;
    }
  }
  return !r.error();
}

bool decodeChannelUrl(const char* url, ChannelSet& out) {
  out = ChannelSet();
  const char* hash = strchr(url, '#');
  const char* b64 = hash ? hash + 1 : url;
  // Corta espaços e quebras de linha no fim (ficheiro de texto).
  char clean[1024];
  size_t n = 0;
  for (const char* p = b64; *p && n < sizeof(clean) - 1; p++)
    if (*p != ' ' && *p != '\n' && *p != '\r' && *p != '\t') clean[n++] = *p;
  clean[n] = 0;
  uint8_t raw[768];
  int len = base64Decode(clean, raw, sizeof(raw));
  if (len <= 0) return false;
  pb::Reader r(raw, size_t(len));
  pb::Field f;
  while (r.next(f)) {
    if (f.num == 1 && f.wt == pb::LEN && out.count < MAX_URL_CHANNELS) {
      UrlChannel& c = out.ch[out.count++];
      pb::Reader m(f.p, f.n);
      pb::Field g;
      while (m.next(g)) {
        if (g.num == 2 && g.wt == pb::LEN && g.n <= 32) { memcpy(c.psk, g.p, g.n); c.pskLen = uint8_t(g.n); }
        else if (g.num == 3 && g.wt == pb::LEN) g.str(c.name, sizeof(c.name));
        else if (g.num == 5) c.uplink = g.v != 0;
        else if (g.num == 6) c.downlink = g.v != 0;
        else if (g.num == 7 && g.wt == pb::LEN) {
          pb::Reader ms(g.p, g.n);
          pb::Field h;
          c.hasPrecision = true;
          while (ms.next(h))
            if (h.num == 1) c.positionPrecision = uint8_t(h.v > 32 ? 32 : h.v);
        }
      }
      if (m.error()) return false;
    } else if (f.num == 2 && f.wt == pb::LEN) {
      out.hasLora = true;
      out.usePreset = false;
      pb::Reader m(f.p, f.n);
      pb::Field g;
      while (m.next(g)) {
        switch (g.num) {
          case 1: out.usePreset = g.v != 0; break;
          case 2: out.modemPreset = uint8_t(g.v); break;
          case 7: out.region = uint8_t(g.v); break;
          case 8: out.hopLimit = uint8_t(g.v); break;
          case 10: out.txPower = int8_t(g.i32()); break;
          case 11: out.channelNum = uint16_t(g.v); break;
          case 13: out.rxBoostedGain = g.v != 0; break;
        }
      }
      if (m.error()) return false;
    }
  }
  return !r.error() && out.count > 0;
}

void nodeIdString(uint32_t num, char out[10]) { snprintf(out, 10, "!%08x", (unsigned)num); }

bool parseNodeId(const char* s, uint32_t& num) {
  if (*s == '!') s++;
  if (!*s) return false;
  uint32_t v = 0;
  int k = 0;
  for (; *s; s++, k++) {
    char c = *s;
    int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    if (d < 0 || k >= 8) return false;
    v = (v << 4) | uint32_t(d);
  }
  num = v;
  return true;
}

}  // namespace mesh
