#include "app/messages.h"

#include <string.h>

Message& MessageStore::add(const Message& m) {
  size_t slot = head_;
  ring_[slot] = m;
  // As nossas mensagens nascem lidas.
  read_[slot] = m.status != MSG_RECEIVED;
  head_ = (head_ + 1) % MAX_MESSAGES;
  if (count_ < MAX_MESSAGES) count_++;
  version_++;
  return ring_[slot];
}

// Compacta o anel no lugar, mantendo a ordem e o estado de lida.
template <typename Pred>
size_t MessageStore::removeWhere(Pred drop) {
  size_t kept = 0, removed = 0;
  const size_t start = (head_ + MAX_MESSAGES - count_) % MAX_MESSAGES;
  for (size_t i = 0; i < count_; i++) {
    const size_t from = (start + i) % MAX_MESSAGES;
    if (drop(ring_[from])) { removed++; continue; }
    const size_t to = (start + kept) % MAX_MESSAGES;
    if (to != from) {
      ring_[to] = ring_[from];
      read_[to] = read_[from];
    }
    kept++;
  }
  if (!removed) return 0;
  for (size_t i = kept; i < count_; i++) ring_[(start + i) % MAX_MESSAGES] = Message();
  count_ = kept;
  head_ = (start + kept) % MAX_MESSAGES;
  version_++;
  return removed;
}

size_t MessageStore::removeConversation(const ConvKey& k, uint32_t localNum) {
  return removeWhere([&](const Message& m) { return keyOf(m, localNum) == k; });
}

size_t MessageStore::remove(uint32_t id, uint32_t from) {
  return removeWhere([&](const Message& m) { return m.id == id && m.from == from; });
}

size_t MessageStore::removeAllDms() {
  return removeWhere([](const Message& m) { return m.isDm; });
}

Message* MessageStore::findById(uint32_t id, uint32_t from) {
  for (size_t i = count_; i-- > 0;) {
    Message& m = at(i);
    if (m.id == id && (from == 0 || m.from == from)) return &m;
  }
  return nullptr;
}

ConvKey MessageStore::keyOf(const Message& m, uint32_t localNum) const {
  ConvKey k;
  k.dm = m.isDm;
  k.channel = m.channel;
  if (m.isDm) k.peer = m.from == localNum ? m.to : m.from;
  return k;
}

size_t MessageStore::conversations(ConvKey* out, size_t cap, uint32_t localNum) const {
  size_t k = 0;
  for (size_t i = count_; i-- > 0 && k < cap;) {
    ConvKey c = keyOf(at(i), localNum);
    bool seen = false;
    for (size_t j = 0; j < k; j++)
      if (out[j] == c) { seen = true; break; }
    if (!seen) out[k++] = c;
  }
  return k;
}

size_t MessageStore::unread(const ConvKey& c, uint32_t localNum) const {
  size_t n = 0;
  for (size_t i = 0; i < count_; i++)
    if (!read_[slotOf(i)] && keyOf(at(i), localNum) == c) n++;
  return n;
}

size_t MessageStore::unreadTotal(uint32_t localNum) const {
  size_t n = 0;
  for (size_t i = 0; i < count_; i++)
    if (!read_[slotOf(i)]) n++;
  return n;
}

void MessageStore::markRead(const ConvKey& c, uint32_t localNum) {
  bool changed = false;
  for (size_t i = 0; i < count_; i++) {
    size_t s = slotOf(i);
    if (!read_[s] && keyOf(ring_[s], localNum) == c) { read_[s] = true; changed = true; }
  }
  if (changed) version_++;
}

static constexpr uint32_t MSGS_MAGIC = 0x4D47534D;  // "MSGM"
static constexpr uint16_t MSGS_VERSION = 1;

struct SavedMsg {
  Message m;
  bool read;
};

bool MessageStore::save(persist::Sink& s, uint32_t nowMs, uint32_t epoch) const {
  if (!persist::writeHeader(s, MSGS_MAGIC, MSGS_VERSION, sizeof(SavedMsg), uint32_t(count_), nowMs, epoch)) return false;
  for (size_t i = 0; i < count_; i++) {
    SavedMsg r;
    r.m = at(i);
    r.read = read_[slotOf(i)];
    if (!s.write(&r, sizeof(r))) return false;
  }
  return true;
}

void MessageStore::ageLoaded(uint32_t loadMs, uint32_t extra) {
  for (size_t i = 0; i < count_; i++) at(i).ms = persist::older(at(i).ms, loadMs, extra);
  version_++;
}

int MessageStore::load(persist::Source& s, uint32_t nowMs, uint32_t epoch, persist::Pending* pending) {
  persist::Header h;
  if (!persist::readHeader(s, MSGS_MAGIC, MSGS_VERSION, sizeof(SavedMsg), h)) return -1;
  if (pending) pending->set(h, nowMs, epoch);
  const persist::Rebase rb(h, nowMs, epoch);
  int n = 0;
  SavedMsg r;
  for (uint32_t i = 0; i < h.count; i++) {
    if (s.read(&r, sizeof(r)) != sizeof(r)) break;
    r.m.ms = rb(r.m.ms);
    // A fila do rádio não sobrevive ao reinício: o que ainda não tinha saído, não sai.
    if (r.m.status == MSG_QUEUED) r.m.status = MSG_FAILED;
    const size_t slot = head_;
    ring_[slot] = r.m;
    read_[slot] = r.read;
    head_ = (head_ + 1) % MAX_MESSAGES;
    if (count_ < MAX_MESSAGES) count_++;
    n++;
  }
  version_++;
  return n;
}
