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
