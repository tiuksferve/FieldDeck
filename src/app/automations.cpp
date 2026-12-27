#include "app/automations.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

namespace autom {

static const char* const SEP = " \xC2\xB7 ";  // " · "

struct BuiltinDef {
  const char* labelPt;
  const char* labelEn;
  const char* words[6];
  bool requiresDist, requiresPos;
  const char* tplPt;
  const char* tplEn;
  const char* missingPt;
  const char* missingEn;
};

// Modelos iguais aos do MeshDeckWeb (i18n.py, auto_tpl_*).
static const BuiltinDef BUILTINS[AUTO_BUILTINS] = {
    {"ping", "ping", {"ping"}, false, false,
     "\xF0\x9F\x8F\x93 pong $short \xC2\xB7 $hops \xC2\xB7 $signal \xC2\xB7 $via",
     "\xF0\x9F\x8F\x93 pong $short \xC2\xB7 $hops \xC2\xB7 $signal \xC2\xB7 $via", nullptr, nullptr},
    {"ajuda", "help", {"ajuda", "help", "comandos", "commands", "?"}, false, false,
     "\xF0\x9F\xA4\x96 Comandos: $commands", "\xF0\x9F\xA4\x96 Commands: $commands", nullptr, nullptr},
    {"info", "info", {"info", "status", "estado"}, false, false,
     "\xE2\x84\xB9\xEF\xB8\x8F $my_name \xC2\xB7 $uptime \xC2\xB7 $battery \xC2\xB7 $chutil \xC2\xB7 $airtx",
     "\xE2\x84\xB9\xEF\xB8\x8F $my_name \xC2\xB7 $uptime \xC2\xB7 $battery \xC2\xB7 $chutil \xC2\xB7 $airtx",
     nullptr, nullptr},
    {"sinal", "signal", {"sinal", "signal", "snr"}, false, false, "\xF0\x9F\x93\xB6 $short: $heard",
     "\xF0\x9F\x93\xB6 $short: $heard", nullptr, nullptr},
    {"nos", "nodes", {"nos", "nodes"}, false, false,
     "\xF0\x9F\x93\xA1 N\xC3\xB3s ouvidos: $nodes_1h na \xC3\xBAltima hora \xC2\xB7 $nodes_24h em 24 h \xC2\xB7 "
     "$direct directos",
     "\xF0\x9F\x93\xA1 Nodes heard: $nodes_1h in the last hour \xC2\xB7 $nodes_24h in 24 h \xC2\xB7 $direct direct",
     nullptr, nullptr},
    {"dist", "dist", {"dist", "distancia", "distance"}, true, false,
     "\xF0\x9F\x93\x8D Est\xC3\xA1s a $dist \xC2\xB7 rumo $bearing",
     "\xF0\x9F\x93\x8D You are $dist away \xC2\xB7 bearing $bearing",
     "\xF0\x9F\x93\x8D N\xC3\xA3o sei a dist\xC3\xA2ncia: falta a tua posi\xC3\xA7\xC3\xA3o ou a minha.",
     "\xF0\x9F\x93\x8D I can't tell the distance: your position or mine is missing."},
    {"pos", "pos", {"pos", "posicao", "position", "onde", "where"}, false, true,
     "\xF0\x9F\x93\x8D $my_short: $pos \xC2\xB7 $alt", "\xF0\x9F\x93\x8D $my_short: $pos \xC2\xB7 $alt",
     "\xF0\x9F\x93\x8D Este n\xC3\xB3 n\xC3\xA3o tem posi\xC3\xA7\xC3\xA3o.", "\xF0\x9F\x93\x8D This node has no position."},
    {"hora", "time", {"hora", "time"}, false, false, "\xF0\x9F\x95\x92 $date $time",
     "\xF0\x9F\x95\x92 $date $time", nullptr, nullptr},
};

const char* builtinLabel(int key, uint8_t lang) { return lang ? BUILTINS[key].labelEn : BUILTINS[key].labelPt; }
const char* defaultTemplate(int key, uint8_t lang) { return lang ? BUILTINS[key].tplEn : BUILTINS[key].tplPt; }

const char* outcomeLabel(Outcome o, uint8_t lang) {
  static const char* pt[] = {"enviada", "intervalo", "limite/min", "airtime", "s\xC3\xB3 favoritos", "MQTT"};
  static const char* en[] = {"sent", "cooldown", "limit/min", "airtime", "favourites only", "MQTT"};
  return (lang ? en : pt)[o];
}

// ── normalização ────────────────────────────────────────────────────────────
// Tira acentos dos caracteres latinos (UTF-8 de 2 bytes, U+00C0–U+017F).
static char foldLatin(uint32_t cp) {
  static const char* const map =
      // U+00C0 … U+00FF
      "AAAAAAACEEEEIIII" "DNOOOOO*OUUUUYTs" "aaaaaaaceeeeiiii" "dnooooo/ouuuuyty";
  if (cp >= 0xC0 && cp <= 0xFF) return map[cp - 0xC0];
  return 0;
}

bool normalize(const char* text, char* out, size_t cap) {
  // Corta espaços nas pontas, passa a minúsculas e tira acentos.
  char buf[64];
  size_t n = 0;
  const unsigned char* p = (const unsigned char*)text;
  while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
  while (*p && n < sizeof(buf) - 1) {
    uint32_t cp = *p;
    if (cp < 0x80) {
      buf[n++] = char(tolower(int(cp)));
      p++;
    } else if ((cp & 0xE0) == 0xC0 && p[1]) {
      cp = ((cp & 0x1F) << 6) | (p[1] & 0x3F);
      char f = foldLatin(cp);
      if (!f) { out[0] = 0; return false; }
      buf[n++] = char(tolower(f));
      p += 2;
    } else {
      out[0] = 0;  // emoji ou outro: não é um comando
      return false;
    }
  }
  if (*p) { out[0] = 0; return false; }
  while (n && (buf[n - 1] == ' ' || buf[n - 1] == '\t' || buf[n - 1] == '\n' || buf[n - 1] == '\r')) n--;
  buf[n] = 0;
  if (!strcmp(buf, "?")) {
    snprintf(out, cap, "?");
    return true;
  }
  char* s = buf;
  while (*s == '/' || *s == '!') s++;
  size_t len = strlen(s);
  while (len && (s[len - 1] == '?' || s[len - 1] == '!' || s[len - 1] == '.')) s[--len] = 0;
  if (len < 1 || len > 24) { out[0] = 0; return false; }
  for (size_t i = 0; i < len; i++) {
    char c = s[i];
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) { out[0] = 0; return false; }
  }
  snprintf(out, cap, "%s", s);
  return true;
}

void truncateUtf8(char* s, size_t maxBytes) {
  size_t n = strlen(s);
  if (n <= maxBytes) return;
  size_t cut = maxBytes - 3;
  while (cut && (uint8_t(s[cut]) & 0xC0) == 0x80) cut--;  // não partir um carácter
  while (cut && s[cut - 1] == ' ') cut--;
  memcpy(s + cut, "\xE2\x80\xA6", 4);  // "…"
}

// ── modelos ─────────────────────────────────────────────────────────────────
void render(const char* tpl, Lookup lookup, void* ctx, char* out, size_t cap) {
  char tmp[512];
  size_t o = 0;
  for (const char* p = tpl; *p && o < sizeof(tmp) - 1;) {
    // $nome (o teclado do T-Deck não tem chavetas): o nome vai até ao primeiro
    // carácter que não seja letra, algarismo ou "_"; desconhecido fica como está.
    if (*p == '$') {
      const char* e = p + 1;
      while ((*e >= 'a' && *e <= 'z') || (*e >= 'A' && *e <= 'Z') || (*e >= '0' && *e <= '9') || *e == '_') e++;
      if (e > p + 1 && e - p - 1 < 24) {
        char name[24];
        memcpy(name, p + 1, e - p - 1);
        name[e - p - 1] = 0;
        bool known = false;
        const char* v = lookup(name, ctx, &known);
        if (known) {
          if (v)
            for (; *v && o < sizeof(tmp) - 1; v++) tmp[o++] = *v;
          p = e;
          continue;
        }
      }
    }
    if (*p == '{') {
      const char* end = strchr(p, '}');
      if (end && end - p - 1 < 24) {
        char name[24];
        memcpy(name, p + 1, end - p - 1);
        name[end - p - 1] = 0;
        bool known = false;
        const char* v = lookup(name, ctx, &known);
        if (known) {
          if (v)
            for (; *v && o < sizeof(tmp) - 1; v++) tmp[o++] = *v;
          p = end + 1;
          continue;
        }
      }
    }
    tmp[o++] = *p++;
  }
  tmp[o] = 0;
  // Por linha: parte em " · ", tira os pedaços vazios e volta a juntar.
  size_t w = 0;
  out[0] = 0;
  char* line = tmp;
  bool firstLine = true;
  while (line) {
    char* nl = strchr(line, '\n');
    if (nl) *nl = 0;
    if (!firstLine && w + 1 < cap) out[w++] = '\n';
    firstLine = false;
    bool first = true;
    char* part = line;
    while (part) {
      char* sep = strstr(part, SEP);
      if (sep) *sep = 0;
      char* a = part;
      while (*a == ' ') a++;
      size_t len = strlen(a);
      while (len && a[len - 1] == ' ') len--;
      if (len) {
        if (!first) {
          for (const char* s = SEP; *s && w + 1 < cap; s++) out[w++] = *s;
        }
        for (size_t i = 0; i < len && w + 1 < cap; i++) out[w++] = a[i];
        first = false;
      }
      part = sep ? sep + strlen(SEP) : nullptr;
    }
    line = nl ? nl + 1 : nullptr;
  }
  out[w] = 0;
  // strip do conjunto
  while (w && (out[w - 1] == '\n' || out[w - 1] == ' ')) out[--w] = 0;
  size_t lead = 0;
  while (out[lead] == '\n' || out[lead] == ' ') lead++;
  if (lead) memmove(out, out + lead, strlen(out + lead) + 1);
}

// ── valores dos modelos ─────────────────────────────────────────────────────
constexpr int CTX_VARS = 32;  // há 25 variáveis; folga para as que vierem
constexpr int CTX_LEN = 72;
struct Ctx {
  const Request* req;
  const View* view;
  const AutomationsCfg* cfg;
  char buf[CTX_VARS][CTX_LEN];
  const char* names[CTX_VARS];
  bool isNull[CTX_VARS];
  char commands[160];  // a lista de comandos é mais comprida que as outras
  char scratch[CTX_LEN];
  int n = 0;
  void set(const char* name, const char* v) {
    if (n >= CTX_VARS) return;
    names[n] = name;
    isNull[n] = v == nullptr;
    snprintf(buf[n], CTX_LEN, "%s", v ? v : "");
    n++;
  }
  char* slot(const char* name) {
    if (n >= CTX_VARS) return scratch;  // descarta em vez de escrever fora
    names[n] = name;
    isNull[n] = false;
    return buf[n++];
  }
};

static const char* lookupCtx(const char* name, void* p, bool* known) {
  Ctx* c = static_cast<Ctx*>(p);
  for (int i = 0; i < c->n; i++) {
    if (!strcmp(c->names[i], name)) {
      *known = true;
      if (c->isNull[i]) return nullptr;
      return strcmp(name, "commands") ? c->buf[i] : c->commands;
    }
  }
  *known = false;
  return nullptr;
}

static void fmtDistance(double km, char* out, size_t cap) {
  if (km < 1) snprintf(out, cap, "%.0f m", km * 1000);
  else if (km < 100) snprintf(out, cap, "%.1f km", km);
  else snprintf(out, cap, "%.0f km", km);
}

static const char* compassPoint(double deg, uint8_t lang) {
  static const char* pt[] = {"N", "NE", "E", "SE", "S", "SO", "O", "NO"};
  static const char* en[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  return (lang ? en : pt)[int((deg + 22.5) / 45) % 8];
}

static void buildValues(Ctx& c) {
  const Request& r = *c.req;
  const View& v = *c.view;
  const uint8_t lang = v.cfg ? v.cfg->lang : 0;
  const NodeDB& db = *v.nodes;
  const Node* sender = db.get(r.from);
  const Node* local = db.get(db.localNum());
  char tmp[72];

  snprintf(c.slot("id"), 72, "!%08x", unsigned(r.from));
  if (sender && sender->shortName[0]) c.set("short", sender->shortName);
  else snprintf(c.slot("short"), 72, "%04x", unsigned(r.from & 0xFFFF));
  c.set("name", sender && sender->longName[0] ? sender->longName : c.buf[c.n - 1]);

  c.set("via", r.viaMqtt ? "MQTT" : "RF");
  if (r.hops < 0) c.set("hops", nullptr);
  else if (r.hops == 0) c.set("hops", lang ? "direct" : "directo");
  else if (r.hops == 1) c.set("hops", lang ? "1 hop" : "1 salto");
  else snprintf(c.slot("hops"), 72, lang ? "%d hops" : "%d saltos", r.hops);

  char snr[16] = "", rssi[16] = "";
  if (!r.viaMqtt) snprintf(snr, sizeof(snr), "%.1f dB", r.snr);
  if (!r.viaMqtt && r.rssi) snprintf(rssi, sizeof(rssi), "%d dBm", r.rssi);
  c.set("snr", snr[0] ? snr : nullptr);
  c.set("rssi", rssi[0] ? rssi : nullptr);
  tmp[0] = 0;
  if (snr[0] || rssi[0]) {
    snprintf(tmp, sizeof(tmp), "%s%s%s%s%s%s", r.hops > 0 ? (lang ? "last hop " : "\xC3\xBAltimo salto ") : "",
             snr[0] ? "SNR " : "", snr, snr[0] && rssi[0] ? SEP : "", rssi[0] ? "RSSI " : "", rssi);
  }
  c.set("signal", tmp[0] ? tmp : nullptr);

  SignalSummary s = db.signalSummary(r.from, v.nowMs);
  if (s.count) {
    char sig[48];
    if (s.hasRssi) snprintf(sig, sizeof(sig), "SNR %.1f dB%sRSSI %.0f dBm", s.snr, SEP, s.rssi);
    else snprintf(sig, sizeof(sig), "SNR %.1f dB", s.snr);
    snprintf(c.slot("heard"), 72,
             lang ? "I hear you direct at %s (%u packets in the last hour)"
                  : "ou\xC3\xA7o-te directo com %s (%u pacotes na \xC3\xBAltima hora)",
             sig, unsigned(s.count));
  } else {
    c.set("heard", lang ? "I haven't heard you directly in the last hour"
                        : "n\xC3\xA3o te ouvi directamente na \xC3\xBAltima hora");
  }

  char myShort[8];
  if (local && local->shortName[0]) snprintf(myShort, sizeof(myShort), "%s", local->shortName);
  else snprintf(myShort, sizeof(myShort), "%04x", unsigned(db.localNum() & 0xFFFF));
  c.set("my_short", myShort);
  c.set("my_name", local && local->longName[0] ? local->longName : myShort);

  if (v.batteryPct > 100) c.set("battery", "\xF0\x9F\x94\x8C");  // 🔌
  else if (v.batteryPct >= 0) snprintf(c.slot("battery"), 72, "\xF0\x9F\x94\x8B%d%%", v.batteryPct);
  else if (v.voltage > 0) snprintf(c.slot("battery"), 72, "%.2f V", v.voltage);
  else c.set("battery", nullptr);

  uint32_t up = v.uptimeS, d = up / 86400, h = (up % 86400) / 3600, m = (up % 3600) / 60;
  if (d) snprintf(c.slot("uptime"), 72, "up %ud%uh", unsigned(d), unsigned(h));
  else if (h) snprintf(c.slot("uptime"), 72, "up %uh%02um", unsigned(h), unsigned(m));
  else snprintf(c.slot("uptime"), 72, "up %um", unsigned(m));
  if (v.chUtil >= 0) snprintf(c.slot("chutil"), 72, "ChU %.1f%%", v.chUtil);
  else c.set("chutil", nullptr);
  if (v.airTx >= 0) snprintf(c.slot("airtx"), 72, "TX %.1f%%", v.airTx);
  else c.set("airtx", nullptr);

  snprintf(c.slot("nodes_1h"), 72, "%u", unsigned(db.heardWithin(v.nowMs, 3600UL * 1000)));
  snprintf(c.slot("nodes_24h"), 72, "%u", unsigned(db.heardWithin(v.nowMs, 86400UL * 1000)));
  snprintf(c.slot("direct"), 72, "%u", unsigned(db.heardWithin(v.nowMs, 86400UL * 1000, true)));

  if (v.hasMyPos) {
    snprintf(c.slot("pos"), 72, "%.5f,%.5f", v.lat, v.lon);
    if (v.hasAlt && v.alt) snprintf(c.slot("alt"), 72, "%d m", int(v.alt));
    else c.set("alt", nullptr);
  } else {
    c.set("pos", nullptr);
    c.set("alt", nullptr);
  }
  if (v.hasMyPos && sender && sender->hasPos) {
    fmtDistance(haversineKm(v.lat, v.lon, sender->lat(), sender->lon()), c.slot("dist"), 72);
    double deg = bearingDeg(v.lat, v.lon, sender->lat(), sender->lon());
    snprintf(c.slot("bearing"), 72, "%.0f\xC2\xB0 %s", deg, compassPoint(deg, lang));
  } else {
    c.set("dist", nullptr);
    c.set("bearing", nullptr);
  }

  if (v.localEpoch) {
    time_t t = time_t(v.localEpoch);
    struct tm tmv;
    gmtime_r(&t, &tmv);
    strftime(c.slot("time"), 72, "%H:%M", &tmv);
    strftime(c.slot("date"), 72, "%d/%m/%Y", &tmv);
  } else {
    c.set("time", nullptr);
    c.set("date", nullptr);
  }

  c.slot("commands");
  char* cmds = c.commands;
  const size_t cap = sizeof(c.commands) - 1;
  cmds[0] = 0;
  for (int k = 0; k < AUTO_BUILTINS; k++) {
    if (!c.cfg->cmd[k].enabled) continue;
    if (cmds[0]) strncat(cmds, ", ", cap - strlen(cmds));
    strncat(cmds, builtinLabel(k, lang), cap - strlen(cmds));
  }
  for (int k = 0; k < AUTO_CUSTOM; k++) {
    if (!c.cfg->custom[k].enabled || !c.cfg->custom[k].word[0]) continue;
    if (cmds[0]) strncat(cmds, ", ", cap - strlen(cmds));
    strncat(cmds, c.cfg->custom[k].word, cap - strlen(cmds));
  }
}

// ── motor ───────────────────────────────────────────────────────────────────
int Engine::match(const char* word, const AutomationsCfg& cfg, int* customIdx) const {
  *customIdx = -1;
  for (int k = 0; k < AUTO_BUILTINS; k++) {
    for (const char* w : BUILTINS[k].words) {
      if (w && !strcmp(w, word)) return cfg.cmd[k].enabled ? k : -2;
    }
  }
  for (int k = 0; k < AUTO_CUSTOM; k++) {
    char norm[32];
    if (!cfg.custom[k].word[0] || !normalize(cfg.custom[k].word, norm, sizeof(norm))) continue;
    if (!strcmp(norm, word)) {
      if (!cfg.custom[k].enabled) return -2;
      *customIdx = k;
      return AUTO_BUILTINS + k;
    }
  }
  return -1;
}

void Engine::replyText(int key, int customIdx, const Request& req, const View& view, char* out, size_t cap) {
  const AutomationsCfg& cfg = view.cfg->automations;
  const uint8_t lang = view.cfg->lang;
  Ctx* c = new Ctx();  // ~1,8 KB: fora da pilha da loop()
  c->req = &req;
  c->view = &view;
  c->cfg = &cfg;
  buildValues(*c);
  if (customIdx >= 0) {
    render(cfg.custom[customIdx].reply, lookupCtx, c, out, cap);
  } else {
    const BuiltinDef& b = BUILTINS[key];
    bool known;
    bool missing = (b.requiresDist && !lookupCtx("dist", c, &known)) || (b.requiresPos && !lookupCtx("pos", c, &known));
    if (missing) snprintf(out, cap, "%s", lang ? b.missingEn : b.missingPt);
    else render(cfg.cmd[key].tpl[0] ? cfg.cmd[key].tpl : defaultTemplate(key, lang), lookupCtx, c, out, cap);
  }
  delete c;
  if (!out[0]) snprintf(out, cap, "\xE2\x80\xA6");
  truncateUtf8(out, MAX_REPLY_BYTES);
}

bool Engine::handle(const Request& req, const View& view, Decision& out) {
  const AutomationsCfg& cfg = view.cfg->automations;
  if (!cfg.enabled) return false;
  if (req.channel < 0) {
    if (!cfg.dm) return false;
  } else if (!(cfg.channelMask & (1u << req.channel))) {
    return false;
  }
  if (req.replyId) return false;  // resposta a uma mensagem: é conversa
  char word[32];
  if (!normalize(req.text, word, sizeof(word))) return false;
  int customIdx;
  int key = match(word, cfg, &customIdx);
  if (key < 0) return false;

  out = Decision();
  snprintf(out.command, sizeof(out.command), "%s",
           customIdx >= 0 ? cfg.custom[customIdx].word : builtinLabel(key, view.cfg->lang));
  out.channel = req.channel;
  out.to = req.from;
  out.replyId = req.packetId;
  uint8_t who = customIdx >= 0 ? cfg.custom[customIdx].who : cfg.cmd[key].who;
  const uint32_t now = view.nowMs;

  // Esquece respostas com mais de um minuto.
  uint8_t k = 0;
  for (uint8_t i = 0; i < recentCount_; i++)
    if (now - recent_[i] < 60000) recent_[k++] = recent_[i];
  recentCount_ = k;
  int slot = -1;
  for (int i = 0; i < 32; i++)
    if (lastReplyFrom_[i] == req.from) slot = i;

  if (req.viaMqtt && cfg.ignoreMqtt) out.outcome = MQTT;
  else if (who == WHO_FAVORITES && !view.cfg->isFavorite(req.from)) out.outcome = DENIED;
  else if (slot >= 0 && now - lastReplyMs_[slot] < uint32_t(cfg.cooldownS) * 1000) out.outcome = COOLDOWN;
  else if (recentCount_ >= cfg.maxPerMin) out.outcome = LIMIT;
  else if (view.airTx >= AIRTIME_LIMIT_PCT) out.outcome = AIRTIME;
  else out.outcome = SENT;

  if (out.outcome == SENT) {
    replyText(key, customIdx, req, view, out.reply, sizeof(out.reply));
    if (slot < 0) {
      // Reutiliza a entrada mais antiga.
      slot = 0;
      for (int i = 1; i < 32; i++)
        if (int32_t(lastReplyMs_[slot] - lastReplyMs_[i]) > 0 || !lastReplyFrom_[i]) slot = i;
    }
    lastReplyFrom_[slot] = req.from;
    lastReplyMs_[slot] = now;
    if (recentCount_ < 30) recent_[recentCount_++] = now;
  }

  LogEntry& e = log_[logHead_];
  e = LogEntry();
  e.ms = now;
  e.epoch = view.localEpoch;
  e.from = req.from;
  snprintf(e.command, sizeof(e.command), "%s", out.command);
  e.channel = int8_t(req.channel);
  e.outcome = out.outcome;
  snprintf(e.reply, sizeof(e.reply), "%s", out.reply);
  logHead_ = (logHead_ + 1) % LOG_MAX;
  if (logCount_ < LOG_MAX) logCount_++;
  version_++;
  return true;
}

const LogEntry& Engine::log(size_t i) const { return log_[(logHead_ + LOG_MAX - 1 - i) % LOG_MAX]; }

void Engine::preview(int key, const char* tpl, const View& view, char* out, size_t cap) {
  // Como se o nó ouvido há menos tempo tivesse mandado o comando.
  const NodeDB& db = *view.nodes;
  const Node* peer = nullptr;
  for (size_t i = 0; i < db.count(); i++) {
    const Node& n = db.at(i);
    if (n.num == db.localNum()) continue;
    if (!peer || int32_t(n.lastHeardMs - peer->lastHeardMs) > 0) peer = &n;
  }
  Request r;
  r.from = peer ? peer->num : 0;
  r.text = builtinLabel(key < 0 ? int(PING) : key, view.cfg->lang);
  r.hops = peer ? peer->hops : -1;
  r.snr = peer ? peer->snr : 0;
  r.rssi = peer ? peer->rssi : 0;
  r.viaMqtt = peer && peer->viaMqtt;
  Config tmp = *view.cfg;
  if (key >= 0 && key < AUTO_BUILTINS) snprintf(tmp.automations.cmd[key].tpl, AUTO_TPL_LEN, "%s", tpl);
  if (key < 0) snprintf(tmp.automations.custom[0].reply, sizeof(tmp.automations.custom[0].reply), "%s", tpl);
  View v2 = view;
  v2.cfg = &tmp;
  replyText(key < 0 ? int(PING) : key, key < 0 ? 0 : -1, r, v2, out, cap);
}

bool splitCustomRule(const char* in, char* word, size_t wordCap, char* reply, size_t replyCap) {
  if (wordCap) word[0] = 0;
  if (replyCap) reply[0] = 0;
  const char* sep = strchr(in, '=');
  if (!sep) sep = strchr(in, ':');
  if (!sep || !wordCap || !replyCap) return false;
  auto copyTrim = [](const char* b, const char* e, char* out, size_t cap) {
    while (b < e && (*b == ' ' || *b == '\t')) b++;
    while (e > b && (e[-1] == ' ' || e[-1] == '\t')) e--;
    size_t n = size_t(e - b);
    if (n >= cap) n = cap - 1;
    memcpy(out, b, n);
    out[n] = 0;
  };
  copyTrim(in, sep, word, wordCap);
  copyTrim(sep + 1, in + strlen(in), reply, replyCap);
  return word[0] != 0;
}

}  // namespace autom
