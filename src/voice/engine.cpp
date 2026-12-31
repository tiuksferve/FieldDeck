#include "voice/engine.h"

#include <stdio.h>
#include <string.h>

namespace voice {

// ── mensagens ───────────────────────────────────────────────────────────────
uint32_t Message::durationMs() const {
  const Codec* c = codecById(mode);
  return c ? uint32_t(frames) * c->ms : 0;
}

void Store::begin(uint8_t* pool) {
  pool_ = pool;
  n_ = 0;
  for (int i = 0; i < MAX_MSGS; i++) {
    msg_[i] = Message();
    msg_[i].data = pool + size_t(i) * (SLOT_BYTES + SLOT_MAP);
    msg_[i].have = msg_[i].data + SLOT_BYTES;
  }
  ver_++;
}

Message* Store::create(uint8_t mode, uint32_t keepId) {
  const Codec* c = codecById(mode);
  if (!c || !pool_) return nullptr;
  int slot = -1;
  if (n_ < MAX_MSGS) {
    // um lugar livre: o primeiro que não está na ordem
    for (int i = 0; i < MAX_MSGS && slot < 0; i++) {
      bool used = false;
      for (int k = 0; k < n_; k++) used |= order_[k] == i;
      if (!used) slot = i;
    }
    for (int k = n_; k > 0; k--) order_[k] = order_[k - 1];
    n_++;
  } else {
    // cheia: sai a mais antiga que não seja favorita nem a que está a tocar
    int k = n_ - 1;
    while (k > 0 && (msg_[order_[k]].fav || msg_[order_[k]].sos || msg_[order_[k]].id == keepId)) k--;
    slot = order_[k];
    for (; k > 0; k--) order_[k] = order_[k - 1];
  }
  order_[0] = slot;
  Message& m = msg_[slot];
  uint8_t* data = m.data;
  uint8_t* have = m.have;
  m = Message();
  m.data = data;
  m.have = have;
  m.id = nextId_++;
  m.mode = mode;
  uint32_t capF = uint32_t(SLOT_BYTES / c->bytes());
  const uint32_t secF = uint32_t(MAX_SECONDS) * 1000 / c->ms;
  if (capF > secF) capF = secF;
  m.cap = uint16_t(capF);
  memset(m.have, 0, SLOT_MAP);
  ver_++;
  return &m;
}

Message* Store::at(int i) { return i >= 0 && i < n_ ? &msg_[order_[i]] : nullptr; }
const Message* Store::at(int i) const { return i >= 0 && i < n_ ? &msg_[order_[i]] : nullptr; }

Message* Store::byId(uint32_t id) {
  for (int k = 0; k < n_; k++)
    if (msg_[order_[k]].id == id) return &msg_[order_[k]];
  return nullptr;
}

Message* Store::find(uint32_t sender, uint32_t stream) {
  for (int k = 0; k < n_; k++) {
    Message& m = msg_[order_[k]];
    if (!m.mine && m.sender == sender && m.stream == stream) return &m;
  }
  return nullptr;
}

Message* Store::findMine(uint32_t stream) {
  for (int k = 0; k < n_; k++) {
    Message& m = msg_[order_[k]];
    if (m.mine && m.stream == stream) return &m;
  }
  return nullptr;
}

int Store::favCount() const {
  int n = 0;
  for (int i = 0; i < n_; i++) n += msg_[order_[i]].fav;
  return n;
}

void Store::remove(uint32_t id) {
  for (int k = 0; k < n_; k++)
    if (msg_[order_[k]].id == id) {
      for (int j = k; j < n_ - 1; j++) order_[j] = order_[j + 1];
      n_--;
      ver_++;
      return;
    }
}

// ── motor ───────────────────────────────────────────────────────────────────
void Engine::begin(const Hooks& h, Store* store, uint32_t selfId, uint32_t streamBase) {
  h_ = h;
  store_ = store;
  self_ = selfId;
  // O nonce da cifra leva o número da fala: não se pode repetir, nem depois de reiniciar. O tempo desde
  // o arranque não chega (é quase sempre o mesmo), por isso a app dá a base.
  nextStream_ = streamBase ? streamBase : selfId * 2654435761u ^ (h_.nowMs ? h_.nowMs() : 0);
  rnd_ = selfId | 1;
  codec_ = codecById(s_.mode);
}

void Engine::configure(const Settings& s) {
  s_ = s;
  if (s_.ham) s_.enc = false;  // radioamador: sem cifra
  codec_ = codecById(s_.mode);
  if (!codec_) {
    s_.mode = MODE_1200;
    codec_ = codecById(MODE_1200);
  }
}

static size_t callLenOf(const Settings& s) { return s.enc ? 0 : strlen(s.call); }

bool Engine::liveTx() const { return s_.live && realtimeLink(); }

int Engine::framesPerPacket(bool withName) const {
  const bool live = tx_ ? txLive_ : liveTx() && !sosArmed();
  return voice::framesPerPacket(*codec_, s_.enc, withName, callLenOf(s_), !live, withPos(txMessage()));
}

float Engine::airPerSecond() const { return airPerSecondMs(s_.radio, *codec_, s_.enc, callLenOf(s_), !liveTx()); }

uint32_t Engine::airForFrames(int frames, int* packets) const {
  const bool live = tx_ ? txLive_ : liveTx() && !sosArmed();
  return messageAirMs(s_.radio, *codec_, s_.enc, callLenOf(s_), !live, frames, packets, withPos(txMessage()));
}

bool Engine::realtimeLink() const { return realtime(s_.radio, *codec_, s_.enc, callLenOf(s_)); }

uint32_t Engine::airLimitMs() const { return s_.dutyPct >= 100 ? UINT32_MAX : uint32_t(s_.dutyPct * 36000.0f); }
uint32_t Engine::airLastHourMs() const { return air().lastHourMs(now()); }

float Engine::talkSecondsLeft() const {
  const uint32_t lim = airLimitMs();
  if (lim == UINT32_MAX) return MAX_SECONDS;
  const uint32_t used = airLastHourMs();
  if (used >= lim) return 0;
  return (lim - used) / airPerSecond();
}

uint32_t Engine::waitForVoiceMs(float secs) const {
  const uint32_t lim = airLimitMs();
  if (lim == UINT32_MAX) return 0;
  return air().waitForMs(now(), lim, airForFrames(int(secs * 1000 / codec_->ms)));
}

void Engine::airMinutes(uint32_t out[60]) const { air().snapshot(now(), out); }

const Message* Engine::txMessage() const { return tx_ ? store_->byId(tx_) : nullptr; }

const Message* Engine::rxActive() const {
  for (int i = 0; i < store_->count(); i++) {
    const Message* m = store_->at(i);
    if (!m->mine && !m->done && !m->closed) return m;
  }
  return nullptr;
}

TalkBlock Engine::canTalk(uint32_t* waitMs) const {
  if (waitMs) *waitMs = 0;
  if (talking_ || tx_) return TB_TALKING;
  if (s_.ham && !s_.call[0]) return TB_NO_CALL;
  if (s_.enc && !s_.key.set) return TB_NO_KEY;
  // outra fala a chegar (gravada: até acabar; tem pausas entre os pacotes)
  if (const Message* r = rxActive(); r && (now() - r->lastMs < 2500 || r->rec)) return TB_BUSY_RX;
  const uint32_t lim = airLimitMs();
  if (lim != UINT32_MAX) {
    // pelo menos 2 s de voz
    const uint32_t need = airForFrames(2000 / codec_->ms);
    const uint32_t w = air().waitForMs(now(), lim, need);
    if (w) {
      if (waitMs) *waitMs = w;
      return TB_DUTY;
    }
  }
  return TB_OK;
}

bool Engine::talkStart() {
  if (canTalk() != TB_OK) return false;
  Message* m = store_->create(s_.mode, playId_);
  if (!m) return false;
  stopPlay();
  m->mine = true;
  m->sf = s_.radio.sf;
  rec_.active = false;  // os reenvios da fala anterior acabam aqui
  m->enc = s_.enc;
  m->sender = self_;
  m->stream = ++nextStream_;
  snprintf(m->name, sizeof(m->name), "%s", s_.name);
  snprintf(m->call, sizeof(m->call), "%s", s_.call);
  m->epoch = h_.epoch ? h_.epoch() : 0;
  m->startMs = m->lastMs = now();
  m->rec = !liveTx();
  txLive_ = liveTx();
  if (sos_.state == SOS_ARMED) {  // a fala de emergência: gravada, com a posição em todos os pacotes
    m->sos = true;
    m->rec = true;
    txLive_ = false;
    sos_.msg = m->id;
  }
  tx_ = m->id;
  sent_ = 0;
  txPkt_ = 0;
  txPlan_ = 0;
  nextAt_ = 0;
  talking_ = true;
  autoStop_ = false;
  // até onde chega o tempo no ar que falta (contado pacote a pacote, com 5 % de margem)
  uint32_t maxF = m->cap;
  const uint32_t lim = airLimitMs();
  if (lim != UINT32_MAX) {
    const uint32_t used = airLastHourMs();
    const uint32_t room = used < lim ? uint32_t((lim - used) * 0.95f) : 0;
    uint32_t lo = 0, hi = maxF;  // maior n.º de tramas que cabe em `room`
    while (lo < hi) {
      const uint32_t mid = (lo + hi + 1) / 2;
      if (airForFrames(int(mid)) <= room) lo = mid;
      else hi = mid - 1;
    }
    maxF = lo;
  }
  if (m->sos && maxF > uint32_t(SOS_MAX_S) * 1000 / codec_->ms) maxF = uint32_t(SOS_MAX_S) * 1000 / codec_->ms;
  maxFrames_ = uint16_t(maxF);
  return true;
}

void Engine::talkFrame(const uint8_t* frame) {
  if (!talking_) return;
  Message* m = store_->byId(tx_);
  if (!m) {
    talking_ = false;
    tx_ = 0;
    return;
  }
  if (m->frames >= maxFrames_) {
    autoStop_ = true;
    talkStop();
    return;
  }
  const int i = m->frames;
  memcpy(m->data + size_t(i) * codec_->bytes(), frame, codec_->bytes());
  m->have[i >> 3] |= uint8_t(1 << (i & 7));
  m->frames++;
  m->got++;
  m->lastMs = now();
}

void Engine::talkStop() {
  if (!talking_) return;
  talking_ = false;
  Message* m = store_->byId(tx_);
  // um toque sem voz (< 0,2 s): não manda nada
  if (m && m->frames * codec_->ms < 200 && sent_ == 0) {
    store_->remove(tx_);
    tx_ = 0;
  } else if (m && !txLive_) {
    airForFrames(m->frames, &txPlan_);  // quantos pacotes vão sair
    m->lastMs = now();
  }
  store_->touch();
}

uint32_t Engine::stallMs(const Message& m) const {
  // sem pacotes há 2 pacotes cheios e meio (mais 1,5 s): a fala acabou (o último perdeu-se).
  // Gravada: entre pacotes há a pausa e a espera pelo canal livre (até REC_WAIT_MS).
  const uint32_t pkt = airtimeMs(s_.radio, MAX_PACKET);
  if (m.rec) return pkt * 4 + REC_WAIT_MS + 2000;
  return pkt * 5 / 2 + (realtimeLink() ? 2000 : 1500);
}

bool Engine::channelBusy() const {
  if (h_.channelBusy && h_.channelBusy()) return true;
  // gravada: também cede a vez a outra fala que esteja a chegar (meio-duplex)
  if (!txLive_)
    if (const Message* r = rxActive(); r && now() - r->lastMs < 1500) return true;
  return false;
}

uint32_t Engine::rnd() {
  rnd_ = rnd_ * 1103515245u + 12345u;
  return rnd_ >> 16;
}

uint32_t Engine::emit(const uint8_t* buf, size_t len) {
  const uint32_t at = airtimeMs(s_.radio, len);
  if (h_.send) h_.send(buf, len);
  if (!h_.air) air_.add(now(), at);  // de fora: o rádio já contou
  return at;
}

// Pacote k de uma fala gravada intercalada: as tramas k, k+P, k+2P… Sempre igual,
// byte a byte (o nome e a posição ficam guardados em rec_): um reenvio repete o
// nonce, por isso tem de repetir também o conteúdo.
size_t Engine::buildRec(const Message& m, int k, uint8_t* out) {
  const Codec* c = codecById(rec_.mode);
  const int P = rec_.stride;
  if (!c || k < 0 || k >= P) return 0;
  const int n = interleaveFrames(m.frames, P, k);
  static uint8_t tmp[255 * 8];
  for (int j = 0; j < n; j++) memcpy(tmp + size_t(j) * c->bytes(), m.data + size_t(k + j * P) * c->bytes(), c->bytes());
  Packet p;
  p.enc = rec_.enc;
  p.mode = rec_.mode;
  p.sender = self_;
  p.stream = rec_.stream;
  p.first = uint16_t(k);
  p.stride = uint8_t(P);
  p.nFrames = uint8_t(n);
  p.last = k == P - 1;
  p.rec = true;
  p.hasName = rec_.name[0] != 0;
  snprintf(p.name, sizeof(p.name), "%s", rec_.name);
  p.hasPos = rec_.hasPos;
  p.pos = rec_.pos;
  snprintf(p.call, sizeof(p.call), "%s", rec_.call);
  return buildPacket(p, tmp, &s_.key, out, MAX_PACKET);
}

void Engine::sendRec(Message& m) {
  if (nextAt_ && int32_t(now() - nextAt_) < 0) return;  // a pausa entre pacotes
  if (txPkt_ == 0) {
    if (!m.frames) {  // nada para mandar
      tx_ = 0;
      store_->remove(m.id);
      return;
    }
    rec_ = RecTx();
    rec_.msg = m.id;
    rec_.stream = m.stream;
    const Codec* c = codecById(m.mode);  // uma repetição pode ser de outro modo (mudou-se o codec)
    rec_.mode = m.mode;
    rec_.enc = s_.enc;
    rec_.stride = uint8_t(interleavePackets(c ? *c : *codec_, s_.enc, callLenOf(s_), m.frames, withPos(&m)));
    snprintf(rec_.name, sizeof(rec_.name), "%s", s_.name);
    if (!s_.enc) snprintf(rec_.call, sizeof(rec_.call), "%s", s_.call);
    rec_.hasPos = withPos(&m) && h_.position && h_.position(rec_.pos);
    if (rec_.hasPos) {  // a nossa posição também fica na mensagem
      m.hasPos = true;
      m.pos = rec_.pos;
      m.posMs = now() - uint32_t(rec_.pos.ageS) * 1000;
    }
    m.stride = rec_.stride;
    txPlan_ = rec_.stride;
  }
  if (channelBusy()) {  // escuta antes de falar, sem pressa
    if (!busySince_) busySince_ = now() ? now() : 1;
    if (now() - busySince_ < REC_WAIT_MS) return;
  }
  busySince_ = 0;
  const int k = txPkt_;
  uint8_t buf[MAX_PACKET];
  const size_t len = buildRec(m, k, buf);
  if (!len) {  // não devia acontecer: desiste desta fala
    tx_ = 0;
    return;
  }
  const uint32_t at = emit(buf, len);
  m.airMs += at;
  m.packets++;
  st_.txPackets++;
  txPkt_++;
  sent_ = uint16_t(sent_ + interleaveFrames(m.frames, rec_.stride, k));
  // pausa: pelo menos o tempo do pacote (o canal fica ≤ 50 % ocupado), mais um
  // bocado ao acaso para não sincronizar com outro emissor
  uint32_t gap = at < REC_GAP_MIN_MS ? REC_GAP_MIN_MS : at;
  if (gap > REC_GAP_MAX_MS) gap = REC_GAP_MAX_MS;
  nextAt_ = now() + gap + rnd() % 200;
  if (!nextAt_) nextAt_ = 1;
  if (k == rec_.stride - 1) {
    tx_ = 0;
    rec_.active = s_.confirm;  // a partir daqui, os pedidos dos outros
    rec_.until = now() + RESEND_HOLD_MS;
    finish(m);
  }
}

void Engine::serviceResend() {
  if (!rec_.active) return;
  if (int32_t(now() - rec_.until) >= 0) {
    rec_.active = false;
    return;
  }
  if (!rec_.notBefore || int32_t(now() - rec_.notBefore) < 0 || talking_ || tx_) return;
  if (nextAt_ && int32_t(now() - nextAt_) < 0) return;
  int k = -1;
  for (int i = 0; i < rec_.stride && k < 0; i++)
    if ((rec_.req[i >> 3] >> (i & 7)) & 1 && !((rec_.done[i >> 3] >> (i & 7)) & 1)) k = i;
  if (k < 0) return;
  Message* m = store_->byId(rec_.msg);
  if (!m) {
    rec_.active = false;
    return;
  }
  if (h_.channelBusy && h_.channelBusy()) return;  // espera; desiste no fim de RESEND_HOLD_MS
  uint8_t buf[MAX_PACKET];
  const size_t len = buildRec(*m, k, buf);
  rec_.done[k >> 3] |= uint8_t(1 << (k & 7));
  if (!len) return;
  const uint32_t at = emit(buf, len);
  m->airMs += at;
  m->resent++;
  st_.txResent++;
  store_->touch();
  uint32_t gap = at < REC_GAP_MIN_MS ? REC_GAP_MIN_MS : at;
  if (gap > REC_GAP_MAX_MS) gap = REC_GAP_MAX_MS;
  nextAt_ = now() + gap + rnd() % 200;
  if (!nextAt_) nextAt_ = 1;
}

// Pacotes em falta de uma fala gravada intercalada: o pacote k leva a trama k.
int Engine::missing(const Message& m, uint8_t* out, int cap, const uint8_t* skip) const {
  int n = 0;
  if (m.stride <= 1 || !m.rec) return 0;
  for (int k = 0; k < m.stride && k < m.cap; k++) {
    if (m.has(k) || (skip && (skip[k >> 3] >> (k & 7)) & 1)) continue;
    if (out && n < cap) out[n] = uint8_t(k);
    n++;
  }
  return n;
}

void Engine::sendAck(PendingAck& a, Message& m) {
  Packet p;
  p.enc = s_.enc;
  p.mode = MODE_CTRL;
  p.sender = self_;
  p.stream = ++nextStream_;  // um fluxo novo: o nonce não se repete
  p.first = 0;
  p.stride = 0;
  p.ctrlType = CTRL_HEARD;
  p.ofSender = m.sender;
  p.ofStream = m.stream;
  const float s = m.snr < -127 ? -127 : m.snr > 127 ? 127 : m.snr;
  p.snr = int8_t(s < 0 ? s - 0.5f : s + 0.5f);
  const int nm = missing(m, p.miss, MAX_MISS, a.req);
  p.nMiss = uint8_t(nm > MAX_MISS ? MAX_MISS : nm);
  p.hasName = s_.name[0] != 0;
  snprintf(p.name, sizeof(p.name), "%s", s_.name);
  if (!p.enc) snprintf(p.call, sizeof(p.call), "%s", s_.call);
  uint8_t buf[MAX_PACKET];
  const size_t len = buildPacket(p, nullptr, &s_.key, buf, sizeof(buf));
  a.used = false;
  if (!len) return;
  emit(buf, len);
  st_.txAcks++;
}

void Engine::serviceAcks() {
  for (PendingAck& a : acks_) {
    if (!a.used || int32_t(now() - a.at) < 0) continue;
    Message* m = store_->byId(a.msg);
    if (!m) {
      a.used = false;
      continue;
    }
    // a falar, ou o canal ocupado: um bocado mais tarde (desiste ao fim de 10 s)
    if (talking_ || tx_ || (h_.channelBusy && h_.channelBusy())) {
      if (now() - a.since > 10000) a.used = false;
      else a.at = now() + 200 + rnd() % 300;
      continue;
    }
    sendAck(a, *m);
    return;  // uma por volta
  }
}

void Engine::onCtrl(const Packet& p) {
  if (p.ctrlType != CTRL_HEARD) return;
  st_.rxAcks++;
  if (p.ofSender == self_) {  // alguém ouviu uma fala nossa
    Message* m = store_->findMine(p.ofStream);
    if (m) {
      int i = 0;
      while (i < m->nHeard && m->heardBy[i].id != p.sender) i++;
      if (i == m->nHeard && m->nHeard < MAX_HEARD) m->nHeard++;
      if (i < m->nHeard) {
        Heard& h = m->heardBy[i];
        h.id = p.sender;
        snprintf(h.name, sizeof(h.name), "%s", p.hasName ? p.name : "");
        h.snr = p.snr;
        h.miss = p.nMiss;
      }
      store_->touch();
    }
    if (rec_.active && p.ofStream == rec_.stream && p.nMiss) {
      for (int i = 0; i < p.nMiss; i++) {
        const int k = p.miss[i];
        if (k < rec_.stride) rec_.req[k >> 3] |= uint8_t(1 << (k & 7));
      }
      if (!rec_.notBefore) rec_.notBefore = now() + RESEND_GATHER_MS;  // junta os pedidos de todos
    }
    return;
  }
  // a confirmação de outro para a mesma fala: os pacotes que ele pediu já não se pedem
  for (PendingAck& a : acks_) {
    if (!a.used) continue;
    const Message* m = store_->byId(a.msg);
    if (!m || m->sender != p.ofSender || m->stream != p.ofStream) continue;
    for (int i = 0; i < p.nMiss; i++) a.req[p.miss[i] >> 3] |= uint8_t(1 << (p.miss[i] & 7));
  }
}

void Engine::finishRx(Message& m) {
  if (m.done) return;
  finish(m);
  if (s_.autoPlay && !playId_ && !talking_ && !tx_ && (m.rec || !realtimeLink())) play(m.id);
}

// Uma fala ouvida acabou de chegar (o último pacote, ou parou): confirma e, se
// faltarem pacotes, espera pelos reenvios antes de a dar por acabada.
void Engine::closeRx(Message& m) {
  if (m.closed) return;
  m.closed = true;
  const int miss = missing(m, nullptr, 0);
  const bool ack = s_.confirm && m.proto >= 2;
  uint32_t ackAt = now();
  if (ack) {
    PendingAck* a = nullptr;
    for (PendingAck& x : acks_)
      if (!x.used) { a = &x; break; }
    if (a) {
      *a = PendingAck();
      a->used = true;
      a->msg = m.id;
      a->since = now();
      a->at = ackAt = now() + ACK_MIN_MS + rnd() % (ACK_MAX_MS - ACK_MIN_MS);
    }
  }
  if (!ack || !miss) {
    finishRx(m);
    return;
  }
  const uint32_t pkt = airtimeMs(s_.radio, MAX_PACKET);
  m.waitUntil = ackAt + RESEND_GATHER_MS + uint32_t(miss) * (pkt + REC_GAP_MAX_MS) + 3000;
  if (!m.waitUntil) m.waitUntil = 1;
}

void Engine::sendNext() {
  Message* m = store_->byId(tx_);
  if (!m) {
    tx_ = 0;
    return;
  }
  // gravada: nada sai enquanto se fala; depois, intercalada
  if (!txLive_) {
    if (!talking_) sendRec(*m);
    return;
  }
  const bool withName = txPkt_ % 4 == 0;  // o nome no 1.º e a cada 4 pacotes
  const int fpp = framesPerPacket(withName);
  const int avail = m->frames - sent_;
  // gravada: nada sai enquanto se fala
  if (talking_ && !txLive_) return;
  // a falar, guarda sempre uma trama: o último pacote (o do largar) nunca vai vazio
  if (talking_ && avail <= fpp) return;
  // gravada: a pausa entre pacotes (o canal fica livre para os outros)
  if (!txLive_ && nextAt_ && int32_t(now() - nextAt_) < 0) return;
  if (!talking_ && avail <= 0 && txPkt_ > 0) {
    // tudo enviado
    tx_ = 0;
    finish(*m);
    return;
  }
  if (!talking_ && avail <= 0) {  // nada para mandar
    tx_ = 0;
    store_->remove(m->id);
    return;
  }
  // escuta antes de falar: espera pelo canal livre (em direto até 0,8 s; gravada,
  // sem pressa, até REC_WAIT_MS: um pacote LongFast demora ~1,5 s)
  if (channelBusy()) {
    if (!busySince_) busySince_ = now() ? now() : 1;
    if (now() - busySince_ < (txLive_ ? 800u : REC_WAIT_MS)) return;
  }
  busySince_ = 0;
  const int n = avail < fpp ? avail : fpp;
  Packet p;
  p.enc = s_.enc;
  p.mode = s_.mode;
  p.sender = self_;
  p.stream = m->stream;
  p.first = sent_;
  p.nFrames = uint8_t(n);
  p.last = !talking_ && sent_ + n >= m->frames;
  p.rec = !txLive_;
  p.hasName = withName && s_.name[0];
  if (p.hasName) snprintf(p.name, sizeof(p.name), "%s", s_.name);
  p.hasPos = withName && s_.sharePos && h_.position && h_.position(p.pos);
  if (p.hasPos) {  // a nossa posição também fica na mensagem
    m->hasPos = true;
    m->pos = p.pos;
    m->posMs = now() - uint32_t(p.pos.ageS) * 1000;
  }
  if (!p.enc) snprintf(p.call, sizeof(p.call), "%s", s_.call);
  uint8_t buf[MAX_PACKET];
  const size_t len = buildPacket(p, m->data + size_t(sent_) * codec_->bytes(), &s_.key, buf, sizeof(buf));
  if (!len) {  // não devia acontecer: desiste desta fala
    tx_ = 0;
    talking_ = false;
    return;
  }
  const uint32_t at = airtimeMs(s_.radio, len);
  if (h_.send) h_.send(buf, len);
  if (!h_.air) air_.add(now(), at);  // de fora: o rádio já contou
  m->airMs += at;
  m->packets++;
  st_.txPackets++;
  txPkt_++;
  sent_ = uint16_t(sent_ + n);
  if (!txLive_) {
    // pausa: pelo menos o tempo do pacote (o canal fica ≤ 50 % ocupado), mais um
    // bocado ao acaso para não sincronizar com outro emissor
    rnd_ = rnd_ * 1103515245u + 12345u;
    uint32_t gap = at < REC_GAP_MIN_MS ? REC_GAP_MIN_MS : at;
    if (gap > REC_GAP_MAX_MS) gap = REC_GAP_MAX_MS;
    nextAt_ = now() + gap + (rnd_ >> 16) % 200;
    if (!nextAt_) nextAt_ = 1;
  }
  if (p.last) {
    tx_ = 0;
    finish(*m);
  }
}

void Engine::finish(Message& m) {
  m.done = true;
  store_->touch();
  if (m.mine && m.sos && sos_.state == SOS_ARMED && sos_.msg == m.id) {  // saiu a 1.ª: daqui em diante repete
    sos_.state = SOS_ON;
    sos_.sent = 1;
    sos_.next = now() + sos_.every;
  }
  if (h_.finished && !repeating_) h_.finished(m);
  repeating_ = false;
}

// ── emergência ──────────────────────────────────────────────────────────────
void Engine::sosArm(uint32_t everyMs) {
  sosStop();
  sos_.state = SOS_ARMED;
  sos_.every = everyMs;
}

bool Engine::sosStart(uint32_t msgId, uint32_t everyMs) {
  Message* m = store_->byId(msgId);
  if (!m || !m->mine || !m->done || !m->frames || m->durationMs() > uint32_t(SOS_MAX_S) * 1000 + 500) return false;
  sosStop();
  m->sos = true;
  sos_.state = SOS_ON;
  sos_.msg = msgId;
  sos_.every = everyMs;
  sos_.next = now();
  store_->touch();
  return true;
}

void Engine::sosStop() {
  if (Message* m = sos_.msg ? store_->byId(sos_.msg) : nullptr) m->sos = false;
  sos_ = Sos();
  store_->touch();
}

uint32_t Engine::sosNextMs() const {
  if (sos_.state != SOS_ON) return 0;
  const int32_t d = int32_t(sos_.next - now());
  return d > 0 ? uint32_t(d) : 0;
}

void Engine::serviceSos() {
  if (sos_.state == SOS_ARMED && sos_.msg && !store_->byId(sos_.msg)) sos_.msg = 0;  // a gravação foi um toque
  if (sos_.state != SOS_ON || talking_ || tx_) return;
  Message* m = store_->byId(sos_.msg);
  if (!m) {  // apagaram-na
    sos_ = Sos();
    store_->touch();
    return;
  }
  if (int32_t(now() - sos_.next) < 0) return;
  // as mesmas regras de falar: chave, indicativo, ninguém a falar
  if ((s_.ham && !s_.call[0]) || (s_.enc && !s_.key.set)) return;
  if (const Message* r = rxActive(); r && (now() - r->lastMs < 2500 || r->rec)) return;
  const uint32_t lim = airLimitMs();
  if (lim != UINT32_MAX) {
    const Codec* c = codecById(m->mode);
    const uint32_t need = messageAirMs(s_.radio, c ? *c : *codec_, s_.enc, callLenOf(s_), true, m->frames, nullptr, true);
    if (const uint32_t w = air().waitForMs(now(), lim, need)) {  // sem tempo no ar: espera (nunca passa do limite)
      sos_.duty = true;
      sos_.next = now() + w;
      store_->touch();
      return;
    }
  }
  // a mesma voz, com um número de fala novo (o nonce nunca se repete) e a hora e a posição de agora
  m->stream = ++nextStream_;
  m->epoch = h_.epoch ? h_.epoch() : 0;
  m->startMs = m->lastMs = now();
  m->nHeard = 0;
  rec_.active = false;
  tx_ = m->id;
  txLive_ = false;
  sent_ = 0;
  txPkt_ = 0;
  txPlan_ = 0;
  nextAt_ = 0;
  autoStop_ = false;
  repeating_ = true;
  sos_.sent++;
  sos_.duty = false;
  sos_.next = now() + sos_.every;
  store_->touch();
}

void Engine::service() {
  serviceSos();
  if (tx_) sendNext();
  serviceAcks();
  serviceResend();
  const uint32_t t = now();
  for (int i = 0; i < store_->count(); i++) {
    Message* m = store_->at(i);
    if (m->mine || m->done) continue;
    // parada: acabou (o último pacote perdeu-se)
    if (!m->closed && t - m->lastMs > stallMs(*m)) closeRx(*m);
    // à espera dos reenvios: completa, ou acabou o tempo
    if (m->closed && !m->done && (!missing(*m, nullptr, 0) || int32_t(t - m->waitUntil) >= 0)) finishRx(*m);
  }
}

void Engine::onPacket(const uint8_t* buf, size_t len, float snr, int16_t rssi) {
  Packet p;
  static uint8_t frames[MAX_PACKET * 8];
  const ParseResult r = parsePacket(buf, len, s_.key.set ? &s_.key : nullptr, p, frames, sizeof(frames));
  if (r == PR_NOT_VOICE) return;
  lastRx_ = now() ? now() : 1;
  if (r == PR_OTHER_KEY || r == PR_NO_KEY) { st_.rxOtherKey++; return; }
  if (r == PR_AUTH) { st_.rxAuth++; return; }
  if (r != PR_OK) { st_.rxBad++; return; }
  if (p.sender == self_) return;
  if (p.ctrl()) {
    onCtrl(p);
    return;
  }
  st_.rxPackets++;
  if (!p.enc) st_.rxClear++;
  Message* m = store_->find(p.sender, p.stream);
  if (!m) {
    m = store_->create(p.mode, playId_);
    if (!m) return;
    m->sender = p.sender;
    m->stream = p.stream;
    m->enc = p.enc;
    m->rec = p.rec;
    m->epoch = h_.epoch ? h_.epoch() : 0;
    m->startMs = now();
    m->proto = p.version;
    m->sf = s_.radio.sf;
  }
  if (m->done && m->mode != p.mode) return;
  const Codec* c = codecById(p.mode);
  if (p.hasName) snprintf(m->name, sizeof(m->name), "%s", p.name);
  if (p.call[0]) snprintf(m->call, sizeof(m->call), "%s", p.call);
  if (p.hasPos) {
    m->hasPos = true;
    m->pos = p.pos;
    m->posMs = now() - uint32_t(p.pos.ageS) * 1000;
  }
  if (p.stride > 1) m->stride = p.stride;
  const int missBefore = m->closed ? missing(*m, nullptr, 0) : 0;
  for (int k = 0; k < p.nFrames; k++) {
    const int i = p.first + k * p.stride;
    if (i >= m->cap) break;
    if (!m->has(i)) {
      memcpy(m->data + size_t(i) * c->bytes(), frames + size_t(k) * c->bytes(), c->bytes());
      m->have[i >> 3] |= uint8_t(1 << (i & 7));
      m->got++;
    }
    if (i + 1 > m->frames) m->frames = uint16_t(i + 1);
  }
  m->packets++;
  if (m->closed) {  // um reenvio
    if (missing(*m, nullptr, 0) < missBefore) st_.rxRecovered++;
  } else {
    m->lastMs = now();
    m->rssi = rssi;
    m->snr = snr;
  }
  store_->touch();
  if (p.last) closeRx(*m);
  if (m->closed && !m->done && !missing(*m, nullptr, 0)) finishRx(*m);
  // em direto: começa a tocar logo (a reserva fica no pull)
  if (s_.autoPlay && !playId_ && !talking_ && !tx_ && !m->rec && realtimeLink() && !m->heard) play(m->id);
}

// ── ouvir ───────────────────────────────────────────────────────────────────
bool Engine::play(uint32_t id) {
  Message* m = store_->byId(id);
  if (!m || !m->frames) return false;
  playId_ = id;
  playAt_ = 0;
  primed_ = m->done;
  return true;
}

void Engine::stopPlay() { playId_ = 0; }

Pull Engine::pull(uint8_t* frame) {
  if (!playId_) return PULL_END;
  Message* m = store_->byId(playId_);
  if (!m) {
    playId_ = 0;
    return PULL_END;
  }
  const Codec* c = codecById(m->mode);
  if (!primed_) {
    // reserva de 0,4 s (ou a mensagem toda, se acabou antes)
    if (!m->done && (m->frames - playAt_) * c->ms < 400) return PULL_WAIT;
    primed_ = true;
  }
  if (playAt_ >= m->frames) {
    if (m->done) {
      m->heard = true;
      playId_ = 0;
      store_->touch();
      return PULL_END;
    }
    return PULL_WAIT;
  }
  const int i = playAt_;
  if (m->has(i)) {
    memcpy(frame, m->data + size_t(i) * c->bytes(), c->bytes());
    playAt_++;
    return PULL_FRAME;
  }
  // em falta: perdeu-se (já há tramas depois, ou acabou) ou ainda vem a caminho
  if (m->done || i + 1 < m->frames) {
    playAt_++;
    return PULL_GAP;
  }
  return PULL_WAIT;
}

// ── favoritas no cartão ─────────────────────────────────────────────────────
namespace {
const uint8_t FAV_MAGIC[4] = {'V', 'F', 'V', '1'};
struct Wr {
  uint8_t* p;
  size_t n = 0, cap;
  bool ok = true;
  void put(const void* d, size_t len) {
    if (n + len > cap) { ok = false; return; }
    memcpy(p + n, d, len);
    n += len;
  }
  template <class T> void v(T x) { put(&x, sizeof(x)); }
  void str(const char* s) {
    const uint8_t l = uint8_t(strlen(s));
    v(l);
    put(s, l);
  }
};
struct Rd {
  const uint8_t* p;
  size_t n, at = 0;
  bool ok = true;
  void get(void* d, size_t len) {
    if (at + len > n) { ok = false; memset(d, 0, len); return; }
    memcpy(d, p + at, len);
    at += len;
  }
  template <class T> T v() {
    T x;
    get(&x, sizeof(x));
    return x;
  }
  void str(char* out, size_t cap) {
    const uint8_t l = v<uint8_t>();
    if (l >= cap) { ok = false; out[0] = 0; return; }
    get(out, l);
    out[l] = 0;
  }
};
enum : uint8_t { FF_MINE = 1, FF_ENC = 2, FF_REC = 4, FF_POS = 8, FF_HEARD = 16 };
}  // namespace

size_t saveFav(const Message& m, uint8_t* out, size_t cap) {
  const Codec* c = codecById(m.mode);
  if (!c) return 0;
  Wr w{out, 0, cap};
  w.put(FAV_MAGIC, 4);
  w.v(m.mode);
  w.v(uint8_t((m.mine ? FF_MINE : 0) | (m.enc ? FF_ENC : 0) | (m.rec ? FF_REC : 0) | (m.hasPos ? FF_POS : 0) | (m.heard ? FF_HEARD : 0)));
  w.v(m.sender);
  w.v(m.stream);
  w.v(m.epoch);
  w.v(m.frames);
  w.v(m.got);
  w.v(m.packets);
  w.v(m.rssi);
  w.v(m.snr);
  w.v(m.airMs);
  w.v(m.stride);
  w.str(m.name);
  w.str(m.call);
  if (m.hasPos) {
    w.v(m.pos.latE7);
    w.v(m.pos.lonE7);
    w.v(m.pos.altM);
    w.v(m.pos.ageS);
  }
  w.v(m.nHeard);
  for (int i = 0; i < m.nHeard; i++) {
    w.v(m.heardBy[i].id);
    w.str(m.heardBy[i].name);
    w.v(m.heardBy[i].snr);
    w.v(m.heardBy[i].miss);
  }
  w.v(m.resent);
  w.put(m.data, size_t(m.frames) * c->bytes());
  w.put(m.have, (size_t(m.frames) + 7) / 8);
  return w.ok ? w.n : 0;
}

bool favEpoch(const uint8_t* in, size_t n, uint32_t& epoch) {
  if (n < 18 || memcmp(in, FAV_MAGIC, 4)) return false;
  memcpy(&epoch, in + 4 + 1 + 1 + 4 + 4, 4);
  return true;
}

Message* Engine::loadFav(const uint8_t* in, size_t n, int8_t slot) {
  if (n < 4 || memcmp(in, FAV_MAGIC, 4)) return nullptr;
  Rd r{in, n, 4};
  const uint8_t mode = r.v<uint8_t>(), fl = r.v<uint8_t>();
  const Codec* c = codecById(mode);
  if (!c || !r.ok) return nullptr;
  Message tmp;
  tmp.mine = fl & FF_MINE;
  tmp.enc = fl & FF_ENC;
  tmp.rec = fl & FF_REC;
  tmp.hasPos = fl & FF_POS;
  tmp.heard = fl & FF_HEARD;
  tmp.sender = r.v<uint32_t>();
  tmp.stream = r.v<uint32_t>();
  tmp.epoch = r.v<uint32_t>();
  tmp.frames = r.v<uint16_t>();
  tmp.got = r.v<uint16_t>();
  tmp.packets = r.v<uint16_t>();
  tmp.rssi = r.v<int16_t>();
  tmp.snr = r.v<float>();
  tmp.airMs = r.v<uint32_t>();
  tmp.stride = r.v<uint8_t>();
  r.str(tmp.name, sizeof(tmp.name));
  r.str(tmp.call, sizeof(tmp.call));
  if (tmp.hasPos) {
    tmp.pos.latE7 = r.v<int32_t>();
    tmp.pos.lonE7 = r.v<int32_t>();
    tmp.pos.altM = r.v<int16_t>();
    tmp.pos.ageS = r.v<uint8_t>();
  }
  tmp.nHeard = r.v<uint8_t>();
  if (tmp.nHeard > MAX_HEARD) return nullptr;
  for (int i = 0; i < tmp.nHeard; i++) {
    tmp.heardBy[i].id = r.v<uint32_t>();
    r.str(tmp.heardBy[i].name, sizeof(tmp.heardBy[i].name));
    tmp.heardBy[i].snr = r.v<int8_t>();
    tmp.heardBy[i].miss = r.v<uint8_t>();
  }
  tmp.resent = r.v<uint8_t>();
  const size_t fb = size_t(tmp.frames) * c->bytes(), hb = (size_t(tmp.frames) + 7) / 8;
  if (!r.ok || r.at + fb + hb != n) return nullptr;
  Message* m = store_->create(mode);
  if (!m || tmp.frames > m->cap) {
    if (m) store_->remove(m->id);
    return nullptr;
  }
  uint8_t* data = m->data;
  uint8_t* have = m->have;
  const uint32_t id = m->id;
  const uint16_t cap = m->cap;
  *m = tmp;
  m->id = id;
  m->cap = cap;
  m->data = data;
  m->have = have;
  memcpy(m->data, in + r.at, fb);
  memcpy(m->have, in + r.at + fb, hb);
  m->done = m->closed = true;
  m->fav = true;
  m->favSlot = slot;
  m->sf = 0;  // não entra nas contas do SF sugerido (não se sabe em que SF foi)
  // a idade: pela hora, se houver; senão parece de agora
  const uint32_t ep = h_.epoch ? h_.epoch() : 0;
  const uint32_t ageMs = ep && m->epoch && ep > m->epoch ? (ep - m->epoch) * 1000u : 0;
  m->startMs = m->lastMs = now() - ageMs;
  m->posMs = m->startMs - uint32_t(m->pos.ageS) * 1000u;
  store_->touch();
  return m;
}

}  // namespace voice
