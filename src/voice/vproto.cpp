#include "voice/vproto.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "mbedtls/ccm.h"
#include "mbedtls/md.h"
#include "mbedtls/pkcs5.h"
#include "mbedtls/sha256.h"

namespace voice {

// ── Codec2 ──────────────────────────────────────────────────────────────────
static const Codec CODECS[] = {
    {MODE_3200, "3200", 3200, 64, 20}, {MODE_2400, "2400", 2400, 48, 20}, {MODE_1600, "1600", 1600, 64, 40},
    {MODE_1300, "1300", 1300, 52, 40}, {MODE_1200, "1200", 1200, 48, 40}, {MODE_700C, "700C", 700, 28, 40},
};
int codecCount() { return int(sizeof(CODECS) / sizeof(CODECS[0])); }
const Codec* codecAt(int i) { return i >= 0 && i < codecCount() ? &CODECS[i] : nullptr; }
const Codec* codecById(uint8_t id) {
  for (const Codec& c : CODECS)
    if (c.id == id) return &c;
  return nullptr;
}

// ── rádio ───────────────────────────────────────────────────────────────────
uint32_t airtimeMs(const Radio& r, size_t len) {
  const float tsym = float(1u << r.sf) / r.bwKHz;  // ms
  const int de = tsym >= 16.0f ? 1 : 0;           // low data rate optimize
  const int num = 8 * int(len) - 4 * r.sf + 28 + 16;
  const int den = 4 * (r.sf - 2 * de);
  int n = num > 0 ? (num + den - 1) / den * r.cr : 0;
  const float syms = r.preamble + 4.25f + 8 + n;
  return uint32_t(ceilf(syms * tsym));
}

float snrFloor(uint8_t sf) { return -7.5f - 2.5f * (sf - 7); }

// ── chave ───────────────────────────────────────────────────────────────────
static void sha256(const uint8_t* in, size_t n, uint8_t out[32]) {
  mbedtls_sha256_context c;
  mbedtls_sha256_init(&c);
  mbedtls_sha256_starts_ret(&c, 0);
  mbedtls_sha256_update_ret(&c, in, n);
  mbedtls_sha256_finish_ret(&c, out);
  mbedtls_sha256_free(&c);
}

void keyFromPassphrase(const char* pass, Key& out) {
  out = Key();
  if (!pass || !pass[0]) return;
  static const char SALT[] = "FieldDeck-Voz/1";
  mbedtls_md_context_t md;
  mbedtls_md_init(&md);
  const bool ok = mbedtls_md_setup(&md, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), 1) == 0 &&
                  mbedtls_pkcs5_pbkdf2_hmac(&md, (const unsigned char*)pass, strlen(pass), (const unsigned char*)SALT,
                                            sizeof(SALT) - 1, 4096, 32, out.k) == 0;
  mbedtls_md_free(&md);
  if (!ok) return;
  uint8_t h[32];
  sha256(out.k, 32, h);
  out.hash = h[0] ? h[0] : 1;
  out.set = true;
}

void keyFingerprint(const Key& k, char* out, size_t cap) {
  if (!k.set) {
    snprintf(out, cap, "-");
    return;
  }
  uint8_t h[32];
  sha256(k.k, 32, h);
  snprintf(out, cap, "%02X%02X %02X%02X", h[1], h[2], h[3], h[4]);
}

void randomPassphrase(char* out, size_t cap, uint32_t (*rnd)()) {
  static const char A[] = "abcdefghijkmnpqrstuvwxyz23456789";  // sem l, o, 0, 1
  size_t n = 0;
  for (int g = 0; g < 4; g++) {
    if (g && n + 1 < cap) out[n++] = '-';
    for (int i = 0; i < 4 && n + 1 < cap; i++) out[n++] = A[rnd() % 32];
  }
  out[n] = 0;
}

// ── bits ────────────────────────────────────────────────────────────────────
void packBits(const uint8_t* frames, int n, const Codec& c, uint8_t* out) {
  const int total = n * c.bits;
  memset(out, 0, size_t((total + 7) / 8));
  int pos = 0;
  for (int f = 0; f < n; f++) {
    const uint8_t* src = frames + size_t(f) * c.bytes();
    for (int b = 0; b < c.bits; b++, pos++)
      if (src[b >> 3] & (0x80 >> (b & 7))) out[pos >> 3] |= uint8_t(0x80 >> (pos & 7));
  }
}

void unpackBits(const uint8_t* in, int n, const Codec& c, uint8_t* frames) {
  memset(frames, 0, size_t(n) * c.bytes());
  int pos = 0;
  for (int f = 0; f < n; f++) {
    uint8_t* dst = frames + size_t(f) * c.bytes();
    for (int b = 0; b < c.bits; b++, pos++)
      if (in[pos >> 3] & (0x80 >> (pos & 7))) dst[b >> 3] |= uint8_t(0x80 >> (b & 7));
  }
}

// ── pacote ──────────────────────────────────────────────────────────────────
static size_t overhead(bool enc, bool withName, size_t nameLen, size_t callLen, bool withPos = false) {
  size_t n = HEADER + 1;  // + n.º de tramas
  if (!enc) n += 1 + callLen;
  if (withName) n += 1 + nameLen;
  if (withPos) n += POS_BYTES;
  if (enc) n += TAG;
  return n;
}

static constexpr size_t CTRL_FIXED = 1 + 4 + 4 + 1 + 1;  // tipo, emissor, fluxo, SNR, n.º em falta

static size_t ctrlSize(bool enc, bool withName, size_t nameLen, size_t callLen, int nMiss) {
  size_t n = HEADER + CTRL_FIXED + size_t(nMiss);
  if (!enc) n += 1 + callLen;
  if (withName) n += 1 + nameLen;
  if (enc) n += TAG;
  return n;
}

size_t packetSize(const Packet& p, const Codec& c) {
  if (p.ctrl()) return ctrlSize(p.enc, p.hasName, strlen(p.name), p.enc ? 0 : strlen(p.call), p.nMiss);
  return overhead(p.enc, p.hasName, strlen(p.name), p.enc ? 0 : strlen(p.call), p.hasPos) + (size_t(p.nFrames) * c.bits + 7) / 8;
}

uint32_t ctrlAirMs(const Radio& r, bool enc, size_t callLen, int nMiss) {
  return airtimeMs(r, ctrlSize(enc, true, NAME_BYTES, enc ? 0 : callLen, nMiss > MAX_MISS ? MAX_MISS : nMiss));
}

bool makePosition(double lat, double lon, bool hasAlt, float altM, uint32_t ageMs, Position& out) {
  out = Position();
  if (!(lat >= -90 && lat <= 90 && lon >= -180 && lon <= 180) || (lat == 0 && lon == 0)) return false;
  if (ageMs > POS_MAX_AGE_S * 1000) return false;
  out.latE7 = int32_t(lround(lat * 1e7));
  out.lonE7 = int32_t(lround(lon * 1e7));
  if (hasAlt && altM > -32000 && altM < 32000) out.altM = int16_t(lroundf(altM));
  out.ageS = uint8_t(ageMs / 1000 > 255 ? 255 : ageMs / 1000);
  return true;
}

static void put32(uint8_t* o, uint32_t v) {
  for (int i = 0; i < 4; i++) o[i] = uint8_t(v >> (8 * i));
}
static uint32_t get32(const uint8_t* i) { return uint32_t(i[0]) | uint32_t(i[1]) << 8 | uint32_t(i[2]) << 16 | uint32_t(i[3]) << 24; }

static void putPos(uint8_t* o, const Position& p) {
  put32(o, uint32_t(p.latE7));
  put32(o + 4, uint32_t(p.lonE7));
  o[8] = uint8_t(uint16_t(p.altM));
  o[9] = uint8_t(uint16_t(p.altM) >> 8);
  o[10] = p.ageS;
}
static bool getPos(const uint8_t* i, Position& p) {
  p.latE7 = int32_t(get32(i));
  p.lonE7 = int32_t(get32(i + 4));
  p.altM = int16_t(uint16_t(i[8] | i[9] << 8));
  p.ageS = i[10];
  return p.latE7 >= -900000000 && p.latE7 <= 900000000 && p.lonE7 >= -1800000000 && p.lonE7 <= 1800000000;
}

static void nonceOf(const Packet& p, uint8_t nonce[13]) {
  memset(nonce, 0, 13);
  put32(nonce, p.sender);
  put32(nonce + 4, p.stream);
  nonce[8] = uint8_t(p.first);
  nonce[9] = uint8_t(p.first >> 8);
  if (p.version >= 2) {  // a versão 1 tinha zeros aqui: os nonces das duas nunca coincidem
    nonce[10] = p.stride;
    nonce[11] = p.version;
  }
}

size_t buildPacket(const Packet& p0, const uint8_t* frames, const Key* key, uint8_t* out, size_t cap) {
  Packet p = p0;
  p.version = VERSION;  // só se monta a versão atual
  if (p.ctrl()) p.hasPos = false;
  const Codec* c = p.ctrl() ? codecById(MODE_1200) : codecById(p.mode);
  if (!c || (p.enc && (!key || !key->set))) return 0;
  if (p.ctrl() ? p.nMiss > MAX_MISS : p.stride == 0) return 0;
  const size_t total = packetSize(p, *c);
  if (total > cap || total > MAX_PACKET) return 0;
  out[0] = MAGIC;
  out[1] = uint8_t((p.enc ? PF_ENC : 0) | (p.last ? PF_LAST : 0) | (p.hasName ? PF_NAME : 0) | (p.rec ? PF_REC : 0) |
                   (p.hasPos ? PF_POS : 0) | (VERSION << 5));
  out[2] = p.mode;
  put32(out + 3, p.sender);
  put32(out + 7, p.stream);
  out[11] = uint8_t(p.first);
  out[12] = uint8_t(p.first >> 8);
  out[13] = p.enc ? key->hash : 0;
  out[14] = p.ctrl() ? 0 : p.stride;
  p.stride = out[14];
  size_t n = HEADER;
  if (!p.enc) {
    const size_t cl = strlen(p.call);
    out[n++] = uint8_t(cl);
    memcpy(out + n, p.call, cl);
    n += cl;
  }
  const size_t body = n;
  if (p.hasName) {
    const size_t nl = strlen(p.name);
    out[n++] = uint8_t(nl);
    memcpy(out + n, p.name, nl);
    n += nl;
  }
  if (p.ctrl()) {
    out[n++] = p.ctrlType;
    put32(out + n, p.ofSender);
    put32(out + n + 4, p.ofStream);
    n += 8;
    out[n++] = uint8_t(p.snr);
    out[n++] = p.nMiss;
    memcpy(out + n, p.miss, p.nMiss);
    n += p.nMiss;
  } else {
    if (p.hasPos) {
      putPos(out + n, p.pos);
      n += POS_BYTES;
    }
    out[n++] = p.nFrames;
    packBits(frames, p.nFrames, *c, out + n);
    n += (size_t(p.nFrames) * c->bits + 7) / 8;
  }
  if (p.enc) {
    uint8_t nonce[13];
    nonceOf(p, nonce);
    mbedtls_ccm_context ctx;
    mbedtls_ccm_init(&ctx);
    const bool ok = mbedtls_ccm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, key->k, 256) == 0 &&
                    mbedtls_ccm_encrypt_and_tag(&ctx, n - body, nonce, 13, out, HEADER, out + body, out + body, out + n,
                                                TAG) == 0;
    mbedtls_ccm_free(&ctx);
    if (!ok) return 0;
    n += TAG;
  }
  return n;
}

ParseResult parsePacket(const uint8_t* in, size_t n, const Key* key, Packet& p, uint8_t* frames, size_t cap) {
  p = Packet();
  if (n < HEADER_V1 + 1 || in[0] != MAGIC) return PR_NOT_VOICE;
  p.version = in[1] >> 5;
  if (p.version != 1 && p.version != 2) return PR_NOT_VOICE;
  const size_t hdr = p.version == 1 ? HEADER_V1 : HEADER;
  if (n < hdr + 1) return PR_BAD;
  p.enc = in[1] & PF_ENC;
  p.last = in[1] & PF_LAST;
  p.hasName = in[1] & PF_NAME;
  p.rec = in[1] & PF_REC;
  p.hasPos = in[1] & PF_POS;
  p.mode = in[2];
  p.sender = get32(in + 3);
  p.stream = get32(in + 7);
  p.first = uint16_t(in[11] | in[12] << 8);
  p.keyHash = in[13];
  p.stride = p.version == 1 ? 1 : in[14];
  if (p.version == 1 && p.ctrl()) return PR_BAD;
  const Codec* c = p.ctrl() ? codecById(MODE_1200) : codecById(p.mode);
  if (!c || (!p.ctrl() && p.stride == 0)) return PR_BAD;
  size_t at = hdr;
  uint8_t plain[MAX_PACKET];
  size_t bodyLen;
  if (p.enc) {
    if (!key || !key->set) return PR_NO_KEY;
    if (p.keyHash != key->hash) return PR_OTHER_KEY;
    if (n < hdr + TAG + 1) return PR_BAD;
    bodyLen = n - hdr - TAG;
    uint8_t nonce[13];
    nonceOf(p, nonce);
    mbedtls_ccm_context ctx;
    mbedtls_ccm_init(&ctx);
    const bool ok = mbedtls_ccm_setkey(&ctx, MBEDTLS_CIPHER_ID_AES, key->k, 256) == 0 &&
                    mbedtls_ccm_auth_decrypt(&ctx, bodyLen, nonce, 13, in, hdr, in + hdr, plain, in + n - TAG,
                                             TAG) == 0;
    mbedtls_ccm_free(&ctx);
    if (!ok) return PR_AUTH;
  } else {
    const size_t cl = in[at++];
    if (cl > CALL_MAX || at + cl > n) return PR_BAD;
    memcpy(p.call, in + at, cl);
    p.call[cl] = 0;
    at += cl;
    bodyLen = n - at;
    memcpy(plain, in + at, bodyLen);
  }
  size_t b = 0;
  if (p.hasName) {
    if (b >= bodyLen) return PR_BAD;
    const size_t nl = plain[b++];
    if (nl > NAME_BYTES || b + nl > bodyLen) return PR_BAD;
    memcpy(p.name, plain + b, nl);
    p.name[nl] = 0;
    b += nl;
  }
  if (p.ctrl()) {
    if (p.hasPos || b + CTRL_FIXED > bodyLen) return PR_BAD;
    p.ctrlType = plain[b++];
    p.ofSender = get32(plain + b);
    p.ofStream = get32(plain + b + 4);
    b += 8;
    p.snr = int8_t(plain[b++]);
    p.nMiss = plain[b++];
    if (p.nMiss > MAX_MISS || b + p.nMiss != bodyLen) return PR_BAD;
    memcpy(p.miss, plain + b, p.nMiss);
    return PR_OK;
  }
  if (p.hasPos) {
    if (b + POS_BYTES > bodyLen || !getPos(plain + b, p.pos)) return PR_BAD;
    b += POS_BYTES;
  }
  if (b >= bodyLen) return PR_BAD;
  p.nFrames = plain[b++];
  const size_t bits = (size_t(p.nFrames) * c->bits + 7) / 8;
  if (b + bits != bodyLen || size_t(p.nFrames) * c->bytes() > cap) return PR_BAD;
  unpackBits(plain + b, p.nFrames, *c, frames);
  return PR_OK;
}

int framesPerPacket(const Codec& c, bool enc, bool withName, size_t callLen, bool full, bool withPos) {
  const size_t room = MAX_PACKET - overhead(enc, withName, NAME_BYTES, enc ? 0 : callLen, withName && withPos);
  int n = int(room * 8 / c.bits);
  const int second = 1000 / c.ms;
  if (!full && n > second) n = second;
  if (n > 255) n = 255;
  return n;
}

float airPerSecondMs(const Radio& r, const Codec& c, bool enc, size_t callLen, bool full) {
  // gravada: todos os pacotes levam o nome (intercalada)
  const int f = framesPerPacket(c, enc, full, callLen, full);
  const size_t len = overhead(enc, full, NAME_BYTES, enc ? 0 : callLen) + (size_t(f) * c.bits + 7) / 8;
  return airtimeMs(r, len) * 1000.0f / float(f * c.ms);
}

int interleavePackets(const Codec& c, bool enc, size_t callLen, int frames, bool withPos) {
  if (frames <= 0) return 0;
  const int fpp = framesPerPacket(c, enc, true, callLen, true, withPos);
  const int p = (frames + fpp - 1) / fpp;
  return p > 255 ? 255 : p;
}

uint32_t messageAirMs(const Radio& r, const Codec& c, bool enc, size_t callLen, bool full, int frames, int* packets,
                      bool withPos) {
  uint32_t ms = 0;
  int k = 0;
  if (full) {  // gravada: intercalada, P pacotes iguais, todos com o nome (e a posição)
    const int P = interleavePackets(c, enc, callLen, frames, withPos);
    for (k = 0; k < P; k++) {
      const int n = interleaveFrames(frames, P, k);
      ms += airtimeMs(r, overhead(enc, true, NAME_BYTES, enc ? 0 : callLen, withPos) + (size_t(n) * c.bits + 7) / 8);
    }
    if (packets) *packets = P;
    return ms;
  }
  for (int sent = 0; sent < frames; k++) {
    const bool withName = k % 4 == 0;
    const int fpp = framesPerPacket(c, enc, withName, callLen, full, withPos);
    const int n = frames - sent < fpp ? frames - sent : fpp;
    const size_t len = overhead(enc, withName, NAME_BYTES, enc ? 0 : callLen, withName && withPos) + (size_t(n) * c.bits + 7) / 8;
    ms += airtimeMs(r, len);
    sent += n;
  }
  if (packets) *packets = k;
  return ms;
}

int suggestSf(int cur, float worstSnr) {
  int best = 12;  // o SF mais baixo com boa folga (o SNR físico não depende do SF)
  for (int sf = 7; sf <= 12; sf++)
    if (worstSnr - sfSnrLimit(sf) >= SF_GOOD_MARGIN) { best = sf; break; }
  if (best < cur) return best;
  if (worstSnr - sfSnrLimit(cur) < SF_LOW_MARGIN) return best;  // > cur: o de folga 8 dB, ou o 12
  return cur;
}

bool realtime(const Radio& r, const Codec& c, bool enc, size_t callLen) {
  // folga de 35 %: escuta antes de falar, nome no 1.º pacote, atrasos do ciclo
  return airPerSecondMs(r, c, enc, callLen) * 1.35f < 1000.0f;
}

// ── .c2 ─────────────────────────────────────────────────────────────────────
void c2Header(uint8_t mode, uint8_t out[C2_HEADER]) {
  const uint8_t h[C2_HEADER] = {0xC0, 0xDE, 0xC2, 1, 0, mode, 0};
  memcpy(out, h, C2_HEADER);
}

bool c2Parse(const uint8_t* in, size_t n, uint8_t& mode) {
  if (n < C2_HEADER || in[0] != 0xC0 || in[1] != 0xDE || in[2] != 0xC2) return false;
  mode = in[5];
  return codecById(mode) != nullptr;
}

}  // namespace voice
