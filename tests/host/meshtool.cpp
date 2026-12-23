// meshtool — expõe a camada portátil do protocolo na linha de comandos, para
// test_interop.py a comparar com a biblioteca Python oficial do Meshtastic.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app/config.h"
#include "mesh/meshproto.h"

using namespace mesh;

static int hexval(char c) { return c <= '9' ? c - '0' : (c | 32) - 'a' + 10; }
static size_t fromHex(const char* s, uint8_t* out) {
  size_t n = strlen(s) / 2;
  for (size_t i = 0; i < n; i++) out[i] = uint8_t(hexval(s[2 * i]) << 4 | hexval(s[2 * i + 1]));
  return n;
}
static void printHex(const uint8_t* p, size_t n) {
  for (size_t i = 0; i < n; i++) printf("%02x", p[i]);
  printf("\n");
}

static ChannelKey keyFrom(const char* b64) {
  uint8_t psk[32];
  int n = base64Decode(b64, psk, sizeof(psk));
  ChannelKey k;
  expandPsk(psk, n < 0 ? 0 : size_t(n), k);
  return k;
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  const char* cmd = argv[1];
  if (!strcmp(cmd, "hash")) {  // hash <name> <psk_b64>
    printf("%u\n", channelHash(argv[2], keyFrom(argv[3])));
  } else if (!strcmp(cmd, "freq")) {  // freq <regionCode> <presetCode> <name> [slot]
    const Region* r = regionByCode(uint8_t(atoi(argv[2])));
    const Preset* p = presetByCode(uint8_t(atoi(argv[3])));
    printf("%.4f %u\n", channelFrequency(*r, *p, argv[4], argc > 5 ? atoi(argv[5]) : 0), numChannels(*r, *p));
  } else if (!strcmp(cmd, "airtime")) {  // airtime <presetCode> <len>
    printf("%u\n", airtimeMs(*presetByCode(uint8_t(atoi(argv[2]))), size_t(atoi(argv[3]))));
  } else if (!strcmp(cmd, "text")) {  // text <psk> <chname> <from> <to> <id> <text> [replyId]
    ChannelKey k = keyFrom(argv[2]);
    Header h;
    h.from = strtoul(argv[4], 0, 0);
    h.to = strtoul(argv[5], 0, 0);
    h.id = strtoul(argv[6], 0, 0);
    h.hopLimit = 3; h.hopStart = 3; h.wantAck = h.to != BROADCAST;
    h.channelHash = channelHash(argv[3], k);
    h.relayNode = uint8_t(h.from);
    Data d;
    d.portnum = PORT_TEXT;
    d.payloadLen = uint16_t(strlen(argv[7]));
    memcpy(d.payload, argv[7], d.payloadLen);
    if (argc > 8) d.replyId = strtoul(argv[8], 0, 0);
    d.bitfield = 1; d.hasBitfield = true;
    uint8_t pkt[MAX_PACKET];
    packHeader(h, pkt);
    size_t n = encodeData(d, pkt + HEADER_LEN, MAX_PAYLOAD);
    cryptPayload(k, h.from, h.id, pkt + HEADER_LEN, n);
    printHex(pkt, HEADER_LEN + n);
  } else if (!strcmp(cmd, "decode")) {  // decode <psk> <hex>
    ChannelKey k = keyFrom(argv[2]);
    uint8_t pkt[512];
    size_t n = fromHex(argv[3], pkt);
    Header h;
    if (!unpackHeader(pkt, n, h)) { printf("ERR header\n"); return 1; }
    printf("to=%08x from=%08x id=%08x hl=%u hs=%u ack=%d hash=%u relay=%u\n", h.to, h.from, h.id, h.hopLimit,
           h.hopStart, h.wantAck, h.channelHash, h.relayNode);
    cryptPayload(k, h.from, h.id, pkt + HEADER_LEN, n - HEADER_LEN);
    Data d;
    if (!decodeData(pkt + HEADER_LEN, n - HEADER_LEN, d)) { printf("ERR data\n"); return 1; }
    printf("port=%u want_response=%d request_id=%u reply_id=%u payload=", d.portnum, d.wantResponse, d.requestId,
           d.replyId);
    printHex(d.payload, d.payloadLen);
    if (d.portnum == PORT_NODEINFO) {
      User u; decodeUser(d.payload, d.payloadLen, u);
      printf("user id=%s long=%s short=%s hw=%u role=%u\n", u.id, u.longName, u.shortName, u.hwModel, u.role);
    } else if (d.portnum == PORT_POSITION) {
      Position p; decodePosition(d.payload, d.payloadLen, p);
      printf("pos lat=%d lon=%d alt=%d time=%u sats=%u\n", p.latI, p.lonI, p.altitude, p.time, p.satsInView);
    } else if (d.portnum == PORT_TELEMETRY) {
      Telemetry t; decodeTelemetry(d.payload, d.payloadLen, t);
      printf("tele kind=%d bat=%u volt=%.3f chu=%.2f air=%.2f up=%u temp=%.2f\n", t.kind, t.device.batteryLevel,
             t.device.voltage, t.device.channelUtilization, t.device.airUtilTx, t.device.uptimeSeconds, t.env.temperature);
    } else if (d.portnum == PORT_TRACEROUTE) {
      RouteDiscovery r; decodeRouteDiscovery(d.payload, d.payloadLen, r);
      printf("route");
      for (int i = 0; i < r.routeLen; i++) printf(" %08x", r.route[i]);
      printf(" snr");
      for (int i = 0; i < r.snrTowardsLen; i++) printf(" %d", r.snrTowards[i]);
      printf(" back");
      for (int i = 0; i < r.routeBackLen; i++) printf(" %08x", r.routeBack[i]);
      printf("\n");
    } else if (d.portnum == PORT_ROUTING) {
      Routing r; decodeRouting(d.payload, d.payloadLen, r);
      printf("routing kind=%d err=%u\n", r.kind, r.errorReason);
    }
  } else if (!strcmp(cmd, "url")) {  // url <URL> → o que a importação faz à configuração
    config::reset();
    char err[64];
    int n = config::importChannelUrl(argv[2], err, sizeof(err));
    if (n < 0) { printf("ERR %s\n", err); return 1; }
    const Config& c = config::get();
    printf("n=%d region=%u preset=%u hop=%u slot=%u power=%d\n", n, c.region, c.preset, c.hopLimit, c.slot, c.txPower);
    for (int i = 0; i < MAX_CHANNELS; i++) {
      const ChannelCfg& ch = c.channel[i];
      char b64[64];
      base64Encode(ch.psk, ch.pskLen, b64, sizeof(b64));
      printf("ch%d en=%d name=%s psk=%s prec=%u hash=", i, ch.enabled, ch.name, ch.pskLen ? b64 : "-", ch.positionPrecision);
      ChannelKey k;
      expandPsk(ch.psk, ch.pskLen, k);
      const Preset* p = presetByCode(c.preset);
      printf("%u\n", channelHash(ch.name[0] ? ch.name : p->name, k));
    }
  } else if (!strcmp(cmd, "encode")) {  // encode <kind> → protobuf puro (hex) para o Python ler
    uint8_t out[256];
    size_t n = 0;
    const char* kind = argv[2];
    if (!strcmp(kind, "user")) {
      User u;
      strcpy(u.id, "!a1b2c3d4"); strcpy(u.longName, "FieldDeck Teste ção"); strcpy(u.shortName, "MDT");
      u.hwModel = HW_MODEL_T_DECK; u.role = ROLE_CLIENT_MUTE;
      n = encodeUser(u, out, sizeof(out));
    } else if (!strcmp(kind, "position")) {
      Position p;
      p.latI = 387223456; p.lonI = -91393456; p.hasLatLon = true;
      p.altitude = -12; p.hasAltitude = true; p.time = 1766200000; p.satsInView = 9; p.precisionBits = 32;
      n = encodePosition(p, out, sizeof(out));
    } else if (!strcmp(kind, "telemetry")) {
      Telemetry t; t.kind = Telemetry::DEVICE; t.time = 1766200000;
      t.device.hasBattery = t.device.hasVoltage = t.device.hasChUtil = t.device.hasAirTx = t.device.hasUptime = true;
      t.device.batteryLevel = 87; t.device.voltage = 4.05f; t.device.channelUtilization = 12.5f;
      t.device.airUtilTx = 1.25f; t.device.uptimeSeconds = 3600;
      n = encodeTelemetry(t, out, sizeof(out));
    } else if (!strcmp(kind, "route")) {
      RouteDiscovery r;
      r.route[0] = 0x11111111; r.route[1] = 0x22222222; r.routeLen = 2;
      r.snrTowards[0] = 24; r.snrTowards[1] = -10; r.snrTowards[2] = 5; r.snrTowardsLen = 3;
      n = encodeRouteDiscovery(r, out, sizeof(out));
    } else if (!strcmp(kind, "ack")) {
      n = encodeRoutingAck(0, out, sizeof(out));
    }
    printHex(out, n);
  }
  return 0;
}
