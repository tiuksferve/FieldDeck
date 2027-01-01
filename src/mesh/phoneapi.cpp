// phoneapi.cpp — ToRadio/FromRadio do Meshtastic (lado do rádio).
//
// Os números dos campos são os dos .proto do Meshtastic (mesh.proto,
// config.proto, channel.proto, admin.proto, module_config.proto, 2.7).
#include "mesh/phoneapi.h"

#include <stdio.h>
#include <string.h>

#include "app/config.h"
#include "app/platform.h"
#include "mesh/pb.h"

using namespace mesh;

namespace {

// IDs especiais de want_config_id (PhoneAPI.h do firmware): as apps novas
// pedem primeiro só a configuração e depois só a lista de nós.
constexpr uint32_t NONCE_ONLY_CONFIG = 69420;
constexpr uint32_t NONCE_ONLY_NODES = 69421;
constexpr int CONFIG_TYPES = 8;   // device … security
constexpr int MODULE_TYPES = 13;  // mqtt … paxcounter
constexpr uint32_t MIN_APP_VERSION = 30200;
constexpr uint8_t ERR_NOT_AUTHORIZED = 33;  // Routing.Error
constexpr uint8_t QUEUE_MAX = 12;  // Outgoing queue_ do router

// Escreve uma sub-mensagem (construída por fn num buffer temporário).
template <typename F>
void sub(pb::Writer& w, uint32_t field, F fn) {
  uint8_t tmp[300];
  pb::Writer s(tmp, sizeof(tmp));
  fn(s);
  w.bytes(field, tmp, s.size());
}

void writeUser(pb::Writer& w, const ::Node& n) {
  User u;
  nodeIdString(n.num, u.id);
  snprintf(u.longName, sizeof(u.longName), "%s", n.longName);
  snprintf(u.shortName, sizeof(u.shortName), "%s", n.shortName);
  u.hwModel = n.hwModel;
  u.role = n.role;
  if (n.hasPublicKey) {  // a app mostra o cadeado e verifica as chaves
    memcpy(u.publicKey, n.publicKey, 32);
    u.publicKeyLen = 32;
  }
  uint8_t tmp[128];
  size_t len = encodeUser(u, tmp, sizeof(tmp));
  w.bytes(2, tmp, len);
}

void writeNodeInfo(pb::Writer& w, const ::Node& n, bool fav, bool self) {
  w.u32(1, n.num);
  if (n.hasUser) writeUser(w, n);
  if (n.hasPos) {
    sub(w, 3, [&](pb::Writer& p) {
      p.sfixed32(1, n.latI);
      p.sfixed32(2, n.lonI);
      if (n.alt) p.i32(3, n.alt);
      if (n.sats) p.u32(19, n.sats);
    });
  }
  if (n.snr != 0) w.f32(4, n.snr);
  if (n.lastHeardEpoch) w.fixed32(5, n.lastHeardEpoch);
  if (n.hasMetrics) {
    const DeviceMetrics& m = n.metrics;
    sub(w, 6, [&](pb::Writer& p) {
      if (m.hasBattery) p.u32(1, m.batteryLevel);
      if (m.hasVoltage) p.f32(2, m.voltage);
      if (m.hasChUtil) p.f32(3, m.channelUtilization);
      if (m.hasAirTx) p.f32(4, m.airUtilTx);
      if (m.hasUptime) p.u32(5, m.uptimeSeconds);
    });
  }
  if (n.viaMqtt) w.boolean(8, true);
  if (!self && n.hops >= 0) w.u32(9, uint32_t(n.hops));
  if (fav) w.boolean(10, true);
}

void writeChannel(pb::Writer& w, int idx) {
  const ChannelCfg& c = config::get().channel[idx];
  const bool on = idx == 0 || c.enabled;
  if (idx) w.i32(1, idx);
  if (on) {
    sub(w, 2, [&](pb::Writer& s) {
      if (c.pskLen) s.bytes(2, c.psk, c.pskLen);
      if (c.name[0]) s.str(3, c.name);
      if (config::get().uplink(idx)) s.boolean(5, true);
      if (config::get().downlink(idx)) s.boolean(6, true);
      sub(s, 7, [&](pb::Writer& m) {
        if (c.positionPrecision) m.u32(1, c.positionPrecision);
      });
    });
  }
  w.u32(3, idx == 0 ? 1 : on ? 2 : 0);  // PRIMARY / SECONDARY / DISABLED
}

// Config.<tipo> (índice = AdminMessage.ConfigType).
void writeConfig(pb::Writer& w, int type, uint32_t pin, const Mesh& mesh_) {
  const Config& c = config::get();
  switch (type) {
    case 0:  // device
      sub(w, 1, [&](pb::Writer& s) {
        if (c.role) s.u32(1, c.role);
        s.boolean(2, true);  // serial
        if (c.nodeInfoMin) s.u32(7, c.nodeInfoMin * 60u);
      });
      break;
    case 1:  // position
      sub(w, 2, [&](pb::Writer& s) {
        if (c.positionMin) s.u32(1, c.positionMin * 60u);
        s.boolean(4, c.gpsEnabled);
        s.u32(13, c.gpsEnabled ? 1 : 0);  // GpsMode ENABLED / DISABLED
      });
      break;
    case 2: sub(w, 3, [](pb::Writer&) {}); break;  // power
    case 3: sub(w, 4, [](pb::Writer&) {}); break;  // network (o T-Deck não usa Wi-Fi)
    case 4:  // display: screen_on_secs
      sub(w, 5, [&](pb::Writer& s) { if (c.screenOffS) s.u32(1, c.screenOffS); });
      break;
    case 5:  // lora
      sub(w, 6, [&](pb::Writer& s) {
        s.boolean(1, true);  // use_preset
        if (c.preset) s.u32(2, c.preset);
        s.u32(7, c.region);
        s.u32(8, c.hopLimit);
        s.boolean(9, true);  // tx_enabled
        s.i32(10, c.txPower);
        if (c.slot) s.u32(11, c.slot);
        s.boolean(13, c.rxBoostedGain);
        if (c.ignoreMqtt) s.boolean(104, true);
        if (c.okToMqtt) s.boolean(105, true);
      });
      break;
    case 6:  // bluetooth: PIN fixo, mostrado no ecrã do T-Deck
      sub(w, 7, [&](pb::Writer& s) {
        s.boolean(1, true);
        s.u32(2, 1);  // FIXED_PIN
        s.u32(3, pin);
      });
      break;
    case 7:  // security: o par de chaves PKI (a app permite copiá-lo para guardar)
      sub(w, 8, [&](pb::Writer& s) {
        if (mesh_.hasKey()) {
          s.bytes(1, mesh_.publicKey(), 32);
          s.bytes(2, mesh_.privateKey(), 32);
        }
        s.boolean(5, true);
      });
      break;
    default: break;
  }
}

// ModuleConfig.<tipo>: MQTT, telemetria (o intervalo) e vizinhos; o resto vai vazio.
void writeModuleConfig(pb::Writer& w, int type) {
  const Config& c = config::get();
  if (type == 5) {  // telemetry
    sub(w, 6, [&](pb::Writer& s) { if (c.telemetryMin) s.u32(1, c.telemetryMin * 60u); });
    return;
  }
  if (type == 0) {  // mqtt
    const MqttCfg& m = c.mqtt;
    sub(w, 1, [&](pb::Writer& s) {
      if (m.enabled) s.boolean(1, true);
      if (m.address[0]) s.str(2, m.address);
      if (m.username[0]) s.str(3, m.username);
      if (m.password[0]) s.str(4, m.password);
      if (m.encryption) s.boolean(5, true);
      if (m.json) s.boolean(6, true);
      if (m.tls) s.boolean(7, true);
      if (m.root[0]) s.str(8, m.root);
      if (m.proxy) s.boolean(9, true);
      if (m.mapReport) s.boolean(10, true);
      sub(s, 11, [&](pb::Writer& r) {
        if (m.mapSecs) r.u32(1, m.mapSecs);
        if (m.mapPrecision) r.u32(2, m.mapPrecision);
        if (m.mapLocation) r.boolean(3, true);
      });
    });
    return;
  }
  if (type == 9) {  // neighbor_info
    sub(w, 10, [&](pb::Writer& s) {
      if (c.neighbor.enabled) s.boolean(1, true);
      s.u32(2, c.neighbor.secs);
      if (c.neighbor.overLora) s.boolean(3, true);
    });
    return;
  }
  w.bytes(uint32_t(type) + 1, "", 0);
}

void writeMetadata(pb::Writer& w, const char* fw) {
  w.str(1, fw);
  w.u32(2, 24);         // device_state_version
  w.boolean(5, true);   // hasBluetooth
  if (config::get().role) w.u32(7, config::get().role);
  w.u32(9, HW_MODEL_T_DECK);
}

}  // namespace

void PhoneApi::begin() {
  mesh_.setObserver(this);
  for (int i = 0; i < 8; i += 4) {
    uint32_t r = platform::random32();
    memcpy(passkey_ + i, &r, 4);
  }
}

// ── fila de FromRadio.packet / queueStatus ──────────────────────────────────
void PhoneApi::push(const uint8_t* buf, size_t len) {
  if (len > sizeof(queue_[0].buf)) return;
  if (count_ == QUEUE) {  // cheia: perde-se o mais antigo, como no firmware
    head_ = (head_ + 1) % QUEUE;
    count_--;
  }
  Slot& s = queue_[(head_ + count_) % QUEUE];
  memcpy(s.buf, buf, len);
  s.len = uint16_t(len);
  count_++;
  fromNum_++;
}

void PhoneApi::queuePacket(uint32_t from, uint32_t to, int ch, const Data& d, uint32_t id, float snr, int16_t rssi,
                           uint8_t hopLimit, uint8_t hopStart, bool wantAck, bool viaMqtt, uint8_t relay,
                           const uint8_t* pkiKey) {
  uint8_t body[380];
  pb::Writer p(body, sizeof(body));
  p.fixed32(1, from);
  p.fixed32(2, to);
  if (ch > 0) p.u32(3, uint32_t(ch));
  uint8_t data[MAX_PAYLOAD + 32];
  size_t dn = encodeData(d, data, sizeof(data));
  p.bytes(4, data, dn);
  p.fixed32(6, id);
  if (platform::epoch()) p.fixed32(7, platform::epoch());
  if (snr != 0) p.f32(8, snr);
  if (hopLimit) p.u32(9, hopLimit);
  if (wantAck) p.boolean(10, true);
  if (rssi) p.i32(12, rssi);
  if (viaMqtt) p.boolean(14, true);
  if (hopStart) p.u32(15, hopStart);
  if (pkiKey) {  // public_key do emissor + pki_encrypted
    p.bytes(16, pkiKey, 32);
    p.boolean(17, true);
  }
  if (relay) p.u32(19, relay);
  if (!p.ok()) return;
  uint8_t out[400];
  pb::Writer w(out, sizeof(out));
  w.u32(1, nextId_++);
  w.bytes(2, body, p.size());
  if (w.ok()) push(out, w.size());
}

void PhoneApi::queueRouting(uint32_t requestId, uint32_t from, uint8_t error) {
  Data d;
  d.portnum = PORT_ROUTING;
  d.payloadLen = uint16_t(encodeRoutingAck(error, d.payload, sizeof(d.payload)));
  d.requestId = requestId;
  const uint32_t me = mesh_.localNum();
  queuePacket(from, me, 0, d, platform::random32(), 0, 0, 0, 0, false, false, 0);
}

void PhoneApi::queueQueueStatus(uint32_t id, bool ok) {
  uint8_t body[32], out[48];
  pb::Writer q(body, sizeof(body));
  if (!ok) q.i32(1, -1);
  const size_t used = mesh_.queueLength();
  q.u32(2, used < QUEUE_MAX ? uint32_t(QUEUE_MAX - used) : 0);
  q.u32(3, QUEUE_MAX);
  q.u32(4, id);
  pb::Writer w(out, sizeof(out));
  w.u32(1, nextId_++);
  w.bytes(11, body, q.size());
  push(out, w.size());
}

bool PhoneApi::tracked(uint32_t id) const {
  for (uint32_t t : tracked_)
    if (t == id && id) return true;
  return false;
}

void PhoneApi::untrack(uint32_t id) {
  for (uint32_t& t : tracked_)
    if (t == id) t = 0;
}

// ── MeshObserver ────────────────────────────────────────────────────────────
void PhoneApi::onPacket(const Header& h, const Data& d, int chIdx, float snr, int16_t rssi, bool pki) {
  if (state_ == IDLE) return;
  // ACK/NAK de um pacote da app: já não é preciso dar o resultado nós.
  if (d.portnum == PORT_ROUTING && d.requestId) untrack(d.requestId);
  const ::Node* n = pki ? nodes_.get(h.from) : nullptr;
  queuePacket(h.from, h.to, chIdx, d, h.id, snr, rssi, h.hopLimit, h.hopStart, h.wantAck, h.viaMqtt, h.relayNode,
              n && n->hasPublicKey ? n->publicKey : nullptr);
}

void PhoneApi::onLocalText(uint32_t id, uint32_t to, int chIdx, const Data& d) {
  if (state_ == IDLE) return;
  queuePacket(mesh_.localNum(), to, chIdx, d, id, 0, 0, 0, 0, false, false, 0);
}

void PhoneApi::onSendResult(uint32_t id, uint32_t to, uint8_t error, bool implicit) {
  if (!tracked(id)) return;
  untrack(id);
  // Como o firmware: o "ACK implícito" e a falha chegam à app vindos do próprio nó.
  queueRouting(id, mesh_.localNum(), error);
}

// ── ToRadio ─────────────────────────────────────────────────────────────────
void PhoneApi::onDisconnect() {
  state_ = IDLE;
  push_ = PUSH_ITEMS;
  settled_ = editing_ = false;
  count_ = head_ = 0;
  for (uint32_t& t : tracked_) t = 0;
}

void PhoneApi::startConfig(uint32_t nonce) {
  settling();  // uma app já em uso que peça tudo outra vez não volta ao arranque
  nonce_ = nonce;
  index_ = 0;
  count_ = head_ = 0;  // a app recomeçou: o que estava na fila já não interessa
  state_ = MY_INFO;
  push_ = PUSH_ITEMS;
  fromNum_++;
}

bool PhoneApi::settling() {
  if (!settled_ && state_ == SEND_PACKETS && platform::millis32() - completeMs_ >= SETTLE_MS) settled_ = true;
  return !settled_;
}

void PhoneApi::configChanged() {
  if (state_ == IDLE) return;
  push_ = 0;  // a meio da configuração inicial, segue logo a seguir
  fromNum_++;
}

// Uma definição de cada vez, só com a fila vazia: não tira lugar às mensagens.
// Vão como respostas de administração não pedidas, que é como a app reconhece
// uma alteração feita no próprio rádio.
void PhoneApi::queueNextPush() {
  const int item = push_++;
  if (item == 0) {
    const ::Node* me = nodes_.get(mesh_.localNum());
    if (!me) return;
    uint8_t out[360];
    pb::Writer w(out, sizeof(out));
    w.u32(1, nextId_++);
    sub(w, 4, [&](pb::Writer& s) { writeNodeInfo(s, *me, false, true); });
    if (w.ok()) push(out, w.size());
    return;
  }
  Data d;
  d.portnum = PORT_ADMIN;
  pb::Writer w(d.payload, sizeof(d.payload));
  if (item <= MAX_CHANNELS) {
    sub(w, 2, [&](pb::Writer& s) { writeChannel(s, item - 1); });
  } else if (item <= MAX_CHANNELS + 4) {
    static const int TYPES[] = {0, 1, 4, 5};  // dispositivo, posição, ecrã, LoRa
    sub(w, 6, [&](pb::Writer& s) { writeConfig(s, TYPES[item - 1 - MAX_CHANNELS], 0, mesh_); });
  } else {
    static const int MODULES[] = {5, 0, 9};  // telemetria, MQTT, vizinhos
    sub(w, 8, [&](pb::Writer& s) { writeModuleConfig(s, MODULES[item - 5 - MAX_CHANNELS]); });
  }
  w.bytes(101, passkey_, sizeof(passkey_));
  if (!w.ok()) return;
  d.payloadLen = uint16_t(w.size());
  const uint32_t me = mesh_.localNum();
  queuePacket(me, me, 0, d, platform::random32(), 0, 0, 0, 0, false, false, 0);
}

void PhoneApi::handleToRadio(const uint8_t* buf, size_t len) {
  pb::Reader r(buf, len);
  pb::Field f;
  while (r.next(f)) {
    if (f.num == 1 && f.wt == pb::LEN) handlePacket(f.p, f.n);
    else if (f.num == 3) startConfig(f.u32());
    else if (f.num == 4 && f.v) {
      onDisconnect();
      if (hooks_.bye) hooks_.bye();
    }
    // heartbeat: o firmware responde com o estado da fila, e a app usa-o para
    // saber que a ligação está viva.
    else if (f.num == 7 && state_ != IDLE) queueQueueStatus(0, true);
  }
}

void PhoneApi::handlePacket(const uint8_t* p, size_t n) {
  uint32_t to = BROADCAST, id = 0, ch = 0, hopLimit = 0;
  bool wantAck = false, haveData = false;
  Data d;
  pb::Reader r(p, n);
  pb::Field f;
  while (r.next(f)) {
    switch (f.num) {
      case 2: to = f.u32(); break;
      case 3: ch = f.u32(); break;
      case 4: haveData = f.wt == pb::LEN && decodeData(f.p, f.n, d); break;
      case 6: id = f.u32(); break;
      case 9: hopLimit = f.u32(); break;
      case 10: wantAck = f.v != 0; break;
      default: break;
    }
  }
  if (!id) id = platform::random32() | 1;
  if (!haveData) {  // já cifrado pela app ou inválido: não sabemos enviar
    queueQueueStatus(id, false);
    queueRouting(id, mesh_.localNum(), 6);  // NO_CHANNEL
    return;
  }
  const uint32_t me = mesh_.localNum();
  if (to == me || to == 0) {
    const uint8_t err = d.portnum == PORT_ADMIN ? handleAdmin(id, d.payload, d.payloadLen, d.wantResponse) : 0;
    queueQueueStatus(id, true);
    if (wantAck || err) queueRouting(id, me, err);
    return;
  }
  const bool ok = mesh_.sendFromApp(to, int(ch), d, wantAck, id, uint8_t(hopLimit));
  queueQueueStatus(id, ok);
  if (!ok) {
    // 39 = sem a chave pública do destino, 7 = grande demais; senão fila cheia.
    const uint8_t e = mesh_.lastSendError();
    queueRouting(id, me, e ? e : 3);
  } else if (wantAck) {
    for (uint32_t& t : tracked_)
      if (!t) { t = id; break; }
  }
}

// ── AdminMessage para o próprio nó ──────────────────────────────────────────
uint8_t PhoneApi::handleAdmin(uint32_t requestId, const uint8_t* p, size_t n, bool wantResponse) {
  Config& c = config::get();
  uint8_t resp[MAX_PAYLOAD];
  pb::Writer w(resp, sizeof(resp));
  bool reply = false, changed = false, refused = false;
  const uint32_t pin = hooks_.blePin ? hooks_.blePin() : 0;

  pb::Reader r(p, n);
  pb::Field f;
  while (r.next(f)) {
    // set_owner / set_channel / set_config / set_module_config no arranque
    if (f.num >= 32 && f.num <= 35 && settling()) {
      refused = true;
      continue;
    }
    switch (f.num) {
      case 1:  // get_channel_request (índice + 1)
        if (f.v >= 1 && f.v <= MAX_CHANNELS) {
          sub(w, 2, [&](pb::Writer& s) { writeChannel(s, int(f.v - 1)); });
          reply = true;
        }
        break;
      case 3: {  // get_owner_request
        const ::Node* me = nodes_.get(mesh_.localNum());
        if (me) {
          uint8_t tmp[160];
          pb::Writer s(tmp, sizeof(tmp));
          writeUser(s, *me);
          // writeUser escreve o campo 2 (NodeInfo.user); aqui é o próprio User
          pb::Reader ur(tmp, s.size());
          pb::Field uf;
          if (ur.next(uf)) w.bytes(4, uf.p, uf.n);
          reply = true;
        }
        break;
      }
      case 5:  // get_config_request
        if (f.v < CONFIG_TYPES) {
          sub(w, 6, [&](pb::Writer& s) { writeConfig(s, int(f.v), pin, mesh_); });
          reply = true;
        }
        break;
      case 7:  // get_module_config_request
        if (f.v < MODULE_TYPES) sub(w, 8, [&](pb::Writer& s) { writeModuleConfig(s, int(f.v)); });
        reply = true;
        break;
      case 12:  // get_device_metadata_request
        sub(w, 13, [&](pb::Writer& s) { writeMetadata(s, hooks_.firmwareVersion); });
        reply = true;
        break;
      case 32: {  // set_owner
        User u;
        if (f.wt == pb::LEN && decodeUser(f.p, f.n, u)) {
          if (u.longName[0]) snprintf(c.longName, sizeof(c.longName), "%s", u.longName);
          if (u.shortName[0]) snprintf(c.shortName, sizeof(c.shortName), "%.4s", u.shortName);
          c.isLicensed = u.isLicensed;
          changed = true;
        }
        break;
      }
      case 33: {  // set_channel
        if (f.wt != pb::LEN) break;
        int32_t idx = 0;
        uint32_t role = 0;
        ChannelCfg ch;
        bool hasSettings = false, up = false, down = false;
        pb::Reader cr(f.p, f.n);
        pb::Field cf;
        while (cr.next(cf)) {
          if (cf.num == 1) idx = cf.i32();
          else if (cf.num == 3) role = cf.u32();
          else if (cf.num == 2 && cf.wt == pb::LEN) {
            hasSettings = true;
            ch.positionPrecision = 0;
            pb::Reader sr(cf.p, cf.n);
            pb::Field sf;
            while (sr.next(sf)) {
              if (sf.num == 2 && sf.wt == pb::LEN && sf.n <= 32) { memcpy(ch.psk, sf.p, sf.n); ch.pskLen = uint8_t(sf.n); }
              else if (sf.num == 3 && sf.wt == pb::LEN) sf.str(ch.name, sizeof(ch.name));
              else if (sf.num == 5) up = sf.v != 0;
              else if (sf.num == 6) down = sf.v != 0;
              else if (sf.num == 7 && sf.wt == pb::LEN) {
                pb::Reader mr(sf.p, sf.n);
                pb::Field mf;
                while (mr.next(mf))
                  if (mf.num == 1) ch.positionPrecision = uint8_t(mf.v);
              }
            }
          }
        }
        if (idx < 0 || idx >= MAX_CHANNELS) break;
        ch.enabled = idx == 0 || (role != 0 && hasSettings);
        if (!ch.enabled) ch = ChannelCfg();
        c.channel[idx] = ch;
        c.setMqtt(idx, ch.enabled && up, ch.enabled && down);
        changed = true;
        break;
      }
      case 34: {  // set_config
        if (f.wt != pb::LEN) break;
        pb::Reader cr(f.p, f.n);
        pb::Field cf;
        while (cr.next(cf)) {
          if (cf.wt != pb::LEN) continue;
          pb::Reader sr(cf.p, cf.n);
          pb::Field sf;
          if (cf.num == 1) {  // device
            c.role = 0;
            while (sr.next(sf)) {
              if (sf.num == 1) c.role = sf.v == 1 ? 1 : 0;  // só CLIENT / CLIENT_MUTE
              else if (sf.num == 7) c.nodeInfoMin = uint16_t(sf.v / 60);
            }
          } else if (cf.num == 2) {  // position
            while (sr.next(sf)) {
              if (sf.num == 1) c.positionMin = uint16_t(sf.v / 60);
              else if (sf.num == 13) c.gpsEnabled = sf.v == 1;
            }
          } else if (cf.num == 5) {  // display
            c.screenOffS = 0;
            while (sr.next(sf))
              if (sf.num == 1) c.screenOffS = uint16_t(sf.v > 3600 ? 3600 : sf.v);
          } else if (cf.num == 8) {  // security: só a chave privada (restaurar a identidade)
            while (sr.next(sf))
              if (sf.num == 2 && sf.wt == pb::LEN && sf.n == 32 && hooks_.setPrivateKey) hooks_.setPrivateKey(sf.p);
            continue;  // não mexe nas outras definições
          } else if (cf.num == 6) {  // lora (os ausentes valem 0, como no proto3)
            Config t = c;
            t.preset = 0;
            t.slot = 0;
            t.rxBoostedGain = false;
            t.ignoreMqtt = t.okToMqtt = false;
            while (sr.next(sf)) {
              if (sf.num == 2 && presetByCode(uint8_t(sf.v))) t.preset = uint8_t(sf.v);
              else if (sf.num == 7 && regionByCode(uint8_t(sf.v))) t.region = uint8_t(sf.v);
              else if (sf.num == 8 && sf.v >= 1 && sf.v <= 7) t.hopLimit = uint8_t(sf.v);
              else if (sf.num == 10) { int32_t pw = sf.i32(); t.txPower = int8_t(pw <= 0 ? 22 : pw > 22 ? 22 : pw); }
              else if (sf.num == 11) t.slot = uint16_t(sf.v);
              else if (sf.num == 13) t.rxBoostedGain = sf.v != 0;
              else if (sf.num == 104) t.ignoreMqtt = sf.v != 0;
              else if (sf.num == 105) t.okToMqtt = sf.v != 0;
            }
            c = t;
          }
          changed = true;
        }
        break;
      }
      case 35: {  // set_module_config: MQTT, telemetria e vizinhos
        if (f.wt != pb::LEN) break;
        pb::Reader mr(f.p, f.n);
        pb::Field mf;
        while (mr.next(mf)) {
          if (mf.wt != pb::LEN || (mf.num != 1 && mf.num != 6 && mf.num != 10)) continue;
          pb::Reader tr(mf.p, mf.n);
          pb::Field tf;
          changed = true;
          if (mf.num == 1) {  // mqtt (os ausentes valem 0, como no proto3)
            MqttCfg m;
            m.address[0] = m.username[0] = m.password[0] = m.root[0] = 0;
            m.encryption = false;
            m.mapPrecision = 0;
            m.mapSecs = 0;
            while (tr.next(tf)) {
              switch (tf.num) {
                case 1: m.enabled = tf.v != 0; break;
                case 2: if (tf.wt == pb::LEN) tf.str(m.address, sizeof(m.address)); break;
                case 3: if (tf.wt == pb::LEN) tf.str(m.username, sizeof(m.username)); break;
                case 4: if (tf.wt == pb::LEN) tf.str(m.password, sizeof(m.password)); break;
                case 5: m.encryption = tf.v != 0; break;
                case 6: m.json = tf.v != 0; break;
                case 7: m.tls = tf.v != 0; break;
                case 8: if (tf.wt == pb::LEN) tf.str(m.root, sizeof(m.root)); break;
                case 9: m.proxy = tf.v != 0; break;
                case 10: m.mapReport = tf.v != 0; break;
                case 11: {
                  if (tf.wt != pb::LEN) break;
                  pb::Reader rr(tf.p, tf.n);
                  pb::Field rf;
                  while (rr.next(rf)) {
                    if (rf.num == 1) m.mapSecs = rf.u32();
                    else if (rf.num == 2) m.mapPrecision = uint8_t(rf.v > 32 ? 32 : rf.v);
                    else if (rf.num == 3) m.mapLocation = rf.v != 0;
                  }
                  break;
                }
                default: break;
              }
            }
            c.mqtt = m;
            continue;
          }
          if (mf.num == 10) {  // neighbor_info
            NeighborCfg nc;
            while (tr.next(tf)) {
              if (tf.num == 1) nc.enabled = tf.v != 0;
              // Menos de 4 h passa a 6 h, como no firmware.
              else if (tf.num == 2) nc.secs = tf.u32() < NEIGHBOR_MIN_SECS ? NEIGHBOR_DEFAULT_SECS : tf.u32() > 7 * 86400u ? 7 * 86400u : tf.u32();
              else if (tf.num == 3) nc.overLora = tf.v != 0;
            }
            c.neighbor = nc;
            continue;
          }
          c.telemetryMin = 0;
          while (tr.next(tf))
            if (tf.num == 1) c.telemetryMin = uint16_t(tf.v / 60 > 1440 ? 1440 : tf.v / 60);
        }
        break;
      }
      case 39: if (!c.isFavorite(f.u32())) c.toggleFavorite(f.u32()); changed = true; break;
      case 40: if (c.isFavorite(f.u32())) c.toggleFavorite(f.u32()); changed = true; break;
      case 43:  // set_time_only
        if (hooks_.setTime && f.u32() > 1700000000) hooks_.setTime(f.u32());
        break;
      // begin/commit_edit_settings: o firmware só adia a gravação. Aplicamos
      // logo cada alteração (uma app que abra a edição e nunca a feche não
      // pode deixar o T-Deck com as definições por aplicar).
      case 64: editing_ = true; break;
      case 65: editing_ = false; break;
      case 97:  // reboot_seconds
        if (hooks_.reboot && f.i32() >= 0) hooks_.reboot();
        break;
      default: break;  // session_passkey e o resto
    }
  }
  if (changed) {
    if (hooks_.applyConfig) hooks_.applyConfig();
    else { config::save(); mesh_.applyConfig(); configChanged(); }
    if (hooks_.changedByApp) hooks_.changedByApp();
  }
  if (refused) {
    configChanged();  // a app volta a mostrar o que está no rádio
    if (hooks_.refusedApp) hooks_.refusedApp();
    return ERR_NOT_AUTHORIZED;
  }
  if (!reply) return 0;
  w.bytes(101, passkey_, sizeof(passkey_));
  if (!w.ok()) return 0;
  Data d;
  d.portnum = PORT_ADMIN;
  memcpy(d.payload, resp, w.size());
  d.payloadLen = uint16_t(w.size());
  d.requestId = requestId;
  const uint32_t me = mesh_.localNum();
  queuePacket(me, me, 0, d, platform::random32(), 0, 0, 0, 0, false, false, 0);
  return 0;
}

// ── FromRadio ───────────────────────────────────────────────────────────────
bool PhoneApi::available() const {
  if (state_ == IDLE) return false;
  if (state_ != SEND_PACKETS) return true;
  return count_ > 0 || push_ < PUSH_ITEMS;
}

size_t PhoneApi::nextConfigItem(uint8_t* out, size_t cap) {
  pb::Writer w(out, cap);
  const uint32_t me = mesh_.localNum();
  const Config& c = config::get();
  const uint32_t pin = hooks_.blePin ? hooks_.blePin() : 0;
  w.u32(1, nextId_++);
  for (;;) {
    switch (state_) {
      case MY_INFO:
        sub(w, 3, [&](pb::Writer& s) {
          s.u32(1, me);
          s.u32(11, MIN_APP_VERSION);
          s.str(13, "tdeck");
          s.u32(15, uint32_t(nodes_.count()));
        });
        state_ = OWN_NODEINFO;
        return w.size();
      case OWN_NODEINFO: {
        const ::Node* n = nodes_.get(me);
        state_ = nonce_ == NONCE_ONLY_NODES ? OTHER_NODEINFOS : METADATA;
        if (!n) continue;
        sub(w, 4, [&](pb::Writer& s) { writeNodeInfo(s, *n, false, true); });
        return w.size();
      }
      case METADATA:
        sub(w, 13, [&](pb::Writer& s) { writeMetadata(s, hooks_.firmwareVersion); });
        state_ = CHANNELS;
        index_ = 0;
        return w.size();
      case CHANNELS:
        if (index_ >= MAX_CHANNELS) { state_ = CONFIG; index_ = 0; continue; }
        sub(w, 10, [&](pb::Writer& s) { writeChannel(s, index_); });
        index_++;
        return w.size();
      case CONFIG:
        if (index_ >= CONFIG_TYPES) { state_ = MODULECONFIG; index_ = 0; continue; }
        sub(w, 5, [&](pb::Writer& s) { writeConfig(s, index_, pin, mesh_); });
        index_++;
        return w.size();
      case MODULECONFIG:
        if (index_ >= MODULE_TYPES) {
          state_ = nonce_ == NONCE_ONLY_CONFIG ? COMPLETE : OTHER_NODEINFOS;
          index_ = 0;
          continue;
        }
        sub(w, 9, [&](pb::Writer& s) { writeModuleConfig(s, index_); });
        index_++;
        return w.size();
      case OTHER_NODEINFOS:
        while (index_ < int(nodes_.count()) && nodes_.at(size_t(index_)).num == me) index_++;
        if (index_ >= int(nodes_.count())) { state_ = COMPLETE; continue; }
        {
          const ::Node& n = nodes_.at(size_t(index_++));
          sub(w, 4, [&](pb::Writer& s) { writeNodeInfo(s, n, c.isFavorite(n.num), false); });
        }
        return w.size();
      case COMPLETE:
        w.u32(7, nonce_);
        state_ = SEND_PACKETS;
        completeMs_ = platform::millis32();
        return w.size();
      default:
        return 0;
    }
  }
}

size_t PhoneApi::getFromRadio(uint8_t* out, size_t cap) {
  if (state_ == IDLE) return 0;
  if (state_ != SEND_PACKETS) return nextConfigItem(out, cap);
  while (!count_ && push_ < PUSH_ITEMS) queueNextPush();
  if (!count_) return 0;
  const Slot& s = queue_[head_];
  head_ = (head_ + 1) % QUEUE;
  count_--;
  if (s.len > cap) return 0;
  memcpy(out, s.buf, s.len);
  return s.len;
}
