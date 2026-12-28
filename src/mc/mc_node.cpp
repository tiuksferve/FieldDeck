#include "app/etsi.h"
#include "mc/mc_node.h"

#include <stdio.h>
#include <string.h>

#include <new>
#ifdef ARDUINO
#include <esp_heap_caps.h>
#endif

#include <helpers/AdvertDataHelpers.h>
#include <helpers/TxtDataHelpers.h>
#include <SHA256.h>

// Resumos do sniffer no idioma das definições.
#define TR(pt, en) (config().lang ? (en) : (pt))

namespace mc {

// Como o examples/companion_radio do MeshCore.
static constexpr uint32_t SEND_TIMEOUT_BASE_MILLIS = 500;
static constexpr float FLOOD_SEND_TIMEOUT_FACTOR = 16.0f;
static constexpr float DIRECT_SEND_PERHOP_FACTOR = 6.0f;
static constexpr uint32_t DIRECT_SEND_PERHOP_EXTRA_MILLIS = 250;

bool Metrics::latency(uint32_t& avg, uint32_t& med, uint32_t& p90) const {
  if (!latN) return false;
  uint32_t v[32];
  uint64_t sum = 0;
  for (uint8_t i = 0; i < latN; i++) { v[i] = lat[i]; sum += lat[i]; }
  for (uint8_t i = 1; i < latN; i++)
    for (uint8_t j = i; j > 0 && v[j - 1] > v[j]; j--) { uint32_t t = v[j]; v[j] = v[j - 1]; v[j - 1] = t; }
  avg = uint32_t(sum / latN);
  med = v[latN / 2];
  p90 = v[(latN * 9) / 10 >= latN ? latN - 1 : (latN * 9) / 10];
  return true;
}

Node::Node(mesh::Radio& radio, mesh::MillisecondClock& ms, mesh::RNG& rng, mesh::RTCClock& rtc, mesh::PacketManager& mgr,
           SimpleMeshTables& tables)
    : BaseChatMesh(radio, ms, rng, rtc, mgr, tables), tables_(tables) {
#ifdef ARDUINO
  // ~200 KB: na PSRAM, longe da RAM interna (rádio, BLE, Wi-Fi)
  if (void* p = heap_caps_malloc(sizeof(Message) * MAX_MSGS, MALLOC_CAP_SPIRAM)) msgs_ = new (p) Message[MAX_MSGS];
  else
#endif
    msgs_ = new Message[MAX_MSGS];
}

uint32_t Node::keyOf(const uint8_t* pub) {
  uint32_t k;
  memcpy(&k, pub, 4);
  return k;
}

void Node::keyHex(uint32_t key, char* out) {
  uint8_t b[4];
  memcpy(b, &key, 4);
  snprintf(out, 9, "%02x%02x%02x%02x", b[0], b[1], b[2], b[3]);
}

uint32_t Node::selfKey() const { return keyOf(self_id.pub_key); }

void Node::begin(const uint8_t* identity, size_t idLen) {
  if (identity && (idLen == PRV_KEY_SIZE || idLen == PRV_KEY_SIZE + PUB_KEY_SIZE)) {
    self_id.readFrom(identity, idLen);
  } else {
    // Nova identidade; como o MeshCore, evita chaves começadas por 00 ou FF.
    int tries = 0;
    do {
      self_id = mesh::LocalIdentity(getRNG());
    } while (++tries < 10 && (self_id.pub_key[0] == 0x00 || self_id.pub_key[0] == 0xFF));
  }
  Mesh::begin();
  applyConfig();
}

size_t Node::exportIdentity(uint8_t* out, size_t cap) { return self_id.writeTo(out, cap); }

void Node::applyConfig() {
  const Config& c = config();
  if (nameOverride_[0]) snprintf(name_, sizeof(name_), "%s", nameOverride_);
  else if (c.name[0]) snprintf(name_, sizeof(name_), "%s", c.name);
  else snprintf(name_, sizeof(name_), "FieldDeck %02X%02X", self_id.pub_key[0], self_id.pub_key[1]);
  for (int i = 0; i < CHANNELS && i < MAX_GROUP_CHANNELS; i++) {
    ChannelDetails cd;
    memset(&cd, 0, sizeof(cd));
    if (c.channel[i].enabled && c.channel[i].name[0]) {
      snprintf(cd.name, sizeof(cd.name), "%s", c.channel[i].name);
      memcpy(cd.channel.secret, c.channel[i].secret, 16);
    }
    setChannel(i, cd);
  }
  // os canais mudaram: volta a ver quais dos ouvidos já estão configurados
  for (int i = 0; i < nHeardCh_; i++) {
    HeardChannel& h = heardCh_[i];
    h.slot = -1;
    h.known = false;
    h.name[0] = h.text[0] = 0;
    identifyChannel(h);
  }
  heardChVersion_++;
}

void Node::setName(const char* n) {
  snprintf(nameOverride_, sizeof(nameOverride_), "%s", n);
  snprintf(name_, sizeof(name_), "%s", n);
}

void Node::setLocation(bool has, double lat, double lon) {
  hasLoc_ = has;
  lat_ = lat;
  lon_ = lon;
}

// ── contactos ───────────────────────────────────────────────────────────────
bool Node::contactAt(int i, ContactInfo& out) { return getContactByIdx(uint32_t(MAX_ANON_CONTACTS + i), out); }

ContactInfo* Node::contactByKey(uint32_t key) {
  uint8_t p[4];
  memcpy(p, &key, 4);
  return lookupContactByPubKey(p, 4);
}

ContactExtra& Node::extraFor(uint32_t key) {
  for (int i = 0; i < nExtras_; i++)
    if (extras_[i].key == key) return extras_[i];
  if (nExtras_ < int(sizeof(extras_) / sizeof(extras_[0]))) {
    extras_[nExtras_] = ContactExtra();
    extras_[nExtras_].key = key;
    return extras_[nExtras_++];
  }
  int old = 0;
  for (int i = 1; i < nExtras_; i++)
    if (int32_t(extras_[i].heardMs - extras_[old].heardMs) < 0) old = i;
  extras_[old] = ContactExtra();
  extras_[old].key = key;
  return extras_[old];
}

const ContactExtra* Node::extra(uint32_t key) const {
  for (int i = 0; i < nExtras_; i++)
    if (extras_[i].key == key) return &extras_[i];
  return nullptr;
}

bool Node::removeContactByKey(uint32_t key) {
  ContactInfo* c = contactByKey(key);
  if (!c) return false;
  bool ok = removeContact(*c);
  contactsVersion_++;
  contactsDirty_ = true;
  return ok;
}

bool Node::setFavorite(uint32_t key, bool fav) {
  ContactInfo* c = contactByKey(key);
  if (!c) return false;
  if (fav) c->flags |= 0x01;
  else c->flags &= ~0x01;
  contactsVersion_++;
  contactsDirty_ = true;
  return true;
}

void Node::resetPath(uint32_t key) {
  ContactInfo* c = contactByKey(key);
  if (!c) return;
  resetPathTo(*c);
  contactsVersion_++;
  contactsDirty_ = true;
}

const char* Node::contactName(uint32_t key) {
  ContactInfo* c = contactByKey(key);
  if (c && c->name[0]) return c->name;
  static char buf[12];
  keyHex(key, buf);
  return buf;
}

const char* Node::nameForHash(uint8_t hash) {
  ContactInfo* c = lookupContactByPubKey(&hash, 1);
  return c && c->name[0] ? c->name : nullptr;
}

bool Node::addDiscovered(int i) {
  if (i < 0 || i >= nDiscovered_) return false;
  bool ok = addContact(discovered_[i]);
  if (ok) {
    for (int k = i; k + 1 < nDiscovered_; k++) discovered_[k] = discovered_[k + 1];
    nDiscovered_--;
    contactsVersion_++;
    contactsDirty_ = true;
  }
  return ok;
}

// Registo fixo de 151 bytes por contacto: chave, nome, tipo, marcas, caminho,
// horas, posição. O segredo partilhado volta a calcular-se ao arrancar.
static constexpr size_t REC = 32 + 32 + 1 + 1 + 1 + MAX_PATH_SIZE + 4 + 4 + 4 + 4 + 4;

size_t Node::exportContacts(uint8_t* out, size_t cap) {
  if (cap < 6) return 0;
  memcpy(out, "MDC1", 4);
  size_t o = 6;
  uint16_t n = 0;
  ContactInfo c;
  for (int i = 0; i < contactCount() && o + REC <= cap; i++) {
    if (!contactAt(i, c) || c.isEmptySlot()) continue;
    memcpy(out + o, c.id.pub_key, 32); o += 32;
    memcpy(out + o, c.name, 32); o += 32;
    out[o++] = c.type;
    out[o++] = c.flags;
    out[o++] = c.out_path_len;
    memcpy(out + o, c.out_path, MAX_PATH_SIZE); o += MAX_PATH_SIZE;
    memcpy(out + o, &c.last_advert_timestamp, 4); o += 4;
    memcpy(out + o, &c.lastmod, 4); o += 4;
    memcpy(out + o, &c.gps_lat, 4); o += 4;
    memcpy(out + o, &c.gps_lon, 4); o += 4;
    memcpy(out + o, &c.sync_since, 4); o += 4;
    n++;
  }
  memcpy(out + 4, &n, 2);
  return o;
}

int Node::importContacts(const uint8_t* in, size_t len) {
  if (len < 6 || memcmp(in, "MDC1", 4) != 0) return -1;
  uint16_t n;
  memcpy(&n, in + 4, 2);
  size_t o = 6;
  int added = 0;
  for (uint16_t i = 0; i < n && o + REC <= len; i++) {
    ContactInfo c;
    memset(&c, 0, sizeof(c));
    memcpy(c.id.pub_key, in + o, 32); o += 32;
    memcpy(c.name, in + o, 32); o += 32;
    c.name[31] = 0;
    c.type = in[o++];
    c.flags = in[o++];
    c.out_path_len = in[o++];
    memcpy(c.out_path, in + o, MAX_PATH_SIZE); o += MAX_PATH_SIZE;
    memcpy(&c.last_advert_timestamp, in + o, 4); o += 4;
    memcpy(&c.lastmod, in + o, 4); o += 4;
    memcpy(&c.gps_lat, in + o, 4); o += 4;
    memcpy(&c.gps_lon, in + o, 4); o += 4;
    memcpy(&c.sync_since, in + o, 4); o += 4;
    if (!c.isEmptySlot() && !contactByKey(keyOf(c.id.pub_key)) && addContact(c)) added++;
  }
  contactsVersion_++;
  return added;
}

float Node::getAirtimeBudgetFactor() const {
  const float duty = etsi::dutyPercent(config().freqMHz, config().bwKHz);
  return duty >= 50 ? 1.0f : 100.0f / duty - 1.0f;  // emite d, espera (100 − d)
}

bool Node::isAutoAddEnabled() const { return config().autoAdd; }
bool Node::shouldAutoAddContactType(uint8_t type) const { return config().autoAdd; }

void Node::onDiscoveredContact(ContactInfo& contact, bool is_new, uint8_t path_len, const uint8_t* path) {
  const uint32_t key = keyOf(contact.id.pub_key);
  ContactExtra& x = extraFor(key);
  x.heardMs = x.advertMs = _ms->getMillis();
  x.snr = lastSnr_;
  x.rssi = lastRssi_;
  x.hops = int8_t(path_len & 63);
  // Guarda os primeiros saltos que cabem em 8 bytes, com o tamanho do hash (bits 6–7).
  const uint8_t sz = uint8_t((path_len >> 6) + 1), fit = uint8_t(sizeof(x.advertPath) / sz);
  const uint8_t kept = uint8_t(path_len & 63) > fit ? fit : uint8_t(path_len & 63);
  x.advertPathLen = uint8_t(((sz - 1) << 6) | kept);
  if (path) memcpy(x.advertPath, path, size_t(kept) * sz);
  metrics_.advertsHeard++;
  contactsVersion_++;
  if (listener_) listener_->onAdvert(contact, is_new);
  if (contactByKey(key)) {
    contactsDirty_ = true;
  } else {
    // não adicionado (adição automática desligada ou lista cheia): fica à espera
    int slot = -1;
    for (int i = 0; i < nDiscovered_; i++)
      if (keyOf(discovered_[i].id.pub_key) == key) slot = i;
    if (slot < 0) {
      if (nDiscovered_ < MAX_DISCOVERED) slot = nDiscovered_++;
      else {
        for (int i = 0; i + 1 < MAX_DISCOVERED; i++) discovered_[i] = discovered_[i + 1];
        slot = MAX_DISCOVERED - 1;
      }
    }
    discovered_[slot] = contact;
  }
  if (curRx_) {
    static const char* types[] = {"?", "chat", "repetidor", "room", "sensor"};
    static const char* typesEn[] = {"?", "chat", "repeater", "room", "sensor"};
    snprintf(curRx_->summary, sizeof(curRx_->summary), "%s (%s)", contact.name,
             contact.type < 5 ? (config().lang ? typesEn : types)[contact.type] : "?");
  }
}

void Node::onContactPathUpdated(const ContactInfo& contact) {
  if (listener_) listener_->onPathUpdated(contact);
  metrics_.pathUpdates++;
  contactsVersion_++;
  contactsDirty_ = true;
}

// ── mensagens ───────────────────────────────────────────────────────────────
Message& Node::pushMessage() {
  if (nMsgs_ == MAX_MSGS && msgs_[headMsg_].conv.kind != CONV_CHANNEL) {
    // A mais antiga é uma direta ou de room: sai antes a de canal mais antiga
    // (as mais antigas descem um lugar e a direta fica).
    size_t ch = 0;
    while (ch < nMsgs_ && messageAt(ch).conv.kind != CONV_CHANNEL) ch++;
    if (ch < nMsgs_) {
      for (size_t j = ch; j > 0; j--) msgs_[(headMsg_ + j) % MAX_MSGS] = msgs_[(headMsg_ + j - 1) % MAX_MSGS];
    }
  }
  Message& m = msgs_[headMsg_];
  headMsg_ = (headMsg_ + 1) % MAX_MSGS;
  if (nMsgs_ < MAX_MSGS) nMsgs_++;
  m = Message();
  m.id = nextMsgId_++;
  m.ms = _ms->getMillis();
  msgsVersion_++;
  return m;
}

static constexpr uint32_t MC_MSGS_MAGIC = 0x434D534D;    // "MSMC"
static constexpr uint32_t MC_EXTRAS_MAGIC = 0x43585345;  // "ESXC"
static constexpr uint16_t MC_PERSIST_VERSION = 1;

bool Node::saveMessages(persist::Sink& s, uint32_t nowMs, uint32_t epoch) const {
  if (!persist::writeHeader(s, MC_MSGS_MAGIC, MC_PERSIST_VERSION, sizeof(Message), uint32_t(nMsgs_), nowMs, epoch))
    return false;
  for (size_t i = 0; i < nMsgs_; i++)
    if (!s.write(&messageAt(i), sizeof(Message))) return false;
  return true;
}

void Node::ageLoadedMessages(uint32_t loadMs, uint32_t extra) {
  for (size_t i = 0; i < nMsgs_; i++) {
    Message& m = msgs_[(headMsg_ + MAX_MSGS - nMsgs_ + i) % MAX_MSGS];
    m.ms = persist::older(m.ms, loadMs, extra);
  }
  msgsVersion_++;
}

void Node::ageLoadedExtras(uint32_t loadMs, uint32_t extra) {
  for (int i = 0; i < nExtras_; i++) {
    extras_[i].heardMs = persist::older(extras_[i].heardMs, loadMs, extra);
    extras_[i].advertMs = persist::older(extras_[i].advertMs, loadMs, extra);
  }
}

int Node::loadMessages(persist::Source& s, uint32_t nowMs, uint32_t epoch, persist::Pending* pending) {
  persist::Header h;
  if (!persist::readHeader(s, MC_MSGS_MAGIC, MC_PERSIST_VERSION, sizeof(Message), h)) return -1;
  if (pending) pending->set(h, nowMs, epoch);
  const persist::Rebase rb(h, nowMs, epoch);
  int n = 0;
  Message m;
  for (uint32_t i = 0; i < h.count; i++) {
    if (s.read(&m, sizeof(Message)) != sizeof(Message)) break;
    m.ms = rb(m.ms);
    // As novas tentativas e as sessões não sobrevivem: uma DM sem ACK fica falhada.
    if (m.timeoutAt) {
      m.timeoutAt = 0;
      if (m.mine && m.conv.kind != CONV_CHANNEL && (m.status == ST_SENT || m.status == ST_REPEATED)) m.status = ST_FAILED;
    }
    Message& slot = msgs_[headMsg_];
    headMsg_ = (headMsg_ + 1) % MAX_MSGS;
    if (nMsgs_ < MAX_MSGS) nMsgs_++;
    slot = m;
    if (m.id >= nextMsgId_) nextMsgId_ = m.id + 1;
    n++;
  }
  msgsVersion_++;
  return n;
}

bool Node::saveExtras(persist::Sink& s, uint32_t nowMs, uint32_t epoch) const {
  if (!persist::writeHeader(s, MC_EXTRAS_MAGIC, MC_PERSIST_VERSION, sizeof(ContactExtra), uint32_t(nExtras_), nowMs,
                            epoch))
    return false;
  for (int i = 0; i < nExtras_; i++)
    if (!s.write(&extras_[i], sizeof(ContactExtra))) return false;
  return true;
}

int Node::loadExtras(persist::Source& s, uint32_t nowMs, uint32_t epoch, persist::Pending* pending) {
  persist::Header h;
  if (!persist::readHeader(s, MC_EXTRAS_MAGIC, MC_PERSIST_VERSION, sizeof(ContactExtra), h)) return -1;
  if (pending) pending->set(h, nowMs, epoch);
  const persist::Rebase rb(h, nowMs, epoch);
  int n = 0;
  static ContactExtra x;  // grande (~1 KB): fora da pilha
  for (uint32_t i = 0; i < h.count; i++) {
    if (s.read(&x, sizeof(ContactExtra)) != sizeof(ContactExtra)) break;
    if (!x.key) continue;
    bool have = false;
    for (int k = 0; k < nExtras_ && !have; k++) have = extras_[k].key == x.key;
    if (have || nExtras_ >= int(sizeof(extras_) / sizeof(extras_[0]))) continue;
    x.heardMs = rb(x.heardMs);
    x.advertMs = rb(x.advertMs);
    extras_[nExtras_++] = x;
    n++;
  }
  return n;
}

const Message& Node::messageAt(size_t i) const { return msgs_[(headMsg_ + MAX_MSGS - nMsgs_ + i) % MAX_MSGS]; }

Message* Node::findMessage(uint32_t id) {
  for (size_t i = nMsgs_; i-- > 0;) {
    Message& m = msgs_[(headMsg_ + MAX_MSGS - nMsgs_ + i) % MAX_MSGS];
    if (m.id == id) return &m;
  }
  return nullptr;
}

bool Node::isDuplicate(const ConvKey& k, uint32_t author, uint32_t epoch, const char* text) const {
  // As novas tentativas de quem envia chegam como pacotes diferentes.
  for (size_t i = nMsgs_, n = 0; i-- > 0 && n < 60; n++) {
    const Message& m = messageAt(i);
    if (m.conv == k && m.author == author && m.epoch == epoch && strcmp(m.text, text) == 0) return true;
  }
  return false;
}

static int8_t hopsOf(const mesh::Packet* pkt) { return pkt->isRouteFlood() ? int8_t(pkt->getPathHashCount()) : -1; }

void Node::onMessageRecv(const ContactInfo& contact, mesh::Packet* pkt, uint32_t sender_timestamp, const char* text) {
  const uint32_t key = keyOf(contact.id.pub_key);
  ConvKey k;
  k.kind = contact.type == ADV_TYPE_ROOM ? CONV_ROOM : CONV_DM;
  k.key = key;
  ContactExtra& x = extraFor(key);
  x.heardMs = _ms->getMillis();
  x.snr = pkt->getSNR();
  x.rssi = lastRssi_;
  if (curRx_) snprintf(curRx_->summary, sizeof(curRx_->summary), TR("DM de %s", "DM from %s"), contact.name);
  if (isDuplicate(k, key, sender_timestamp, text)) return;
  if (listener_) listener_->onContactMessage(contact, pkt, sender_timestamp, TXT_TYPE_PLAIN, nullptr, 0, text);
  Message& m = pushMessage();
  m.conv = k;
  m.author = key;
  snprintf(m.authorName, sizeof(m.authorName), "%s", contact.name);
  snprintf(m.text, sizeof(m.text), "%s", text);
  m.epoch = sender_timestamp;
  m.snr = pkt->getSNR();
  m.hops = hopsOf(pkt);
  m.unread = true;
}

void Node::onCommandDataRecv(const ContactInfo& contact, mesh::Packet* pkt, uint32_t sender_timestamp, const char* text) {
  const uint32_t key = keyOf(contact.id.pub_key);
  if (listener_) listener_->onContactMessage(contact, pkt, sender_timestamp, TXT_TYPE_CLI_DATA, nullptr, 0, text);
  Message& m = pushMessage();
  m.conv.kind = CONV_DM;
  m.conv.key = key;
  m.author = key;
  m.cli = true;
  snprintf(m.authorName, sizeof(m.authorName), "%s", contact.name);
  snprintf(m.text, sizeof(m.text), "%s", text);
  m.epoch = sender_timestamp;
  m.snr = pkt->getSNR();
  m.hops = hopsOf(pkt);
  m.unread = true;
}

void Node::onSignedMessageRecv(const ContactInfo& contact, mesh::Packet* pkt, uint32_t sender_timestamp,
                               const uint8_t* sender_prefix, const char* text) {
  // Publicação num room server: quem escreveu vem nos 4 bytes assinados.
  ConvKey k;
  k.kind = CONV_ROOM;
  k.key = keyOf(contact.id.pub_key);
  const uint32_t author = keyOf(sender_prefix);
  if (curRx_) snprintf(curRx_->summary, sizeof(curRx_->summary), "room %s", contact.name);
  if (isDuplicate(k, author, sender_timestamp, text)) return;
  if (listener_)
    listener_->onContactMessage(contact, pkt, sender_timestamp, TXT_TYPE_SIGNED_PLAIN, sender_prefix, 4, text);
  Message& m = pushMessage();
  m.conv = k;
  m.author = author;
  m.mine = author == selfKey();
  snprintf(m.authorName, sizeof(m.authorName), "%s", m.mine ? name_ : contactName(author));
  snprintf(m.text, sizeof(m.text), "%s", text);
  m.epoch = sender_timestamp;
  m.snr = pkt->getSNR();
  m.hops = hopsOf(pkt);
  m.status = m.mine ? ST_DELIVERED : ST_RECEIVED;
  m.unread = !m.mine;
}

static void markDecoded(PacketLog* e, const char* who) {
  if (e) snprintf(e->summary, sizeof(e->summary), TR("para n\xC3\xB3s, de %s", "for us, from %s"), who);
}

void Node::onPeerDataRecv(mesh::Packet* packet, uint8_t type, int sender_idx, const uint8_t* secret, uint8_t* data,
                          size_t len) {
  if (curRx_) {
    const char* n = nameForHash(curRx_->src);
    char hx[4];
    snprintf(hx, sizeof(hx), "%02X", curRx_->src);
    markDecoded(curRx_, n ? n : hx);
  }
  BaseChatMesh::onPeerDataRecv(packet, type, sender_idx, secret, data, len);  // os handlers podem pôr o conteúdo
}

bool Node::onPeerPathRecv(mesh::Packet* packet, int sender_idx, const uint8_t* secret, uint8_t* path, uint8_t path_len,
                          uint8_t extra_type, uint8_t* extra, uint8_t extra_len) {
  if (curRx_) {
    const char* n = nameForHash(curRx_->src);
    char hx[4];
    snprintf(hx, sizeof(hx), "%02X", curRx_->src);
    markDecoded(curRx_, n ? n : hx);
  }
  return BaseChatMesh::onPeerPathRecv(packet, sender_idx, secret, path, path_len, extra_type, extra, extra_len);
}

void Node::onChannelMessageRecv(const mesh::GroupChannel& channel, mesh::Packet* pkt, uint32_t timestamp, const char* text) {
  const int idx = findChannelIdx(channel);
  if (idx < 0) return;
  ConvKey k;
  k.kind = CONV_CHANNEL;
  k.key = uint32_t(idx);
  // "nome: mensagem"
  char who[32] = "";
  const char* body = text;
  const char* sep = strstr(text, ": ");
  if (sep && sep - text < int(sizeof(who))) {
    memcpy(who, text, size_t(sep - text));
    who[sep - text] = 0;
    body = sep + 2;
  }
  // o autor como contacto, se tivermos um com esse nome
  uint32_t author = 0;
  ContactInfo* c = who[0] ? searchContactsByPrefix(who) : nullptr;
  if (c && strcmp(c->name, who) == 0) author = keyOf(c->id.pub_key);
  if (curRx_) snprintf(curRx_->summary, sizeof(curRx_->summary), "#%s %s", channelName(idx), who);
  if (isDuplicate(k, author, timestamp, body)) return;
  if (listener_) listener_->onChannelMessage(idx, pkt, timestamp, text);
  Message& m = pushMessage();
  m.conv = k;
  m.author = author;
  snprintf(m.authorName, sizeof(m.authorName), "%s", who);
  snprintf(m.text, sizeof(m.text), "%s", body);
  m.epoch = timestamp;
  m.snr = pkt->getSNR();
  m.hops = hopsOf(pkt);
  m.unread = true;
}

bool Node::sendDm(uint32_t key, const char* text) {
  ContactInfo* c = contactByKey(key);
  if (!c || !text[0] || strlen(text) > MAX_TEXT_LEN) return false;
  Message& m = pushMessage();
  m.conv.kind = c->type == ADV_TYPE_ROOM ? CONV_ROOM : CONV_DM;
  m.conv.key = key;
  m.mine = true;
  m.author = selfKey();
  snprintf(m.authorName, sizeof(m.authorName), "%s", name_);
  snprintf(m.text, sizeof(m.text), "%s", text);
  m.epoch = getRTCClock()->getCurrentTimeUnique();
  uint32_t est = 0;
  sendingMsgId_ = m.id;
  int rc = sendMessage(*c, m.epoch, 0, m.text, m.expectedAck[0], est);
  sendingMsgId_ = 0;
  metrics_.dmSent++;
  if (rc == MSG_SEND_FAILED) {
    m.status = ST_FAILED;
    metrics_.dmFailed++;
    return false;
  }
  m.status = ST_SENT;
  m.flood = rc == MSG_SEND_SENT_FLOOD;
  m.timeoutAt = _ms->getMillis() + est;
  return true;
}

int Node::sendDmFromApp(ContactInfo& c, uint32_t epoch, uint8_t attempt, const char* text, uint32_t& expectedAck,
                        uint32_t& est) {
  const uint32_t key = keyOf(c.id.pub_key);
  ConvKey k;
  k.kind = c.type == ADV_TYPE_ROOM ? CONV_ROOM : CONV_DM;
  k.key = key;
  // Uma nova tentativa da app é a mesma mensagem (mesma hora e texto).
  Message* m = nullptr;
  for (size_t i = nMsgs_, n = 0; i-- > 0 && n < 60 && !m; n++) {
    Message& x = msgs_[(headMsg_ + MAX_MSGS - nMsgs_ + i) % MAX_MSGS];
    if (x.mine && x.app && x.conv == k && x.epoch == epoch && strcmp(x.text, text) == 0) m = &x;
  }
  if (!m) {
    m = &pushMessage();
    m->conv = k;
    m->mine = true;
    m->app = true;
    m->author = selfKey();
    snprintf(m->authorName, sizeof(m->authorName), "%s", name_);
    snprintf(m->text, sizeof(m->text), "%s", text);
    m->epoch = epoch;
    metrics_.dmSent++;
  }
  const uint8_t slot = attempt < DM_ATTEMPTS ? attempt : DM_ATTEMPTS - 1;
  sendingMsgId_ = m->id;
  int rc = sendMessage(c, epoch, attempt, text, expectedAck, est);
  sendingMsgId_ = 0;
  m->attempt = slot;
  m->expectedAck[slot] = expectedAck;
  if (rc == MSG_SEND_FAILED) {
    m->status = ST_FAILED;
    m->timeoutAt = 0;
  } else {
    m->status = ST_SENT;
    m->flood = rc == MSG_SEND_SENT_FLOOD;
    m->timeoutAt = _ms->getMillis() + est;
  }
  msgsVersion_++;
  return rc;
}

void Node::resend(Message& m) {
  ContactInfo* c = contactByKey(m.conv.key);
  if (!c) { m.status = ST_FAILED; metrics_.dmFailed++; msgsVersion_++; return; }
  m.attempt++;
  // última tentativa: esquece o caminho e vai em inundação
  if (m.attempt == DM_ATTEMPTS - 1 && c->out_path_len != OUT_PATH_UNKNOWN) resetPathTo(*c);
  uint32_t est = 0;
  sendingMsgId_ = m.id;
  int rc = sendMessage(*c, m.epoch, m.attempt, m.text, m.expectedAck[m.attempt], est);
  sendingMsgId_ = 0;
  if (rc == MSG_SEND_FAILED) { m.status = ST_FAILED; metrics_.dmFailed++; }
  else {
    m.flood = rc == MSG_SEND_SENT_FLOOD;
    m.timeoutAt = _ms->getMillis() + est;
  }
  msgsVersion_++;
}

bool Node::sendCli(uint32_t key, const char* command) {
  ContactInfo* c = contactByKey(key);
  if (!c) return false;
  uint32_t est;
  if (sendCommandData(*c, getRTCClock()->getCurrentTimeUnique(), 0, TXT_TYPE_CLI_DATA, command, est) == MSG_SEND_FAILED)
    return false;
  Message& m = pushMessage();
  m.conv.kind = CONV_DM;
  m.conv.key = key;
  m.mine = true;
  m.cli = true;
  m.author = selfKey();
  snprintf(m.text, sizeof(m.text), "%s", command);
  m.epoch = getRTCClock()->getCurrentTime();
  m.status = ST_SENT;
  return true;
}

bool Node::sendChannel(int idx, const char* text, uint32_t epoch) {
  ChannelDetails cd;
  if (!getChannel(idx, cd) || !cd.name[0] || !text[0]) return false;
  Message& m = pushMessage();
  m.conv.kind = CONV_CHANNEL;
  m.conv.key = uint32_t(idx);
  m.mine = true;
  m.author = selfKey();
  snprintf(m.authorName, sizeof(m.authorName), "%s", name_);
  snprintf(m.text, sizeof(m.text), "%s", text);
  m.epoch = epoch ? epoch : getRTCClock()->getCurrentTimeUnique();
  m.flood = true;
  sendingMsgId_ = m.id;
  bool ok = sendGroupMessage(m.epoch, cd.channel, name_, m.text, int(strlen(m.text)));
  sendingMsgId_ = 0;
  m.status = ok ? ST_SENT : ST_FAILED;
  metrics_.chSent++;
  return ok;
}

// Guarda o hash do nosso pacote para reconhecer o eco dos repetidores.
// Região (flood scope), como no companion_radio do MeshCore: o código de
// transporte é HMAC-SHA256(chave, tipo ‖ payload), 2 bytes, sem 0000 nem FFFF.
// Os repetidores com regiões só encaminham o que tem o código de uma região
// que aceitam (sem código = região "*").
static bool zeroKey(const uint8_t* k) {
  for (int i = 0; i < 16; i++)
    if (k[i]) return false;
  return true;
}

uint16_t Node::transportCode(const uint8_t key[16], const mesh::Packet* pkt) {
  uint16_t code;
  SHA256 sha;
  sha.resetHMAC(key, 16);
  const uint8_t type = pkt->getPayloadType();
  sha.update(&type, 1);
  sha.update(pkt->payload, pkt->payload_len);
  sha.finalizeHMAC(key, 16, &code, 2);
  if (code == 0) code++;
  else if (code == 0xFFFF) code--;
  return code;
}

void Node::setSendScope(const uint8_t* key) {
  if (key) memcpy(sendScope_, key, 16);
  else memset(sendScope_, 0, 16);
  sendUnscoped_ = false;
}

void Node::floodScoped(mesh::Packet* pkt, uint32_t delay_millis) {
  const uint8_t* key = zeroKey(sendScope_) ? config().scopeKey : sendScope_;
  if (sendUnscoped_ || zeroKey(key)) {
    sendFlood(pkt, delay_millis, pathHashSize());
    return;
  }
  uint16_t codes[2] = {transportCode(key, pkt), 0};
  sendFlood(pkt, codes, delay_millis, pathHashSize());
}

void Node::sendFloodScoped(const ContactInfo& recipient, mesh::Packet* pkt, uint32_t delay_millis) {
  if (sendingMsgId_) {
    Message* m = findMessage(sendingMsgId_);
    uint8_t h[MAX_HASH_SIZE];
    pkt->calculatePacketHash(h);
    if (m) memcpy(m->pktHash, h, 4);
  }
  floodScoped(pkt, delay_millis);
}

void Node::sendFloodScoped(const mesh::GroupChannel& channel, mesh::Packet* pkt, uint32_t delay_millis) {
  if (sendingMsgId_) {
    Message* m = findMessage(sendingMsgId_);
    uint8_t h[MAX_HASH_SIZE];
    pkt->calculatePacketHash(h);
    if (m) memcpy(m->pktHash, h, 4);
  }
  floodScoped(pkt, delay_millis);
}

ContactInfo* Node::processAck(const uint8_t* data) {
  if (listener_) listener_->onAckReceived(data);
  const uint32_t now = _ms->getMillis();
  for (size_t i = nMsgs_, n = 0; i-- > 0 && n < 80; n++) {
    Message& m = msgs_[(headMsg_ + MAX_MSGS - nMsgs_ + i) % MAX_MSGS];
    if (!m.mine || m.conv.kind == CONV_CHANNEL || m.status == ST_DELIVERED || m.status == ST_RECEIVED) continue;
    for (int a = 0; a <= m.attempt && a < DM_ATTEMPTS; a++) {
      if (memcmp(&m.expectedAck[a], data, 4) != 0) continue;
      if (m.status == ST_FAILED && metrics_.dmFailed) metrics_.dmFailed--;  // ACK atrasado
      m.status = ST_DELIVERED;
      m.timeoutAt = 0;
      m.ackMs = now - m.ms;
      metrics_.dmAcked++;
      metrics_.lat[metrics_.latHead] = m.ackMs;
      metrics_.latHead = (metrics_.latHead + 1) % 32;
      if (metrics_.latN < 32) metrics_.latN++;
      msgsVersion_++;
      if (curRx_) snprintf(curRx_->summary, sizeof(curRx_->summary), TR("ACK de %s", "ACK from %s"), contactName(m.conv.key));
      return contactByKey(m.conv.key);
    }
  }
  return checkConnectionsAck(data);
}

uint32_t Node::calcFloodTimeoutMillisFor(uint32_t pkt_airtime_millis) const {
  return SEND_TIMEOUT_BASE_MILLIS + uint32_t(FLOOD_SEND_TIMEOUT_FACTOR * pkt_airtime_millis);
}

uint32_t Node::calcDirectTimeoutMillisFor(uint32_t pkt_airtime_millis, uint8_t path_len) const {
  uint8_t hops = path_len & 63;
  return SEND_TIMEOUT_BASE_MILLIS +
         uint32_t((pkt_airtime_millis * DIRECT_SEND_PERHOP_FACTOR + DIRECT_SEND_PERHOP_EXTRA_MILLIS) * (hops + 1));
}

size_t Node::unread(const ConvKey& k) const {
  size_t n = 0;
  for (size_t i = 0; i < nMsgs_; i++) {
    const Message& m = messageAt(i);
    n += m.unread && m.conv == k;
  }
  return n;
}

size_t Node::unreadTotal() const {
  size_t n = 0;
  for (size_t i = 0; i < nMsgs_; i++) n += messageAt(i).unread;
  return n;
}

void Node::markRead(const ConvKey& k) {
  bool changed = false;
  for (size_t i = 0; i < nMsgs_; i++) {
    Message& m = msgs_[(headMsg_ + MAX_MSGS - nMsgs_ + i) % MAX_MSGS];
    if (m.unread && m.conv == k) { m.unread = false; changed = true; }
  }
  if (changed) msgsVersion_++;
}

size_t Node::deleteConversation(const ConvKey& k) {
  const size_t start = (headMsg_ + MAX_MSGS - nMsgs_) % MAX_MSGS;
  size_t w = 0;
  for (size_t i = 0; i < nMsgs_; i++) {
    Message& m = msgs_[(start + i) % MAX_MSGS];
    if (m.conv == k) continue;
    if (w != i) msgs_[(start + w) % MAX_MSGS] = m;
    w++;
  }
  const size_t removed = nMsgs_ - w;
  nMsgs_ = w;
  headMsg_ = (start + w) % MAX_MSGS;
  if (removed) msgsVersion_++;
  return removed;
}

const Message* Node::lastOf(const ConvKey& k) const {
  for (size_t i = nMsgs_; i-- > 0;)
    if (messageAt(i).conv == k) return &messageAt(i);
  return nullptr;
}

size_t Node::conversations(ConvKey* out, size_t cap) {
  size_t n = 0;
  const Config& c = config();
  for (int i = 0; i < CHANNELS && n < cap; i++) {
    if (!c.channel[i].enabled || !c.channel[i].name[0]) continue;
    out[n].kind = CONV_CHANNEL;
    out[n].key = uint32_t(i);
    n++;
  }
  for (size_t i = nMsgs_; i-- > 0 && n < cap;) {
    const ConvKey& k = messageAt(i).conv;
    if (k.kind == CONV_CHANNEL) continue;
    bool seen = false;
    for (size_t j = 0; j < n && !seen; j++) seen = out[j] == k;
    if (!seen) out[n++] = k;
  }
  return n;
}

const char* Node::channelName(int idx) const {
  if (idx < 0 || idx >= CHANNELS) return "?";
  return config().channel[idx].name;
}

// ── repetidores e rooms ─────────────────────────────────────────────────────
Session& Node::sessionFor(uint32_t key) {
  for (Session& s : sessions_)
    if (s.key == key) return s;
  Session* old = &sessions_[0];
  for (Session& s : sessions_) {
    if (s.key == 0) { old = &s; break; }
    if (s.sinceMs < old->sinceMs) old = &s;
  }
  *old = Session();
  old->key = key;
  return *old;
}

const Session* Node::session(uint32_t key) const {
  for (const Session& s : sessions_)
    if (s.key == key && key) return &s;
  return nullptr;
}

bool Node::login(uint32_t key, const char* password) {
  ContactInfo* c = contactByKey(key);
  uint32_t est = 0;
  return c && login(*c, password, est) != MSG_SEND_FAILED;
}

int Node::login(ContactInfo& c, const char* password, uint32_t& est) {
  int rc = sendLogin(c, password, est);
  if (rc == MSG_SEND_FAILED) return rc;
  const uint32_t key = keyOf(c.id.pub_key);
  pendingLogin_ = key;
  Session& s = sessionFor(key);
  s.state = SS_LOGGING_IN;
  s.sinceMs = _ms->getMillis();
  s.timeoutAt = s.sinceMs + est + 2000;
  return rc;
}

bool Node::requestStatus(uint32_t key) {
  ContactInfo* c = contactByKey(key);
  if (!c) return false;
  uint32_t tag, est = 0;
  if (sendRequest(*c, REQ_TYPE_GET_STATUS, tag, est) == MSG_SEND_FAILED) return false;
  pendingStatus_ = key;
  Session& s = sessionFor(key);
  s.statusPending = true;
  s.statusTimeoutAt = _ms->getMillis() + est + 2000;
  return true;
}

void Node::logout(uint32_t key) {
  uint8_t pub[PUB_KEY_SIZE];
  ContactInfo* c = contactByKey(key);
  if (c) {
    memcpy(pub, c->id.pub_key, PUB_KEY_SIZE);
    stopConnection(pub);
  }
  for (Session& s : sessions_)
    if (s.key == key) s = Session();
}

void Node::onContactResponse(const ContactInfo& contact, const uint8_t* data, uint8_t len) {
  if (listener_) listener_->onResponse(contact, data, len);
  const uint32_t key = keyOf(contact.id.pub_key);
  ContactExtra& x = extraFor(key);
  x.heardMs = _ms->getMillis();
  if (pendingLogin_ && pendingLogin_ == key && len >= 5) {
    pendingLogin_ = 0;
    Session& s = sessionFor(key);
    if (memcmp(&data[4], "OK", 2) == 0) {  // resposta antiga
      s.state = SS_OK;
      s.perms = 0;
    } else if (data[4] == RESP_SERVER_LOGIN_OK) {
      s.state = SS_OK;
      s.perms = len > 6 ? data[6] : 0;
      uint16_t keepAlive = len > 5 ? uint16_t(data[5]) * 16 : 0;
      if (keepAlive) startConnection(contact, keepAlive);
    } else {
      s.state = SS_FAILED;
    }
    s.sinceMs = _ms->getMillis();
    if (curRx_) snprintf(curRx_->summary, sizeof(curRx_->summary), "login %s: %s", contact.name, s.state == SS_OK ? "ok" : TR("recusado", "refused"));
    contactsVersion_++;
    return;
  }
  if (len > 4 && pendingStatus_ && pendingStatus_ == key) {
    pendingStatus_ = 0;
    Session& s = sessionFor(key);
    s.statusPending = false;
    s.hasStatus = true;
    s.statusMs = _ms->getMillis();
    memset(&s.st, 0, sizeof(s.st));
    size_t n = len - 4;
    memcpy(&s.st, &data[4], n < sizeof(s.st) ? n : sizeof(s.st));
    if (curRx_) snprintf(curRx_->summary, sizeof(curRx_->summary), TR("estado de %s", "status of %s"), contact.name);
    contactsVersion_++;
  }
}

bool Node::onContactPathRecv(ContactInfo& from, uint8_t* in_path, uint8_t in_path_len, uint8_t* out_path,
                             uint8_t out_path_len, uint8_t extra_type, uint8_t* extra, uint8_t extra_len) {
  if (listener_ &&
      listener_->onPathResponse(from, in_path, in_path_len, out_path, out_path_len, extra_type, extra, extra_len))
    return false;
  return BaseChatMesh::onContactPathRecv(from, in_path, in_path_len, out_path, out_path_len, extra_type, extra,
                                         extra_len);
}

void Node::onTraceRecv(mesh::Packet* packet, uint32_t tag, uint32_t auth_code, uint8_t flags, const uint8_t* path_snrs,
                       const uint8_t* path_hashes, uint8_t path_len) {
  if (curRx_) snprintf(curRx_->summary, sizeof(curRx_->summary), "trace %08x", unsigned(tag));
  if (listener_) listener_->onTrace(packet, tag, auth_code, flags, path_snrs, path_hashes, path_len);
}

// ── trace ───────────────────────────────────────────────────────────────────
uint32_t Node::sendTrace(const uint8_t* path, uint8_t n, uint32_t tag) {
  if (!n || n > MAX_PATH_SIZE) return 0;
  mesh::Packet* pkt = createTrace(tag, 0, 0);  // flags 0: hashes de 1 byte
  if (!pkt) return 0;
  sendDirect(pkt, path, n);
  const uint32_t air = _radio->getEstAirtimeFor(pkt->payload_len + 2);
  return calcDirectTimeoutMillisFor(air, n) + 2000;
}

// ── anúncio ─────────────────────────────────────────────────────────────────
bool Node::advertise(bool flood) {
  mesh::Packet* pkt = hasLoc_ && config().shareLocation ? createSelfAdvert(name_, lat_, lon_) : createSelfAdvert(name_);
  if (!pkt) return false;
  if (flood) floodScoped(pkt, 0);
  else sendZeroHop(pkt);
  lastAdvertMs_ = _ms->getMillis();
  return true;
}

// ── ciclo ───────────────────────────────────────────────────────────────────
void Node::loop() {
  BaseChatMesh::loop();
  checkConnections();
  const uint32_t now = _ms->getMillis();
  // novas tentativas das mensagens diretas sem ACK
  for (size_t i = nMsgs_, n = 0; i-- > 0 && n < 40; n++) {
    Message& m = msgs_[(headMsg_ + MAX_MSGS - nMsgs_ + i) % MAX_MSGS];
    if (!m.mine || m.cli || m.conv.kind == CONV_CHANNEL || !m.timeoutAt) continue;
    if (m.status != ST_SENT && m.status != ST_REPEATED) continue;
    if (int32_t(now - m.timeoutAt) < 0) continue;
    if (m.attempt + 1 < DM_ATTEMPTS && !m.app) resend(m);
    else {
      m.status = ST_FAILED;
      m.timeoutAt = 0;
      metrics_.dmFailed++;
      msgsVersion_++;
    }
  }
  for (Session& s : sessions_) {
    if (s.state == SS_LOGGING_IN && int32_t(now - s.timeoutAt) >= 0) {
      s.state = SS_TIMEOUT;
      if (pendingLogin_ == s.key) pendingLogin_ = 0;
      contactsVersion_++;
    }
    if (s.statusPending && int32_t(now - s.statusTimeoutAt) >= 0) {
      s.statusPending = false;
      if (pendingStatus_ == s.key) pendingStatus_ = 0;
      contactsVersion_++;
    }
  }
}

// ── sniffer e métricas ──────────────────────────────────────────────────────
const char* Node::typeName(uint8_t t) {
  static const char* n[] = {"REQ",  "RESPONSE", "TXT_MSG",   "ACK",     "ADVERT", "GRP_TXT", "GRP_DATA", "ANON_REQ",
                            "PATH", "TRACE",    "MULTIPART", "CONTROL", "0x0C",   "0x0D",    "0x0E",     "RAW"};
  return n[t & 15];
}

PacketLog& Node::pushLog() {
  PacketLog& e = log_[headLog_];
  headLog_ = (headLog_ + 1) % LOG_SIZE;
  if (nLog_ < LOG_SIZE) nLog_++;
  e = PacketLog();
  e.ms = _ms->getMillis();
  e.epoch = getRTCClock()->getCurrentTime();
  logVersion_++;
  return e;
}

const PacketLog& Node::logAt(size_t i) const { return log_[(headLog_ + LOG_SIZE - 1 - i) % LOG_SIZE]; }

void Node::countHour(bool tx) {
  const uint32_t h = _ms->getMillis() / 3600000UL;
  HourBucket& b = metrics_.hours[h % HOURS];
  if (b.hour != h || (!b.rx && !b.tx)) { b = HourBucket(); b.hour = h; }
  if (tx) b.tx++;
  else b.rx++;
}

const HourBucket* Node::hour(uint32_t nowMs, int ago) const {
  const uint32_t h = nowMs / 3600000UL;
  if (int(h) < ago) return nullptr;
  const HourBucket& b = metrics_.hours[(h - ago) % HOURS];
  return b.hour == h - uint32_t(ago) ? &b : nullptr;
}

static void fillAddresses(PacketLog& e, const mesh::Packet* pkt) {
  const uint8_t t = pkt->getPayloadType();
  if (pkt->payload_len < 2) return;
  switch (t) {
    case PAYLOAD_TYPE_REQ:
    case PAYLOAD_TYPE_RESPONSE:
    case PAYLOAD_TYPE_TXT_MSG:
    case PAYLOAD_TYPE_PATH:
      e.dst = pkt->payload[0];
      e.src = pkt->payload[1];
      break;
    case PAYLOAD_TYPE_ANON_REQ:
      e.dst = pkt->payload[0];
      e.src = pkt->payload[1];  // 1.º byte da chave pública efémera… do remetente
      break;
    case PAYLOAD_TYPE_ADVERT:
      e.src = pkt->payload[0];
      break;
    case PAYLOAD_TYPE_GRP_TXT:
    case PAYLOAD_TYPE_GRP_DATA:
      e.dst = pkt->payload[0];  // hash do canal
      break;
    default:
      break;
  }
}

void Node::logRxRaw(float snr, float rssi, const uint8_t raw[], int len) {
  lastSnr_ = snr;
  lastRssi_ = int16_t(rssi);
  if (listener_) listener_->onRawRx(snr, rssi, raw, len);
}

// Um byte por salto (o primeiro do hash, que é o prefixo da chave), seja qual
// for o tamanho do hash no pacote.
static void setLogPath(PacketLog& e, const mesh::Packet* pkt) {
  const uint8_t sz = pkt->getPathHashSize(), cnt = pkt->getPathHashCount();
  e.pathN = cnt > sizeof(e.path) ? uint8_t(sizeof(e.path)) : cnt;
  for (uint8_t k = 0; k < e.pathN; k++) e.path[k] = pkt->path[k * sz];
}

void Node::logRx(mesh::Packet* pkt, int len, float score) {
  PacketLog& e = pushLog();
  e.tx = false;
  e.type = pkt->getPayloadType();
  e.route = pkt->getRouteType();
  e.hops = pkt->isRouteFlood() ? pkt->getPathHashCount() : 0;
  e.len = uint8_t(len);
  e.snr = lastSnr_;
  e.rssi = lastRssi_;
  setLogPath(e, pkt);
  fillAddresses(e, pkt);
  snprintf(e.summary, sizeof(e.summary), "%s", pkt->isRouteDirect() ? TR("rota direta", "direct route") : "");
  if (e.type == PAYLOAD_TYPE_GRP_TXT) noteGroupPacket(pkt);
  // Diretas e pedidos: dizer para quem são. Se forem para nós e se decifrarem,
  // onMessageRecv & cª trocam isto pelo conteúdo; se ficar "para nós", veio de
  // alguém cuja chave pública não temos (falta o advert dele).
  if ((e.type == PAYLOAD_TYPE_TXT_MSG || e.type == PAYLOAD_TYPE_REQ || e.type == PAYLOAD_TYPE_RESPONSE ||
       e.type == PAYLOAD_TYPE_PATH) && pkt->payload_len >= 2) {
    char a[12], b[12];
    const char* from = nameForHash(e.src);
    const char* to = nameForHash(e.dst);
    snprintf(a, sizeof(a), "%02X", e.src);
    snprintf(b, sizeof(b), "%02X", e.dst);
    if (e.dst == self_id.pub_key[0])
      snprintf(e.summary, sizeof(e.summary), TR("para n\xC3\xB3s, de %s (sem a chave dele)", "for us, from %s (no key for it)"),
               from ? from : a);
    else
      snprintf(e.summary, sizeof(e.summary), TR("entre outros: %s \xE2\x86\x92 %s", "between others: %s \xE2\x86\x92 %s"),
               from ? from : a, to ? to : b);
  }
  if (e.type == PAYLOAD_TYPE_ADVERT && pkt->payload_len > PUB_KEY_SIZE + 4 + SIGNATURE_SIZE) {
    const int off = PUB_KEY_SIZE + 4 + SIGNATURE_SIZE;
    AdvertDataParser p(&pkt->payload[off], uint8_t(pkt->payload_len - off));
    if (p.isValid() && p.hasName()) snprintf(e.summary, sizeof(e.summary), "%s", p.getName());
  }
  curRx_ = &e;
  // métricas
  Metrics& m = metrics_;
  m.rxTotal++;
  m.rxByType[e.type & 15]++;
  if (pkt->isRouteFlood()) {
    m.rxFlood++;
    m.hopsHist[e.hops < 7 ? e.hops : 7]++;
    if (e.hops) m.relayCount[pkt->path[(e.hops - 1) * pkt->getPathHashSize()]]++;
  } else {
    m.rxDirect++;
  }
  int sb = int((lastSnr_ + 20) / 2);
  m.snrHist[sb < 0 ? 0 : sb > 15 ? 15 : sb]++;
  int rb = (lastRssi_ + 130) / 10;
  m.rssiHist[rb < 0 ? 0 : rb > 9 ? 9 : rb]++;
  m.snrSum += lastSnr_;
  m.snrN++;
  countHour(false);
  // eco de um pacote nosso (um repetidor retransmitiu-o)
  uint8_t h[MAX_HASH_SIZE];
  pkt->calculatePacketHash(h);
  for (size_t i = nMsgs_, n = 0; i-- > 0 && n < 40; n++) {
    Message& msg = msgs_[(headMsg_ + MAX_MSGS - nMsgs_ + i) % MAX_MSGS];
    if (!msg.mine || memcmp(msg.pktHash, h, 4) != 0) continue;
    e.dup = true;
    msg.repeats++;
    if (msg.status == ST_SENT) {
      msg.status = ST_REPEATED;
      if (msg.conv.kind == CONV_CHANNEL) m.chHeard++;
    }
    msgsVersion_++;
    const char* rel = e.pathN ? nameForHash(e.path[e.pathN - 1]) : nullptr;
    snprintf(e.summary, sizeof(e.summary), TR("eco nosso%s%s", "our echo%s%s"), rel ? " via " : "", rel ? rel : "");
    break;
  }
}

void Node::logTx(mesh::Packet* pkt, int len) {
  PacketLog& e = pushLog();
  e.tx = true;
  e.type = pkt->getPayloadType();
  e.route = pkt->getRouteType();
  e.len = uint8_t(len);
  setLogPath(e, pkt);
  fillAddresses(e, pkt);
  const char* who = nullptr;
  if (e.type == PAYLOAD_TYPE_TXT_MSG || e.type == PAYLOAD_TYPE_REQ || e.type == PAYLOAD_TYPE_ANON_REQ ||
      e.type == PAYLOAD_TYPE_PATH || e.type == PAYLOAD_TYPE_RESPONSE)
    who = nameForHash(e.dst);
  if (e.type == PAYLOAD_TYPE_ADVERT) snprintf(e.summary, sizeof(e.summary), "%s", name_);
  else if (who) snprintf(e.summary, sizeof(e.summary), TR("para %s", "to %s"), who);
  else if (e.type == PAYLOAD_TYPE_GRP_TXT) {
    for (int i = 0; i < CHANNELS; i++) {
      ChannelDetails cd;
      if (getChannel(i, cd) && cd.name[0] && cd.channel.hash[0] == e.dst) {
        snprintf(e.summary, sizeof(e.summary), "#%s", cd.name);
        break;
      }
    }
  }
  metrics_.txTotal++;
  metrics_.txByType[e.type & 15]++;
  countHour(true);
}

// ── canais ouvidos ──────────────────────────────────────────────────────────
// Nomes #hashtag que se testam sozinhos (mais os do cartão). Só servem para
// dar nome a canais que já se ouviram: um nome que não decifra nada não aparece.
static const char* const COMMON_CHANNELS[] = {
    "#portugal", "#pt", "#lisboa", "#lisbon", "#porto", "#braga", "#coimbra", "#aveiro", "#leiria", "#setubal",
    "#faro", "#algarve", "#evora", "#alentejo", "#viseu", "#guarda", "#viana", "#vilareal", "#braganca",
    "#castelobranco", "#portalegre", "#santarem", "#beja", "#madeira", "#funchal", "#acores", "#azores",
    "#sintra", "#cascais", "#almada", "#oeiras", "#amadora", "#seixal", "#barreiro", "#gaia", "#matosinhos",
    "#minho", "#douro", "#norte", "#centro", "#sul", "#teste", "#testes", "#test", "#testing", "#emergencia",
    "#emergency", "#sos", "#socorro", "#help", "#meteo", "#tempo", "#weather", "#wx", "#noticias", "#news",
    "#geral", "#general", "#chat", "#conversa", "#local", "#mesh", "#meshcore", "#meshpt", "#ptmesh", "#lora",
    "#bot", "#ping", "#radioamador", "#hamradio", "#ham", "#offgrid", "#iberia", "#espana", "#spain", "#galicia",
    "#madrid", "#europa", "#europe", "#uk", "#london",
};

bool Node::keyForName(const char* name, uint8_t secret[16]) {
  if (!name || !name[0]) return false;
  if (!strcmp(name, "Public")) return mc::base64Decode("izOH6cXN6mrJ5e26oRXNcg==", secret, 16) == 16;
  if (name[0] != '#' || !name[1]) return false;
  hashtagKey(name, secret);
  return true;
}

bool Node::decodeSample(const HeardChannel& h, const uint8_t secret[16], char* text, size_t cap) {
  if (h.sampleLen <= CIPHER_MAC_SIZE) return false;
  uint8_t key[PUB_KEY_SIZE] = {0};
  memcpy(key, secret, 16);
  uint8_t data[MAX_PACKET_PAYLOAD + 1];
  const int len = mesh::Utils::MACThenDecrypt(key, data, h.sample, h.sampleLen);
  if (len < 5 || (data[4] >> 2) != 0) return false;
  data[len] = 0;
  if (text && cap) snprintf(text, cap, "%s", (const char*)&data[5]);
  return true;
}

static uint8_t hashOfKey(const uint8_t secret[16]) {
  uint8_t h = 0;
  mesh::Utils::sha256(&h, 1, secret, 16);
  return h;
}

static bool sameName(const char* a, const char* b) {
  for (; *a && *b; a++, b++)
    if ((*a | 0x20) != (*b | 0x20)) return false;
  return *a == *b;
}

// Dá nome a um canal ouvido: primeiro os configurados, depois os comuns.
bool Node::identifyChannel(HeardChannel& h) {
  for (int i = 0; i < CHANNELS && i < MAX_GROUP_CHANNELS; i++) {
    ChannelDetails cd;
    if (!getChannel(i, cd) || !cd.name[0] || cd.channel.hash[0] != h.hash) continue;
    if (decodeSample(h, cd.channel.secret, h.text, sizeof(h.text))) {
      h.slot = int8_t(i);
      h.known = true;
      snprintf(h.name, sizeof(h.name), "%s", cd.name);
      return true;
    }
  }
  if (h.known) return true;
  uint8_t key[16];
  auto test = [&](const char* name) {
    if (!keyForName(name, key) || hashOfKey(key) != h.hash) return false;
    if (!decodeSample(h, key, h.text, sizeof(h.text))) return false;
    h.known = true;
    snprintf(h.name, sizeof(h.name), "%s", name);
    return true;
  };
  if (test("Public")) return true;
  for (const char* n : COMMON_CHANNELS)
    if (test(n)) return true;
  if (extraNames_) {
    char line[32];
    for (const char* p = extraNames_; *p;) {
      size_t n = 0;
      while (*p && *p != '\n' && *p != '\r') {
        if (n + 1 < sizeof(line) && *p != ' ' && *p != '\t') line[n++] = *p;
        p++;
      }
      while (*p == '\n' || *p == '\r') p++;
      line[n] = 0;
      if (line[0] && line[0] != '#') {  // "nome" sem # também vale
        char tag[33];
        snprintf(tag, sizeof(tag), "#%s", line);
        if (test(tag)) return true;
      } else if (line[0] == '#' && line[1] && line[1] != ' ' && test(line)) {
        return true;
      }
    }
  }
  return false;
}

void Node::noteGroupPacket(const mesh::Packet* pkt) {
  if (pkt->payload_len < 1 + CIPHER_MAC_SIZE + 1) return;
  const uint8_t hash = pkt->payload[0];
  HeardChannel* h = nullptr;
  for (int i = 0; i < nHeardCh_ && !h; i++)
    if (heardCh_[i].hash == hash) h = &heardCh_[i];
  if (!h) {
    if (nHeardCh_ < MAX_HEARD_CHANNELS) {
      h = &heardCh_[nHeardCh_++];
    } else {  // cheio: sai o ouvido há mais tempo
      h = &heardCh_[0];
      for (int i = 1; i < nHeardCh_; i++)
        if (heardCh_[i].lastMs < h->lastMs) h = &heardCh_[i];
    }
    *h = HeardChannel();
    h->hash = hash;
  }
  h->packets++;
  h->lastMs = _ms->getMillis();
  h->snr = lastSnr_;
  // guarda este pacote como amostra (um canal já identificado só troca a
  // amostra por outra do mesmo canal: dois canais podem partilhar o hash)
  HeardChannel tmp = *h;
  tmp.sampleLen = uint8_t(pkt->payload_len - 1);
  memcpy(tmp.sample, &pkt->payload[1], tmp.sampleLen);
  if (h->known) {
    uint8_t key[16];
    ChannelDetails cd;
    bool ok = false;
    if (h->slot >= 0 && getChannel(h->slot, cd)) ok = decodeSample(tmp, cd.channel.secret, tmp.text, sizeof(tmp.text));
    else if (keyForName(h->name, key)) ok = decodeSample(tmp, key, tmp.text, sizeof(tmp.text));
    if (ok) *h = tmp;
  } else {
    *h = tmp;
    identifyChannel(*h);
  }
  heardChVersion_++;
}

int Node::tryChannelName(const char* name) {
  uint8_t key[16];
  if (!keyForName(name, key)) return 0;
  const uint8_t hash = hashOfKey(key);
  int found = 0;
  for (int i = 0; i < nHeardCh_; i++) {
    HeardChannel& h = heardCh_[i];
    if (h.hash != hash) continue;
    if (h.known && sameName(h.name, name)) { found++; continue; }
    if (h.known) continue;
    if (decodeSample(h, key, h.text, sizeof(h.text))) {
      h.known = true;
      snprintf(h.name, sizeof(h.name), "%s", name);
      found++;
    }
  }
  if (found) heardChVersion_++;
  return found;
}

void Node::setCandidateNames(const char* text, size_t len) {
  delete[] extraNames_;
  extraNames_ = nullptr;
  if (!text || !len) return;
  extraNames_ = new char[len + 1];
  memcpy(extraNames_, text, len);
  extraNames_[len] = 0;
}

}  // namespace mc
