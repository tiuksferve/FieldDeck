// ui_mc.cpp — os ecrãs do FieldDeck MeshCore.
//
// O MeshCore organiza a rede de outra forma: contactos com chave pública
// (chat, repetidores, room servers, sensores) que se anunciam com adverts;
// mensagens diretas com caminho aprendido; canais por chave (público,
// #hashtag ou privado); e sessões com palavra-passe nos repetidores e rooms.
//
// Separadores (trackball ← →, ou 1–9 e 0): Contactos · Mensagens · Canais ·
// Mapa · Navegação · Repetidores · Métricas · Sniffer · Espectro · Configuração.
#include "app/etsi.h"
#include <algorithm>
#include <ctype.h>
#include <strings.h>
#include "mc/ui_mc.h"

#include <helpers/AdvertDataHelpers.h>

#include "mc/mc_config.h"
#include "hw/sound.h"
#include "ui/kit.h"
#include "ui/specview.h"

namespace ui {

using mc::ConvKey;
using mc::Message;

static McDeps D;
#define NODE (*D.node)

enum Tab : uint8_t { T_CONTACTS, T_MSGS, T_CHANNELS, T_MAP, T_NAV, T_REPEATERS, T_METRICS, T_SNIFFER, T_SPECTRUM, T_CONFIG, T_COUNT };
static const char* tabName(int t) {
  static const char* pt[] = {"Contactos", "Mensagens", "Canais", "Mapa", "Navega\xC3\xA7\xC3\xA3o",
                             "Repetidores", "M\xC3\xA9tricas", "Sniffer", "Espectro", "Configura\xC3\xA7\xC3\xA3o"};
  static const char* en[] = {"Contacts", "Messages", "Channels", "Map", "Navigation", "Repeaters", "Metrics", "Sniffer", "Spectrum", "Settings"};
  return (langEn ? en : pt)[t];
}

// A cor do MeshCore no ecrã inicial e nos destaques próprios.
static uint16_t& C_MC = C_BLUE;  // segue o tema

// ── estado ──────────────────────────────────────────────────────────────────
static Tab tab = T_CONTACTS;
static bool dirty = true;
static uint32_t lastDraw = 0;
static bool screenOn = true;
static ConvKey notifyKey;           // conversa do aviso animado (o clique abre-a)
static bool locked = false;        // trava: só o clique do trackball a abre
static uint32_t lockedWakeMs = 0;  // acendeu travado (mensagem nova): apaga-se sozinho
static void lockNow() {
  locked = true;
  screenOn = false;
  backlightSet(0);
  input::keyboardLight(false);  // volta a acender-se com Alt+B
}
static uint32_t focusKey = 0;  // contacto escolhido: navegação, mapa, repetidores

// Contactos
static int conSel = 0, conTop = 0;
static uint8_t conFilter = 0;  // 0 todos, 1 chat, 2 repetidores, 3 rooms
static uint8_t conSort = 0;    // 0 recentes, 1 nome, 2 distância
static char conSearch[24] = "";  // pesquisa nos contactos (B): nome ou início da chave
static bool conSearching = false;
static bool conDetail = false;
static int conMenuSel = 0;
static uint32_t conOrder[MAX_CONTACTS];
static int conN = 0;

// Mensagens
static bool inChat = false;
static int convSel = 0;
static ConvKey chatKey;
static uint32_t replyTo = 0;  // canal: id da mensagem a que se responde (0 = nenhuma)
static char compose[MAX_TEXT_LEN + 8] = "";
static int msgSel = -1;

// Canais ouvidos
static int chSel = 0, chTop = 0;
static bool chSearching = false;
static char chSearch[28] = "";
static char chPending[32] = "";  // nome procurado que não foi ouvido (Enter outra vez = adicionar)
static int chOrder[mc::MAX_HEARD_CHANNELS];
static int chN = 0;

// Mapa
static float mapKmPerPx = 0;
static int mapZoom = 0;

// Repetidores
static int rptSel = 0, rptTop = 0;
static bool rptDetail = false;
static int rptMenuSel = 0;
static bool pwEditing = false;

// Métricas, sniffer, configuração
static int metricsPage = 0;
static constexpr int METRICS_PAGES = 5;
static int snifSel = 0;
static bool snifDetail = false;
static int cfgSel = 1, cfgTop = 0;
static bool cfgDirty = false;

// ── utilidades ──────────────────────────────────────────────────────────────
void toast(const char* text) {
  toastSet(text, 2500);
  dirty = true;
}

// Rótulo curto (o MeshCore não tem "short name"): a primeira palavra se
// tiver até 4 caracteres, senão os 4 primeiros dela. "CT7BRA T-Deck" → "CT7B".
static void shortOf(const char* name, char* out, size_t cap) {
  while (*name == ' ') name++;
  size_t n = 0, chars = 0;
  for (const char* p = name; *p && *p != ' ' && n + 4 < cap; ) {
    // copia um carácter UTF-8 inteiro
    size_t len = (uint8_t(*p) & 0x80) == 0 ? 1 : (uint8_t(*p) & 0xE0) == 0xC0 ? 2 : (uint8_t(*p) & 0xF0) == 0xE0 ? 3 : 4;
    if (chars == 4) break;
    for (size_t k = 0; k < len && p[k]; k++) out[n++] = p[k];
    p += len;
    chars++;
  }
  out[n] = 0;
  if (!n) snprintf(out, cap, "?");
}

static uint32_t nameHash(const char* s) {
  uint32_t h = 2166136261u;
  for (; *s; s++) h = (h ^ uint8_t(*s)) * 16777619u;
  return h;
}

static const char* labelOf(uint32_t key) {
  static char buf[4][12];
  static int k = 0;
  char* out = buf[k++ & 3];
  ContactInfo* c = NODE.contactByKey(key);
  if (c && c->name[0]) shortOf(c->name, out, 12);
  else if (key == NODE.selfKey()) shortOf(NODE.name(), out, 12);
  else snprintf(out, 12, "%02x%02x", key & 0xFF, (key >> 8) & 0xFF);
  return out;
}

static int keyBadge(int x, int y, uint32_t key, int w = 0, int h = 16, const lgfx::IFont* f = F_SMALLB) {
  return badge(x, y, labelOf(key), nodeColor(key), w, h, C_BG, f);
}
static int nameBadge(int x, int y, const char* name, int w = 0, int h = 16) {
  char s[12];
  shortOf(name, s, sizeof(s));
  return badge(x, y, s, nodeColor(nameHash(name)), w, h, C_BG, F_SMALLB);
}

static const char* typeName(uint8_t t) {
  switch (t) {
    case ADV_TYPE_CHAT: return L("chat", "chat");
    case ADV_TYPE_REPEATER: return L("repetidor", "repeater");
    case ADV_TYPE_ROOM: return "room";
    case ADV_TYPE_SENSOR: return L("sensor", "sensor");
    default: return "?";
  }
}
static uint16_t typeColor(uint8_t t) {
  switch (t) {
    case ADV_TYPE_REPEATER: return C_GOLD;
    case ADV_TYPE_ROOM: return C_PURPLE;
    case ADV_TYPE_SENSOR: return C_CYAN;
    default: return C_BLUE;
  }
}
static uint16_t typeColorD(uint8_t t) {
  switch (t) {
    case ADV_TYPE_REPEATER: return C_GOLD_D;
    case ADV_TYPE_ROOM: return C_PURPLE_D;
    case ADV_TYPE_SENSOR: return C_CYAN_D;
    default: return C_BLUE_D;
  }
}

static bool hasPos(const ContactInfo& c) { return c.gps_lat != 0 || c.gps_lon != 0; }
// A nossa posição para mapa e distâncias: o GPS, ou sem fix a última que o nó
// conhece (a do último fix ou a que a app MeshCore lhe deu).
static GpsState myPos() {
  GpsState g = gps::state();
  if (!g.fix && NODE.hasLocation()) {
    g.fix = true;
    g.lat = NODE.latitude();
    g.lon = NODE.longitude();
  }
  return g;
}
static double latOf(const ContactInfo& c) { return c.gps_lat / 1e6; }
static double lonOf(const ContactInfo& c) { return c.gps_lon / 1e6; }

// Há quanto tempo ouvimos o contacto (ms); 0xFFFFFFFF = não se sabe.
static uint32_t ageOf(const ContactInfo& c) {
  const mc::ContactExtra* x = NODE.extra(mc::Node::keyOf(c.id.pub_key));
  if (x && x->heardMs) return millis() - x->heardMs;
  uint32_t now = platform::epoch();
  if (now && c.lastmod && now >= c.lastmod) return (now - c.lastmod) * 1000;
  return 0xFFFFFFFF;
}

static void fmtAgeSafe(uint32_t age, char* out, size_t cap) {
  if (age == 0xFFFFFFFF) snprintf(out, cap, "-");
  else fmtAge(age, out, cap);
}

// Caminho de saída: "inundação", "direto" ou os repetidores pelo nome curto.
static void pathText(const ContactInfo& c, char* out, size_t cap, bool names = true) {
  if (c.out_path_len == OUT_PATH_UNKNOWN) { snprintf(out, cap, "%s", L("inunda\xC3\xA7\xC3\xA3o", "flood")); return; }
  const int hops = c.out_path_len & 63, hs = (c.out_path_len >> 6) + 1;
  if (!hops) { snprintf(out, cap, "%s", L("direto", "direct")); return; }
  if (!names) {
    snprintf(out, cap, "%d %s", hops, hops == 1 ? L("salto", "hop") : L("saltos", "hops"));
    return;
  }
  size_t o = 0;
  out[0] = 0;
  for (int i = 0; i < hops && o + 12 < cap; i++) {
    const uint8_t h = c.out_path[i * hs];
    const char* n = NODE.nameForHash(h);
    char s[12];
    if (n) shortOf(n, s, sizeof(s));
    else snprintf(s, sizeof(s), "%02x", h);
    o += snprintf(out + o, cap - o, "%s%s", i ? " \xE2\x80\xBA " : "", s);
  }
}

static void hopsTextOf(int8_t hops, char* out, size_t cap) {
  if (hops == 0) snprintf(out, cap, "%s", L("direto", "direct"));
  else if (hops == 1) snprintf(out, cap, "1 %s", L("salto", "hop"));
  else if (hops > 1) snprintf(out, cap, "%d %s", hops, L("saltos", "hops"));
  else snprintf(out, cap, "?");
}

static void keyText(const ContactInfo& c, char* out, size_t cap) {
  snprintf(out, cap, "%02x%02x%02x%02x\xE2\x80\xA6%02x%02x", c.id.pub_key[0], c.id.pub_key[1], c.id.pub_key[2],
           c.id.pub_key[3], c.id.pub_key[30], c.id.pub_key[31]);
}

static bool isServer(uint8_t t) { return t == ADV_TYPE_REPEATER || t == ADV_TYPE_ROOM; }

// ── espectro (ui/specview.h) ────────────────────────────────────────────────
static SpecDeps specDeps() {
  const mc::Config& c = mc::config();
  SpecDeps d;
  d.sp = D.spectrum;
  d.scan = D.scan;
  d.nMarks = 1;
  d.marks[0].mhz = c.freqMHz;
  d.marks[0].bwKHz = c.bwKHz;
  d.marks[0].color = C_MC;
  d.marks[0].label = "MC";
  d.marks[0].key = 'c';
  d.sf = c.sf;
  d.paused1 = L("Enquanto varre, o T-Deck n\xC3\xA3o recebe nem", "While sweeping, the T-Deck does not receive or");
  d.paused2 = L("emite: as mensagens esperam na fila.", "transmit: messages wait in the queue.");
  d.keysHint = L("C|canal", "C|channel");
  return d;
}

// ── moldura ─────────────────────────────────────────────────────────────────
static void drawTopBar() {
  TopBarInfo tb;
  tb.title = tabName(tab);
  tb.tab = tab;
  tb.tabs = T_COUNT;
  static const uint8_t ICONS[T_COUNT] = {TI_PEOPLE, TI_CHAT, TI_HASH, TI_MAP, TI_COMPASS, TI_TOWER, TI_CHART, TI_SNIFF, TI_WAVE, TI_GEAR};
  navIcons = ICONS;
  tb.unread = unsigned(NODE.unreadTotal());
  if (!D.radioOk()) tb.alert = "LoRa!";
  else if (specRunning()) { tb.alert = "ESP"; tb.alertColor = C_GOLD; }
  else if (D.dutyHeld && D.dutyHeld()) { tb.alert = "DUTY"; tb.alertColor = C_ORANGE; }
  tb.ble = D.bleState ? D.bleState() : 0;
  tb.back = (tab == T_CONTACTS && conDetail) || (tab == T_MSGS && inChat) || (tab == T_REPEATERS && rptDetail) ||
            (tab == T_SNIFFER && snifDetail) || (tab == T_CONFIG && editing) || (tab == T_CHANNELS && chSearching);
  drawTopBar(tb);
}

// ── Contactos ───────────────────────────────────────────────────────────────
static const char* filterName() {
  switch (conFilter) {
    case 1: return L("Chat", "Chat");
    case 2: return L("Repetidores", "Repeaters");
    case 3: return "Rooms";
    default: return L("Todos", "All");
  }
}
static const char* sortName() {
  switch (conSort) {
    case 1: return L("Nome", "Name");
    case 2: return L("Dist\xC3\xA2ncia", "Distance");
    default: return L("Recentes", "Recent");
  }
}

static void refreshContacts() {
  const GpsState g = myPos();
  // Ordena índices com a idade e a distância já calculadas: com 200 contactos,
  // copiar ContactInfo e procurar o "ouvido há" a cada comparação demorava
  // dezenas de ms, e o rádio fica à espera enquanto isso.
  struct Row {
    uint32_t key, age;
    double km;
    bool fav;
    char name[32];
  };
  static Row (&rows)[MAX_CONTACTS] = psram::cold<Row[MAX_CONTACTS]>();
  static uint16_t ord[MAX_CONTACTS];
  int n = 0;
  ContactInfo c;
  for (int i = 0; i < NODE.contactCount() && n < MAX_CONTACTS; i++) {
    if (!NODE.contactAt(i, c)) continue;
    if (conFilter == 1 && c.type != ADV_TYPE_CHAT) continue;
    if (conFilter == 2 && c.type != ADV_TYPE_REPEATER) continue;
    if (conFilter == 3 && c.type != ADV_TYPE_ROOM) continue;
    if (conSearch[0]) {
      char hex[9];
      snprintf(hex, sizeof(hex), "%02x%02x%02x%02x", c.id.pub_key[0], c.id.pub_key[1], c.id.pub_key[2], c.id.pub_key[3]);
      bool hit = false;
      for (const char* p = c.name; *p && !hit; p++) hit = strncasecmp(p, conSearch, strlen(conSearch)) == 0;
      if (!hit) hit = strncasecmp(hex, conSearch, strlen(conSearch)) == 0;
      if (!hit) continue;
    }
    Row& r = rows[n];
    r.key = mc::Node::keyOf(c.id.pub_key);
    r.age = ageOf(c);
    r.fav = c.isFav();
    r.km = conSort == 2 && g.fix && hasPos(c) ? haversineKm(g.lat, g.lon, latOf(c), lonOf(c)) : 1e9;
    snprintf(r.name, sizeof(r.name), "%s", c.name);
    ord[n] = uint16_t(n);
    n++;
  }
  auto less = [&](const Row& a, const Row& b) {
    if (a.fav != b.fav) return a.fav;
    if (conSort == 1) return strcasecmp(a.name, b.name) < 0;
    if (conSort == 2 && g.fix && a.km != b.km) return a.km < b.km;
    return a.age < b.age;
  };
  std::stable_sort(ord, ord + n, [&](uint16_t x, uint16_t y) { return less(rows[x], rows[y]); });
  for (int i = 0; i < n; i++) conOrder[i] = rows[ord[i]].key;
  conN = n;
  if (conSel >= conN) conSel = conN ? conN - 1 : 0;
}

static ContactInfo* selectedContact() { return conN ? NODE.contactByKey(conOrder[conSel]) : nullptr; }

static constexpr int CON_MENU_N = 6;

static void openChat(const ConvKey& k);

static void contactAction(int action, ContactInfo& c) {
  const uint32_t key = mc::Node::keyOf(c.id.pub_key);
  switch (action) {
    case 0: {  // mensagem; repetidor/room: entrar
      if (c.type == ADV_TYPE_REPEATER) {
        focusKey = key;
        tab = T_REPEATERS;
        rptDetail = true;
        rptMenuSel = 0;
        break;
      }
      ConvKey k;
      k.kind = c.type == ADV_TYPE_ROOM ? mc::CONV_ROOM : mc::CONV_DM;
      k.key = key;
      tab = T_MSGS;
      openChat(k);
      break;
    }
    case 1: focusKey = key; tab = T_NAV; break;
    case 2: focusKey = key; tab = T_MAP; break;
    case 3:
      NODE.setFavorite(key, !c.isFav());
      if (D.saveContacts) D.saveContacts();
      break;
    case 4:
      NODE.resetPath(key);
      toast(L("Caminho esquecido: a pr\xC3\xB3xima vai em inunda\xC3\xA7\xC3\xA3o", "Path reset: next one floods"));
      break;
    case 5:
      NODE.removeContactByKey(key);
      if (D.saveContacts) D.saveContacts();
      conDetail = false;
      toast(L("Contacto removido", "Contact removed"));
      break;
  }
  dirty = true;
}

static void drawContactDetail(ContactInfo& c) {
  const uint32_t key = mc::Node::keyOf(c.id.pub_key);
  const mc::ContactExtra* x = NODE.extra(key);
  const GpsState g = myPos();
  char buf[96], f[96], a[48];
  int y = TOP + 4;
  cv.fillRoundRect(6, y, W - 12, 56, 8, C_PANEL);
  keyBadge(14, y + 8, key, 46, 24, F_BOLD);
  fit(c.name, W - 100, f, sizeof(f), F_TITLE);
  txt(68, y + 4, f, C_TEXT, F_TITLE);
  if (c.isFav()) icStar(68 + txtW(f, F_TITLE) + 10, y + 13, 6, C_GOLD);
  keyText(c, a, sizeof(a));
  snprintf(buf, sizeof(buf), "%s \xC2\xB7 %s", a, typeName(c.type));
  fit(buf, W - 84, f, sizeof(f), F_SMALL);
  txt(68, y + 23, f, C_DIM, F_SMALL);
  int px = 68;
  px += pill(px, y + 37, typeName(c.type), typeColor(c.type), typeColorD(c.type)) + 5;
  fmtAgeSafe(ageOf(c), a, sizeof(a));
  snprintf(buf, sizeof(buf), "%s %s", L("ouvido", "heard"), a);
  px += pill(px, y + 37, buf, freshColor(ageOf(c)), C_ACCENT_D) + 5;
  if (x && x->hops >= 0) {
    hopsTextOf(x->hops, a, sizeof(a));
    snprintf(buf, sizeof(buf), "advert %s", a);
    if (px + txtW(buf, F_SMALL) + 12 < W - 10) pill(px, y + 37, buf, C_CYAN, C_CYAN_D);
  }
  // quatro números
  y += 62;
  struct Box {
    const char* k;
    char v[24];
    uint16_t c;
  } bx[4];
  bx[0].k = "SNR";
  if (x && x->heardMs) snprintf(bx[0].v, sizeof(bx[0].v), "%.1f dB", x->snr);
  else snprintf(bx[0].v, sizeof(bx[0].v), "-");
  bx[0].c = x ? snrColor(x->snr) : C_TEXT;
  bx[1].k = L("Caminho", "Path");
  pathText(c, bx[1].v, sizeof(bx[1].v), false);
  bx[1].c = c.out_path_len == OUT_PATH_UNKNOWN ? C_ORANGE : C_ACCENT;
  bx[2].k = L("Dist\xC3\xA2ncia", "Distance");
  if (hasPos(c) && g.fix) fmtDist(haversineKm(g.lat, g.lon, latOf(c), lonOf(c)), bx[2].v, sizeof(bx[2].v));
  else snprintf(bx[2].v, sizeof(bx[2].v), "%s", hasPos(c) ? L("sem GPS", "no GPS") : "-");
  bx[2].c = C_TEXT;
  bx[3].k = "RSSI";
  if (x && x->heardMs) snprintf(bx[3].v, sizeof(bx[3].v), "%d", x->rssi);
  else snprintf(bx[3].v, sizeof(bx[3].v), "-");
  bx[3].c = C_TEXT;
  const int bw = (W - 12 - 3 * 5) / 4;
  for (int i = 0; i < 4; i++) {
    int bxx = 6 + i * (bw + 5);
    cv.fillRoundRect(bxx, y, bw, 34, 6, C_PANEL);
    txt(bxx + 7, y + 4, bx[i].k, C_DIM, F_SMALL);
    fit(bx[i].v, bw - 10, f, sizeof(f), F_BOLD);
    txt(bxx + 7, y + 17, f, bx[i].c, F_BOLD);
  }
  // caminho completo
  y += 38;
  pathText(c, a, sizeof(a));
  snprintf(buf, sizeof(buf), "%s %s", L("Rota:", "Route:"), a);
  fit(buf, W - 16, f, sizeof(f), F_SMALL);
  txt(8, y + 1, f, C_DIM, F_SMALL);
  // acções
  y += 14;
  static const char keys[CON_MENU_N] = {'D', 'N', 'M', 'F', 'R', 'X'};
  const int aw = (W - 12 - 2 * 5) / 3;
  for (int i = 0; i < CON_MENU_N; i++) {
    int ax = 6 + (i % 3) * (aw + 5), yy = y + (i / 3) * 25;
    bool sel = i == conMenuSel;
    hitAdd(ax, yy, aw, 21, HK_ROW, i, &conMenuSel, HF_DIRECT);
    cv.fillRoundRect(ax, yy, aw, 21, 6, sel ? C_ACCENT_D : C_PANEL);
    if (sel) cv.drawRoundRect(ax, yy, aw, 21, 6, C_ACCENT);
    const char* label = "";
    switch (i) {
      case 0: label = c.type == ADV_TYPE_REPEATER ? L("Entrar", "Log in") : c.type == ADV_TYPE_ROOM ? L("Abrir room", "Open room") : L("Mensagem", "Message"); break;
      case 1: label = L("Navegar", "Navigate"); break;
      case 2: label = L("No mapa", "On map"); break;
      case 3: label = c.isFav() ? L("Tirar favorito", "Unfavourite") : L("Favorito", "Favourite"); break;
      case 4: label = L("Repor caminho", "Reset path"); break;
      case 5: label = L("Remover", "Remove"); break;
    }
    fit(label, aw - 22, f, sizeof(f), F_SMALL);
    txt(ax + 7, yy + 11, f, sel ? C_ACCENT : (i == 5 ? C_RED : C_TEXT), F_SMALL, textdatum_t::middle_left);
    char k[2] = {keys[i], 0};
    txt(ax + aw - 7, yy + 11, k, C_FAINT, F_SMALLB, textdatum_t::middle_right);
  }
  drawHint(L("\xE2\x86\x91\xE2\x86\x93|escolher;OK|executar;Del|voltar", "\xE2\x86\x91\xE2\x86\x93|choose;OK|run;Del|back"));
}

static void drawContacts() {
  refreshContacts();
  if (conDetail) {
    ContactInfo* c = selectedContact();
    if (c) { drawContactDetail(*c); return; }
    conDetail = false;
  }
  const GpsState g = myPos();
  char buf[96], f[96], a[48];
  int rpt = 0, rooms = 0;
  ContactInfo c;
  for (int i = 0; i < NODE.contactCount(); i++) {
    if (!NODE.contactAt(i, c)) continue;
    rpt += c.type == ADV_TYPE_REPEATER;
    rooms += c.type == ADV_TYPE_ROOM;
  }
  int pw = txtW(sortName(), F_SMALL) + 12;
  if (conSearching || conSearch[0]) {
    const int fw0 = txtW(filterName(), F_SMALL) + 12;
    const int bw = W - 8 - pw - 5 - fw0 - 8 - 6;
    cv.fillRoundRect(6, TOP + 1, bw, 17, 6, conSearching ? C_BLUE_D : C_PANEL);
    if (conSearching) cv.drawRoundRect(6, TOP + 1, bw, 17, 6, C_BLUE);
    snprintf(buf, sizeof(buf), "%s: %s", L("Procurar", "Search"), conSearch);
    fit(buf, bw - 30, f, sizeof(f), F_SMALL);
    txt(12, TOP + 10, f, C_TEXT, F_SMALL, textdatum_t::middle_left);
    if (conSearching) cv.fillRect(12 + txtW(f, F_SMALL) + 1, TOP + 4, 2, 11, C_ACCENT);
    snprintf(buf, sizeof(buf), "%d", conN);
    txt(6 + bw - 6, TOP + 10, buf, C_DIM, F_SMALL, textdatum_t::middle_right);
  } else {
    snprintf(buf, sizeof(buf), "%d %s", NODE.contactCount(), L("contactos", "contacts"));
    txt(8, TOP + 10, buf, C_TEXT, F_BOLD, textdatum_t::middle_left);
    int sx = 8 + txtW(buf, F_BOLD) + 6;
    snprintf(buf, sizeof(buf), "\xC2\xB7 %d rpt \xC2\xB7 %d room", rpt, rooms);
    txt(sx, TOP + 10, buf, C_DIM, F_SMALL, textdatum_t::middle_left);
  }
  pill(W - 8 - pw, TOP + 3, sortName(), C_ACCENT, C_ACCENT_D);
  int fw = txtW(filterName(), F_SMALL) + 12;
  pill(W - 8 - pw - 5 - fw, TOP + 3, filterName(), C_MC, C_BLUE_D);
  const int y0 = TOP + 20;
  const CardGeo cg = cardGeo(y0, BOTTOM);
  if (!conN) {
    txt(W / 2, 96, L("Ainda n\xC3\xA3o ouvimos nenhum advert.", "No adverts heard yet."), C_DIM, F_BODY, textdatum_t::top_center);
    txt(W / 2, 116, L("A = anunciar-me \xC2\xB7 os outros respondem com o deles", "A = advertise \xC2\xB7 others answer with theirs"),
        C_FAINT, F_SMALL, textdatum_t::top_center);
    if (NODE.discoveredCount()) {
      snprintf(buf, sizeof(buf), "%d %s", NODE.discoveredCount(), L("descobertos por adicionar (Configura\xC3\xA7\xC3\xA3o)", "discovered, not added"));
      txt(W / 2, 134, buf, C_GOLD, F_SMALL, textdatum_t::top_center);
    }
  }
  {  // cartões em duas colunas
    const ScrollRows sr = scrollBegin(conSel, conTop, conN, cg.cols, cg.ch + cg.gap, cg.y0, cg.yEnd(), cg.gap);
    for (int i = sr.first; i < sr.last; i++) {
      ContactInfo* cp = NODE.contactByKey(conOrder[i]);
      if (!cp) continue;
      const ContactInfo& ct = *cp;
      const uint32_t key = conOrder[i];
      const int x = cg.x(i), y = sr.y(i), cw = cg.cw, ch = cg.ch;
      const bool sel = sr.selected(i);
      hitAdd(x, y, cw, ch, HK_ROW, i, &conSel, HF_DIRECT);
      cardBox(x, y, cw, ch, sel);
      const uint32_t age = ageOf(ct);
      const mc::ContactExtra* xe = NODE.extra(key);
      // topo: emblema e idade
      keyBadge(x + 6, y + 5, key, 40, 14);
      fmtAgeSafe(age, buf, sizeof(buf));
      txt(x + cw - 7, y + 12, buf, age == 0xFFFFFFFF ? C_FAINT : freshColor(age), F_SMALL, textdatum_t::middle_right);
      int rx = x + cw - 7 - txtW(buf, F_SMALL) - 4;
      if (ct.isFav()) icStar(rx - 4, y + 12, 5, C_GOLD);
      // nome
      fit(ct.name, cw - 12, f, sizeof(f), F_SMALLB);
      txt(x + 6, y + ch / 2 + 2, f, key == focusKey ? C_CYAN : C_TEXT, F_SMALLB, textdatum_t::middle_left);
      // base: tipo e saltos; à direita sinal ou repetidor
      const int by = y + ch - 10;
      int bx = x + 6;
      if (ct.type != ADV_TYPE_CHAT)
        bx += badge(bx, by - 6, ct.type == ADV_TYPE_REPEATER ? "RPT" : ct.type == ADV_TYPE_ROOM ? "ROOM" : "SNS",
                    typeColorD(ct.type), 0, 11, typeColor(ct.type), F_SMALLB) + 4;
      if (xe && xe->hops >= 0) hopsTextOf(xe->hops, a, sizeof(a));
      else snprintf(a, sizeof(a), "%s", ct.out_path_len == OUT_PATH_UNKNOWN ? "?" : L("direto", "direct"));
      txt(bx, by, a, C_DIM, F_SMALL, textdatum_t::middle_left);
      bx += txtW(a, F_SMALL) + 6;
      if (xe && xe->heardMs && xe->hops == 0) {
        snprintf(buf, sizeof(buf), "%.1f dB", xe->snr);
        const int tw = txtW(buf, F_SMALL);
        txt(x + cw - 7, by, buf, snrColor(xe->snr), F_SMALL, textdatum_t::middle_right);
        if (x + cw - 7 - tw - 18 > bx) icSignal(x + cw - 7 - tw - 18, by - 5, xe->snr);
      } else if (hasPos(ct) && g.fix) {
        fmtDist(haversineKm(g.lat, g.lon, latOf(ct), lonOf(ct)), buf, sizeof(buf));
        if (x + cw - 7 - txtW(buf, F_SMALL) > bx) txt(x + cw - 7, by, buf, C_FAINT, F_SMALL, textdatum_t::middle_right);
      }
    }
    scrollEnd(sr);
  }
  if (conSearching) drawHint(L("escreva|nome ou chave;Enter|ver;Del|apagar", "type|name or key;Enter|done;Del|delete"));
  else drawHint(L("OK|a\xC3\xA7\xC3\xB5" "es;B|procurar;T|tipo;S|ordenar;D|DM", "OK|actions;B|search;T|type;S|sort;D|DM"));
}

static void handleContacts(const InputEvent& ev) {
  refreshContacts();
  ContactInfo* c = selectedContact();
  if (conDetail) {
    if (ev.kind == IN_UP) conMenuSel = (conMenuSel + CON_MENU_N - 1) % CON_MENU_N;
    else if (ev.kind == IN_DOWN) conMenuSel = (conMenuSel + 1) % CON_MENU_N;
    else if ((ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) && c) contactAction(conMenuSel, *c);
    else if (ev.kind == IN_KEY && ev.key == 0x08) conDetail = false;
    return;
  }
  if (conSearching) {
    if (ev.kind == IN_CLICK || (ev.kind == IN_KEY && (ev.key == '\r' || ev.key == 0x1B))) conSearching = false;
    else if (ev.kind == IN_KEY && ev.key == 0x08) {
      if (conSearch[0]) backspaceUtf8(conSearch);
      else conSearching = false;
    } else if (ev.kind == IN_KEY) appendKey(conSearch, sizeof(conSearch), ev.key, sizeof(conSearch) - 1);
    else if (ev.kind == IN_UP && conSel > 0) conSel--;
    else if (ev.kind == IN_DOWN && conSel + 1 < conN) conSel++;
    conSel = conSel < 0 ? 0 : conSel;
    return;
  }
  if (ev.kind == IN_KEY && (ev.key == 'b' || ev.key == 'B' || ev.key == '/')) {
    conSearching = true;
    conSel = conTop = 0;
    return;
  }
  if (ev.kind == IN_KEY && ev.key == 0x08 && conSearch[0]) {
    conSearch[0] = 0;
    return;
  }
  if (ev.kind == IN_UP && conSel > 0) conSel--;
  else if (ev.kind == IN_DOWN && conSel + 1 < conN) conSel++;
  else if ((ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) && c) {
    conDetail = true;
    conMenuSel = 0;
  } else if (ev.kind == IN_KEY) {
    switch (ev.key) {
      case 't': conFilter = (conFilter + 1) % 4; conSel = conTop = 0; break;
      case 's': conSort = (conSort + 1) % 3; break;
      case 'a':
        toast(NODE.advertise(true) ? L("Advert enviado (inunda\xC3\xA7\xC3\xA3o)", "Advert sent (flood)") : L("Erro", "Error"));
        break;
      case 'z':
        toast(NODE.advertise(false) ? L("Advert enviado (0 saltos)", "Advert sent (zero hop)") : L("Erro", "Error"));
        break;
      default:
        if (!c) break;
        if (ev.key == 'd') contactAction(0, *c);
        else if (ev.key == 'n') contactAction(1, *c);
        else if (ev.key == 'm') contactAction(2, *c);
        else if (ev.key == 'f') contactAction(3, *c);
        else if (ev.key == 'r') contactAction(4, *c);
    }
  }
}

// ── Mensagens ───────────────────────────────────────────────────────────────
static size_t buildConvList(ConvKey* out, size_t cap) {
  ConvKey all[48];
  size_t n = NODE.conversations(all, 48), k = 0;
  // canais, depois diretas, depois rooms
  for (uint8_t kind : {uint8_t(mc::CONV_CHANNEL), uint8_t(mc::CONV_DM), uint8_t(mc::CONV_ROOM)})
    for (size_t i = 0; i < n && k < cap; i++)
      if (all[i].kind == kind) out[k++] = all[i];
  return k;
}

static void openChat(const ConvKey& k) {
  chatKey = k;
  inChat = true;
  msgSel = -1;
  chatReset(&msgSel);
  replyTo = 0;
  NODE.markRead(k);
  dirty = true;
}

static const char* convName(const ConvKey& k) {
  if (k.kind == mc::CONV_CHANNEL) return NODE.channelName(int(k.key));
  return NODE.contactName(k.key);
}

static bool isHashtag(int ch) { return NODE.channelName(ch)[0] == '#'; }
static bool isPublic(int ch) { return ch == 0 && !strcmp(NODE.channelName(0), "Public"); }

static void channelIcon(int x, int y, int w, int h, int ch, const lgfx::IFont* f) {
  const bool priv = !isPublic(ch) && !isHashtag(ch);
  cv.fillRoundRect(x, y, w, h, 6, priv ? C_GOLD_D : C_ACCENT_D);
  txt(x + w / 2, y + h / 2, "#", priv ? C_GOLD : C_ACCENT, f, textdatum_t::middle_center);
}

// Som por conversa: um bit por canal; diretas e rooms têm um interruptor cada.
static bool convSounds(const ConvKey& k) {
  const sound::Settings& s = sound::settings();
  if (!s.on) return false;
  if (k.kind == mc::CONV_DM) return s.dm;
  if (k.kind == mc::CONV_ROOM) return s.room;
  return s.channelOn(int(k.key));
}
static void toggleConvSound(const ConvKey& k) {
  sound::Settings& s = sound::settings();
  if (k.kind == mc::CONV_DM) s.dm = !s.dm;
  else if (k.kind == mc::CONV_ROOM) s.room = !s.room;
  else s.toggleChannel(int(k.key));
  if (!s.on) s.on = true;
  sound::saveSettings();
  const bool on = convSounds(k);
  char t[64];
  if (k.kind == mc::CONV_DM) snprintf(t, sizeof(t), "%s", on ? L("Som nas diretas", "Sound for DMs") : L("Diretas sem som", "DMs muted"));
  else if (k.kind == mc::CONV_ROOM) snprintf(t, sizeof(t), "%s", on ? L("Som nas rooms", "Sound for rooms") : L("Rooms sem som", "Rooms muted"));
  else snprintf(t, sizeof(t), "%s: %s", convName(k), on ? L("com som", "sound on") : L("sem som", "muted"));
  toast(t);
}

// Posições das conversas no último desenho (para achar a linha de uma posição).
static int convPos[48], convPosN = 0;
static int convAt(int px) {
  for (int i = 0; i < convPosN; i++)
    if (convPos[i] + 18 > px) return i;  // a primeira com mais de metade à vista
  return convPosN ? convPosN - 1 : 0;
}

static void drawConvList() {
  ConvKey list[48];
  size_t n = buildConvList(list, 48);
  if (convSel >= int(n)) convSel = int(n) - 1;
  if (convSel < 0) convSel = 0;
  char buf[200], f[200];
  const int RH = 36, SH = 16, viewTop = TOP + 2, viewH = BOTTOM - viewTop;
  int pos[48], yy = 0;
  int secStart[3] = {-1, -1, -1};
  for (size_t i = 0; i < n; i++) {
    if (secStart[list[i].kind] < 0) { secStart[list[i].kind] = int(i); yy += SH; }
    pos[i] = yy;
    yy += RH;
  }
  (void)viewH;
  for (size_t i = 0; i < n; i++) convPos[i] = pos[i];
  convPosN = int(n);
  // a linha escolhida à vista, com o título da secção quando é a primeira
  const int selTop = n ? pos[convSel] - (secStart[list[convSel].kind] == convSel ? SH : 0) : 0;
  const ScrollRows sr = scrollBeginVar(convSel, int(n), yy, viewTop, BOTTOM, selTop, n ? pos[convSel] + RH : 0, convAt);
  const int scroll = sr.off;
  static const char* secPt[] = {"Canais", "Diretas", "Rooms"};
  static const char* secEn[] = {"Channels", "Direct", "Rooms"};
  for (int s = 0; s < 3; s++)
    if (secStart[s] >= 0) sectionLabel(8, viewTop + pos[secStart[s]] - SH - scroll + 8, (langEn ? secEn : secPt)[s]);
  for (size_t i = 0; i < n; i++) {
    const int y = viewTop + pos[i] - scroll;
    if (y + RH < viewTop || y > BOTTOM) continue;
    const ConvKey& k = list[i];
    const bool sel = sr.selected(int(i));
    hitAdd(0, y, W, RH, HK_ROW, int(i), &convSel, HF_DIRECT);
    if (sel) selRow(3, y + 1, W - 9, RH - 2, 6);
    if (k.kind == mc::CONV_CHANNEL) channelIcon(9, y + 7, 40, 22, int(k.key), F_TITLE);
    else keyBadge(9, y + 10, k.key, 40, 17);
    fit(convName(k), W - 120, f, sizeof(f), F_BOLD);
    txt(56, y + 6, f, C_TEXT, F_BOLD);
    int ix = 56 + txtW(f, F_BOLD) + 6;
    if (k.kind == mc::CONV_CHANNEL && !isPublic(int(k.key)) && !isHashtag(int(k.key))) { icLock(ix, y + 8, C_GOLD); ix += 14; }
    if (!convSounds(k)) { icBellOff(ix, y + 7, C_FAINT); ix += 16; }
    if (k.kind == mc::CONV_ROOM) {
      const mc::Session* s = NODE.session(k.key);
      if (s && s->state == mc::SS_OK) pill(ix, y + 5, L("ligado", "online"), C_ACCENT, C_ACCENT_D);
    }
    const Message* last = NODE.lastOf(k);
    if (last) {
      if (last->mine) snprintf(buf, sizeof(buf), "%s: %s", L("eu", "me"), last->text);
      else if (k.kind == mc::CONV_DM) snprintf(buf, sizeof(buf), "%s", last->text);
      else {
        char s[12];
        shortOf(last->authorName[0] ? last->authorName : "?", s, sizeof(s));
        snprintf(buf, sizeof(buf), "%s: %s", s, last->text);
      }
      fit(buf, W - 100, f, sizeof(f), F_SMALL);
      txt(56, y + 22, f, C_DIM, F_SMALL);
    } else {
      txt(56, y + 22, L("sem mensagens", "no messages"), C_FAINT, F_SMALL);
    }
    size_t un = NODE.unread(k);
    if (last) {
      char clock[16];
      if (last->epoch) fmtClock(last->epoch + platform::tzOffsetMin() * 60, clock, sizeof(clock));
      else fmtAge(millis() - last->ms, clock, sizeof(clock));
      txt(W - 13, y + 12, clock, un ? C_ACCENT : C_DIM, F_SMALL, textdatum_t::middle_right);
    }
    if (un) {
      snprintf(buf, sizeof(buf), "%u", unsigned(un));
      int w = max(15, txtW(buf, F_SMALLB) + 8);
      cv.fillRoundRect(W - 13 - w, y + 20, w, 12, 6, C_ACCENT);
      txt(W - 13 - w / 2, y + 26, buf, C_BG, F_SMALLB, textdatum_t::middle_center);
    }
    const bool nextIsRow = i + 1 < n && list[i + 1].kind == k.kind;
    if (!sel && nextIsRow && !sr.selected(int(i + 1))) cv.drawFastHLine(56, y + RH - 1, W - 66, C_LINE);
  }
  scrollEnd(sr);
  drawHint(L("\xE2\x86\x91\xE2\x86\x93|escolher;OK|abrir;M|som;Del|apagar",
             "\xE2\x86\x91\xE2\x86\x93|choose;OK|open;M|sound;Del|delete"));
}

static void statusText(const Message& m, char* out, size_t cap) {
  if (m.conv.kind == mc::CONV_CHANNEL) {
    if (m.status == mc::ST_FAILED) snprintf(out, cap, "%s", L("falhou", "failed"));
    else if (m.repeats) snprintf(out, cap, "%s %u\xC3\x97", L("repetida", "repeated"), m.repeats);
    else snprintf(out, cap, "%s", L("enviada, sem eco", "sent, no echo"));
    return;
  }
  switch (m.status) {
    case mc::ST_SENT:
    case mc::ST_REPEATED:
      if (m.attempt) snprintf(out, cap, "%s %u/%d", L("tentativa", "attempt"), m.attempt + 1, mc::DM_ATTEMPTS);
      else snprintf(out, cap, "%s%s", m.status == mc::ST_REPEATED ? L("retransmitida", "relayed") : L("enviada", "sent"),
                    m.flood ? L(" \xC2\xB7 inund.", " \xC2\xB7 flood") : "");
      break;
    case mc::ST_DELIVERED:
      if (m.ackMs) snprintf(out, cap, "%s \xC2\xB7 %.1f s", L("entregue", "delivered"), m.ackMs / 1000.0f);
      else snprintf(out, cap, "%s", L("entregue", "delivered"));
      break;
    case mc::ST_FAILED: snprintf(out, cap, "%s", L("sem ACK", "no ACK")); break;
    default: out[0] = 0;
  }
}

// ── respostas nos canais ── O MeshCore não tem campo de resposta: a app
// MeshCore põe "@[Nome] " no início do texto. Ao mostrar, o T-Deck procura a
// mensagem anterior desse nome na mesma conversa e cita-a, como no M-Powered.

static const Message* messageById(uint32_t id) {
  for (size_t i = NODE.messageCount(); i-- > 0;)
    if (NODE.messageAt(i).id == id) return &NODE.messageAt(i);
  return nullptr;
}
static const char* authorOf(const Message& m) { return m.mine ? NODE.name() : m.authorName[0] ? m.authorName : "?"; }

// "@[Nome] resto" → nome e o resto; false se não começa assim.
static bool parseMention(const char* t, char* name, size_t cap, const char** rest) {
  if (t[0] != '@' || t[1] != '[') return false;
  const char* e = strchr(t + 2, ']');
  if (!e || e == t + 2 || size_t(e - t - 2) >= cap) return false;
  memcpy(name, t + 2, size_t(e - t - 2));
  name[e - t - 2] = 0;
  *rest = e[1] == ' ' ? e + 2 : e + 1;
  return true;
}

// A mensagem citada: a última de "name" antes da mensagem i, na mesma conversa.
static const Message* quotedBefore(size_t i, const char* name) {
  const ConvKey& k = NODE.messageAt(i).conv;
  for (size_t j = i; j-- > 0;) {
    const Message& o = NODE.messageAt(j);
    if (o.conv == k && !strcmp(authorOf(o), name)) return &o;
  }
  return nullptr;
}

static int chatIndex(uint16_t* idx, int cap) {
  int n = 0;
  for (size_t i = NODE.messageCount(); i-- > 0 && n < cap;)
    if (NODE.messageAt(i).conv == chatKey) idx[n++] = uint16_t(i);
  return n;
}

static void drawChat() {
  char buf[160], f[160];
  const int hy = TOP + 11;
  if (chatKey.kind == mc::CONV_CHANNEL) {
    const int ch = int(chatKey.key);
    channelIcon(8, hy - 8, 17, 16, ch, F_BOLD);
    fit(NODE.channelName(ch), 150, f, sizeof(f), F_BOLD);
    txt(31, hy, f, C_TEXT, F_BOLD, textdatum_t::middle_left);
    const char* kind = isPublic(ch) ? L("canal p\xC3\xBA" "blico", "public channel")
                       : isHashtag(ch) ? L("canal hashtag", "hashtag channel") : L("canal privado", "private channel");
    snprintf(buf, sizeof(buf), "\xC2\xB7 %s", kind);
    txt(31 + txtW(f, F_BOLD) + 6, hy, buf, C_DIM, F_SMALL, textdatum_t::middle_left);
  } else {
    keyBadge(8, hy - 8, chatKey.key, 0, 16);
    int x = 8 + txtW(labelOf(chatKey.key), F_SMALLB) + 16;
    fit(NODE.contactName(chatKey.key), W - x - 110, f, sizeof(f), F_BOLD);
    txt(x, hy, f, C_TEXT, F_BOLD, textdatum_t::middle_left);
    x += txtW(f, F_BOLD) + 6;
    ContactInfo* c = NODE.contactByKey(chatKey.key);
    if (chatKey.kind == mc::CONV_ROOM) {
      const mc::Session* s = NODE.session(chatKey.key);
      snprintf(buf, sizeof(buf), "\xC2\xB7 room %s", s && s->state == mc::SS_OK ? L("(ligado)", "(online)") : L("(L = entrar)", "(L = log in)"));
    } else if (c) {
      char p[48];
      pathText(*c, p, sizeof(p));
      const bool routed = c->out_path_len != OUT_PATH_UNKNOWN && (c->out_path_len & 63);
      snprintf(buf, sizeof(buf), "\xC2\xB7 %s%s", routed ? "via " : "", p);
    } else {
      buf[0] = 0;
    }
    fit(buf, W - x - 6, f, sizeof(f), F_SMALL);
    txt(x, hy, f, C_DIM, F_SMALL, textdatum_t::middle_left);
  }
  cv.drawFastHLine(0, TOP + 22, W, C_LINE);
  static uint16_t (&idx)[mc::MAX_MSGS] = psram::cold<uint16_t[mc::MAX_MSGS]>();
  const int n = chatIndex(idx, mc::MAX_MSGS);
  const int bottom = BOTTOM - (replyTo ? 40 : 26);
  const auto msgId = [&](int k, uint32_t& epoch) {
    const Message& m = NODE.messageAt(idx[k]);
    epoch = m.epoch;
    return m.id ^ (m.author * 31u) ^ (m.ms * 2654435761u);
  };
  drawBubbles(n, msgSel, TOP + 23, bottom, msgId, [&](int k, Bubble& b) {
    const Message& m = NODE.messageAt(idx[k]);
    b.text = m.text;
    char who[32];
    const char* rest;
    if (chatKey.kind == mc::CONV_CHANNEL && parseMention(m.text, who, sizeof(who), &rest)) {
      b.text = rest;
      b.hasQuote = true;
      const Message* q = quotedBefore(idx[k], who);
      if (q) {
        const char* qt = q->text;
        char qn[32];
        const char* qr;
        if (parseMention(qt, qn, sizeof(qn), &qr)) qt = qr;  // citação de uma resposta: sem o @
        snprintf(b.quote, sizeof(b.quote), "%s: %s", who, qt);
      } else {
        snprintf(b.quote, sizeof(b.quote), "@%s", who);
      }
    }
    b.highlight = replyTo && m.id == replyTo;
    b.mine = m.mine;
    b.epoch = m.epoch;
    char clock[16];
    fmtClock(m.epoch ? m.epoch + platform::tzOffsetMin() * 60 : 0, clock, sizeof(clock));
    if (b.mine) {
      char st[48];
      statusText(m, st, sizeof(st));
      snprintf(b.meta, sizeof(b.meta), "%s \xC2\xB7 %s", clock, st);
    } else {
      char hops[24] = "";
      if (m.hops == 0) snprintf(hops, sizeof(hops), " \xC2\xB7 %s", L("direto", "direct"));
      else if (m.hops > 0) snprintf(hops, sizeof(hops), " \xC2\xB7 %d %s", m.hops, m.hops == 1 ? L("salto", "hop") : L("saltos", "hops"));
      else snprintf(hops, sizeof(hops), " \xC2\xB7 %s", L("rota direta", "direct route"));
      snprintf(b.meta, sizeof(b.meta), "%s%s \xC2\xB7 %.1f dB%s", m.cli ? "CLI \xC2\xB7 " : "", clock, m.snr, hops);
    }
    b.checks = !b.mine || m.status == mc::ST_FAILED ? 0
               : m.status == mc::ST_DELIVERED ? 2 : (m.status == mc::ST_REPEATED || m.repeats) ? 1 : 0;
    if (!b.mine) {
      b.showBadge = true;
      if (m.author && NODE.contactByKey(m.author)) {
        b.badgeId = m.author;
        snprintf(b.badgeText, sizeof(b.badgeText), "%s", labelOf(m.author));
      } else {
        const char* nm = m.authorName[0] ? m.authorName : "?";
        b.badgeId = nameHash(nm);
        shortOf(nm, b.badgeText, sizeof(b.badgeText));
      }
    }
    b.metaColor = C_DIM;
    if (b.mine && m.status == mc::ST_FAILED) b.metaColor = C_RED;
    else if (b.checks) b.metaColor = C_ACCENT;
    else if (b.mine && m.attempt) b.metaColor = C_ORANGE;
  });
  char rl[160];
  if (const Message* q = replyTo ? messageById(replyTo) : nullptr) {
    char qn[32];
    const char* qt = q->text;
    if (parseMention(qt, qn, sizeof(qn), &qt)) {}
    snprintf(rl, sizeof(rl), "%s %s: %s", L("a responder a", "replying to"), authorOf(*q), qt);
  } else {
    replyTo = 0;  // a mensagem já saiu da memória
  }
  composeBox(bottom, compose, replyTo ? rl : nullptr, MAX_TEXT_LEN - 30);
  drawHint(chatKey.kind == mc::CONV_ROOM
               ? L("Enter|publicar;\xE2\x86\x91\xE2\x86\x93|ler;Del|voltar", "Enter|post;\xE2\x86\x91\xE2\x86\x93|scroll;Del|back")
           : chatKey.kind == mc::CONV_CHANNEL
               ? (compose[0] ? L("Enter|enviar;\xE2\x86\x91\xE2\x86\x93|escolher;OK|acento;Del|apagar",
                                 "Enter|send;\xE2\x86\x91\xE2\x86\x93|select;OK|accent;Del|delete")
                              : L("Enter|enviar;\xE2\x86\x91\xE2\x86\x93|escolher;OK|responder;Del|voltar",
                                  "Enter|send;\xE2\x86\x91\xE2\x86\x93|select;OK|reply;Del|back"))
               : L("Enter|enviar;\xE2\x86\x91\xE2\x86\x93|ler;OK|acento;Del|voltar",
                   "Enter|send;\xE2\x86\x91\xE2\x86\x93|scroll;OK|accent;Del|back"));
}

static void handleMsgs(const InputEvent& ev) {
  if (!inChat) {
    static int delArmed = -1;  // Del uma vez avisa; a segunda (na mesma linha) apaga
    ConvKey list[48];
    size_t n = buildConvList(list, 48);
    if (ev.kind == IN_KEY && ev.key == 0x08 && n) {
      const ConvKey k = list[convSel];
      char t[64];
      if (delArmed != convSel) {
        delArmed = convSel;
        snprintf(t, sizeof(t), L("Del outra vez: apagar %s", "Del again: delete %s"), convName(k));
        toast(t);
        return;
      }
      delArmed = -1;
      NODE.deleteConversation(k);
      if (k.kind == mc::CONV_CHANNEL) snprintf(t, sizeof(t), L("%s: mensagens apagadas", "%s: messages deleted"), convName(k));
      else snprintf(t, sizeof(t), L("Conversa apagada", "Conversation deleted"));
      toast(t);  // a lista volta a ajustar convSel ao desenhar
      return;
    }
    delArmed = -1;
    if (ev.kind == IN_UP && convSel > 0) convSel--;
    else if (ev.kind == IN_DOWN && convSel + 1 < int(n)) convSel++;
    else if ((ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) && n) openChat(list[convSel]);
    else if (ev.kind == IN_KEY && (ev.key == 'm' || ev.key == 'M') && n) toggleConvSound(list[convSel]);
    return;
  }
  static uint16_t (&idx)[mc::MAX_MSGS] = psram::cold<uint16_t[mc::MAX_MSGS]>();
  const int total = chatIndex(idx, mc::MAX_MSGS);
  switch (ev.kind) {
    case IN_UP: if (msgSel + 1 < total) msgSel++; break;
    case IN_DOWN: if (msgSel >= 0) msgSel--; break;
    case IN_CLICK:
      if (compose[0] && cycleAccent(compose, sizeof(compose))) break;
      // num canal: responder à mensagem escolhida (outra vez = deixar de responder)
      if (chatKey.kind == mc::CONV_CHANNEL && msgSel >= 0 && msgSel < total) {
        const Message& m = NODE.messageAt(idx[msgSel]);
        replyTo = replyTo == m.id ? 0 : m.id;
      }
      break;
    case IN_KEY:
      if (ev.key == '\r') {
        if (!compose[0]) break;
        const Message* q = chatKey.kind == mc::CONV_CHANNEL && replyTo ? messageById(replyTo) : nullptr;
        char out[MAX_TEXT_LEN + 1];
        if (q) {
          // como a app MeshCore: "@[Nome] texto"
          if (snprintf(out, sizeof(out), "@[%s] %s", authorOf(*q), compose) > int(MAX_TEXT_LEN - 30)) {
            toast(L("Demasiado comprida para responder", "Too long to reply"));
            break;
          }
        } else {
          snprintf(out, sizeof(out), "%s", compose);
        }
        bool ok = chatKey.kind == mc::CONV_CHANNEL ? NODE.sendChannel(int(chatKey.key), out) : NODE.sendDm(chatKey.key, out);
        if (ok) { compose[0] = 0; chatToEnd(&msgSel); replyTo = 0; }
        else toast(L("N\xC3\xA3o foi poss\xC3\xADvel enviar", "Could not send"));
      } else if (ev.key == 0x08) {
        if (compose[0]) backspaceUtf8(compose);
        else if (replyTo) replyTo = 0;
        else if (msgSel >= 0) msgSel = -1;
        else inChat = false;
      } else if (!compose[0] && ev.key == 'L' && chatKey.kind == mc::CONV_ROOM) {
        focusKey = chatKey.key;
        tab = T_REPEATERS;
        rptDetail = true;
        rptMenuSel = 0;
      } else {
        appendKey(compose, sizeof(compose), ev.key, MAX_TEXT_LEN - 30);
      }
      break;
    default: break;
  }
  NODE.markRead(chatKey);
}

// ── Canais ouvidos ──────────────────────────────────────────────────────────
// Cada pacote de canal só traz 1 byte de hash. O nó guarda os hashes ouvidos e
// tenta dar-lhes nome (os canais configurados, o Public e uma lista de
// #hashtags comuns, mais os do cartão). Um canal privado ouve-se mas não se
// lê sem a chave. Procurar um #nome calcula a chave e testa-a nos pacotes.
static void refreshChannels() {
  chN = NODE.heardChannelCount();
  for (int i = 0; i < chN; i++) chOrder[i] = i;
  // configurados, depois descobertos, depois privados; dentro, o mais recente
  auto rank = [](const mc::HeardChannel& h) { return h.slot >= 0 ? 0 : h.known ? 1 : 2; };
  for (int i = 1; i < chN; i++)
    for (int j = i; j > 0; j--) {
      const mc::HeardChannel &a = NODE.heardChannel(chOrder[j - 1]), &b = NODE.heardChannel(chOrder[j]);
      if (rank(a) < rank(b) || (rank(a) == rank(b) && a.lastMs >= b.lastMs)) break;
      int t = chOrder[j]; chOrder[j] = chOrder[j - 1]; chOrder[j - 1] = t;
    }
  if (chSel >= chN) chSel = chN ? chN - 1 : 0;
}

// "lisboa" → "#lisboa"; "public" → "Public".
static void channelNameOf(const char* in, char* out, size_t cap) {
  while (*in == ' ') in++;
  if (!strcasecmp(in, "public")) { snprintf(out, cap, "Public"); return; }
  snprintf(out, cap, "%s%s", in[0] == '#' ? "" : "#", in);
  for (char* p = out + strlen(out); p > out && p[-1] == ' ';) *--p = 0;
}

static int configuredSlot(const char* name) {
  const mc::Config& c = mc::config();
  for (int i = 0; i < mc::CHANNELS; i++)
    if (c.channel[i].enabled && !strcasecmp(c.channel[i].name, name)) return i;
  return -1;
}

// Junta o canal às definições (primeiro lugar livre), grava e aplica.
static int addChannel(const char* name) {
  int slot = configuredSlot(name);
  if (slot >= 0) return slot;
  mc::Config& c = mc::config();
  for (int i = 0; i < mc::CHANNELS; i++) {
    if (c.channel[i].enabled) continue;
    mc::ChannelCfg& ch = c.channel[i];
    if (!mc::Node::keyForName(name, ch.secret)) return -1;
    snprintf(ch.name, sizeof(ch.name), "%s", name);
    ch.enabled = true;
    D.applyConfig();
    return i;
  }
  return -2;
}

static void openChannel(int slot) {
  ConvKey k;
  k.kind = mc::CONV_CHANNEL;
  k.key = uint32_t(slot);
  tab = T_MSGS;
  openChat(k);
}

static void addAndOpen(const char* name) {
  char buf[64];
  const int slot = addChannel(name);
  if (slot == -2) {
    toast(L("Sem lugares livres: apague um canal", "No free slots: delete a channel"));
  } else if (slot >= 0) {
    snprintf(buf, sizeof(buf), L("%s no canal %d", "%s on channel %d"), name, slot + 1);
    toast(buf);
    openChannel(slot);
  }
}

static void selectHeard(const char* name) {
  refreshChannels();
  for (int i = 0; i < chN; i++)
    if (!strcasecmp(NODE.heardChannel(chOrder[i]).name, name)) chSel = i;
}

// Enter na pesquisa: testa o nome (tal como foi escrito e em minúsculas).
static void searchChannel() {
  char name[32], low[32], buf[80];
  channelNameOf(chSearch, name, sizeof(name));
  if (strlen(name) < 2) return;
  snprintf(low, sizeof(low), "%s", name);
  if (low[0] == '#')
    for (char* p = low; *p; p++) *p = char(tolower(*p));
  const char* hit = nullptr;
  if (NODE.tryChannelName(name)) hit = name;
  else if (strcmp(low, name) && NODE.tryChannelName(low)) hit = low;
  chSearching = false;
  if (hit) {
    selectHeard(hit);
    chPending[0] = 0;
    snprintf(buf, sizeof(buf), configuredSlot(hit) >= 0 ? L("%s: j\xC3\xA1 o tem", "%s: already added") :
             L("Ouvido! %s \xC2\xB7 OK junta", "Heard! %s \xC2\xB7 OK adds"), hit);
    toast(buf);
  } else if (!strcmp(chPending, low)) {  // segunda vez: junta mesmo sem o ter ouvido
    chPending[0] = 0;
    chSearch[0] = 0;
    addAndOpen(low);
  } else {
    snprintf(chPending, sizeof(chPending), "%s", low);
    chSearching = true;
    snprintf(buf, sizeof(buf), L("%s ainda n\xC3\xA3o ouvido \xC2\xB7 Enter junta", "%s not heard yet \xC2\xB7 Enter adds"), low);
    toast(buf);
  }
}

static void drawChannels() {
  refreshChannels();
  char buf[96], f[96], a[32];
  int named = 0;
  for (int i = 0; i < chN; i++) named += NODE.heardChannel(i).known;
  if (chSearching || chSearch[0]) {
    const int bw = W - 12;
    cv.fillRoundRect(6, TOP + 1, bw, 17, 6, chSearching ? C_BLUE_D : C_PANEL);
    if (chSearching) cv.drawRoundRect(6, TOP + 1, bw, 17, 6, C_BLUE);
    snprintf(buf, sizeof(buf), "%s: %s%s", L("Procurar canal", "Find channel"), chSearch[0] == '#' || !chSearch[0] ? "" : "#",
             chSearch);
    fit(buf, bw - 20, f, sizeof(f), F_SMALL);
    txt(12, TOP + 10, f, C_TEXT, F_SMALL, textdatum_t::middle_left);
    if (chSearching) cv.fillRect(12 + txtW(f, F_SMALL) + 1, TOP + 4, 2, 11, C_ACCENT);
  } else {
    snprintf(buf, sizeof(buf), "%d %s", chN, chN == 1 ? L("canal ouvido", "channel heard") : L("canais ouvidos", "channels heard"));
    txt(8, TOP + 10, buf, C_TEXT, F_BOLD, textdatum_t::middle_left);
    snprintf(a, sizeof(a), "\xC2\xB7 %d %s", named, L("com nome", "named"));
    txt(8 + txtW(buf, F_BOLD) + 6, TOP + 10, a, C_DIM, F_SMALL, textdatum_t::middle_left);
    const char* s = L("B procurar", "B find");
    pill(W - 8 - txtW(s, F_SMALL) - 12, TOP + 3, s, C_MC, C_BLUE_D);
  }
  const int y0 = TOP + 20, RH = 36;
  const int visible = (BOTTOM - y0) / RH;
  if (!chN) {
    txt(W / 2, 92, L("Ainda n\xC3\xA3o se ouviu nenhum canal.", "No channel heard yet."), C_DIM, F_BODY, textdatum_t::top_center);
    txt(W / 2, 112, L("Cada mensagem de grupo no ar aparece aqui,", "Every group message on the air shows up here,"), C_FAINT,
        F_SMALL, textdatum_t::top_center);
    txt(W / 2, 126, L("mesmo de canais que n\xC3\xA3o tem.", "even from channels you don't have."), C_FAINT, F_SMALL,
        textdatum_t::top_center);
  }
  const ScrollRows sr = scrollBegin(chSel, chTop, chN, 1, RH, y0, BOTTOM);
  for (int i = sr.first; i < sr.last; i++) {
    const mc::HeardChannel& h = NODE.heardChannel(chOrder[i]);
    const int y = sr.y(i);
    const bool sel = sr.selected(i);
    hitAdd(0, y, W, RH, HK_ROW, i, &chSel, HF_DIRECT);
    if (sel) {
      selRow(3, y + 1, W - 9, RH - 2, 6);
    }
    snprintf(a, sizeof(a), "%02X", h.hash);
    badge(9, y + 10, a, h.known ? C_BLUE_D : C_PANEL, 30, 17, h.known ? C_BLUE : C_DIM, F_SMALLB);
    const char* st;
    uint16_t stc, stbg;
    // já nas definições / OK junta-o / sem chave (letra pequena: o nome é o que importa)
    if (h.slot >= 0) { st = L("adicionado", "added"); stc = C_ACCENT; stbg = C_ACCENT_D; }
    else if (h.known) { st = L("adicionar", "add"); stc = C_GOLD; stbg = C_GOLD_D; }
    else { st = L("privado", "private"); stc = C_DIM; stbg = C_PANEL; }
    const int sw = badge(46, y + 6, st, stbg, 0, 11, stc, F_SMALL) + 6;
    fit(h.known ? h.name : L("canal sem nome", "unnamed channel"), W - 150 - sw, f, sizeof(f), F_BOLD);
    txt(46 + sw, y + 5, f, h.known ? C_TEXT : C_DIM, F_BOLD);
    if (h.known && h.text[0]) snprintf(buf, sizeof(buf), "%s", h.text);
    else if (h.known) snprintf(buf, sizeof(buf), "%s", L("sem texto", "no text"));
    else snprintf(buf, sizeof(buf), "%s", L("cifrado \xC2\xB7 precisa da chave ou do #nome", "encrypted \xC2\xB7 needs the key or #name"));
    // à direita: pacotes em cima; sinal e idade em baixo. O texto acaba antes deles.
    char ageS[16], snrS[16];
    const uint32_t age = millis() - h.lastMs;
    fmtAge(age, ageS, sizeof(ageS));
    snprintf(snrS, sizeof(snrS), "%.1f dB", h.snr);
    const int ageW = txtW(ageS, F_SMALL), rightW = ageW + 8 + txtW(snrS, F_SMALL);
    char msg[96];
    snprintf(msg, sizeof(msg), "%s", buf);
    fit(msg, W - 13 - rightW - 10 - 46, f, sizeof(f), F_SMALL);
    txt(46, y + 21, f, h.known ? C_DIM : C_FAINT, F_SMALL);
    snprintf(buf, sizeof(buf), "%u %s", unsigned(h.packets), h.packets == 1 ? L("pacote", "packet") : L("pacotes", "packets"));
    txt(W - 13, y + 11, buf, C_DIM, F_SMALL, textdatum_t::middle_right);
    txt(W - 13, y + 27, ageS, freshColor(age), F_SMALL, textdatum_t::middle_right);
    txt(W - 13 - ageW - 8, y + 27, snrS, snrColor(h.snr), F_SMALL, textdatum_t::middle_right);
    const bool nextSel = sr.selected(i + 1);
    if (!sel && !nextSel && i + 1 < chN) cv.drawFastHLine(46, y + RH, W - 56, C_LINE);
  }
  scrollEnd(sr);
  if (chSearching) drawHint(L("escreva|#nome;Enter|testar;Del|apagar", "type|#name;Enter|test;Del|delete"));
  else if (chN && NODE.heardChannel(chOrder[chSel]).slot >= 0) drawHint(L("OK|abrir;B|procurar #nome;\xE2\x86\x90\xE2\x86\x92|separador", "OK|open;B|find #name;\xE2\x86\x90\xE2\x86\x92|tab"));
  else if (chN && NODE.heardChannel(chOrder[chSel]).known) drawHint(L("OK|juntar e abrir;B|procurar #nome;\xE2\x86\x90\xE2\x86\x92|separador", "OK|add & open;B|find #name;\xE2\x86\x90\xE2\x86\x92|tab"));
  else drawHint(L("B|procurar #nome;\xE2\x86\x90\xE2\x86\x92|separador", "B|find #name;\xE2\x86\x90\xE2\x86\x92|tab"));
}

static void handleChannels(const InputEvent& ev) {
  refreshChannels();
  if (chSearching) {
    if (ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) searchChannel();
    else if (ev.kind == IN_KEY && ev.key == 0x1B) chSearching = false;
    else if (ev.kind == IN_KEY && ev.key == 0x08) {
      if (chSearch[0]) backspaceUtf8(chSearch);
      else chSearching = false;
      chPending[0] = 0;
    } else if (ev.kind == IN_KEY && ev.key > ' ') {
      appendKey(chSearch, sizeof(chSearch), ev.key, sizeof(chSearch) - 1);
      chPending[0] = 0;
    }
    return;
  }
  if (ev.kind == IN_KEY && (ev.key == 'b' || ev.key == 'B' || ev.key == '/' || ev.key == '#')) {
    chSearching = true;
    chSearch[0] = 0;
    chPending[0] = 0;
    return;
  }
  if (ev.kind == IN_KEY && ev.key == 0x08 && chSearch[0]) { chSearch[0] = 0; return; }
  if (ev.kind == IN_UP && chSel > 0) chSel--;
  else if (ev.kind == IN_DOWN && chSel + 1 < chN) chSel++;
  else if ((ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) && chN) {
    const mc::HeardChannel& h = NODE.heardChannel(chOrder[chSel]);
    if (h.slot >= 0) openChannel(h.slot);
    else if (h.known) { char n[32]; snprintf(n, sizeof(n), "%s", h.name); addAndOpen(n); }
    else toast(L("Privado: pe\xC3\xA7" "a a chave e junte-o em Configura\xC3\xA7\xC3\xA3o", "Private: ask for the key, add it in Settings"));
  }
}

// ── Mapa ────────────────────────────────────────────────────────────────────
static MapSeg mapSegs[16];

// Repetidor com posição cujo hash (os primeiros hs bytes da chave) é h.
static ContactInfo* repeaterAt(const uint8_t* h, int hs) {
  ContactInfo t;
  for (int k = 0; k < NODE.contactCount(); k++)
    if (NODE.contactAt(k, t) && (t.type == ADV_TYPE_REPEATER || t.type == ADV_TYPE_ROOM) &&
        memcmp(t.id.pub_key, h, size_t(hs)) == 0 && hasPos(t))
      return NODE.contactByKey(mc::Node::keyOf(t.id.pub_key));
  return nullptr;
}

static MapScene buildScene() {
  static MapPt (&mapPts)[MAX_CONTACTS + mc::MAX_DISCOVERED] = psram::cold<MapPt[MAX_CONTACTS + mc::MAX_DISCOVERED]>();
  MapScene s;
  const GpsState g = myPos();
  s.haveMe = g.fix;
  s.myLat = g.lat;
  s.myLon = g.lon;
  int n = 0;
  ContactInfo c;
  const ContactInfo* focus = nullptr;
  for (int i = 0; i < NODE.contactCount() && n < MAX_CONTACTS; i++) {
    if (!NODE.contactAt(i, c) || !hasPos(c)) continue;
    const uint32_t key = mc::Node::keyOf(c.id.pub_key);
    MapPt& p = mapPts[n];
    p.lat = latOf(c);
    p.lon = lonOf(c);
    p.id = key;
    shortOf(c.name, p.label, sizeof(p.label));
    p.focus = key == focusKey;
    const mc::ContactExtra* x = NODE.extra(key);
    if (p.focus) { p.color = C_ACCENT; s.focus = n; focus = NODE.contactByKey(key); }
    else if (x && x->heardMs && millis() - x->heardMs < 5000) p.color = C_CYAN;
    else if (c.type == ADV_TYPE_REPEATER) p.color = C_GOLD;
    else if (c.type == ADV_TYPE_ROOM) p.color = C_PURPLE;
    else p.color = nodeColor(key);
    n++;
  }
  // descobertos (ainda não adicionados), mais apagados
  for (int i = 0; i < NODE.discoveredCount() && n < int(sizeof(mapPts) / sizeof(mapPts[0])); i++) {
    const ContactInfo& d = NODE.discoveredAt(i);
    if (!hasPos(d) || NODE.contactByKey(mc::Node::keyOf(d.id.pub_key))) continue;
    MapPt& p = mapPts[n++];
    p = MapPt();
    p.lat = latOf(d);
    p.lon = lonOf(d);
    p.id = mc::Node::keyOf(d.id.pub_key);
    shortOf(d.name, p.label, sizeof(p.label));
    p.color = C_FAINT;
  }
  s.pts = mapPts;
  s.n = n;
  // O caminho do contacto escolhido, repetidor a repetidor: o de saída (rota
  // direta, verde vivo e grosso) ou, sem ele, o que o último advert fez (verde
  // escuro, fino). Um repetidor que não se sabe onde está salta-se e a linha
  // até ao seguinte fica tracejada.
  int ns = 0;
  auto walk = [&](const uint8_t* path, int hops, int hs, bool fromMe, bool thick) {
    // cadeia: 0 = quem começa, 1 … hops = repetidores, hops + 1 = quem acaba
    auto pos = [&](int i, double& la, double& lo) {
      const bool me = fromMe ? i == 0 : i == hops + 1;
      if (me) { la = g.lat; lo = g.lon; return g.fix; }
      if (i == 0 || i == hops + 1) { la = latOf(*focus); lo = lonOf(*focus); return true; }
      ContactInfo* r = repeaterAt(&path[(i - 1) * hs], hs);
      if (!r) return false;
      la = latOf(*r);
      lo = lonOf(*r);
      return true;
    };
    ns += routeSegs(mapSegs + ns, int(sizeof(mapSegs) / sizeof(mapSegs[0])) - ns, hops + 2, pos, nullptr, thick);
  };
  if (focus && hasPos(*focus)) {
    if (focus->out_path_len != OUT_PATH_UNKNOWN) {
      walk(focus->out_path, focus->out_path_len & 63, (focus->out_path_len >> 6) + 1, true, true);
    } else {
      // o advert veio do contacto até nós: advertPath[0] é o repetidor mais perto dele
      const mc::ContactExtra* x = NODE.extra(mc::Node::keyOf(focus->id.pub_key));
      if (x && x->hops >= 0 && x->hops == x->advertHopsKept())
        walk(x->advertPath, x->advertHopsKept(), x->advertHashSize(), false, false);
    }
  }
  s.segs = mapSegs;
  s.ns = ns;
  return s;
}

static void focusCard() {
  ContactInfo* c = NODE.contactByKey(focusKey);
  if (!c) return;
  const GpsState g = myPos();
  char sub[96], p[48];
  distBearingAge(g.fix, g.lat, g.lon, hasPos(*c), latOf(*c), lonOf(*c), ageOf(*c) == 0xFFFFFFFF ? 0 : ageOf(*c), sub, sizeof(sub));
  pathText(*c, p, sizeof(p));
  if (strlen(sub) + strlen(p) + 4 < sizeof(sub)) snprintf(sub + strlen(sub), sizeof(sub) - strlen(sub), " \xC2\xB7 %s", p);
  mapCard(focusKey, labelOf(focusKey), c->name, sub);
}

static void drawMap() {
  MapScene s = buildScene();
  if (!drawMapScene(s, mapZoom, mapKmPerPx)) {
    drawHint(L("\xE2\x86\x91\xE2\x86\x93|zoom;OK|pr\xC3\xB3ximo", "\xE2\x86\x91\xE2\x86\x93|zoom;OK|next"));
    return;
  }
  focusCard();
  drawHint(L("\xE2\x86\x91\xE2\x86\x93|zoom;0|auto;OK|pr\xC3\xB3ximo;Enter|detalhes",
             "\xE2\x86\x91\xE2\x86\x93|zoom;0|auto;OK|next;Enter|details"));
}

static void focusNextWithPos() {
  const int n = NODE.contactCount();
  int start = 0;
  ContactInfo c;
  for (int i = 0; i < n; i++)
    if (NODE.contactAt(i, c) && mc::Node::keyOf(c.id.pub_key) == focusKey) start = i + 1;
  for (int k = 0; k < n; k++)
    if (NODE.contactAt((start + k) % n, c) && hasPos(c)) { focusKey = mc::Node::keyOf(c.id.pub_key); return; }
}

static void showContact(uint32_t key) {
  conFilter = 0;
  refreshContacts();
  for (int i = 0; i < conN; i++)
    if (conOrder[i] == key) { conSel = i; conDetail = true; conMenuSel = 0; tab = T_CONTACTS; }
}

static void handleMap(const InputEvent& ev) {
  MapScene s = buildScene();
  if (handleMapZoom(s, ev, mapZoom, mapKmPerPx)) return;
  if (ev.kind == IN_CLICK) focusNextWithPos();
  else if (ev.kind == IN_KEY && ev.key == '\r' && focusKey) showContact(focusKey);
}

// ── Navegação ───────────────────────────────────────────────────────────────
static int navList(uint32_t* out, int cap) {
  const GpsState g = myPos();
  ContactInfo c;
  struct E { uint32_t k; double d; } e[MAX_CONTACTS];
  int n = 0;
  for (int i = 0; i < NODE.contactCount() && n < cap; i++) {
    if (!NODE.contactAt(i, c) || !hasPos(c)) continue;
    e[n].k = mc::Node::keyOf(c.id.pub_key);
    e[n].d = g.fix ? haversineKm(g.lat, g.lon, latOf(c), lonOf(c)) : 0;
    n++;
  }
  for (int i = 1; i < n; i++)
    for (int j = i; j > 0 && e[j].d < e[j - 1].d; j--) std::swap(e[j], e[j - 1]);
  for (int i = 0; i < n; i++) out[i] = e[i].k;
  return n;
}

static void drawNav() {
  const GpsState& g = gps::state();
  char buf[96], f[64];
  const int cx = 82, cy = TOP + 95, R = 70;
  const bool moving = g.fix && g.speedKmh > 3;
  // Definição "Bússola": segue o rumo do GPS (em movimento) ou norte sempre em cima.
  const bool courseUp = moving && !mc::config().compass;
  const float up = courseUp ? g.courseDeg : 0;
  drawCompass(cx, cy, R, up);
  if (moving && !courseUp) drawCourseMark(cx, cy, R, g.courseDeg);
  ContactInfo* t = NODE.contactByKey(focusKey);
  const int x0 = 166;
  int y = TOP + 6;
  if (t) {
    keyBadge(x0, y, focusKey, 0, 16);
    int bx = x0 + txtW(labelOf(focusKey), F_SMALLB) + 16;
    fit(t->name, W - bx - 6, f, sizeof(f), F_BOLD);
    txt(bx, y + 8, f, C_TEXT, F_BOLD, textdatum_t::middle_left);
  }
  y += 22;
  if (t && hasPos(*t) && g.fix) {
    double km = haversineKm(g.lat, g.lon, latOf(*t), lonOf(*t));
    double brg = bearingDeg(g.lat, g.lon, latOf(*t), lonOf(*t));
    float rel = float(brg) - up;
    const float relCourse = float(brg) - (moving ? g.courseDeg : 0);  // à frente = no nosso rumo
    bool ahead = fabsf(fmodf(relCourse + 540.0f, 360.0f) - 180.0f) < 15;
    uint16_t col = ahead || !moving ? C_ACCENT : C_GOLD;
    drawNeedle(cx, cy, R, rel, col);
    y = drawDistance(x0, y, km, brg, col);
    char age[16];
    fmtAgeSafe(ageOf(*t), age, sizeof(age));
    snprintf(buf, sizeof(buf), "advert %s %s", L("h\xC3\xA1", "ago"), age);
    if (!langEn) snprintf(buf, sizeof(buf), "advert h\xC3\xA1 %s", age);
    else snprintf(buf, sizeof(buf), "advert %s ago", age);
    txt(x0, y, buf, C_DIM, F_SMALL);
    y += 13;
    char p[40];
    pathText(*t, p, sizeof(p), false);
    snprintf(buf, sizeof(buf), "%s \xC2\xB7 %s", typeName(t->type), p);
    txt(x0, y, buf, C_DIM, F_SMALL);
    y += 13;
    txt(x0, y, courseUp ? L("cima = curso GPS", "up = GPS course") : moving ? L("cima = norte \xC2\xB7 rumo a amarelo", "up = north \xC2\xB7 course in yellow") : L("cima = norte", "up = north"), C_FAINT, F_SMALL);
  } else {
    cv.fillCircle(cx, cy, 5, C_TEXT);
    txt(x0, y + 4, t ? (!g.fix ? L("\xC3\x80 espera de GPS", "Waiting for GPS fix") : L("Sem posi\xC3\xA7\xC3\xA3o", "No position"))
                     : L("Nenhum contacto escolhido", "No contact chosen"),
        C_DIM, F_BODY);
    txt(x0, y + 22, L("\xE2\x86\x91\xE2\x86\x93 escolhe um contacto", "\xE2\x86\x91\xE2\x86\x93 to pick a contact"), C_FAINT, F_SMALL);
  }
  gpsCard(x0, BOTTOM - 50);
  drawHint(L("\xE2\x86\x91\xE2\x86\x93|outro;M|ver no mapa;OK|detalhes", "\xE2\x86\x91\xE2\x86\x93|other;M|on map;OK|details"));
}

static void handleNav(const InputEvent& ev) {
  static uint32_t list[MAX_CONTACTS];
  int n = navList(list, MAX_CONTACTS);
  if (!n) return;
  int cur = -1;
  for (int i = 0; i < n; i++)
    if (list[i] == focusKey) cur = i;
  if (ev.kind == IN_UP) focusKey = list[cur <= 0 ? n - 1 : cur - 1];
  else if (ev.kind == IN_DOWN) focusKey = list[cur < 0 || cur + 1 >= n ? 0 : cur + 1];
  else if (ev.kind == IN_KEY && (ev.key == 'm' || ev.key == 'M')) tab = T_MAP;
  else if ((ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) && focusKey) showContact(focusKey);
}

// ── Repetidores e rooms ─────────────────────────────────────────────────────
// Entrar com palavra-passe (ou como convidado, vazia), ver o estado do
// repetidor (bateria, ruído, tráfego) e, nas rooms, ler e publicar.
static uint32_t rptOrder[MAX_CONTACTS];
static int rptN = 0;
static char password[24] = "";

static void refreshRepeaters() {
  ContactInfo c;
  rptN = 0;
  // primeiro os repetidores, depois as rooms; cada grupo pelo mais recente
  for (uint8_t type : {uint8_t(ADV_TYPE_REPEATER), uint8_t(ADV_TYPE_ROOM)}) {
    const int first = rptN;
    for (int i = 0; i < NODE.contactCount() && rptN < MAX_CONTACTS; i++)
      if (NODE.contactAt(i, c) && c.type == type) rptOrder[rptN++] = mc::Node::keyOf(c.id.pub_key);
    for (int i = first + 1; i < rptN; i++)
      for (int j = i; j > first && ageOf(*NODE.contactByKey(rptOrder[j])) < ageOf(*NODE.contactByKey(rptOrder[j - 1])); j--)
        std::swap(rptOrder[j], rptOrder[j - 1]);
  }
  if (rptSel >= rptN) rptSel = rptN ? rptN - 1 : 0;
}

static void sessionPill(int x, int y, const mc::Session* s, bool right = false) {
  const char* t;
  uint16_t fg, bg;
  if (!s || s->state == mc::SS_NONE) { t = L("sem sess\xC3\xA3o", "no session"); fg = C_DIM; bg = C_LINE; }
  else if (s->state == mc::SS_LOGGING_IN) { t = L("a entrar\xE2\x80\xA6", "logging in\xE2\x80\xA6"); fg = C_GOLD; bg = C_GOLD_D; }
  else if (s->state == mc::SS_OK) { t = (s->perms & 1) ? "admin" : L("convidado", "guest"); fg = C_ACCENT; bg = C_ACCENT_D; }
  else if (s->state == mc::SS_FAILED) { t = L("recusado", "refused"); fg = C_RED; bg = C_RED_D; }
  else { t = L("sem resposta", "no reply"); fg = C_ORANGE; bg = C_GOLD_D; }
  int w = txtW(t, F_SMALL) + 12;
  pill(right ? x - w : x, y, t, fg, bg);
}

static void fmtUptime(uint32_t s, char* out, size_t cap) {
  if (s >= 86400) snprintf(out, cap, "%lud %luh", (unsigned long)(s / 86400), (unsigned long)(s % 86400 / 3600));
  else if (s >= 3600) snprintf(out, cap, "%luh %lum", (unsigned long)(s / 3600), (unsigned long)(s % 3600 / 60));
  else snprintf(out, cap, "%lum", (unsigned long)(s / 60));
}

static constexpr int RPT_MENU_N = 4;

static void drawRepeaterDetail(ContactInfo& c) {
  const uint32_t key = mc::Node::keyOf(c.id.pub_key);
  const mc::Session* s = NODE.session(key);
  char buf[96], f[96], a[48];
  int y = TOP + 4;
  cv.fillRoundRect(6, y, W - 12, 40, 8, C_PANEL);
  keyBadge(14, y + 8, key, 40, 24, F_BOLD);
  fit(c.name, W - 170, f, sizeof(f), F_BOLD);
  txt(62, y + 5, f, C_TEXT, F_BOLD);
  pathText(c, a, sizeof(a));
  snprintf(buf, sizeof(buf), "%s \xC2\xB7 %s", typeName(c.type), a);
  if (s && s->hasStatus) {
    char age[16];
    fmtAge(millis() - s->statusMs, age, sizeof(age));
    snprintf(buf + strlen(buf), sizeof(buf) - strlen(buf), " \xC2\xB7 %s %s", L("estado", "status"), age);
  }
  fit(buf, W - 150, f, sizeof(f), F_SMALL);
  txt(62, y + 22, f, C_DIM, F_SMALL);
  sessionPill(W - 14, y + 13, s, true);
  y += 46;
  if (s && s->hasStatus) {
    const mc::RepeaterStats& st = s->st;
    const int gw = (W - 16 - 2 * 6) / 3, gh = 46;
    snprintf(buf, sizeof(buf), "%.2f V", st.batt_milli_volts / 1000.0f);
    fmtUptime(st.total_up_time_secs, a, sizeof(a));
    char sub[32];
    snprintf(sub, sizeof(sub), "%s %s", L("ligado h\xC3\xA1", "up"), a);
    kpi(8, y, gw, gh, L("Bateria", "Battery"), buf, sub, battVoltColor(st.batt_milli_volts / 1000.0f));
    snprintf(buf, sizeof(buf), "%d dBm", st.noise_floor);
    snprintf(sub, sizeof(sub), "SNR %.1f \xC2\xB7 %d", st.last_snr / 4.0f, st.last_rssi);
    kpi(8 + gw + 6, y, gw, gh, L("Ru\xC3\xAD" "do", "Noise floor"), buf, sub, noiseColor(st.noise_floor));
    fmtUptime(st.total_air_time_secs, a, sizeof(a));
    snprintf(buf, sizeof(buf), "%s", a);
    snprintf(sub, sizeof(sub), "%s %u", L("fila", "queue"), st.curr_tx_queue_len);
    kpi(8 + 2 * (gw + 6), y, gw, gh, "Airtime TX", buf, sub, C_GOLD);
    y += gh + 5;
    cv.fillRoundRect(8, y, W - 16, 3 * 21 + 2, 7, C_PANEL);
    snprintf(buf, sizeof(buf), "%lu / %lu", (unsigned long)st.n_packets_recv, (unsigned long)st.n_packets_sent);
    kvRow(8, y + 1, W - 16, L("Pacotes RX / TX", "Packets RX / TX"), buf);
    snprintf(buf, sizeof(buf), "%lu / %lu \xC2\xB7 %lu / %lu", (unsigned long)st.n_recv_flood, (unsigned long)st.n_recv_direct,
             (unsigned long)st.n_sent_flood, (unsigned long)st.n_sent_direct);
    kvRow(8, y + 22, W - 16, L("Inund./direto RX \xC2\xB7 TX", "Flood/direct RX \xC2\xB7 TX"), buf);
    snprintf(buf, sizeof(buf), "%u / %u", st.n_flood_dups, st.n_direct_dups);
    kvRow(8, y + 43, W - 16, L("Duplicados (inund. / direto)", "Duplicates (flood / direct)"), buf, C_TEXT, false);
    y += 3 * 21 + 6;
  } else {
    cv.fillRoundRect(8, y, W - 16, 52, 7, C_PANEL);
    txt(W / 2, y + 14, s && s->statusPending ? L("A pedir o estado\xE2\x80\xA6", "Requesting status\xE2\x80\xA6")
                                             : L("Sem estado. Entra e pede o estado (S).", "No status yet. Log in, then S."),
        C_DIM, F_BODY, textdatum_t::middle_center);
    txt(W / 2, y + 34, L("Palavra-passe vazia = convidado (se o repetidor deixar)", "Empty password = guest (if allowed)"),
        C_FAINT, F_SMALL, textdatum_t::middle_center);
    y += 58;
  }
  // palavra-passe e acções
  const int aw = (W - 12 - 3 * 5) / 4;
  for (int i = 0; i < RPT_MENU_N; i++) {
    int ax = 6 + i * (aw + 5);
    bool sel = i == rptMenuSel;
    hitAdd(ax, y, aw, 21, HK_ROW, i, &rptMenuSel, HF_DIRECT);
    cv.fillRoundRect(ax, y, aw, 21, 6, sel ? C_ACCENT_D : C_PANEL);
    if (sel) cv.drawRoundRect(ax, y, aw, 21, 6, C_ACCENT);
    const char* label = "";
    switch (i) {
      case 0: label = s && s->state == mc::SS_OK ? L("Reentrar", "Re-login") : L("Entrar", "Log in"); break;
      case 1: label = L("Estado", "Status"); break;
      case 2: label = c.type == ADV_TYPE_ROOM ? L("Abrir room", "Open room") : L("Repor rota", "Reset path"); break;
      case 3: label = L("Sair", "Log out"); break;
    }
    fit(label, aw - 10, f, sizeof(f), F_SMALL);
    txt(ax + aw / 2, y + 11, f, sel ? C_ACCENT : C_TEXT, F_SMALL, textdatum_t::middle_center);
  }
  if (pwEditing) {
    const int py = BOTTOM - 24;
    cv.fillRoundRect(6, py, W - 12, 21, 10, C_PANEL2);
    cv.drawRoundRect(6, py, W - 12, 21, 10, C_ACCENT);
    txt(16, py + 11, L("Palavra-passe:", "Password:"), C_DIM, F_SMALL, textdatum_t::middle_left);
    char mask[32];
    size_t n = strlen(password);
    for (size_t i = 0; i < n && i < sizeof(mask) - 1; i++) mask[i] = '*';
    mask[n < sizeof(mask) - 1 ? n : sizeof(mask) - 1] = 0;
    int mx = 16 + txtW(L("Palavra-passe:", "Password:"), F_SMALL) + 8;
    txt(mx, py + 11, mask, C_TEXT, F_BOLD, textdatum_t::middle_left);
    cv.fillRect(mx + txtW(mask, F_BOLD) + 1, py + 5, 2, 12, C_ACCENT);
    drawHint(L("Enter|entrar;Del|apagar", "Enter|log in;Del|delete"));
  } else {
    drawHint(L("\xE2\x86\x91\xE2\x86\x93|escolher;OK|executar;S|estado;Del|voltar", "\xE2\x86\x91\xE2\x86\x93|choose;OK|run;S|status;Del|back"));
  }
}

static void drawRepeaters() {
  refreshRepeaters();
  if (rptDetail) {
    ContactInfo* c = NODE.contactByKey(focusKey);
    if (c && isServer(c->type)) { drawRepeaterDetail(*c); return; }
    rptDetail = false;
  }
  char buf[96], f[96], a[48];
  const int y0 = TOP + 2, RH = 32;
  const int visible = (BOTTOM - y0) / RH;
  if (!rptN) {
    txt(W / 2, 96, L("Nenhum repetidor ou room ouvido.", "No repeaters or rooms heard."), C_DIM, F_BODY, textdatum_t::top_center);
    txt(W / 2, 116, L("Aparecem quando se ouve o advert deles.", "They appear when their advert is heard."), C_FAINT, F_SMALL,
        textdatum_t::top_center);
  }
  const ScrollRows sr = scrollBegin(rptSel, rptTop, rptN, 1, RH, y0, BOTTOM);
  for (int i = sr.first; i < sr.last; i++) {
    const uint32_t key = rptOrder[i];
    ContactInfo* c = NODE.contactByKey(key);
    if (!c) continue;
    const mc::Session* s = NODE.session(key);
    const int y = sr.y(i);
    const bool sel = sr.selected(i);
    hitAdd(0, y, W, RH, HK_ROW, i, &rptSel, HF_DIRECT);
    if (sel) {
      selRow(3, y + 1, W - 9, RH - 2, 6);
    }
    keyBadge(9, y + 8, key, 40, 17);
    fit(c->name, W - 200, f, sizeof(f), F_BOLD);
    txt(56, y + 5, f, C_TEXT, F_BOLD);
    int tw = badge(56, y + 18, c->type == ADV_TYPE_ROOM ? "ROOM" : "RPT", typeColorD(c->type), 0, 11, typeColor(c->type), F_SMALLB) + 5;
    pathText(*c, a, sizeof(a));
    if (s && s->hasStatus) snprintf(buf, sizeof(buf), "%.2f V \xC2\xB7 %s", s->st.batt_milli_volts / 1000.0f, a);
    else snprintf(buf, sizeof(buf), "%s", a);
    fit(buf, W - 190 - tw, f, sizeof(f), F_SMALL);
    txt(56 + tw, y + 18, f, C_DIM, F_SMALL);
    sessionPill(W - 13, y + 4, s, true);
    fmtAgeSafe(ageOf(*c), buf, sizeof(buf));
    txt(W - 13, y + 23, buf, freshColor(ageOf(*c)), F_SMALL, textdatum_t::middle_right);
    const mc::ContactExtra* x = NODE.extra(key);
    if (x && x->heardMs) {
      snprintf(a, sizeof(a), "%.1f dB", x->snr);
      txt(W - 13 - txtW(buf, F_SMALL) - 8, y + 23, a, snrColor(x->snr), F_SMALL, textdatum_t::middle_right);
    }
    const bool nextSel = sr.selected(i + 1);
    if (!sel && !nextSel && i + 1 < rptN) cv.drawFastHLine(56, y + RH, W - 66, C_LINE);
  }
  scrollEnd(sr);
  drawHint(L("OK|abrir;S|pedir estado;\xE2\x86\x90\xE2\x86\x92|separador", "OK|open;S|request status;\xE2\x86\x90\xE2\x86\x92|tab"));
}

static void rptAction(int a, ContactInfo& c) {
  const uint32_t key = mc::Node::keyOf(c.id.pub_key);
  switch (a) {
    case 0: pwEditing = true; password[0] = 0; break;
    case 1:
      toast(NODE.requestStatus(key) ? L("Pedido de estado enviado", "Status requested") : L("Erro ao enviar", "Send error"));
      break;
    case 2:
      if (c.type == ADV_TYPE_ROOM) {
        ConvKey k;
        k.kind = mc::CONV_ROOM;
        k.key = key;
        tab = T_MSGS;
        openChat(k);
      } else {
        NODE.resetPath(key);
        toast(L("Caminho esquecido", "Path reset"));
      }
      break;
    case 3: NODE.logout(key); toast(L("Sess\xC3\xA3o terminada", "Logged out")); break;
  }
}

static void handleRepeaters(const InputEvent& ev) {
  refreshRepeaters();
  if (rptDetail) {
    ContactInfo* c = NODE.contactByKey(focusKey);
    if (!c) { rptDetail = false; return; }
    if (pwEditing) {
      if (ev.kind == IN_KEY && ev.key == '\r') {
        pwEditing = false;
        toast(NODE.login(focusKey, password) ? L("A entrar\xE2\x80\xA6", "Logging in\xE2\x80\xA6") : L("Erro ao enviar", "Send error"));
        memset(password, 0, sizeof(password));
      } else if (ev.kind == IN_KEY && ev.key == 0x08) {
        if (password[0]) password[strlen(password) - 1] = 0;
        else pwEditing = false;
      } else if (ev.kind == IN_KEY && strlen(password) + 1 < sizeof(password) && ev.key >= ' ') {
        size_t n = strlen(password);
        password[n] = ev.key;
        password[n + 1] = 0;
      }
      return;
    }
    if (ev.kind == IN_UP) rptMenuSel = (rptMenuSel + RPT_MENU_N - 1) % RPT_MENU_N;
    else if (ev.kind == IN_DOWN) rptMenuSel = (rptMenuSel + 1) % RPT_MENU_N;
    else if (ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) rptAction(rptMenuSel, *c);
    else if (ev.kind == IN_KEY && ev.key == 's') rptAction(1, *c);
    else if (ev.kind == IN_KEY && ev.key == 0x08) rptDetail = false;
    return;
  }
  if (ev.kind == IN_UP && rptSel > 0) rptSel--;
  else if (ev.kind == IN_DOWN && rptSel + 1 < rptN) rptSel++;
  else if ((ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) && rptN) {
    focusKey = rptOrder[rptSel];
    rptDetail = true;
    rptMenuSel = 0;
  } else if (ev.kind == IN_KEY && ev.key == 's' && rptN) {
    toast(NODE.requestStatus(rptOrder[rptSel]) ? L("Pedido de estado enviado", "Status requested") : L("Erro ao enviar", "Send error"));
  }
}

// ── Métricas ────────────────────────────────────────────────────────────────
static void drawMetrics() {
  const mc::Metrics& m = NODE.metrics();
  const uint32_t now = millis();
  AirInfo air;
  if (D.airInfo) D.airInfo(air);
  char buf[96], v[48], sub[48];
  static const char* titlesPt[] = {"Vis\xC3\xA3o geral", "Qualidade RF e entrega", "Tr\xC3\xA1" "fego e repetidores",
                                   "Rece\xC3\xA7\xC3\xA3o do r\xC3\xA1" "dio", "Tempo no ar"};
  static const char* titlesEn[] = {"Overview", "RF quality & delivery", "Traffic & repeaters", "Radio reception", "Airtime"};
  txt(8, TOP + 10, (langEn ? titlesEn : titlesPt)[metricsPage], C_TEXT, F_BOLD, textdatum_t::middle_left);
  int px = W - 8 - (METRICS_PAGES - 1) * 6 - 12;
  for (int i = 0; i < METRICS_PAGES; i++) {
    if (i == metricsPage) cv.fillRoundRect(px, TOP + 8, 9, 4, 2, C_ACCENT);
    else cv.fillCircle(px + 1, TOP + 10, 1, C_FAINT);
    px += i == metricsPage ? 12 : 6;
  }
  int y = TOP + 22;
  const int CW = W - 16;
  const int gw = (CW - 2 * 6) / 3, gh = 50;
  switch (metricsPage) {
    case 0: {
      uint32_t lastHour = 0;
      if (const mc::HourBucket* b = NODE.hour(now, 0)) lastHour = b->rx;
      snprintf(v, sizeof(v), "%lu", (unsigned long)m.rxTotal);
      snprintf(sub, sizeof(sub), "+%lu %s", (unsigned long)lastHour, L("esta hora", "this hour"));
      kpi(8, y, gw, gh, L("Pacotes RX", "Packets RX"), v, sub, C_BLUE);
      int heard = 0, total = NODE.contactCount();
      ContactInfo c;
      for (int i = 0; i < total; i++)
        if (NODE.contactAt(i, c) && ageOf(c) < 3600000) heard++;
      snprintf(v, sizeof(v), "%d", heard);
      snprintf(sub, sizeof(sub), "%s %d", L("de", "of"), total);
      kpi(8 + gw + 6, y, gw, gh, L("Ouvidos (1 h)", "Heard (1 h)"), v, sub, C_ACCENT);
      snprintf(v, sizeof(v), "%.1f dB", m.avgSnr());
      kpi(8 + 2 * (gw + 6), y, gw, gh, L("SNR m\xC3\xA9" "dio", "Avg SNR"), m.snrN ? v : "-",
          m.avgSnr() < snrFairDb() ? L("sinal fraco", "weak signal") : L("sinal razo\xC3\xA1vel", "signal fine"), snrColor(m.avgSnr()));
      y += gh + 6;
      snprintf(v, sizeof(v), "%.2f%%", air.pct());
      if (air.unlimited()) snprintf(sub, sizeof(sub), "%s", L("sem limite", "no limit"));
      else snprintf(sub, sizeof(sub), L("limite %.0f%%", "limit %.0f%%"), air.limitPct);
      kpi(8, y, gw, gh, L("TX (1 h)", "TX (1 h)"), v, sub, airColor(air));
      if (m.dmSent) {
        snprintf(v, sizeof(v), "%lu%%", (unsigned long)(m.dmAcked * 100 / m.dmSent));
        snprintf(sub, sizeof(sub), "%lu %s %lu", (unsigned long)m.dmAcked, L("de", "of"), (unsigned long)m.dmSent);
      } else {
        snprintf(v, sizeof(v), "-");
        snprintf(sub, sizeof(sub), "%s", L("nenhuma enviada", "none sent"));
      }
      kpi(8 + gw + 6, y, gw, gh, L("DMs com ACK", "DMs ACKed"), v, sub,
          m.dmSent ? rateColor(m.dmAcked * 100.0f / m.dmSent) : C_DIM);
      if (m.chSent) {
        snprintf(v, sizeof(v), "%lu%%", (unsigned long)(m.chHeard * 100 / m.chSent));
        snprintf(sub, sizeof(sub), "%lu %s %lu", (unsigned long)m.chHeard, L("de", "of"), (unsigned long)m.chSent);
      } else {
        snprintf(v, sizeof(v), "-");
        snprintf(sub, sizeof(sub), "%s", L("nenhuma enviada", "none sent"));
      }
      kpi(8 + 2 * (gw + 6), y, gw, gh, L("Canal com eco", "Channel echoed"), v, sub, C_PURPLE);
      y += gh + 6;
      float hrs[mc::HOURS];
      float mx = 1;
      for (int i = 0; i < mc::HOURS; i++) {
        const mc::HourBucket* b = NODE.hour(now, mc::HOURS - 1 - i);
        hrs[i] = b ? b->rx : 0;
        mx = max(mx, hrs[i]);
      }
      chartCard(8, y, CW, BOTTOM - 5 - y, L("Pacotes por hora", "Packets per hour"), "24 h", hrs, mc::HOURS, mx, C_BLUE);
      break;
    }
    case 1: {
      const int hw = (CW - 6) / 2;
      float s[16], r[10], h[8];
      float ms = 1, mr = 1, mh = 1;
      for (int i = 0; i < 16; i++) { s[i] = m.snrHist[i]; ms = max(ms, s[i]); }
      for (int i = 0; i < 10; i++) { r[i] = m.rssiHist[i]; mr = max(mr, r[i]); }
      for (int i = 0; i < 8; i++) { h[i] = m.hopsHist[i]; mh = max(mh, h[i]); }
      snrHistCard(8, y, hw, 86, s, ms);
      rssiHistCard(8 + hw + 6, y, hw, 86, r, mr);
      y += 92;
      chartCard(8, y, hw, BOTTOM - 5 - y, L("Saltos (inund.)", "Hops (flood)"), "0 \xE2\x80\xA6 7", h, 8, mh, C_GOLD);
      const int x2 = 8 + hw + 6;
      cv.fillRoundRect(x2, y, hw, BOTTOM - 5 - y, 7, C_PANEL);
      txt(x2 + 8, y + 5, L("Lat\xC3\xAAncia do ACK", "ACK latency"), C_DIM, F_SMALL);
      uint32_t avg, med, p90;
      if (m.latency(avg, med, p90)) {
        snprintf(v, sizeof(v), "%.1f s", med / 1000.0f);
        txt(x2 + 8, y + 18, v, C_TEXT, F_TITLE);
        snprintf(buf, sizeof(buf), "%s %.1f \xC2\xB7 p90 %.1f s", L("m\xC3\xA9" "dia", "avg"), avg / 1000.0f, p90 / 1000.0f);
        txt(x2 + 8, y + 40, buf, C_DIM, F_SMALL);
      } else {
        txt(x2 + 8, y + 22, L("sem ACKs ainda", "no ACKs yet"), C_FAINT, F_SMALL);
      }
      snprintf(buf, sizeof(buf), "%s %lu \xC2\xB7 %s %lu", L("falhas", "failed"), (unsigned long)m.dmFailed,
               L("rotas", "paths"), (unsigned long)m.pathUpdates);
      txt(x2 + 8, y + 54, buf, C_FAINT, F_SMALL);
      break;
    }
    case 3: {
      // Receção: se o programa demorar a ler o rádio, um 2.º pacote apaga o 1.º.
      RadioStats r;
      if (!D.radioStats) {
        txt(W / 2, y + 40, L("Sem dados do r\xC3\xA1" "dio", "No radio data"), C_DIM, F_BODY, textdatum_t::top_center);
        break;
      }
      D.radioStats(r);
      const int RH = 21;
      cv.fillRoundRect(8, y, CW, RH * 6 + 6, 7, C_PANEL);
      int yy = y + 3;
      snprintf(v, sizeof(v), "%lu", (unsigned long)r.rx);
      kvRow(8, yy, CW, L("Pacotes lidos do r\xC3\xA1" "dio", "Packets read from the radio"), v); yy += RH;
      const float crcPct = r.rx + r.crc ? 100.0f * r.crc / (r.rx + r.crc) : 0;
      snprintf(v, sizeof(v), "%lu \xC2\xB7 %.1f%%", (unsigned long)r.crc, crcPct);
      kvRow(8, yy, CW, L("Com erro (CRC): sinal fraco ou colis\xC3\xA3o", "CRC errors: weak signal or collision"), v,
            badPctColor(crcPct, 10, 25)); yy += RH;
      snprintf(v, sizeof(v), "%lu", (unsigned long)r.queued);
      kvRow(8, yy, CW, L("Salvos pela fila (SD, mapa)", "Saved by the queue (SD, map)"), v, r.queued ? C_ACCENT : C_TEXT); yy += RH;
      snprintf(v, sizeof(v), "%lu", (unsigned long)r.late);
      kvRow(8, yy, CW, L("Lidos com mais de 100 ms de atraso", "Read more than 100 ms late"), v,
            r.late ? C_ORANGE : C_ACCENT); yy += RH;
      snprintf(v, sizeof(v), "%lu ms", (unsigned long)r.maxDelayMs);
      kvRow(8, yy, CW, L("Maior atraso a ler", "Longest read delay"), v,
            r.maxDelayMs > 300 ? C_RED : r.maxDelayMs > 100 ? C_ORANGE : C_ACCENT); yy += RH;
      snprintf(v, sizeof(v), "%lu ms", (unsigned long)r.loopMaxMs);
      kvRow(8, yy, CW, L("Ciclo mais lento (1 min)", "Slowest loop (1 min)"), v,
            r.loopMaxMs > 300 ? C_RED : r.loopMaxMs > 100 ? C_ORANGE : C_ACCENT, false);
      yy += RH + 10;
      txt(W / 2, yy, L("Atrasos longos com muito tr\xC3\xA1" "fego podem perder pacotes.", "Long delays in heavy traffic can lose packets."),
          C_FAINT, F_SMALL, textdatum_t::top_center);
      break;
    }
    case 4: {
      const int ph = BOTTOM - 5 - y - gh - 6;
      airCardFull(air, 8, y, CW, ph);
      y += ph + 6;
      const float up = now / 1000.0f;
      const char* since = L("desde que ligou", "since power-on");
      snprintf(v, sizeof(v), "%.2f%%", up > 0 ? NODE.airTxMs() / 10.0f / up : 0);
      kpi(8, y, gw, gh, L("TX m\xC3\xA9" "dio", "Avg TX"), v, since, C_ORANGE);
      snprintf(v, sizeof(v), "%.1f%%", up > 0 ? NODE.airRxMs() / 10.0f / up : 0);
      kpi(8 + gw + 6, y, gw, gh, L("RX m\xC3\xA9" "dio", "Avg RX"), v, since, C_BLUE);
      snprintf(v, sizeof(v), "%lu", (unsigned long)m.txTotal);
      kpi(8 + 2 * (gw + 6), y, gw, gh, L("Pacotes TX", "Packets TX"), v, since, C_PURPLE);
      break;
    }
    case 2: {
      // por tipo de pacote (RX)
      const int hw = (CW - 6) / 2, ch = BOTTOM - 5 - y;
      cv.fillRoundRect(8, y, hw, ch, 7, C_PANEL);
      txt(16, y + 5, L("Tipos recebidos", "Types received"), C_DIM, F_SMALL);
      uint32_t mx = 1;
      for (int i = 0; i < 16; i++) mx = max(mx, m.rxByType[i]);
      int yy = y + 21;
      for (int t : {4, 5, 2, 3, 8, 0, 1, 7, 9, 6}) {
        if (yy > y + ch - 14) break;
        txt(16, yy + 5, mc::Node::typeName(uint8_t(t)), C_TEXT, F_SMALL, textdatum_t::middle_left);
        const int bx = 16 + 62, bw = hw - 62 - 16 - 30;
        int w = int(bw * float(m.rxByType[t]) / mx);
        cv.fillRoundRect(bx, yy + 1, max(2, w), 8, 2, m.rxByType[t] ? C_BLUE : C_LINE);
        snprintf(buf, sizeof(buf), "%lu", (unsigned long)m.rxByType[t]);
        txt(8 + hw - 8, yy + 5, buf, C_DIM, F_SMALL, textdatum_t::middle_right);
        yy += 15;
      }
      // repetidores que mais nos trazem pacotes (último salto)
      const int x2 = 8 + hw + 6;
      cv.fillRoundRect(x2, y, hw, ch, 7, C_PANEL);
      txt(x2 + 8, y + 5, L("\xC3\x9Altimo salto", "Last hop"), C_DIM, F_SMALL);
      uint8_t top[8];
      int nt = 0;
      bool used[256] = {false};
      for (int k = 0; k < 7; k++) {
        int best = -1;
        for (int i = 0; i < 256; i++)
          if (!used[i] && m.relayCount[i] && (best < 0 || m.relayCount[i] > m.relayCount[best])) best = i;
        if (best < 0) break;
        used[best] = true;
        top[nt++] = uint8_t(best);
      }
      yy = y + 21;
      for (int i = 0; i < nt; i++) {
        const char* n = NODE.nameForHash(top[i]);
        char s[12];
        if (n) shortOf(n, s, sizeof(s));
        else snprintf(s, sizeof(s), "%02x", top[i]);
        badge(x2 + 8, yy - 1, s, n ? C_GOLD : C_LINE, 40, 13, n ? C_BG : C_TEXT, F_SMALLB);
        const int bx = x2 + 54, bw = hw - 54 - 36;
        int w = int(bw * float(m.relayCount[top[i]]) / m.relayCount[top[0]]);
        cv.fillRoundRect(bx, yy + 1, max(2, w), 8, 2, C_GOLD);
        snprintf(buf, sizeof(buf), "%u", m.relayCount[top[i]]);
        txt(x2 + hw - 8, yy + 5, buf, C_DIM, F_SMALL, textdatum_t::middle_right);
        yy += 17;
      }
      if (!nt) txt(x2 + 8, y + 26, L("nada retransmitido ainda", "nothing relayed yet"), C_FAINT, F_SMALL);
      snprintf(buf, sizeof(buf), "dups %lu \xC2\xB7 TX %lu", (unsigned long)NODE.floodDups(), (unsigned long)m.txTotal);
      txt(x2 + 8, y + ch - 14, buf, C_FAINT, F_SMALL);
      break;
    }
  }
  drawHint(L("\xE2\x86\x91\xE2\x86\x93|p\xC3\xA1gina;\xE2\x86\x90\xE2\x86\x92|separador", "\xE2\x86\x91\xE2\x86\x93|page;\xE2\x86\x90\xE2\x86\x92|tab"));
}

static void handleMetrics(const InputEvent& ev) {
  if (ev.kind == IN_UP) metricsPage = (metricsPage + METRICS_PAGES - 1) % METRICS_PAGES;
  else if (ev.kind == IN_DOWN || ev.kind == IN_CLICK) metricsPage = (metricsPage + 1) % METRICS_PAGES;
}

// ── Sniffer ─────────────────────────────────────────────────────────────────
static uint16_t typeCol(uint8_t t) {
  switch (t) {
    case 4: return C_GOLD;     // ADVERT
    case 2: return C_ACCENT;   // TXT_MSG
    case 5: return C_CYAN;     // GRP_TXT
    case 3: return C_BLUE;     // ACK
    case 8: return C_PURPLE;   // PATH
    default: return C_TEXT;
  }
}

static void hashLabel(uint8_t h, char* out, size_t cap) {
  if (h == NODE.self_id.pub_key[0]) { shortOf(NODE.name(), out, cap); return; }
  const char* n = NODE.nameForHash(h);
  if (n) shortOf(n, out, cap);
  else snprintf(out, cap, "%02x", h);
}

static void drawSniffer() {
  char buf[120], f[120];
  const size_t n = NODE.logCount();
  if (snifSel >= int(n)) snifSel = n ? int(n) - 1 : 0;
  if (snifDetail && n) {
    const mc::PacketLog& p = NODE.logAt(snifSel);
    int y = TOP + 4;
    cv.fillRoundRect(6, y, W - 12, 30, 7, C_PANEL);
    badge(12, y + 7, p.tx ? "TX" : "RX", p.tx ? C_GOLD : C_BLUE, 28, 16);
    txt(48, y + 15, mc::Node::typeName(p.type), typeCol(p.type), F_BOLD, textdatum_t::middle_left);
    const char* route = p.route == 1 || p.route == 0 ? L("inunda\xC3\xA7\xC3\xA3o", "flood") : L("direto", "direct");
    txt(W - 14, y + 15, route, C_DIM, F_SMALL, textdatum_t::middle_right);
    y += 36;
    cv.fillRoundRect(6, y, W - 12, 6 * 21 + 2, 7, C_PANEL);
    char a[12], b[12];
    if (p.src || p.dst) {
      hashLabel(p.src, a, sizeof(a));
      hashLabel(p.dst, b, sizeof(b));
      if (p.type == 4) snprintf(buf, sizeof(buf), "%s", a);
      else if (p.type == 5 || p.type == 6) snprintf(buf, sizeof(buf), "%s %02x", L("canal", "channel"), p.dst);
      else snprintf(buf, sizeof(buf), "%s \xE2\x86\x92 %s", a, b);
    } else {
      snprintf(buf, sizeof(buf), "-");
    }
    kvRow(6, y + 1, W - 12, L("De / para (hash)", "From / to (hash)"), buf);
    snprintf(buf, sizeof(buf), "%u bytes \xC2\xB7 %u %s", p.len, p.hops, L("saltos", "hops"));
    kvRow(6, y + 22, W - 12, L("Tamanho", "Size"), buf);
    size_t o = 0;
    buf[0] = 0;
    for (int i = 0; i < p.pathN && o + 12 < sizeof(buf); i++) {
      char s[12];
      hashLabel(p.path[i], s, sizeof(s));
      o += snprintf(buf + o, sizeof(buf) - o, "%s%s", i ? " \xE2\x80\xBA " : "", s);
    }
    kvRow(6, y + 43, W - 12, L("Caminho", "Path"), p.pathN ? buf : "-");
    if (!p.tx) snprintf(buf, sizeof(buf), "%.2f dB \xC2\xB7 %d dBm", p.snr, p.rssi);
    else snprintf(buf, sizeof(buf), "-");
    kvRow(6, y + 64, W - 12, "SNR / RSSI", buf, p.tx ? C_TEXT : snrColor(p.snr));
    char clock[16];
    fmtClock(p.epoch ? p.epoch + platform::tzOffsetMin() * 60 : 0, clock, sizeof(clock));
    snprintf(buf, sizeof(buf), "%s%s", clock, p.dup ? L(" \xC2\xB7 eco nosso", " \xC2\xB7 our echo") : "");
    kvRow(6, y + 85, W - 12, L("Hora", "Time"), buf);
    fit(p.summary[0] ? p.summary : "-", W - 120, f, sizeof(f), F_BODY);
    kvRow(6, y + 106, W - 12, L("Conte\xC3\xBA" "do", "Content"), f, C_CYAN, false);
    drawHint(L("\xE2\x86\x91\xE2\x86\x93|outro pacote;Del|voltar", "\xE2\x86\x91\xE2\x86\x93|other packet;Del|back"));
    return;
  }
  // cabeçalho das colunas
  {
    const int hy = TOP + 9;
    txt(8, hy, L("Hora", "Time"), C_FAINT, F_SMALLB, textdatum_t::middle_left);
    txt(67, hy, L("Tipo", "Type"), C_FAINT, F_SMALLB, textdatum_t::middle_left);
    txt(134, hy, "F/D", C_FAINT, F_SMALLB, textdatum_t::middle_center);
    txt(170, hy, "SNR", C_FAINT, F_SMALLB, textdatum_t::middle_right);
    txt(184, hy, "#", C_FAINT, F_SMALLB, textdatum_t::middle_right);
    txt(192, hy, L("Conte\xC3\xBA" "do", "Content"), C_FAINT, F_SMALLB, textdatum_t::middle_left);
    cv.drawFastHLine(3, TOP + 18, W - 9, C_LINE);
  }
  const int RH = 19, y0 = TOP + 20;
  const int visible = (BOTTOM - y0) / RH;
  static int top = 0;  // primeira linha à vista (a rolagem guarda-a)
  const ScrollRows sr = scrollBegin(snifSel, top, int(n), 1, RH, y0, BOTTOM);
  for (int i = sr.first; i < sr.last; i++) {
    const mc::PacketLog& p = NODE.logAt(i);
    const int y = sr.y(i);
    hitAdd(0, y, W, RH, HK_ROW, i, &snifSel, HF_DIRECT);
    if (sr.selected(i)) selRow(3, y, W - 9, RH, 5);
    else if (i % 2) cv.fillRect(3, y, W - 9, RH, C_PANEL);
    char clock[16];
    fmtClock(p.epoch ? p.epoch + platform::tzOffsetMin() * 60 : 0, clock, sizeof(clock));
    txt(9, y + 10, clock, C_FAINT, F_SMALL, textdatum_t::middle_left);
    badge(40, y + 3, p.tx ? "TX" : "RX", p.tx ? C_GOLD : C_BLUE, 22, 13, C_BG, F_SMALLB);
    fit(mc::Node::typeName(p.type), 64, f, sizeof(f), F_SMALL);
    txt(67, y + 10, f, p.dup ? C_FAINT : typeCol(p.type), F_SMALL, textdatum_t::middle_left);
    txt(134, y + 10, p.route == 1 || p.route == 0 ? "F" : "D", C_FAINT, F_SMALLB, textdatum_t::middle_center);
    if (!p.tx) {
      snprintf(buf, sizeof(buf), "%.1f", p.snr);
      txt(170, y + 10, buf, snrColor(p.snr), F_SMALL, textdatum_t::middle_right);
      snprintf(buf, sizeof(buf), "%u", p.hops);
      txt(184, y + 10, buf, C_DIM, F_SMALL, textdatum_t::middle_right);
    }
    fit(p.summary, W - 200, f, sizeof(f), F_SMALL);
    txt(192, y + 10, f, C_DIM, F_SMALL, textdatum_t::middle_left);
  }
  if (!n) txt(W / 2, 100, L("\xC3\x80 escuta\xE2\x80\xA6", "Listening\xE2\x80\xA6"), C_DIM, F_BODY, textdatum_t::top_center);
  scrollEnd(sr);
  drawHint(L("OK|detalhes;F|inunda\xC3\xA7\xC3\xA3o;D|direto", "OK|details;F|flood;D|direct"));
}

static void handleSniffer(const InputEvent& ev) {
  if (snifDetail) {
    if (ev.kind == IN_KEY && ev.key == 0x08) snifDetail = false;
    else if (ev.kind == IN_UP && snifSel > 0) snifSel--;
    else if (ev.kind == IN_DOWN) snifSel++;
    return;
  }
  if (ev.kind == IN_UP && snifSel > 0) snifSel--;
  else if (ev.kind == IN_DOWN && snifSel + 1 < int(NODE.logCount())) snifSel++;
  else if (ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) snifDetail = NODE.logCount() > 0;
}

// ── Configuração ────────────────────────────────────────────────────────────
enum CfgField {
  CF_H_ID, CF_NAME, CF_KEY, CF_ADV_FLOOD, CF_ADV_ZERO,
  CF_H_RADIO, CF_PRESET, CF_FREQ, CF_BW, CF_SF, CF_CR, CF_POWER, CF_BOOST, CF_PATHHASH, CF_SCOPE,
  CF_H_CH, CF_CH_FIRST, CF_CH_LAST = CF_CH_FIRST + mc::CHANNELS * 2 - 1,
  CF_H_NET, CF_AUTOADD, CF_DISCOVERED, CF_ADV_H, CF_GPS, CF_SHARE,
  CF_H_SND, CF_SND_ON, CF_SND_VOL, CF_SND_DM, CF_SND_ROOM, CF_SND_CH_FIRST,
  CF_SND_CH_LAST = CF_SND_CH_FIRST + mc::CHANNELS - 1,
  CF_H_APP, CF_BLE, CF_BLE_STATE, CF_BLE_PIN, CF_BLE_RESET,
  CF_MAP, CF_MAP_LAST = CF_MAP + MAPCF_ROWS - 1,
  CF_H_SYS, CF_LANG, CF_THEME, CF_COMPASS, CF_TZ, CF_DST, CF_BRIGHT, CF_SCREEN, CF_TOUCH, CF_SDLOG, CF_NVS, CF_NVS_OLD,
  CF_H_ACT, CF_SAVE, CF_SAVE_CONTACTS, CF_RESET, CF_REBOOT, CF_LAUNCHER,
  CF_H_ABOUT, CF_NOTE_FIRST, CF_NOTE_LAST = CF_NOTE_FIRST + NOTE_LINES - 1,
  CF_COUNT
};

static bool isChField(int f) { return f >= CF_CH_FIRST && f <= CF_CH_LAST; }
static int chOf(int f) { return (f - CF_CH_FIRST) / 2; }
static bool chKeyRow(int f) { return (f - CF_CH_FIRST) % 2 == 1; }

static const float BWS[] = {7.8f, 10.4f, 15.6f, 20.8f, 31.25f, 41.7f, 62.5f, 125, 250, 500};
static constexpr int NBW = sizeof(BWS) / sizeof(BWS[0]);

static void cfgGet(int i, FieldView& fv) {
  mc::Config& c = mc::config();
  fv.value[0] = 0;
  fv.type = FT_ENUM;
  auto yes = [&](bool b) { fv.type = FT_BOOL; snprintf(fv.value, sizeof(fv.value), "%s", b ? L("sim", "on") : L("n\xC3\xA3o", "off")); };
  auto lab = [&](const char* pt, const char* en) { snprintf(fv.label, sizeof(fv.label), "%s", L(pt, en)); };
  auto num = [&](long v, const char* suffix = "") { fv.type = FT_NUM; snprintf(fv.value, sizeof(fv.value), "%ld%s", v, suffix); };
  if (i == CF_H_ABOUT) { fv.type = FT_HEADER; lab("Aviso", "Notice"); return; }
  if (i >= CF_NOTE_FIRST && i <= CF_NOTE_LAST) { noteGet(i - CF_NOTE_FIRST, fv); return; }
  if (i >= CF_MAP && i <= CF_MAP_LAST) { mapCfgGet(i - CF_MAP, fv); return; }
  switch (i) {
    case CF_H_ID: fv.type = FT_HEADER; lab("Identidade", "Identity"); break;
    case CF_NAME:  // o que está nas definições (ainda por guardar), senão o nome em uso
      fv.type = FT_TEXT;
      lab("Nome", "Name");
      snprintf(fv.value, sizeof(fv.value), "%s", c.name[0] ? c.name : NODE.name());
      break;
    case CF_KEY: {
      fv.type = FT_ACTION;
      lab("Chave p\xC3\xBA" "blica", "Public key");
      const uint8_t* k = NODE.self_id.pub_key;
      snprintf(fv.value, sizeof(fv.value), "%02x%02x%02x%02x%02x%02x\xE2\x80\xA6", k[0], k[1], k[2], k[3], k[4], k[5]);
      break;
    }
    case CF_ADV_FLOOD: fv.type = FT_ACTION; lab("Enviar advert (inunda\xC3\xA7\xC3\xA3o)", "Send advert (flood)"); break;
    case CF_ADV_ZERO: fv.type = FT_ACTION; lab("Enviar advert (s\xC3\xB3 vizinhos)", "Send advert (zero hop)"); break;
    case CF_H_RADIO: fv.type = FT_HEADER; lab("R\xC3\xA1" "dio", "Radio"); break;
    case CF_PRESET: {
      lab("Predefini\xC3\xA7\xC3\xA3o", "Preset");
      const mc::RadioPreset* p = mc::presetAt(c.preset);
      snprintf(fv.value, sizeof(fv.value), "%s", p ? p->name : L("Personalizado", "Custom"));
      break;
    }
    case CF_FREQ: fv.type = FT_NUM; lab("Frequ\xC3\xAAncia", "Frequency"); snprintf(fv.value, sizeof(fv.value), "%.3f MHz", c.freqMHz); break;
    case CF_BW: lab("Largura de banda", "Bandwidth"); snprintf(fv.value, sizeof(fv.value), "%g kHz", c.bwKHz); break;
    case CF_SF: lab("Spreading factor", "Spreading factor"); num(c.sf); break;
    case CF_CR: lab("Coding rate", "Coding rate"); snprintf(fv.value, sizeof(fv.value), "4/%u", c.cr); break;
    case CF_POWER: lab("Pot\xC3\xAAncia TX", "TX power"); num(c.txPower, " dBm"); break;
    case CF_BOOST: lab("RX boosted gain", "RX boosted gain"); yes(c.boostedGain); break;
    case CF_PATHHASH: {  // até 64 bytes de caminho e 63 saltos
      const int sz = mc::pathHashSize(), hops = sz == 1 ? 63 : 64 / sz;
      lab("Hash de rota", "Path hash");
      snprintf(fv.value, sizeof(fv.value), "%d byte%s (%d %s)", sz, sz > 1 ? "s" : "", hops, L("saltos", "hops"));
      break;
    }
    case CF_SCOPE:
      fv.type = FT_TEXT;
      lab("Regi\xC3\xA3o (flood scope)", "Region (flood scope)");
      if (c.scopeName[0]) snprintf(fv.value, sizeof(fv.value), "#%s", c.scopeName);
      else snprintf(fv.value, sizeof(fv.value), "%s", L("nenhuma", "none"));
      break;
    case CF_H_CH: fv.type = FT_HEADER; lab("Canais (#nome = chave autom\xC3\xA1tica)", "Channels (#name = automatic key)"); break;
    case CF_H_NET: fv.type = FT_HEADER; lab("Contactos e posi\xC3\xA7\xC3\xA3o", "Contacts & position"); break;
    case CF_AUTOADD: lab("Adicionar ao ouvir advert", "Add on advert"); yes(c.autoAdd); break;
    case CF_DISCOVERED: {
      fv.type = FT_ACTION;
      lab("Adicionar descobertos", "Add discovered");
      snprintf(fv.value, sizeof(fv.value), "%d %s", NODE.discoveredCount(), L("\xC3\xA0 espera", "waiting"));
      break;
    }
    case CF_ADV_H: lab("Advert a cada (h, 0 = n\xC3\xA3o)", "Advert every (h, 0 = off)"); num(c.advertHours); break;
    case CF_GPS: lab("GPS", "GPS"); yes(c.gpsEnabled); break;
    case CF_SHARE: lab("Posi\xC3\xA7\xC3\xA3o no advert", "Position in advert"); yes(c.shareLocation); break;
    case CF_H_SND: fv.type = FT_HEADER; lab("Som", "Sound"); break;
    case CF_SND_ON: lab("Avisos sonoros", "Sound alerts"); yes(sound::settings().on); break;
    case CF_SND_VOL: lab("Volume", "Volume"); num(sound::settings().volume, " / 10"); break;
    case CF_SND_DM: lab("  Mensagens diretas", "  Direct messages"); yes(sound::settings().dm); break;
    case CF_SND_ROOM: lab("  Rooms", "  Rooms"); yes(sound::settings().room); break;
    case CF_TOUCH: lab("Ecr\xC3\xA3 t\xC3\xA1til", "Touchscreen"); yes(D.touchEnabled && D.touchEnabled()); break;
    case CF_H_APP: fv.type = FT_HEADER; lab("App MeshCore no telem\xC3\xB3vel (Companion)", "MeshCore phone app (Companion)"); break;
    case CF_BLE: lab("Bluetooth", "Bluetooth"); yes(D.bleState && D.bleState()); break;
    case CF_BLE_STATE: {
      fv.type = FT_INFO;
      lab("Estado", "Status");
      const uint8_t st = D.bleState ? D.bleState() : 0;
      const char* app = D.appName ? D.appName() : "";
      if (st == 3 && app[0]) snprintf(fv.value, sizeof(fv.value), "%s", app);
      else
        snprintf(fv.value, sizeof(fv.value), "%s", st == 3 ? L("app ligada", "app connected")
                                                   : st == 2 ? L("a emparelhar (PIN)", "pairing (PIN)")
                                                   : st == 1 ? L("\xC3\xA0 espera da app", "waiting for the app")
                                                             : L("desligado", "off"));
      break;
    }
    case CF_BLE_PIN: fv.type = FT_INFO; lab("PIN para emparelhar", "Pairing PIN");
      snprintf(fv.value, sizeof(fv.value), "%06u", unsigned(D.blePin ? D.blePin() : 0)); break;
    case CF_BLE_RESET: fv.type = FT_ACTION; lab("Mudar o PIN", "Change PIN");
      snprintf(fv.value, sizeof(fv.value), "%s", L("esquece os telem\xC3\xB3veis", "forgets paired phones")); break;
    case CF_H_SYS: fv.type = FT_HEADER; lab("Sistema", "System"); break;
    case CF_LANG: lab("Idioma", "Language"); snprintf(fv.value, sizeof(fv.value), "%s", c.lang ? "English" : "Portugu\xC3\xAAs"); break;
    case CF_THEME: lab("Tema", "Theme"); snprintf(fv.value, sizeof(fv.value), "%s", c.theme ? L("claro", "light") : L("escuro", "dark")); break;
    case CF_COMPASS: lab("B\xC3\xBAssola na navega\xC3\xA7\xC3\xA3o", "Navigation compass");
      snprintf(fv.value, sizeof(fv.value), "%s", c.compass ? L("norte em cima", "north up") : L("segue o rumo (GPS)", "course up (GPS)")); break;
    case CF_TZ: lab("Fuso (min)", "Timezone (min)"); num(c.tzMin); break;
    case CF_DST: lab("Hora de ver\xC3\xA3o UE", "EU summer time"); yes(c.euDst); break;
    case CF_BRIGHT: lab("Brilho (1\xE2\x80\x93" "16)", "Brightness (1\xE2\x80\x93" "16)"); num(c.brightness); break;
    case CF_SCREEN: lab("Desligar ecr\xC3\xA3 (s, 0 = nunca)", "Screen off (s, 0 = never)"); num(c.screenOffS); break;
    case CF_SDLOG: lab("Registo CSV no cart\xC3\xA3o", "CSV log on SD"); yes(c.sdLog); break;
    case CF_NVS: {
      fv.type = FT_INFO;
      lab("Mem\xC3\xB3ria de defini\xC3\xA7\xC3\xB5" "es", "Settings memory");
      uint32_t f = 0, t = 0;
      nvsroom::usable(f, t);
      if (t) snprintf(fv.value, sizeof(fv.value), L("%u%% livre", "%u%% free"), unsigned(f * 100 / t));
      break;
    }
    case CF_NVS_OLD:
      fv.type = FT_ACTION;
      lab("Limpar restos do MeshDeck", "Clear MeshDeck leftovers");
      if (const uint32_t n = nvsroom::oldEntries()) snprintf(fv.value, sizeof(fv.value), "%u KB", unsigned((n * 32 + 1023) / 1024));
      else snprintf(fv.value, sizeof(fv.value), "%s", L("nada", "none"));
      break;
    case CF_H_ACT: fv.type = FT_HEADER; lab("A\xC3\xA7\xC3\xB5" "es", "Actions"); break;
    case CF_SAVE: fv.type = FT_ACTION; lab("Guardar e aplicar", "Save & apply");
      snprintf(fv.value, sizeof(fv.value), "%s", cfgDirty ? L("altera\xC3\xA7\xC3\xB5" "es por guardar", "unsaved changes") : ""); break;
    case CF_SAVE_CONTACTS: fv.type = FT_ACTION; lab("Guardar contactos no SD", "Save contacts to SD");
      snprintf(fv.value, sizeof(fv.value), "%s", MD_SD_DIR "/contacts.bin"); break;
    case CF_RESET: fv.type = FT_ACTION; lab("Repor valores por defeito", "Factory defaults"); break;
    case CF_REBOOT: fv.type = FT_ACTION; lab("Reiniciar", "Reboot"); break;
    case CF_LAUNCHER: fv.type = FT_ACTION; lab("Voltar ao Launcher", "Back to Launcher"); break;
    default:
      if (i >= CF_SND_CH_FIRST && i <= CF_SND_CH_LAST) {
        const int ch = i - CF_SND_CH_FIRST;
        if (!c.channel[ch].enabled || !c.channel[ch].name[0]) {
          fv.type = FT_INFO;
          snprintf(fv.label, sizeof(fv.label), "  %s %d", L("Canal", "Channel"), ch);
          snprintf(fv.value, sizeof(fv.value), "%s", L("desligado", "disabled"));
        } else {
          snprintf(fv.label, sizeof(fv.label), "  %s%s", c.channel[ch].name[0] == '#' ? "" : "# ", c.channel[ch].name);
          yes(sound::settings().channelOn(ch));
        }
        break;
      }
      if (!isChField(i)) break;
      {
        const int ch = chOf(i);
        const mc::ChannelCfg& cc = c.channel[ch];
        if (!chKeyRow(i)) {
          fv.type = FT_TEXT;
          snprintf(fv.label, sizeof(fv.label), "%s %d", L("Canal", "Channel"), ch);
          fv.on = cc.enabled ? 1 : 0;
          snprintf(fv.value, sizeof(fv.value), "%s", cc.enabled && cc.name[0] ? cc.name : L("(desligado)", "(off)"));
        } else {
          fv.type = FT_TEXT;
          snprintf(fv.label, sizeof(fv.label), "  %s", L("chave", "key"));
          if (!cc.enabled) snprintf(fv.value, sizeof(fv.value), "-");
          else if (cc.name[0] == '#') snprintf(fv.value, sizeof(fv.value), "%s", L("(do nome)", "(from name)"));
          else mc::base64Encode(cc.secret, 16, fv.value, sizeof(fv.value));
        }
      }
      break;
  }
}

template <typename T>
static void clampAdd(T& v, int delta, int lo, int hi) {
  int x = int(v) + delta;
  v = T(x < lo ? lo : x > hi ? hi : x);
}

static void cfgCommitEdit() {
  mc::Config& c = mc::config();
  switch (cfgSel) {
    case CF_NAME: snprintf(c.name, sizeof(c.name), "%s", editBuf); break;
    case CF_SCOPE: {
      // sem espaços nas pontas; vazio = sem região
      char* s = editBuf;
      while (*s == ' ') s++;
      size_t n = strlen(s);
      while (n && s[n - 1] == ' ') s[--n] = 0;
      mc::setRegion(c, s);
      break;
    }
    case CF_FREQ: {
      float f = float(atof(editBuf));
      if (f < 150 || f > 960) { toast(L("Frequ\xC3\xAAncia inv\xC3\xA1lida", "Invalid frequency")); return; }
      c.freqMHz = f;
      c.preset = uint8_t(mc::presetCount());
      break;
    }
    default:
      if (!isChField(cfgSel)) break;
      {
        mc::ChannelCfg& ch = c.channel[chOf(cfgSel)];
        if (!chKeyRow(cfgSel)) {
          if (!editBuf[0]) { ch.enabled = false; ch.name[0] = 0; break; }
          snprintf(ch.name, sizeof(ch.name), "%s", editBuf);
          ch.enabled = true;
          if (ch.name[0] == '#') mc::hashtagKey(ch.name, ch.secret);
          else if (!strcmp(ch.name, "Public") && chOf(cfgSel) == 0) mc::base64Decode("izOH6cXN6mrJ5e26oRXNcg==", ch.secret, 16);
          else {
            bool zero = true;
            for (uint8_t b : ch.secret) zero &= b == 0;
            if (zero)  // canal privado novo: chave aleatória (partilha-a à parte)
              for (int k = 0; k < 16; k += 4) { uint32_t r = platform::random32(); memcpy(&ch.secret[k], &r, 4); }
          }
        } else {
          uint8_t key[32];
          size_t n = mc::base64Decode(editBuf, key, sizeof(key));
          if (n != 16) { toast(L("Chave inv\xC3\xA1lida: 16 bytes em Base64", "Invalid key: 16 bytes Base64")); return; }
          memcpy(ch.secret, key, 16);
        }
      }
      break;
  }
  cfgDirty = true;
}

static void setPreset(int i) {
  mc::Config& c = mc::config();
  c.preset = uint8_t(i);
  const mc::RadioPreset* p = mc::presetAt(i);
  if (!p) return;
  c.freqMHz = p->freqMHz;
  c.bwKHz = p->bwKHz;
  c.sf = p->sf;
  c.cr = p->cr;
}

static void handleConfig(const InputEvent& ev) {
  mc::Config& c = mc::config();
  const bool mapRow = cfgSel >= CF_MAP && cfgSel <= CF_MAP_LAST;  // o bloco do mapa (kit)
  if (editing && mapRow) { mapCfgHandle(cfgSel - CF_MAP, ev); return; }
  if (editing) {
    if (ev.kind == IN_KEY && ev.key == '\r') { cfgCommitEdit(); editing = false; }
    else if (ev.kind == IN_KEY && ev.key == 0x08) backspaceUtf8(editBuf);
    else if (ev.kind == IN_KEY) appendKey(editBuf, sizeof(editBuf), ev.key, 31);
    else if (ev.kind == IN_CLICK) cycleAccent(editBuf, sizeof(editBuf));
    return;
  }
  { FieldView af; cfgGet(cfgSel, af); if (adjustFilter(ev, af.type)) return; }
  FieldView fv;
  auto step = [&](int dir) {
    int s = cfgSel;
    do { s += dir; } while (s > 0 && s < CF_COUNT && (cfgGet(s, fv), fv.type == FT_HEADER));
    if (s >= 1 && s < CF_COUNT) cfgSel = s;
  };
  if (ev.kind == IN_UP) { step(-1); return; }
  if (ev.kind == IN_DOWN) { step(1); return; }
  if (mapRow) { mapCfgHandle(cfgSel - CF_MAP, ev); return; }
  const bool click = ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r');
  const int delta = ev.kind == IN_RIGHT ? 1 : ev.kind == IN_LEFT ? -1 : (click ? 1 : 0);
  if (!delta && !click) return;
  if (cfgSel >= CF_H_ABOUT) return;  // o aviso é só texto
  bool changed = true;
  auto custom = [&]() { c.preset = uint8_t(mc::presetCount()); };
  switch (cfgSel) {
    case CF_NAME:
      if (!click) return;
      editing = true;
      snprintf(editBuf, sizeof(editBuf), "%s", c.name[0] ? c.name : NODE.name());
      changed = false;
      break;
    case CF_SCOPE:
      if (!click) return;
      editing = true;
      snprintf(editBuf, sizeof(editBuf), "%s", c.scopeName);
      changed = false;
      break;
    case CF_KEY: {
      if (!click) return;
      char hex[72];
      for (int k = 0; k < 32; k++) snprintf(hex + k * 2, 3, "%02x", NODE.self_id.pub_key[k]);
      toast(hex);
      changed = false;
      break;
    }
    case CF_ADV_FLOOD:
      if (!click) return;
      toast(NODE.advertise(true) ? L("Advert enviado", "Advert sent") : L("Erro", "Error"));
      changed = false;
      break;
    case CF_ADV_ZERO:
      if (!click) return;
      toast(NODE.advertise(false) ? L("Advert enviado", "Advert sent") : L("Erro", "Error"));
      changed = false;
      break;
    case CF_PRESET: {
      int n = mc::presetCount() + 1;
      int i = (int(c.preset) + delta + n) % n;
      if (i < mc::presetCount()) setPreset(i);
      else c.preset = uint8_t(i);
      break;
    }
    case CF_FREQ:
      if (ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) {
        editing = true;
        snprintf(editBuf, sizeof(editBuf), "%.3f", c.freqMHz);
        changed = false;
        break;
      }
      c.freqMHz += delta * 0.025f;
      custom();
      break;
    case CF_BW: {
      int i = 0;
      for (int k = 0; k < NBW; k++)
        if (fabsf(BWS[k] - c.bwKHz) < 0.05f) i = k;
      c.bwKHz = BWS[(i + delta + NBW) % NBW];
      custom();
      break;
    }
    case CF_SF: clampAdd(c.sf, delta, 5, 12); custom(); break;
    case CF_CR: clampAdd(c.cr, delta, 5, 8); custom(); break;
    case CF_POWER: clampAdd(c.txPower, delta, -9, 22); break;
    case CF_BOOST: c.boostedGain = !c.boostedGain; break;
    case CF_PATHHASH: c.pathHashSize = uint8_t((mc::pathHashSize() + (delta < 0 ? 1 : 0)) % 3 + 1);  // 1→2→3→1 break;
    case CF_AUTOADD: c.autoAdd = !c.autoAdd; break;
    case CF_DISCOVERED: {
      if (!click) return;
      int added = 0;
      while (NODE.discoveredCount() && NODE.addDiscovered(0)) added++;
      if (added && D.saveContacts) D.saveContacts();
      char t[48];
      snprintf(t, sizeof(t), "%d %s", added, L("contactos adicionados", "contacts added"));
      toast(t);
      changed = false;
      break;
    }
    case CF_ADV_H: clampAdd(c.advertHours, delta, 0, 48); break;
    case CF_GPS: c.gpsEnabled = !c.gpsEnabled; break;
    case CF_SHARE: c.shareLocation = !c.shareLocation; break;
    case CF_LANG: c.lang = c.lang ? 0 : 1; break;
    case CF_THEME: c.theme = c.theme ? 0 : 1; break;
    case CF_COMPASS: c.compass = c.compass ? 0 : 1; break;
    case CF_TZ: clampAdd(c.tzMin, delta * 30, -720, 840); break;
    case CF_DST: c.euDst = !c.euDst; break;
    case CF_BRIGHT: clampAdd(c.brightness, delta, 1, 16); backlightSet(c.brightness); break;
    case CF_SCREEN: clampAdd(c.screenOffS, delta * 30, 0, 3600); break;
    case CF_SDLOG: c.sdLog = !c.sdLog; break;
    case CF_BLE:
      if (!click && !delta) return;
      if (D.setBle) D.setBle(!(D.bleState && D.bleState()));
      changed = false;
      break;
    case CF_BLE_STATE:
    case CF_BLE_PIN:
      changed = false;
      break;
    case CF_SND_ON:
    case CF_SND_DM:
    case CF_SND_ROOM:
    case CF_SND_VOL: {
      sound::Settings& so = sound::settings();
      if (cfgSel == CF_SND_ON) so.on = !so.on;
      else if (cfgSel == CF_SND_DM) so.dm = !so.dm;
      else if (cfgSel == CF_SND_ROOM) so.room = !so.room;
      else if (!click) clampAdd(so.volume, delta, 1, 10);
      else return;
      sound::saveSettings();
      if (cfgSel == CF_SND_VOL || (cfgSel == CF_SND_ON && so.on)) sound::play(sound::TONE_TEST);
      changed = false;
      break;
    }
    case CF_TOUCH:
      if (D.setTouch) D.setTouch(!(D.touchEnabled && D.touchEnabled()));
      changed = false;
      break;
    case CF_BLE_RESET:
      if (!click) return;
      if (D.newBlePin) D.newBlePin();
      toast(L("PIN novo: emparelhe outra vez", "New PIN: pair again"));
      changed = false;
      break;
    case CF_SAVE:
      if (!click) return;
      D.applyConfig();
      cfgDirty = !mc::lastSaveOk();
      if (!cfgDirty) toast(L("Guardado e aplicado", "Saved and applied"));  // senão fica o aviso do erro
      changed = false;
      break;
    case CF_SAVE_CONTACTS:
      if (!click) return;
      if (D.saveContacts) D.saveContacts();
      toast(D.sdOk() ? L("Contactos guardados", "Contacts saved") : L("Sem cart\xC3\xA3o SD", "No SD card"));
      changed = false;
      break;
    case CF_NVS: changed = false; break;
    case CF_NVS_OLD:
      if (!click) return;
      changed = false;
      if (!nvsroom::oldEntries()) { toast(L("N\xC3\xA3o h\xC3\xA1 restos do MeshDeck", "No MeshDeck leftovers")); break; }
      if (!confirmed(CF_NVS_OLD, L("OK outra vez: apaga defini\xC3\xA7\xC3\xB5" "es e chaves do antigo MeshDeck", "OK again: deletes the old MeshDeck settings and keys"))) break;
      toast(nvsroom::clearOld() ? L("Restos do MeshDeck apagados", "MeshDeck leftovers deleted") : L("Erro ao apagar", "Delete failed"));
      break;
    case CF_RESET:
      if (!click) return;
      mc::defaults(c);
      D.applyConfig();
      toast(L("Valores por defeito (a identidade mant\xC3\xA9m-se)", "Defaults restored (identity kept)"));
      changed = false;
      break;
    case CF_REBOOT:
      if (!click) return;
      D.reboot();
      return;
    case CF_LAUNCHER:
      if (!click) return;
      if (!D.rebootToLauncher()) toast(L("Launcher n\xC3\xA3o encontrado", "Launcher not found"));
      return;
    default:
      if (cfgSel >= CF_SND_CH_FIRST && cfgSel <= CF_SND_CH_LAST) {
        const int ch = cfgSel - CF_SND_CH_FIRST;
        if (!c.channel[ch].enabled || !c.channel[ch].name[0]) return;
        sound::settings().toggleChannel(ch);
        sound::saveSettings();
        changed = false;
        break;
      }
      if (!isChField(cfgSel)) { changed = false; break; }
      {
        mc::ChannelCfg& ch = c.channel[chOf(cfgSel)];
        if (!chKeyRow(cfgSel) && ev.kind == IN_KEY && ev.key == ' ') {  // Espaço liga e desliga
          if (ch.name[0]) ch.enabled = !ch.enabled;
          break;
        }
        if (!click) return;
        if (chKeyRow(cfgSel) && (!ch.enabled || ch.name[0] == '#')) return;
        editing = true;
        cfgGet(cfgSel, fv);
        if (fv.value[0] == '(') editBuf[0] = 0;
        else snprintf(editBuf, sizeof(editBuf), "%s", fv.value);
        changed = false;
      }
  }
  if (changed) cfgDirty = true;
}

static void drawConfig() {
  drawFieldList(CF_COUNT, cfgSel, cfgTop, cfgGet, BOTTOM);
  drawHint(editing ? L("Enter|confirmar;Del|apagar;OK|acento", "Enter|confirm;Del|delete;OK|accent")
           : adjusting ? L("\xE2\x86\x90\xE2\x86\x92|mudar;OK|confirmar", "\xE2\x86\x90\xE2\x86\x92|change;OK|done")
           : L("OK|mudar/editar;Espa\xC3\xA7o|liga canal;no fim: Guardar",
                           "OK|change/edit;Space|channel on/off;then Save"));
}

// ── ciclo ───────────────────────────────────────────────────────────────────
static bool textEntryActive() {
  return editing || pwEditing || (tab == T_MSGS && inChat) || (tab == T_CONTACTS && conSearching) || (tab == T_CHANNELS && chSearching);
}

static bool arrowsChangeValues() {
  if (editing) return true;
  if (tab == T_SPECTRUM) return specRunning();  // a varrer, ← → sintoniza
  if (tab == T_CONFIG) {
    FieldView fv;
    cfgGet(cfgSel, fv);
    (void)fv;
    return adjusting || touchAdjust;  // só depois de OK (modo de ajuste)
  }
  return false;
}

static void setTab(int t);

void handle(const InputEvent& ev) {
  if (ev.kind == IN_NONE) return;
  noteUiInput();
  langEn = mc::config().lang;
  // Trava: carregar no trackball ~1 s apaga o ecrã e a luz do teclado. Com o
  // ecrã apagado (pela trava ou pelo repouso) só o clique do trackball o acorda.
  if (ev.kind == IN_LOCK) {
    if (screenOn && !locked) lockNow();
    return;
  }
  if (notify::running() && screenOn) {  // aviso no ecrã: o clique abre a conversa
    if (locked && ev.kind != IN_CLICK) return;
    notify::stop();
    dirty = true;
    if (ev.kind == IN_CLICK) {
      locked = false;
      setTab(T_MSGS);
      openChat(notifyKey);
    }
    return;
  }
  if (!screenOn || locked) {
    if (ev.kind != IN_CLICK) return;
    locked = false;
    screenOn = true;
    backlightSet(mc::config().brightness);
    dirty = true;
    return;
  }
  dirty = true;
  tabGrid = false;
  if (helpOpen) { helpOpen = false; return; }  // a ajuda de teclas fecha com qualquer tecla
  if (ev.kind == IN_KEY && ev.key == '?' && !textEntryActive()) { helpOpen = true; return; }
  if (scrollWake(ev)) return;  // lista rolada com o dedo: primeiro volta a escolha
  if ((ev.kind == IN_LEFT || ev.kind == IN_RIGHT) && !arrowsChangeValues() && !pwEditing &&
      !(tab == T_MSGS && inChat && compose[0])) {
    int d = ev.kind == IN_RIGHT ? 1 : -1;
    if (tab + d < 0 || tab + d >= T_COUNT) return;  // sem dar a volta: pára no primeiro e no último
    tab = Tab(tab + d);
    conDetail = snifDetail = false;
    return;
  }
  // Atalhos 1–9 e 0 (o 10.º); no mapa, 0 = zoom automático.
  if (ev.kind == IN_KEY && !textEntryActive() && ev.key >= '0' && ev.key <= '9' &&
      (ev.key == '0' ? 9 : ev.key - '1') < T_COUNT && !(ev.key == '0' && tab == T_MAP)) {
    tab = Tab(ev.key == '0' ? 9 : ev.key - '1');
    adjusting = false;
    conDetail = snifDetail = false;
    return;
  }
  switch (tab) {
    case T_CONTACTS: handleContacts(ev); break;
    case T_MSGS: handleMsgs(ev); break;
    case T_CHANNELS: handleChannels(ev); break;
    case T_MAP: handleMap(ev); break;
    case T_NAV: handleNav(ev); break;
    case T_REPEATERS: handleRepeaters(ev); break;
    case T_METRICS: handleMetrics(ev); break;
    case T_SNIFFER: handleSniffer(ev); break;
    case T_SPECTRUM: handleSpectrumView(specDeps(), ev); break;
    case T_CONFIG: handleConfig(ev); break;
    default: break;
  }
}

// ── toque ───────────────────────────────────────────────────────────────────
static void setTab(int t) {
  adjusting = false;
  tab = Tab(t);
  conDetail = snifDetail = false;
  dirty = true;
}

static void goBack() {
  if (adjusting) { adjusting = false; dirty = true; return; }
  if (editing) editing = false;
  else if (pwEditing) { pwEditing = false; memset(password, 0, sizeof(password)); }
  else if (tab == T_CONTACTS && conSearching) conSearching = false;
  else if (tab == T_CHANNELS && chSearching) chSearching = false;
  else if (tab == T_CONTACTS) conDetail = false;
  else if (tab == T_MSGS) { inChat = false; msgSel = -1; replyTo = 0; }
  else if (tab == T_REPEATERS) rptDetail = false;
  else if (tab == T_SNIFFER) snifDetail = false;
  dirty = true;
}

static const TouchHooks touchHooks = {
    handle,
    setTab,
    goBack,
    [] { return tab == T_MAP; },
    [](int idx) {
      MapScene s = buildScene();
      if (idx < 0 || idx >= s.n) return;
      if (focusKey == s.pts[idx].id) showContact(focusKey);  // segundo toque: detalhes
      else focusKey = s.pts[idx].id;
      dirty = true;
    },
    [](int dx, int dy) { mapPanBy(dx, dy, mapZoom, mapKmPerPx); dirty = true; },
    [](const Hit* h) {
      if (tab != T_MSGS || inChat || h->kind != HK_ROW || h->sel != &convSel) return;
      ConvKey list[48];
      const size_t n = buildConvList(list, 48);
      if (h->value < int(n)) { convSel = h->value; toggleConvSound(list[h->value]); dirty = true; }
    },
};

void touch(uint8_t n, const int16_t* xs, const int16_t* ys) {
  langEn = mc::config().lang;
  if (!screenOn || locked) {  // travado: o ecrã tátil não faz nada (só o clique do trackball)
    gestures = GestureDetector();
    return;
  }
  if (touchFeed(touchHooks, millis(), n, xs, ys)) dirty = true;
}

// ── som das mensagens novas ─────────────────────────────────────────────────
static uint32_t soundMark = 0;

static bool newDm = false;  // soundCheck viu uma direta nova (para o aviso animado)
static ConvKey newDmKey;

static void soundCheck() {
  uint32_t newest = soundMark;
  int tone = -1;
  for (size_t i = NODE.messageCount(); i-- > 0;) {
    const Message& m = NODE.messageAt(i);
    if (int32_t(m.ms - soundMark) <= 0) break;
    if (int32_t(m.ms - newest) > 0) newest = m.ms;
    if (m.mine || m.cli) continue;
    if (screenOn && !locked && tab == T_MSGS && inChat && chatKey == m.conv) continue;
    if (m.conv.kind == mc::CONV_DM && !newDm) {
      newDm = true;
      newDmKey = m.conv;
    }
    if (convSounds(m.conv))
      tone = max(tone, m.conv.kind == mc::CONV_CHANNEL ? int(sound::TONE_CHANNEL) : int(sound::TONE_DM));
  }
  soundMark = newest;
  if (tone >= 0) sound::play(sound::Tone(tone));
}

static uint32_t lastMsgsVersion = 0, lastLogVersion = 0, lastContactsVersion = 0;

bool animating() { return uiAnim; }

void loop() {
  const uint32_t now = millis();
  const mc::Config& c = mc::config();
  langEn = c.lang;
  if (useTheme(c.theme)) dirty = true;
  setSnrSpreadingFactor(c.sf);
  if (screenOn && !locked && c.screenOffS && !textEntryActive() && now - input::lastActivityMs() > c.screenOffS * 1000UL) {
    lockNow();  // o repouso também trava
  }
  if (touchTick(touchHooks, now)) dirty = true;
  if (NODE.messagesVersion() != lastMsgsVersion) {
    lastMsgsVersion = NODE.messagesVersion();
    dirty = true;
    newDm = false;
    soundCheck();
    // Só uma mensagem DIRETA nova acorda o ecrã, com o aviso animado (as de
    // canal e das rooms não o acordam). Travado, acende sem destravar.
    if (newDm) {
      notify::start(convName(newDmKey),
                    locked || !screenOn ? L("Mensagem direta \xC2\xB7 carregue no trackball", "Direct message \xC2\xB7 press the trackball")
                                        : L("Mensagem direta \xC2\xB7 OK para abrir", "Direct message \xC2\xB7 OK to open"),
                    0x4AA3FF);
      notifyKey = newDmKey;
      if (!screenOn) {
        screenOn = true;
        backlightSet(c.brightness);
      }
      lockedWakeMs = now ? now : 1;
    }
    if (tab == T_MSGS && inChat) NODE.markRead(chatKey);
  }
  if (NODE.logVersion() != lastLogVersion) {
    lastLogVersion = NODE.logVersion();
    if (tab != T_MSGS) dirty = true;
  }
  if (NODE.contactsVersion() != lastContactsVersion) { lastContactsVersion = NODE.contactsVersion(); dirty = true; }
  // Fora do separador, travado ou apagado, o rádio volta à rede.
  if (D.spectrum && (tab != T_SPECTRUM || locked || !screenOn)) specStop(specDeps());
  if (D.spectrum && spectrumTick(specDeps(), now)) dirty = true;  // a cascata anda sozinha
  if (toastText[0] && now > toastUntil) { toastText[0] = 0; dirty = true; }
  if (locked && screenOn && now - lockedWakeMs > 8000) {  // espreitar travado: 8 s e apaga
    screenOn = false;
    backlightSet(0);
  }
  if (!screenOn) return;
  if (notify::running()) {  // aviso de mensagem direta: ecrã inteiro, ~25 fps
    if (now - lastDraw < 40) return;
    lastDraw = now;
    notify::draw(notify::elapsed());
    present();
    dirty = true;
    return;
  }
  if (!frameDue(now, lastDraw, dirty)) return;
  dirty = false;
  lastDraw = now;
  cv.fillScreen(C_BG);
  hitReset();
  touchUi = D.touchEnabled && D.touchEnabled();
  switch (tab) {
    case T_CONTACTS: drawContacts(); break;
    case T_MSGS: inChat ? drawChat() : drawConvList(); break;
    case T_CHANNELS: drawChannels(); break;
    case T_MAP: drawMap(); break;
    case T_NAV: drawNav(); break;
    case T_REPEATERS: drawRepeaters(); break;
    case T_METRICS: drawMetrics(); break;
    case T_SNIFFER: drawSniffer(); break;
    case T_SPECTRUM: drawSpectrumView(specDeps()); break;
    case T_CONFIG: drawConfig(); break;
    default: break;
  }
  drawTopBar();
  if (tabGrid) drawTabGrid(T_COUNT, tab, tabName);
  drawToast();
  present();
}

void splash(const char* line) {
  langEn = mc::config().lang;
  ui::splash(BOOT_MESHCORE, FIELDDECK_VERSION, line);
}

void splashWait(uint32_t ms) { bootWait(ms); }
void splashDone() { bootDone(); }
void splashRedraw() { bootRedraw(); }

void begin(const McDeps& deps) {
  D = deps;
  soundMark = millis();
  langEn = mc::config().lang;
  useTheme(mc::config().theme);
  initDisplay(mc::config().brightness);
}

}  // namespace ui
