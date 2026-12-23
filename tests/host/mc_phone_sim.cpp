// mc_phone_sim.cpp — o FieldDeck MeshCore como companion, ligado por TCP.
//
// Corre em tempo real uma rede simulada (código oficial do MeshCore em todos
// os nós) e serve o protocolo Companion na porta dada, com o enquadramento
// TCP/série do MeshCore ('<' + tamanho de 2 bytes à app, '>' da app). A
// biblioteca Python oficial (meshcore) liga-se como se fosse o telemóvel:
// test_companion.py.
//
//   T-Deck (A, companion) ── Repetidor ── Rui (responde "eco: …" às DMs)
//        └── Carla (vizinha direta; escreve no canal Public a pedido)
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "mc/mc_companion.h"
#include "mc_sim.h"

uint32_t g_simMs = 1000;
uint32_t g_simEpoch0 = 1797757200;

// RTC que a app pode acertar (CMD_SET_DEVICE_TIME).
struct SettableRtc : mesh::RTCClock {
  int32_t offset = 0;
  uint32_t getCurrentTime() override { return g_simEpoch0 + g_simMs / 1000 + offset; }
  void setCurrentTime(uint32_t t) override { offset = int32_t(t - (g_simEpoch0 + g_simMs / 1000)); }
};

struct TcpLink : mc::FrameLink {
  int listenFd = -1, fd = -1;
  uint8_t rx[512];
  size_t rxLen = 0;
  uint32_t framesIn = 0, framesOut = 0;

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
  void poll() {
    if (fd < 0) {
      fd = accept(listenFd, nullptr, nullptr);
      if (fd >= 0) {
        fcntl(fd, F_SETFL, O_NONBLOCK);
        int one = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
        rxLen = 0;
        printf("app ligada\n");
        fflush(stdout);
      }
      return;
    }
    ssize_t n = recv(fd, rx + rxLen, sizeof(rx) - rxLen, 0);
    if (n == 0) {
      close(fd);
      fd = -1;
      printf("app desligada\n");
      fflush(stdout);
    } else if (n > 0) {
      rxLen += size_t(n);
    }
  }
  bool connected() const override { return fd >= 0; }
  bool writeFrame(const uint8_t* buf, size_t len) override {
    if (fd < 0) return false;
    uint8_t h[3] = {'>', uint8_t(len), uint8_t(len >> 8)};
    send(fd, h, 3, MSG_NOSIGNAL);
    send(fd, buf, len, MSG_NOSIGNAL);
    framesOut++;
    return true;
  }
  size_t readFrame(uint8_t* dest) override {
    while (rxLen && rx[0] != '<') memmove(rx, rx + 1, --rxLen);
    if (rxLen < 3) return 0;
    size_t len = rx[1] | (size_t(rx[2]) << 8);
    if (len > mc::FRAME_MAX) { rxLen = 0; return 0; }
    if (rxLen < 3 + len) return 0;
    memcpy(dest, rx + 3, len);
    memmove(rx, rx + 3 + len, rxLen - 3 - len);
    rxLen -= 3 + len;
    framesIn++;
    return len;
  }
};

static volatile bool g_stop = false;
static void onSig(int) { g_stop = true; }

static uint32_t realMs() {
  timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return uint32_t(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

static uint16_t battery() { return 3987; }
static void storage(uint32_t& used, uint32_t& total) { used = 120; total = 31000000; }

int main(int argc, char** argv) {
  const int port = argc > 1 ? atoi(argv[1]) : 5000;
  const char* trigger = argc > 2 ? argv[2] : "mcsim-carla";  // ficheiro que pede uma mensagem da Carla
  signal(SIGINT, onSig);
  signal(SIGTERM, onSig);

  mc::Config& cfg = mc::config();
  mc::defaults(cfg);
  cfg.channel[1].enabled = true;
  strcpy(cfg.channel[1].name, "#teste");
  mc::hashtagKey("#teste", cfg.channel[1].secret);

  sim::Air air;
  sim::Env envA(air, 11);
  SettableRtc rtcA;
  mc::Node A(envA.radio, envA.clock, envA.rng, rtcA, envA.mgr, envA.tables);
  strcpy(cfg.name, "T-Deck CT7");
  A.begin(nullptr, 0);
  A.setLocation(true, 38.7369, -9.1427);

  sim::ChatPeer rui(air, 22, "Rui", 38.70, -9.20);
  sim::ChatPeer carla(air, 33, "Carla", 38.74, -9.15);
  sim::Repeater rep(air, 44, "Monsanto", "segredo", 38.72, -9.18);
  air.link(&envA.radio, &rep.env.radio, 6);
  air.link(&rep.env.radio, &rui.env.radio, 4);
  air.link(&envA.radio, &carla.env.radio, 9);

  TcpLink link;
  if (!link.listenOn(port)) { perror("bind"); return 1; }
  mc::CompanionHooks hooks;
  hooks.batteryMv = battery;
  hooks.storageKb = storage;
  hooks.firmwareVersion = "FieldDeck-sim";
  hooks.buildDate = "21 Dec 2026";
  mc::Companion comp(A, link, hooks);
  comp.begin();
  printf("pronto na porta %d\n", port);
  fflush(stdout);

  // anúncios para todos se conhecerem
  const uint32_t t0 = realMs();
  uint32_t nextCarla = 0;
  int carlaN = 0;
  size_t ruiSeen = 0;
  bool advertised = false;
  while (!g_stop) {
    g_simMs = 1000 + (realMs() - t0);
    link.poll();
    air.step();
    A.loop();
    comp.loop();
    rui.loop();
    carla.loop();
    rep.loop();
    if (!advertised && g_simMs > 1500) {
      advertised = true;
      rep.advertise();
      rui.node->advertise(true);
      carla.node->advertise(true);
      A.advertise(true);
    }
    // Rui responde às DMs com "eco: <texto>"
    while (ruiSeen < rui.node->messageCount()) {
      const mc::Message& m = rui.node->messageAt(ruiSeen++);
      if (m.mine || m.conv.kind != mc::CONV_DM) continue;
      char reply[180];
      snprintf(reply, sizeof(reply), "eco: %s", m.text);
      rui.node->sendDm(m.conv.key, reply);
    }
    // Carla escreve no canal Public sempre que o teste cria o ficheiro-gatilho
    if (g_simMs > nextCarla && access(trigger, F_OK) == 0) {
      unlink(trigger);
      char t[40];
      snprintf(t, sizeof(t), "ola do canal %d", ++carlaN);
      carla.node->sendChannel(0, t);
      nextCarla = g_simMs + 500;
    }
    timespec ts{0, 2 * 1000000};
    nanosleep(&ts, nullptr);
  }
  // resumo para o teste: o que o T-Deck guardou (o ecrã mostra isto)
  printf("contactos=%d mensagens=%zu\n", A.contactCount(), A.messageCount());
  for (size_t i = 0; i < A.messageCount(); i++) {
    const mc::Message& m = A.messageAt(i);
    printf("msg kind=%u mine=%d app=%d status=%u text=%s\n", m.conv.kind, m.mine, m.app, m.status, m.text);
  }
  printf("nome=%s freq=%.3f txp=%d\n", A.name(), cfg.freqMHz, cfg.txPower);
  return 0;
}
