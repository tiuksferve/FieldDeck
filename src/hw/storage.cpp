#include "hw/storage.h"

#include <Arduino.h>
#include <SD.h>
#include <SPI.h>

#include "app/appinfo.h"
#include "board.h"
#include "hw/rxpump.h"

static bool g_ok = false;
static uint32_t g_lastFlush = 0;

bool storage::begin() {
  g_ok = SD.begin(PIN_SD_CS, SPI, 20000000);
  if (!g_ok) return false;
  if (!SD.exists(MD_SD_ROOT)) SD.mkdir(MD_SD_ROOT);
  if (!SD.exists(MD_SD_DIR)) SD.mkdir(MD_SD_DIR);
  return true;
}

bool storage::ok() { return g_ok; }

uint64_t storage::freeBytes() { return g_ok ? SD.totalBytes() - SD.usedBytes() : 0; }
uint64_t storage::totalBytes() { return g_ok ? SD.totalBytes() : 0; }
uint64_t storage::usedBytesCached() {
  static uint64_t used = UINT64_MAX;
  if (used == UINT64_MAX && g_ok) used = SD.usedBytes();
  return used == UINT64_MAX ? 0 : used;
}

// Um ficheiro de registo fica aberto (o último usado) e é despejado a cada
// 10 s: abrir e fechar a cada pacote seria lento no cartão.
static File g_log;
static char g_logPath[48] = "";

bool storage::appendLine(const char* path, const char* header, const char* line) {
  if (!g_ok) return false;
  if (!g_log || strcmp(g_logPath, path) != 0) {
    if (g_log) g_log.close();
    bool fresh = !SD.exists(path);
    g_log = SD.open(path, FILE_APPEND);
    if (!g_log) return false;
    snprintf(g_logPath, sizeof(g_logPath), "%s", path);
    if (fresh && header) g_log.println(header);
  }
  g_log.println(line);
  if (millis() - g_lastFlush > 10000) {
    g_log.flush();
    g_lastFlush = millis();
  }
  return true;
}

void storage::flush() {
  if (g_log) g_log.close();
  g_logPath[0] = 0;
}

bool storage::readText(const char* path, char* out, size_t cap) {
  if (!g_ok || !SD.exists(path)) return false;
  File f = SD.open(path, FILE_READ);
  if (!f) return false;
  size_t n = f.read((uint8_t*)out, cap - 1);
  out[n] = 0;
  f.close();
  return true;
}

bool storage::exists(const char* path) { return g_ok && SD.exists(path); }

bool storage::remove(const char* path) {
  if (!g_ok) return false;
  if (g_log && !strcmp(g_logPath, path)) flush();
  return SD.remove(path);
}

size_t storage::readFile(const char* path, uint8_t* out, size_t cap) {
  if (!g_ok) return 0;
  File f = SD.open(path, FILE_READ);
  if (!f) return 0;
  size_t n = f.size() <= cap ? f.read(out, f.size()) : 0;  // maior do que o buffer: ignora
  f.close();
  return n;
}

bool storage::writeFile(const char* path, const uint8_t* data, size_t len) {
  if (!g_ok) return false;
  char tmp[64];
  snprintf(tmp, sizeof(tmp), "%s.new", path);
  File f = SD.open(tmp, FILE_WRITE);
  if (!f) return false;
  bool ok = true;
  for (size_t o = 0; ok && o < len; o += 4096) {  // aos bocados, com o rádio pelo meio
    rxpump::run();
    const size_t n = len - o < 4096 ? len - o : 4096;
    ok = f.write(data + o, n) == n;
  }
  f.close();
  if (!ok) return false;
  SD.remove(path);
  return SD.rename(tmp, path);
}

size_t storage::forEachLine(const char* path, bool (*fn)(const char* line, void* ctx), void* ctx) {
  if (!g_ok || !SD.exists(path)) return 0;
  if (g_log && !strcmp(g_logPath, path)) g_log.flush();  // o registo aberto também conta
  File f = SD.open(path, FILE_READ);
  if (!f) return 0;
  static char line[256];
  size_t n = 0, o = 0;
  while (f.available()) {
    const int c = f.read();
    if (c < 0) break;
    if (c == '\n' || o + 1 >= sizeof(line)) {
      line[o] = 0;
      o = 0;
      n++;
      if (!fn(line, ctx)) break;
    } else if (c != '\r') {
      line[o++] = char(c);
    }
  }
  if (o) {
    line[o] = 0;
    n++;
    fn(line, ctx);
  }
  f.close();
  return n;
}

static File g_out;
static char g_outPath[64] = "";

bool storage::writeBegin(const char* path) {
  if (!g_ok) return false;
  if (g_out) g_out.close();
  snprintf(g_outPath, sizeof(g_outPath), "%s", path);
  char tmp[72];
  snprintf(tmp, sizeof(tmp), "%s.new", path);
  g_out = SD.open(tmp, FILE_WRITE);
  return bool(g_out);
}

bool storage::writeChunk(const void* data, size_t len) {
  rxpump::run();  // gravar muito demora: o rádio não pode ficar à espera
  return g_out && g_out.write((const uint8_t*)data, len) == len;
}

bool storage::writeEnd(bool commit) {
  if (!g_out) return false;
  g_out.close();
  char tmp[72];
  snprintf(tmp, sizeof(tmp), "%s.new", g_outPath);
  if (!commit) {
    SD.remove(tmp);
    return false;
  }
  SD.remove(g_outPath);
  return SD.rename(tmp, g_outPath);
}

static File g_in;

bool storage::readBegin(const char* path) {
  if (!g_ok || !SD.exists(path)) return false;
  if (g_in) g_in.close();
  g_in = SD.open(path, FILE_READ);
  return bool(g_in);
}

size_t storage::readChunk(void* data, size_t len) { return g_in ? g_in.read((uint8_t*)data, len) : 0; }

void storage::readEnd() {
  if (g_in) g_in.close();
}
