// ui.cpp — os ecrãs do FieldDeck no T-Deck.
//
// Separadores (trackball ← →, ou Alt+número): Nós · Mensagens · Mapa ·
// Navegação · Traceroute · Métricas · Automações · Sniffer · Espectro · Configuração.
// ↑ ↓ escolhe, clique abre/confirma, Backspace volta atrás.
#include "ui/ui.h"

#include "app/config.h"
#include "hw/sound.h"
#include "ui/kit.h"
#include "ui/specview.h"

namespace ui {

static Deps D;

enum Tab : uint8_t { T_NODES, T_MSGS, T_MAP, T_NAV, T_TRACE, T_METRICS, T_BOT, T_SNIFFER, T_SPECTRUM, T_CONFIG, T_COUNT };
static const char* tabName(int t) {
  static const char* pt[] = {"N\xC3\xB3s", "Mensagens", "Mapa", "Navega\xC3\xA7\xC3\xA3o", "Traceroute",
                             "M\xC3\xA9tricas", "Automa\xC3\xA7\xC3\xB5" "es", "Sniffer", "Espectro", "Configura\xC3\xA7\xC3\xA3o"};
  static const char* en[] = {"Nodes", "Messages", "Map", "Navigation", "Traceroute",
                             "Metrics", "Automations", "Sniffer", "Spectrum", "Settings"};
  return (config::get().lang ? en : pt)[t];
}

// ── estado ──────────────────────────────────────────────────────────────────
static Tab tab = T_NODES;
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
static uint32_t focusNode = 0;  // nó escolhido: navegação, traceroute, mapa

// Nós
static int nodeSel = 0, nodeTop = 0;
static NodeDB::Sort nodeSort = NodeDB::BY_LAST_HEARD;
static bool nodeDetail = false;
static char nodeSearch[24] = "";  // pesquisa nos nós (B): filtra pelo nome ou ID
static bool nodeSearching = false;
static int nodeMenuSel = 0;
static uint16_t nodeOrder[MAX_NODES];
static size_t nodeOrderN = 0;

// Mensagens
static bool inChat = false;
static int convSel = 0;
static ConvKey chatKey;
static char compose[MAX_TEXT] = "";
static int msgSel = -1;  // -1 = nenhuma; 0 = a mais recente da conversa
static uint32_t replyTo = 0;

// Mapa
static float mapKmPerPx = 0;  // radar: 0 = automático
static int mapZoom = 0;       // mosaicos: 0 = automático

// Métricas
static int metricsPage = 0;
static constexpr int METRICS_PAGES = 8;

// Automações / Configuração / Sniffer
static int botSel = 0, botTop = 0;
static int cfgSel = 0, cfgTop = 0;
static int snifSel = 0;
static bool snifDetail = false;

// ── utilidades ──────────────────────────────────────────────────────────────

static const char* nodeLabel(uint32_t num) {
  const Node* n = D.nodes->get(num);
  if (n) return n->label();
  static char buf[10];
  snprintf(buf, sizeof(buf), "%04x", unsigned(num & 0xFFFF));
  return buf;
}

static const char* nodeLong(uint32_t num) {
  const Node* n = D.nodes->get(num);
  if (n && n->longName[0]) return n->longName;
  static char buf[12];
  mesh::nodeIdString(num, buf);
  return buf;
}

static bool isFav(uint32_t num) { return config::get().isFavorite(num); }

void toast(const char* text) {
  toastSet(text, 2500);
  dirty = true;
}

static const char* shortLabel(uint32_t num) {
  const Node* n = D.nodes->get(num);
  if (n && n->shortName[0]) return n->shortName;
  static char buf[6];
  snprintf(buf, sizeof(buf), "%04x", unsigned(num & 0xFFFF));
  return buf;
}
static int nodeBadge(int x, int y, uint32_t num, int w = 0, int h = 16, const lgfx::IFont* f = F_SMALLB) {
  return badge(x, y, shortLabel(num), nodeColor(num), w, h, C_BG, f);
}

static const char* hwName(uint8_t hw) {
  switch (hw) {
    case 4: return "T-Beam";
    case 7: return "T-Echo";
    case 9: return "RAK4631";
    case 10: return "Heltec V2.1";
    case 12: return "T-Beam S3";
    case 16: return "T3-S3";
    case 25: return "Station G1";
    case 31: return "Station G2";
    case 39: return "DIY";
    case 43: return "Heltec V3";
    case 44: return "Heltec WSL V3";
    case 48: return "Wireless Tracker";
    case 49: return "Wireless Paper";
    case 50: return "T-Deck";
    case 51: return "T-Watch S3";
    case 69: return "Mesh Node T114";
    case 71: return "T1000-E";
    case 81: return "XIAO S3";
    case 84: return "WisMesh Tap";
    case 89: return "ThinkNode M1";
    case 255: return "privado";
    default: return nullptr;
  }
}
static const char* roleName(uint8_t r) {
  static const char* const n[] = {"CLIENT", "CLIENT_MUTE", "ROUTER", "ROUTER_CLIENT", "REPEATER", "TRACKER", "SENSOR",
                                  "TAK", "CLIENT_HIDDEN", "LOST_AND_FOUND", "TAK_TRACKER", "ROUTER_LATE", "CLIENT_BASE"};
  return r < sizeof(n) / sizeof(n[0]) ? n[r] : "?";
}

// ── espectro (ui/specview.h) ────────────────────────────────────────────────
static SpecDeps specDeps() {
  SpecDeps d;
  d.sp = D.spectrum;
  d.scan = D.scan;
  d.nMarks = 1;
  d.marks[0].mhz = D.mesh->frequency();
  d.marks[0].bwKHz = D.mesh->preset().bwKHz;
  d.marks[0].color = C_ACCENT;
  d.marks[0].label = "MP";
  d.marks[0].key = 'c';
  d.sf = D.mesh->preset().sf;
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
  static const uint8_t ICONS[T_COUNT] = {TI_PEOPLE, TI_CHAT, TI_MAP, TI_COMPASS, TI_ROUTE, TI_CHART, TI_ROBOT, TI_SNIFF, TI_WAVE, TI_GEAR};
  navIcons = ICONS;
  tb.unread = unsigned(D.msgs->unreadTotal(D.mesh->localNum()));
  if (!D.radioOk()) tb.alert = "LoRa!";
  else if (specRunning()) { tb.alert = "ESP"; tb.alertColor = C_GOLD; }
  else if (D.dutyHeld ? D.dutyHeld() : D.mesh->dutyCycleBlocked()) { tb.alert = "DUTY"; tb.alertColor = C_ORANGE; }
  tb.ble = D.bleState ? D.bleState() : 0;
  tb.back = (tab == T_NODES && nodeDetail) || (tab == T_MSGS && inChat) || (tab == T_SNIFFER && snifDetail) ||
            (tab == T_CONFIG && editing);
  drawTopBar(tb);
}

// ── Nós ─────────────────────────────────────────────────────────────────────
static const char* sortName() {
  switch (nodeSort) {
    case NodeDB::BY_SNR: return "SNR";
    case NodeDB::BY_DISTANCE: return L("Dist\xC3\xA2ncia", "Distance");
    case NodeDB::BY_NAME: return L("Nome", "Name");
    case NodeDB::ONLY_RF: return L("S\xC3\xB3 RF", "RF only");
    case NodeDB::ONLY_MQTT: return L("S\xC3\xB3 MQTT", "MQTT only");
    default: return L("Recentes", "Recent");
  }
}

static void refreshNodeOrder() {
  const GpsState& g = gps::state();
  nodeOrderN = D.nodes->sorted(nodeOrder, MAX_NODES, nodeSort, isFav, g.lat, g.lon, g.fix, nodeSearch);
  if (nodeSel >= int(nodeOrderN)) nodeSel = nodeOrderN ? int(nodeOrderN) - 1 : 0;
}

static const Node* selectedNode() {
  if (!nodeOrderN) return nullptr;
  return &D.nodes->at(nodeOrder[nodeSel]);
}

static const char* const NODE_MENU_PT[] = {"Mensagem", "Traceroute", "Navegar", "No mapa",
                                          "Pedir posi\xC3\xA7\xC3\xA3o", "Pedir NodeInfo", "Favorito", "Repor chave"};
static const char* const NODE_MENU_EN[] = {"Message", "Traceroute", "Navigate", "On map",
                                          "Request position", "Request NodeInfo", "Favourite", "Reset key"};
static constexpr int NODE_MENU_N = 8;

static void hopsText(const Node& n, char* out, size_t cap) {
  if (n.viaMqtt) snprintf(out, cap, "MQTT");
  else if (n.hops == 0) snprintf(out, cap, "%s", L("direto", "direct"));
  else if (n.hops == 1) snprintf(out, cap, "1 %s", L("salto", "hop"));
  else if (n.hops > 1) snprintf(out, cap, "%d %s", n.hops, L("saltos", "hops"));
  else snprintf(out, cap, "?");
}

static void batteryText(const Node& n, char* out, size_t cap) {
  if (!n.hasMetrics || !n.metrics.hasBattery) snprintf(out, cap, "-");
  else if (n.metrics.batteryLevel > 100) snprintf(out, cap, "USB");
  else snprintf(out, cap, "%u%%", unsigned(n.metrics.batteryLevel));
}

static void drawNodeDetail(const Node& n) {
  const uint32_t now = millis();
  const GpsState& g = gps::state();
  char buf[96], f[96], a[24];
  // cartão de cabeçalho
  int y = TOP + 4;
  cv.fillRoundRect(6, y, W - 12, 56, 8, C_PANEL);
  nodeBadge(14, y + 8, n.num, 46, 24, F_BOLD);
  fit(n.longName[0] ? n.longName : n.label(), W - 100, f, sizeof(f), F_TITLE);
  txt(68, y + 4, f, C_TEXT, F_TITLE);
  if (isFav(n.num)) icStar(68 + txtW(f, F_TITLE) + 10, y + 13, 6, C_GOLD);
  char id[12];
  mesh::nodeIdString(n.num, id);
  const char* hw = hwName(n.hwModel);
  if (n.hasUser) snprintf(buf, sizeof(buf), "%s \xC2\xB7 %s \xC2\xB7 %s", id, hw ? hw : "?", roleName(n.role));
  else snprintf(buf, sizeof(buf), "%s \xC2\xB7 %s", id, L("sem NodeInfo", "no NodeInfo"));
  fit(buf, W - 84, f, sizeof(f), F_SMALL);
  txt(68, y + 23, f, C_DIM, F_SMALL);
  hopsText(n, a, sizeof(a));
  int px = 68;
  px += pill(px, y + 37, a, n.viaMqtt ? C_PURPLE : C_BLUE, n.viaMqtt ? C_PURPLE_D : C_BLUE_D) + 5;
  fmtAge(now - n.lastHeardMs, a, sizeof(a));
  snprintf(buf, sizeof(buf), "%s %s", L("ouvido", "heard"), a);
  px += pill(px, y + 37, buf, freshColor(now - n.lastHeardMs), C_ACCENT_D) + 5;
  // chave PKI: as DMs só saem cifradas para quem tem chave conhecida
  if (n.num != D.mesh->localNum()) {
    const char* kt = n.keyMismatch ? L("chave mudou!", "key changed!") : n.hasPublicKey ? L("PKI", "PKI") : L("sem chave", "no key");
    const uint16_t kc = n.keyMismatch ? C_RED : n.hasPublicKey ? C_ACCENT : C_ORANGE;
    if (px + txtW(kt, F_SMALL) + 12 < W - 10)
      px += pill(px, y + 37, kt, kc, n.keyMismatch ? C_RED_D : n.hasPublicKey ? C_ACCENT_D : C_ORANGE_D) + 5;
  }
  if (n.hasEnv) {
    snprintf(buf, sizeof(buf), "%.1f\xC2\xB0" "C %.0f%%", n.env.temperature, n.env.humidity);
    if (px + txtW(buf, F_SMALL) + 12 < W - 10) pill(px, y + 37, buf, C_CYAN, C_CYAN_D);
  }
  // quatro números
  y += 62;
  struct Box {
    const char* k;
    char v[20];
    uint16_t c;
  } bx[4];
  bx[0].k = "SNR";
  snprintf(bx[0].v, sizeof(bx[0].v), "%.1f dB", n.snr);
  bx[0].c = n.viaMqtt ? C_PURPLE : snrColor(n.snr);
  bx[1].k = "RSSI";
  snprintf(bx[1].v, sizeof(bx[1].v), "%d", n.rssi);
  bx[1].c = n.viaMqtt ? C_PURPLE : n.rssi ? rssiColor(n.rssi) : C_TEXT;
  bx[2].k = L("Bateria", "Battery");
  batteryText(n, bx[2].v, sizeof(bx[2].v));
  bx[2].c = n.hasMetrics && n.metrics.hasBattery ? battColor(int(n.metrics.batteryLevel)) : C_TEXT;
  bx[3].k = L("Dist\xC3\xA2ncia", "Distance");
  if (n.hasPos && g.fix) fmtDist(haversineKm(g.lat, g.lon, n.lat(), n.lon()), bx[3].v, sizeof(bx[3].v));
  else snprintf(bx[3].v, sizeof(bx[3].v), "%s", n.hasPos ? L("sem GPS", "no GPS") : "-");
  bx[3].c = C_TEXT;
  const int bw = (W - 12 - 3 * 5) / 4;
  for (int i = 0; i < 4; i++) {
    int x = 6 + i * (bw + 5);
    cv.fillRoundRect(x, y, bw, 34, 6, C_PANEL);
    txt(x + 7, y + 4, bx[i].k, C_DIM, F_SMALL);
    fit(bx[i].v, bw - 10, f, sizeof(f), F_BOLD);
    txt(x + 7, y + 17, f, bx[i].c, F_BOLD);
  }
  // acções em grelha
  y += 40;
  static const char keys[NODE_MENU_N] = {'D', 'T', 'N', 'M', 'P', 'I', 'F', 'K'};
  const int aw = (W - 12 - 2 * 5) / 3;
  for (int i = 0; i < NODE_MENU_N; i++) {
    int x = 6 + (i % 3) * (aw + 5), yy = y + (i / 3) * 25;
    bool sel = i == nodeMenuSel;
    hitAdd(x, yy, aw, 21, HK_ROW, i, &nodeMenuSel, HF_DIRECT);
    cv.fillRoundRect(x, yy, aw, 21, 6, sel ? C_ACCENT_D : C_PANEL);
    if (sel) cv.drawRoundRect(x, yy, aw, 21, 6, C_ACCENT);
    const char* label = (config::get().lang ? NODE_MENU_EN : NODE_MENU_PT)[i];
    if (i == 6) label = isFav(n.num) ? L("Tirar favorito", "Unfavourite") : L("Favorito", "Favourite");
    fit(label, aw - 22, f, sizeof(f), F_SMALL);
    txt(x + 7, yy + 11, f, sel ? C_ACCENT : C_TEXT, F_SMALL, textdatum_t::middle_left);
    char k[2] = {keys[i], 0};
    txt(x + aw - 7, yy + 11, k, C_FAINT, F_SMALLB, textdatum_t::middle_right);
  }
  drawHint(L("\xE2\x86\x91\xE2\x86\x93|escolher;OK|executar;Del|voltar", "\xE2\x86\x91\xE2\x86\x93|choose;OK|run;Del|back"));
}

static void drawNodes() {
  refreshNodeOrder();
  if (nodeDetail && selectedNode()) { drawNodeDetail(*selectedNode()); return; }
  nodeDetail = false;
  const uint32_t now = millis();
  const GpsState& g = gps::state();
  char buf[96], f[96], a[24];
  // sub-cabeçalho: contagem, rádio e ordenação
  int direct = 0;
  for (size_t i = 0; i < nodeOrderN; i++) {
    const Node& n = D.nodes->at(nodeOrder[i]);
    direct += n.hops == 0 && !n.viaMqtt;
  }
  int pw = txtW(sortName(), F_SMALL) + 12;
  if (nodeSearching || nodeSearch[0]) {
    // caixa de pesquisa no lugar da contagem
    const int bw = W - 8 - pw - 8 - 8;
    cv.fillRoundRect(6, TOP + 1, bw, 17, 6, nodeSearching ? C_BLUE_D : C_PANEL);
    if (nodeSearching) cv.drawRoundRect(6, TOP + 1, bw, 17, 6, C_BLUE);
    snprintf(buf, sizeof(buf), "%s: %s", L("Procurar", "Search"), nodeSearch);
    fit(buf, bw - 60, f, sizeof(f), F_SMALL);
    txt(12, TOP + 10, f, C_TEXT, F_SMALL, textdatum_t::middle_left);
    if (nodeSearching) cv.fillRect(12 + txtW(f, F_SMALL) + 1, TOP + 4, 2, 11, C_ACCENT);
    snprintf(buf, sizeof(buf), "%u", unsigned(nodeOrderN));
    txt(6 + bw - 6, TOP + 10, buf, C_DIM, F_SMALL, textdatum_t::middle_right);
  } else {
    snprintf(buf, sizeof(buf), "%u %s", unsigned(nodeOrderN), L("n\xC3\xB3s", "nodes"));
    txt(8, TOP + 10, buf, C_TEXT, F_BOLD, textdatum_t::middle_left);
    int sx = 8 + txtW(buf, F_BOLD) + 6;
    snprintf(buf, sizeof(buf), "\xC2\xB7 %d %s \xC2\xB7 %.3f MHz", direct, L("diretos", "direct"), D.mesh->frequency());
    txt(sx, TOP + 10, buf, C_DIM, F_SMALL, textdatum_t::middle_left);
  }
  pill(W - 8 - pw, TOP + 3, sortName(), C_ACCENT, C_ACCENT_D);
  const int y0 = TOP + 20;
  const CardGeo cg = cardGeo(y0, BOTTOM);
  if (!nodeOrderN && (nodeSearch[0] || nodeSort == NodeDB::ONLY_RF || nodeSort == NodeDB::ONLY_MQTT)) {
    txt(W / 2, 100, L("Nenhum n\xC3\xB3 com este filtro.", "No node matches."), C_DIM, F_BODY, textdatum_t::top_center);
  } else if (!nodeOrderN) {
    txt(W / 2, 100, L("Ainda n\xC3\xA3o ouvimos ningu\xC3\xA9m.", "No nodes heard yet."), C_DIM, F_BODY,
        textdatum_t::top_center);
    txt(W / 2, 120, L("A NodeInfo sai 30 s depois de arrancar.", "Our NodeInfo goes out 30 s after boot."), C_FAINT,
        F_SMALL, textdatum_t::top_center);
  }
  {  // cartões em duas colunas
    const int N = int(nodeOrderN);
    const ScrollRows sr = scrollBegin(nodeSel, nodeTop, N, cg.cols, cg.ch + cg.gap, cg.y0, cg.yEnd(), cg.gap);
    for (int i = sr.first; i < sr.last; i++) {
      const Node& n = D.nodes->at(nodeOrder[i]);
      const int x = cg.x(i), y = sr.y(i), cw = cg.cw, ch = cg.ch;
      const bool sel = sr.selected(i);
      hitAdd(x, y, cw, ch, HK_ROW, i, &nodeSel, HF_DIRECT);
      cardBox(x, y, cw, ch, sel);
      const uint32_t age = now - n.lastHeardMs;
      nodeBadge(x + 6, y + 5, n.num, 44, 14);
      fmtAge(age, buf, sizeof(buf));
      txt(x + cw - 7, y + 12, buf, freshColor(age), F_SMALL, textdatum_t::middle_right);
      if (isFav(n.num)) icStar(x + cw - 7 - txtW(buf, F_SMALL) - 8, y + 12, 5, C_GOLD);
      fit(n.longName[0] ? n.longName : n.label(), cw - 12, f, sizeof(f), F_SMALLB);
      txt(x + 6, y + ch / 2 + 2, f, n.num == focusNode ? C_CYAN : C_TEXT, F_SMALLB, textdatum_t::middle_left);
      const int by = y + ch - 10;
      icSignal(x + 6, by - 5, n.snr, n.viaMqtt);
      snprintf(buf, sizeof(buf), "%.1f", n.snr);
      txt(x + 24, by, buf, n.viaMqtt ? C_PURPLE : snrColor(n.snr), F_SMALL, textdatum_t::middle_left);
      int bx = x + 24 + txtW(buf, F_SMALL) + 6;
      hopsText(n, a, sizeof(a));
      fit(a, x + cw - 7 - bx - (n.hasMetrics && n.metrics.hasBattery ? 30 : 0), f, sizeof(f), F_SMALL);
      txt(bx, by, f, C_DIM, F_SMALL, textdatum_t::middle_left);
      if (n.hasMetrics && n.metrics.hasBattery) {  // bateria, ou USB quando alimentado
        batteryText(n, buf, sizeof(buf));
        txt(x + cw - 7, by, buf, C_DIM, F_SMALL, textdatum_t::middle_right);
      }
    }
    scrollEnd(sr);
  }
  if (nodeSearching)
    drawHint(L("escreva|nome ou ID;Enter|ver;Del|apagar", "type|name or ID;Enter|done;Del|delete"));
  else
    drawHint(L("OK|a\xC3\xA7\xC3\xB5" "es;B|procurar;S|ordenar;F|favorito;D|DM",
               "OK|actions;B|search;S|sort;F|fav;D|DM"));
}

static void openChat(const ConvKey& k);

static void nodeAction(int action, const Node& n) {
  switch (action) {
    case 0: {
      ConvKey k;
      k.dm = true;
      k.peer = n.num;
      tab = T_MSGS;
      openChat(k);
      break;
    }
    case 1:
      focusNode = n.num;
      if (D.mesh->startTraceroute(n.num)) toast(L("Traceroute enviado", "Traceroute sent"));
      else toast(L("Espera 30 s entre traceroutes", "Wait 30 s between traceroutes"));
      tab = T_TRACE;
      break;
    case 2: focusNode = n.num; tab = T_NAV; break;
    case 3: focusNode = n.num; tab = T_MAP; break;
    case 4: D.mesh->requestPosition(n.num); toast(L("Pedido de posi\xC3\xA7\xC3\xA3o enviado", "Position requested")); break;
    case 5: D.mesh->requestNodeInfo(n.num); toast(L("Pedido de NodeInfo enviado", "NodeInfo requested")); break;
    case 6:
      config::get().toggleFavorite(n.num);
      config::save();
      break;
    case 7: {
      // A chave que guardámos fica até o utilizador a esquecer (como o firmware):
      // depois de um nó ser reinstalado, a próxima NodeInfo dele traz a nova.
      if (!n.hasPublicKey) { toast(L("Este n\xC3\xB3 ainda n\xC3\xA3o tem chave", "This node has no key yet")); break; }
      if (!confirmed(7, L("K outra vez para esquecer a chave", "K again to forget the key"))) break;
      Node* m = D.nodes->get(n.num);
      if (m) D.nodes->resetKey(*m);
      D.mesh->requestNodeInfo(n.num);
      toast(L("Chave esquecida; pedida NodeInfo", "Key forgotten; NodeInfo requested"));
      break;
    }
  }
  dirty = true;
}

static void handleNodes(const InputEvent& ev) {
  refreshNodeOrder();
  const Node* n = selectedNode();
  if (nodeDetail) {
    if (ev.kind == IN_UP) nodeMenuSel = (nodeMenuSel + NODE_MENU_N - 1) % NODE_MENU_N;
    else if (ev.kind == IN_DOWN) nodeMenuSel = (nodeMenuSel + 1) % NODE_MENU_N;
    else if ((ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) && n) nodeAction(nodeMenuSel, *n);
    else if (ev.kind == IN_KEY && ev.key == 0x08) nodeDetail = false;
    else if (ev.kind == IN_KEY && (ev.key == 'k' || ev.key == 'K') && n) { nodeMenuSel = 7; nodeAction(7, *n); }
    return;
  }
  if (nodeSearching) {
    if (ev.kind == IN_KEY && (ev.key == '\r' || ev.key == 0x1B)) nodeSearching = false;
    else if (ev.kind == IN_CLICK) nodeSearching = false;
    else if (ev.kind == IN_KEY && ev.key == 0x08) {
      if (nodeSearch[0]) backspaceUtf8(nodeSearch);
      else nodeSearching = false;
    } else if (ev.kind == IN_KEY) appendKey(nodeSearch, sizeof(nodeSearch), ev.key, sizeof(nodeSearch) - 1);
    else if (ev.kind == IN_UP && nodeSel > 0) nodeSel--;
    else if (ev.kind == IN_DOWN && nodeSel + 1 < int(nodeOrderN)) nodeSel++;
    nodeSel = nodeSel < 0 ? 0 : nodeSel;
    return;
  }
  if (ev.kind == IN_KEY && (ev.key == 'b' || ev.key == 'B' || ev.key == '/')) {
    nodeSearching = true;
    nodeSel = nodeTop = 0;
    return;
  }
  if (ev.kind == IN_KEY && ev.key == 0x08 && nodeSearch[0]) {  // Del na lista filtrada: tira o filtro
    nodeSearch[0] = 0;
    return;
  }
  if (ev.kind == IN_UP && nodeSel > 0) nodeSel--;
  else if (ev.kind == IN_DOWN && nodeSel + 1 < int(nodeOrderN)) nodeSel++;
  else if ((ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) && n) {
    nodeDetail = true;
    nodeMenuSel = 0;
  } else if (ev.kind == IN_KEY && n) {
    switch (ev.key) {
      case 'd': nodeAction(0, *n); break;
      case 't': nodeAction(1, *n); break;
      case 'n': nodeAction(2, *n); break;
      case 'm': nodeAction(3, *n); break;
      case 'p': nodeAction(4, *n); break;
      case 'i': nodeAction(5, *n); break;
      case 'f': nodeAction(6, *n); break;
      case 'k': nodeAction(7, *n); break;
    }
  }
  if (ev.kind == IN_KEY && ev.key == 's') nodeSort = NodeDB::Sort((nodeSort + 1) % NodeDB::SORT_COUNT);
}

// ── Mensagens ───────────────────────────────────────────────────────────────
static size_t buildConvList(ConvKey* out, size_t cap) {
  size_t n = 0;
  const Config& c = config::get();
  for (int i = 0; i < MAX_CHANNELS && n < cap; i++) {
    if (!c.channel[i].enabled) continue;
    ConvKey k;
    k.channel = int8_t(i);
    out[n++] = k;
  }
  ConvKey recent[32];
  size_t r = D.msgs->conversations(recent, 32, D.mesh->localNum());
  for (size_t i = 0; i < r && n < cap; i++)
    if (recent[i].dm) out[n++] = recent[i];
  return n;
}

static void convTitle(const ConvKey& k, char* out, size_t cap) {
  if (k.dm) snprintf(out, cap, "@ %s", nodeLong(k.peer));
  else snprintf(out, cap, "# %s", D.mesh->channelName(k.channel));
}

static void openChat(const ConvKey& k) {
  chatKey = k;
  inChat = true;
  msgSel = -1;
  chatReset(&msgSel);
  replyTo = 0;
  D.msgs->markRead(k, D.mesh->localNum());
  dirty = true;
}

static const Message* lastOf(const ConvKey& k) {
  for (size_t i = D.msgs->count(); i-- > 0;) {
    const Message& m = D.msgs->at(i);
    if (D.msgs->keyOf(m, D.mesh->localNum()) == k) return &m;
  }
  return nullptr;
}

// Som por conversa: um bit por canal; as diretas têm um interruptor só.
static bool convSounds(const ConvKey& k) {
  const sound::Settings& s = sound::settings();
  return s.on && (k.dm ? s.dm : s.channelOn(k.channel));
}
static void toggleConvSound(const ConvKey& k) {
  sound::Settings& s = sound::settings();
  if (k.dm) s.dm = !s.dm;
  else s.toggleChannel(k.channel);
  if (!s.on) s.on = true;  // ligar uma conversa com o som geral desligado liga-o
  sound::saveSettings();
  const bool on = k.dm ? s.dm : s.channelOn(k.channel);
  char t[64];
  if (k.dm) snprintf(t, sizeof(t), "%s", on ? L("Som nas diretas", "Sound for DMs") : L("Diretas sem som", "DMs muted"));
  else snprintf(t, sizeof(t), "#%s: %s", D.mesh->channelName(k.channel), on ? L("com som", "sound on") : L("sem som", "muted"));
  toast(t);
}

// Posições das conversas no último desenho (para achar a linha de uma posição).
static int convPos[40], convPosN = 0;
static int convAt(int px) {
  for (int i = 0; i < convPosN; i++)
    if (convPos[i] + 18 > px) return i;  // a primeira com mais de metade à vista
  return convPosN ? convPosN - 1 : 0;
}

static void drawConvList() {
  ConvKey list[40];
  size_t n = buildConvList(list, 40);
  if (convSel >= int(n)) convSel = int(n) - 1;
  if (convSel < 0) convSel = 0;
  const uint32_t local = D.mesh->localNum();
  char buf[160], f[160];
  // posições: títulos de secção (16 px) e linhas (32 px)
  const int RH = 36, SH = 16, viewTop = TOP + 2, viewH = BOTTOM - viewTop;
  int pos[40], yy = 0, firstDm = -1;
  for (size_t i = 0; i < n; i++) {
    if (i == 0) yy += SH;
    if (list[i].dm && firstDm < 0) { firstDm = int(i); yy += SH; }
    pos[i] = yy;
    yy += RH;
  }
  (void)viewH;
  for (size_t i = 0; i < n; i++) convPos[i] = pos[i];
  convPosN = int(n);
  // a linha escolhida à vista, com o título da secção quando é a primeira
  const int selTop = n ? pos[convSel] - (convSel == 0 || convSel == firstDm ? SH : 0) : 0;
  const ScrollRows sr = scrollBeginVar(convSel, int(n), yy, viewTop, BOTTOM, selTop, n ? pos[convSel] + RH : 0, convAt);
  const int scroll = sr.off;
  if (n) sectionLabel(8, viewTop - scroll + 8, L("Canais", "Channels"));
  if (firstDm >= 0) sectionLabel(8, viewTop + pos[firstDm] - SH - scroll + 8, L("Diretas", "Direct"));
  for (size_t i = 0; i < n; i++) {
    const int y = viewTop + pos[i] - scroll;
    if (y + RH < viewTop || y > BOTTOM) continue;
    const ConvKey& k = list[i];
    const bool sel = sr.selected(int(i));
    hitAdd(0, y, W, RH, HK_ROW, int(i), &convSel, HF_DIRECT);
    if (sel) selRow(3, y + 1, W - 9, RH - 2, 6);
    // ícone: # do canal (dourado se privado) ou rótulo do nó
    if (!k.dm) {
      const ChannelCfg& ch = config::get().channel[k.channel];
      const bool priv = !(ch.pskLen == 1 && ch.psk[0] == 1) && ch.pskLen > 0;
      cv.fillRoundRect(9, y + 7, 40, 22, 6, priv ? C_GOLD_D : C_ACCENT_D);
      txt(29, y + 18, "#", priv ? C_GOLD : C_ACCENT, F_TITLE, textdatum_t::middle_center);
    } else {
      nodeBadge(9, y + 10, k.peer, 40, 17);
    }
    // título
    if (k.dm) fit(nodeLong(k.peer), W - 120, f, sizeof(f), F_BOLD);
    else fit(D.mesh->channelName(k.channel), W - 120, f, sizeof(f), F_BOLD);
    txt(56, y + 6, f, C_TEXT, F_BOLD);
    int tEnd = 56 + txtW(f, F_BOLD) + 6;
    if (!k.dm) {
      const ChannelCfg& ch = config::get().channel[k.channel];
      if (!(ch.pskLen == 1 && ch.psk[0] == 1) && ch.pskLen > 0) { icLock(tEnd, y + 8, C_GOLD); tEnd += 14; }
    }
    if (!convSounds(k)) icBellOff(tEnd, y + 7, C_FAINT);
    const Message* last = lastOf(k);
    if (last) {
      const char* who = last->from == local ? (last->bot ? "bot" : L("eu", "me")) : nodeLabel(last->from);
      if (k.dm && last->from != local) snprintf(buf, sizeof(buf), "%s", last->text);
      else snprintf(buf, sizeof(buf), "%s: %s", who, last->text);
      fit(buf, W - 100, f, sizeof(f), F_SMALL);
      txt(56, y + 22, f, C_DIM, F_SMALL);
    } else {
      txt(56, y + 22, L("sem mensagens", "no messages"), C_FAINT, F_SMALL);
    }
    size_t un = D.msgs->unread(k, local);
    if (last) {
      char clock[16];
      fmtClock(last->epoch ? last->epoch + platform::tzOffsetMin() * 60 : 0, clock, sizeof(clock));
      if (!last->epoch) fmtAge(millis() - last->ms, clock, sizeof(clock));
      txt(W - 13, y + 12, clock, un ? C_ACCENT : C_DIM, F_SMALL, textdatum_t::middle_right);
    }
    if (un) {
      snprintf(buf, sizeof(buf), "%u", unsigned(un));
      int w = max(15, txtW(buf, F_SMALLB) + 8);
      cv.fillRoundRect(W - 13 - w, y + 20, w, 12, 6, C_ACCENT);
      txt(W - 13 - w / 2, y + 26, buf, C_BG, F_SMALLB, textdatum_t::middle_center);
    }
    const bool nextIsRow = i + 1 < n && !(list[i + 1].dm && int(i + 1) == firstDm);
    if (!sel && nextIsRow && !sr.selected(int(i + 1))) cv.drawFastHLine(56, y + RH - 1, W - 66, C_LINE);
  }
  scrollEnd(sr);
  drawHint(L("\xE2\x86\x91\xE2\x86\x93|escolher;OK|abrir;M|som;D D|apagar",
             "\xE2\x86\x91\xE2\x86\x93|choose;OK|open;M|sound;D D|delete"));
}

static const char* statusLabel(const Message& m) {
  switch (m.status) {
    case MSG_QUEUED: return L("na fila", "queued");
    case MSG_SENT: return m.isDm ? L("enviada", "sent") : L("enviada, n\xC3\xA3o confirmada", "sent, not confirmed");
    case MSG_RELAYED: return m.isDm ? L("retransmitida", "relayed") : L("confirmada", "confirmed");
    case MSG_DELIVERED: return L("entregue", "delivered");
    case MSG_FAILED:
      switch (m.errorReason) {
        case 39: return L("falhou: sem a chave do destino", "failed: no key for them");
        case 35: return L("falhou: n\xC3\xA3o tem a nossa chave", "failed: they lack our key");
        case 34: return L("falhou: PKI", "failed: PKI");
        case 6: return L("falhou: n\xC3\xA3o decifrou", "failed: could not decrypt");
        case 7: return L("falhou: grande demais", "failed: too large");
        case 5: return L("falhou: sem resposta", "failed: no answer");
        default: return L("falhou", "failed");
      }
    default: return "";
  }
}

static void drawChat() {
  const uint32_t local = D.mesh->localNum();
  char buf[160], f[160];
  // cabeçalho da conversa
  const int hy = TOP + 11;
  if (chatKey.dm) {
    nodeBadge(8, hy - 8, chatKey.peer, 0, 16);
    int x = 8 + txtW(shortLabel(chatKey.peer), F_SMALLB) + 10 + 6;
    fit(nodeLong(chatKey.peer), W - x - 110, f, sizeof(f), F_BOLD);
    txt(x, hy, f, C_TEXT, F_BOLD, textdatum_t::middle_left);
    x += txtW(f, F_BOLD) + 8;
    const Node* pn = D.nodes->get(chatKey.peer);
    if (!D.mesh->pkiActive()) {
      txt(x, hy, L("sem cifra (radioamador)", "unencrypted (ham)"), C_ORANGE, F_SMALL, textdatum_t::middle_left);
    } else if (pn && pn->hasPublicKey) {
      icLock(x, hy - 5, pn->keyMismatch ? C_RED : C_ACCENT);
      txt(x + 12, hy, pn->keyMismatch ? L("chave mudou!", "key changed!") : L("cifrada (PKI)", "encrypted (PKI)"),
          pn->keyMismatch ? C_RED : C_ACCENT, F_SMALL, textdatum_t::middle_left);
    } else {
      txt(x, hy, L("sem chave: a pedir NodeInfo", "no key: ask NodeInfo"), C_ORANGE, F_SMALL, textdatum_t::middle_left);
    }
  } else {
    const ChannelCfg& ch = config::get().channel[chatKey.channel];
    const bool priv = !(ch.pskLen == 1 && ch.psk[0] == 1) && ch.pskLen > 0;
    cv.fillRoundRect(8, hy - 8, 17, 16, 4, priv ? C_GOLD_D : C_ACCENT_D);
    txt(16, hy + 1, "#", priv ? C_GOLD : C_ACCENT, F_BOLD, textdatum_t::middle_center);
    fit(D.mesh->channelName(chatKey.channel), 150, f, sizeof(f), F_BOLD);
    txt(31, hy, f, C_TEXT, F_BOLD, textdatum_t::middle_left);
    snprintf(buf, sizeof(buf), "\xC2\xB7 %s %d", L("canal", "channel"), chatKey.channel);
    txt(31 + txtW(f, F_BOLD) + 6, hy, buf, C_DIM, F_SMALL, textdatum_t::middle_left);
  }
  cv.drawFastHLine(0, TOP + 22, W, C_LINE);
  // índices das mensagens desta conversa (mais recente primeiro)
  static uint16_t (&idx)[MAX_MESSAGES] = psram::cold<uint16_t[MAX_MESSAGES]>();
  int n = 0;
  for (size_t i = D.msgs->count(); i-- > 0;)
    if (D.msgs->keyOf(D.msgs->at(i), local) == chatKey) idx[n++] = uint16_t(i);
  // caixa de escrita
  const int composeH = replyTo ? 40 : 26;
  const int bottom = BOTTOM - composeH;
  const int areaTop = TOP + 23;
  const auto msgId = [&](int k, uint32_t& epoch) {
    const Message& m = D.msgs->at(idx[k]);
    epoch = m.epoch;
    return m.id ^ (m.from * 31u) ^ (m.ms * 2654435761u);
  };
  drawBubbles(n, msgSel, areaTop, bottom, msgId, [&](int k, Bubble& b) {
    const Message& m = D.msgs->at(idx[k]);
    b.text = m.text;
    b.mine = m.from == local;
    b.epoch = m.epoch;
    char clock[16];
    fmtClock(m.epoch ? m.epoch + platform::tzOffsetMin() * 60 : 0, clock, sizeof(clock));
    if (b.mine) snprintf(b.meta, sizeof(b.meta), "%s%s \xC2\xB7 %s", m.bot ? "bot \xC2\xB7 " : "", clock, statusLabel(m));
    else {
      char hops[24] = "";
      if (m.viaMqtt) snprintf(hops, sizeof(hops), " \xC2\xB7 MQTT");
      else if (m.hops == 0) snprintf(hops, sizeof(hops), " \xC2\xB7 %s", L("direto", "direct"));
      else if (m.hops > 0) snprintf(hops, sizeof(hops), " \xC2\xB7 %d %s", m.hops, m.hops == 1 ? L("salto", "hop") : L("saltos", "hops"));
      snprintf(b.meta, sizeof(b.meta), "%s \xC2\xB7 %.1f dB%s", clock, m.snr, hops);
    }
    const bool checks = b.mine && (m.status == MSG_DELIVERED || m.status == MSG_RELAYED);
    b.checks = checks ? (m.status == MSG_DELIVERED ? 2 : 1) : 0;
    if (m.replyId) {
      b.hasQuote = true;
      const Message* orig = D.msgs->findById(m.replyId, 0);
      if (orig) snprintf(b.quote, sizeof(b.quote), "%s: %s", nodeLabel(orig->from), orig->text);
      else snprintf(b.quote, sizeof(b.quote), "\xE2\x80\xA6");
    }
    if (!b.mine) {
      b.showBadge = true;
      b.badgeId = m.from;
      snprintf(b.badgeText, sizeof(b.badgeText), "%s", shortLabel(m.from));
    }
    b.highlight = replyTo && m.id == replyTo;
    b.metaColor = C_DIM;
    if (b.mine && m.status == MSG_FAILED) b.metaColor = C_RED;
    else if (checks) b.metaColor = C_ACCENT;
    else if (b.mine && m.status == MSG_SENT && !m.isDm) b.metaColor = C_ORANGE;
  });
  // escrita
  if (replyTo) {
    const Message* orig = D.msgs->findById(replyTo, 0);
    snprintf(buf, sizeof(buf), "%s %s: %s", L("a responder a", "replying to"), orig ? nodeLabel(orig->from) : "?",
             orig ? orig->text : "");
  }
  composeBox(bottom, compose, replyTo ? buf : nullptr, 200);
  drawHint(compose[0] ? L("Enter|enviar;\xE2\x86\x91\xE2\x86\x93|escolher;OK|acento;Del|apagar",
                         "Enter|send;\xE2\x86\x91\xE2\x86\x93|select;OK|accent;Del|delete")
                       : L("Enter|enviar;\xE2\x86\x91\xE2\x86\x93|escolher;OK|responder;Del|voltar",
                           "Enter|send;\xE2\x86\x91\xE2\x86\x93|select;OK|reply;Del|back"));
}

static void handleMsgs(const InputEvent& ev) {
  if (!inChat) {
    ConvKey list[40];
    size_t n = buildConvList(list, 40);
    if (ev.kind == IN_UP && convSel > 0) convSel--;
    else if (ev.kind == IN_DOWN && convSel + 1 < int(n)) convSel++;
    else if ((ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) && n) openChat(list[convSel]);
    else if (ev.kind == IN_KEY && (ev.key == 'm' || ev.key == 'M') && n) toggleConvSound(list[convSel]);
    else if (ev.kind == IN_KEY && (ev.key == 'd' || ev.key == 'D') && n) {
      const ConvKey k = list[convSel];
      if (!confirmed(100 + convSel, k.dm ? L("D outra vez para apagar esta conversa", "D again to delete this chat")
                                         : L("D outra vez para limpar o hist\xC3\xB3rico do canal", "D again to clear the channel history")))
        return;
      size_t gone = D.msgs->removeConversation(k, D.mesh->localNum());
      char t[48];
      snprintf(t, sizeof(t), "%u %s", unsigned(gone), L("mensagens apagadas", "messages deleted"));
      toast(t);
    }
    return;
  }
  const uint32_t local = D.mesh->localNum();
  int total = 0;
  for (size_t i = 0; i < D.msgs->count(); i++)
    if (D.msgs->keyOf(D.msgs->at(i), local) == chatKey) total++;
  switch (ev.kind) {
    case IN_UP:
      if (msgSel + 1 < total) msgSel++;
      break;
    case IN_DOWN:
      if (msgSel >= 0) msgSel--;
      break;
    case IN_CLICK:
      if (compose[0] && cycleAccent(compose, sizeof(compose))) break;
      if (msgSel >= 0) {
        // responder à mensagem seleccionada
        int k = 0;
        for (size_t i = D.msgs->count(); i-- > 0;) {
          const Message& m = D.msgs->at(i);
          if (!(D.msgs->keyOf(m, local) == chatKey)) continue;
          if (k++ == msgSel) {
            replyTo = replyTo == m.id ? 0 : m.id;
            break;
          }
        }
      }
      break;
    case IN_KEY:
      if (ev.key == '\r') {
        if (!compose[0]) break;
        if (strlen(compose) > 200) { toast(L("Demasiado comprida (200 bytes)", "Too long (200 bytes)")); break; }
        if (Message* sent = D.mesh->sendText(chatKey, compose, replyTo)) {
          compose[0] = 0;
          replyTo = 0;
          chatToEnd(&msgSel);
          if (sent->status == MSG_FAILED && sent->errorReason == 39)
            toast(L("Sem a chave dele: pedida NodeInfo, tente daqui a pouco", "No key yet: NodeInfo requested, retry soon"));
        } else {
          toast(L("Fila cheia, tenta j\xC3\xA1", "Queue full, try again"));
        }
      } else if (ev.key == 0x08) {
        if (compose[0]) backspaceUtf8(compose);
        else if (replyTo) replyTo = 0;
        else if (msgSel >= 0) msgSel = -1;
        else inChat = false;
      } else {
        appendKey(compose, sizeof(compose), ev.key, 220);
      }
      break;
    default:
      break;
  }
  D.msgs->markRead(chatKey, local);
}

// ── Mapa ────────────────────────────────────────────────────────────────────
// O mapa (online, guardado no cartão, ou o radar) vem do kit; aqui só se diz o
// que desenhar.
static MapSeg mapSegs[48];

static MapScene buildScene() {
  static MapPt (&mapPts)[MAX_NODES] = psram::cold<MapPt[MAX_NODES]>();
  MapScene s;
  const uint32_t now = millis();
  const GpsState& g = gps::state();
  s.haveMe = g.fix;
  s.myLat = g.lat;
  s.myLon = g.lon;
  int n = 0;
  for (size_t i = 0; i < D.nodes->count() && n < MAX_NODES; i++) {
    const Node& nd = D.nodes->at(i);
    if (!nd.hasPos || nd.num == D.mesh->localNum()) continue;
    MapPt& p = mapPts[n];
    p.lat = nd.lat();
    p.lon = nd.lon();
    p.id = nd.num;
    snprintf(p.label, sizeof(p.label), "%s", shortLabel(nd.num));
    p.focus = nd.num == focusNode;
    if (p.focus) { p.color = C_ACCENT; s.focus = n; }
    else if (now - nd.lastHeardMs < 5000) p.color = C_CYAN;  // pacote acabado de chegar
    else p.color = nd.viaMqtt ? C_PURPLE : nodeColor(nd.num);
    n++;
  }
  s.pts = mapPts;
  s.n = n;
  // ligações NeighborInfo e último traceroute
  int ns = 0;
  const Metrics& mt = *D.metrics;
  for (uint8_t i = 0; i < mt.linkCount && ns < 48; i++) {
    const Node* a = D.nodes->get(mt.links[i].a);
    const Node* b = D.nodes->get(mt.links[i].b);
    if (!a || !b || !a->hasPos || !b->hasPos) continue;
    MapSeg& sg = mapSegs[ns++];
    sg = MapSeg();
    sg.la1 = a->lat(); sg.lo1 = a->lon(); sg.la2 = b->lat(); sg.lo2 = b->lon();
  }
  // Último traceroute, como no MeshDeckWeb: a ida e a volta salto a salto, com
  // o SNR de cada um; os nós sem posição saltam-se (linha tracejada).
  const TraceState& tr = D.mesh->trace();
  if (tr.phase == TraceState::DONE) {
    const uint32_t me = D.mesh->localNum();
    auto posOf = [&](uint32_t num, double& la, double& lo) {
      if (num == me && g.fix) { la = g.lat; lo = g.lon; return true; }
      const Node* nd = D.nodes->get(num);
      if (!nd || !nd->hasPos) return false;
      la = nd->lat();
      lo = nd->lon();
      return true;
    };
    auto snrOf = [](const int8_t* v, uint8_t len, int i) {  // SNR × 4; -128 = desconhecido
      return i < len && v[i] != INT8_MIN ? v[i] / 4.0f : NAN;
    };
    uint32_t chain[mesh::MAX_ROUTE + 2];
    float snr[mesh::MAX_ROUTE + 2];
    // volta primeiro: a ida (mais grossa) fica por cima quando coincidem
    if (tr.rd.snrBackLen) {
      int cn = 0;
      chain[cn] = tr.target; snr[cn++] = NAN;
      for (int i = 0; i < tr.rd.routeBackLen; i++) { chain[cn] = tr.rd.routeBack[i]; snr[cn] = snrOf(tr.rd.snrBack, tr.rd.snrBackLen, cn - 1); cn++; }
      chain[cn] = me; snr[cn] = snrOf(tr.rd.snrBack, tr.rd.snrBackLen, cn - 1); cn++;
      ns += routeSegs(mapSegs + ns, 48 - ns, cn, [&](int i, double& la, double& lo) { return posOf(chain[i], la, lo); }, snr, false);
    }
    int cn = 0;
    chain[cn] = me; snr[cn++] = NAN;
    for (int i = 0; i < tr.rd.routeLen; i++) { chain[cn] = tr.rd.route[i]; snr[cn] = snrOf(tr.rd.snrTowards, tr.rd.snrTowardsLen, cn - 1); cn++; }
    chain[cn] = tr.target; snr[cn] = snrOf(tr.rd.snrTowards, tr.rd.snrTowardsLen, cn - 1); cn++;
    ns += routeSegs(mapSegs + ns, 48 - ns, cn, [&](int i, double& la, double& lo) { return posOf(chain[i], la, lo); }, snr, true);
  }
  s.segs = mapSegs;
  s.ns = ns;
  return s;
}

static void focusCard() {
  const Node* f = D.nodes->get(focusNode);
  if (!f) return;
  const GpsState& g = gps::state();
  char sub[96];
  distBearingAge(g.fix, g.lat, g.lon, f->hasPos, f->hasPos ? f->lat() : 0, f->hasPos ? f->lon() : 0,
                 millis() - f->lastHeardMs, sub, sizeof(sub));
  mapCard(f->num, shortLabel(f->num), f->longName[0] ? f->longName : f->label(), sub);
}

static void drawMap() {
  MapScene s = buildScene();
  if (!drawMapScene(s, mapZoom, mapKmPerPx)) {
    drawHint(L("\xE2\x86\x91\xE2\x86\x93|zoom;OK|pr\xC3\xB3ximo n\xC3\xB3", "\xE2\x86\x91\xE2\x86\x93|zoom;OK|next node"));
    return;
  }
  focusCard();
  drawHint(L("\xE2\x86\x91\xE2\x86\x93|zoom;0|auto;OK|pr\xC3\xB3ximo n\xC3\xB3;Enter|detalhes",
             "\xE2\x86\x91\xE2\x86\x93|zoom;0|auto;OK|next node;Enter|details"));
}

static void focusNextWithPos() {
  size_t n = D.nodes->count();
  if (!n) return;
  size_t start = 0;
  for (size_t i = 0; i < n; i++)
    if (D.nodes->at(i).num == focusNode) start = i + 1;
  for (size_t k = 0; k < n; k++) {
    const Node& c = D.nodes->at((start + k) % n);
    if (c.hasPos && c.num != D.mesh->localNum()) { focusNode = c.num; return; }
  }
}

static void handleMap(const InputEvent& ev) {
  MapScene s = buildScene();
  if (handleMapZoom(s, ev, mapZoom, mapKmPerPx)) return;
  if (ev.kind == IN_CLICK) focusNextWithPos();
  else if (ev.kind == IN_KEY && ev.key == '\r' && focusNode) {
    refreshNodeOrder();
    for (size_t i = 0; i < nodeOrderN; i++)
      if (D.nodes->at(nodeOrder[i]).num == focusNode) { nodeSel = int(i); nodeDetail = true; tab = T_NODES; }
  }
}

// ── Navegação ───────────────────────────────────────────────────────────────
// Nós com posição, do mais perto para o mais longe.
static size_t navList(uint16_t* out) {
  const GpsState& g = gps::state();
  uint16_t order[MAX_NODES];
  size_t n = D.nodes->sorted(order, MAX_NODES, NodeDB::BY_DISTANCE, nullptr, g.lat, g.lon, g.fix), k = 0;
  for (size_t i = 0; i < n; i++) {
    const Node& nd = D.nodes->at(order[i]);
    if (nd.hasPos && nd.num != D.mesh->localNum()) out[k++] = order[i];
  }
  return k;
}

static void drawNav() {
  const GpsState& g = gps::state();
  char buf[96], f[64];
  // bússola: cima = curso GPS quando nos mexemos, senão o norte
  const int cx = 82, cy = TOP + 95, R = 70;
  const bool moving = g.fix && g.speedKmh > 3;
  // Definição "Bússola": segue o rumo do GPS (em movimento) ou norte sempre em cima.
  const bool courseUp = moving && !config::get().compass;
  const float up = courseUp ? g.courseDeg : 0;
  drawCompass(cx, cy, R, up);
  if (moving && !courseUp) drawCourseMark(cx, cy, R, g.courseDeg);
  const Node* t = D.nodes->get(focusNode);
  const int x0 = 166;
  int y = TOP + 6;
  if (t) {
    nodeBadge(x0, y, t->num, 0, 16);
    int bx = x0 + txtW(shortLabel(t->num), F_SMALLB) + 16;
    fit(t->longName[0] ? t->longName : t->label(), W - bx - 6, f, sizeof(f), F_BOLD);
    txt(bx, y + 8, f, C_TEXT, F_BOLD, textdatum_t::middle_left);
  }
  y += 22;
  if (t && t->hasPos && g.fix) {
    double km = haversineKm(g.lat, g.lon, t->lat(), t->lon());
    double brg = bearingDeg(g.lat, g.lon, t->lat(), t->lon());
    float rel = float(brg) - up;
    const float relCourse = float(brg) - (moving ? g.courseDeg : 0);  // à frente = no nosso rumo
    bool ahead = fabsf(fmodf(relCourse + 540.0f, 360.0f) - 180.0f) < 15;
    uint16_t col = ahead || !moving ? C_ACCENT : C_GOLD;
    drawNeedle(cx, cy, R, rel, col);
    y = drawDistance(x0, y, km, brg, col);
    char age[16];
    fmtAge(millis() - t->posMs, age, sizeof(age));
    snprintf(buf, sizeof(buf), "%s %s", L("posi\xC3\xA7\xC3\xA3o de h\xC3\xA1", "position"), age);
    txt(x0, y, buf, C_DIM, F_SMALL);
    y += 13;
    char hops[16];
    hopsText(*t, hops, sizeof(hops));
    snprintf(buf, sizeof(buf), "SNR %.1f dB \xC2\xB7 %s", t->snr, hops);
    txt(x0, y, buf, C_DIM, F_SMALL);
    y += 13;
    txt(x0, y, courseUp ? L("cima = curso GPS", "up = GPS course") : moving ? L("cima = norte \xC2\xB7 rumo a amarelo", "up = north \xC2\xB7 course in yellow") : L("cima = norte", "up = north"), C_FAINT, F_SMALL);
  } else {
    cv.fillCircle(cx, cy, 5, C_TEXT);
    txt(x0, y + 4, t ? (!g.fix ? L("\xC3\x80 espera de GPS", "Waiting for GPS fix") : L("Sem posi\xC3\xA7\xC3\xA3o", "No position"))
                     : L("Nenhum n\xC3\xB3 escolhido", "No node chosen"),
        C_DIM, F_BODY);
    txt(x0, y + 22, L("\xE2\x86\x91\xE2\x86\x93 escolhe um n\xC3\xB3", "\xE2\x86\x91\xE2\x86\x93 to pick a node"), C_FAINT, F_SMALL);
  }
  gpsCard(x0, BOTTOM - 50);
  drawHint(L("\xE2\x86\x91\xE2\x86\x93|outro n\xC3\xB3;M|ver no mapa;OK|detalhes", "\xE2\x86\x91\xE2\x86\x93|other node;M|on map;OK|details"));
}

static void handleNav(const InputEvent& ev) {
  uint16_t list[MAX_NODES];
  size_t n = navList(list);
  if (!n) return;
  int cur = -1;
  for (size_t i = 0; i < n; i++)
    if (D.nodes->at(list[i]).num == focusNode) cur = int(i);
  if (ev.kind == IN_UP) focusNode = D.nodes->at(list[cur <= 0 ? n - 1 : cur - 1]).num;
  else if (ev.kind == IN_DOWN) focusNode = D.nodes->at(list[cur < 0 || cur + 1 >= int(n) ? 0 : cur + 1]).num;
  else if (ev.kind == IN_KEY && (ev.key == 'm' || ev.key == 'M')) tab = T_MAP;
  else if ((ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) && focusNode) {
    refreshNodeOrder();
    for (size_t i = 0; i < nodeOrderN; i++)
      if (D.nodes->at(nodeOrder[i]).num == focusNode) { nodeSel = int(i); nodeDetail = true; nodeMenuSel = 0; tab = T_NODES; }
  }
}

// ── Traceroute ──────────────────────────────────────────────────────────────
static void drawTrace() {
  const TraceState& tr = D.mesh->trace();
  char buf[120], f[96];
  // cabeçalho: destino e estado
  int y = TOP + 4;
  cv.fillRoundRect(6, y, W - 12, 30, 7, C_PANEL);
  const uint32_t target = tr.phase != TraceState::IDLE ? tr.target : focusNode;
  if (target) {
    nodeBadge(12, y + 7, target, 40, 16);
    fit(nodeLong(target), 150, f, sizeof(f), F_BOLD);
    txt(58, y + 15, f, C_TEXT, F_BOLD, textdatum_t::middle_left);
  } else {
    txt(14, y + 15, L("Escolhe um n\xC3\xB3 nos N\xC3\xB3s (tecla T)", "Pick a node in Nodes (key T)"), C_DIM, F_BODY,
        textdatum_t::middle_left);
  }
  switch (tr.phase) {
    case TraceState::WAITING:
      snprintf(buf, sizeof(buf), "%s %us", L("\xC3\xA0 espera", "waiting"), unsigned((millis() - tr.startedMs) / 1000));
      pill(W - 12 - txtW(buf, F_SMALL) - 12, y + 8, buf, C_GOLD, C_GOLD_D);
      break;
    case TraceState::TIMEOUT:
      snprintf(buf, sizeof(buf), "%s", L("sem resposta", "no reply"));
      pill(W - 12 - txtW(buf, F_SMALL) - 12, y + 8, buf, C_RED, C_RED_D);
      break;
    case TraceState::DONE:
      snprintf(buf, sizeof(buf), "%.1f s", (tr.doneMs - tr.startedMs) / 1000.0f);
      pill(W - 12 - txtW(buf, F_SMALL) - 12, y + 8, buf, C_ACCENT, C_ACCENT_D);
      break;
    default:
      break;
  }
  y += 38;
  if (tr.phase != TraceState::DONE) {
    const char* msg = tr.phase == TraceState::IDLE ? L("Nenhum traceroute ainda.", "No traceroute yet.")
                    : tr.phase == TraceState::WAITING ? L("A rota aparece quando o destino responder.", "The route shows when the target replies.")
                                                      : L("O destino n\xC3\xA3o respondeu a tempo.", "The target did not answer in time.");
    txt(W / 2, y + 40, msg, C_DIM, F_BODY, textdatum_t::top_center);
    drawHint(L("OK|traceroute ao destino;30 s entre cada", "OK|trace the target;30 s apart"));
    return;
  }
  // duas colunas: ida e volta, cada salto com o SNR com que foi ouvido
  auto column = [&](int x, const char* title, const uint32_t* route, int rlen, const int8_t* snr, int slen,
                    uint32_t from, uint32_t to, float lastSnr, bool lastFromLocal) {
    int yy = y;
    sectionLabel(x, yy + 6, title, x + 144);
    yy += 16;
    uint32_t hops[mesh::MAX_ROUTE + 2];
    int n = 0;
    hops[n++] = from;
    for (int i = 0; i < rlen; i++) hops[n++] = route[i];
    hops[n++] = to;
    const int step = min(22, (BOTTOM - yy - 4) / n);
    for (int i = 0; i < n; i++) {
      const int ry = yy + i * step;
      if (i + 1 < n) cv.drawFastVLine(x + 20, ry + 16, step - 16, C_LINE);
      if (hops[i] == 0xFFFFFFFF) badge(x, ry, "?", C_LINE, 40, 16, C_TEXT);
      else nodeBadge(x, ry, hops[i], 40, 16);
      if (i == 0) {
        txt(x + 48, ry + 8, L("origem", "origin"), C_FAINT, F_SMALL, textdatum_t::middle_left);
        continue;
      }
      bool has = (i - 1) < slen;
      float v = has ? snr[i - 1] / 4.0f : 0;
      if (i == n - 1 && lastFromLocal) { has = true; v = lastSnr; }
      if (has) {
        icSignal(x + 48, ry + 3, v);
        snprintf(buf, sizeof(buf), "%.1f dB", v);
        txt(x + 68, ry + 8, buf, snrColor(v), F_SMALL, textdatum_t::middle_left);
      } else {
        txt(x + 48, ry + 8, "?", C_FAINT, F_SMALL, textdatum_t::middle_left);
      }
    }
  };
  column(8, L("Ida", "Forward"), tr.rd.route, tr.rd.routeLen, tr.rd.snrTowards, tr.rd.snrTowardsLen,
         D.mesh->localNum(), tr.target, 0, false);
  column(166, L("Volta", "Back"), tr.rd.routeBack, tr.rd.routeBackLen, tr.rd.snrBack, tr.rd.snrBackLen, tr.target,
         D.mesh->localNum(), tr.snrBackLocal, true);
  drawHint(L("OK|repetir;M|ver no mapa;30 s entre cada", "OK|again;M|show on map;30 s apart"));
}

static void handleTrace(const InputEvent& ev) {
  if (ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) {
    if (!focusNode) { toast(L("Escolhe um n\xC3\xB3 primeiro", "Pick a node first")); return; }
    if (D.mesh->startTraceroute(focusNode)) toast(L("Traceroute enviado", "Traceroute sent"));
    else toast(L("Espera 30 s entre traceroutes", "Wait 30 s between traceroutes"));
  } else if (ev.kind == IN_KEY && (ev.key == 'm' || ev.key == 'M')) {  // a rota no mapa, como no MeshDeckWeb
    const TraceState& tr = D.mesh->trace();
    if (tr.target) focusNode = tr.target;
    mapZoom = 0;  // zoom automático: cabe a rota toda
    mapKmPerPx = 0;
    tab = T_MAP;
  }
}

// ── Métricas ────────────────────────────────────────────────────────────────
static void drawMetrics() {
  const Metrics& m = *D.metrics;
  const uint32_t now = millis();
  AirInfo air;
  if (D.airInfo) D.airInfo(air);
  char buf[96], v[48], sub[48];
  static const char* titlesPt[] = {"Vis\xC3\xA3o geral", "N\xC3\xB3 local", "Canal e airtime", "Qualidade RF",
                                   "Tr\xC3\xA1" "fego", "Fiabilidade e lat\xC3\xAAncia", "Vizinhan\xC3\xA7" "a e alcance",
                                   "N\xC3\xB3s e bateria"};
  static const char* titlesEn[] = {"Overview", "Local node", "Channel & airtime", "RF quality",
                                   "Traffic", "Reliability & latency", "Neighbourhood & range", "Nodes & battery"};
  txt(8, TOP + 10, (config::get().lang ? titlesEn : titlesPt)[metricsPage], C_TEXT, F_BOLD, textdatum_t::middle_left);
  int px = W - 8 - (METRICS_PAGES - 1) * 6 - 12;
  for (int i = 0; i < METRICS_PAGES; i++) {
    if (i == metricsPage) cv.fillRoundRect(px, TOP + 8, 9, 4, 2, C_ACCENT);
    else cv.fillCircle(px + 1, TOP + 10, 1, C_FAINT);
    px += i == metricsPage ? 12 : 6;
  }
  int y = TOP + 22;
  const int CW = W - 16;
  switch (metricsPage) {
    case 0: {
      const int gw = (CW - 2 * 6) / 3, gh = 50;
      uint32_t lastHour = 0;
      if (const HourBucket* b = m.hour(now, 0)) lastHour = b->rx;
      snprintf(v, sizeof(v), "%u", unsigned(m.rxTotal));
      snprintf(sub, sizeof(sub), "+%u %s", unsigned(lastHour), L("esta hora", "this hour"));
      kpi(8, y, gw, gh, L("Pacotes RX", "Packets RX"), v, sub, C_BLUE);
      int direct = 0;
      for (size_t i = 0; i < D.nodes->count(); i++) {
        const Node& n = D.nodes->at(i);
        direct += n.hops == 0 && !n.viaMqtt && n.num != D.mesh->localNum() && now - n.lastHeardMs < 3600000;
      }
      snprintf(v, sizeof(v), "%u", unsigned(D.nodes->heardWithin(now, 3600000)));
      snprintf(sub, sizeof(sub), "%d %s \xC2\xB7 %u/24h", direct, L("diretos", "direct"), unsigned(D.nodes->heardWithin(now, 86400000)));
      kpi(8 + gw + 6, y, gw, gh, L("N\xC3\xB3s (1 h)", "Nodes (1 h)"), v, sub, C_ACCENT);
      snprintf(v, sizeof(v), "%.1f dB", m.avgSnr());
      kpi(8 + 2 * (gw + 6), y, gw, gh, L("SNR m\xC3\xA9" "dio", "Avg SNR"), m.snrN ? v : "-",
          m.avgSnr() < snrFairDb() ? L("sinal fraco", "weak signal") : L("sinal razo\xC3\xA1vel", "signal fine"), snrColor(m.avgSnr()));
      y += gh + 6;
      snprintf(v, sizeof(v), "%.1f%%", m.channelUtilization(now));
      snprintf(sub, sizeof(sub), air.unlimited() ? "TX %.2f%%" : "TX %.2f%% / %.0f%%", air.pct(), air.limitPct);
      kpi(8, y, gw, gh, L("Canal (ChU)", "Channel (ChU)"), v, sub,
          worseColor(chutilColor(m.channelUtilization(now)), airColor(air)));
      if (m.dmSent) {
        snprintf(v, sizeof(v), "%u%%", unsigned(m.dmAcked * 100 / m.dmSent));
        snprintf(sub, sizeof(sub), "%u %s %u", unsigned(m.dmAcked), L("de", "of"), unsigned(m.dmSent));
      } else {
        snprintf(v, sizeof(v), "-");
        snprintf(sub, sizeof(sub), "%s", L("nenhuma enviada", "none sent"));
      }
      kpi(8 + gw + 6, y, gw, gh, L("DMs entregues", "DMs delivered"), v, sub,
          m.dmSent ? rateColor(m.dmAcked * 100.0f / m.dmSent) : C_DIM);
      snprintf(v, sizeof(v), "%.2f", m.avgHops());
      snprintf(sub, sizeof(sub), "hop limit %u", config::get().hopLimit);
      kpi(8 + 2 * (gw + 6), y, gw, gh, L("Saltos m\xC3\xA9" "dios", "Avg hops"), v, sub, C_PURPLE);
      y += gh + 6;
      float hrs[HOURS];
      float mx = 1;
      for (int i = 0; i < HOURS; i++) {
        const HourBucket* b = m.hour(now, HOURS - 1 - i);
        hrs[i] = b ? b->rx : 0;
        mx = max(mx, hrs[i]);
      }
      chartCard(8, y, CW, BOTTOM - 5 - y, L("Pacotes por hora", "Packets per hour"), "24 h", hrs, HOURS, mx, C_BLUE);
      break;
    }
    case 1: {
      cv.fillRoundRect(8, y, CW, 8 * 21 + 4, 7, C_PANEL);
      y += 2;
      char id[12];
      mesh::nodeIdString(D.mesh->localNum(), id);
      snprintf(v, sizeof(v), "%s %s", shortLabel(D.mesh->localNum()), id);
      kvRow(8, y, CW, L("N\xC3\xB3", "Node"), v, C_GOLD);
      y += 21;
      snprintf(v, sizeof(v), "%.3f MHz %s %s", D.mesh->frequency(), D.mesh->region().name, D.mesh->preset().name);
      kvRow(8, y, CW, L("R\xC3\xA1" "dio", "Radio"), v);
      y += 21;
      snprintf(v, sizeof(v), "%.2f V (%d%%)", power::voltage(), min(power::percent(), 100));
      kvRow(8, y, CW, L("Bateria", "Battery"), v, battColor(power::percent()));
      y += 21;
      uint32_t up = D.mesh->uptimeS();
      snprintf(v, sizeof(v), "%ud %02uh %02um", unsigned(up / 86400), unsigned(up % 86400 / 3600), unsigned(up % 3600 / 60));
      kvRow(8, y, CW, "Uptime", v);
      y += 21;
      snprintf(v, sizeof(v), "%u KB \xC2\xB7 PSRAM %u KB", unsigned(ESP.getFreeHeap() / 1024), unsigned(ESP.getFreePsram() / 1024));
      kvRow(8, y, CW, L("Mem\xC3\xB3ria livre", "Free memory"), v);
      y += 21;
      kvRow(8, y, CW, L("Cart\xC3\xA3o SD", "SD card"), D.sdOk() ? L("presente", "present") : L("ausente", "absent"),
            D.sdOk() ? C_ACCENT : C_DIM);
      y += 21;
      snprintf(v, sizeof(v), "%u", unsigned(D.mesh->queueLength()));
      kvRow(8, y, CW, L("Fila TX", "TX queue"), v);
      y += 21;
      size_t mine = 0, total = D.msgs->count();
      for (size_t i = 0; i < total; i++) mine += D.msgs->at(i).from == D.mesh->localNum();
      snprintf(v, sizeof(v), "%u %s \xC2\xB7 %u %s", unsigned(total - mine), L("recebidas", "received"), unsigned(mine),
               L("enviadas", "sent"));
      kvRow(8, y, CW, L("Mensagens", "Messages"), v, C_TEXT, false);
      break;
    }
    case 2: {
      float s[CHUTIL_SAMPLES];
      float mx = 5;
      int n = m.chutilCount;
      for (int i = 0; i < n; i++) {
        s[i] = m.chutil[(m.chutilHead + CHUTIL_SAMPLES - n + i) % CHUTIL_SAMPLES];
        mx = max(mx, s[i]);
      }
      snprintf(buf, sizeof(buf), "ChU %.1f%% %s", m.channelUtilization(now), L("agora", "now"));
      const int h1 = 60;
      uint16_t sc[CHUTIL_SAMPLES];
      for (int i = 0; i < n; i++) sc[i] = chutilColor(s[i]);
      if (n) chartCard(8, y, CW, h1, buf, L("a cada 10 min", "every 10 min"), s, n, mx, C_CYAN, -1, sc);
      else {
        cv.fillRoundRect(8, y, CW, h1, 7, C_PANEL);
        txt(16, y + 5, buf, C_DIM, F_SMALL);
        txt(W / 2, y + 30, L("primeira amostra aos 10 min", "first sample at 10 min"), C_FAINT, F_SMALL, textdatum_t::top_center);
      }
      y += h1 + 5;
      airCardFull(air, 8, y, CW, AIR_CARD_H);
      y += AIR_CARD_H + 5;
      float duty[HOURS];
      for (int i = 0; i < HOURS; i++) {
        const HourBucket* b = m.hour(now, HOURS - 1 - i);
        duty[i] = b ? b->txAirMs / 36000.0f : 0;  // % da hora
      }
      const float limit = air.limitPct;
      snprintf(buf, sizeof(buf), "%s", L("TX desta app, hora a hora (24 h)", "This app's TX, hour by hour (24 h)"));
      snprintf(v, sizeof(v), "%s %.0f%%", L("limite", "limit"), limit);
      uint16_t dc[HOURS];
      for (int i = 0; i < HOURS; i++) dc[i] = dutyColor(duty[i], limit);
      chartCard(8, y, CW, BOTTOM - 5 - y, buf, limit < 100 ? v : nullptr, duty, HOURS, limit < 100 ? limit * 1.2f : 10,
                C_ORANGE, limit < 100 ? limit : -1, dc);
      break;
    }
    case 3: {
      float s[SNR_BINS], r[RSSI_BINS], h[8];
      float ms = 1, mr = 1, mh = 1;
      for (int i = 0; i < SNR_BINS; i++) ms = max(ms, s[i] = float(m.snrHist[i]));
      for (int i = 0; i < RSSI_BINS; i++) mr = max(mr, r[i] = float(m.rssiHist[i]));
      for (int i = 0; i < 8; i++) mh = max(mh, h[i] = float(m.hopsHist[i]));
      const int hw = (CW - 6) / 2;
      snrHistCard(8, y, hw, 92, s, ms);
      rssiHistCard(8 + hw + 6, y, hw, 92, r, mr);
      y += 98;
      chartCard(8, y, hw, BOTTOM - 5 - y, L("Saltos", "Hops"), "0 \xE2\x80\xA6 7", h, 8, mh, C_GOLD);
      const int kx = 8 + hw + 6;
      cv.fillRoundRect(kx, y, hw, BOTTOM - 5 - y, 7, C_PANEL);
      // quatro linhas de 15 px: números grandes cabem inteiros
      snprintf(v, sizeof(v), "%u", unsigned(m.hopExhausted));
      kvRow(kx, y, hw, L("hop limit esgotado", "hop limit hit"), v,
            m.rxTotal ? badPctColor(m.hopExhausted * 100.0f / m.rxTotal, 20, 40) : C_TEXT, false);
      snprintf(v, sizeof(v), "%u", unsigned(m.rxDirect));
      kvRow(kx, y + 15, hw, L("diretos", "direct"), v, C_TEXT, false);
      snprintf(v, sizeof(v), "%u", unsigned(m.rxRelayed));
      kvRow(kx, y + 30, hw, L("retransmitidos", "relayed"), v, C_TEXT, false);
      if (m.snrN)
        txt(kx + 8, y + 48, m.avgSnr() < snrFairDb() ? L("sinal fraco: antena?", "weak: check antenna") : L("sinal razo\xC3\xA1vel", "signal fine"),
            m.avgSnr() < snrFairDb() ? C_ORANGE : C_ACCENT, F_SMALL);
      break;
    }
    case 4: {
      const int ch = BOTTOM - 5 - y - 48;
      cv.fillRoundRect(8, y, CW, ch, 7, C_PANEL);
      float mx = 1;
      int n = 0;
      for (int i = 0; i < PORT_SLOTS; i++) mx = max(mx, float(m.portCount[i]));
      for (int i = 0; i < PORT_SLOTS && 6 + n * 15 < ch - 12; i++) {
        if (!m.portCount[i]) continue;
        const int ry = y + 6 + n * 15;
        txt(16, ry + 6, mesh::portName(m.portId[i]), C_TEXT, F_SMALL, textdatum_t::middle_left);
        int bw = max(3, int(150 * m.portCount[i] / mx));
        cv.fillRoundRect(110, ry + 1, bw, 10, 3, C_BLUE);
        snprintf(buf, sizeof(buf), "%u", unsigned(m.portCount[i]));
        txt(116 + bw, ry + 6, buf, C_DIM, F_SMALL, textdatum_t::middle_left);
        n++;
      }
      if (!n) txt(W / 2, y + ch / 2 - 6, L("ainda sem tr\xC3\xA1" "fego decifrado", "no decoded traffic yet"), C_FAINT, F_SMALL, textdatum_t::top_center);
      y += ch + 6;
      const int hw = (CW - 6) / 2;
      cv.fillRoundRect(8, y, hw, 42, 7, C_PANEL);
      cv.fillRoundRect(8 + hw + 6, y, hw, 42, 7, C_PANEL);
      snprintf(v, sizeof(v), "%u / %u", unsigned(m.rxTotal - m.rxMqtt), unsigned(m.rxMqtt));
      kvRow(8, y + 1, hw, "RF / MQTT", v);
      snprintf(v, sizeof(v), "%u", unsigned(m.rxUndecodable));
      kvRow(8, y + 21, hw, L("n\xC3\xA3o decifrados", "undecoded"), v, C_TEXT, false);
      snprintf(v, sizeof(v), "%u", unsigned(m.txRebroadcast));
      kvRow(8 + hw + 6, y + 1, hw, L("retransmitidos", "rebroadcast"), v);
      snprintf(v, sizeof(v), "%u", unsigned(m.rxDup));
      kvRow(8 + hw + 6, y + 21, hw, L("duplicados", "duplicates"), v, m.rxTotal ? badPctColor(m.rxDup * 100.0f / m.rxTotal, 80, 90) : C_TEXT,
            false);
      break;
    }
    case 5: {
      sectionLabel(10, y + 5, L("Entregas", "Delivery"));
      y += 12;
      cv.fillRoundRect(8, y, CW, 4 * 21 + 2, 7, C_PANEL);
      if (m.dmSent) snprintf(v, sizeof(v), "%u/%u (%u%%)", unsigned(m.dmAcked), unsigned(m.dmSent), unsigned(m.dmAcked * 100 / m.dmSent));
      else snprintf(v, sizeof(v), "-");
      kvRow(8, y + 1, CW, L("DMs com ACK", "DMs ACKed"), v, m.dmSent ? rateColor(m.dmAcked * 100.0f / m.dmSent) : C_TEXT);
      snprintf(v, sizeof(v), "%u", unsigned(m.dmFailed));
      kvRow(8, y + 22, CW, L("DMs falhadas", "DMs failed"), v, m.dmFailed ? C_RED : C_TEXT);
      if (m.chSent) snprintf(v, sizeof(v), "%u/%u", unsigned(m.chConfirmed), unsigned(m.chSent));
      else snprintf(v, sizeof(v), "-");
      kvRow(8, y + 43, CW, L("Canal confirmadas", "Channel confirmed"), v);
      snprintf(v, sizeof(v), "%u", unsigned(m.rxDup));
      kvRow(8, y + 64, CW, L("Duplicados ouvidos", "Duplicates heard"), v,
            m.rxTotal ? badPctColor(m.rxDup * 100.0f / m.rxTotal, 80, 90) : C_TEXT, false);
      y += 4 * 21 + 10;
      sectionLabel(10, y + 5, L("Lat\xC3\xAAncia envio \xE2\x86\x92 ACK", "Send \xE2\x86\x92 ACK latency"));
      y += 12;
      uint32_t avg, med, p90;
      const int gw = (CW - 12) / 3;
      if (m.latency(avg, med, p90)) {
        const char* ks[] = {L("m\xC3\xA9" "dia", "average"), L("mediana", "median"), "P90"};
        uint32_t vs[] = {avg, med, p90};
        for (int i = 0; i < 3; i++) {
          snprintf(v, sizeof(v), "%.1f s", vs[i] / 1000.0f);
          kpi(8 + i * (gw + 6), y, gw, BOTTOM - 5 - y, ks[i], v, "", C_CYAN);
        }
      } else {
        cv.fillRoundRect(8, y, CW, BOTTOM - 5 - y, 7, C_PANEL);
        txt(W / 2, y + 14, L("sem DMs com ACK ainda", "no ACKed DMs yet"), C_FAINT, F_SMALL, textdatum_t::top_center);
      }
      break;
    }
    case 6: {
      const int hw = (CW - 6) / 2, h = BOTTOM - 5 - y;
      // quem retransmite mais (byte relay_node → nó com esse último byte)
      cv.fillRoundRect(8, y, hw, h, 7, C_PANEL);
      txt(16, y + 5, L("Quem retransmite", "Top relayers"), C_DIM, F_SMALL);
      uint8_t top[6] = {0};
      uint32_t cnt[6] = {0};
      for (int b = 1; b < 256; b++) {
        uint32_t c = m.relayCount[b];
        for (int k = 0; k < 6; k++) {
          if (c > cnt[k]) {
            for (int j = 5; j > k; j--) { cnt[j] = cnt[j - 1]; top[j] = top[j - 1]; }
            cnt[k] = c;
            top[k] = uint8_t(b);
            break;
          }
        }
      }
      uint32_t cmax = cnt[0] ? cnt[0] : 1;
      for (int k = 0; k < 6 && cnt[k]; k++) {
        const int ry = y + 20 + k * 21;
        uint32_t who = 0;
        for (size_t i = 0; i < D.nodes->count(); i++)
          if ((D.nodes->at(i).num & 0xFF) == top[k] && D.nodes->at(i).num != D.mesh->localNum()) { who = D.nodes->at(i).num; break; }
        if (who) nodeBadge(14, ry, who, 40, 16);
        else { snprintf(buf, sizeof(buf), "%02x", top[k]); badge(14, ry, buf, C_LINE, 40, 16, C_TEXT); }
        int bw = max(3, int((hw - 96) * cnt[k] / cmax));
        cv.fillRoundRect(60, ry + 4, bw, 8, 3, C_ACCENT);
        snprintf(buf, sizeof(buf), "%u", unsigned(cnt[k]));
        txt(8 + hw - 8, ry + 8, buf, C_DIM, F_SMALL, textdatum_t::middle_right);
      }
      // alcance directo e ligações
      const int rx = 8 + hw + 6;
      cv.fillRoundRect(rx, y, hw, h, 7, C_PANEL);
      txt(rx + 8, y + 5, L("Alcance direto", "Direct range"), C_DIM, F_SMALL);
      const GpsState& g = gps::state();
      const Node* far = nullptr;
      double farKm = 0;
      if (g.fix)
        for (size_t i = 0; i < D.nodes->count(); i++) {
          const Node& n = D.nodes->at(i);
          if (n.hops != 0 || !n.hasPos || n.viaMqtt || n.num == D.mesh->localNum()) continue;
          double km = haversineKm(g.lat, g.lon, n.lat(), n.lon());
          if (km > farKm) { farKm = km; far = &n; }
        }
      int yr = y + 19;
      if (far) {
        fmtDist(farKm, v, sizeof(v));
        txt(rx + 8, yr, v, C_TEXT, F_TITLE);
        int bx = rx + 8 + txtW(v, F_TITLE) + 6;
        nodeBadge(bx, yr + 1, far->num, 0, 16);
      } else {
        txt(rx + 8, yr + 2, L("precisa de GPS", "needs GPS"), C_FAINT, F_SMALL);
      }
      yr += 26;
      txt(rx + 8, yr, L("Liga\xC3\xA7\xC3\xB5" "es NeighborInfo", "NeighborInfo links"), C_DIM, F_SMALL);
      yr += 15;
      for (uint8_t i = 0; i < m.linkCount && yr < y + h - 16; i++, yr += 19) {
        int bx = rx + 8;
        bx += nodeBadge(bx, yr, m.links[i].a, 0, 15) + 3;
        txt(bx, yr + 8, "\xE2\x86\x94", C_FAINT, F_SMALL, textdatum_t::middle_left);
        bx += txtW("\xE2\x86\x94", F_SMALL) + 3;
        bx += nodeBadge(bx, yr, m.links[i].b, 0, 15) + 4;
        snprintf(buf, sizeof(buf), "%.1f", m.links[i].snr);
        txt(rx + hw - 8, yr + 8, buf, snrColor(m.links[i].snr), F_SMALL, textdatum_t::middle_right);
      }
      if (!m.linkCount) txt(rx + 8, yr, L("nenhuma ouvida", "none heard"), C_FAINT, F_SMALL);
      break;
    }
    case 7: {
      int rows = 0;
      cv.fillRoundRect(8, y, CW, BOTTOM - 5 - y, 7, C_PANEL);
      y += 5;
      for (size_t i = 0; i < D.nodes->count() && y < BOTTOM - 24; i++) {
        const Node& n = D.nodes->at(i);
        if (!n.hasMetrics || n.num == D.mesh->localNum()) continue;
        nodeBadge(14, y, n.num, 40, 15);
        cv.fillRoundRect(62, y + 3, 90, 9, 4, C_LINE);
        if (n.metrics.hasBattery) {
          float pct = n.metrics.batteryLevel > 100 ? 100 : float(n.metrics.batteryLevel);
          uint16_t c = battColor(int(n.metrics.batteryLevel));
          cv.fillRoundRect(62, y + 3, max(4, int(90 * pct / 100)), 9, 4, c);
        }
        batteryText(n, buf, sizeof(buf));
        if (n.metrics.hasVoltage) snprintf(buf + strlen(buf), sizeof(buf) - strlen(buf), " \xC2\xB7 %.2f V", n.metrics.voltage);
        txt(160, y + 8, buf, C_TEXT, F_SMALL, textdatum_t::middle_left);
        snprintf(buf, sizeof(buf), "up %uh", unsigned(n.metrics.uptimeSeconds / 3600));
        txt(W - 16, y + 8, buf, C_FAINT, F_SMALL, textdatum_t::middle_right);
        y += 19;
        rows++;
      }
      if (!rows) txt(W / 2, y + 20, L("nenhum n\xC3\xB3 enviou telemetria ainda", "no node sent telemetry yet"), C_FAINT, F_SMALL, textdatum_t::top_center);
      break;
    }
  }
  drawHint(L("\xE2\x86\x91\xE2\x86\x93|p\xC3\xA1gina;\xE2\x86\x90\xE2\x86\x92|separador", "\xE2\x86\x91\xE2\x86\x93|page;\xE2\x86\x90\xE2\x86\x92|tab"));
}

static void handleMetrics(const InputEvent& ev) {
  if (ev.kind == IN_UP) metricsPage = (metricsPage + METRICS_PAGES - 1) % METRICS_PAGES;
  else if (ev.kind == IN_DOWN || ev.kind == IN_CLICK) metricsPage = (metricsPage + 1) % METRICS_PAGES;
}

// ── campos editáveis (Automações e Configuração) ────────────────────────────
// ── Automações ──────────────────────────────────────────────────────────────
// Linhas: título, ligado, DMs, canais 0–7, intervalo, por minuto, MQTT,
// título, comandos, título, personalizados, título, registo.
static constexpr int B_ENABLED = 1, B_DM = 2, B_CH = 3;
static constexpr int B_COOLDOWN = B_CH + MAX_CHANNELS, B_PERMIN = B_COOLDOWN + 1, B_MQTT = B_PERMIN + 1;
static constexpr int B_H_CMD = B_MQTT + 1, B_CMD = B_H_CMD + 1, B_CMD_LAST = B_CMD + AUTO_BUILTINS - 1;
static constexpr int B_H_CUSTOM = B_CMD_LAST + 1, B_CUSTOM = B_H_CUSTOM + 1, B_CUSTOM_LAST = B_CUSTOM + AUTO_CUSTOM - 1;
static constexpr int B_H_LOG = B_CUSTOM_LAST + 1, BOT_FIXED = B_H_LOG + 1;
static bool isCmdRow(int i) { return i >= B_CMD && i <= B_CMD_LAST; }
static bool isCustomRow(int i) { return i >= B_CUSTOM && i <= B_CUSTOM_LAST; }

static void botGet(int i, FieldView& fv) {
  AutomationsCfg& a = config::get().automations;
  fv.value[0] = 0;
  fv.type = FT_BOOL;
  auto yes = [&](bool b) { snprintf(fv.value, sizeof(fv.value), "%s", b ? L("sim", "on") : L("n\xC3\xA3o", "off")); };
  if (i == 0) { fv.type = FT_HEADER; snprintf(fv.label, sizeof(fv.label), "%s", L("Bot", "Bot")); }
  else if (i == B_ENABLED) { snprintf(fv.label, sizeof(fv.label), "%s", L("Automa\xC3\xA7\xC3\xB5" "es ligadas", "Automations on")); yes(a.enabled); }
  else if (i == B_DM) { snprintf(fv.label, sizeof(fv.label), "%s", L("Responder a DMs", "Answer DMs")); yes(a.dm); }
  else if (i < B_COOLDOWN) {
    int ch = i - B_CH;
    if (config::get().channel[ch].enabled)
      snprintf(fv.label, sizeof(fv.label), "%s %d (%s)", L("Canal", "Channel"), ch, D.mesh->channelName(ch));
    else
      snprintf(fv.label, sizeof(fv.label), "%s %d (%s)", L("Canal", "Channel"), ch, L("desligado", "disabled"));
    yes(a.channelMask & (1 << ch));
  } else if (i == B_COOLDOWN) {
    fv.type = FT_NUM;
    snprintf(fv.label, sizeof(fv.label), "%s", L("Intervalo por n\xC3\xB3 (s)", "Per-node cooldown (s)"));
    snprintf(fv.value, sizeof(fv.value), "%u", a.cooldownS);
  } else if (i == B_PERMIN) {
    fv.type = FT_NUM;
    snprintf(fv.label, sizeof(fv.label), "%s", L("Respostas por minuto", "Replies per minute"));
    snprintf(fv.value, sizeof(fv.value), "%u", a.maxPerMin);
  } else if (i == B_MQTT) { snprintf(fv.label, sizeof(fv.label), "%s", L("Ignorar MQTT", "Ignore MQTT")); yes(a.ignoreMqtt); }
  else if (i == B_H_CMD) { fv.type = FT_HEADER; snprintf(fv.label, sizeof(fv.label), "%s", L("Comandos (w = quem, Enter = modelo)", "Commands (w = who, Enter = template)")); }
  else if (isCmdRow(i)) {
    int k = i - B_CMD;
    fv.type = FT_TEXT;
    fv.on = a.cmd[k].enabled;
    fv.fav = a.cmd[k].who == WHO_FAVORITES;
    snprintf(fv.label, sizeof(fv.label), "%s", autom::builtinLabel(k, config::get().lang));
    snprintf(fv.value, sizeof(fv.value), "%s", a.cmd[k].tpl[0] ? a.cmd[k].tpl : autom::defaultTemplate(k, config::get().lang));
  } else if (i == B_H_CUSTOM) { fv.type = FT_HEADER; snprintf(fv.label, sizeof(fv.label), "%s", L("Personalizados: palavra: resposta", "Custom: word: reply")); }
  else if (isCustomRow(i)) {
    int k = i - B_CUSTOM;
    fv.type = FT_TEXT;
    fv.on = a.custom[k].enabled;
    fv.fav = a.custom[k].who == WHO_FAVORITES;
    snprintf(fv.label, sizeof(fv.label), "%s %d", L("Resposta", "Reply"), k + 1);
    if (a.custom[k].word[0]) snprintf(fv.value, sizeof(fv.value), "%s: %s", a.custom[k].word, a.custom[k].reply);
  } else if (i == B_H_LOG) { fv.type = FT_HEADER; snprintf(fv.label, sizeof(fv.label), "%s", L("Registo", "Log")); }
  else {
    const autom::LogEntry& e = D.bot->log(size_t(i - BOT_FIXED));
    fv.type = FT_ACTION;
    char clock[16];
    fmtClock(e.epoch, clock, sizeof(clock));
    snprintf(fv.label, sizeof(fv.label), "%s %s %s", clock, nodeLabel(e.from), e.command);
    snprintf(fv.value, sizeof(fv.value), "%s %s", autom::outcomeLabel(e.outcome, config::get().lang), e.reply);
  }
}

static int botCount() { return BOT_FIXED + int(D.bot->logCount()); }

static void drawBot() {
  const bool custom = isCustomRow(botSel);
  const int previewH = isCmdRow(botSel) || custom ? 44 : 0;
  drawFieldList(botCount(), botSel, botTop, botGet, BOTTOM - previewH);
  if (previewH) {
    // pré-visualização com dados reais, como no MeshDeckWeb
    AutomationsCfg& a = config::get().automations;
    int k = botSel - B_CMD;
    const char* tpl;
    char cw[sizeof(AutoCustomCfg::word) + 4], cr[AUTO_TPL_LEN + 4];
    if (custom) {
      k = -1;  // resposta personalizada
      const AutoCustomCfg& c = a.custom[botSel - B_CUSTOM];
      if (editing) autom::splitCustomRule(editBuf, cw, sizeof(cw), cr, sizeof(cr));
      else snprintf(cr, sizeof(cr), "%s", c.reply);
      tpl = cr;
    } else {
      tpl = editing ? editBuf : (a.cmd[k].tpl[0] ? a.cmd[k].tpl : autom::defaultTemplate(k, config::get().lang));
    }
    autom::View v;
    v.nodes = D.nodes;
    v.cfg = &config::get();
    v.nowMs = millis();
    v.localEpoch = localEpoch();
    const GpsState& g = gps::state();
    v.hasMyPos = g.fix;
    v.lat = g.lat;
    v.lon = g.lon;
    v.hasAlt = g.hasAlt;
    v.alt = int32_t(g.altM);
    v.batteryPct = power::percent();
    v.voltage = power::voltage();
    v.uptimeS = D.mesh->uptimeS();
    v.chUtil = D.metrics->channelUtilization(v.nowMs);
    v.airTx = D.metrics->airUtilTx(v.nowMs);
    char out[220], f[220];
    D.bot->preview(k, tpl, v, out, sizeof(out));
    char buf[240];
    // Sem resposta escrita: a lista das variáveis ($ é uma tecla do T-Deck).
    if (!tpl[0])
      snprintf(buf, sizeof(buf), "%s",
               L("Vari\xC3\xA1veis: $short $name $hops $signal $snr $rssi $via $dist $bearing $pos $alt $date $time $battery",
                 "Variables: $short $name $hops $signal $snr $rssi $via $dist $bearing $pos $alt $date $time $battery"));
    else snprintf(buf, sizeof(buf), "%s", out);
    const int py = BOTTOM - previewH;
    cv.fillRoundRect(6, py + 1, W - 12, previewH - 4, 7, C_PANEL);
    cv.fillRoundRect(6, py + 6, 3, previewH - 14, 1, C_CYAN);
    char head[32];
    if (!tpl[0]) snprintf(head, sizeof(head), "%s", L("Sem resposta ainda", "No reply yet"));
    else snprintf(head, sizeof(head), "%s \xC2\xB7 %u bytes", L("Pr\xC3\xA9via", "Preview"), unsigned(strlen(out)));
    txt(14, py + 4, head, C_DIM, F_SMALL);
    char lines[2][120];
    int nl = wrap(buf, W - 30, lines, 2, F_SMALL);
    for (int i = 0; i < nl; i++) txt(14, py + 17 + i * 12, lines[i], C_CYAN, F_SMALL);
    (void)f;
  }
  drawHint(editing ? L("Enter|guardar;Del|apagar;OK|acento;vazio = modelo", "Enter|save;Del|delete;OK|accent;empty = default")
                   : L("OK|alterar;Espa\xC3\xA7o|liga/desliga;W|quem;OK \xE2\x86\x90\xE2\x86\x92|n\xC3\xBAmeros",
                       "OK|change;Space|on/off;W|who;OK \xE2\x86\x90\xE2\x86\x92|numbers"));
}

static void botCommitEdit() {
  AutomationsCfg& a = config::get().automations;
  if (isCmdRow(botSel)) {
    snprintf(a.cmd[botSel - B_CMD].tpl, AUTO_TPL_LEN, "%s", editBuf);
  } else if (isCustomRow(botSel)) {
    AutoCustomCfg& c = a.custom[botSel - B_CUSTOM];
    // "palavra=resposta" ou "palavra: resposta": o teclado do T-Deck não tem "=".
    c.enabled = autom::splitCustomRule(editBuf, c.word, sizeof(c.word), c.reply, sizeof(c.reply));
  }
  config::save();
}

static void handleBot(const InputEvent& ev) {
  AutomationsCfg& a = config::get().automations;
  const int count = botCount();
  if (editing) {
    if (ev.kind == IN_KEY && ev.key == '\r') { botCommitEdit(); editing = false; }
    else if (ev.kind == IN_KEY && ev.key == 0x08) backspaceUtf8(editBuf);
    else if (ev.kind == IN_KEY) appendKey(editBuf, sizeof(editBuf), ev.key, AUTO_TPL_LEN - 1 + 26);
    else if (ev.kind == IN_CLICK) cycleAccent(editBuf, sizeof(editBuf));
    return;
  }
  { FieldView af; botGet(botSel, af); if (adjustFilter(ev, af.type)) return; }
  FieldView fv;
  auto step = [&](int dir) {
    int s = botSel;
    do { s += dir; } while (s > 0 && s < count && (botGet(s, fv), fv.type == FT_HEADER));
    if (s >= 1 && s < count) botSel = s;
  };
  if (ev.kind == IN_UP) { step(-1); return; }
  if (ev.kind == IN_DOWN) { step(1); return; }
  const bool click = ev.kind == IN_CLICK || (ev.kind == IN_KEY && (ev.key == '\r' || ev.key == ' '));
  const int delta = ev.kind == IN_RIGHT ? 1 : ev.kind == IN_LEFT ? -1 : 0;
  bool changed = false;
  if (botSel == B_ENABLED && click) { a.enabled = !a.enabled; changed = true; }
  else if (botSel == B_DM && click) { a.dm = !a.dm; changed = true; }
  else if (botSel >= B_CH && botSel < B_COOLDOWN && click) { a.channelMask ^= uint8_t(1 << (botSel - B_CH)); changed = true; }
  else if (botSel == B_COOLDOWN && (delta || click)) {
    int v = a.cooldownS + (delta ? delta : 1) * 5;
    a.cooldownS = uint16_t(v < 5 ? 5 : v > 3600 ? 3600 : v);
    changed = true;
  } else if (botSel == B_PERMIN && (delta || click)) {
    int v = a.maxPerMin + (delta ? delta : 1);
    a.maxPerMin = uint8_t(v < 1 ? 1 : v > 30 ? 30 : v);
    changed = true;
  } else if (botSel == B_MQTT && click) { a.ignoreMqtt = !a.ignoreMqtt; changed = true; }
  else if (isCmdRow(botSel)) {
    AutoCmdCfg& c = a.cmd[botSel - B_CMD];
    if (ev.kind == IN_KEY && ev.key == ' ') { c.enabled = !c.enabled; changed = true; }
    else if (ev.kind == IN_KEY && ev.key == 'w') { c.who = c.who == WHO_ALL ? WHO_FAVORITES : WHO_ALL; changed = true; }
    else if (click) {
      editing = true;
      snprintf(editBuf, sizeof(editBuf), "%s", c.tpl[0] ? c.tpl : autom::defaultTemplate(botSel - B_CMD, config::get().lang));
    }
  } else if (isCustomRow(botSel)) {
    AutoCustomCfg& c = a.custom[botSel - B_CUSTOM];
    if (ev.kind == IN_KEY && ev.key == ' ') { c.enabled = !c.enabled && c.word[0]; changed = true; }
    else if (ev.kind == IN_KEY && ev.key == 'w') { c.who = c.who == WHO_ALL ? WHO_FAVORITES : WHO_ALL; changed = true; }
    else if (click) {
      editing = true;
      // com ":" (que há no teclado); "=" só se a palavra já tiver ":"
      if (c.word[0]) snprintf(editBuf, sizeof(editBuf), strchr(c.word, ':') ? "%s=%s" : "%s: %s", c.word, c.reply);
      else editBuf[0] = 0;
    }
  }
  if (changed) config::save();
}

// ── Configuração ────────────────────────────────────────────────────────────
enum CfgField {
  CF_H_USER, CF_LONG, CF_SHORT, CF_LICENSED,
  CF_H_LORA, CF_REGION, CF_PRESET, CF_SLOT, CF_POWER, CF_HOPS, CF_ROLE, CF_BOOST, CF_IGN_MQTT, CF_OK_MQTT,
  CF_H_CH, CF_IMPORT, CF_CH_FIRST, CF_CH_LAST = CF_CH_FIRST + MAX_CHANNELS * 4 - 1,
  CF_H_POS, CF_GPS, CF_PREC, CF_NI_MIN, CF_POS_MIN, CF_TEL_MIN,
  CF_H_NB, CF_NB_ON, CF_NB_H, CF_NB_LORA,
  CF_H_MQ, CF_MQ_ON, CF_MQ_NOTE, CF_MQ_ADDR, CF_MQ_USER, CF_MQ_PASS, CF_MQ_ROOT, CF_MQ_CRYPT, CF_MQ_JSON, CF_MQ_TLS,
  CF_MQ_PROXY, CF_MQ_MAP,
  CF_H_SND, CF_SND_ON, CF_SND_VOL, CF_SND_DM, CF_SND_CH_FIRST, CF_SND_CH_LAST = CF_SND_CH_FIRST + MAX_CHANNELS - 1,
  CF_H_APP, CF_BLE, CF_BLE_STATE, CF_BLE_PIN, CF_BLE_RESET,
  CF_H_SEC, CF_SEC_STATE, CF_SEC_PUB, CF_SEC_EXPORT, CF_SEC_IMPORT, CF_SEC_NEW,
  CF_MAP, CF_MAP_LAST = CF_MAP + MAPCF_ROWS - 1,
  CF_H_SYS, CF_LANG, CF_THEME, CF_COMPASS, CF_TZ, CF_DST, CF_BRIGHT, CF_SCREEN, CF_TOUCH, CF_SDLOG, CF_NVS, CF_NVS_OLD,
  CF_H_ACT, CF_SAVE, CF_NODEINFO, CF_DEL_DMS, CF_CLEAR, CF_RESET, CF_REBOOT, CF_LAUNCHER,
  CF_H_ABOUT, CF_NOTE_FIRST, CF_NOTE_LAST = CF_NOTE_FIRST + NOTE_LINES - 1,
  CF_COUNT
};
static bool cfgDirty = false;

// Quatro linhas por canal: activo, nome, PSK, MQTT.
static bool isChField(int f) { return f >= CF_CH_FIRST && f <= CF_CH_LAST; }
static int chOf(int f) { return (f - CF_CH_FIRST) / 4; }
enum ChRow { CH_ENABLED, CH_NAME, CH_PSK, CH_MQTT };
static ChRow chRow(int f) { return ChRow((f - CF_CH_FIRST) % 4); }
// MQTT de um canal: 0 nenhum, 1 enviar, 2 receber, 3 enviar e receber
static int mqttMode(const Config& c, int ch) { return (c.uplink(ch) ? 1 : 0) | (c.downlink(ch) ? 2 : 0); }
static const char* mqttName(int m) {
  switch (m) {
    case 1: return L("s\xC3\xB3 enviar", "uplink");
    case 2: return L("s\xC3\xB3 receber", "downlink");
    case 3: return L("enviar e receber", "up + down");
    default: return L("n\xC3\xA3o (s\xC3\xB3 RF)", "off (RF only)");
  }
}

static void pskText(const ChannelCfg& ch, char* out, size_t cap) {
  if (ch.pskLen == 0) { snprintf(out, cap, "%s", L("(sem cifra)", "(none)")); return; }
  mesh::base64Encode(ch.psk, ch.pskLen, out, cap);
}

static void cfgGet(int i, FieldView& fv) {
  Config& c = config::get();
  fv.value[0] = 0;
  fv.type = FT_ENUM;
  auto yes = [&](bool b) { fv.type = FT_BOOL; snprintf(fv.value, sizeof(fv.value), "%s", b ? L("sim", "on") : L("n\xC3\xA3o", "off")); };
  auto lab = [&](const char* pt, const char* en) { snprintf(fv.label, sizeof(fv.label), "%s", L(pt, en)); };
  auto num = [&](long v, const char* suffix = "") { fv.type = FT_NUM; snprintf(fv.value, sizeof(fv.value), "%ld%s", v, suffix); };
  if (i == CF_H_ABOUT) { fv.type = FT_HEADER; lab("Aviso", "Notice"); return; }
  if (i >= CF_NOTE_FIRST && i <= CF_NOTE_LAST) { noteGet(i - CF_NOTE_FIRST, fv); return; }
  if (i >= CF_MAP && i <= CF_MAP_LAST) { mapCfgGet(i - CF_MAP, fv); return; }
  switch (i) {
    case CF_H_USER: fv.type = FT_HEADER; lab("Utilizador", "User"); break;
    case CF_LONG: fv.type = FT_TEXT; lab("Nome longo", "Long name");
      snprintf(fv.value, sizeof(fv.value), "%s", c.longName[0] ? c.longName : nodeLong(D.mesh->localNum())); break;
    case CF_SHORT: fv.type = FT_TEXT; lab("Nome curto (4)", "Short name (4)");
      snprintf(fv.value, sizeof(fv.value), "%s", c.shortName[0] ? c.shortName : nodeLabel(D.mesh->localNum())); break;
    case CF_LICENSED: lab("Radioamador (DMs sem cifra)", "Licensed ham (no DM crypto)"); yes(c.isLicensed); break;
    case CF_H_LORA: fv.type = FT_HEADER; lab("LoRa", "LoRa"); break;
    case CF_REGION: lab("Regi\xC3\xA3o", "Region"); snprintf(fv.value, sizeof(fv.value), "%s", D.mesh->region().name); break;
    case CF_PRESET: lab("Preset", "Preset"); snprintf(fv.value, sizeof(fv.value), "%s", D.mesh->preset().name); break;
    case CF_SLOT: lab("Slot (0 = autom\xC3\xA1tico)", "Slot (0 = auto)"); num(c.slot);
      snprintf(fv.value + strlen(fv.value), sizeof(fv.value) - strlen(fv.value), " \xC2\xB7 %.3f MHz", D.mesh->frequency()); break;
    case CF_POWER: lab("Pot\xC3\xAAncia TX", "TX power"); num(c.txPower, " dBm"); break;
    case CF_HOPS: lab("Hop limit", "Hop limit"); num(c.hopLimit); break;
    case CF_ROLE: lab("Papel", "Role"); snprintf(fv.value, sizeof(fv.value), "%s", c.role == 0 ? "CLIENT" : "CLIENT_MUTE"); break;
    case CF_BOOST: lab("RX boosted gain", "RX boosted gain"); yes(c.rxBoostedGain); break;
    case CF_IGN_MQTT: lab("Ignorar o que vem do MQTT", "Ignore MQTT traffic"); yes(c.ignoreMqtt); break;
    case CF_OK_MQTT: lab("Permitir as minhas no MQTT", "OK to MQTT"); yes(c.okToMqtt); break;
    case CF_H_CH: fv.type = FT_HEADER; lab("Canais (PSK em Base64)", "Channels (PSK in Base64)"); break;
    case CF_IMPORT: fv.type = FT_ACTION; lab("Importar canais do SD", "Import channels from SD");
      snprintf(fv.value, sizeof(fv.value), "%s", "channels.txt"); break;
    case CF_H_POS: fv.type = FT_HEADER; lab("Posi\xC3\xA7\xC3\xA3o e difus\xC3\xB5" "es", "Position & broadcasts"); break;
    case CF_GPS: lab("GPS", "GPS"); yes(c.gpsEnabled); break;
    case CF_PREC: lab("Precis\xC3\xA3o (bits, 0 = n\xC3\xA3o partilhar)", "Precision (bits, 0 = off)"); num(c.channel[0].positionPrecision); break;
    case CF_NI_MIN: lab("NodeInfo a cada (min)", "NodeInfo every (min)"); num(c.nodeInfoMin); break;
    case CF_POS_MIN: lab("Posi\xC3\xA7\xC3\xA3o a cada (min)", "Position every (min)"); num(c.positionMin); break;
    case CF_TEL_MIN: lab("Telemetria a cada (min)", "Telemetry every (min)"); num(c.telemetryMin); break;
    case CF_H_NB: fv.type = FT_HEADER; lab("Informa\xC3\xA7\xC3\xA3o de vizinhos", "Neighbour info"); break;
    case CF_NB_ON: lab("Enviar os meus vizinhos", "Send my neighbours"); yes(c.neighbor.enabled); break;
    case CF_NB_H: lab("  a cada (h)", "  every (h)"); num(long(c.neighbor.secs / 3600)); break;
    case CF_NB_LORA: lab("  tamb\xC3\xA9m pelo r\xC3\xA1" "dio", "  over LoRa too"); yes(c.neighbor.overLora);
      if (c.neighbor.overLora && !D.mesh->neighborLoraOk())
        snprintf(fv.value, sizeof(fv.value), "%s", L("sim (n\xC3\xA3o no p\xC3\xBA" "blico)", "on (not on public)"));
      break;
    case CF_H_MQ: fv.type = FT_HEADER; lab("MQTT (da app Meshtastic)", "MQTT (from the Meshtastic app)"); break;
    case CF_MQ_ON: lab("MQTT ativo", "MQTT enabled"); yes(c.mqtt.enabled); break;
    case CF_MQ_NOTE: fv.type = FT_INFO; lab("Liga\xC3\xA7\xC3\xA3o ao servidor", "Server connection");
      snprintf(fv.value, sizeof(fv.value), "%s", L("o T-Deck n\xC3\xA3o liga", "not made by the T-Deck")); break;
    case CF_MQ_ADDR: fv.type = FT_TEXT; lab("  servidor", "  server"); snprintf(fv.value, sizeof(fv.value), "%s", c.mqtt.address); break;
    case CF_MQ_USER: fv.type = FT_TEXT; lab("  utilizador", "  username"); snprintf(fv.value, sizeof(fv.value), "%s", c.mqtt.username); break;
    case CF_MQ_PASS: fv.type = FT_TEXT; lab("  palavra-passe", "  password");
      snprintf(fv.value, sizeof(fv.value), "%s", c.mqtt.password[0] ? "********" : ""); break;
    case CF_MQ_ROOT: fv.type = FT_TEXT; lab("  t\xC3\xB3pico raiz", "  root topic"); snprintf(fv.value, sizeof(fv.value), "%s", c.mqtt.root); break;
    case CF_MQ_CRYPT: lab("  cifrar", "  encryption"); yes(c.mqtt.encryption); break;
    case CF_MQ_JSON: lab("  JSON", "  JSON"); yes(c.mqtt.json); break;
    case CF_MQ_TLS: lab("  TLS", "  TLS"); yes(c.mqtt.tls); break;
    case CF_MQ_PROXY: lab("  pelo telem\xC3\xB3vel (proxy)", "  through the phone (proxy)"); yes(c.mqtt.proxy); break;
    case CF_MQ_MAP: lab("  aparecer no mapa p\xC3\xBA" "blico", "  public map reporting"); yes(c.mqtt.mapReport); break;
    case CF_H_SND: fv.type = FT_HEADER; lab("Som", "Sound"); break;
    case CF_SND_ON: lab("Avisos sonoros", "Sound alerts"); yes(sound::settings().on); break;
    case CF_SND_VOL: lab("Volume", "Volume"); num(sound::settings().volume, " / 10"); break;
    case CF_SND_DM: lab("  Mensagens diretas", "  Direct messages"); yes(sound::settings().dm); break;
    case CF_TOUCH: lab("Ecr\xC3\xA3 t\xC3\xA1til", "Touchscreen"); yes(D.touchEnabled && D.touchEnabled()); break;
    case CF_H_APP: fv.type = FT_HEADER; lab("App no telem\xC3\xB3vel (Bluetooth)", "Phone app (Bluetooth)"); break;
    case CF_BLE: lab("Bluetooth", "Bluetooth"); yes(D.bleState && D.bleState()); break;
    case CF_BLE_STATE: {
      fv.type = FT_INFO;
      lab("Estado", "Status");
      const uint8_t st = D.bleState ? D.bleState() : 0;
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
    case CF_H_SEC: fv.type = FT_HEADER; lab("Seguran\xC3\xA7" "a: DMs cifradas (PKI)", "Security: encrypted DMs (PKI)"); break;
    case CF_SEC_STATE: fv.type = FT_INFO; lab("Estado", "Status");
      snprintf(fv.value, sizeof(fv.value), "%s", !D.mesh->hasKey() ? L("sem chave!", "no key!")
                                                 : c.isLicensed ? L("desligada (radioamador)", "off (licensed)")
                                                                : L("ligada \xC2\xB7 Curve25519", "on \xC2\xB7 Curve25519"));
      break;
    case CF_SEC_PUB: fv.type = FT_INFO; lab("Chave p\xC3\xBA" "blica", "Public key");
      if (D.mesh->hasKey()) mesh::base64Encode(D.mesh->publicKey(), 32, fv.value, sizeof(fv.value));
      else snprintf(fv.value, sizeof(fv.value), "-");
      break;
    case CF_SEC_EXPORT: fv.type = FT_ACTION; lab("Exportar chaves para o SD", "Export keys to SD");
      snprintf(fv.value, sizeof(fv.value), "keys.txt"); break;
    case CF_SEC_IMPORT: fv.type = FT_ACTION; lab("Importar chave privada do SD", "Import private key from SD");
      snprintf(fv.value, sizeof(fv.value), "keys.txt"); break;
    case CF_SEC_NEW: fv.type = FT_ACTION; lab("Gerar chaves novas", "Generate new keys");
      snprintf(fv.value, sizeof(fv.value), "%s", L("muda a identidade", "new identity")); break;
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
    case CF_NODEINFO: fv.type = FT_ACTION; lab("Enviar NodeInfo agora", "Send NodeInfo now"); break;
    case CF_DEL_DMS: fv.type = FT_ACTION; lab("Apagar todas as diretas", "Delete all DMs"); break;
    case CF_CLEAR: fv.type = FT_ACTION; lab("Esquecer todos os n\xC3\xB3s", "Forget all nodes"); break;
    case CF_RESET: fv.type = FT_ACTION; lab("Repor valores por defeito", "Factory defaults"); break;
    case CF_REBOOT: fv.type = FT_ACTION; lab("Reiniciar", "Reboot"); break;
    default:
      if (i >= CF_SND_CH_FIRST && i <= CF_SND_CH_LAST) {
        const int ch = i - CF_SND_CH_FIRST;
        const ChannelCfg& cc = c.channel[ch];
        if (ch != 0 && !cc.enabled) {
          fv.type = FT_INFO;
          snprintf(fv.label, sizeof(fv.label), "  %s %d", L("Canal", "Channel"), ch);
          snprintf(fv.value, sizeof(fv.value), "%s", L("desligado", "disabled"));
        } else {
          snprintf(fv.label, sizeof(fv.label), "  # %s", D.mesh->channelName(ch));
          yes(sound::settings().channelOn(ch));
        }
        break;
      }
      if (!isChField(i)) break;
      {
        const int ch = chOf(i);
        const ChannelCfg& cc = c.channel[ch];
        switch (chRow(i)) {
          case CH_ENABLED:
            snprintf(fv.label, sizeof(fv.label), "%s %d%s", L("Canal", "Channel"), ch, ch == 0 ? L(" (prim\xC3\xA1rio)", " (primary)") : "");
            yes(ch == 0 || cc.enabled);
            break;
          case CH_NAME:
            fv.type = FT_TEXT;
            snprintf(fv.label, sizeof(fv.label), "  %s", L("nome", "name"));
            snprintf(fv.value, sizeof(fv.value), "%s", cc.name[0] ? cc.name : L("(do preset)", "(preset)"));
            break;
          case CH_PSK:
            fv.type = FT_TEXT;
            snprintf(fv.label, sizeof(fv.label), "  PSK");
            pskText(cc, fv.value, sizeof(fv.value));
            break;
          case CH_MQTT:
            snprintf(fv.label, sizeof(fv.label), "  MQTT");
            snprintf(fv.value, sizeof(fv.value), "%s", mqttName(mqttMode(c, ch)));
            break;
        }
      }
      break;
    case CF_LAUNCHER: fv.type = FT_ACTION; lab("Voltar ao Launcher", "Back to Launcher"); break;
  }
}

static int regionIndex(uint8_t code) {
  for (int i = 0; mesh::regionAt(i); i++)
    if (mesh::regionAt(i)->code == code) return i;
  return 0;
}
static int presetIndex(uint8_t code) {
  for (int i = 0; mesh::presetAt(i); i++)
    if (mesh::presetAt(i)->code == code) return i;
  return 0;
}
static int countRegions() { int n = 0; while (mesh::regionAt(n)) n++; return n; }
static int countPresets() { int n = 0; while (mesh::presetAt(n)) n++; return n; }

template <typename T>
static void clampAdd(T& v, int delta, int lo, int hi) {
  int x = int(v) + delta;
  v = T(x < lo ? lo : x > hi ? hi : x);
}

static void cfgCommitEdit() {
  Config& c = config::get();
  switch (cfgSel) {
    case CF_LONG: snprintf(c.longName, sizeof(c.longName), "%s", editBuf); break;
    case CF_SHORT: snprintf(c.shortName, sizeof(c.shortName), "%.4s", editBuf); break;
    case CF_MQ_ADDR: snprintf(c.mqtt.address, sizeof(c.mqtt.address), "%s", editBuf); break;
    case CF_MQ_USER: snprintf(c.mqtt.username, sizeof(c.mqtt.username), "%s", editBuf); break;
    case CF_MQ_PASS: snprintf(c.mqtt.password, sizeof(c.mqtt.password), "%s", editBuf); break;
    case CF_MQ_ROOT: snprintf(c.mqtt.root, sizeof(c.mqtt.root), "%s", editBuf); break;
    default:
      if (!isChField(cfgSel)) break;
      if (chRow(cfgSel) == CH_NAME) {
        snprintf(c.channel[chOf(cfgSel)].name, sizeof(c.channel[0].name), "%.11s", editBuf);
        break;
      }
      if (chRow(cfgSel) == CH_PSK) {
      ChannelCfg& ch = c.channel[chOf(cfgSel)];
      uint8_t key[32];
      int n = editBuf[0] ? mesh::base64Decode(editBuf, key, sizeof(key)) : 0;
      if (n < 0 || (n > 1 && n != 16 && n != 32)) { toast(L("PSK inv\xC3\xA1lida: 1, 16 ou 32 bytes", "Invalid PSK: 1, 16 or 32 bytes")); return; }
      memcpy(ch.psk, key, n);
      ch.pskLen = uint8_t(n);
      }
      break;
  }
  cfgDirty = true;
}

static void handleConfig(const InputEvent& ev) {
  Config& c = config::get();
  const bool mapRow = cfgSel >= CF_MAP && cfgSel <= CF_MAP_LAST;  // o bloco do mapa (kit)
  if (editing && mapRow) { mapCfgHandle(cfgSel - CF_MAP, ev); return; }
  if (editing) {
    if (ev.kind == IN_KEY && ev.key == '\r') { cfgCommitEdit(); editing = false; }
    else if (ev.kind == IN_KEY && ev.key == 0x08) backspaceUtf8(editBuf);
    else if (ev.kind == IN_KEY) appendKey(editBuf, sizeof(editBuf), ev.key, cfgSel == CF_MQ_PASS || cfgSel == CF_MQ_ROOT ? 31 : 60);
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
  switch (cfgSel) {
    case CF_LONG: case CF_SHORT: case CF_MQ_ADDR: case CF_MQ_USER: case CF_MQ_PASS: case CF_MQ_ROOT:
      if (!click) return;
      editing = true;
      cfgGet(cfgSel, fv);
      snprintf(editBuf, sizeof(editBuf), "%s", cfgSel == CF_MQ_PASS ? "" : fv.value);  // a palavra-passe escreve-se de novo
      changed = false;
      break;
    case CF_LICENSED: c.isLicensed = !c.isLicensed; break;
    case CF_REGION: {
      int n = countRegions();
      c.region = mesh::regionAt((regionIndex(c.region) + delta + n) % n)->code;
      break;
    }
    case CF_PRESET: {
      int n = countPresets();
      c.preset = mesh::presetAt((presetIndex(c.preset) + delta + n) % n)->code;
      break;
    }
    case CF_SLOT: {
      const mesh::Region* r = mesh::regionByCode(c.region);
      const mesh::Preset* p = mesh::presetByCode(c.preset);
      clampAdd(c.slot, delta, 0, int(mesh::numChannels(*r, *p)));
      break;
    }
    case CF_POWER: clampAdd(c.txPower, delta, -9, 22); break;
    case CF_HOPS: clampAdd(c.hopLimit, delta, 1, 7); break;
    case CF_ROLE: c.role = c.role == 0 ? 1 : 0; break;
    case CF_BOOST: c.rxBoostedGain = !c.rxBoostedGain; break;
    case CF_IGN_MQTT: c.ignoreMqtt = !c.ignoreMqtt; break;
    case CF_OK_MQTT: c.okToMqtt = !c.okToMqtt; break;
    case CF_SEC_STATE:
    case CF_SEC_PUB:
      changed = false;
      break;
    case CF_SEC_EXPORT:
    case CF_SEC_IMPORT: {
      if (!click) return;
      char msg[64] = "";
      if (cfgSel == CF_SEC_EXPORT) { if (D.exportKeys) D.exportKeys(msg, sizeof(msg)); }
      else if (D.importKey) D.importKey(msg, sizeof(msg));
      toast(msg);
      changed = false;
      break;
    }
    case CF_SEC_NEW:
      if (!click) return;
      changed = false;
      if (!confirmed(CF_SEC_NEW, L("OK outra vez: os outros n\xC3\xB3s ter\xC3\xA3o de esquecer a chave antiga",
                                   "OK again: other nodes must forget the old key")))
        break;
      if (D.newKeys && D.newKeys()) { D.mesh->sendNodeInfo(); toast(L("Chaves novas; NodeInfo enviada", "New keys; NodeInfo sent")); }
      else toast(L("Erro a gerar as chaves", "Key generation failed"));
      break;
    case CF_DEL_DMS:
      if (!click) return;
      changed = false;
      if (!confirmed(CF_DEL_DMS, L("OK outra vez para apagar todas as diretas", "OK again to delete all DMs"))) break;
      {
        char t[48];
        snprintf(t, sizeof(t), "%u %s", unsigned(D.msgs->removeAllDms()), L("mensagens apagadas", "messages deleted"));
        toast(t);
      }
      break;
    case CF_IMPORT: {
      if (!click) return;
      char err[48];
      int n = D.importChannels ? D.importChannels(err, sizeof(err)) : -1;
      if (n > 0) {
        snprintf(err, sizeof(err), "%d %s", n, L("canais importados e aplicados", "channels imported and applied"));
        cfgDirty = false;
      }
      toast(err);
      changed = false;
      break;
    }
    case CF_GPS: c.gpsEnabled = !c.gpsEnabled; break;
    case CF_PREC: clampAdd(c.channel[0].positionPrecision, delta, 0, 32); break;
    case CF_NI_MIN: clampAdd(c.nodeInfoMin, delta * 15, 0, 1440); break;
    case CF_POS_MIN: clampAdd(c.positionMin, delta * 5, 0, 1440); break;
    case CF_TEL_MIN: clampAdd(c.telemetryMin, delta * 5, 0, 1440); break;
    case CF_NB_ON: c.neighbor.enabled = !c.neighbor.enabled; break;
    case CF_NB_H: {
      int h = int(c.neighbor.secs / 3600);
      clampAdd(h, delta, 4, 168);
      c.neighbor.secs = uint32_t(h) * 3600;
      break;
    }
    case CF_NB_LORA: c.neighbor.overLora = !c.neighbor.overLora; break;
    case CF_MQ_ON: c.mqtt.enabled = !c.mqtt.enabled; break;
    case CF_MQ_NOTE: changed = false; break;
    case CF_MQ_CRYPT: c.mqtt.encryption = !c.mqtt.encryption; break;
    case CF_MQ_JSON: c.mqtt.json = !c.mqtt.json; break;
    case CF_MQ_TLS: c.mqtt.tls = !c.mqtt.tls; break;
    case CF_MQ_PROXY: c.mqtt.proxy = !c.mqtt.proxy; break;
    case CF_MQ_MAP: c.mqtt.mapReport = !c.mqtt.mapReport; break;
    case CF_LANG: c.lang = c.lang ? 0 : 1; break;
    case CF_THEME: c.theme = c.theme ? 0 : 1; break;
    case CF_COMPASS: c.compass = c.compass ? 0 : 1; break;
    case CF_TZ: clampAdd(c.tzMin, delta * 30, -720, 840); break;
    case CF_DST: c.euDst = !c.euDst; break;
    case CF_BRIGHT: clampAdd(c.brightness, delta, 1, 16); backlightSet(c.brightness); break;
    case CF_SCREEN: clampAdd(c.screenOffS, delta * 30, 0, 3600); break;
    case CF_SDLOG: c.sdLog = !c.sdLog; break;
    case CF_NVS: changed = false; break;
    case CF_NVS_OLD:
      if (!click) return;
      changed = false;
      if (!nvsroom::oldEntries()) { toast(L("N\xC3\xA3o h\xC3\xA1 restos do MeshDeck", "No MeshDeck leftovers")); break; }
      if (!confirmed(CF_NVS_OLD, L("OK outra vez: apaga defini\xC3\xA7\xC3\xB5" "es e chaves do antigo MeshDeck", "OK again: deletes the old MeshDeck settings and keys"))) break;
      toast(nvsroom::clearOld() ? L("Restos do MeshDeck apagados", "MeshDeck leftovers deleted") : L("Erro ao apagar", "Delete failed"));
      break;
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
    case CF_SND_VOL: {
      sound::Settings& so = sound::settings();
      if (cfgSel == CF_SND_ON) so.on = !so.on;
      else if (cfgSel == CF_SND_DM) so.dm = !so.dm;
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
      cfgDirty = false;
      toast(L("Guardado e aplicado", "Saved and applied"));
      changed = false;
      break;
    case CF_NODEINFO:
      if (!click) return;
      D.mesh->sendNodeInfo();
      toast(L("NodeInfo enviada", "NodeInfo sent"));
      changed = false;
      break;
    case CF_CLEAR:
      if (!click) return;
      if (!confirmed(CF_CLEAR, L("OK outra vez para esquecer todos os n\xC3\xB3s", "OK again to forget all nodes"))) return;
      D.nodes->clear();
      D.mesh->applyConfig();  // volta a criar o nó local
      toast(L("N\xC3\xB3s esquecidos", "Nodes forgotten"));
      changed = false;
      break;
    case CF_RESET:
      if (!click) return;
      if (!confirmed(CF_RESET, L("OK outra vez para repor (canais incl.)", "OK again to reset (channels too)"))) return;
      config::reset();
      D.applyConfig();
      toast(L("Valores por defeito", "Defaults restored"));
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
        if (ch != 0 && !c.channel[ch].enabled) return;
        sound::settings().toggleChannel(ch);
        sound::saveSettings();
        changed = false;
        break;
      }
      if (!isChField(cfgSel)) { changed = false; break; }
      if (chRow(cfgSel) == CH_MQTT) {
        const int ch = chOf(cfgSel);
        if (ch != 0 && !c.channel[ch].enabled) return;
        const int d = delta ? delta : 1;
        if (!click && !delta) return;
        const int m = (mqttMode(c, ch) + d + 4) % 4;
        c.setMqtt(ch, m & 1, m & 2);
      } else if (chRow(cfgSel) == CH_ENABLED) {
        if (chOf(cfgSel) == 0) { changed = false; break; }  // o primário está sempre activo
        if (!click && !delta) return;
        c.channel[chOf(cfgSel)].enabled = !c.channel[chOf(cfgSel)].enabled;
      } else {
        if (!click) return;
        editing = true;
        cfgGet(cfgSel, fv);
        if (strchr(fv.value, '(')) editBuf[0] = 0;
        else snprintf(editBuf, sizeof(editBuf), "%s", fv.value);
        changed = false;
      }
  }
  if (changed) cfgDirty = true;
}

static void drawConfig() {
  drawFieldList(CF_COUNT, cfgSel, cfgTop, cfgGet, BOTTOM);
  drawHint(editing     ? L("Enter|confirmar;Del|apagar;OK|acento", "Enter|confirm;Del|delete;OK|accent")
           : adjusting ? L("\xE2\x86\x90\xE2\x86\x92|mudar;OK|confirmar", "\xE2\x86\x90\xE2\x86\x92|change;OK|done")
                       : L("OK|mudar/editar;\xE2\x86\x90\xE2\x86\x92|separador;no fim: Guardar",
                           "OK|change/edit;\xE2\x86\x90\xE2\x86\x92|tab;then Save"));
}

// ── Sniffer ─────────────────────────────────────────────────────────────────
static void drawSniffer() {
  const Mesh& m = *D.mesh;
  char buf[120], f[120];
  const size_t n = m.logCount();
  if (snifSel >= int(n)) snifSel = n ? int(n) - 1 : 0;
  if (snifDetail && n) {
    const PacketLog& p = m.log(snifSel);
    int y = TOP + 4;
    // cabeçalho: direcção, de → para
    cv.fillRoundRect(6, y, W - 12, 30, 7, C_PANEL);
    badge(12, y + 7, p.tx ? "TX" : "RX", p.tx ? C_GOLD : C_BLUE, 28, 16);
    int x = 46;
    x += nodeBadge(x, y + 7, p.from, 0, 16) + 4;
    txt(x, y + 15, "\xE2\x86\x92", C_FAINT, F_BODY, textdatum_t::middle_left);
    x += txtW("\xE2\x86\x92", F_BODY) + 4;
    if (p.to == mesh::BROADCAST) badge(x, y + 7, L("todos", "all"), C_LINE, 0, 16, C_TEXT);
    else nodeBadge(x, y + 7, p.to, 0, 16);
    const char* port = p.port == 0xFFFF ? L("cifrado", "encrypted") : mesh::portName(p.port);
    txt(W - 14, y + 15, port, p.port == 0xFFFF ? C_FAINT : C_ACCENT, F_BOLD, textdatum_t::middle_right);
    y += 36;
    cv.fillRoundRect(6, y, W - 12, 6 * 21 + 2, 7, C_PANEL);
    char a[12], b[12];
    mesh::nodeIdString(p.from, a);
    if (p.to == mesh::BROADCAST) snprintf(b, sizeof(b), "^all");
    else mesh::nodeIdString(p.to, b);
    snprintf(buf, sizeof(buf), "%s \xE2\x86\x92 %s", a, b);
    kvRow(6, y + 1, W - 12, L("De / para", "From / to"), buf);
    snprintf(buf, sizeof(buf), "%08x \xC2\xB7 %u bytes", unsigned(p.id), p.len);
    kvRow(6, y + 22, W - 12, "ID", buf);
    snprintf(buf, sizeof(buf), "%u / %u \xC2\xB7 %s %d \xC2\xB7 relay %02x", p.hopLimit, p.hopStart, L("saltos", "hops"), p.hops, p.relayNode);
    kvRow(6, y + 43, W - 12, "Hop limit / start", buf);
    if (!p.tx) snprintf(buf, sizeof(buf), "%.2f dB \xC2\xB7 %d dBm \xC2\xB7 %s %d", p.snr, p.rssi, L("canal", "ch"), p.channel);
    else snprintf(buf, sizeof(buf), "%s %d", L("canal", "channel"), p.channel);
    kvRow(6, y + 64, W - 12, p.tx ? L("Canal", "Channel") : "SNR / RSSI", buf, p.tx ? C_TEXT : snrColor(p.snr));
    snprintf(buf, sizeof(buf), "ack %d \xC2\xB7 mqtt %d \xC2\xB7 dup %d", p.wantAck, p.viaMqtt, p.duplicate);
    kvRow(6, y + 85, W - 12, "Flags", buf);
    fit(p.summary[0] ? p.summary : "-", W - 120, f, sizeof(f), F_BODY);
    kvRow(6, y + 106, W - 12, L("Conte\xC3\xBA" "do", "Content"), f, C_CYAN, false);
    drawHint(L("\xE2\x86\x91\xE2\x86\x93|outro pacote;Del|voltar", "\xE2\x86\x91\xE2\x86\x93|other packet;Del|back"));
    return;
  }
  // cabeçalho das colunas
  {
    const int hy = TOP + 9;
    txt(8, hy, L("Hora", "Time"), C_FAINT, F_SMALLB, textdatum_t::middle_left);
    txt(66, hy, L("N\xC3\xB3", "Node"), C_FAINT, F_SMALLB, textdatum_t::middle_left);
    txt(110, hy, L("Tipo", "Type"), C_FAINT, F_SMALLB, textdatum_t::middle_left);
    txt(206, hy, "SNR", C_FAINT, F_SMALLB, textdatum_t::middle_right);
    txt(218, hy, "#", C_FAINT, F_SMALLB, textdatum_t::middle_right);
    txt(224, hy, L("Conte\xC3\xBA" "do", "Content"), C_FAINT, F_SMALLB, textdatum_t::middle_left);
    cv.drawFastHLine(3, TOP + 18, W - 9, C_LINE);
  }
  const int RH = 19, y0 = TOP + 20;
  const int visible = (BOTTOM - y0) / RH;
  static int top = 0;  // primeira linha à vista (a rolagem guarda-a)
  const ScrollRows sr = scrollBegin(snifSel, top, int(n), 1, RH, y0, BOTTOM);
  for (int i = sr.first; i < sr.last; i++) {
    const PacketLog& p = m.log(i);
    const int y = sr.y(i);
    hitAdd(0, y, W, RH, HK_ROW, i, &snifSel, HF_DIRECT);
    if (sr.selected(i)) selRow(3, y, W - 9, RH, 5);
    else if (i % 2) cv.fillRect(3, y, W - 9, RH, C_PANEL);
    char clock[16];
    fmtClock(p.epoch ? p.epoch + platform::tzOffsetMin() * 60 : 0, clock, sizeof(clock));
    txt(9, y + 10, clock, C_FAINT, F_SMALL, textdatum_t::middle_left);
    badge(40, y + 3, p.tx ? "TX" : "RX", p.tx ? C_GOLD : C_BLUE, 22, 13, C_BG, F_SMALLB);
    const uint32_t who = p.tx ? (p.to == mesh::BROADCAST ? D.mesh->localNum() : p.to) : p.from;
    nodeBadge(66, y + 3, who, 38, 13);
    const char* port = p.port == 0xFFFF ? L("cifrado", "crypt") : mesh::portName(p.port);
    fit(port, 70, f, sizeof(f), F_SMALL);
    txt(110, y + 10, f, p.port == 0xFFFF || p.duplicate ? C_FAINT : C_TEXT, F_SMALL, textdatum_t::middle_left);
    if (!p.tx) {
      snprintf(buf, sizeof(buf), "%.1f", p.snr);
      txt(206, y + 10, buf, snrColor(p.snr), F_SMALL, textdatum_t::middle_right);
      snprintf(buf, sizeof(buf), "%d", p.hops);
      txt(218, y + 10, buf, C_DIM, F_SMALL, textdatum_t::middle_right);
    }
    fit(p.summary, W - 232, f, sizeof(f), F_SMALL);
    txt(224, y + 10, f, C_DIM, F_SMALL, textdatum_t::middle_left);
  }
  if (!n) txt(W / 2, 100, L("\xC3\x80 escuta\xE2\x80\xA6", "Listening\xE2\x80\xA6"), C_DIM, F_BODY, textdatum_t::top_center);
  scrollEnd(sr);
  drawHint(L("OK|detalhes;tamb\xC3\xA9m em " MD_SD_DIR "/packets.csv", "OK|details;also in " MD_SD_DIR "/packets.csv"));
}

static void handleSniffer(const InputEvent& ev) {
  if (snifDetail) {
    if (ev.kind == IN_KEY && ev.key == 0x08) snifDetail = false;
    else if (ev.kind == IN_UP && snifSel > 0) snifSel--;
    else if (ev.kind == IN_DOWN) snifSel++;
    return;
  }
  if (ev.kind == IN_UP && snifSel > 0) snifSel--;
  else if (ev.kind == IN_DOWN && snifSel + 1 < int(D.mesh->logCount())) snifSel++;
  else if (ev.kind == IN_CLICK || (ev.kind == IN_KEY && ev.key == '\r')) snifDetail = D.mesh->logCount() > 0;
}

// ── ciclo ───────────────────────────────────────────────────────────────────
static bool textEntryActive() {
  return editing || (tab == T_MSGS && inChat) || (tab == T_NODES && nodeSearching);
}

// ← → mudam de separador, excepto onde servem para mudar valores.
static bool arrowsChangeValues() {
  if (editing) return true;
  if (tab == T_SPECTRUM) return specRunning();  // a varrer, ← → sintoniza
  // Nas definições só depois de OK (modo de ajuste) ou num gesto de ajuste no ecrã.
  if (tab == T_CONFIG || tab == T_BOT) return adjusting || touchAdjust;
  return false;
}

static void setTab(int t);

void handle(const InputEvent& ev) {
  if (ev.kind == IN_NONE) return;
  noteUiInput();
  langEn = config::get().lang;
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
    backlightSet(config::get().brightness);
    dirty = true;
    return;
  }
  dirty = true;
  tabGrid = false;
  if (helpOpen) { helpOpen = false; return; }  // a ajuda de teclas fecha com qualquer tecla
  if (ev.kind == IN_KEY && ev.key == '?' && !textEntryActive()) { helpOpen = true; return; }
  if (scrollWake(ev)) return;  // lista rolada com o dedo: primeiro volta a escolha
  if ((ev.kind == IN_LEFT || ev.kind == IN_RIGHT) && !arrowsChangeValues() && !(tab == T_MSGS && inChat && compose[0])) {
    int d = ev.kind == IN_RIGHT ? 1 : -1;
    if (tab + d < 0 || tab + d >= T_COUNT) return;  // sem dar a volta: pára no primeiro e no último
    tab = Tab(tab + d);
    nodeDetail = snifDetail = false;
    return;
  }
  // Atalhos 1–9 e 0 (o 10.º) para os separadores quando não se está a escrever.
  if (ev.kind == IN_KEY && !textEntryActive() && ev.key >= '0' && ev.key <= '9' &&
      (ev.key == '0' ? 9 : ev.key - '1') < T_COUNT && !(ev.key == '0' && tab == T_MAP)) {  // no mapa, 0 = zoom automático
    tab = Tab(ev.key == '0' ? 9 : ev.key - '1');
    nodeDetail = snifDetail = false;
    adjusting = false;
    return;
  }
  switch (tab) {
    case T_NODES: handleNodes(ev); break;
    case T_MSGS: handleMsgs(ev); break;
    case T_MAP: handleMap(ev); break;
    case T_NAV: handleNav(ev); break;
    case T_TRACE: handleTrace(ev); break;
    case T_METRICS: handleMetrics(ev); break;
    case T_BOT: handleBot(ev); break;
    case T_SNIFFER: handleSniffer(ev); break;
    case T_SPECTRUM: handleSpectrumView(specDeps(), ev); break;
    case T_CONFIG: handleConfig(ev); break;
    default: break;
  }
}

// ── toque ───────────────────────────────────────────────────────────────────
static void setTab(int t) {
  tab = Tab(t);
  adjusting = false;
  nodeDetail = snifDetail = false;
  dirty = true;
}

static void goBack() {
  if (adjusting) adjusting = false;
  else if (editing) editing = false;  // cancela a edição
  else if (tab == T_NODES && nodeSearching) nodeSearching = false;
  else if (tab == T_NODES) nodeDetail = false;
  else if (tab == T_MSGS) { inChat = false; msgSel = -1; replyTo = 0; }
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
      if (focusNode == s.pts[idx].id) {  // segundo toque no mesmo nó: detalhes
        InputEvent e;
        e.kind = IN_KEY;
        e.key = '\r';
        handleMap(e);
      } else {
        focusNode = s.pts[idx].id;
      }
      dirty = true;
    },
    [](int dx, int dy) { mapPanBy(dx, dy, mapZoom, mapKmPerPx); dirty = true; },
    [](const Hit* h) {  // toque longo numa conversa: som ligado / desligado
      if (tab != T_MSGS || inChat || h->kind != HK_ROW || h->sel != &convSel) return;
      ConvKey list[40];
      const size_t n = buildConvList(list, 40);
      if (h->value < int(n)) { convSel = h->value; toggleConvSound(list[h->value]); dirty = true; }
    },
};

void touch(uint8_t n, const int16_t* xs, const int16_t* ys) {
  langEn = config::get().lang;
  if (!screenOn || locked) {  // travado: o ecrã tátil não faz nada (só o clique do trackball)
    gestures = GestureDetector();
    return;
  }
  if (touchFeed(touchHooks, millis(), n, xs, ys)) dirty = true;
}

// ── som das mensagens novas ─────────────────────────────────────────────────
static uint32_t soundMark = 0;  // millis() da mensagem mais recente já vista
static bool newDm = false;      // soundCheck viu uma direta nova (para o aviso animado)
static ConvKey newDmKey;
static uint32_t newDmFrom = 0;

static void soundCheck() {
  const uint32_t local = D.mesh->localNum();
  uint32_t newest = soundMark;
  int tone = -1;
  for (size_t i = D.msgs->count(); i-- > 0;) {
    const Message& m = D.msgs->at(i);
    if (int32_t(m.ms - soundMark) <= 0) break;  // as mais antigas já tocaram
    if (int32_t(m.ms - newest) > 0) newest = m.ms;
    if (m.from == local || m.bot) continue;
    const ConvKey k = D.msgs->keyOf(m, local);
    if (screenOn && !locked && tab == T_MSGS && inChat && chatKey == k) continue;  // já está a ver
    if (k.dm && !newDm) {
      newDm = true;
      newDmKey = k;
      newDmFrom = m.from;
    }
    if (convSounds(k)) tone = max(tone, k.dm ? int(sound::TONE_DM) : int(sound::TONE_CHANNEL));
  }
  soundMark = newest;
  if (tone >= 0) sound::play(sound::Tone(tone));
}

static uint32_t lastMsgsVersion = 0, lastLogVersion = 0, lastBotVersion = 0;

bool screenIsOn() { return screenOn && !locked; }
bool notifying() { return screenOn && notify::running(); }

bool animating() { return uiAnim; }

void loop() {
  const uint32_t now = millis();
  const Config& c = config::get();
  langEn = c.lang;
  if (useTheme(c.theme)) dirty = true;
  setSnrSpreadingFactor(D.mesh->preset().sf);
  if (screenOn && !locked && c.screenOffS && !textEntryActive() && now - input::lastActivityMs() > c.screenOffS * 1000UL) {
    lockNow();  // o repouso também trava
  }
  // Mensagem nova acorda o ecrã.
  if (touchTick(touchHooks, now)) dirty = true;
  if (D.msgs->version() != lastMsgsVersion) {
    lastMsgsVersion = D.msgs->version();
    dirty = true;
    newDm = false;
    soundCheck();
    // Só uma mensagem DIRETA nova acorda o ecrã, com o aviso animado (as de
    // canal não o acordam). Travado, acende e volta a apagar-se sem destravar.
    if (newDm) {
      notify::start(nodeLong(newDmFrom),
                    locked || !screenOn ? L("Mensagem direta \xC2\xB7 carregue no trackball", "Direct message \xC2\xB7 press the trackball")
                                        : L("Mensagem direta \xC2\xB7 OK para abrir", "Direct message \xC2\xB7 OK to open"),
                    0x2EA043);
      notifyKey = newDmKey;
      if (!screenOn) {
        screenOn = true;
        backlightSet(c.brightness);
        lockedWakeMs = now ? now : 1;
      } else if (locked) {
        lockedWakeMs = now ? now : 1;
      }
    }
    if (tab == T_MSGS && inChat) D.msgs->markRead(chatKey, D.mesh->localNum());
  }
  if (D.mesh->logVersion() != lastLogVersion) {
    lastLogVersion = D.mesh->logVersion();
    if (tab != T_MSGS) dirty = true;
  }
  // Fora do separador, travado ou apagado, o rádio volta à rede.
  if (D.spectrum && (tab != T_SPECTRUM || locked || !screenOn)) specStop(specDeps());
  if (D.spectrum && spectrumTick(specDeps(), now)) dirty = true;  // a cascata anda sozinha
  if (D.bot->version() != lastBotVersion) { lastBotVersion = D.bot->version(); dirty = true; }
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
    dirty = true;  // ao acabar, volta a desenhar o separador
    return;
  }
  // Redesenha no máximo a 8 fps; e uma vez por segundo para relógios e idades.
  if (!frameDue(now, lastDraw, dirty)) return;
  dirty = false;
  lastDraw = now;
  cv.fillScreen(C_BG);
  hitReset();
  touchUi = D.touchEnabled && D.touchEnabled();
  switch (tab) {
    case T_NODES: drawNodes(); break;
    case T_MSGS: inChat ? drawChat() : drawConvList(); break;
    case T_MAP: drawMap(); break;
    case T_NAV: drawNav(); break;
    case T_TRACE: drawTrace(); break;
    case T_METRICS: drawMetrics(); break;
    case T_BOT: drawBot(); break;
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
  langEn = config::get().lang;
  ui::splash(BOOT_MESHTASTIC, FIELDDECK_VERSION, line);
}

void splashWait(uint32_t ms) { bootWait(ms); }
void splashDone() { bootDone(); }
void splashRedraw() { bootRedraw(); }

void begin(const Deps& deps) {
  D = deps;
  soundMark = millis();
  langEn = config::get().lang;
  useTheme(config::get().theme);
  initDisplay(config::get().brightness);
}

#ifdef UI_LAYOUT_CHECK
int metricsShown() { return metricsPage; }
ChatProbe chatProbe() {
  const Scroll& s = scrollOf(&msgSel);
  return ChatProbe{s.pos, s.free, compose[0] != 0, msgSel, bubbleN, bubbleAt(int(s.pos))};
}
// Simuladores: desenha o ecrã atual com a ajuda aberta (os textos que não cabem saem como LAYOUT).
void layoutProbe() {
  const bool was = helpOpen;
  helpOpen = true;
  lastDraw = 0;
  dirty = true;
  loop();
  helpOpen = was;
  lastDraw = 0;
  dirty = true;
}
#endif

}  // namespace ui

