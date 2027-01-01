// mc_companion.cpp — protocolo Companion do MeshCore (lado do rádio).
//
// Os códigos e o formato de cada frame são os do examples/companion_radio
// (MyMesh.cpp, FIRMWARE_VER_CODE 14). O que o T-Deck não tem (Wi-Fi, sensores,
// importar/exportar a chave privada) responde como o firmware oficial quando
// a opção não está compilada.
#include "mc/mc_companion.h"

#include <stdio.h>
#include <string.h>

#include <helpers/AdvertDataHelpers.h>
#include <helpers/TxtDataHelpers.h>

namespace mc {

enum : uint8_t {
  CMD_APP_START = 1, CMD_SEND_TXT_MSG = 2, CMD_SEND_CHANNEL_TXT_MSG = 3, CMD_GET_CONTACTS = 4,
  CMD_GET_DEVICE_TIME = 5, CMD_SET_DEVICE_TIME = 6, CMD_SEND_SELF_ADVERT = 7, CMD_SET_ADVERT_NAME = 8,
  CMD_ADD_UPDATE_CONTACT = 9, CMD_SYNC_NEXT_MESSAGE = 10, CMD_SET_RADIO_PARAMS = 11, CMD_SET_RADIO_TX_POWER = 12,
  CMD_RESET_PATH = 13, CMD_SET_ADVERT_LATLON = 14, CMD_REMOVE_CONTACT = 15, CMD_SHARE_CONTACT = 16,
  CMD_EXPORT_CONTACT = 17, CMD_IMPORT_CONTACT = 18, CMD_REBOOT = 19, CMD_GET_BATT_AND_STORAGE = 20,
  CMD_SET_TUNING_PARAMS = 21, CMD_DEVICE_QUERY = 22, CMD_EXPORT_PRIVATE_KEY = 23, CMD_IMPORT_PRIVATE_KEY = 24,
  CMD_SEND_RAW_DATA = 25, CMD_SEND_LOGIN = 26, CMD_SEND_STATUS_REQ = 27, CMD_HAS_CONNECTION = 28, CMD_LOGOUT = 29,
  CMD_GET_CONTACT_BY_KEY = 30, CMD_GET_CHANNEL = 31, CMD_SET_CHANNEL = 32, CMD_SIGN_START = 33, CMD_SIGN_DATA = 34,
  CMD_SIGN_FINISH = 35, CMD_SEND_TRACE_PATH = 36, CMD_SET_DEVICE_PIN = 37, CMD_SET_OTHER_PARAMS = 38,
  CMD_SEND_TELEMETRY_REQ = 39, CMD_GET_CUSTOM_VARS = 40, CMD_SET_CUSTOM_VAR = 41, CMD_GET_ADVERT_PATH = 42,
  CMD_GET_TUNING_PARAMS = 43, CMD_SEND_BINARY_REQ = 50, CMD_FACTORY_RESET = 51, CMD_SEND_PATH_DISCOVERY_REQ = 52,
  CMD_SET_FLOOD_SCOPE_KEY = 54, CMD_SEND_CONTROL_DATA = 55, CMD_GET_STATS = 56, CMD_SEND_ANON_REQ = 57,
  CMD_SET_AUTOADD_CONFIG = 58, CMD_GET_AUTOADD_CONFIG = 59, CMD_GET_ALLOWED_REPEAT_FREQ = 60,
  CMD_SET_PATH_HASH_MODE = 61, CMD_SEND_CHANNEL_DATA = 62, CMD_SET_DEFAULT_FLOOD_SCOPE = 63,
  CMD_GET_DEFAULT_FLOOD_SCOPE = 64, CMD_SEND_RAW_PACKET = 65, CMD_RUN_CLI_COMMAND = 66,
};
enum : uint8_t {
  RESP_OK = 0, RESP_ERR = 1, RESP_CONTACTS_START = 2, RESP_CONTACT = 3, RESP_END_OF_CONTACTS = 4,
  RESP_SELF_INFO = 5, RESP_SENT = 6, RESP_CONTACT_MSG_RECV = 7, RESP_CHANNEL_MSG_RECV = 8, RESP_CURR_TIME = 9,
  RESP_NO_MORE_MESSAGES = 10, RESP_EXPORT_CONTACT = 11, RESP_BATT_AND_STORAGE = 12, RESP_DEVICE_INFO = 13,
  RESP_DISABLED = 15, RESP_CONTACT_MSG_RECV_V3 = 16, RESP_CHANNEL_MSG_RECV_V3 = 17, RESP_CHANNEL_INFO = 18,
  RESP_CUSTOM_VARS = 21, RESP_ADVERT_PATH = 22, RESP_TUNING_PARAMS = 23, RESP_STATS = 24,
  RESP_AUTOADD_CONFIG = 25, RESP_ALLOWED_REPEAT_FREQ = 26, RESP_CHANNEL_DATA_RECV = 27,
  RESP_DEFAULT_FLOOD_SCOPE = 28, RESP_CLI_REPLY = 29,
};
enum : uint8_t {
  PUSH_ADVERT = 0x80, PUSH_PATH_UPDATED = 0x81, PUSH_SEND_CONFIRMED = 0x82, PUSH_MSG_WAITING = 0x83,
  PUSH_LOGIN_SUCCESS = 0x85, PUSH_LOGIN_FAIL = 0x86, PUSH_STATUS_RESPONSE = 0x87, PUSH_LOG_RX_DATA = 0x88,
  PUSH_TRACE_DATA = 0x89, PUSH_NEW_ADVERT = 0x8A, PUSH_TELEMETRY_RESPONSE = 0x8B, PUSH_BINARY_RESPONSE = 0x8C,
  PUSH_PATH_DISCOVERY_RESPONSE = 0x8D,
};
enum : uint8_t {
  ERR_UNSUPPORTED = 1, ERR_NOT_FOUND = 2, ERR_TABLE_FULL = 3, ERR_BAD_STATE = 4, ERR_FILE_IO = 5, ERR_ILLEGAL_ARG = 6,
};
static constexpr uint8_t FIRMWARE_VER_CODE = 14;
static constexpr uint8_t REQ_TYPE_GET_TELEMETRY_DATA = 0x03;
static constexpr uint8_t TELEM_PERM_BASE = 0x01;
static constexpr int8_t MAX_TX_POWER = 22;  // SX1262
static constexpr uint8_t LPP_VOLTAGE = 116;

static void put32(uint8_t* p, uint32_t v) { memcpy(p, &v, 4); }
static void put16(uint8_t* p, uint16_t v) { memcpy(p, &v, 2); }
static uint32_t get32(const uint8_t* p) {
  uint32_t v;
  memcpy(&v, p, 4);
  return v;
}
static void strzcpy(char* dst, const char* src, size_t n) {
  memset(dst, 0, n);
  strncpy(dst, src, n - 1);
}

bool Companion::Frame::isChannel() const {
  return buf[0] == RESP_CHANNEL_MSG_RECV || buf[0] == RESP_CHANNEL_MSG_RECV_V3 || buf[0] == RESP_CHANNEL_DATA_RECV;
}

void Companion::begin() { node_.setListener(this); }

uint32_t Companion::now() const { return node_._ms->getMillis(); }

void Companion::writeOk() {
  uint8_t b = RESP_OK;
  write(&b, 1);
}

void Companion::writeErr(uint8_t code) {
  uint8_t b[2] = {RESP_ERR, code};
  write(b, 2);
}

void Companion::writeContact(uint8_t code, const ContactInfo& c) {
  int i = 0;
  out_[i++] = code;
  memcpy(&out_[i], c.id.pub_key, PUB_KEY_SIZE);
  i += PUB_KEY_SIZE;
  out_[i++] = c.type;
  out_[i++] = c.flags;
  out_[i++] = c.out_path_len;
  memcpy(&out_[i], c.out_path, MAX_PATH_SIZE);
  i += MAX_PATH_SIZE;
  strzcpy((char*)&out_[i], c.name, 32);
  i += 32;
  put32(&out_[i], c.last_advert_timestamp); i += 4;
  put32(&out_[i], uint32_t(c.gps_lat)); i += 4;
  put32(&out_[i], uint32_t(c.gps_lon)); i += 4;
  put32(&out_[i], c.lastmod); i += 4;
  write(out_, size_t(i));
}

void Companion::contactFromFrame(ContactInfo& c, uint32_t& lastMod, const uint8_t* f, size_t len) {
  size_t i = 1;
  memcpy(c.id.pub_key, &f[i], PUB_KEY_SIZE);
  i += PUB_KEY_SIZE;
  c.type = f[i++];
  c.flags = f[i++];
  c.out_path_len = f[i++];
  if (len >= i + MAX_PATH_SIZE + 32 + 4) {
    memcpy(c.out_path, &f[i], MAX_PATH_SIZE);
    i += MAX_PATH_SIZE;
    memcpy(c.name, &f[i], 32);
    c.name[sizeof(c.name) - 1] = 0;  // a app pode não terminar a string
    i += 32;
    c.last_advert_timestamp = get32(&f[i]);
    i += 4;
    if (len >= i + 8) {
      c.gps_lat = int32_t(get32(&f[i]));
      c.gps_lon = int32_t(get32(&f[i + 4]));
      i += 8;
      if (len >= i + 4) lastMod = get32(&f[i]);
    }
  }
}

// ── fila de mensagens para a app (CMD_SYNC_NEXT_MESSAGE) ───────────────────
void Companion::enqueue(const uint8_t* buf, size_t len) {
  if (queueLen_ >= QUEUE_SIZE) {
    // cheia: sai a mensagem de canal mais antiga (as diretas ficam)
    int pos = 0;
    while (pos < queueLen_ && !queue_[pos].isChannel()) pos++;
    if (pos == queueLen_) return;
    for (int i = pos; i < queueLen_ - 1; i++) queue_[i] = queue_[i + 1];
    queueLen_--;
  }
  Frame& f = queue_[queueLen_++];
  f.len = uint8_t(len);
  memcpy(f.buf, buf, len);
}

void Companion::tickle() {
  if (!link_.connected()) return;
  uint8_t b = PUSH_MSG_WAITING;
  write(&b, 1);
}

void Companion::onContactMessage(const ContactInfo& c, const mesh::Packet* pkt, uint32_t ts, uint8_t txtType,
                                 const uint8_t* extra, int extraLen, const char* text) {
  int i = 0;
  if (appVer_ >= 3) {
    out_[i++] = RESP_CONTACT_MSG_RECV_V3;
    out_[i++] = uint8_t(int8_t(pkt->getSNR() * 4));
    out_[i++] = 0;
    out_[i++] = 0;
  } else {
    out_[i++] = RESP_CONTACT_MSG_RECV;
  }
  memcpy(&out_[i], c.id.pub_key, 6);
  i += 6;
  out_[i++] = pkt->isRouteFlood() ? pkt->path_len : 0xFF;
  out_[i++] = txtType;
  put32(&out_[i], ts);
  i += 4;
  if (extraLen > 0) {
    memcpy(&out_[i], extra, size_t(extraLen));
    i += extraLen;
  }
  int tlen = int(strlen(text));
  if (i + tlen > int(FRAME_MAX)) tlen = int(FRAME_MAX) - i;
  memcpy(&out_[i], text, size_t(tlen));
  i += tlen;
  enqueue(out_, size_t(i));
  tickle();
}

void Companion::onChannelMessage(int idx, const mesh::Packet* pkt, uint32_t ts, const char* text) {
  int i = 0;
  if (appVer_ >= 3) {
    out_[i++] = RESP_CHANNEL_MSG_RECV_V3;
    out_[i++] = uint8_t(int8_t(pkt->getSNR() * 4));
    out_[i++] = 0;
    out_[i++] = 0;
  } else {
    out_[i++] = RESP_CHANNEL_MSG_RECV;
  }
  out_[i++] = uint8_t(idx);
  out_[i++] = pkt->isRouteFlood() ? pkt->path_len : 0xFF;
  out_[i++] = TXT_TYPE_PLAIN;
  put32(&out_[i], ts);
  i += 4;
  int tlen = int(strlen(text));
  if (i + tlen > int(FRAME_MAX)) tlen = int(FRAME_MAX) - i;
  memcpy(&out_[i], text, size_t(tlen));
  i += tlen;
  enqueue(out_, size_t(i));
  tickle();
}

void Companion::onAckReceived(const uint8_t* ack) {
  for (AckEntry& e : acks_) {
    if (!e.ack || memcmp(&e.ack, ack, 4) != 0) continue;
    uint8_t f[9];
    f[0] = PUSH_SEND_CONFIRMED;
    memcpy(&f[1], ack, 4);
    put32(&f[5], now() - e.sentMs);
    write(f, 9);
    e.ack = 0;  // o mesmo ACK pode chegar várias vezes
    return;
  }
}

void Companion::onAdvert(const ContactInfo& c, bool isNew) {
  if (!link_.connected()) return;
  if (isNew) {
    writeContact(PUSH_NEW_ADVERT, c);
  } else {
    out_[0] = PUSH_ADVERT;
    memcpy(&out_[1], c.id.pub_key, PUB_KEY_SIZE);
    write(out_, 1 + PUB_KEY_SIZE);
  }
}

void Companion::onPathUpdated(const ContactInfo& c) {
  out_[0] = PUSH_PATH_UPDATED;
  memcpy(&out_[1], c.id.pub_key, PUB_KEY_SIZE);
  write(out_, 1 + PUB_KEY_SIZE);
}

void Companion::onResponse(const ContactInfo& c, const uint8_t* data, uint8_t len) {
  if (len < 4) return;
  const uint32_t tag = get32(data);
  int i = 0;
  if (pendingLogin_ && memcmp(&pendingLogin_, c.id.pub_key, 4) == 0) {
    pendingLogin_ = 0;
    if (len >= 6 && memcmp(&data[4], "OK", 2) == 0) {  // repetidor antigo
      out_[i++] = PUSH_LOGIN_SUCCESS;
      out_[i++] = 0;
      memcpy(&out_[i], c.id.pub_key, 6);
      i += 6;
    } else if (len >= 5 && data[4] == RESP_SERVER_LOGIN_OK) {
      out_[i++] = PUSH_LOGIN_SUCCESS;
      out_[i++] = len > 6 ? data[6] : 0;  // permissões (administrador)
      memcpy(&out_[i], c.id.pub_key, 6);
      i += 6;
      put32(&out_[i], tag);
      i += 4;
      out_[i++] = len > 7 ? data[7] : 0;
      out_[i++] = len > 12 ? data[12] : 0;
    } else {
      out_[i++] = PUSH_LOGIN_FAIL;
      out_[i++] = 0;
      memcpy(&out_[i], c.id.pub_key, 6);
      i += 6;
    }
    write(out_, size_t(i));
    return;
  }
  uint8_t code = 0;
  bool withKey = true;
  if (len > 4 && pendingStatus_ && memcmp(&pendingStatus_, c.id.pub_key, 4) == 0) {
    pendingStatus_ = 0;
    code = PUSH_STATUS_RESPONSE;
  } else if (len > 4 && pendingTelemetry_ && tag == pendingTelemetry_) {
    pendingTelemetry_ = 0;
    code = PUSH_TELEMETRY_RESPONSE;
  } else if (len > 4 && pendingReq_ && tag == pendingReq_) {
    pendingReq_ = 0;
    code = PUSH_BINARY_RESPONSE;
    withKey = false;
  }
  if (!code) {
    // resposta que ninguém pediu (p.ex. telemetria enviada por iniciativa do nó)
    if (!link_.connected()) return;
    out_[i++] = PUSH_BINARY_RESPONSE;
    out_[i++] = 0;
    size_t n = len < FRAME_MAX - 2 ? len : FRAME_MAX - 2;
    memcpy(&out_[i], data, n);
    write(out_, i + n);
    return;
  }
  out_[i++] = code;
  out_[i++] = 0;
  if (withKey) {
    memcpy(&out_[i], c.id.pub_key, 6);
    i += 6;
  } else {
    put32(&out_[i], tag);
    i += 4;
  }
  size_t n = size_t(len - 4);
  if (i + n > FRAME_MAX) n = FRAME_MAX - i;
  memcpy(&out_[i], &data[4], n);
  write(out_, i + n);
}

void Companion::onRawRx(float snr, float rssi, const uint8_t* raw, int len) {
  if (!link_.connected() || len + 3 > int(FRAME_MAX)) return;
  out_[0] = PUSH_LOG_RX_DATA;
  out_[1] = uint8_t(int8_t(snr * 4));
  out_[2] = uint8_t(int8_t(rssi));
  memcpy(&out_[3], raw, size_t(len));
  write(out_, size_t(len) + 3);
}

void Companion::onTrace(const mesh::Packet* pkt, uint32_t tag, uint32_t auth, uint8_t flags, const uint8_t* snrs,
                        const uint8_t* hashes, uint8_t pathLen) {
  const uint8_t sz = flags & 3;
  if (12 + pathLen + (pathLen >> sz) + 1 > int(FRAME_MAX) || !link_.connected()) return;
  int i = 0;
  out_[i++] = PUSH_TRACE_DATA;
  out_[i++] = 0;
  out_[i++] = pathLen;
  out_[i++] = flags;
  put32(&out_[i], tag); i += 4;
  put32(&out_[i], auth); i += 4;
  memcpy(&out_[i], hashes, pathLen);
  i += pathLen;
  memcpy(&out_[i], snrs, size_t(pathLen >> sz));
  i += pathLen >> sz;
  out_[i++] = uint8_t(int8_t(pkt->getSNR() * 4));
  write(out_, size_t(i));
}

bool Companion::onPathResponse(const ContactInfo& c, const uint8_t* inPath, uint8_t inLen, const uint8_t* outPath,
                               uint8_t outLen, uint8_t extraType, const uint8_t* extra, uint8_t extraLen) {
  if (extraType != PAYLOAD_TYPE_RESPONSE || extraLen <= 4 || !pendingDiscovery_ || get32(extra) != pendingDiscovery_)
    return false;
  pendingDiscovery_ = 0;
  if (mesh::Packet::isValidPathLen(inLen) && mesh::Packet::isValidPathLen(outLen)) {
    int i = 0;
    out_[i++] = PUSH_PATH_DISCOVERY_RESPONSE;
    out_[i++] = 0;
    memcpy(&out_[i], c.id.pub_key, 6);
    i += 6;
    out_[i++] = outLen;
    i += int(mesh::Packet::writePath(&out_[i], outPath, outLen));
    out_[i++] = inLen;
    i += int(mesh::Packet::writePath(&out_[i], inPath, inLen));
    write(out_, size_t(i));
  }
  return true;
}

// ── comandos da app ─────────────────────────────────────────────────────────
void Companion::sentFrame(int result, uint32_t tag, uint32_t est) {
  out_[0] = RESP_SENT;
  out_[1] = result == MSG_SEND_SENT_FLOOD ? 1 : 0;
  put32(&out_[2], tag);
  put32(&out_[6], est);
  write(out_, 10);
}

void Companion::commitConfig() {
  if (hooks_.applyConfig) hooks_.applyConfig();
  else node_.applyConfig();
}

void Companion::loop() {
  const bool conn = link_.connected();
  if (conn != wasConnected_) {
    wasConnected_ = conn;
    started_ = false;
    if (!conn) {
      iterating_ = false;
      appName_[0] = 0;
      node_.setSendScope(nullptr);  // a região imposta pela app acaba com a ligação
    }
  }
  // Sem ligação cifrada os comandos esperam na fila (a app pode escrever enquanto
  // o telemóvel ainda está a emparelhar).
  size_t len = conn ? link_.readFrame(cmd_) : 0;
  if (len > 0) {
    if (len > FRAME_MAX) len = FRAME_MAX;
    cmd_[len] = 0;
    handle(len);
    return;
  }
  if (iterating_ && !link_.writeBusy()) {
    ContactInfo c;
    while (iterIdx_ < node_.contactCount()) {
      if (!node_.contactAt(iterIdx_++, c)) continue;
      if (c.lastmod <= iterSince_) continue;
      writeContact(RESP_CONTACT, c);
      if (c.lastmod > iterNewest_) iterNewest_ = c.lastmod;
      return;
    }
    out_[0] = RESP_END_OF_CONTACTS;
    put32(&out_[1], iterNewest_);
    write(out_, 5);
    iterating_ = false;
  }
}

void Companion::handle(size_t len) {
  uint8_t* f = cmd_;
  Config& cfg = config();
  Node& n = node_;
  ContactInfo* c = nullptr;
  auto byKey = [&](const uint8_t* pub, int plen) { return n.lookupContactByPubKey(pub, plen); };

  switch (f[0]) {  // o que muda definições do rádio
    case CMD_SET_ADVERT_NAME:
    case CMD_SET_ADVERT_LATLON:
    case CMD_SET_RADIO_PARAMS:
    case CMD_SET_RADIO_TX_POWER:
    case CMD_SET_OTHER_PARAMS:
    case CMD_SET_PATH_HASH_MODE:
    case CMD_SET_CHANNEL:
    case CMD_SET_CUSTOM_VAR:
    case CMD_SET_DEFAULT_FLOOD_SCOPE:
      if (!settling()) break;
      if (hooks_.refusedApp) hooks_.refusedApp(f[0]);
      writeErr(ERR_BAD_STATE);
      return;
    default: break;
  }

  switch (f[0]) {
    case CMD_DEVICE_QUERY: {
      if (len < 2) break;
      appVer_ = f[1];
      int i = 0;
      out_[i++] = RESP_DEVICE_INFO;
      out_[i++] = FIRMWARE_VER_CODE;
      out_[i++] = MAX_CONTACTS / 2;
      out_[i++] = MAX_GROUP_CHANNELS;
      put32(&out_[i], 0);  // o PIN não se mostra à app (está no ecrã do T-Deck)
      i += 4;
      strzcpy((char*)&out_[i], hooks_.buildDate, 12);
      i += 12;
      strzcpy((char*)&out_[i], hooks_.manufacturer, 40);
      i += 40;
      strzcpy((char*)&out_[i], hooks_.firmwareVersion, 20);
      i += 20;
      out_[i++] = 0;  // sem repetição
      out_[i++] = uint8_t(mc::pathHashSize() - 1);  // path hash mode
      write(out_, size_t(i));
      return;
    }
    case CMD_APP_START: {
      if (len < 8) break;
      strzcpy(appName_, (const char*)&f[8], sizeof(appName_));
      if (!started_) {  // a app repete-o para reler as definições: conta o primeiro
        started_ = true;
        startMs_ = now();
      }
      iterating_ = false;
      int i = 0;
      out_[i++] = RESP_SELF_INFO;
      out_[i++] = ADV_TYPE_CHAT;
      out_[i++] = uint8_t(cfg.txPower);
      out_[i++] = MAX_TX_POWER;
      memcpy(&out_[i], n.self_id.pub_key, PUB_KEY_SIZE);
      i += PUB_KEY_SIZE;
      int32_t lat = n.hasLoc_ ? int32_t(n.lat_ * 1e6) : 0, lon = n.hasLoc_ ? int32_t(n.lon_ * 1e6) : 0;
      put32(&out_[i], uint32_t(lat)); i += 4;
      put32(&out_[i], uint32_t(lon)); i += 4;
      out_[i++] = 0;                          // multi_acks
      out_[i++] = cfg.shareLocation ? 1 : 0;  // advert_loc_policy
      out_[i++] = 0;                          // telemetria: só a pedido de quem tem permissão
      out_[i++] = cfg.autoAdd ? 0 : 1;        // manual_add_contacts
      put32(&out_[i], uint32_t(cfg.freqMHz * 1000 + 0.5f)); i += 4;
      put32(&out_[i], uint32_t(cfg.bwKHz * 1000 + 0.5f)); i += 4;
      out_[i++] = cfg.sf;
      out_[i++] = cfg.cr;
      size_t nl = strlen(n.name());
      memcpy(&out_[i], n.name(), nl);
      i += int(nl);
      write(out_, size_t(i));
      return;
    }
    case CMD_SEND_TXT_MSG: {
      if (len < 14) break;
      const uint8_t type = f[1], attempt = f[2];
      uint32_t ts = get32(&f[3]);
      c = byKey(&f[7], 6);
      const char* text = (const char*)&f[13];
      if (!c) { writeErr(ERR_NOT_FOUND); return; }
      uint32_t est = 0, ack = 0;
      int rc;
      if (type == TXT_TYPE_PLAIN) {
        rc = n.sendDmFromApp(*c, ts, attempt, text, ack, est);
      } else if (type == TXT_TYPE_CLI_DATA || type == TXT_TYPE_CLI_COMMAND) {
        ts = n.getRTCClock()->getCurrentTimeUnique();
        rc = n.sendCommandData(*c, ts, attempt, type, text, est);
      } else {
        writeErr(ERR_UNSUPPORTED);
        return;
      }
      if (rc == MSG_SEND_FAILED) { writeErr(ERR_TABLE_FULL); return; }
      if (ack) {
        acks_[nextAck_].ack = ack;
        acks_[nextAck_].sentMs = now();
        nextAck_ = (nextAck_ + 1) % ACK_TABLE;
      }
      sentFrame(rc, ack, est);
      return;
    }
    case CMD_SEND_CHANNEL_TXT_MSG: {
      if (len < 7) break;
      if (f[1] != TXT_TYPE_PLAIN) { writeErr(ERR_UNSUPPORTED); return; }
      const uint32_t ts = get32(&f[3]);
      if (n.sendChannel(f[2], (const char*)&f[7], ts)) writeOk();
      else writeErr(ERR_NOT_FOUND);
      return;
    }
    case CMD_GET_CONTACTS: {
      if (iterating_) { writeErr(ERR_BAD_STATE); return; }
      iterSince_ = len >= 5 ? get32(&f[1]) : 0;
      out_[0] = RESP_CONTACTS_START;
      put32(&out_[1], uint32_t(n.contactCount()));
      write(out_, 5);
      iterating_ = true;
      iterIdx_ = 0;
      iterNewest_ = 0;
      return;
    }
    case CMD_SET_ADVERT_NAME: {
      if (len < 2) break;
      size_t nl = len - 1 < sizeof(cfg.name) - 1 ? len - 1 : sizeof(cfg.name) - 1;
      memcpy(cfg.name, &f[1], nl);
      cfg.name[nl] = 0;
      commitConfig();
      writeOk();
      return;
    }
    case CMD_SET_ADVERT_LATLON: {
      if (len < 9) break;
      int32_t lat = int32_t(get32(&f[1])), lon = int32_t(get32(&f[5]));
      if (lat > 90000000 || lat < -90000000 || lon > 180000000 || lon < -180000000) { writeErr(ERR_ILLEGAL_ARG); return; }
      n.setLocation(true, lat / 1e6, lon / 1e6);  // até o GPS ter posição
      writeOk();
      return;
    }
    case CMD_GET_DEVICE_TIME: {
      out_[0] = RESP_CURR_TIME;
      put32(&out_[1], n.getRTCClock()->getCurrentTime());
      write(out_, 5);
      return;
    }
    case CMD_SET_DEVICE_TIME: {
      if (len < 5) break;
      uint32_t secs = get32(&f[1]);
      if (secs >= n.getRTCClock()->getCurrentTime()) {
        n.getRTCClock()->setCurrentTime(secs);
        writeOk();
      } else {
        writeErr(ERR_ILLEGAL_ARG);
      }
      return;
    }
    case CMD_SEND_SELF_ADVERT: {
      if (n.advertise(len >= 2 && f[1] == 1)) writeOk();
      else writeErr(ERR_TABLE_FULL);
      return;
    }
    case CMD_RESET_PATH: {
      if (len < 1 + PUB_KEY_SIZE) break;
      c = byKey(&f[1], PUB_KEY_SIZE);
      if (!c) { writeErr(ERR_NOT_FOUND); return; }
      c->out_path_len = OUT_PATH_UNKNOWN;
      n.markContactsChanged();
      writeOk();
      return;
    }
    case CMD_ADD_UPDATE_CONTACT: {
      if (len < 1 + 32 + 2 + 1) break;
      uint32_t lastMod = n.getRTCClock()->getCurrentTime();
      c = byKey(&f[1], PUB_KEY_SIZE);
      if (c) {
        contactFromFrame(*c, lastMod, f, len);
        c->lastmod = lastMod;
        c->shared_secret_valid = false;
        n.markContactsChanged();
        writeOk();
      } else {
        ContactInfo nc;
        memset(&nc, 0, sizeof(nc));
        contactFromFrame(nc, lastMod, f, len);
        nc.lastmod = lastMod;
        if (n.addContact(nc)) { n.markContactsChanged(); writeOk(); }
        else writeErr(ERR_TABLE_FULL);
      }
      return;
    }
    case CMD_REMOVE_CONTACT: {
      if (len < 1 + PUB_KEY_SIZE) break;
      c = byKey(&f[1], PUB_KEY_SIZE);
      if (c && n.removeContact(*c)) { n.markContactsChanged(); writeOk(); }
      else writeErr(ERR_NOT_FOUND);
      return;
    }
    case CMD_SHARE_CONTACT: {
      if (len < 1 + PUB_KEY_SIZE) break;
      c = byKey(&f[1], PUB_KEY_SIZE);
      if (!c) writeErr(ERR_NOT_FOUND);
      else if (n.shareContactZeroHop(*c)) writeOk();
      else writeErr(ERR_TABLE_FULL);
      return;
    }
    case CMD_GET_CONTACT_BY_KEY: {
      if (len < 1 + PUB_KEY_SIZE) break;
      c = byKey(&f[1], PUB_KEY_SIZE);
      if (c) writeContact(RESP_CONTACT, *c);
      else writeErr(ERR_NOT_FOUND);
      return;
    }
    case CMD_EXPORT_CONTACT: {
      if (len < 1 + PUB_KEY_SIZE) {  // o próprio nó
        mesh::Packet* pkt = n.hasLoc_ && cfg.shareLocation ? n.createSelfAdvert(n.name(), n.lat_, n.lon_)
                                                           : n.createSelfAdvert(n.name());
        if (!pkt) { writeErr(ERR_TABLE_FULL); return; }
        pkt->header |= ROUTE_TYPE_FLOOD;
        out_[0] = RESP_EXPORT_CONTACT;
        uint8_t ol = pkt->writeTo(&out_[1]);
        n.releasePacket(pkt);
        write(out_, size_t(ol) + 1);
      } else {
        c = byKey(&f[1], PUB_KEY_SIZE);
        uint8_t ol;
        if (c && (ol = n.exportContact(*c, &out_[1])) > 0) {
          out_[0] = RESP_EXPORT_CONTACT;
          write(out_, size_t(ol) + 1);
        } else {
          writeErr(ERR_NOT_FOUND);
        }
      }
      return;
    }
    case CMD_IMPORT_CONTACT: {
      if (len <= 2 + 32 + 64) break;
      if (n.importContact(&f[1], uint8_t(len - 1))) { n.markContactsChanged(); writeOk(); }
      else writeErr(ERR_ILLEGAL_ARG);
      return;
    }
    case CMD_SYNC_NEXT_MESSAGE: {
      if (queueLen_ > 0) {
        Frame fr = queue_[0];
        for (int i = 0; i < queueLen_ - 1; i++) queue_[i] = queue_[i + 1];
        queueLen_--;
        write(fr.buf, fr.len);
      } else {
        out_[0] = RESP_NO_MORE_MESSAGES;
        write(out_, 1);
      }
      return;
    }
    case CMD_SET_RADIO_PARAMS: {
      if (len < 11) break;
      const uint32_t freq = get32(&f[1]), bw = get32(&f[5]);
      const uint8_t sf = f[9], cr = f[10];
      const uint8_t repeat = len > 11 ? f[11] : 0;
      if (repeat) { writeErr(ERR_ILLEGAL_ARG); return; }  // o FieldDeck não repete pacotes
      if (freq < 150000 || freq > 2500000 || sf < 5 || sf > 12 || cr < 5 || cr > 8 || bw < 7000 || bw > 500000) {
        writeErr(ERR_ILLEGAL_ARG);
        return;
      }
      cfg.freqMHz = freq / 1000.0f;
      cfg.bwKHz = bw / 1000.0f;
      cfg.sf = sf;
      cfg.cr = cr;
      cfg.preset = uint8_t(presetCount());  // personalizado, salvo se coincidir com um preset
      for (int i = 0; i < presetCount(); i++) {
        const RadioPreset* p = presetAt(i);
        if (uint32_t(p->freqMHz * 1000 + 0.5f) == freq && uint32_t(p->bwKHz * 1000 + 0.5f) == bw && p->sf == sf &&
            p->cr == cr)
          cfg.preset = uint8_t(i);
      }
      commitConfig();
      writeOk();
      return;
    }
    case CMD_SET_RADIO_TX_POWER: {
      if (len < 2) break;
      const int8_t p = int8_t(f[1]);
      if (p < -9 || p > MAX_TX_POWER) { writeErr(ERR_ILLEGAL_ARG); return; }
      cfg.txPower = p;
      commitConfig();
      writeOk();
      return;
    }
    case CMD_SET_TUNING_PARAMS:
      writeOk();  // atraso de RX e fator de airtime: fixos no FieldDeck
      return;
    case CMD_GET_TUNING_PARAMS: {
      out_[0] = RESP_TUNING_PARAMS;
      put32(&out_[1], 0);
      put32(&out_[5], 1000);
      write(out_, 9);
      return;
    }
    case CMD_SET_OTHER_PARAMS: {
      if (len < 2) break;
      cfg.autoAdd = (f[1] & 1) == 0;
      if (len >= 4) cfg.shareLocation = f[3] != 0;
      commitConfig();
      writeOk();
      return;
    }
    case CMD_SET_AUTOADD_CONFIG:
      writeOk();
      return;
    case CMD_GET_AUTOADD_CONFIG: {
      out_[0] = RESP_AUTOADD_CONFIG;
      out_[1] = 0x1E;  // todos os tipos
      out_[2] = 0;
      write(out_, 3);
      return;
    }
    case CMD_SET_PATH_HASH_MODE: {
      // f[1] = 0 (reservado), f[2] = modo: 0..2 → hash de 1..3 bytes
      if (len >= 3 && f[1] == 0 && f[2] <= 2) {
        cfg.pathHashSize = uint8_t(f[2] + 1);
        commitConfig();
        writeOk();
      } else {
        writeErr(ERR_ILLEGAL_ARG);
      }
      return;
    }
    case CMD_REBOOT: {
      if (len >= 7 && memcmp(&f[1], "reboot", 6) == 0 && hooks_.reboot) hooks_.reboot();
      return;
    }
    case CMD_GET_BATT_AND_STORAGE: {
      uint32_t used = 0, total = 0;
      if (hooks_.storageKb) hooks_.storageKb(used, total);
      out_[0] = RESP_BATT_AND_STORAGE;
      put16(&out_[1], hooks_.batteryMv ? hooks_.batteryMv() : 0);
      put32(&out_[3], used);
      put32(&out_[7], total);
      write(out_, 11);
      return;
    }
    case CMD_EXPORT_PRIVATE_KEY:
    case CMD_IMPORT_PRIVATE_KEY:
    case CMD_SIGN_START:
    case CMD_SIGN_DATA:
    case CMD_SIGN_FINISH:
    case CMD_FACTORY_RESET: {
      out_[0] = RESP_DISABLED;
      write(out_, 1);
      return;
    }
    case CMD_SEND_LOGIN: {
      if (len < 1 + PUB_KEY_SIZE) break;
      c = byKey(&f[1], PUB_KEY_SIZE);
      if (!c) { writeErr(ERR_NOT_FOUND); return; }
      uint32_t est = 0;
      int rc = n.login(*c, (const char*)&f[1 + PUB_KEY_SIZE], est);
      if (rc == MSG_SEND_FAILED) { writeErr(ERR_TABLE_FULL); return; }
      clearPending();
      memcpy(&pendingLogin_, c->id.pub_key, 4);
      sentFrame(rc, pendingLogin_, est);
      return;
    }
    case CMD_SEND_STATUS_REQ:
    case CMD_SEND_TELEMETRY_REQ:
    case CMD_SEND_BINARY_REQ:
    case CMD_SEND_PATH_DISCOVERY_REQ: {
      const uint8_t cmd = f[0];
      if (cmd == CMD_SEND_TELEMETRY_REQ && len == 4) {  // telemetria do próprio nó
        int i = 0;
        out_[i++] = PUSH_TELEMETRY_RESPONSE;
        out_[i++] = 0;
        memcpy(&out_[i], n.self_id.pub_key, 6);
        i += 6;
        const uint16_t mv = hooks_.batteryMv ? hooks_.batteryMv() : 0;
        out_[i++] = 1;  // canal LPP "self"
        out_[i++] = LPP_VOLTAGE;
        const uint16_t v = uint16_t(mv / 10);  // 0,01 V, big-endian
        out_[i++] = uint8_t(v >> 8);
        out_[i++] = uint8_t(v);
        write(out_, size_t(i));
        return;
      }
      const size_t keyAt = cmd == CMD_SEND_TELEMETRY_REQ ? 4 : cmd == CMD_SEND_PATH_DISCOVERY_REQ ? 2 : 1;
      if (len < keyAt + PUB_KEY_SIZE + (cmd == CMD_SEND_BINARY_REQ ? 1 : 0)) break;
      if (cmd == CMD_SEND_PATH_DISCOVERY_REQ && f[1] != 0) break;
      c = byKey(&f[keyAt], PUB_KEY_SIZE);
      if (!c) { writeErr(ERR_NOT_FOUND); return; }
      uint32_t tag = 0, est = 0;
      int rc;
      if (cmd == CMD_SEND_STATUS_REQ) {
        rc = n.sendRequest(*c, REQ_TYPE_GET_STATUS, tag, est);
      } else if (cmd == CMD_SEND_TELEMETRY_REQ) {
        rc = n.sendRequest(*c, REQ_TYPE_GET_TELEMETRY_DATA, tag, est);
      } else if (cmd == CMD_SEND_BINARY_REQ) {
        rc = n.sendRequest(*c, &f[1 + PUB_KEY_SIZE], uint8_t(len - 1 - PUB_KEY_SIZE), tag, est);
      } else {
        // descoberta de caminho = pedido de telemetria em inundação
        uint8_t req[9];
        req[0] = REQ_TYPE_GET_TELEMETRY_DATA;
        req[1] = uint8_t(~TELEM_PERM_BASE);
        memset(&req[2], 0, 3);
        n.getRNG()->random(&req[5], 4);
        const uint8_t save = c->out_path_len;
        c->out_path_len = OUT_PATH_UNKNOWN;
        rc = n.sendRequest(*c, req, sizeof(req), tag, est);
        c->out_path_len = save;
      }
      if (rc == MSG_SEND_FAILED) { writeErr(ERR_TABLE_FULL); return; }
      clearPending();
      if (cmd == CMD_SEND_STATUS_REQ) memcpy(&pendingStatus_, c->id.pub_key, 4);
      else if (cmd == CMD_SEND_TELEMETRY_REQ) pendingTelemetry_ = tag;
      else if (cmd == CMD_SEND_BINARY_REQ) pendingReq_ = tag;
      else pendingDiscovery_ = tag;
      sentFrame(rc, tag, est);
      return;
    }
    case CMD_SEND_ANON_REQ: {
      if (len <= 1 + PUB_KEY_SIZE) break;
      c = byKey(&f[1], PUB_KEY_SIZE);
      if (!c) { writeErr(ERR_NOT_FOUND); return; }
      uint32_t tag = 0, est = 0;
      int rc = n.sendAnonReq(*c, &f[1 + PUB_KEY_SIZE], uint8_t(len - 1 - PUB_KEY_SIZE), tag, est);
      if (rc == MSG_SEND_FAILED) { writeErr(ERR_TABLE_FULL); return; }
      clearPending();
      pendingReq_ = tag;
      sentFrame(rc, tag, est);
      return;
    }
    case CMD_HAS_CONNECTION: {
      if (len < 1 + PUB_KEY_SIZE) break;
      if (n.hasConnectionTo(&f[1])) writeOk();
      else writeErr(ERR_NOT_FOUND);
      return;
    }
    case CMD_LOGOUT: {
      if (len < 1 + PUB_KEY_SIZE) break;
      n.stopConnection(&f[1]);
      writeOk();
      return;
    }
    case CMD_GET_CHANNEL: {
      if (len < 2) break;
      ChannelDetails cd;
      if (f[1] >= CHANNELS || !n.getChannel(f[1], cd)) { writeErr(ERR_NOT_FOUND); return; }
      int i = 0;
      out_[i++] = RESP_CHANNEL_INFO;
      out_[i++] = f[1];
      strzcpy((char*)&out_[i], cd.name, 32);
      i += 32;
      memcpy(&out_[i], cd.channel.secret, 16);
      i += 16;
      write(out_, size_t(i));
      return;
    }
    case CMD_SET_CHANNEL: {
      if (len >= 2 + 32 + 32) { writeErr(ERR_UNSUPPORTED); return; }  // chaves de 256 bits: como o oficial
      if (len < 2 + 32 + 16) break;
      const uint8_t idx = f[1];
      if (idx >= CHANNELS) { writeErr(ERR_NOT_FOUND); return; }
      ChannelCfg& ch = cfg.channel[idx];
      strzcpy(ch.name, (const char*)&f[2], sizeof(ch.name));
      memcpy(ch.secret, &f[2 + 32], 16);
      ch.enabled = ch.name[0] != 0;
      commitConfig();
      writeOk();
      return;
    }
    case CMD_SEND_TRACE_PATH: {
      if (len <= 10 || len - 10 >= MAX_PACKET_PAYLOAD - 5) break;
      const uint8_t pathLen = uint8_t(len - 10), flags = f[9], sz = flags & 3;
      if ((pathLen >> sz) > MAX_PATH_SIZE || (pathLen % (1 << sz)) != 0) { writeErr(ERR_ILLEGAL_ARG); return; }
      const uint32_t tag = get32(&f[1]), auth = get32(&f[5]);
      mesh::Packet* pkt = n.createTrace(tag, auth, flags);
      if (!pkt) { writeErr(ERR_TABLE_FULL); return; }
      n.sendDirect(pkt, &f[10], pathLen);
      const uint32_t t = n._radio->getEstAirtimeFor(pkt->payload_len + pkt->path_len + 2);
      sentFrame(0, tag, n.calcDirectTimeoutMillisFor(t, uint8_t(pathLen >> sz)));
      return;
    }
    case CMD_SET_DEVICE_PIN:
      writeErr(ERR_UNSUPPORTED);  // o PIN muda-se no T-Deck, onde aparece no ecrã
      return;
    case CMD_GET_CUSTOM_VARS: {
      int i = 0;
      out_[i++] = RESP_CUSTOM_VARS;
      i += snprintf((char*)&out_[i], FRAME_MAX - 1, "gps:%d", cfg.gpsEnabled ? 1 : 0);
      write(out_, size_t(i));
      return;
    }
    case CMD_SET_CUSTOM_VAR: {
      if (len < 4) break;
      char* sp = (char*)&f[1];
      char* np = strchr(sp, ':');
      if (np && np - sp == 3 && memcmp(sp, "gps", 3) == 0) {
        cfg.gpsEnabled = np[1] == '1';
        commitConfig();
        writeOk();
      } else {
        writeErr(ERR_ILLEGAL_ARG);
      }
      return;
    }
    case CMD_GET_ADVERT_PATH: {
      if (len < PUB_KEY_SIZE + 2) break;
      const ContactExtra* x = n.extra(Node::keyOf(&f[2]));
      if (!x || !x->advertMs) { writeErr(ERR_NOT_FOUND); return; }
      int i = 0;
      out_[i++] = RESP_ADVERT_PATH;
      put32(&out_[i], n.getRTCClock()->getCurrentTime() - (now() - x->advertMs) / 1000);
      i += 4;
      out_[i++] = x->advertPathLen;
      memcpy(&out_[i], x->advertPath, size_t(x->advertHopsKept()) * x->advertHashSize());
      i += x->advertHopsKept() * x->advertHashSize();
      write(out_, size_t(i));
      return;
    }
    case CMD_GET_STATS: {
      if (len < 2) break;
      int i = 0;
      out_[i++] = RESP_STATS;
      out_[i++] = f[1];
      const Metrics& m = n.metrics();
      if (f[1] == 0) {
        put16(&out_[i], hooks_.batteryMv ? hooks_.batteryMv() : 0); i += 2;
        put32(&out_[i], now() / 1000); i += 4;
        put16(&out_[i], 0); i += 2;
        out_[i++] = uint8_t(n.queueLength());
      } else if (f[1] == 1) {
        put16(&out_[i], uint16_t(int16_t(n._radio->getNoiseFloor()))); i += 2;
        out_[i++] = uint8_t(int8_t(n.lastRssi_));
        out_[i++] = uint8_t(int8_t(n.lastSnr_ * 4));
        put32(&out_[i], n.airTxMs() / 1000); i += 4;
        put32(&out_[i], n.airRxMs() / 1000); i += 4;
      } else if (f[1] == 2) {
        put32(&out_[i], m.rxTotal); i += 4;
        put32(&out_[i], m.txTotal); i += 4;
        put32(&out_[i], n.getNumSentFlood()); i += 4;
        put32(&out_[i], n.getNumSentDirect()); i += 4;
        put32(&out_[i], n.getNumRecvFlood()); i += 4;
        put32(&out_[i], n.getNumRecvDirect()); i += 4;
        put32(&out_[i], 0); i += 4;
      } else {
        writeErr(ERR_ILLEGAL_ARG);
        return;
      }
      write(out_, size_t(i));
      return;
    }
    case CMD_GET_ALLOWED_REPEAT_FREQ: {
      out_[0] = RESP_ALLOWED_REPEAT_FREQ;  // nenhuma: o FieldDeck não repete
      write(out_, 1);
      return;
    }
    case CMD_SET_FLOOD_SCOPE_KEY: {
      if (len < 2) break;
      if (f[1] == 0) n.setSendScope(len >= 2 + 16 ? &f[2] : nullptr);
      else if (f[1] == 1) n.setSendUnscoped();
      else break;
      writeOk();
      return;
    }
    case CMD_SET_DEFAULT_FLOOD_SCOPE: {
      if (len >= 1 + 31 + 16) {
        const size_t nl = strnlen((const char*)&f[1], 31);
        if (nl == 0 || nl >= 31) { writeErr(ERR_ILLEGAL_ARG); return; }
        memcpy(cfg.scopeName, &f[1], nl);
        cfg.scopeName[nl] = 0;
        memcpy(cfg.scopeKey, &f[1 + 31], 16);
      } else {
        memset(cfg.scopeName, 0, sizeof(cfg.scopeName));
        memset(cfg.scopeKey, 0, sizeof(cfg.scopeKey));
      }
      commitConfig();
      writeOk();
      return;
    }
    case CMD_GET_DEFAULT_FLOOD_SCOPE: {
      out_[0] = RESP_DEFAULT_FLOOD_SCOPE;
      if (cfg.scopeName[0]) {
        memset(&out_[1], 0, 31);
        memcpy(&out_[1], cfg.scopeName, strnlen(cfg.scopeName, 30));
        memcpy(&out_[1 + 31], cfg.scopeKey, 16);
        write(out_, 1 + 31 + 16);
      } else {
        write(out_, 1);
      }
      return;
    }
    case CMD_RUN_CLI_COMMAND: {
      if (len < 3) break;
      const char* cmd = (const char*)&f[1];
      char reply[96];
      if (strcmp(cmd, "get name") == 0) snprintf(reply, sizeof(reply), "> %s", n.name());
      else if (strncmp(cmd, "set name ", 9) == 0) {
        strzcpy(cfg.name, cmd + 9, sizeof(cfg.name));
        commitConfig();
        snprintf(reply, sizeof(reply), "OK");
      } else if (strcmp(cmd, "reboot") == 0 && hooks_.reboot) {
        hooks_.reboot();
        return;
      } else {
        snprintf(reply, sizeof(reply), "Unknown command");
      }
      out_[0] = RESP_CLI_REPLY;
      size_t rl = strlen(reply);
      memcpy(&out_[1], reply, rl);
      write(out_, rl + 1);
      return;
    }
    default:
      writeErr(ERR_UNSUPPORTED);
      return;
  }
  // frame curto demais para o comando
  writeErr(ERR_ILLEGAL_ARG);
}

}  // namespace mc
