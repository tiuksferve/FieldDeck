#include "ham/solar.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

namespace solar {
namespace {

// Texto entre <tag> e </tag> (o primeiro), sem espaços nas pontas.
bool tagText(const char* xml, const char* end, const char* tag, char* out, size_t cap) {
  char open[40], close[40];
  snprintf(open, sizeof(open), "<%s>", tag);
  snprintf(close, sizeof(close), "</%s>", tag);
  const char* a = strstr(xml, open);
  if (!a || a >= end) return false;
  a += strlen(open);
  const char* b = strstr(a, close);
  if (!b || b > end) return false;
  while (a < b && (*a == ' ' || *a == '\n' || *a == '\r' || *a == '\t')) a++;
  while (b > a && (b[-1] == ' ' || b[-1] == '\n' || b[-1] == '\r' || b[-1] == '\t')) b--;
  size_t n = size_t(b - a);
  if (n >= cap) n = cap - 1;
  memcpy(out, a, n);
  out[n] = 0;
  return true;
}

Cond cond(const char* v) {
  if (!strcasecmp(v, "Good")) return C_GOOD;
  if (!strcasecmp(v, "Fair")) return C_FAIR;
  if (!strcasecmp(v, "Poor")) return C_POOR;
  return C_UNKNOWN;
}

// <band name="80m-40m" time="day">Good</band> e <phenomenon name=… location=…>Band Closed</phenomenon>
void attrs(const char* xml, const char* end, Data& d) {
  for (const char* p = strstr(xml, "<band "); p && p < end; p = strstr(p + 1, "<band ")) {
    const char* gt = strchr(p, '>');
    const char* lt = gt ? strchr(gt, '<') : nullptr;
    if (!gt || !lt) break;
    char head[96], val[24];
    size_t n = size_t(gt - p);
    if (n >= sizeof(head)) n = sizeof(head) - 1;
    memcpy(head, p, n);
    head[n] = 0;
    n = size_t(lt - gt - 1);
    if (n >= sizeof(val)) n = sizeof(val) - 1;
    memcpy(val, gt + 1, n);
    val[n] = 0;
    for (int i = 0; i < 4; i++) {
      char key[32];
      snprintf(key, sizeof(key), "\"%s\"", BAND_GROUPS[i]);
      if (!strstr(head, key)) continue;
      if (strstr(head, "\"day\"")) d.day[i] = cond(val);
      else if (strstr(head, "\"night\"")) d.night[i] = cond(val);
    }
  }
  for (const char* p = strstr(xml, "<phenomenon "); p && p < end; p = strstr(p + 1, "<phenomenon ")) {
    const char* gt = strchr(p, '>');
    const char* lt = gt ? strchr(gt, '<') : nullptr;
    if (!gt || !lt) break;
    char head[128], val[32];
    size_t n = size_t(gt - p);
    if (n >= sizeof(head)) n = sizeof(head) - 1;
    memcpy(head, p, n);
    head[n] = 0;
    n = size_t(lt - gt - 1);
    if (n >= sizeof(val)) n = sizeof(val) - 1;
    memcpy(val, gt + 1, n);
    val[n] = 0;
    const bool open = strcasecmp(val, "Band Closed") != 0 && val[0];
    if (strstr(head, "vhf-aurora")) d.aurora = open;
    else if (strstr(head, "\"europe_6m\"")) d.es6m = open;
    else if (strstr(head, "\"europe_4m\"")) d.es4m = open;
    else if (strstr(head, "\"europe\"")) d.esEurope = open;
    else if (strstr(head, "\"europe_2m\"") || strstr(head, "\"europe_2m")) d.es2m = open;
  }
}

}  // namespace

const char* const BAND_GROUPS[4] = {"80m-40m", "30m-20m", "17m-15m", "12m-10m"};

bool parse(const char* xml, size_t len, Data& d) {
  d = Data();
  if (!xml || !len) return false;
  const char* end = xml + len;
  if (!strstr(xml, "<solardata>")) return false;
  char v[48];
  if (tagText(xml, end, "updated", v, sizeof(v))) snprintf(d.updated, sizeof(d.updated), "%.31s", v);
  if (tagText(xml, end, "solarflux", v, sizeof(v))) d.sfi = atoi(v);
  if (tagText(xml, end, "aindex", v, sizeof(v))) d.a = atoi(v);
  if (tagText(xml, end, "kindex", v, sizeof(v))) d.k = atoi(v);
  if (tagText(xml, end, "sunspots", v, sizeof(v))) d.sunspots = atoi(v);
  if (tagText(xml, end, "xray", v, sizeof(v))) snprintf(d.xray, sizeof(d.xray), "%.7s", v);
  if (tagText(xml, end, "solarwind", v, sizeof(v))) d.solarWind = float(atof(v));
  if (tagText(xml, end, "magneticfield", v, sizeof(v))) d.bz = float(atof(v));
  attrs(xml, end, d);
  d.valid = d.sfi > 0;
  return d.valid;
}

}  // namespace solar
