// mc_config_tests — gravar/ler as definições do MeshCore num NVS simulado
// (nvs_stub/): conversão das versões antigas, só os canais em uso, NVS cheio.
#include <stdio.h>
#include <string.h>

#include "mc/mc_config.h"
#include <Preferences.h>

#include "app/appinfo.h"

static int fails = 0, passes = 0;
#define CHECK(c) ((c) ? (void)passes++ : (void)(fails++, printf("FALHOU %s:%d: %s\n", __FILE__, __LINE__, #c)))

static void putRaw(const char* key, const void* b, size_t n, uint16_t ver) {
  Preferences p;
  p.begin(MD_MC_NVS_NS, false);
  p.putBytes(key, b, n);
  p.putUShort("ver", ver);
}
static size_t len(const char* key) {
  Preferences p;
  p.begin(MD_MC_NVS_NS, true);
  return p.getBytesLength(key);
}
static void setCh(mc::ChannelCfg& ch, const char* name) {
  ch.enabled = true;
  snprintf(ch.name, sizeof(ch.name), "%s", name);
  mc::hashtagKey(name, ch.secret);
}
static bool hasCh(int slot, const char* name) {
  const mc::ChannelCfg& ch = mc::config().channel[slot];
  uint8_t k[16];
  mc::hashtagKey(name, k);
  return ch.enabled && !strcmp(ch.name, name) && !memcmp(ch.secret, k, 16);
}
constexpr size_t REC = 1 + sizeof(mc::ChannelCfg);

int main() {
  // ── versão 5 (20 lugares numa só chave) → 7 (8 lugares) ──
  {
    fakeNvs() = FakeNvs();
    mc::ConfigV5* v5 = new mc::ConfigV5();
    v5->version = 5;
    strcpy(v5->name, "CT7BRA T-Deck");
    v5->txPower = 20;
    v5->pathHashSize = 1;
    strcpy(v5->scopeName, "pt");
    mc::regionKey("pt", v5->scopeKey);
    v5->channel[0].enabled = true;
    strcpy(v5->channel[0].name, "Public");
    setCh(v5->channel[1], "#teste");
    setCh(v5->channel[19], "#oeiras");  // fora dos 8: vai para o primeiro livre
    putRaw("cfg", v5, sizeof(*v5), 5);
    delete v5;
    CHECK(mc::load());
    CHECK(!strcmp(mc::config().name, "CT7BRA T-Deck") && mc::config().txPower == 20 && mc::pathHashSize() == 1);
    CHECK(!strcmp(mc::config().scopeName, "pt"));
    CHECK(mc::config().channel[0].enabled && hasCh(1, "#teste") && hasCh(2, "#oeiras"));
    // convertida logo: o formato antigo saiu, só 3 canais gravados
    CHECK(len("cfg") == 0 && len("cfgh") > 0 && len("cfgc") == 3 * REC);
    CHECK(len("cfgh") < 200);
    // e volta a ler-se igual
    mc::defaults(mc::config());
    CHECK(mc::load() && hasCh(2, "#oeiras") && mc::config().txPower == 20 && !strcmp(mc::config().scopeName, "pt"));
    // apagar um canal: deixa de se gravar
    mc::config().channel[1] = mc::ChannelCfg();
    CHECK(mc::save() && len("cfgc") == 2 * REC);
    mc::defaults(mc::config());
    CHECK(mc::load() && !mc::config().channel[1].enabled && hasCh(2, "#oeiras"));
  }
  // ── versão 6 (canais em uso, lugares até 20) → 7 ──
  {
    fakeNvs() = FakeNvs();
    mc::Config base;
    mc::defaults(base);
    strcpy(base.name, "Seis");
    // cfgh igual nas duas versões; cfgc com lugares 0, 3, 12, 19
    constexpr size_t HEAD = offsetof(mc::Config, channel), TAIL = offsetof(mc::Config, theme);
    base.version = 6;
    uint8_t h[HEAD + sizeof(mc::Config) - TAIL];
    memcpy(h, &base, HEAD);
    memcpy(h + HEAD, (uint8_t*)&base + TAIL, sizeof(mc::Config) - TAIL);
    uint8_t c[4 * REC];
    const int slots[4] = {0, 3, 12, 19};
    const char* names[4] = {"Public", "#lisboa", "#porto", "#oeiras"};
    for (int i = 0; i < 4; i++) {
      mc::ChannelCfg ch;
      setCh(ch, names[i]);
      c[i * REC] = uint8_t(slots[i]);
      memcpy(&c[i * REC + 1], &ch, sizeof(ch));
    }
    putRaw("cfgh", h, sizeof(h), 6);
    putRaw("cfgc", c, sizeof(c), 6);
    CHECK(mc::load());
    CHECK(!strcmp(mc::config().name, "Seis") && hasCh(0, "Public") && hasCh(3, "#lisboa"));
    CHECK(hasCh(1, "#porto") && hasCh(2, "#oeiras"));  // 13.º e 20.º → primeiros livres
    CHECK(len("cfgc") == 4 * REC);
    // 9 canais em 8 lugares: o que não cabe fica de fora, sem estragar o resto
    fakeNvs() = FakeNvs();
    mc::ConfigV5* v5 = new mc::ConfigV5();
    v5->version = 5;
    for (int i = 0; i < 9; i++) {
      char n[8];
      snprintf(n, sizeof(n), "#c%d", i);
      setCh(v5->channel[i * 2], n);
    }
    putRaw("cfg", v5, sizeof(*v5), 5);
    delete v5;
    CHECK(mc::load());
    int used = 0;
    for (int i = 0; i < mc::CHANNELS; i++) used += mc::config().channel[i].enabled;
    CHECK(used == 8 && hasCh(0, "#c0") && hasCh(2, "#c1") && hasCh(4, "#c2") && hasCh(6, "#c3"));
  }
  // ── versão 4 (8 canais) → 7 ──
  {
    fakeNvs() = FakeNvs();
    mc::ConfigV4 v4;
    v4.version = 4;
    strcpy(v4.name, "Antigo");
    v4.channel[0].enabled = true;
    strcpy(v4.channel[0].name, "Public");
    setCh(v4.channel[7], "#lisboa");
    putRaw("cfg", &v4, sizeof(v4), 4);
    CHECK(mc::load());
    CHECK(!strcmp(mc::config().name, "Antigo") && hasCh(7, "#lisboa"));
    CHECK(len("cfg") == 0 && len("cfgc") == 2 * REC);
  }
  // ── NVS quase cheio: a cópia antiga sai para dar lugar à nova ──
  {
    fakeNvs() = FakeNvs();
    mc::ConfigV5* v5 = new mc::ConfigV5();
    v5->version = 5;
    setCh(v5->channel[3], "#oeiras");
    putRaw("cfg", v5, sizeof(*v5), 5);
    delete v5;
    fakeNvs().cap = fakeNvs().used() + 2;  // não cabem as duas cópias
    CHECK(mc::load() && hasCh(3, "#oeiras"));
    CHECK(mc::lastSaveOk() && len("cfg") == 0 && len("cfgh") > 0);
    // cheio de todo: falha e avisa, mas não apaga o que lá está
    fakeNvs().cap = fakeNvs().used();
    setCh(mc::config().channel[5], "#porto");
    CHECK(!mc::save() && !mc::lastSaveOk());
    mc::defaults(mc::config());
    CHECK(mc::load() && hasCh(3, "#oeiras"));  // a cópia anterior continua lá
  }
  printf("mc_config: %d passaram, %d falharam\n", passes, fails);
  return fails ? 1 : 0;
}
