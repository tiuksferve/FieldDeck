// pb.h — protobuf mínimo (encoder/decoder) para as mensagens Meshtastic.
//
// Evita depender do nanopb/protoc: as mensagens que trocamos pelo ar são
// poucas e pequenas (Data, User, Position, Telemetry, Routing, RouteDiscovery).
// Código portátil: compila no ESP32 e no Linux (testes em tests/host).
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace pb {

enum WireType : uint8_t { VARINT = 0, I64 = 1, LEN = 2, I32 = 5 };

// ── escrita ─────────────────────────────────────────────────────────────────
class Writer {
 public:
  Writer(uint8_t* buf, size_t cap) : buf_(buf), cap_(cap) {}
  size_t size() const { return len_; }
  bool ok() const { return ok_; }
  const uint8_t* data() const { return buf_; }

  void varint(uint64_t v) {
    do {
      uint8_t b = v & 0x7F;
      v >>= 7;
      if (v) b |= 0x80;
      put(b);
    } while (v);
  }
  void tag(uint32_t field, WireType wt) { varint((uint64_t(field) << 3) | wt); }

  void u32(uint32_t field, uint32_t v) { tag(field, VARINT); varint(v); }
  void u64(uint32_t field, uint64_t v) { tag(field, VARINT); varint(v); }
  // int32 negativos ocupam 10 bytes (extensão de sinal), como no protobuf.
  void i32(uint32_t field, int32_t v) { tag(field, VARINT); varint(uint64_t(int64_t(v))); }
  void boolean(uint32_t field, bool v) { tag(field, VARINT); varint(v ? 1 : 0); }
  void fixed32(uint32_t field, uint32_t v) {
    tag(field, I32);
    for (int i = 0; i < 4; i++) put(uint8_t(v >> (8 * i)));
  }
  void sfixed32(uint32_t field, int32_t v) { fixed32(field, uint32_t(v)); }
  void f32(uint32_t field, float v) {
    uint32_t u;
    memcpy(&u, &v, 4);
    fixed32(field, u);
  }
  void bytes(uint32_t field, const void* p, size_t n) {
    tag(field, LEN);
    varint(n);
    raw(p, n);
  }
  void str(uint32_t field, const char* s) { bytes(field, s, strlen(s)); }
  void raw(const void* p, size_t n) {
    if (len_ + n > cap_) { ok_ = false; return; }
    memcpy(buf_ + len_, p, n);
    len_ += n;
  }

 private:
  void put(uint8_t b) {
    if (len_ >= cap_) { ok_ = false; return; }
    buf_[len_++] = b;
  }
  uint8_t* buf_;
  size_t cap_;
  size_t len_ = 0;
  bool ok_ = true;
};

// ── leitura ─────────────────────────────────────────────────────────────────
struct Field {
  uint32_t num = 0;
  WireType wt = VARINT;
  uint64_t v = 0;               // VARINT, I32 e I64
  const uint8_t* p = nullptr;   // LEN
  size_t n = 0;                 // LEN

  uint32_t u32() const { return uint32_t(v); }
  int32_t i32() const { return int32_t(uint32_t(v)); }
  float f32() const {
    uint32_t u = uint32_t(v);
    float f;
    memcpy(&f, &u, 4);
    return f;
  }
  // Copia uma string LEN para dst (sempre terminada em '\0').
  void str(char* dst, size_t cap) const {
    size_t k = n < cap - 1 ? n : cap - 1;
    memcpy(dst, p, k);
    dst[k] = 0;
  }
};

class Reader {
 public:
  Reader(const uint8_t* p, size_t n) : p_(p), end_(p + n) {}
  bool error() const { return err_; }

  // Próximo campo; false no fim ou em erro.
  bool next(Field& f) {
    if (p_ >= end_ || err_) return false;
    uint64_t key;
    if (!varint(key)) return fail();
    f.num = uint32_t(key >> 3);
    f.wt = WireType(key & 7);
    f.p = nullptr;
    f.n = 0;
    f.v = 0;
    switch (f.wt) {
      case VARINT:
        if (!varint(f.v)) return fail();
        break;
      case I64:
        if (end_ - p_ < 8) return fail();
        for (int i = 0; i < 8; i++) f.v |= uint64_t(p_[i]) << (8 * i);
        p_ += 8;
        break;
      case I32:
        if (end_ - p_ < 4) return fail();
        for (int i = 0; i < 4; i++) f.v |= uint64_t(p_[i]) << (8 * i);
        p_ += 4;
        break;
      case LEN: {
        uint64_t n;
        if (!varint(n) || n > uint64_t(end_ - p_)) return fail();
        f.p = p_;
        f.n = size_t(n);
        p_ += n;
        break;
      }
      default:
        return fail();
    }
    return f.num != 0 || fail();
  }

 private:
  bool varint(uint64_t& out) {
    out = 0;
    for (int shift = 0; shift < 64; shift += 7) {
      if (p_ >= end_) return false;
      uint8_t b = *p_++;
      out |= uint64_t(b & 0x7F) << shift;
      if (!(b & 0x80)) return true;
    }
    return false;
  }
  bool fail() {
    err_ = true;
    return false;
  }
  const uint8_t* p_;
  const uint8_t* end_;
  bool err_ = false;
};

}  // namespace pb
