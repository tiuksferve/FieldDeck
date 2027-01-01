#include "mesh/router.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "app/platform.h"

// Resumos do sniffer no idioma das definições.
#define TR(pt, en) (config::get().lang ? (en) : (pt))

using namespace mesh;

static constexpr uint32_t SEEN_WINDOW_MS = 10UL * 60 * 1000;
static constexpr uint8_t MAX_ATTEMPTS = 3;
static constexpr uint32_t TRACE_TIMEOUT_MS = 60000;
static constexpr uint32_t TRACE_MIN_INTERVAL_MS = 30000;  // como no MeshDeckWeb
static constexpr uint32_t NODEINFO_REPLY_MIN_MS = 60000;
static constexpr uint32_t UNKNOWN_PROBE_MIN_MS = 30000;
static constexpr uint32_t BOT_REPLY_DELAY_MS = 1500;  // deixa sair o ACK antes
// Routing.Error (mesh.proto)
static constexpr uint8_t ERR_NO_CHANNEL = 6, ERR_TOO_LARGE = 7, ERR_PKI_UNKNOWN_PUBKEY = 35,
                         ERR_PKI_SEND_FAIL_PUBLIC_KEY = 39;

// ── arranque e configuração ─────────────────────────────────────────────────
void Mesh::begin(uint32_t localNum, RadioIface* radio, LocalInfoFn localInfo) {
  local_ = localNum;
  radio_ = radio;
  localInfo_ = localInfo;
  bootMs_ = platform::millis32();
  nodes_.setLocal(localNum);
  nodes_.touch(localNum, bootMs_);
  applyConfig();
  // Primeira NodeInfo 30 s depois de arrancar (dá tempo ao GPS e ao utilizador).
  nextNodeInfoMs_ = bootMs_ + 30000;
  nextTelemetryMs_ = bootMs_ + 90000;
  nextPositionMs_ = bootMs_ + 60000;
  nextNeighborMs_ = bootMs_ + 600000;  // dá tempo a ouvir os vizinhos
}

// Decifra com o primeiro canal cujo hash bate e que dê um Data válido; -1 se nenhum.
int Mesh::decrypt(const Header& h, const uint8_t* buf, size_t len, Data& d) const {
  if (len < HEADER_LEN) return -1;
  uint8_t plain[MAX_PAYLOAD];
  const size_t plen = len - HEADER_LEN;
  for (int i = findChannelByHash(h.channelHash, 0); i >= 0; i = findChannelByHash(h.channelHash, i + 1)) {
    memcpy(plain, buf + HEADER_LEN, plen);
    cryptPayload(key_[i], h.from, h.id, plain, plen);
    if (decodeData(plain, plen, d)) return i;
  }
  return -1;
}

bool Mesh::setPrivateKey(const uint8_t priv[32]) {
  uint8_t pub[32];
  if (!pki::publicFromPrivate(priv, pub)) return false;
  memcpy(priv_, priv, 32);
  pki::clampPrivate(priv_);
  memcpy(pub_, pub, 32);
  haveKey_ = true;
  for (SharedKey& k : shared_) k.num = 0;  // as partilhadas eram da chave antiga
  if (local_) updateLocalNode();
  return true;
}

bool Mesh::pkiActive() const { return haveKey_ && !config::get().isLicensed; }

// Como o Router::perhapsEncode do firmware: só os nossos, só DMs, nunca em
// modo radioamador, e não em portas que não fazem sentido cifrar.
bool Mesh::usePki(uint32_t to, uint16_t port) const {
  return pkiActive() && to != BROADCAST && to != local_ && port != PORT_TRACEROUTE && port != PORT_NODEINFO &&
         port != PORT_ROUTING && port != PORT_POSITION;
}

bool Mesh::peerKey(uint32_t num, uint8_t key[32]) {
  const Node* n = nodes_.get(num);
  if (!haveKey_ || !n || !n->hasPublicKey) return false;
  for (const SharedKey& k : shared_)
    if (k.num == num && memcmp(k.pub, n->publicKey, 32) == 0) { memcpy(key, k.key, 32); return true; }
  SharedKey& k = shared_[sharedNext_];
  if (!pki::sharedKey(priv_, n->publicKey, k.key)) return false;
  k.num = num;
  memcpy(k.pub, n->publicKey, 32);
  sharedNext_ = uint8_t((sharedNext_ + 1) % (sizeof(shared_) / sizeof(shared_[0])));
  memcpy(key, k.key, 32);
  return true;
}

bool Mesh::decryptPki(const Header& h, const uint8_t* buf, size_t len, Data& d) {
  if (h.channelHash != 0 || h.to != local_ || len <= HEADER_LEN + pki::OVERHEAD) return false;
  uint8_t key[32];
  if (!peerKey(h.from, key)) return false;
  uint8_t plain[MAX_PAYLOAD];
  const size_t n = len - HEADER_LEN;
  if (!pki::decrypt(key, h.from, h.id, buf + HEADER_LEN, n, plain)) return false;
  return decodeData(plain, n - pki::OVERHEAD, d) && d.portnum != PORT_UNKNOWN;
}

size_t Mesh::maxTextLen(uint32_t to, bool reply) const {
  // Data: portnum (2) + cabeçalho do payload (3) + bitfield (2) + reply_id (6).
  size_t room = MAX_PAYLOAD - 7 - (reply ? 6 : 0) - (usePki(to, PORT_TEXT) ? pki::OVERHEAD : 0);
  return room < MAX_DATA_PAYLOAD ? room : MAX_DATA_PAYLOAD;
}

void Mesh::applyConfig() {
  const Config& c = config::get();
  region_ = regionByCode(c.region);
  if (!region_) region_ = regionAt(0);
  preset_ = presetByCode(c.preset);
  if (!preset_) preset_ = presetAt(0);
  for (int i = 0; i < MAX_CHANNELS; i++) {
    const ChannelCfg& ch = c.channel[i];
    chOn_[i] = ch.enabled;
    snprintf(chName_[i], sizeof(chName_[i]), "%s", ch.name[0] ? ch.name : preset_->name);
    expandPsk(ch.psk, ch.pskLen, key_[i]);
    hash_[i] = channelHash(chName_[i], key_[i]);
  }
  // A frequência segue o nome do canal primário, como no firmware.
  freq_ = channelFrequency(*region_, *preset_, chName_[0], c.slot);
  updateLocalNode();
}

int Mesh::channelCount() const {
  int n = 0;
  for (bool on : chOn_) n += on;
  return n;
}

uint32_t Mesh::uptimeS() const { return (platform::millis32() - bootMs_) / 1000; }

void Mesh::updateLocalNode() {
  const Config& c = config::get();
  Node* me = nodes_.touch(local_, platform::millis32());
  me->hasUser = true;
  if (c.longName[0]) snprintf(me->longName, sizeof(me->longName), "%s", c.longName);
  else snprintf(me->longName, sizeof(me->longName), "FieldDeck %04x", unsigned(local_ & 0xFFFF));
  if (c.shortName[0]) snprintf(me->shortName, sizeof(me->shortName), "%s", c.shortName);
  else snprintf(me->shortName, sizeof(me->shortName), "%04x", unsigned(local_ & 0xFFFF));
  me->hwModel = HW_MODEL_T_DECK;
  me->role = c.role;
  me->hops = 0;
  me->hasPublicKey = haveKey_;
  memcpy(me->publicKey, pub_, 32);
  me->keyMismatch = false;
  if (localInfo_) {
    LocalInfo li;
    localInfo_(li);
    if (li.hasPos) {
      me->hasPos = true;
      me->latI = li.latI;
      me->lonI = li.lonI;
      if (li.hasAlt) me->alt = li.alt;
      me->sats = li.sats;
      me->posMs = platform::millis32();
    }
    me->hasMetrics = true;
    me->metrics.hasBattery = li.batteryPct >= 0;
    me->metrics.batteryLevel = li.batteryPct >= 0 ? uint32_t(li.batteryPct) : 0;
    me->metrics.hasVoltage = li.voltage > 0;
    me->metrics.voltage = li.voltage;
  }
  uint32_t now = platform::millis32();
  me->metrics.hasChUtil = me->metrics.hasAirTx = me->metrics.hasUptime = true;
  me->metrics.channelUtilization = metrics_.channelUtilization(now);
  me->metrics.airUtilTx = metrics_.airUtilTx(now);
  me->metrics.uptimeSeconds = uptimeS();
  me->lastHeardMs = now;
}

// ── receber ─────────────────────────────────────────────────────────────────
bool Mesh::isDuplicate(uint32_t from, uint32_t id, uint32_t now) {
  for (const Seen& s : seen_)
    if (s.id == id && s.from == from && s.ms && now - s.ms < SEEN_WINDOW_MS) return true;
  Seen& s = seen_[seenHead_];
  s.from = from;
  s.id = id;
  s.ms = now ? now : 1;
  seenHead_ = uint8_t((seenHead_ + 1) % (sizeof(seen_) / sizeof(seen_[0])));
  return false;
}

int Mesh::findChannelByHash(uint8_t hash, int start) const {
  for (int i = start; i < MAX_CHANNELS; i++)
    if (chOn_[i] && hash_[i] == hash) return i;
  return -1;
}

void Mesh::onReceive(const uint8_t* buf, size_t len, float snr, int16_t rssi) {
  const uint32_t now = platform::millis32();
  Header h;
  if (!unpackHeader(buf, len, h)) return;
  const int hops = h.hopsTaken();
  const uint32_t air = airtimeMs(*preset_, len);

  PacketLog pl;
  pl.ms = now;
  pl.epoch = platform::epoch();
  pl.from = h.from;
  pl.to = h.to;
  pl.id = h.id;
  pl.snr = snr;
  pl.rssi = rssi;
  pl.hops = int8_t(hops);
  pl.hopLimit = h.hopLimit;
  pl.hopStart = h.hopStart;
  pl.relayNode = h.relayNode;
  pl.len = uint8_t(len);
  pl.viaMqtt = h.viaMqtt;
  pl.wantAck = h.wantAck;

  if (h.from == local_) {
    // O nosso próprio pacote, retransmitido por alguém: confirmação implícita.
    metrics_.onRx(now, air, snr, rssi, hops, h.hopLimit, h.viaMqtt, true, 0, h.relayNode);
    handleOwnEcho(h);
    pl.duplicate = true;
    {
      Data d;
      int ci = decrypt(h, buf, len, d);
      if (ci >= 0) { pl.port = d.portnum; pl.channel = int8_t(ci); }
    }
    snprintf(pl.summary, sizeof(pl.summary), TR("eco nosso (relay %02x)", "our echo (relay %02x)"), h.relayNode);
    addLog(pl);
    return;
  }

  if (isDuplicate(h.from, h.id, now)) {
    metrics_.onDuplicate(now);
    cancelQueued(h.from, h.id);  // outro já retransmitiu: não vale a pena nós
    pl.duplicate = true;
    snprintf(pl.summary, sizeof(pl.summary), TR("duplicado", "duplicate"));
    addLog(pl);
    return;
  }

  if (h.viaMqtt && config::get().ignoreMqtt) {  // LoRa.ignore_mqtt
    snprintf(pl.summary, sizeof(pl.summary), TR("MQTT ignorado", "MQTT ignored"));
    addLog(pl);
    return;
  }

  Data d;
  // Como o firmware: tenta primeiro a PKI (DM para nós com hash 0), depois os canais.
  const bool viaPki = decryptPki(h, buf, len, d);
  const int chIdx = viaPki ? 0 : decrypt(h, buf, len, d);

  Node* n = nodes_.touch(h.from, now);
  nodes_.heard(*n, now, platform::epoch(), snr, rssi, hops, h.viaMqtt, chIdx >= 0 ? d.portnum : 0, h.id);
  metrics_.onRx(now, air, snr, rssi, hops, h.hopLimit, h.viaMqtt, chIdx >= 0, chIdx >= 0 ? d.portnum : 0,
                h.relayNode);

  if (chIdx < 0) {
    pl.port = 0xFFFF;
    if (h.channelHash == 0 && h.to == local_) {
      const bool known = n->hasPublicKey;
      snprintf(pl.summary, sizeof(pl.summary), known ? TR("PKI: falhou a decifrar", "PKI: decrypt failed") : TR("PKI: chave do emissor desconhecida", "PKI: unknown sender key"));
      // Como o ReliableRouter: NAK no primário. Sem a chave dele pedimos-lhe
      // a NodeInfo (e vai a nossa, com a nossa chave).
      if (h.wantAck) sendNak(h, known ? ERR_NO_CHANNEL : ERR_PKI_UNKNOWN_PUBKEY);
      if (!known && (!lastUnknownProbeMs_ || now - lastUnknownProbeMs_ > UNKNOWN_PROBE_MIN_MS)) {
        lastUnknownProbeMs_ = now;
        sendNodeInfo(h.from, true);
      }
    } else {
      snprintf(pl.summary, sizeof(pl.summary), TR("canal desconhecido #%u", "unknown channel #%u"), h.channelHash);
      if (h.to == local_ && h.wantAck) sendNak(h, ERR_NO_CHANNEL);
    }
    addLog(pl);
    maybeRebroadcast(h, buf, len, snr, -1, nullptr);
    return;
  }
  pl.port = d.portnum;
  pl.channel = int8_t(chIdx);
  dispatch(h, d, chIdx, snr, rssi, pl);
  if (viaPki) {
    if (Message* m = msgs_.findById(h.id, h.from)) m->pki = true;
    char tmp[sizeof(pl.summary)];
    snprintf(tmp, sizeof(tmp), "PKI %.*s", int(sizeof(tmp) - 5), pl.summary);
    memcpy(pl.summary, tmp, sizeof(tmp));
  }
  if (observer_ && (h.to == local_ || h.to == BROADCAST)) observer_->onPacket(h, d, chIdx, snr, rssi, viaPki);
  addLog(pl);
  maybeRebroadcast(h, buf, len, snr, chIdx, &d);
}

void Mesh::dispatch(const Header& h, const Data& d, int chIdx, float snr, int16_t rssi, PacketLog& pl) {
  const uint32_t now = platform::millis32();
  Node* n = nodes_.get(h.from);
  const bool toUs = h.to == local_;
  const bool toUsOrAll = toUs || h.to == BROADCAST;

  switch (d.portnum) {
    case PORT_TEXT: {
      snprintf(pl.summary, sizeof(pl.summary), "%.*s", int(d.payloadLen < 40 ? d.payloadLen : 40),
               (const char*)d.payload);
      if (toUsOrAll) handleText(h, d, chIdx, snr, rssi);
      break;
    }
    case PORT_NODEINFO: {
      User u;
      if (decodeUser(d.payload, d.payloadLen, u)) {
        nodes_.setUser(*n, u);
        snprintf(pl.summary, sizeof(pl.summary), "%s (%s)", u.longName, u.shortName);
      }
      if (d.wantResponse && toUsOrAll && (!lastNodeInfoReplyMs_ || now - lastNodeInfoReplyMs_ > NODEINFO_REPLY_MIN_MS)) {
        lastNodeInfoReplyMs_ = now;
        sendNodeInfo(h.from, false);
      }
      break;
    }
    case PORT_POSITION: {
      Position p;
      if (decodePosition(d.payload, d.payloadLen, p) && p.hasLatLon) {
        nodes_.setPosition(*n, p, now);
        snprintf(pl.summary, sizeof(pl.summary), "%.5f,%.5f", p.lat(), p.lon());
      }
      if (d.wantResponse && toUs) sendPosition(h.from, false);
      break;
    }
    case PORT_TELEMETRY: {
      Telemetry t;
      if (decodeTelemetry(d.payload, d.payloadLen, t)) {
        nodes_.setTelemetry(*n, t, now);
        if (t.kind == Telemetry::DEVICE) {
          char bat[8] = "-";
          if (t.device.hasBattery) {
            if (t.device.batteryLevel > 100) snprintf(bat, sizeof(bat), "USB");
            else snprintf(bat, sizeof(bat), "%u%%", unsigned(t.device.batteryLevel));
          }
          snprintf(pl.summary, sizeof(pl.summary), "bat %s %.2fV ChU %.1f%%", bat, t.device.voltage,
                   t.device.channelUtilization);
        }
        else if (t.kind == Telemetry::ENVIRONMENT)
          snprintf(pl.summary, sizeof(pl.summary), "%.1fC %.0f%%", t.env.temperature, t.env.humidity);
      }
      break;
    }
    case PORT_ROUTING:
      snprintf(pl.summary, sizeof(pl.summary), "req %08x", unsigned(d.requestId));
      if (toUs) handleRouting(h, d);
      break;
    case PORT_TRACEROUTE:
      snprintf(pl.summary, sizeof(pl.summary), d.requestId ? TR("resposta", "reply") : TR("pedido -> %08x", "request -> %08x"), unsigned(h.to));
      handleTraceroute(h, d, chIdx, snr);
      break;
    case PORT_NEIGHBORINFO: {
      NeighborInfo ni;
      if (decodeNeighborInfo(d.payload, d.payloadLen, ni)) {
        for (uint8_t i = 0; i < ni.count; i++) metrics_.onLink(ni.nodeId ? ni.nodeId : h.from, ni.neighbor[i], ni.snr[i], now);
        snprintf(pl.summary, sizeof(pl.summary), TR("%u vizinhos", "%u neighbours"), ni.count);
      }
      break;
    }
    default:
      snprintf(pl.summary, sizeof(pl.summary), "%s", portName(d.portnum));
      break;
  }

  // Quem pediu ACK a nós (e não é ele próprio um ACK) recebe-o.
  if (toUs && h.wantAck && d.portnum != PORT_ROUTING) sendAck(h, chIdx);

  // Nó novo sem nome: apresentamo-nos e pedimos a NodeInfo dele.
  if (n && !n->hasUser && d.portnum != PORT_NODEINFO && d.portnum != PORT_ROUTING && !h.viaMqtt &&
      (!lastUnknownProbeMs_ || now - lastUnknownProbeMs_ > UNKNOWN_PROBE_MIN_MS)) {
    lastUnknownProbeMs_ = now;
    sendNodeInfo(h.from, true);
  }
}

void Mesh::handleText(const Header& h, const Data& d, int chIdx, float snr, int16_t rssi) {
  // Já a temos (p. ex. retransmitida por outro nó depois de reiniciarmos).
  if (msgs_.findById(h.id, h.from)) return;
  Message m;
  m.id = h.id;
  m.from = h.from;
  m.to = h.to;
  m.isDm = h.to == local_;
  m.channel = int8_t(chIdx);
  m.ms = platform::millis32();
  m.epoch = platform::epoch();
  m.snr = snr;
  m.rssi = rssi;
  m.hops = int8_t(h.hopsTaken());
  m.viaMqtt = h.viaMqtt;
  m.replyId = d.replyId;
  m.status = MSG_RECEIVED;
  size_t n = d.payloadLen < MAX_TEXT - 1 ? d.payloadLen : MAX_TEXT - 1;
  memcpy(m.text, d.payload, n);
  m.text[n] = 0;
  msgs_.add(m);

  // Automações (o T-Deck responde sozinho, como o servidor do MeshDeckWeb).
  autom::Request rq;
  rq.from = h.from;
  rq.text = m.text;
  rq.channel = m.isDm ? -1 : chIdx;
  rq.packetId = h.id;
  rq.replyId = d.replyId;
  rq.viaMqtt = h.viaMqtt;
  rq.hops = h.hopsTaken();
  rq.snr = snr;
  rq.rssi = rssi;
  autom::View v;
  v.nodes = &nodes_;
  v.cfg = &config::get();
  v.nowMs = m.ms;
  uint32_t ep = platform::epoch();
  v.localEpoch = ep ? ep + platform::tzOffsetMin() * 60 : 0;
  LocalInfo li;
  if (localInfo_) localInfo_(li);
  v.hasMyPos = li.hasPos;
  v.lat = li.latI * 1e-7;
  v.lon = li.lonI * 1e-7;
  v.hasAlt = li.hasAlt;
  v.alt = li.alt;
  v.batteryPct = li.batteryPct;
  v.voltage = li.voltage;
  v.uptimeS = uptimeS();
  v.chUtil = metrics_.channelUtilization(m.ms);
  v.airTx = metrics_.airUtilTx(m.ms);
  autom::Decision dec;
  if (bot_.handle(rq, v, dec) && dec.outcome == autom::SENT) {
    ConvKey k;
    k.dm = dec.channel < 0;
    k.channel = int8_t(dec.channel < 0 ? chIdx : dec.channel);
    k.peer = dec.to;
    if (Message* sent = sendText(k, dec.reply, dec.replyId)) sent->bot = true;
  }
}

void Mesh::handleRouting(const Header& h, const Data& d) {
  Routing r;
  if (!decodeRouting(d.payload, d.payloadLen, r) || r.kind != Routing::ERROR) return;
  const uint32_t now = platform::millis32();
  // O destino não conhece a nossa chave: mandamos-lhe a NodeInfo (como o firmware).
  if (r.errorReason == ERR_PKI_UNKNOWN_PUBKEY && haveKey_) sendNodeInfo(h.from, false);
  for (PendingAck& p : pending_) {
    if (!p.used || p.id != d.requestId) continue;
    Message* m = msgs_.findById(p.id, local_);
    bool ok = r.errorReason == 0;
    // ACK de outro nó que não o destino = só confirmou o 1.º salto.
    if (ok && h.from != p.to) {
      p.heardRelay = true;
      if (m && m->status == MSG_SENT) { m->status = MSG_RELAYED; msgs_.touch(); }
      return;
    }
    if (m) {
      m->status = ok ? MSG_DELIVERED : MSG_FAILED;
      m->errorReason = r.errorReason;
      m->ackMs = now - p.firstSentMs;
      msgs_.touch();
    }
    metrics_.onDmResult(ok, now - p.firstSentMs);
    p.used = false;
    return;
  }
  // ACK que chega depois de desistirmos: ainda assim foi entregue.
  if (Message* m = msgs_.findById(d.requestId, local_)) {
    if (r.errorReason == 0 && m->isDm && h.from == m->to && m->status != MSG_DELIVERED) {
      m->status = MSG_DELIVERED;
      msgs_.touch();
    }
  }
}

void Mesh::handleOwnEcho(const Header& h) {
  if (observer_ && h.to == BROADCAST) observer_->onSendResult(h.id, h.to, 0, true);
  Message* m = msgs_.findById(h.id, local_);
  if (m && !m->isDm && m->status == MSG_SENT) {
    m->status = MSG_RELAYED;
    metrics_.onChannelConfirmed();
    msgs_.touch();
  }
  for (PendingAck& p : pending_) {
    if (p.used && p.id == h.id) {
      p.heardRelay = true;  // o 1.º salto pegou: deixa de repetir, espera o ACK
      if (m && m->status == MSG_SENT) { m->status = MSG_RELAYED; msgs_.touch(); }
    }
  }
}

void Mesh::handleTraceroute(const Header& h, const Data& d, int chIdx, float snr) {
  RouteDiscovery rd;
  if (!decodeRouteDiscovery(d.payload, d.payloadLen, rd)) return;
  const uint32_t now = platform::millis32();
  if (h.to != local_) return;  // intermediário: tratado em maybeRebroadcast
  if (d.requestId == 0 || d.wantResponse) {
    // Somos o destino: junta o nosso SNR e responde pelo mesmo canal.
    if (rd.snrTowardsLen <= MAX_ROUTE) rd.snrTowards[rd.snrTowardsLen++] = int8_t(lroundf(snr * 4));
    Data r;
    r.portnum = PORT_TRACEROUTE;
    r.requestId = h.id;
    r.payloadLen = uint16_t(encodeRouteDiscovery(rd, r.payload, sizeof(r.payload)));
    sendData(h.from, chIdx, r, false);
    return;
  }
  if (trace_.phase == TraceState::WAITING && d.requestId == trace_.requestId) {
    trace_.rd = rd;
    trace_.snrBackLocal = snr;
    if (trace_.rd.snrBackLen <= MAX_ROUTE) trace_.rd.snrBack[trace_.rd.snrBackLen++] = int8_t(lroundf(snr * 4));
    trace_.phase = TraceState::DONE;
    trace_.doneMs = now;
  }
}

void Mesh::maybeRebroadcast(const Header& h, const uint8_t* buf, size_t len, float snr, int chIdx, const Data* d) {
  const Config& c = config::get();
  if (c.role != ROLE_CLIENT) return;  // CLIENT_MUTE não retransmite
  if (h.to == local_ || h.hopLimit == 0 || h.viaMqtt) return;
  uint8_t out[MAX_PACKET];
  memcpy(out, buf, len);
  Header nh = h;
  nh.hopLimit = uint8_t(h.hopLimit - 1);
  nh.relayNode = uint8_t(local_ & 0xFF);
  packHeader(nh, out);
  size_t outLen = len;
  // Traceroute que passa por nós: acrescenta-nos à rota e o SNR com que o ouvimos.
  if (d && chIdx >= 0 && d->portnum == PORT_TRACEROUTE) {
    RouteDiscovery rd;
    if (decodeRouteDiscovery(d->payload, d->payloadLen, rd)) {
      bool back = d->requestId != 0;
      uint32_t* route = back ? rd.routeBack : rd.route;
      uint8_t& rlen = back ? rd.routeBackLen : rd.routeLen;
      int8_t* snrs = back ? rd.snrBack : rd.snrTowards;
      uint8_t& slen = back ? rd.snrBackLen : rd.snrTowardsLen;
      if (rlen < MAX_ROUTE) route[rlen++] = local_;
      if (slen <= MAX_ROUTE) snrs[slen++] = int8_t(lroundf(snr * 4));
      Data nd = *d;
      nd.payloadLen = uint16_t(encodeRouteDiscovery(rd, nd.payload, sizeof(nd.payload)));
      size_t n = encodeData(nd, out + HEADER_LEN, MAX_PAYLOAD);
      if (n) {
        cryptPayload(key_[chIdx], h.from, h.id, out + HEADER_LEN, n);
        outLen = HEADER_LEN + n;
      }
    }
  }
  enqueue(out, outLen, h.from, h.id, txDelayMs(snr), true, false);
}

// ── enviar ──────────────────────────────────────────────────────────────────
uint32_t Mesh::newId() {
  uint32_t id;
  do id = platform::random32(); while (id == 0);
  return id;
}

uint32_t Mesh::txDelayMs(float snr) const {
  // Como o firmware: SNR alto espera mais (quem está longe retransmite primeiro).
  const float tsym = float(1u << preset_->sf) / preset_->bwKHz;
  const uint32_t slot = uint32_t(2.5f * tsym + 7.0f);
  float s = snr < -20 ? -20 : snr > 10 ? 10 : snr;
  int cw = 3 + int((s + 20) * 5 / 30 + 0.5f);  // 3 … 8
  return 2 * 8 * slot + (platform::random32() % (1u << cw)) * slot;
}

uint32_t Mesh::ackTimeoutMs() const {
  uint32_t a = airtimeMs(*preset_, 64);
  uint32_t t = a * 2 * (config::get().hopLimit + 1) + 4000;
  return t < 8000 ? 8000 : t;
}

bool Mesh::sendData(uint32_t to, int chIdx, Data& d, bool wantAck, uint32_t* outId, uint32_t delayMs,
                    uint8_t hopLimit, uint32_t fixedId) {
  if (chIdx < 0 || chIdx >= MAX_CHANNELS || !chOn_[chIdx]) chIdx = 0;
  Header h;
  h.to = to;
  h.from = local_;
  h.id = fixedId ? fixedId : newId();
  h.hopLimit = h.hopStart = hopLimit ? hopLimit : config::get().hopLimit;
  h.wantAck = wantAck;
  h.channelHash = hash_[chIdx];
  h.relayNode = uint8_t(local_ & 0xFF);
  if (!d.hasBitfield) {
    d.hasBitfield = true;
    d.bitfield = config::get().okToMqtt ? 1 : 0;  // bit 0 = OK_TO_MQTT (para os gateways)
  }
  lastSendError_ = 0;
  const bool pkiOut = usePki(to, d.portnum);
  uint8_t key[32];
  if (pkiOut && !peerKey(to, key)) {
    // O firmware 2.7 recusa DMs sem PKI ("refusing to send legacy DM").
    lastSendError_ = ERR_PKI_SEND_FAIL_PUBLIC_KEY;
    return false;
  }
  if (pkiOut) h.channelHash = 0;
  uint8_t buf[MAX_PACKET];
  size_t n = encodeData(d, buf + HEADER_LEN, MAX_PAYLOAD - (pkiOut ? pki::OVERHEAD : 0));
  if (!n) { lastSendError_ = ERR_TOO_LARGE; return false; }
  packHeader(h, buf);
  if (pkiOut) {
    if (!pki::encrypt(key, h.from, h.id, platform::random32(), buf + HEADER_LEN, n, buf + HEADER_LEN)) {
      lastSendError_ = ERR_PKI_SEND_FAIL_PUBLIC_KEY;
      return false;
    }
    n += pki::OVERHEAD;
  } else {
    cryptPayload(key_[chIdx], h.from, h.id, buf + HEADER_LEN, n);
  }
  // Os nossos próprios pacotes não devem voltar como "novos" quando os ouvimos.
  isDuplicate(h.from, h.id, platform::millis32());
  if (outId) *outId = h.id;
  if (wantAck && to != BROADCAST) {
    for (PendingAck& p : pending_) {
      if (p.used) continue;
      p = PendingAck();
      p.used = true;
      p.id = h.id;
      p.to = to;
      p.len = uint8_t(HEADER_LEN + n);
      memcpy(p.frame, buf, p.len);
      p.firstSentMs = platform::millis32() + delayMs;
      p.nextRetryMs = p.firstSentMs + ackTimeoutMs();
      p.attempts = 1;
      break;
    }
  }
  return enqueue(buf, HEADER_LEN + n, h.from, h.id, delayMs, false, true);
}

bool Mesh::enqueue(const uint8_t* buf, size_t len, uint32_t from, uint32_t id, uint32_t delayMs, bool rebroadcast,
                   bool own) {
  for (Outgoing& o : queue_) {
    if (o.used) continue;
    o.used = true;
    memcpy(o.buf, buf, len);
    o.len = uint8_t(len);
    o.notBeforeMs = platform::millis32() + delayMs;
    o.from = from;
    o.id = id;
    o.rebroadcast = rebroadcast;
    o.own = own;
    return true;
  }
  return false;  // fila cheia: a rede está demasiado ocupada para nós
}

void Mesh::cancelQueued(uint32_t from, uint32_t id) {
  for (Outgoing& o : queue_)
    if (o.used && o.rebroadcast && o.from == from && o.id == id) o.used = false;
}

size_t Mesh::queueLength() const {
  size_t n = 0;
  for (const Outgoing& o : queue_) n += o.used;
  return n;
}

void Mesh::forceQueueNow() {
  for (Outgoing& o : queue_) o.notBeforeMs = platform::millis32();
}

void Mesh::sendAck(const Header& h, int chIdx, uint8_t error) {
  Data d;
  d.portnum = PORT_ROUTING;
  d.requestId = h.id;
  d.payloadLen = uint16_t(encodeRoutingAck(error, d.payload, sizeof(d.payload)));
  // Volta com tantos saltos quantos o pedido gastou (+1 de margem), como o firmware.
  int used = h.hopsTaken();
  uint8_t hl = used >= 0 ? uint8_t(used + 1 > 7 ? 7 : used + 1) : config::get().hopLimit;
  sendData(h.from, chIdx, d, false, nullptr, 0, hl);
}

void Mesh::sendNak(const Header& h, uint8_t error) { sendAck(h, 0, error); }

Message* Mesh::sendText(const ConvKey& conv, const char* text, uint32_t replyId) {
  size_t len = strlen(text);
  if (!len) return nullptr;
  const uint32_t dest = conv.dm ? conv.peer : BROADCAST;
  const size_t cap = maxTextLen(dest, replyId != 0);
  if (len > cap) {
    len = cap;
    while (len && (uint8_t(text[len]) & 0xC0) == 0x80) len--;  // não corta um carácter UTF-8 a meio
  }
  Data d;
  d.portnum = PORT_TEXT;
  memcpy(d.payload, text, len);
  d.payloadLen = uint16_t(len);
  d.replyId = replyId;
  const uint32_t to = conv.dm ? conv.peer : BROADCAST;
  uint32_t id = 0;
  // Respostas automáticas esperam um pouco para o ACK do pedido sair primeiro.
  uint32_t delay = replyId ? BOT_REPLY_DELAY_MS : 0;
  if (!sendData(to, conv.channel, d, conv.dm, &id, delay)) {
    if (lastSendError_ != ERR_PKI_SEND_FAIL_PUBLIC_KEY) return nullptr;
    // Fica no ecrã como falhada, com a razão, e pedimos a NodeInfo (com a chave) ao destino.
    const uint8_t err = lastSendError_;
    Message* m = recordText(newId(), to, conv.channel, d, replyId);
    m->status = MSG_FAILED;
    m->errorReason = err;
    msgs_.touch();
    sendNodeInfo(to, true);
    lastSendError_ = err;
    return m;
  }
  if (observer_) observer_->onLocalText(id, to, conv.channel, d);
  Message* m = recordText(id, to, conv.channel, d, replyId);
  m->pki = usePki(to, PORT_TEXT);
  return m;
}

Message* Mesh::recordText(uint32_t id, uint32_t to, int chIdx, const Data& d, uint32_t replyId) {
  Message m;
  m.id = id;
  m.from = local_;
  m.to = to;
  m.isDm = to != BROADCAST;
  m.channel = int8_t(chIdx);
  m.ms = platform::millis32();
  m.epoch = platform::epoch();
  m.replyId = replyId;
  m.status = MSG_QUEUED;
  const size_t len = d.payloadLen < MAX_TEXT - 1 ? d.payloadLen : MAX_TEXT - 1;
  memcpy(m.text, d.payload, len);
  m.text[len] = 0;
  if (m.isDm) metrics_.onDmSent();
  else metrics_.onChannelSent();
  return &msgs_.add(m);
}

bool Mesh::sendFromApp(uint32_t to, int chIdx, Data& d, bool wantAck, uint32_t id, uint8_t hopLimit) {
  if (chIdx < 0 || chIdx >= MAX_CHANNELS || !chOn_[chIdx]) chIdx = 0;
  if (hopLimit > 7) hopLimit = 7;
  uint32_t outId = 0;
  if (!sendData(to, chIdx, d, wantAck, &outId, 0, hopLimit, id)) return false;
  // As mensagens de texto da app aparecem também no ecrã do T-Deck.
  if (d.portnum == PORT_TEXT && d.payloadLen) recordText(outId, to, chIdx, d, d.replyId);
  return true;
}

bool Mesh::startTraceroute(uint32_t dest) {
  const uint32_t now = platform::millis32();
  if (trace_.phase == TraceState::WAITING) return false;
  if (lastTraceMs_ && now - lastTraceMs_ < TRACE_MIN_INTERVAL_MS) return false;
  Data d;
  d.portnum = PORT_TRACEROUTE;
  d.wantResponse = true;
  RouteDiscovery rd;
  d.payloadLen = uint16_t(encodeRouteDiscovery(rd, d.payload, sizeof(d.payload)));
  uint32_t id = 0;
  if (!sendData(dest, 0, d, false, &id)) return false;
  trace_ = TraceState();
  trace_.phase = TraceState::WAITING;
  trace_.target = dest;
  trace_.requestId = id;
  trace_.startedMs = now;
  lastTraceMs_ = now;
  return true;
}

void Mesh::sendNodeInfo(uint32_t dest, bool wantResponse) {
  updateLocalNode();
  const Node* me = nodes_.get(local_);
  User u;
  nodeIdString(local_, u.id);
  snprintf(u.longName, sizeof(u.longName), "%s", me->longName);
  snprintf(u.shortName, sizeof(u.shortName), "%s", me->shortName);
  u.hwModel = HW_MODEL_T_DECK;
  u.role = config::get().role;
  u.isLicensed = config::get().isLicensed;
  if (pkiActive()) {  // em modo radioamador não há cifra, nem chave anunciada
    memcpy(u.publicKey, pub_, 32);
    u.publicKeyLen = 32;
  }
  Data d;
  d.portnum = PORT_NODEINFO;
  d.wantResponse = wantResponse;
  d.payloadLen = uint16_t(encodeUser(u, d.payload, sizeof(d.payload)));
  sendData(dest, 0, d, false);
}

bool Mesh::sendPosition(uint32_t dest, bool wantResponse) {
  LocalInfo li;
  if (localInfo_) localInfo_(li);
  const uint8_t prec = config::get().channel[0].positionPrecision;
  Position p;
  if (li.hasPos && prec) {
    p.hasLatLon = true;
    p.latI = li.latI;
    p.lonI = li.lonI;
    if (prec < 32) {
      // Como o firmware: corta os bits baixos e põe no meio da quadrícula.
      uint32_t mask = UINT32_MAX << (32 - prec);
      p.latI = int32_t((uint32_t(p.latI) & mask) + (1u << (31 - prec)));
      p.lonI = int32_t((uint32_t(p.lonI) & mask) + (1u << (31 - prec)));
    }
    p.precisionBits = prec;
    if (li.hasAlt) { p.hasAltitude = true; p.altitude = li.alt; }
    p.satsInView = li.sats;
    p.pdop = li.pdop;
    p.groundSpeed = uint32_t(li.speedKmh / 3.6f + 0.5f);
    p.groundTrack = uint32_t(li.courseDeg * 1e5f);
  } else if (!wantResponse) {
    return false;  // sem posição não há nada para difundir
  }
  p.time = platform::epoch();
  Data d;
  d.portnum = PORT_POSITION;
  d.wantResponse = wantResponse;
  d.payloadLen = uint16_t(encodePosition(p, d.payload, sizeof(d.payload)));
  return sendData(dest, 0, d, false);
}

void Mesh::sendTelemetry() {
  updateLocalNode();
  const Node* me = nodes_.get(local_);
  Telemetry t;
  t.kind = Telemetry::DEVICE;
  t.time = platform::epoch();
  t.device = me->metrics;
  Data d;
  d.portnum = PORT_TELEMETRY;
  d.payloadLen = uint16_t(encodeTelemetry(t, d.payload, sizeof(d.payload)));
  sendData(BROADCAST, 0, d, false);
}

bool Mesh::neighborLoraOk() const {
  const ChannelCfg& ch = config::get().channel[0];
  const bool defName = !ch.name[0] || !strcmp(ch.name, preset_->name);
  const bool defKey = ch.pskLen == 1 && ch.psk[0] == 1;
  return !(defName && defKey) || freq_ != channelFrequency(*region_, *preset_, preset_->name, 0);
}

bool Mesh::sendNeighborInfo() {
  const NeighborCfg& nc = config::get().neighbor;
  const uint32_t now = platform::millis32();
  NeighborInfo ni;
  ni.nodeId = local_;
  for (size_t i = 0; i < nodes_.count(); i++) {
    const Node& n = nodes_.at(i);
    if (n.num == local_ || n.hops != 0 || n.viaMqtt || !n.lastHeardMs || (now - n.lastHeardMs) / 1000 > nc.secs * 2) continue;
    // Com mais de 10, ficam os que se ouvem melhor.
    int at = ni.count;
    if (ni.count == MAX_NEIGHBORS) {
      at = 0;
      for (int k = 1; k < int(MAX_NEIGHBORS); k++) if (ni.snr[k] < ni.snr[at]) at = k;
      if (ni.snr[at] >= n.snr) continue;
    } else {
      ni.count++;
    }
    ni.neighbor[at] = n.num;
    ni.snr[at] = n.snr;
  }
  if (!ni.count) return false;
  Data d;
  d.portnum = PORT_NEIGHBORINFO;
  d.payloadLen = uint16_t(encodeNeighborInfo(ni, nc.secs, d.payload, sizeof(d.payload)));
  if (!d.payloadLen) return false;
  if (observer_) {
    Header h;
    h.from = local_;
    h.to = BROADCAST;
    h.id = newId();
    observer_->onPacket(h, d, 0, 0, 0, false);
  }
  if (nc.overLora && neighborLoraOk()) sendData(BROADCAST, 0, d, false);
  return true;
}

bool Mesh::canTransmit(size_t len, uint32_t now) {
  if (!radio_->txAllowed(len)) return false;
  if (region_->dutyCycle >= 100) return true;
  const uint32_t limitMs = uint32_t(region_->dutyCycle / 100.0f * 3600000.0f);
  return metrics_.txAirLastHourMs(now) + airtimeMs(*preset_, len) <= limitMs;
}

void Mesh::periodic(uint32_t now) {
  const Config& c = config::get();
  if (c.nodeInfoMin && int32_t(now - nextNodeInfoMs_) >= 0) {
    nextNodeInfoMs_ = now + c.nodeInfoMin * 60000UL;
    sendNodeInfo();
  }
  if (c.positionMin && int32_t(now - nextPositionMs_) >= 0) {
    nextPositionMs_ = now + c.positionMin * 60000UL;
    sendPosition();
  }
  if (c.telemetryMin && int32_t(now - nextTelemetryMs_) >= 0) {
    nextTelemetryMs_ = now + c.telemetryMin * 60000UL;
    sendTelemetry();
  }
  if (c.neighbor.enabled && int32_t(now - nextNeighborMs_) >= 0)
    // Sem vizinhos ainda, tenta-se daí a 10 minutos.
    nextNeighborMs_ = now + (sendNeighborInfo() ? c.neighbor.secs * 1000UL : 600000UL);
}

void Mesh::loop() {
  const uint32_t now = platform::millis32();
  metrics_.tick(now);
  periodic(now);

  // Retransmissões das DMs sem ACK.
  for (PendingAck& p : pending_) {
    if (!p.used || int32_t(now - p.nextRetryMs) < 0) continue;
    if (p.attempts >= MAX_ATTEMPTS || p.heardRelay) {
      // Esgotou: sem ACK do destino é falha (como no MeshDeckWeb).
      if (Message* m = msgs_.findById(p.id, local_)) {
        if (m->status != MSG_DELIVERED) {
          m->status = MSG_FAILED;
          m->errorReason = 5;  // MAX_RETRANSMIT
          msgs_.touch();
        }
      }
      metrics_.onDmResult(false, 0);
      if (observer_) observer_->onSendResult(p.id, p.to, 5, false);
      p.used = false;
      continue;
    }
    p.attempts++;
    p.nextRetryMs = now + ackTimeoutMs();
    if (p.attempts == MAX_ATTEMPTS) p.nextRetryMs += ackTimeoutMs();  // última espera mais longa
    enqueue(p.frame, p.len, local_, p.id, 0, false, true);
  }

  if (trace_.phase == TraceState::WAITING && now - trace_.startedMs > TRACE_TIMEOUT_MS)
    trace_.phase = TraceState::TIMEOUT;

  // Envia o mais antigo que já pode sair.
  Outgoing* next = nullptr;
  for (Outgoing& o : queue_)
    if (o.used && int32_t(now - o.notBeforeMs) >= 0 && (!next || int32_t(next->notBeforeMs - o.notBeforeMs) > 0))
      next = &o;
  if (!next || !radio_) return;
  if (radio_->channelBusy()) {
    next->notBeforeMs = now + 100 + platform::random32() % 400;
    return;
  }
  if (!canTransmit(next->len, now)) {
    dutyBlocked_ = true;
    if (next->rebroadcast) next->used = false;  // retransmissões não esperam
    else next->notBeforeMs = now + 30000;
    return;
  }
  dutyBlocked_ = false;
  const uint32_t air = airtimeMs(*preset_, next->len);
  bool ok = radio_->transmit(next->buf, next->len);
  next->used = false;
  if (!ok) return;
  metrics_.onTx(now, air, next->rebroadcast);

  Header h;
  unpackHeader(next->buf, next->len, h);
  if (next->own) {
    if (Message* m = msgs_.findById(h.id, local_)) {
      if (m->status == MSG_QUEUED) { m->status = MSG_SENT; msgs_.touch(); }
    }
  }
  PacketLog pl;
  pl.ms = now;
  pl.epoch = platform::epoch();
  pl.from = h.from;
  pl.to = h.to;
  pl.id = h.id;
  pl.hopLimit = h.hopLimit;
  pl.hopStart = h.hopStart;
  pl.relayNode = h.relayNode;
  pl.len = next->len;
  pl.tx = true;
  pl.wantAck = h.wantAck;
  {
    Data d;
    int ci = decrypt(h, next->buf, next->len, d);
    if (ci >= 0) { pl.port = d.portnum; pl.channel = int8_t(ci); }
  }
  snprintf(pl.summary, sizeof(pl.summary), "%s",
           next->rebroadcast ? TR("TX retransmiss\xC3\xA3o", "TX rebroadcast") : (h.channelHash == 0 && h.to != BROADCAST && pl.port == 0xFFFF) ? "TX PKI" : "TX");
  addLog(pl);
}

void Mesh::addLog(const PacketLog& p) {
  log_[logHead_] = p;
  logHead_ = (logHead_ + 1) % (sizeof(log_) / sizeof(log_[0]));
  if (logCount_ < sizeof(log_) / sizeof(log_[0])) logCount_++;
  logVersion_++;
  if (logger_) logger_(p);
}

const PacketLog& Mesh::log(size_t i) const {
  const size_t cap = sizeof(log_) / sizeof(log_[0]);
  return log_[(logHead_ + cap - 1 - i) % cap];
}
