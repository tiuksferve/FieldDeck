#include "hw/storage.h"

#include <Arduino.h>
#include <SD.h>
#include <SPI.h>

#include "app/appinfo.h"
#include "board.h"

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
  bool ok = f.write(data, len) == len;
  f.close();
  if (!ok) return false;
  SD.remove(path);
  return SD.rename(tmp, path);
}
