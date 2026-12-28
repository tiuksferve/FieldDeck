// ui_ham.h — interface do FieldDeck Rádio (ferramentas de radioamador).
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "ham/dxspots.h"
#include "ham/logbook.h"
#include "ham/repeaters.h"
#include "ham/satdb.h"
#include "ham/solar.h"
#include "hw/input.h"

namespace ui {

enum Update : uint8_t { UPD_TLE, UPD_RPT, UPD_SOLAR, UPD_TIME };
enum Cluster : int8_t { CL_ERROR = -1, CL_OFF = 0, CL_CONNECTING = 1, CL_ON = 2 };

struct HamDeps {
  hamlog::Log* log;
  sat::Db* sats;
  const rpt::Repeater* rpts;
  int (*rptCount)();
  dx::List* spots;
  const solar::Data* solar;
  uint32_t (*solarEpoch)();      // quando chegaram os dados (0 = nunca)
  // Registo no cartão: acrescentar, reescrever (depois de apagar), Cabrillo e QRZ.
  bool (*logAdd)(const hamlog::Qso& q, char* msg, size_t cap);
  bool (*logRewrite)(char* msg, size_t cap);
  bool (*exportCabrillo)(char* msg, size_t cap);
  bool (*qrzUpload)(char* msg, size_t cap);
  // Wi-Fi: actualizar dados, ligar já (e acertar a hora), estado.
  bool (*update)(Update what, char* msg, size_t cap);
  bool (*wifiConnect)(char* msg, size_t cap);
  bool (*wifiUp)();
  void (*wifiInfo)(char* out, size_t cap);
  // DX cluster
  void (*clusterSet)(bool on);
  int8_t (*clusterState)();
  // Posição: GPS ou locator das definições.
  bool (*position)(double& lat, double& lon, double& altM, bool& fromGps);
  // Morse e avisos
  void (*morse)(const char* text);
  void (*morseStop)();
  bool (*morseBusy)();
  void (*alert)();
  // sistema
  void (*saveCfg)();
  void (*reboot)();
  bool (*rebootToLauncher)();
  bool (*sdOk)();
  bool (*touchEnabled)();
  void (*setTouch)(bool on);
};

void begin(const HamDeps& deps);
void splash(const char* line);
void splashWait(uint32_t ms);  // pausa no arranque, a animar
void splashDone();            // fim do arranque: anima até ao fim (uma tecla salta)
void splashRedraw();          // simulador: redesenha o quadro atual
void handle(const InputEvent& ev);
void touch(uint8_t n, const int16_t* xs, const int16_t* ys);
void loop();
bool animating();   // uma lista ainda está a deslizar (o próximo loop() desenha)
void toast(const char* text);
// Desenha já uma mensagem de espera (antes de uma operação que bloqueia).
void busy(const char* text);

}  // namespace ui
