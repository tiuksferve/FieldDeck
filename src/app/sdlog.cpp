#include "app/sdlog.h"

#include <stdio.h>

#include "app/appinfo.h"
#include "app/config.h"
#include "app/platform.h"
#include "hw/storage.h"

// Texto entre aspas, com as aspas duplicadas e sem quebras de linha.
static size_t csvText(char* out, size_t cap, const char* s) {
  size_t o = 0;
  if (o + 1 < cap) out[o++] = '"';
  for (; *s && o + 3 < cap; s++) {
    if (*s == '"') { out[o++] = '"'; out[o++] = '"'; }
    else if (*s == '\n' || *s == '\r') out[o++] = ' ';
    else out[o++] = *s;
  }
  if (o + 1 < cap) out[o++] = '"';
  out[o] = 0;
  return o;
}

void sdlog::packet(const PacketLog& p) {
  if (!config::get().sdLog) return;
  char line[320];
  int n = snprintf(line, sizeof(line), "%u,%u,%s,!%08x,!%08x,%08x,%d,%d,%.2f,%d,%d,%u,%u,%02x,%u,%d,%d,%d,",
                   unsigned(p.epoch), unsigned(p.ms), p.tx ? "tx" : "rx", unsigned(p.from), unsigned(p.to), unsigned(p.id),
                   p.port == 0xFFFF ? -1 : int(p.port), p.channel, p.snr, p.rssi, p.hops, p.hopLimit, p.hopStart,
                   p.relayNode, p.len, p.viaMqtt, p.duplicate, p.wantAck);
  if (n < 0 || n >= int(sizeof(line))) return;
  csvText(line + n, sizeof(line) - n, p.summary);
  storage::appendLine(MD_SD_DIR "/packets.csv",
                      "epoch,uptime_ms,dir,from,to,id,port,channel,snr,rssi,hops,hop_limit,hop_start,relay,len,mqtt,dup,"
                      "want_ack,summary",
                      line);
}

void sdlog::bluetooth(const char* text) {
  char line[160];
  const int n = snprintf(line, sizeof(line), "%u,%u,", unsigned(platform::epoch()), unsigned(platform::millis32()));
  csvText(line + n, sizeof(line) - n, text);
  storage::appendLine(MD_SD_DIR "/bluetooth.csv", "epoch,uptime_ms,event", line);
}

void sdlog::message(const Message& m, const char* fromLabel) {
  if (!config::get().sdLog) return;
  char line[600];
  int n = snprintf(line, sizeof(line), "%u,%08x,!%08x,", unsigned(m.epoch), unsigned(m.id), unsigned(m.from));
  n += csvText(line + n, sizeof(line) - n, fromLabel);
  n += snprintf(line + n, sizeof(line) - n, ",!%08x,%d,%d,%.2f,%d,%d,", unsigned(m.to), m.channel, m.isDm, m.snr, m.rssi,
                m.hops);
  csvText(line + n, sizeof(line) - n, m.text);
  storage::appendLine(MD_SD_DIR "/messages.csv", "epoch,id,from,from_name,to,channel,dm,snr,rssi,hops,text", line);
}
