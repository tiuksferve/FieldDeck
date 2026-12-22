#include "app/persist.h"

#include <string.h>

namespace persist {

bool writeHeader(Sink& s, uint32_t magic, uint16_t version, uint16_t recSize, uint32_t count, uint32_t nowMs,
                 uint32_t epoch) {
  Header h;
  h.magic = magic;
  h.version = version;
  h.recSize = recSize;
  h.count = count;
  h.savedMs = nowMs;
  h.savedEpoch = epoch;
  return s.write(&h, sizeof(h));
}

bool readHeader(Source& s, uint32_t magic, uint16_t version, uint16_t recSize, Header& h) {
  if (s.read(&h, sizeof(h)) != sizeof(h)) return false;
  return h.magic == magic && h.version == version && h.recSize == recSize;
}

Rebase::Rebase(const Header& h, uint32_t now, uint32_t epochNow) : nowMs(now) {
  // Tempo desligado: só se as duas horas forem conhecidas e fizerem sentido.
  uint32_t downMs = 0;
  if (h.savedEpoch && epochNow > h.savedEpoch) {
    const uint32_t s = epochNow - h.savedEpoch;
    downMs = s > MAX_AGE_MS / 1000 ? MAX_AGE_MS : s * 1000;
  }
  // idade nova = (savedMs - t) + downMs  →  t' = now - idade nova = t + (now - savedMs - downMs)
  shift = now - h.savedMs - downMs;
}

uint32_t Rebase::operator()(uint32_t t) const {
  if (!t) return 0;
  uint32_t r = t + shift;
  if (nowMs - r > MAX_AGE_MS) r = nowMs - MAX_AGE_MS;  // também apanha os "do futuro"
  return r ? r : 1;
}

uint32_t Pending::missingMs(uint32_t epochNow, uint32_t nowMs) const {
  if (!savedEpoch || !epochNow || epochNow <= savedEpoch) return 0;
  uint32_t s = epochNow - savedEpoch;
  const uint32_t real = s > MAX_AGE_MS / 1000 ? MAX_AGE_MS : s * 1000;  // desde que se guardou
  const uint32_t counted = nowMs - loadMs;                              // o que já contámos
  return real > counted ? real - counted : 0;
}

bool MemSink::write(const void* data, size_t n) {
  if (len + n > cap) return false;
  memcpy(buf + len, data, n);
  len += n;
  return true;
}

size_t MemSource::read(void* data, size_t n) {
  if (n > len - pos) n = len - pos;
  memcpy(data, buf + pos, n);
  pos += n;
  return n;
}

}  // namespace persist
