// logbook.h — livro de QSOs: registo em memória, ADIF (o ficheiro do cartão,
// pronto para o QRZ) e Cabrillo (concursos).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace hamlog {

enum : uint8_t { F_QRZ = 1 };  // já enviado para o QRZ

struct Qso {
  uint32_t epoch = 0;        // início, UTC
  double freqMHz = 0;        // emissão
  double rxMHz = 0;          // receção, se diferente (satélite); 0 = igual
  char call[14] = "";
  char mode[8] = "";         // nome de modo desta app (ver modes)
  char rstS[5] = "", rstR[5] = "";
  char stx[8] = "", srx[12] = "";   // concurso: enviado e recebido
  char name[20] = "";
  char grid[9] = "";
  char ref[14] = "";         // POTA (CT-0001) ou SOTA (CT/MN-001) do outro
  char sat[10] = "";
  char note[48] = "";
  char myGrid[9] = "";
  uint16_t powerW = 0;
  uint8_t flags = 0;
};

// Modos: nome curto, ADIF (MODE/SUBMODE), Cabrillo e RST por omissão.
struct ModeDef {
  const char* name;
  const char* adif;
  const char* sub;  // nullptr = sem submodo ("SSB": USB/LSB pela frequência)
  const char* cab;
  const char* rst;
};
int modeCount();
const ModeDef& modeAt(int i);
const ModeDef* modeByName(const char* name);
int modeIndex(const char* name);  // -1 se não existir

class Log {
 public:
  Log(Qso* buf, int cap) : q_(buf), cap_(cap) {}
  int count() const { return n_; }
  int capacity() const { return cap_; }
  const Qso& at(int i) const { return q_[i]; }  // 0 = o mais antigo
  Qso& edit(int i) { version_++; return q_[i]; }
  bool add(const Qso& q);   // false se cheio
  void remove(int i);
  void clear() { n_ = 0; version_++; }
  uint32_t version() const { return version_; }

  struct Dupe {
    int times = 0;          // QSOs anteriores com o indicativo
    int last = -1;          // índice do mais recente
    bool sameBandMode = false;  // duplicado de concurso (desde `since`)
  };
  Dupe check(const char* call, double mhz, const char* mode, uint32_t since) const;
  int pendingQrz() const;
  int countSince(uint32_t since) const;
  int nextSerial(uint32_t since) const { return countSince(since) + 1; }

 private:
  Qso* q_;
  int cap_;
  int n_ = 0;
  uint32_t version_ = 1;
};

// ── ADIF ────────────────────────────────────────────────────────────────────
struct Station {
  const char* call = "";
  const char* myRef = "";  // a minha referência POTA/SOTA (activação)
};
size_t adifHeader(char* out, size_t cap, const char* version);
size_t adifRecord(const Qso& q, const Station& st, char* out, size_t cap);

// Leitor por pedaços (o ficheiro pode ser grande): chama onQso a cada <EOR>.
class AdifReader {
 public:
  void (*onQso)(const Qso& q, void* ctx) = nullptr;
  void* ctx = nullptr;
  void feed(const char* data, size_t n);
  int records() const { return records_; }

 private:
  void field();
  enum St : uint8_t { S_TEXT, S_TAG, S_VALUE } st_ = S_TEXT;
  char tag_[48];
  int tagLen_ = 0;
  char name_[32];
  char val_[128];
  int need_ = 0, got_ = 0;
  Qso cur_;
  char sub_[12] = "";
  char adifMode_[16] = "";
  int records_ = 0;
};

// ── Cabrillo ────────────────────────────────────────────────────────────────
struct Contest {
  const char* name = "";       // CONTEST:
  const char* call = "";
  const char* power = "LOW";   // HIGH | LOW | QRP
  const char* grid = "";
  const char* version = "";
};
// mode: o CATEGORY-MODE calculado (CW, SSB, FM, RTTY, DIGI ou MIXED)
size_t cabrilloHeader(const Contest& c, const char* mode, char* out, size_t cap);
size_t cabrilloQso(const Qso& q, const char* myCall, char* out, size_t cap);
const char* cabrilloCategoryMode(const Log& log, uint32_t since);
size_t cabrilloFooter(char* out, size_t cap);

// Utilidades
void upper(char* s);
bool validCall(const char* s);

}  // namespace hamlog
