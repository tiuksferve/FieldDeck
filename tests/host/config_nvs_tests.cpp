// Definições do M-Powered na NVS (simulada): formato compacto, versões antigas, NVS cheia.
#include <stddef.h>
#include <stdio.h>
#include "app/config.h"
#include "app/nvspack.h"

static int g_ok = 0, g_bad = 0;
#define CHECK(c, w) do { if (c) g_ok++; else { g_bad++; printf("FALHOU: %s (linha %d)\n", w, __LINE__); } } while (0)
static constexpr const char* NS = MD_MT_NVS_NS_T;

static void putOld(uint16_t blobVer, uint16_t keyVer, size_t len) {  // como gravava o firmware anterior
  config::reset();
  Config& c = config::get();
  c.version = blobVer;
  snprintf(c.longName, sizeof(c.longName), "Antigo");
  c.channel[3].enabled = true;
  Preferences p;
  p.begin(NS, false);
  p.putUShort("ver", keyVer);
  p.putBytes("cfg", &c, len);
  config::reset();
}

int main() {
  uint8_t in[600], z[1200], out[600];
  for (int i = 0; i < 600; i++) in[i] = i < 300 ? 0 : uint8_t(i % 7);
  const size_t n = nvspack::pack(in, sizeof(in), z);
  CHECK(nvspack::unpack(z, n, out, sizeof(out)) == 600 && !memcmp(in, out, 600), "compactar e voltar");
  CHECK(!nvspack::unpack(z, n, out, 599) && !nvspack::unpack((const uint8_t*)"\0", 1, out, 600), "inválido recusado");

  putOld(7, 7, offsetof(Config, mqtt));
  CHECK(config::load() && !strcmp(config::get().longName, "Antigo") && config::get().channel[3].enabled, "lê a versão 7");
  CHECK(!strcmp(config::get().mqtt.root, "msh"), "com os campos novos por defeito");
  putOld(7, 8, offsetof(Config, mqtt));
  CHECK(config::load() && !strcmp(config::get().longName, "Antigo"), "gravação a meio (ver 8, blob 7) recuperada");

  const size_t before = fakeNvs().used();
  nvspack::shrink(NS);
  printf("entradas: %zu -> %zu\n", before, fakeNvs().used());
  CHECK(fakeNvs().used() * 3 < before, "liberta espaço");
  CHECK(config::load() && !strcmp(config::get().longName, "Antigo") && config::get().version == CONFIG_VERSION, "e lê-se na mesma");

  // Cheia, só com o formato antigo: nem a cópia compacta cabe ao lado.
  fakeNvs() = FakeNvs();
  putOld(7, 7, offsetof(Config, mqtt));
  config::load();
  fakeNvs().cap = fakeNvs().used() + 2;
  snprintf(config::get().longName, 40, "Novo");
  CHECK(config::save(), "NVS cheia: guarda depois de tirar o antigo");
  config::reset();
  CHECK(config::load() && !strcmp(config::get().longName, "Novo"), "e fica o novo");
  // Sem lugar nenhum: diz que falhou e mantém o que estava.
  fakeNvs().cap = fakeNvs().used();
  for (auto& k : config::get().automations.custom) memset(k.reply, 'x', sizeof(k.reply) - 1);
  CHECK(!config::save(), "não cabe: avisa");
  config::reset();
  CHECK(config::load() && !strcmp(config::get().longName, "Novo"), "sem perder o que estava");
  printf("config_nvs: %d passaram, %d falharam\n", g_ok, g_bad);
  return g_bad != 0;
}
