#include "mapper/cov.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace cov {

const char* netName(uint8_t n) { return n == NET_MC ? "MeshCore" : "M-Powered"; }
const char* netShort(uint8_t n) { return n == NET_MC ? "MC" : "MP"; }

uint8_t snrLevel(float snr) {
  if (snr >= 5) return 0;
  if (snr >= 0) return 1;
  if (snr >= -10) return 2;
  return 3;
}

// ── CSV ──────────────────────────────────────────────────────────────────────
const char* const CSV_HEADER = "epoch,net,kind,lat,lon,from,name,snr,rssi,hops,snr_up";
static const char* const KIND_NAMES[] = {"heard", "probe_ok", "probe_fail"};

size_t toCsv(const Sample& s, char* out, size_t cap) {
  char name[40];
  size_t o = 0;
  name[o++] = '"';
  for (const char* p = s.name; *p && o + 3 < sizeof(name); p++) {
    if (*p == '"') name[o++] = '"';
    name[o++] = (*p == '\n' || *p == '\r') ? ' ' : *p;
  }
  name[o++] = '"';
  name[o] = 0;
  char up[12] = "";
  if (s.hasUp) snprintf(up, sizeof(up), "%.2f", s.snrUp);
  int n = snprintf(out, cap, "%lu,%s,%s,%.7f,%.7f,%08lx,%s,%.2f,%d,%d,%s", (unsigned long)s.epoch, netShort(s.net),
                   KIND_NAMES[s.kind < 3 ? s.kind : 0], s.lat(), s.lon(), (unsigned long)s.from, name,
                   s.kind == K_PROBE_FAIL ? 0.0 : double(s.snr), s.rssi, s.hops, up);
  return n < 0 ? 0 : size_t(n) < cap ? size_t(n) : cap - 1;
}

// Campo seguinte (com aspas à maneira do CSV). Devolve o fim ou nullptr.
static const char* field(const char* p, char* out, size_t cap) {
  size_t o = 0;
  if (*p == '"') {
    p++;
    while (*p) {
      if (*p == '"' && p[1] == '"') { if (o + 1 < cap) out[o++] = '"'; p += 2; continue; }
      if (*p == '"') { p++; break; }
      if (o + 1 < cap) out[o++] = *p;
      p++;
    }
  } else {
    while (*p && *p != ',' && *p != '\r' && *p != '\n') {
      if (o + 1 < cap) out[o++] = *p;
      p++;
    }
  }
  out[o] = 0;
  if (*p == ',') return p + 1;
  return p;
}

bool fromCsv(const char* line, Sample& s) {
  char f[11][40];
  const char* p = line;
  for (int i = 0; i < 11; i++) {
    if (!*p && i < 10) return false;
    p = field(p, f[i], sizeof(f[i]));
  }
  if (!(f[0][0] >= '0' && f[0][0] <= '9')) return false;  // cabeçalho
  s = Sample();
  s.epoch = uint32_t(strtoul(f[0], nullptr, 10));
  if (!strcmp(f[1], "MC")) s.net = NET_MC;
  else if (!strcmp(f[1], "MP") || !strcmp(f[1], "MT")) s.net = NET_MT;  // MT: registos antigos
  else return false;
  s.kind = K_HEARD;
  for (uint8_t k = 0; k < 3; k++)
    if (!strcmp(f[2], KIND_NAMES[k])) s.kind = k;
  const double lat = atof(f[3]), lon = atof(f[4]);
  if (lat < -90 || lat > 90 || lon < -180 || lon > 180 || (lat == 0 && lon == 0)) return false;
  s.latE7 = int32_t(lround(lat * 1e7));
  s.lonE7 = int32_t(lround(lon * 1e7));
  s.from = uint32_t(strtoul(f[5], nullptr, 16));
  snprintf(s.name, sizeof(s.name), "%s", f[6]);
  s.snr = float(atof(f[7]));
  s.rssi = int16_t(atoi(f[8]));
  s.hops = int8_t(atoi(f[9]));
  s.hasUp = f[10][0] != 0;
  s.snrUp = s.hasUp ? float(atof(f[10])) : 0;
  return true;
}

// ── KML ──────────────────────────────────────────────────────────────────────
// Cores KML são aabbggrr.
static const char* const KML_COLORS[] = {"ff4fd86a", "ff3cc8f5", "ff2c8cff", "ff4c4cff"};

size_t kmlHeader(char* out, size_t cap, const char* title) {
  int n = snprintf(out, cap,
                   "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                   "<kml xmlns=\"http://www.opengis.net/kml/2.2\"><Document><name>%s</name>\n",
                   title);
  for (int i = 0; i < 4 && n >= 0 && size_t(n) < cap; i++)
    n += snprintf(out + n, cap - size_t(n),
                  "<Style id=\"s%d\"><IconStyle><color>%s</color><scale>0.6</scale><Icon><href>"
                  "http://maps.google.com/mapfiles/kml/shapes/shaded_dot.png</href></Icon></IconStyle></Style>\n",
                  i, KML_COLORS[i]);
  if (n >= 0 && size_t(n) < cap)
    n += snprintf(out + n, cap - size_t(n),
                  "<Style id=\"fail\"><IconStyle><color>ff808080</color><scale>0.5</scale><Icon><href>"
                  "http://maps.google.com/mapfiles/kml/shapes/forbidden.png</href></Icon></IconStyle></Style>\n");
  return n < 0 ? 0 : size_t(n) < cap ? size_t(n) : cap - 1;
}

static void xmlText(const char* in, char* out, size_t cap) {
  size_t o = 0;
  for (; *in && o + 7 < cap; in++) {
    const char* r = nullptr;
    if (*in == '&') r = "&amp;";
    else if (*in == '<') r = "&lt;";
    else if (*in == '>') r = "&gt;";
    if (r) { while (*r) out[o++] = *r++; }
    else out[o++] = *in;
  }
  out[o] = 0;
}

size_t kmlPlacemark(const Sample& s, char* out, size_t cap, bool en) {
  char name[48], desc[96];
  xmlText(s.name[0] ? s.name : "?", name, sizeof(name));
  const char* style;
  char st[8];
  if (s.kind == K_PROBE_FAIL) {
    style = "fail";
    snprintf(desc, sizeof(desc), en ? "%s: probe, no reply" : "%s: sonda sem resposta", netName(s.net));
  } else {
    snprintf(st, sizeof(st), "s%u", snrLevel(s.hasUp && s.snrUp < s.snr ? s.snrUp : s.snr));
    style = st;
    if (s.kind == K_PROBE_OK)
      snprintf(desc, sizeof(desc), en ? "%s probe: back %.1f dB, out %.1f dB, %d hops" : "%s sonda: volta %.1f dB, ida %.1f dB, %d saltos",
               netName(s.net), s.snr, s.snrUp,
               s.hops);
    else
      snprintf(desc, sizeof(desc), en ? "%s: heard %.1f dB / %d dBm, %d hops" : "%s: ouvido %.1f dB / %d dBm, %d saltos",
               netName(s.net), s.snr, s.rssi, s.hops);
  }
  int n = snprintf(out, cap,
                   "<Placemark><name>%s</name><description>%s</description><styleUrl>#%s</styleUrl>"
                   "<Point><coordinates>%.7f,%.7f</coordinates></Point></Placemark>\n",
                   name, desc, style, s.lon(), s.lat());
  return n < 0 ? 0 : size_t(n) < cap ? size_t(n) : cap - 1;
}

size_t kmlFooter(char* out, size_t cap) {
  int n = snprintf(out, cap, "</Document></kml>\n");
  return n < 0 ? 0 : size_t(n);
}

// ── memória ──────────────────────────────────────────────────────────────────
void Store::add(const Sample& s) {
  buf_[head_] = s;
  head_ = (head_ + 1) % cap_;
  if (n_ < cap_) n_++;
  Stats& st = stats_[s.net < NET_COUNT ? s.net : 0];
  if (s.kind == K_HEARD) st.heard++;
  else if (s.kind == K_PROBE_OK) st.ok++;
  else st.fail++;
  if (s.kind != K_PROBE_FAIL && s.snr > st.bestSnr) st.bestSnr = s.snr;
  st.lastMs = s.ms;
  version_++;
}

const Sample& Store::at(size_t i) const { return buf_[(head_ + cap_ - 1 - i) % cap_]; }

void Store::clear() {
  head_ = n_ = 0;
  for (auto& s : stats_) s = Stats();
  version_++;
}

// ── sondas ───────────────────────────────────────────────────────────────────
double distanceM(double lat1, double lon1, double lat2, double lon2) {
  const double R = 6371000.0, k = M_PI / 180.0;
  const double dlat = (lat2 - lat1) * k, dlon = (lon2 - lon1) * k;
  const double a = sin(dlat / 2) * sin(dlat / 2) + cos(lat1 * k) * cos(lat2 * k) * sin(dlon / 2) * sin(dlon / 2);
  return 2 * R * atan2(sqrt(a), sqrt(1 - a));
}

bool ProbeClock::due(uint32_t nowMs, bool fix, double lat, double lon, const ProbePlan& p) const {
  if (!have_) return true;
  const uint32_t el = nowMs - ms_;
  if (el < uint32_t(p.minGapS) * 1000) return false;
  if (p.everyS && el >= uint32_t(p.everyS) * 1000) return true;
  if (p.everyM && fix && haveFix_ && distanceM(lat_, lon_, lat, lon) >= p.everyM) return true;
  return false;
}

void ProbeClock::mark(uint32_t nowMs, bool fix, double lat, double lon) {
  have_ = true;
  ms_ = nowMs;
  haveFix_ = fix;
  if (fix) {
    lat_ = lat;
    lon_ = lon;
  }
}

}  // namespace cov
