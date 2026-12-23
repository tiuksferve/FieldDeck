#include "ham/logbook.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include "ham/bands.h"

namespace hamlog {
namespace {

const ModeDef MODES[] = {
    {"SSB", "SSB", nullptr, "PH", "59"},       {"CW", "CW", nullptr, "CW", "599"},
    {"FM", "FM", nullptr, "FM", "59"},         {"AM", "AM", nullptr, "PH", "59"},
    {"FT8", "FT8", nullptr, "DG", "-10"},      {"FT4", "MFSK", "FT4", "DG", "-10"},
    {"RTTY", "RTTY", nullptr, "RY", "599"},    {"PSK31", "PSK", "PSK31", "DG", "599"},
    {"SSTV", "SSTV", nullptr, "DG", "595"},    {"DSTAR", "DIGITALVOICE", "DSTAR", "DG", "59"},
    {"DMR", "DIGITALVOICE", "DMR", "DG", "59"}, {"C4FM", "DIGITALVOICE", "C4FM", "DG", "59"},
    {"FREEDV", "DIGITALVOICE", "FREEDV", "DG", "59"}, {"JT65", "JT65", nullptr, "DG", "-10"},
    {"Q65", "MFSK", "Q65", "DG", "-10"},       {"MSK144", "MSK144", nullptr, "DG", "26"},
    {"PKT", "PKT", nullptr, "DG", "59"},
};

void copy(char* dst, size_t cap, const char* src, size_t n) {
  if (n >= cap) n = cap - 1;
  memcpy(dst, src, n);
  dst[n] = 0;
}

void utcParts(uint32_t epoch, struct tm& t) {
  time_t tt = time_t(epoch);
  gmtime_r(&tt, &t);
}

// Dias desde 1970 (sem fuso), para ler QSO_DATE/TIME_ON.
uint32_t makeEpoch(int y, int mo, int d, int h, int mi, int s) {
  // algoritmo de Howard Hinnant (days_from_civil)
  y -= mo <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = unsigned(y - era * 400);
  const unsigned doy = (153 * unsigned(mo + (mo > 2 ? -3 : 9)) + 2) / 5 + unsigned(d) - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  const long days = long(era) * 146097 + long(doe) - 719468;
  return uint32_t(days * 86400L + h * 3600L + mi * 60L + s);
}

size_t put(char* out, size_t cap, size_t at, const char* name, const char* v) {
  if (!v || !v[0] || at >= cap) return at;
  const int n = snprintf(out + at, cap - at, "<%s:%u>%s ", name, unsigned(strlen(v)), v);
  if (n < 0) return at;
  return at + size_t(n) < cap ? at + size_t(n) : cap - 1;
}

bool isSota(const char* ref) { return strchr(ref, '/') != nullptr; }

}  // namespace

int modeCount() { return int(sizeof(MODES) / sizeof(MODES[0])); }
const ModeDef& modeAt(int i) { return MODES[i]; }
const ModeDef* modeByName(const char* name) {
  for (const ModeDef& m : MODES)
    if (!strcasecmp(m.name, name)) return &m;
  return nullptr;
}
int modeIndex(const char* name) {
  for (int i = 0; i < modeCount(); i++)
    if (!strcasecmp(MODES[i].name, name)) return i;
  return -1;
}

void upper(char* s) {
  for (; *s; s++) *s = char(toupper((unsigned char)*s));
}

// Indicativo plausível: letras e algarismos (com "/"), pelo menos um de cada.
bool validCall(const char* s) {
  int letters = 0, digits = 0, n = 0;
  for (; *s; s++, n++) {
    if (isalpha((unsigned char)*s)) letters++;
    else if (isdigit((unsigned char)*s)) digits++;
    else if (*s != '/') return false;
  }
  return n >= 3 && n <= 13 && letters && digits;
}

// ── Log ─────────────────────────────────────────────────────────────────────
bool Log::add(const Qso& q) {
  if (n_ >= cap_) return false;
  q_[n_++] = q;
  version_++;
  return true;
}

void Log::remove(int i) {
  if (i < 0 || i >= n_) return;
  memmove(&q_[i], &q_[i + 1], sizeof(Qso) * size_t(n_ - i - 1));
  n_--;
  version_++;
}

Log::Dupe Log::check(const char* call, double mhz, const char* mode, uint32_t since) const {
  Dupe d;
  if (!call || !call[0]) return d;
  const bands::Band* b = bands::byFreq(mhz);
  for (int i = 0; i < n_; i++) {
    const Qso& q = q_[i];
    if (strcasecmp(q.call, call)) continue;
    d.times++;
    d.last = i;
    if (q.epoch >= since && !strcasecmp(q.mode, mode) && bands::byFreq(q.freqMHz) == b) d.sameBandMode = true;
  }
  return d;
}

int Log::pendingQrz() const {
  int n = 0;
  for (int i = 0; i < n_; i++)
    if (!(q_[i].flags & F_QRZ)) n++;
  return n;
}

int Log::countSince(uint32_t since) const {
  int n = 0;
  for (int i = 0; i < n_; i++)
    if (q_[i].epoch >= since) n++;
  return n;
}

// ── ADIF ────────────────────────────────────────────────────────────────────
size_t adifHeader(char* out, size_t cap, const char* version) {
  const int n = snprintf(out, cap,
                         "FieldDeck Radio - registo de QSOs\n<ADIF_VER:5>3.1.4 <PROGRAMID:15>FieldDeck Radio <PROGRAMVERSION:%u>%s <EOH>",
                         unsigned(strlen(version)), version);
  return n < 0 ? 0 : size_t(n) < cap ? size_t(n) : cap - 1;
}

size_t adifRecord(const Qso& q, const Station& st, char* out, size_t cap) {
  if (!cap) return 0;
  out[0] = 0;
  char v[32];
  struct tm t;
  utcParts(q.epoch, t);
  size_t at = 0;
  at = put(out, cap, at, "CALL", q.call);
  strftime(v, sizeof(v), "%Y%m%d", &t);
  at = put(out, cap, at, "QSO_DATE", v);
  strftime(v, sizeof(v), "%H%M%S", &t);
  at = put(out, cap, at, "TIME_ON", v);
  const bands::Band* b = bands::byFreq(q.freqMHz);
  if (b) at = put(out, cap, at, "BAND", b->adif);
  snprintf(v, sizeof(v), "%.6f", q.freqMHz);
  at = put(out, cap, at, "FREQ", v);
  if (q.rxMHz > 0 && q.rxMHz != q.freqMHz) {
    snprintf(v, sizeof(v), "%.6f", q.rxMHz);
    at = put(out, cap, at, "FREQ_RX", v);
    const bands::Band* br = bands::byFreq(q.rxMHz);
    if (br) at = put(out, cap, at, "BAND_RX", br->adif);
  }
  const ModeDef* m = modeByName(q.mode);
  if (m) {
    at = put(out, cap, at, "MODE", m->adif);
    if (m->sub) at = put(out, cap, at, "SUBMODE", m->sub);
    else if (!strcmp(m->name, "SSB"))  // LSB abaixo de 10 MHz (excepto 60 m)
      at = put(out, cap, at, "SUBMODE", q.freqMHz < 10 && !(q.freqMHz > 5 && q.freqMHz < 5.5) ? "LSB" : "USB");
  } else {
    at = put(out, cap, at, "MODE", q.mode);
  }
  at = put(out, cap, at, "RST_SENT", q.rstS);
  at = put(out, cap, at, "RST_RCVD", q.rstR);
  at = put(out, cap, at, "STX_STRING", q.stx);
  at = put(out, cap, at, "SRX_STRING", q.srx);
  at = put(out, cap, at, "NAME", q.name);
  at = put(out, cap, at, "GRIDSQUARE", q.grid);
  if (q.ref[0]) at = put(out, cap, at, isSota(q.ref) ? "SOTA_REF" : "POTA_REF", q.ref);
  if (q.sat[0]) {
    at = put(out, cap, at, "PROP_MODE", "SAT");
    at = put(out, cap, at, "SAT_NAME", q.sat);
  }
  at = put(out, cap, at, "COMMENT", q.note);
  at = put(out, cap, at, "STATION_CALLSIGN", st.call);
  at = put(out, cap, at, "MY_GRIDSQUARE", q.myGrid);
  if (st.myRef && st.myRef[0]) at = put(out, cap, at, isSota(st.myRef) ? "MY_SOTA_REF" : "MY_POTA_REF", st.myRef);
  if (q.powerW) {
    snprintf(v, sizeof(v), "%u", q.powerW);
    at = put(out, cap, at, "TX_PWR", v);
  }
  at = put(out, cap, at, "QRZCOM_QSO_UPLOAD_STATUS", (q.flags & F_QRZ) ? "Y" : "N");
  if (at + 6 < cap) {
    memcpy(out + at, "<EOR>", 6);
    at += 5;
  }
  return at;
}

void AdifReader::field() {
  const char* n = name_;
  const char* v = val_;
  Qso& q = cur_;
  if (!strcasecmp(n, "CALL")) { copy(q.call, sizeof(q.call), v, strlen(v)); upper(q.call); }
  else if (!strcasecmp(n, "QSO_DATE") && strlen(v) >= 8) {
    char b[5];
    memcpy(b, v, 4); b[4] = 0; const int yy = atoi(b);
    memcpy(b, v + 4, 2); b[2] = 0; const int mo = atoi(b);
    memcpy(b, v + 6, 2); b[2] = 0; const int d = atoi(b);
    q.epoch = makeEpoch(yy, mo, d, 0, 0, 0) + q.epoch % 86400;
  } else if (!strcasecmp(n, "TIME_ON") && strlen(v) >= 4) {
    char b[3] = {v[0], v[1], 0};
    const int h = atoi(b);
    b[0] = v[2]; b[1] = v[3];
    const int mi = atoi(b);
    int s = 0;
    if (strlen(v) >= 6) { b[0] = v[4]; b[1] = v[5]; s = atoi(b); }
    q.epoch = q.epoch - q.epoch % 86400 + uint32_t(h * 3600 + mi * 60 + s);
  }
  else if (!strcasecmp(n, "FREQ")) q.freqMHz = atof(v);
  else if (!strcasecmp(n, "FREQ_RX")) q.rxMHz = atof(v);
  else if (!strcasecmp(n, "MODE")) copy(adifMode_, sizeof(adifMode_), v, strlen(v));
  else if (!strcasecmp(n, "SUBMODE")) copy(sub_, sizeof(sub_), v, strlen(v));
  else if (!strcasecmp(n, "RST_SENT")) copy(q.rstS, sizeof(q.rstS), v, strlen(v));
  else if (!strcasecmp(n, "RST_RCVD")) copy(q.rstR, sizeof(q.rstR), v, strlen(v));
  else if (!strcasecmp(n, "STX_STRING") || (!strcasecmp(n, "STX") && !q.stx[0])) copy(q.stx, sizeof(q.stx), v, strlen(v));
  else if (!strcasecmp(n, "SRX_STRING") || (!strcasecmp(n, "SRX") && !q.srx[0])) copy(q.srx, sizeof(q.srx), v, strlen(v));
  else if (!strcasecmp(n, "NAME")) copy(q.name, sizeof(q.name), v, strlen(v));
  else if (!strcasecmp(n, "GRIDSQUARE")) copy(q.grid, sizeof(q.grid), v, strlen(v));
  else if (!strcasecmp(n, "POTA_REF") || !strcasecmp(n, "SOTA_REF")) copy(q.ref, sizeof(q.ref), v, strlen(v));
  else if (!strcasecmp(n, "SAT_NAME")) copy(q.sat, sizeof(q.sat), v, strlen(v));
  else if (!strcasecmp(n, "COMMENT")) copy(q.note, sizeof(q.note), v, strlen(v));
  else if (!strcasecmp(n, "MY_GRIDSQUARE")) copy(q.myGrid, sizeof(q.myGrid), v, strlen(v));
  else if (!strcasecmp(n, "TX_PWR")) q.powerW = uint16_t(atof(v));
  else if (!strcasecmp(n, "QRZCOM_QSO_UPLOAD_STATUS")) {
    if (v[0] == 'Y' || v[0] == 'y') q.flags |= F_QRZ;
  }
}

void AdifReader::feed(const char* data, size_t n) {
  for (size_t i = 0; i < n; i++) {
    const char c = data[i];
    switch (st_) {
      case S_TEXT:
        if (c == '<') { st_ = S_TAG; tagLen_ = 0; }
        break;
      case S_TAG:
        if (c == '>') {
          tag_[tagLen_] = 0;
          char* colon = strchr(tag_, ':');
          if (colon) *colon = 0;
          copy(name_, sizeof(name_), tag_, strlen(tag_));
          if (!strcasecmp(name_, "EOR")) {
            // fim do registo: o modo desta app a partir de MODE/SUBMODE
            Qso& q = cur_;
            const char* m = adifMode_;
            if (sub_[0] && strcasecmp(m, "SSB") && strcasecmp(m, "USB") && strcasecmp(m, "LSB")) m = sub_;
            if (!strcasecmp(m, "USB") || !strcasecmp(m, "LSB")) m = "SSB";
            copy(q.mode, sizeof(q.mode), m, strlen(m));
            upper(q.mode);
            const int k = modeIndex(q.mode);
            if (k >= 0) copy(q.mode, sizeof(q.mode), MODES[k].name, strlen(MODES[k].name));
            if (q.call[0] && onQso) onQso(q, ctx);
            records_++;
            cur_ = Qso();
            sub_[0] = adifMode_[0] = 0;
            st_ = S_TEXT;
          } else if (!strcasecmp(name_, "EOH")) {
            cur_ = Qso();
            sub_[0] = adifMode_[0] = 0;
            st_ = S_TEXT;
          } else if (colon) {
            need_ = atoi(colon + 1);
            got_ = 0;
            st_ = need_ > 0 ? S_VALUE : S_TEXT;
            if (!need_) { val_[0] = 0; field(); }
          } else {
            st_ = S_TEXT;
          }
        } else if (tagLen_ < int(sizeof(tag_)) - 1) {
          tag_[tagLen_++] = c;
        }
        break;
      case S_VALUE:
        if (got_ < int(sizeof(val_)) - 1) val_[got_] = c;
        got_++;
        if (got_ >= need_) {
          val_[got_ < int(sizeof(val_)) ? got_ : int(sizeof(val_)) - 1] = 0;
          field();
          st_ = S_TEXT;
        }
        break;
    }
  }
}

// ── Cabrillo ────────────────────────────────────────────────────────────────
const char* cabrilloCategoryMode(const Log& log, uint32_t since) {
  const char* cab = nullptr;
  bool mixed = false;
  for (int i = 0; i < log.count(); i++) {
    const Qso& q = log.at(i);
    if (q.epoch < since) continue;
    const ModeDef* m = modeByName(q.mode);
    const char* c = m ? m->cab : "DG";
    if (!cab) cab = c;
    else if (strcmp(cab, c)) mixed = true;
  }
  if (!cab || mixed) return "MIXED";
  if (!strcmp(cab, "PH")) return "SSB";
  if (!strcmp(cab, "RY")) return "RTTY";
  if (!strcmp(cab, "DG")) return "DIGI";
  return cab;  // CW, FM
}

size_t cabrilloHeader(const Contest& c, const char* mode, char* out, size_t cap) {
  const int n = snprintf(out, cap,
                         "START-OF-LOG: 3.0\n"
                         "CREATED-BY: FieldDeck Radio %s\n"
                         "CONTEST: %s\n"
                         "CALLSIGN: %s\n"
                         "CATEGORY-OPERATOR: SINGLE-OP\n"
                         "CATEGORY-ASSISTED: NON-ASSISTED\n"
                         "CATEGORY-BAND: ALL\n"
                         "CATEGORY-MODE: %s\n"
                         "CATEGORY-POWER: %s\n"
                         "CATEGORY-TRANSMITTER: ONE\n"
                         "GRID-LOCATOR: %s\n"
                         "CLAIMED-SCORE: \n"
                         "OPERATORS: %s\n",
                         c.version, c.name, c.call, mode, c.power, c.grid, c.call);
  return n < 0 ? 0 : size_t(n) < cap ? size_t(n) : cap - 1;
}

size_t cabrilloQso(const Qso& q, const char* myCall, char* out, size_t cap) {
  char f[12];
  const bands::Band* b = bands::byFreq(q.freqMHz);
  if (b && b->cabrillo) snprintf(f, sizeof(f), "%s", b->cabrillo);
  else snprintf(f, sizeof(f), "%ld", long(q.freqMHz * 1000 + 0.5));
  const ModeDef* m = modeByName(q.mode);
  struct tm t;
  utcParts(q.epoch, t);
  char d[12], hm[6];
  strftime(d, sizeof(d), "%Y-%m-%d", &t);
  strftime(hm, sizeof(hm), "%H%M", &t);
  const int n = snprintf(out, cap, "QSO: %5s %-2s %s %s %-13s %-3s %-6s %-13s %-3s %-6s\n", f, m ? m->cab : "DG", d, hm,
                         myCall, q.rstS[0] ? q.rstS : "-", q.stx[0] ? q.stx : "-", q.call, q.rstR[0] ? q.rstR : "-",
                         q.srx[0] ? q.srx : "-");
  return n < 0 ? 0 : size_t(n) < cap ? size_t(n) : cap - 1;
}

size_t cabrilloFooter(char* out, size_t cap) {
  const int n = snprintf(out, cap, "END-OF-LOG:\n");
  return n < 0 ? 0 : size_t(n);
}

}  // namespace hamlog
