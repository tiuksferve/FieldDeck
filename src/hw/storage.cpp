#include "hw/storage.h"

#include <Arduino.h>
#include <SD.h>
#include <SPI.h>

#include "app/config.h"
#include "board.h"

static bool g_ok = false;
static File g_packets;
static uint32_t g_lastFlush = 0;

bool storage::begin() {
  g_ok = SD.begin(PIN_SD_CS, SPI, 20000000);
  if (!g_ok) return false;
  if (!SD.exists("/meshdeck")) SD.mkdir("/meshdeck");
  return true;
}

bool storage::ok() { return g_ok; }

uint64_t storage::freeBytes() { return g_ok ? SD.totalBytes() - SD.usedBytes() : 0; }

static void csvText(File& f, const char* s) {
  f.print('"');
  for (; *s; s++) {
    if (*s == '"') f.print("\"\"");
    else if (*s == '\n' || *s == '\r') f.print(' ');
    else f.print(*s);
  }
  f.print('"');
}

void storage::logPacket(const PacketLog& p) {
  if (!g_ok || !config::get().sdLog) return;
  if (!g_packets) {
    bool fresh = !SD.exists("/meshdeck/packets.csv");
    g_packets = SD.open("/meshdeck/packets.csv", FILE_APPEND);
    if (!g_packets) return;
    if (fresh) g_packets.println("epoch,uptime_ms,dir,from,to,id,port,channel,snr,rssi,hops,hop_limit,hop_start,relay,len,mqtt,dup,want_ack,summary");
  }
  char line[160];
  snprintf(line, sizeof(line), "%u,%u,%s,!%08x,!%08x,%08x,%d,%d,%.2f,%d,%d,%u,%u,%02x,%u,%d,%d,%d,", unsigned(p.epoch),
           unsigned(p.ms), p.tx ? "tx" : "rx", unsigned(p.from), unsigned(p.to), unsigned(p.id),
           p.port == 0xFFFF ? -1 : int(p.port), p.channel, p.snr, p.rssi, p.hops, p.hopLimit, p.hopStart, p.relayNode,
           p.len, p.viaMqtt, p.duplicate, p.wantAck);
  g_packets.print(line);
  csvText(g_packets, p.summary);
  g_packets.println();
  if (millis() - g_lastFlush > 10000) {
    g_packets.flush();
    g_lastFlush = millis();
  }
}

void storage::logMessage(const Message& m, const char* fromLabel) {
  if (!g_ok || !config::get().sdLog) return;
  bool fresh = !SD.exists("/meshdeck/messages.csv");
  File f = SD.open("/meshdeck/messages.csv", FILE_APPEND);
  if (!f) return;
  if (fresh) f.println("epoch,id,from,from_name,to,channel,dm,snr,rssi,hops,text");
  char line[96];
  snprintf(line, sizeof(line), "%u,%08x,!%08x,", unsigned(m.epoch), unsigned(m.id), unsigned(m.from));
  f.print(line);
  csvText(f, fromLabel);
  snprintf(line, sizeof(line), ",!%08x,%d,%d,%.2f,%d,%d,", unsigned(m.to), m.channel, m.isDm, m.snr, m.rssi, m.hops);
  f.print(line);
  csvText(f, m.text);
  f.println();
  f.close();
}

void storage::flush() {
  if (g_packets) g_packets.close();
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
