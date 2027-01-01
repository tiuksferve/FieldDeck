// phone_sim.cpp — o FieldDeck Meshtastic a falar com a app, por TCP.
//
// Três nós com o router do T-Deck (A — B — C; A e C só se ouvem por B) em
// tempo real. O A serve o PhoneAPI na porta dada com o enquadramento do
// firmware (0x94 0xC3 + tamanho de 2 bytes), o mesmo da porta 4403 de um nó
// com Wi-Fi: a biblioteca Python oficial (meshtastic.tcp_interface) liga-se
// como se fosse o telemóvel. Ver test_phoneapi.py.
//
// O C responde "eco: …" às DMs e escreve no canal quando o teste cria o
// ficheiro-gatilho.
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <memory>
#include <string>
#include <vector>

#include "app/automations.h"
#include "app/config.h"
#include "app/messages.h"
#include "app/metrics.h"
#include "app/nodedb.h"
#include "app/platform.h"
#include "mesh/phoneapi.h"
#include "mesh/router.h"

static uint32_t g_ms = 1000;
static uint32_t g_rng = 0x9E3779B9;
static int32_t g_epochOffset = 0;
uint32_t platform::millis32() { return g_ms; }
uint32_t platform::epoch() { return 1797757200 + g_ms / 1000 + g_epochOffset; }
uint32_t platform::random32() {
  g_rng ^= g_rng << 13;
  g_rng ^= g_rng >> 17;
  g_rng ^= g_rng << 5;
  return g_rng;
}
int16_t platform::tzOffsetMin() { return 0; }

struct Sim;
static std::vector<Sim*> g_all;
static bool g_link[3][3];

struct SimRadio : RadioIface {
  int self = 0;
  std::vector<std::vector<uint8_t>> pending;  // entregues no próximo ciclo (sem recursão)
  bool transmit(const uint8_t* buf, size_t len) override;
};

struct Sim {
  NodeDB db;
  MessageStore msgs;
  Metrics metrics;
  autom::Engine bot;
  SimRadio radio;
  std::unique_ptr<Mesh> mesh;
  std::vector<std::vector<uint8_t>> inbox;
  Sim(int idx, uint32_t num) {
    radio.self = idx;
    mesh.reset(new Mesh(db, msgs, metrics, bot));
    mesh->begin(num, &radio, nullptr);
  }
};

bool SimRadio::transmit(const uint8_t* buf, size_t len) {
  for (size_t j = 0; j < g_all.size(); j++)
    if (g_link[self][j]) g_all[j]->inbox.emplace_back(buf, buf + len);
  return true;
}

// Enquadramento do StreamAPI do Meshtastic.
struct TcpStream {
  int listenFd = -1, fd = -1;
  std::vector<uint8_t> rx;
  bool listenOn(int port) {
    listenFd = socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(uint16_t(port));
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(listenFd, (sockaddr*)&a, sizeof(a)) || listen(listenFd, 1)) return false;
    fcntl(listenFd, F_SETFL, O_NONBLOCK);
    return true;
  }
  // devolve false quando a app se desliga
  bool poll() {
    if (fd < 0) {
      fd = accept(listenFd, nullptr, nullptr);
      if (fd >= 0) {
        fcntl(fd, F_SETFL, O_NONBLOCK);
        int one = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        rx.clear();
      }
      return true;
    }
    uint8_t b[1024];
    ssize_t n = recv(fd, b, sizeof(b), 0);
    if (n == 0) {
      close(fd);
      fd = -1;
      return false;
    }
    if (n > 0) rx.insert(rx.end(), b, b + n);
    return true;
  }
  size_t frame(uint8_t* out, size_t cap) {
    while (rx.size() >= 2 && !(rx[0] == 0x94 && rx[1] == 0xC3)) rx.erase(rx.begin());
    if (rx.size() < 4) return 0;
    size_t len = (size_t(rx[2]) << 8) | rx[3];
    if (len > cap) { rx.erase(rx.begin(), rx.begin() + 2); return 0; }
    if (rx.size() < 4 + len) return 0;
    memcpy(out, rx.data() + 4, len);
    rx.erase(rx.begin(), rx.begin() + 4 + len);
    return len;
  }
  void send(const uint8_t* buf, size_t len) {
    if (fd < 0) return;
    uint8_t h[4] = {0x94, 0xC3, uint8_t(len >> 8), uint8_t(len)};
    ::send(fd, h, 4, MSG_NOSIGNAL);
    ::send(fd, buf, len, MSG_NOSIGNAL);
  }
};

static volatile bool g_stop = false;
static void onSig(int) { g_stop = true; }
static uint32_t realMs() {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return uint32_t(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}
static void setTime(uint32_t epoch) { g_epochOffset = int32_t(epoch - (1797757200 + g_ms / 1000)); }
static uint32_t pin() { return 482915; }

int main(int argc, char** argv) {
  const int port = argc > 1 ? atoi(argv[1]) : 4403;
  const char* trigger = argc > 2 ? argv[2] : "phone-sim-c";
  signal(SIGINT, onSig);
  signal(SIGTERM, onSig);

  config::reset();
  Config& c = config::get();
  c.role = 0;  // CLIENT: o B retransmite
  c.nodeInfoMin = 1;
  c.positionMin = 0;
  c.telemetryMin = 0;
  c.channel[1].enabled = true;
  snprintf(c.channel[1].name, sizeof(c.channel[1].name), "Teste");
  for (int i = 0; i < 16; i++) c.channel[1].psk[i] = uint8_t(platform::random32());
  c.channel[1].pskLen = 16;

  Sim A(0, 0xA1A1A1A1), B(1, 0xB2B2B2B2), C(2, 0xC3C3C3C3);
  g_all = {&A, &B, &C};
  g_link[0][1] = g_link[1][0] = g_link[1][2] = g_link[2][1] = true;

  PhoneHooks hooks;
  hooks.setTime = setTime;
  hooks.blePin = pin;
  static int byes = 0;
  hooks.bye = [] { byes++; };
  static int refusals = 0;
  hooks.refusedApp = [] { refusals++; };
  PhoneApi api(*A.mesh, A.db, hooks);
  api.begin();

  TcpStream tcp;
  if (!tcp.listenOn(port)) { perror("bind"); return 1; }
  printf("pronto na porta %d\n", port);
  fflush(stdout);

  const uint32_t t0 = realMs();
  size_t cSeen = 0;
  int cPosts = 0;
  bool announced = false;
  uint8_t buf[PhoneApi::MAX_FRAME];
  while (!g_stop) {
    g_ms = 1000 + (realMs() - t0);
    if (!tcp.poll()) api.onDisconnect();
    size_t n;
    while ((n = tcp.frame(buf, sizeof(buf))) > 0) api.handleToRadio(buf, n);
    for (int i = 0; i < 8 && (n = api.getFromRadio(buf, sizeof(buf))) > 0; i++) tcp.send(buf, n);

    for (Sim* s : g_all) {
      std::vector<std::vector<uint8_t>> in;
      in.swap(s->inbox);
      for (auto& p : in) s->mesh->onReceive(p.data(), p.size(), 6.0f, -90);
      s->mesh->loop();
    }
    if (!announced && g_ms > 1500) {
      announced = true;
      for (Sim* s : g_all) s->mesh->sendNodeInfo();
    }
    // C: eco das DMs
    while (cSeen < C.msgs.count()) {
      const Message& m = C.msgs.at(cSeen++);
      if (m.from == C.mesh->localNum() || !m.isDm) continue;
      char reply[240];
      snprintf(reply, sizeof(reply), "eco: %s", m.text);
      ConvKey k;
      k.dm = true;
      k.peer = m.from;
      C.mesh->sendText(k, reply);
    }
    if (access(trigger, F_OK) == 0) {
      unlink(trigger);
      char t[40];
      snprintf(t, sizeof(t), "ola do canal %d", ++cPosts);
      ConvKey k;
      C.mesh->sendText(k, t);
    }
    // "escrito no ecrã do T-Deck": a app tem de o ver também
    std::string tA = std::string(trigger) + "-a";
    if (access(tA.c_str(), F_OK) == 0) {
      unlink(tA.c_str());
      ConvKey k;
      A.mesh->sendText(k, "escrito no T-Deck");
    }
    // "-r": alguém mexeu nas definições do T-Deck; "-w": mostra o que está no T-Deck
    std::string tR = std::string(trigger) + "-r", tW = std::string(trigger) + "-w";
    if (access(tR.c_str(), F_OK) == 0) {
      unlink(tR.c_str());
      c.hopLimit = 6;
      c.telemetryMin = 45;
      c.mqtt.json = true;
      c.neighbor.secs = 8 * 3600;
      A.mesh->sendNeighborInfo();
      snprintf(c.longName, sizeof(c.longName), "Mudado no radio");
      snprintf(c.channel[1].name, sizeof(c.channel[1].name), "Radio1");
      A.mesh->applyConfig();
      api.configChanged();
    }
    if (access(tW.c_str(), F_OK) == 0) {
      unlink(tW.c_str());
      printf("recusas=%d hop=%d ch2=%s dono=%s\n", refusals, c.hopLimit, c.channel[2].name, c.longName);
      fflush(stdout);
    }
    timespec ts{0, 2 * 1000000};
    nanosleep(&ts, nullptr);
  }
  // resumo: o que o ecrã do T-Deck mostra
  for (size_t i = 0; i < A.msgs.count(); i++) {
    const Message& m = A.msgs.at(i);
    printf("msg from=%08x to=%08x ch=%d status=%u text=%s\n", unsigned(m.from), unsigned(m.to), m.channel, m.status,
           m.text);
  }
  printf("dono=%s/%s hop=%u ch1=%s ch2=%s mqtt=%s tel=%u servidor=%s/%s/%d viz=%d/%u/%d adeus=%d\n", c.longName, c.shortName, c.hopLimit, c.channel[1].name,
         c.channel[2].enabled ? c.channel[2].name : "-", c.ignoreMqtt ? "ign" : "-", unsigned(c.telemetryMin),
         c.mqtt.address, c.mqtt.root, c.mqtt.proxy, c.neighbor.enabled, unsigned(c.neighbor.secs), c.neighbor.overLora, byes);
  return 0;
}
