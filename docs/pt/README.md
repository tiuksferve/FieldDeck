# FieldDeck T-Deck

[English](../../README.md) · [Apresentação (PDF)](FieldDeck-apresentacao.pdf) · [Guia rápido (PDF)](FieldDeck-guia-rapido.pdf) · [Manual](manual/README.md)

Firmware **standalone** para o **LILYGO T-Deck Plus** (ESP32-S3 + SX1262 + GPS
u-blox + teclado), inspirado no [MeshDeckWeb](https://github.com/tiuksferve/MeshDeckWeb). É um nó
Meshtastic completo no próprio T-Deck: usa o rádio LoRa e o GPS do aparelho e
não precisa de telemóvel, de PC nem do firmware Meshtastic.

Fala o protocolo Meshtastic pelo ar e é compatível com os nós da rede: canais
com PSK, NodeInfo, posição, telemetria, ACKs, traceroute e mensagens directas.

Há cinco firmwares, com o mesmo hardware, a mesma interface e o mesmo cartão SD.
O ecrã inicial diz qual está a correr:

| Firmware | Ambiente | Ficheiro para o Launcher |
|---|---|---|
| **FieldDeck M-Powered** | `pio run -e tdeck` | `dist/FieldDeck-TDeck.bin` |
| **FieldDeck para MeshCore** | `pio run -e tdeck-meshcore` | `dist/FieldDeck-MeshCore-TDeck.bin` |
| **FieldDeck Cobertura** | `pio run -e tdeck-mapper` | `dist/FieldDeck-Cobertura-TDeck.bin` |
| **FieldDeck Rádio** | `pio run -e tdeck-radio` | `dist/FieldDeck-Radio-TDeck.bin` |
| **FieldDeck Voz** (protótipo) | `pio run -e tdeck-voice` | `dist/FieldDeck-Voz-TDeck.bin` |

Manual de utilização de cada app: [docs/pt/manual](manual/README.md).

Ver [FieldDeck para MeshCore](#fielddeck-para-meshcore), [FieldDeck Cobertura](#fielddeck-cobertura) e
[FieldDeck Rádio](#fielddeck-rádio) (ferramentas de radioamador, sem LoRa) e
[FieldDeck Voz](#fielddeck-voz-protótipo) (voz Codec2 cifrada por LoRa, protótipo).

> Estado: **beta**. Algumas funções podem faltar e nem todas as situações foram
> testadas no aparelho. A secção [Instalar e verificar](#instalar-e-verificar)
> é a lista de verificação.

**Versão 0.3.1:** cada separador tem um ícone numa barra em
baixo (tocável), as teclas de cada ecrã passaram para uma ajuda (ⓘ ao lado do
título, ou `?`) e os Nós e Contactos aparecem em cartões de duas colunas.
As listas e as conversas deslizam suavemente, com o trackball e com o dedo, e o
ecrã só recebe as linhas que mudaram. O tempo no ar da última hora vê-se em
todas as apps que emitem.

---

![Ecrãs do FieldDeck (simulação)](screenshots/galeria.jpg)

*Capturas geradas no Linux com `make -C tests/host screenshots`: o `ui.cpp` verdadeiro desenhado num sprite LovyanGFX, com uma rede fictícia a enviar pacotes Meshtastic reais ao router do firmware.*

## App solo ou Launcher?

**As duas coisas.** O [Launcher](https://github.com/bmorcelli/Launcher) não é um
sistema de apps com SDK. Guarda firmwares `.bin` completos no cartão SD e grava
o escolhido na partição de app. Qualquer firmware normal do ESP32-S3 já é uma
"app do Launcher", por isso não há nada a escolher no código:

| | USB directo (PlatformIO) | Launcher (cartão SD) |
|---|---|---|
| Para quê | desenvolvimento: gravar em segundos, monitor série | uso diário: trocar entre FieldDeck, Meshtastic oficial, Bruce… sem PC |
| Ficheiro | `pio run -t upload` | `dist/FieldDeck-TDeck.bin` |
| Apaga o Launcher? | sim, grava a tabela de partições própria | não |

Recomendação: desenvolver por USB. Quando estiver estável, instalar o
Launcher e pôr no SD o `FieldDeck-TDeck.bin` e o firmware Meshtastic oficial. Assim
dá para comparar os dois na mesma rede. O FieldDeck guarda as definições na NVS
e os registos no SD, e não usa partição SPIFFS/LittleFS, para não chocar com as
partições do Launcher. Em *Configuração → Voltar ao Launcher* reinicia para ele.

---

## Do MeshDeckWeb para o T-Deck

| MeshDeckWeb | FieldDeck T-Deck |
|---|---|
| 📋 Nós: cartões, favoritos, SNR, saltos, bateria, frescura | **Nós**: lista ordenável (recentes/SNR/distância/nome), ★ favoritos, menu de acções por nó |
| 💬 Mensagens: canais 0–7, DMs, respostas `reply_id`, ACK/NAK, "⚠ enviada, não confirmada" | **Mensagens**: o mesmo, incluindo respostas e a confirmação por retransmissão ouvida |
| 🗺 Mapa Leaflet | **Mapa** online pelo Wi-Fi (OpenStreetMap, escuro ou claro e menos colorido) que fica guardado no cartão SD para usar sem rede, como a cache de mosaicos do MeshDeckWeb; sem mosaicos, um radar com anéis de distância. Mostra a rota do traceroute (ida e volta, SNR por salto, tracejado onde falta a posição) e as ligações NeighborInfo |
| 🧭 Navegação + bússola | **Navegação**: rosa dos ventos (cima = curso GPS em movimento, ou norte em cima à escolha), distância e rumo, nós por distância, estado do GPS |
| 📡 Traceroute | **Traceroute**: ida e volta com SNR por salto, 30 s entre pedidos; `M` mostra a rota no mapa |
| ⚙️ Configuração (21 secções do nó) | **Configuração**: utilizador, LoRa, 8 canais, posição, sistema. **Importa o URL de canais** |
| 📊 Métricas (13 secções) | **Métricas** (8 páginas): visão geral, nó local, canal e airtime (duty cycle vs 10 %), RF, tráfego, fiabilidade e latência, vizinhança e alcance, bateria |
| 🤖 Automações | **Automações**: porte do `core/automations.py`, com os mesmos comandos, modelos, travões e registo |
| — | **Sniffer**: todos os pacotes (também os que não decifra), detalhe do cabeçalho, CSV no SD |
| — | **Espectro**: a banda dos 868 MHz com cascata, máximos e modo fixo, e os indicadores do canal da rede (ruído, sinal mínimo que descodifica, ocupação, sinal mais forte fora do canal, sub-banda) |

As DMs, a configuração e a telemetria do nó, que o MeshDeckWeb pede ao
`meshtasticd`, aqui são feitas pelo próprio firmware: o T-Deck **é** o nó.

---

## Instalar e verificar

### 0. Antes de ligar

- **Ligar a antena LoRa antes de ligar o aparelho.** Transmitir sem antena pode
  danificar o SX1262. O FieldDeck transmite a NodeInfo 30 s depois de arrancar.
- Cartão microSD **SDHC até 32 GB, FAT32** (exigência do Launcher, e serve aos dois).

### 1. Gravar por USB

```bash
pio run -e tdeck -t upload
pio device monitor -e tdeck      # consola série, 115200
```

Se a porta não aparecer, entrar em modo de gravação: **manter o trackball
carregado** (é o GPIO 0/BOOT) enquanto se liga o interruptor ou se carrega no reset.

Alternativa sem PlatformIO: gravar `dist/FieldDeck-TDeck-full.bin` no endereço
`0x0` (esptool ou um flasher web).

### 2. Primeiro arranque

As apps arrancam em **inglês**. Para português, em cada app: *Settings › System ›
Language › Português*; no M-Powered e no MeshCore, termine com *Actions › Save &
apply*. Quem já tinha a app instalada mantém a língua que usava.

Cada app arranca com uma animação no estilo da do DashDeck (`src/ui/bootanim.h`).
O nome FieldDeck forma-se com pixels que voam até ao lugar e se fundem no texto,
na cor da app (Meshtastic verde, MeshCore azul, Cobertura laranja, Rádio lilás).
Por baixo aparece o nome da app e cada app tem um elemento seu:

| App | Elemento |
|---|---|
| Meshtastic | malha de nós por onde corre um pacote em inundação |
| MeshCore | mensagem a saltar de repetidor em repetidor até ao contacto |
| Cobertura | percurso no mapa que deixa amostras coloridas pelo sinal |
| Rádio | satélite a passar, seguido pela Yagi, e CQ em Morse |

A animação dura pelo menos 5 s e qualquer tecla a salta quando o arranque termina.
No fundo do ecrã ficam os créditos (autor, versão, bibliotecas) e as duas últimas
mensagens de arranque, uma por componente:

| Linha | Esperado | Se falhar |
|---|---|---|
| `Nó !xxxxxxxx` | o ID (últimos 4 bytes do MAC, como no Meshtastic) | — |
| `Teclado OK` | ESP32-C3 do teclado em I2C 0x55 | desligar/ligar; o C3 demora a arrancar |
| `Cartão SD OK` | cria `/fielddeck/meshtastic` | formatar FAT32 |
| `LoRa 869.525 MHz EU_868 LongFast` | SX1262 a receber | `LoRa ERRO <código>`: ver os códigos do RadioLib |

Na consola série, `info` mostra o estado de tudo (GPS, bateria, SD, contadores do LoRa).

**Coisas que só o hardware confirma** (e onde mexer se estiverem mal):

- **Ecrã invertido ou com cores trocadas**: `src/ui/display.h` (`invert`, `rgb_order`) e
  `tft.setRotation(1)` em `src/ui/ui.cpp`.
- **Trackball demasiado ou pouco sensível**: `STEP` em `src/hw/input.cpp`.
- **Brilho**: o T-Deck usa um controlador por pulsos (16 níveis), em `backlightSet()`.
- **GPS**: tenta 38400 → 9600 → 115200 baud até ver NMEA válido. O primeiro fix
  ao ar livre pode demorar alguns minutos (*Navegação* mostra o estado).
- **Bateria**: o divisor é 1:2 no GPIO 4. Acima de 4,25 V considera USB.

### 3. Canais iguais aos do teu nó

As predefinições do FieldDeck já são EU_868 + LongFast. Para ter os canais e as
chaves de outro nó, importa o URL de canais dele (tem as chaves: não o publiques):

```bash
# o URL completo (todos os canais) de um nó meshtasticd
meshtastic --host localhost --info | grep "Complete URL"
```

- **Pelo cartão**: guarda o URL em `/fielddeck/meshtastic/channels.txt` e escolhe
  *Configuração → Importar canais do SD*. O ficheiro aceita vários URLs (um URL com
  `?add=true` junta canais em vez de os substituir) e linhas `Nome;PSK`
  (`default` = AQ==, `none` = sem cifra). Ver `config::importChannelText`.
- **Pela consola série**: `url https://meshtastic.org/e/#…`
- **Pela app Meshtastic** (Bluetooth): ler o QR de outro nó em *Canais*.

A importação aplica os canais, a região, o preset, o slot e o hop limit, e guarda.

### 4. Testar contra outro nó

Com o T-Deck ligado perto de um nó `meshtasticd`:

```bash
M="meshtastic --host localhost"
$M --nodes | grep -i fielddeck                              # o T-Deck apareceu (NodeInfo)?
$M --sendtext "Olá T-Deck"                                 # aparece em Mensagens › # LongFast
$M --sendtext "ping" --dest '!xxxxxxxx'                    # DM (com o bot ligado responde pong)
$M --traceroute '!xxxxxxxx'                                # o T-Deck responde ao traceroute
```

No T-Deck (ou pela consola série: `send Olá Pi`, `dm !id texto`, `trace !id`):

1. *Mensagens*: escrever e Enter. No outro nó a mensagem deve chegar.
2. *Nós*: o outro nó com SNR, bateria e posição.
3. *Nós → menu → Traceroute* ao outro nó.
4. *Automações*: ligar, e mandar `ping` do outro nó por DM.
5. *Sniffer* e `/fielddeck/meshtastic/packets.csv`: tudo o que se ouve.

---

## Comandos

| Tecla | Acção |
|---|---|
| carregar no trackball ~1 s | **travar**: apaga o ecrã e a luz do teclado. Travado (também depois do repouso), teclas, trackball a rolar e ecrã tátil não fazem nada; só um **clique no trackball** destrava. Só uma **mensagem direta** nova acorda o ecrã (Meshtastic e MeshCore), com um aviso animado: o envelope forma-se e aparece o nome de quem escreveu. Fica 8 s, ainda travado; o clique no trackball destrava e abre a conversa. As mensagens de canal só tocam o som (se estiver ligado) |
| trackball ← → | separador anterior/seguinte (pára no primeiro e no último, não dá a volta). O trackball pede alguns impulsos por passo e, enquanto se rola num eixo, ignora o que escapa no outro (`src/hw/trackball.h`) |
| clique num valor (número ou lista) das definições | modo de ajuste (campo azul): ← → mudam o valor, clique confirma; ↑ ↓ / Backspace saem. Sem o clique o trackball nunca muda um valor |
| `1`…`9`, `0` | saltar para um separador (fora da escrita); `0` é o 10.º, menos no mapa (zoom automático) |
| trackball ↑ ↓ | escolher / deslocar |
| clique | abrir, confirmar, executar |
| Enter | enviar / confirmar |
| Backspace | apagar; com o campo vazio volta atrás |
| clique a escrever | **acentos**: `a`→`á`→`à`→`â`→`ã`, `c`→`ç`, `e`→`é`→`ê`… |
| `?` | ajuda: as teclas do ecrã actual (também no ⓘ ao lado do título); qualquer tecla fecha |

Nos *Nós*: `s` ordenar, `f` favorito, `d` DM, `t` traceroute, `n` navegar, `m` mapa,
`p` pedir posição, `i` pedir NodeInfo.
Nas *Mensagens*: ↑ escolhe uma mensagem, e um clique responde a ela (`reply_id`).
Nas *Automações*: espaço liga/desliga, `w` alterna todos/favoritos, clique edita o modelo
(com pré-visualização ao vivo). Os personalizados escrevem-se `palavra=resposta`.

Consola série (115200): `info`, `nodes`, `send [canal] texto`, `dm !id texto`,
`trace !id`, `url <URL>`, `nodeinfo`, `save`, `touch`, `beep`, `reboot`, `launcher`.

### Reinícios (persistência no cartão)

Os dois firmwares guardam o estado na pasta da app no cartão e repõem-no ao
arrancar:

| | Meshtastic | MeshCore |
|---|---|---|
| Nós / contactos | `nodes.bin`, a cada 5 min se houve pacotes | `contacts.bin` (já existia) e `heard.bin` (SNR, RSSI, saltos, caminho do último anúncio), a cada 5 min |
| Mensagens | `messages.bin`, 5 s depois de cada alteração (lidas e por ler incluídas) | `messages.bin`, igual |

Também se guarda tudo ao reiniciar, ao voltar ao Launcher e com o comando
`save`. Desligar no interruptor perde no máximo os últimos 5 s de mensagens e
5 min de nós.

Ao repor:

- **as idades continuam certas**: "ouvido há 2 h" depois de uma hora desligado
  passa a "há 3 h". O tempo desligado só se conhece com hora de confiança (GPS
  ou telemóvel). Se ela ainda não existir ao arrancar, a correcção é feita
  quando chegar, só para o que veio do cartão;
- **o que estava a meio não continua**: uma mensagem na fila do rádio
  (Meshtastic) ou uma DM à espera de ACK (MeshCore) passa a falhada;
- **sem duplicados**: uma mensagem que já temos e volte a chegar
  (retransmitida por outro nó) é ignorada;
- **um ficheiro de outra versão** (estrutura mudada numa actualização) é
  ignorado, nunca lido como lixo. O ecrã de arranque diz quantos nós e
  mensagens vieram do cartão.

A hora "de confiança" (`hw/clock.*`) existe porque a app MeshCore, sem GPS,
acerta o relógio para a data da compilação, e esse relógio sobrevive a um
reinício e à troca de app.

### Ecrã tátil

O teclado e o trackball continuam a fazer tudo; o toque é um atalho
(Configuração → Sistema → Ecrã tátil, ligado por defeito).

| Gesto | Acção |
|---|---|
| tocar num ícone da barra de baixo | ir para esse separador |
| tocar no ⓘ | ajuda com as teclas do ecrã |
| tocar no título | grelha com os separadores (seleção rápida) |
| `‹` antes do título | voltar atrás (detalhe, conversa, edição) |
| deslizar para o lado | separador seguinte / anterior (no mapa: a partir da barra de cima, da de baixo ou de uma margem lateral) |
| arrastar para cima/baixo | a lista segue o dedo (com inércia), sem escolher nada; o trackball escolhe depois a primeira linha à vista |
| tocar numa linha | abre (nós, conversas, pacotes, menus); nas definições escolhe, e os interruptores mudam logo |
| arrastar para o lado numa definição escolhida | mudar o valor (gesto deliberado, não precisa do clique) |
| toque longo numa conversa | som ligado / desligado |
| **Mapa**: arrastar | deslocar; aparece "centrar" para voltar |
| **Mapa**: pinça, duplo toque, `+` `−` | zoom |
| **Mapa**: tocar num nó | escolhê-lo; segundo toque abre os detalhes |

Se no T-Deck os toques saírem rodados ou espelhados, o comando `touch` da
consola série mostra as coordenadas em bruto do último toque (a conversão está
em `src/hw/touch.cpp`).

### Som

Avisos curtos no altifalante quando chega uma mensagem: duas notas num canal,
três a subir numa direta (dá para distinguir sem olhar). Em Configuração → Som:
geral, volume (toca um exemplo), diretas, rooms (MeshCore) e **um interruptor
por canal**. Na lista de *Mensagens*, `M` (ou um toque longo) liga e desliga o
som dessa conversa, e o sino riscado mostra as que estão sem som. Não toca
para mensagens nossas, do bot, nem para a conversa que está aberta no ecrã.

---

## Arquitectura

```
src/
  main.cpp            arranque, ligações, consola série, fuso/hora de verão
  board.h             pinos do T-Deck (LilyGO + variante Meshtastic)
  mesh/pb.h           protobuf mínimo (sem nanopb)
  mesh/meshproto.*    cabeçalho de 16 bytes, AES-CTR, hash do canal, regiões/presets,
                      frequência, airtime, Data/User/Position/Telemetry/Routing/
                      RouteDiscovery/NeighborInfo, URL de canais
  mesh/router.*       o nó: dedupe, ACK, tentativas, traceroute, inundação gerida,
                      difusões periódicas, duty cycle, registo de pacotes
  app/nodedb.*        nós ouvidos + sinal directo da última hora
  app/messages.*      conversas, não lidas, estados
  app/metrics.*       métricas (ChU, airtime, histogramas, latência, ligações)
  app/automations.*   porte do core/automations.py
  app/config.*        definições (NVS) e importação do URL de canais
  hw/                 radio (RadioLib), gps (TinyGPSPlus), input, power, storage (SD),
                      ble (NimBLE: serviço Meshtastic ou Nordic UART do MeshCore),
                      touch (GT911), sound (I2S → MAX98357A)
  ui/gesture.h        gestos do ecrã tátil (portátil, testado no PC)
  mesh/phoneapi.*     a app Meshtastic: ToRadio/FromRadio, config, admin
  app/appinfo.h       NVS e pasta do SD de cada app; versão
  app/geo.h, app/tz.h distâncias/rumos; fuso e hora de verão da UE (comuns)
  app/persist.*       formato dos ficheiros de estado e a deslocação dos instantes
  ui/kit.h            peças comuns da interface (paleta, cartões, mapa, bússola, balões)
  ui/                 LovyanGFX: display.h + ui.cpp (os 10 separadores Meshtastic)
  ui/specview.h       o ecrã do Espectro, comum às três apps com rádio LoRa
  app/spectrum.*      espectro: varrimento, máximos, fundo, cascata, modo fixo, indicadores do canal
  mc/                 FieldDeck para MeshCore (só no ambiente tdeck-meshcore):
    mc_main.cpp       arranque, rádio para o Dispatcher, relógio, SD, consola
    mc_node.*         o nó MeshCore (BaseChatMesh): mensagens, ACKs, sessões, métricas
    mc_config.*       definições (NVS fd-meshcore), presets, canais #hashtag
    mc_companion.*    a app MeshCore: protocolo Companion (frames)
    ui_mc.cpp         os 10 separadores MeshCore
  mapper/             FieldDeck Cobertura (só no ambiente tdeck-mapper):
    cov.*             amostras, anel, CSV e KML, relógio das sondas (portátil)
    net.h             NetPort: o que o motor pede a cada rede
    net_mt.*, net_mc.*  Meshtastic (router + traceroute) e MeshCore (Node + trace)
    engine.*          escolhe a rede, junta o GPS, sonda, alterna, pausa
    map_main.cpp      arranque com as duas pilhas e um rádio só
    ui_map.cpp        os 4 separadores da Cobertura
  voice/              FieldDeck Voz (só no ambiente tdeck-voice):
    vproto.*          pacotes, bits do Codec2, AES-256-CCM, PBKDF2, tempo no ar (portátil)
    engine.*          falar, receber, juntar, tocar, duty cycle (portátil)
    audio.*           ES7210 + Codec2 + MAX98357A, em duas tarefas
    voice_config.*    definições (NVS fd-voice) e perfis
    voice_main.cpp    arranque, rádio, cartão (.c2), consola
    ui_voice.cpp      os 5 separadores da Voz
lib/MeshCore, lib/ed25519   cópia da biblioteca oficial (ver lib/README.md)
tests/host/           testes no Linux (sem hardware)
```

A lógica (`mesh/`, `app/`) é portátil e não toca no hardware. O rádio entra por
`RadioIface` e o relógio por `platform.h`, por isso compila e testa-se no Linux.

## Testes

```bash
make -C tests/host test
```

- **`test_interop.py`** compara o C++ com a biblioteca oficial `meshtastic`
  (protobufs) e com `cryptography` (AES-CTR). Pacotes gerados pelo C++ são
  **byte a byte iguais** aos de referência. Hash `LongFast`/`AQ==` = 8;
  EU_868 LongFast = 869,525 MHz; US = 906,875 MHz. Cobre todos os tipos
  descodificados, a rejeição de chaves erradas e o URL de canais.
- **`gesture_tests`** reconhece toques, duplo toque, toque longo, arrastos e
  pinça a partir de leituras simuladas do ecrã tátil.
- **`unit_tests`** monta uma rede simulada A — B — C (A e C não se ouvem):
  NodeInfo a 1 salto, mensagem de canal confirmada pela retransmissão de B,
  DM com ACK por B (e latência), DM falhada após 3 tentativas, traceroute ida
  e volta com SNR, bot (pong com saltos, intervalo, frase ignorada, favoritos,
  ajuda), canal privado e CLIENT_MUTE. Persistência: guardar, "desligar" uma
  hora e repor (idades, lidas/por ler, fila → falhada, sem duplicar um pacote
  repetido), repor sem hora e corrigir quando ela chega, e ficheiros inválidos.
- **`mc_tests`** corre o FieldDeck para MeshCore numa rede simulada com o código
  oficial do MeshCore em todos os nós (T-Deck, repetidor, room server, outros
  clientes): adverts e contactos, DM em inundação com ACK e caminho aprendido,
  DM seguinte por rota direta, canal público com eco do repetidor, canal
  #hashtag, login (errado/certo) e estado do repetidor, publicações da room com
  autor, DM falhada após 3 tentativas, exportar/importar contactos e identidade,
  e as mensagens e o sinal dos contactos depois de um reinício (a DM pendente
  passa a falhada e não é reenviada).
- **`mapper_tests`** junta as duas pilhas num programa, como no firmware da
  Cobertura: rede Meshtastic A — B — C e rede MeshCore com o repetidor
  Monsanto (vizinho) e Sintra (não). Verifica as amostras ouvidas (e quem
  transmitiu de facto), o traceroute ao C com o SNR de ida e de volta, uma sonda
  sem resposta, o trace ao Monsanto com os dois SNR, o trace a Sintra a falhar,
  que a rede inactiva não entra, o alternar, sem GPS não há amostras, a pausa
  do espectro, o CSV, o KML e o relógio das sondas. No espectro, com sinais
  inventados: as faixas, o fundo, os máximos, a cascata e o modo fixo.
- **`test_phoneapi.py`** liga a biblioteca oficial `meshtastic` (TCPInterface)
  ao `phone_sim`: configuração inicial, nós, canais, definições (as do
  arranque são recusadas, as seguintes aceites), DM com ACK do destino e
  resposta, canal com ACK implícito, texto escrito no T-Deck a chegar à app,
  `set_owner`, `set_config` e `set_channel`.
- **`test_companion.py`** liga a biblioteca oficial `meshcore` ao
  `mc_phone_sim`: SELF_INFO e DEVICE_INFO, contactos, DM com ACK e resposta,
  canal, canais (#hashtag e novo), login e estado do repetidor, nome, potência,
  bateria, hora, estatísticas e exportar contacto. Precisa de
  `pip install meshcore` num Python indicado em `MCPY=…` (sem ele é saltado).
- **`ham_tests`** (app Rádio) compara com o PyEphem 4.2: Sol (~0,003°), Lua
  (~0,01°), nascer e pôr (~5 s), satélites LEO, GEO e Molniya (azimute e
  elevação ~0,001°, passagens ~1 s). Também: locator, TLE estragados, a base de
  satélites, ADIF (ida e volta, inteiro e byte a byte, ficheiros de outros
  programas), duplicados, Cabrillo, a lista da REP, Morse, hamqsl, spots de DX,
  contas e o plano de bandas. Precisa de `pio run -e tdeck-radio` uma vez antes
  (para haver a biblioteca SGP4). Com `REP_JSON=ficheiro` lê também uma resposta
  verdadeira do repetidores.rep.pt.
- **`voice_tests`** (app Voz) usa o Codec2 verdadeiro: a tabela dos modos,
  bits empacotados (ida e volta), tempo no ar (calculadora da Semtech), a janela
  de uma hora, chaves da senha, pacotes cifrados (outra chave, um bit mudado,
  cabeçalho mudado), radioamador com o indicativo, e dois motores ligados: 5 s
  de voz sintética sem perdas (tramas iguais dos dois lados), um pacote perdido
  em cada três, canal ocupado, duty cycle a 1 % e a lista cheia. Na fala
  gravada: nada sai enquanto se fala, pacotes cheios, a pausa entre pacotes,
  a espera pelo canal livre (e o limite de 4 s), quem recebe só toca no fim, e
  ninguém fala por cima de uma fala gravada a chegar. A posição: ida e volta
  (cifrada e em claro, sem altitude), fix velho ou fora dos limites, pacotes
  cheios que não passam dos 255 bytes, e dois motores: chega no 1.º pacote, no
  5.º quando o 1.º se perde, e não chega sem fix nem com a partilha desligada.
  A versão 2: o passo autenticado, pacotes de controlo (cifrados e em claro,
  limite de 64 em falta), pacotes da versão 1 ainda lidos, o tamanho da
  intercalação, e três motores: sem perdas, B e C confirmam e A mostra quem a
  ouviu; B perde um pacote, pede-o, A reenvia-o igual e B só toca completa; B e
  C perdem o mesmo e um só reenvio serve os dois; o último perde-se; sem
  confirmações a perda são cortes de uma trama; em direto confirma sem reenviar.
  Precisa de `pio pkg install -e tdeck-voice` uma vez antes (para haver o
  Codec2). O VoxDeck (estação de teste) tem testes que comparam o seu protocolo com este motor
  (`tests/run.sh` do VoxDeck).

### Capturas de ecrã

`make -C tests/host screenshots` compila o `ui.cpp` com o LovyanGFX para Linux (sprite em memória, `tests/host/sim/`) e grava os PNG em `tests/host/sim/out/`. Com `FIELDDECK_SD=pasta` (onde existe `pasta/maps/…`) o mapa usa mosaicos. Com `FIELDDECK_FULL_DAY=1` as métricas ficam com 24 h de tráfego inventado (usado nas brochuras). Os nós, nomes e posições são inventados.

`make -C tests/host screenshots-mc` faz o mesmo para a interface MeshCore (`tests/host/sim/out-mc/`), com uma rede MeshCore simulada e chaves geradas na hora.

`make -C tests/host screenshots-map` faz o mesmo para a Cobertura (`tests/host/sim/out-map/`): as duas redes simuladas, sondas verdadeiras e um percurso inventado.

`make -C tests/host screenshots-radio` faz o mesmo para a app Rádio (`tests/host/sim/out-radio/`): TLE verdadeiros da Celestrak, e um registo, repetidores e spots inventados.

`make -C tests/host screenshots-voice` faz o mesmo para a Voz (`tests/host/sim/out-voice/`): dois T-Decks simulados com o motor e o Codec2 verdadeiros, voz sintética e uma senha gerada na hora.

`make -C tests/host layout-check` corre as capturas das cinco apps em português e em inglês com a ajuda ⓘ aberta em cada ecrã. Mede também todos os avisos do código (`tools/toast_texts.py`). Falha se algum texto ficar cortado ou sair da caixa: a ajuda passa os textos compridos à linha (até 3) e usa letra mais pequena se não couber no ecrã; os avisos têm até 3 linhas.

### Várias apps no mesmo T-Deck (Launcher)

Cada app FieldDeck guarda as definições num namespace NVS próprio e os registos
numa pasta própria do cartão (`src/app/appinfo.h`). Trocar de app no Launcher não
apaga nem mistura os dados da outra:

| App | NVS | Cartão SD |
|---|---|---|
| FieldDeck M-Powered | `fd-meshtastic` | `/fielddeck/meshtastic/` |
| FieldDeck para MeshCore | `fd-meshcore` | `/fielddeck/meshcore/` |
| FieldDeck Cobertura | `fd-mapper` | `/fielddeck/mapper/` |
| FieldDeck Rádio | `fd-radio` | `/fielddeck/radio/` |

A NVS tem só 20 KB, comuns a todas as apps, e uma página fica sempre de reserva. As
definições do M-Powered vão compactadas (`src/app/nvspack.h`); o espaço livre e os nomes
antigos do MeshDeck estão em `src/hw/nvsroom.h`. Os blocos grandes e pouco usados vão para
a PSRAM com `psram::cold` (`src/app/psram.h`).

A Cobertura também **lê** (sem alterar) as definições das outras duas: rádio e
canais de `fd-meshtastic`, e rádio, identidade e contactos de `fd-meshcore` e
`/fielddeck/meshcore/contacts.bin`. A única excepção: se a app MeshCore ainda não
tiver identidade, a Cobertura cria-a e guarda-a lá, para as duas usarem a mesma.

Os mosaicos do mapa em `/maps` (e a cache do mapa online em `/maps/osm`) são comuns, tal como a rede Wi-Fi e o estilo do mapa (NVS `fd-shared`).

## FieldDeck Cobertura

Mapeador de cobertura LoRa para as **duas redes na mesma app**. O T-Deck tem
um rádio só, por isso ouve uma rede de cada vez. Em *Configuração › Rede* (ou
com a tecla **R**) escolhe-se:

- **Meshtastic**: frequência e preset da app Meshtastic;
- **MeshCore**: frequência, SF e BW da app MeshCore;
- **Alternar**: muda de rede a cada N segundos (60 por omissão). Nunca muda a
  meio de uma sonda.

Com GPS, cada pacote ouvido é uma **amostra**: posição, rede, quem transmitiu
(o último repetidor, não a origem), SNR e RSSI. As **sondas** medem os dois
sentidos. Escolhe-se um alvo por rede, e a sonda sai a cada N metros ou N
segundos (**P** sonda já):

- Meshtastic: traceroute (o router limita a um a cada 30 s);
- MeshCore: trace a um repetidor dos contactos, pelo caminho conhecido.

Uma sonda que responde dá ↓ (como o ouvimos) e ↑ (como ele nos ouviu); a que
não responde fica no mapa como uma cruz vermelha.

| Separador | |
|---|---|
| Mapa | amostras coloridas pelo SNR (5+, 0, −10, abaixo); círculo = Meshtastic, quadrado = MeshCore, anel = sonda. **F** filtra por rede |
| Medição | as duas redes lado a lado: último ouvido, última sonda, respostas |
| Amostras | lista; OK mostra a amostra no mapa |
| Espectro | analisador de espectro (ver abaixo) |
| Configuração | rede, alternar, alvos, distância/tempo das sondas, som, KML, apagar |

Ficheiros em `/fielddeck/mapper/`: `samples.csv` (uma linha por amostra,
carregado de novo no arranque) e `cobertura.kml` (*Exportar KML*, abre-se no
Google Earth ou no QGIS). Sons: um "tic" por sonda com resposta e dois graves
por sonda sem resposta.

A Cobertura não guarda mensagens: para conversar usa-se a app Meshtastic ou a
MeshCore. No MeshCore não manda adverts. No Meshtastic segue os intervalos de
NodeInfo e de posição da app Meshtastic, enquanto essa rede está activa. Cada
pilha só transmite com o rádio na sua frequência.

Consola série: `info`, `mode mt|mc|alt`, `probe`, `export`, `touch`, `beep`,
`reboot`, `launcher`.

### Espectro

O SX1262 mede o RSSI instantâneo numa frequência de cada vez. O separador
percorre a faixa e desenha:

- **gráfico:** o último varrimento (barras), os máximos (amarelo) e o ruído de
  fundo (cinzento). As linhas MT e MC marcam as frequências das duas redes; na
  UE, as sub-bandas 868,0–868,6 (1%) e 869,4–869,65 MHz (10%) ficam sombreadas;
- **cascata:** uma linha por varrimento, a mais recente em cima, com a cor pelos
  dB acima do fundo.

Faixas (↑↓): 863–870 MHz em passos de 100 kHz (filtro de 125 kHz), ou
868–870 MHz em passos de 25 kHz (filtro de 62,5 kHz). Fora da UE as faixas
centram-se nas frequências das redes.

| Tecla | |
|---|---|
| OK | começa ou pára o varrimento |
| ←→ | a varrer, cursor (frequência); parado, muda de separador. Toque no gráfico também |
| M / C | cursor na frequência Meshtastic / MeshCore |
| F | modo **fixo**: mede só a frequência do cursor, com o histórico dos últimos 12 s |
| S | som no modo fixo: tiques mais rápidos quanto mais acima do fundo (para procurar uma fonte ou apontar uma antena) |
| X | limpa os máximos |

Enquanto varre, as duas redes ficam paradas e nenhuma transmite (o rádio está a
medir). Ao sair do separador, o rádio volta à rede onde estava. Cada varrimento
completo leva cerca de 0,2 s (71 frequências × ~2 ms).

O mesmo ecrã (`src/ui/specview.h`) está no M-Powered e no MeshCore, com uma
rede só, e junta por baixo da cascata os **indicadores do canal**: ruído de
fundo no canal, o sinal mais fraco que ainda descodifica (ruído passado para a
largura da rede + SNR mínimo do SF), a ocupação (varrimentos com o canal 6 dB
acima do fundo), o sinal mais forte fora do canal e a sub-banda. Enquanto varre,
o `LoRaRadio` recusa emitir e `channelBusy()` fica verdadeiro, por isso os
envios esperam na fila; ao sair do separador, travar ou apagar o ecrã, a rede
volta ao rádio.

## FieldDeck Rádio

Ferramentas de radioamador no T-Deck. Não usa o LoRa: usa o GPS, o relógio, o
cartão, o altifalante e o **Wi-Fi**, que só se liga quando é preciso (actualizar
dados, enviar ao QRZ, DX cluster) e se desliga a seguir. Sem rede aparece só
uma mensagem.

| Separador | |
|---|---|
| Posição | locator (6 e 10 caracteres) pelo GPS ou o da configuração, hora UTC e local, coordenadas. **L** escreve um locator de destino: distância, azimute, percurso longo |
| Satélites | próximas passagens (24 h) acima da elevação mínima; QO-100 "sempre". No pormenor: gráfico polar, az/el agora, frequências com Doppler por transponder (←→), sintonia nos lineares (↑↓, 1 kHz, com o uplink invertido), **R** regista o QSO. Aviso N min antes do AOS |
| Sol e Lua | nascer e pôr, crepúsculo civil, linha cinzenta (−6° a +6°); Lua: az/el, nascer e pôr, fase, distância, perda EME a 2 m. Propagação do hamqsl.com (SFI, SSN, A, K, raios X, bandas de dia e de noite) |
| Registo | formulário: escreve-se no campo seleccionado, ↑↓ muda de campo, Enter regista. ←→ percorre frequências habituais ou modos. Avisa "já trabalhado" e, em concurso, duplicados (banda e modo) com número de série automático. Lista: **Q** envia ao QRZ, **C** exporta Cabrillo, **D** duas vezes apaga |
| Repetidores | lista da REP pela distância; filtros de banda (**B**), modo (**M**) e no ar (**O**). Pormenor com bússola; **R** regista um QSO pelo repetidor |
| DX cluster | **C** liga por telnet (entra com o indicativo e pede os últimos 30). **B** filtra a banda; Enter passa o spot para o registo |
| Ferramentas | antenas, ROE e potência (dBm, unidades S), cabo coaxial, percurso rádio (horizonte, Fresnel, espaço livre), plano de bandas IARU R1, tons CTCSS, código Q e fonético, treino de CW (método de Koch, Farnsworth), emissor de CW, temporizador de identificação |
| Configuração | indicativo, locator, Wi-Fi, chave do QRZ, cluster, satélites, concurso, CW, som, fuso, ecrã |

Os algarismos 1–8 mudam de separador fora dos campos de texto.

**Cartão** (`/fielddeck/radio/`):

| Ficheiro | |
|---|---|
| `registo.adi` | o registo, em ADIF 3.1.4 (o QSO é escrito logo; abre-se no Log4OM, N1MM, WSJT-X…). Lido no arranque |
| `amateur.tle` | TLE da Celestrak (grupo *amateur*) |
| `repetidores.csv` | lista da REP convertida (separador `;`) |
| `solar.xml` | última resposta do hamqsl.com |
| `satelites.csv` | opcional: tabela de frequências própria. O firmware escreve `satelites-exemplo.csv` com a tabela incluída, para copiar e alterar |
| `concurso.log` | Cabrillo 3.0 do concurso (desde *Iniciar o concurso* até *Terminar*) |

**Fontes:** TLE de [CelesTrak](https://celestrak.org); repetidores de
[repetidores.rep.pt](https://www.repetidores.rep.pt) (REP; dados cedidos pelo
RepeaterBook); propagação de [hamqsl.com](https://www.hamqsl.com) (N0NBH). As
listas não estão no repositório: descarregam-se no T-Deck (Configuração ›
Actualizar, ou **U** nos separadores). SGP4/SDP4: biblioteca
[hopperpop/Sgp4](https://github.com/Hopperpop/Sgp4-Library) (MIT, código do
Vallado).

**QRZ:** a chave da API do logbook (QRZ › Logbook › Settings) fica só no NVS
do T-Deck. O envio usa HTTPS com o certificado verificado (ISRG Root X1/X2,
`src/hw/net_roots.h`); as transferências públicas não o verificam. Envia até 50
QSOs de cada vez e marca-os no ADIF (`QRZCOM_QSO_UPLOAD_STATUS`).

Consola série: `info`, `tle`, `rpt`, `solar`, `ntp`, `qrz`, `cw <texto>`,
`beep`, `reboot`, `launcher`.

Limitações: a tabela de frequências dos satélites é a do arranque desta versão
(confirmar no site da AMSAT antes de um passe; pode substituir-se pelo
`satelites.csv`). O plano de bandas é um resumo. As frequências não controlam
nenhum rádio (sem CAT). O cluster precisa do indicativo. A hora vem do GPS ou do
NTP; sem ela não há passagens nem registo.

## FieldDeck Voz (protótipo)

Mensagens de voz entre T-Decks pelo LoRa: segura-se o trackball, fala-se e
larga-se. A fala sai ao largar, em pacotes cheios e com pausas entre eles; há
também um modo em direto (walkie-talkie). Manual: [manual/voz.md](manual/voz.md).

![Ecrãs do FieldDeck Voz (simulação)](screenshots/galeria-voz.jpg)

- **Áudio:** microfone ES7210 (I2C 0x40, I2S1 a 16 kHz; controlador da Espressif
  em `lib/es7210`, MIT) → filtro de meia banda e 8 kHz → **Codec2** numa tarefa
  no núcleo 0. A reprodução descodifica noutra tarefa, interpola para 16 kHz e
  sai pelo MAX98357A (I2S0). Codec2 de [sh123/esp32_codec2](https://github.com/sh123/esp32_codec2_arduino):
  3200, 2400, 1600, 1300, 1200 (por defeito) e 700C bit/s.
- **Pacotes** (`src/voice/vproto.*`, versão 2): cabeçalho de 15 bytes (emissor,
  fluxo, primeira trama, hash da chave, passo) e as tramas empacotadas bit a bit
  (no 700C, 28 bits por trama em vez de 4 bytes). Gravada: pacotes cheios
  (255 bytes, ~1,5 s de voz a 1200 bit/s) com a bandeira b3, **intercalados**: com
  P pacotes, o pacote k leva as tramas k, k+P, k+2P… e todos levam o nome. Um
  pacote perdido são cortes de 40 ms espalhados pela fala, não um buraco de
  1,5 s (custa ~11 % mais tempo no ar). Em direto, ~1 s por pacote, por ordem.
  Os pacotes da versão 1 (cabeçalho de 14 bytes) ainda se leem. Palavra de
  sincronismo 0x56 (nem Meshtastic, nem MeshCore, nem LoRaWAN).
- **Confirmações** (*Configuração › Confirmar as falas recebidas*, ligada por
  defeito): no fim de cada fala ouvida, cada T-Deck manda, 0,3–3 s depois e
  escutando o canal antes, um pacote de controlo (modo 0xFF): de quem é a fala,
  o SNR e, na gravada, os pacotes que faltaram (até 64). Não volta a pedir os
  que outro já pediu. Quem falou mostra "ouvida por Rui +6 dB" no cartão e, até
  15 s depois do último pacote, reenvia uma vez os pacotes pedidos (juntando os
  pedidos de todos durante 1,5 s). Um reenvio é o mesmo pacote, byte a byte (o
  nonce repete-se com o mesmo conteúdo, o que no CCM não revela nada). Quem
  recebe espera pelo reenvio antes de tocar. Em direto só há confirmação.
  Confirmações e reenvios contam para o duty cycle.
- **Posição** (opcional, *Configuração › Posição*, desligada por defeito): com
  a bandeira b4, o 1.º pacote e um em cada 4 levam a posição do GPS, dentro da
  cifra: latitude e longitude (i32, 1e-7°), altitude (i16, m) e idade do fix
  (u8, s), 11 bytes. Só vai se o fix tiver menos de 2 min. O separador **Mapa**
  mostra cada pessoa na última posição que mandou (mosaicos do SD ou radar),
  com o cartão da escolhida; `Enter` ouve a fala dela. As *Mensagens*
  mostram-na num cartão de três linhas, com uma seta para quem falou e a
  distância. A seta segue o rumo do GPS ou fica com o norte em cima, como na
  Navegação. Na gravada vai em todos os pacotes (a mesma em todos). As versões
  anteriores rejeitam os pacotes da versão 2, por isso o grupo atualiza todo
  junto (T-Decks e VoxDeck).
- **Cifra:** AES-256-CCM com 4 bytes de etiqueta; o cabeçalho vai autenticado.
  Chave = PBKDF2-HMAC-SHA256 (4096 voltas) da senha do grupo; o nonce é
  emissor · fluxo · trama · passo · versão (nunca se repete; as confirmações usam
  um número de fluxo novo). Impressão da chave para comparar de
  boca. Em radioamador não há cifra e o indicativo vai em cada pacote.
- **Envio** (`src/voice/engine.*`): por defeito a fala é **gravada** e só sai
  ao largar. Entre pacotes há uma pausa de pelo menos o tempo do pacote
  (250 ms a 2,5 s, mais até 200 ms ao acaso), e antes de cada um escuta o canal
  até 4 s; também cede a vez a outra fala que esteja a chegar. Assim o canal
  fica no máximo ~50 % ocupado durante o envio. Quem recebe toca quando a fala
  chega toda. **Em direto** (opção) sai um pacote por segundo enquanto se fala,
  se o pacote demorar menos no ar do que a voz que leva (com 35 % de folga);
  quem recebe toca logo, com 0,4 s de reserva. Pacotes perdidos ficam em
  silêncio; o fim de uma fala sem o último pacote detecta-se por tempo.
- **Duty cycle:** janela de uma hora em baldes de um minuto. Só se começa a
  falar com tempo para 2 s; a fala pára sozinha quando o que falta (contado
  pacote a pacote, com 5 % de margem) acabar. No T-Deck a janela é a do rádio
  (`src/hw/airguard.*`): conta também as outras apps e o que se emitiu antes
  de desligar. O *Tempo no ar* mostra cada minuto da última hora e quanto se
  liberta a seguir; o *Falar* diz quanto ainda dá para falar, a contagem perto
  do limite e quando volta a dar para 30 s; cada fala sua mostra que parte do
  limite gastou.
- **Falas guardadas:** a lista tem as últimas 24 (na PSRAM). As **favoritas**
  (`F` ou toque longo, até 20) não saem da lista e ficam no cartão em
  `fav-NN.vfav` (formato VFV1: os dados da fala, as tramas e o mapa das que
  chegaram), de onde voltam no arranque. `W` exporta em WAV de 8 kHz: o Codec2
  descodifica numa tarefa à parte para a PSRAM e o ciclo principal escreve o
  ficheiro aos bocados de 32 KB (o cartão só é usado de um lado).
- **Emergência** (`Engine::sosArm` / `sosStart`): `E` arma; a fala seguinte
  (gravada, até `SOS_MAX_S` = 15 s) sai com a posição em todos os pacotes e
  repete-se a cada N min (2–30, `sosMin` na configuração v5). Cada repetição é
  a mesma voz com um número de fala novo (o nonce nunca se repete) e a posição
  de agora. Antes de sair, verifica o duty: sem tempo no ar, espera. O protocolo
  não muda: para quem ouve são falas normais. A fala de emergência não sai da
  lista e não volta a ser gravada no cartão em cada repetição.
- **SF sugerido** (`voice::suggestSf`): o pior SNR da última meia hora no SF
  atual (falas ouvidas e confirmações das nossas, pelo menos 2) contra o mínimo
  que cada SF descodifica (−7,5 dB no SF7, −2,5 dB por SF). Com 8 dB de folga
  sugere o SF mais baixo que os tem; com menos de 3 dB, um mais alto. Só sugere:
  o grupo muda junto.

| Perfil | Canal | Limite | 1 s de voz a 1200 bit/s, SF7 (gravada) |
|---|---|---|---|
| Europa 869,525 MHz | 869,4–869,65 MHz, 250 kHz, até 500 mW | 10 %/h (360 s) | 143 ms no ar → ~42 min de voz por hora |
| Europa 868,3 MHz | 868,0–868,6 MHz, 250 kHz, 25 mW | 1 %/h (36 s) | ~4 min de voz por hora |
| Radioamador 70 cm | 433,650 MHz, 125 kHz (T-Deck de 433 MHz) | sem limite, sem cifra | indicativo em cada pacote |
| Personalizado | à escolha | o da sub-banda ETSI (`app/etsi.h`) | |

Uma fala de 5 s ocupa 0,7 s no ar a SF7 (4 pacotes; 0,4 s com o 700C) e 7,1 s
a SF11/250 kHz (o alcance do LongFast), ~4 min de voz por hora a 10 %. O separador *Tempo no ar* mostra esta conta
para os SF 7 a 12 com o codec escolhido.

**Cartão** (`/fielddeck/voz/`): cada fala em `AAAAMMDD-HHMMSS-nome.c2`
(formato do `c2enc`/`c2dec`; os pacotes perdidos repetem a trama anterior) e
uma linha por fala em `falas.csv` (quem, posição, codec, sinal).

Consola série: `info`, `beep`, `reboot`, `launcher`.

Ensaiado num T-Deck real com o VoxDeck (estação de teste no uConsole com SX1262), a 2400 bit/s e SF7.
Limitações: meio-duplex; os pacotes perdidos reenviam-se só uma vez. Sem
encaminhamento: só chega a quem ouve diretamente. No perfil de 869,525 MHz a voz
partilha o canal com a rede Meshtastic europeia (outro SF e outra palavra de
sincronismo: não a descodificam, mas fica ocupado). Só as favoritas se recarregam
do cartão ao arrancar.

## FieldDeck para MeshCore

Nó [MeshCore](https://github.com/meshcore-dev/MeshCore) standalone (cliente,
como a app companion, mas sem telemóvel). Usa a biblioteca oficial (MIT,
copiada em `lib/MeshCore`), por isso a cifra, os pacotes, os ACKs e os caminhos
são os mesmos dos outros nós MeshCore.

![Ecrãs do FieldDeck para MeshCore (simulação)](screenshots/galeria-meshcore.jpg)

O MeshCore organiza a rede de outra forma, e a interface acompanha:

- **Contactos** em vez de nós: cada um tem uma chave pública e um tipo (chat,
  repetidor, room, sensor) e aparece quando se ouve o advert dele. Filtro por
  tipo (`T`), ordenação (`S`), favoritos, caminho de saída
  ("inundação", "direto" ou `Mons › Sint`), repor caminho e remover. `A` envia o
  nosso advert.
- **Mensagens**: canais (Public, `#hashtag` com chave tirada do nome, privados
  com chave aleatória), diretas e rooms. As diretas mostram *enviada →
  retransmitida → entregue · 1,2 s* (ACK) ou *sem ACK* ao fim de 3 tentativas
  (a última volta a inundação). Nos canais conta-se o eco dos repetidores.
- **Canais**: os canais de grupo ouvidos no ar (1 byte de hash por pacote),
  com o nome quando se consegue decifrar: os configurados, o Public, uma lista
  de `#hashtags` comuns e os de `/fielddeck/meshcore/hashtags.txt`. `B` procura
  um `#nome`; `OK` junta o canal às definições e abre a conversa.
- **Repetidores**: entrar com palavra-passe (vazia = convidado), pedir o estado
  (bateria, ruído, airtime, pacotes, duplicados) e abrir as rooms.
- **Mapa** e **Navegação** como no Meshtastic; o mapa desenha o caminho até ao
  contacto escolhido pelos repetidores com posição.
- **Métricas** (visão geral, qualidade RF e latência do ACK, tipos de pacote e
  repetidores do último salto) e **Sniffer** com os tipos MeshCore.
- **Espectro**, como na Cobertura, com os indicadores do canal MeshCore.
- **Configuração**: nome, chave pública, adverts, presets de rádio da
  comunidade (Portugal 868 = 869,618 MHz SF7 62,5 kHz 4/6, EU/UK Narrow e
  Wide, EUA, Austrália, Nova Zelândia) ou personalizado, 8 canais, adicionar
  contactos automaticamente, posição no advert, sistema e Launcher.

A identidade (Ed25519) cria-se no primeiro arranque e fica no NVS. Os
contactos vão para `/fielddeck/meshcore/contacts.bin` e as mensagens para
`messages.csv`. Sem GPS, o relógio começa na hora da compilação e adopta a hora
mais recente dos adverts ouvidos.

Consola série: `info`, `contacts`, `send [canal] texto`, `dm <8 hex> texto`,
`advert`, `reboot`, `launcher`.

> Primeiro teste: arrancar, ver o advert dos
> vizinhos em *Contactos*, enviar no canal Public e uma DM a um nó conhecido.

### Mapa online, guardado no cartão SD

O separador *Mapa* de todas as apps (M-Powered, MeshCore, Cobertura e Voz) usa
mosaicos 256×256 em Web Mercator, como os do OpenStreetMap, nesta ordem:

1. `/maps/osm/{z}/{x}/{y}.png`: a cache do **mapa online**. Com *Configuração →
   Mapa → Mapa online* ligado e uma rede Wi-Fi, o que falta no ecrã descarrega-se
   de `tile.openstreetmap.org` em segundo plano e fica no cartão. Só se descarrega
   o que se vê (ao navegar e ao mudar de zoom), nunca zonas inteiras. Da próxima
   vez, mesmo sem rede, o mapa já lá está. É a mesma ideia da cache do MeshDeckWeb
   (`server/tile_cache.py`).
2. `/maps/{z}/{x}/{y}.jpg` (ou `.png`): um pacote preparado antes no PC (ver em
   baixo), já no estilo escuro.
3. Sem nenhum dos dois, um radar com anéis de distância.

A cache é **comum a todas as apps**: o que uma descarrega, as outras usam. A
rede Wi-Fi, o mapa online e o estilo também (NVS `fd-shared`): configuram-se uma
vez, em qualquer app, e o Rádio usa a mesma rede.

**Estilo:** *escuro* ou *claro*, à escolha, sem depender do tema da app. Os dois
são menos coloridos do que o OpenStreetMap, para os nós, as rotas e as amostras
se verem bem. O cartão guarda o mosaico original e o estilo aplica-se no
T-Deck, por isso mudar de estilo não volta a descarregar nada.

**Wi-Fi:** liga-se no primeiro mosaico que falta e desliga-se sozinho 90 s
depois do último. A descarga corre numa tarefa à parte (núcleo 0) e nunca mexe
no cartão: o cartão partilha o SPI com o rádio LoRa e o ecrã, e quem grava é o
ciclo principal. Sem rede, tenta de novo um minuto depois. Uma falha da
internet ou do servidor espera 30 s. O estado aparece no mapa ("a
descarregar", "sem Wi-Fi") e em *Configuração → Mapa → Estado*.

**Zoom:** com o mapa online ligado há zoom de 1 a 18 (↑↓; `0` volta ao
automático, que vai até 16). Sem ele, só os zooms que existem no cartão. Os
mosaicos em uso ficam numa cache de 6 em PSRAM.

**Regras do OpenStreetMap** (operations.osmfoundation.org/policies/tiles): o
FieldDeck identifica-se com um User-Agent próprio, sem dados pessoais. Só pede
o que alguém está a ver, guarda tudo no cartão e não volta a pedir o que já lá
está. Para renovar, apague `/maps/osm`. A atribuição "© OpenStreetMap" fica
sempre no canto do mapa.

**Rotas:** a rota de um traceroute (M-Powered), o caminho de um contacto
(MeshCore) e a rota da última sonda (Cobertura) desenham-se salto a salto, como
no MeshDeckWeb. A ida vai a verde vivo e grossa, a volta a verde escuro e fina,
lado a lado e com o SNR de cada salto. Um nó sem posição salta-se, e a linha
até ao seguinte fica tracejada. A Voz não tem rotas: as falas não passam por
repetidores.

#### Pacote offline preparado no PC

Para zonas sem rede, os mosaicos também se preparam de antemão.
`tools/maptiles.py` converte uma pasta de mosaicos para o estilo escuro da
interface:

```bash
python3 tools/maptiles.py origem/ /media/SD/maps   # JPEG escuro; --png, --light
```

**A partir do OpenStreetMap (recomendado):** `tools/vecmap.py` desenha-os já no
estilo escuro, a partir de um extracto vectorial
[Protomaps](https://docs.protomaps.com/basemaps/downloads) (dados OSM, ODbL; o
download dos extractos é livre). Exemplo: Europa até z7 e Portugal até z14.

```bash
pip install pmtiles mapbox-vector-tile pillow   # e o binário pmtiles (go-pmtiles)
B=https://build.protomaps.com/AAAAMMDD.pmtiles
pmtiles extract $B europa.pmtiles   --bbox=-25,34,45,72        --maxzoom=7
pmtiles extract $B portugal.pmtiles --bbox=-9.6,36.9,-6.1,42.2 --maxzoom=14
python3 tools/vecmap.py europa.pmtiles   maps --minzoom 1 --maxzoom 7
python3 tools/vecmap.py portugal.pmtiles maps --minzoom 8 --maxzoom 14
# copie maps/ para /maps no cartão
```

Fora da zona com mais detalhe, o zoom automático usa o maior zoom que existe ali.

Outra fonte de pacotes tem de permitir descarregá-los em lote: a política de
uso do `tile.openstreetmap.org` proíbe-o (o mapa online não é um descarregamento
em lote: só pede o que se vê). Boas opções são um extracto próprio com
OpenMapTiles/TileMill, ou um fornecedor com plano para uso offline. Para uma
cidade, z10–z14 cabe em poucas dezenas de MB.

### Tipos de letra

A interface usa a Inter (SIL Open Font License, `src/ui/fonts/LICENSE-Inter.txt`)
em 10, 12, 16 e 34 px com anti-aliasing. `tools/mkvlw.py` gera os cabeçalhos VLW a partir
de um TTF.

Os emoji vêm do [Twemoji](https://github.com/jdecked/twemoji) (gráficos © Twitter/X e
colaboradores, CC-BY 4.0, `src/ui/LICENSE-Twemoji.txt`): 1698 imagens de 14 px no
firmware (emoji de um código, bandeiras e teclas 0–9), geradas por `tools/mkemoji.py`
em `src/ui/emoji_data.h`. Tons de pele e sequências com ZWJ mostram o emoji de base.

## App do telemóvel por Bluetooth

Os dois firmwares podem ligar-se à app oficial do protocolo, **ao mesmo tempo
que o T-Deck continua a funcionar**: o rádio, o ecrã e o teclado não param. A
app é só mais um cliente do mesmo nó: o que se escreve num lado aparece no
outro, e os contactos, canais e definições são os mesmos.

**Ao ligar, valem as definições do rádio.** O que a app envie sozinha (nome,
canais, LoRa…) até 5 segundos depois de ligar é recusado, no M-Powered e no
MeshCore. A partir daí, o que se mudar na app é aplicado no T-Deck. No M-Powered,
o que se muda no T-Deck aparece logo na app; a app MeshCore só o lê quando volta
a pedir as definições (por exemplo, ao ligar de novo).

| Firmware | App | Protocolo | Nome no Bluetooth |
|---|---|---|---|
| Meshtastic | Meshtastic (Android/iOS) | PhoneAPI (ToRadio/FromRadio), como o firmware 2.7 | `FieldDeck_xxxx` |
| MeshCore | MeshCore (Android/iOS) | Companion (frames do `companion_radio`, versão 14) | `MeshCore-<nome do nó>` |

Liga-se em **Configuração → App … no telemóvel → Bluetooth** (vem desligado;
ligar e desligar não obriga a reiniciar). O telemóvel emparelha com o **PIN
de 6 dígitos** que aparece nessa página e num aviso no ecrã quando alguém tenta
ligar; o PIN é aleatório, criado no primeiro arranque, e nunca é enviado à app.
*Mudar o PIN* também esquece os telemóveis já emparelhados. A ligação é cifrada
(LE Secure Connections) e só um telemóvel de cada vez. O ícone do Bluetooth na
barra de cima fica cinzento à espera, amarelo a emparelhar e azul com a app
ligada. Com o Bluetooth desligado o rádio BT nem arranca (não gasta RAM nem
bateria).

O M-Powered e o MeshCore guardam os emparelhamentos em separado: o mesmo telemóvel
pode estar emparelhado com os dois. Uma ligação que caia a meio não apaga o
emparelhamento. Uma app que se despede, ou que deixa de responder durante quase
dois minutos, perde a ligação para o T-Deck voltar a ficar visível. Com o registo
CSV ligado, cada ligação fica em `bluetooth.csv` no cartão (endereço reconhecido ou
não, cifra, motivo do fim). Se um telemóvel emparelhado com um firmware anterior não ligar,
elimine o T-Deck da lista dele e emparelhe de novo, uma última vez.

O que a app consegue fazer:

- **Meshtastic**: lista de nós, mensagens de canal e diretas (com ACK, ACK
  implícito e falha), traceroute, posição, e mudar o dono, os canais e as
  configurações LoRa, dispositivo e posição, e os módulos MQTT, telemetria e
  vizinhos. O MQTT fica só guardado (o T-Deck não se liga ao servidor nem faz de
  proxy); os outros módulos aparecem vazios.
- **MeshCore**: contactos, mensagens diretas (as tentativas são da app),
  canais, rooms, login e estado de repetidores, telemetria, descoberta de
  caminho, trace, nome, posição, rádio e potência. A chave privada não sai do
  T-Deck e o FieldDeck não repete pacotes.

Testes no PC (sem telemóvel): `phone_sim` e `mc_phone_sim` servem o mesmo
código por TCP, e as bibliotecas Python oficiais (`meshtastic` e `meshcore`)
ligam-se como se fossem a app (`test_phoneapi.py`, `test_companion.py`).

## Limitações e próximos passos

- **DMs PKI (Meshtastic ≥ 2.5)**: feito (`src/mesh/pki.*`). X25519 com a
  aritmética do `lib/ed25519`, SHA-256 e AES-256-CCM do mbedtls, nonce e formato
  iguais ao `CryptoEngine` do firmware (vectores do `test_crypto` oficial nos
  testes). Como o firmware 2.7: DMs só com a chave do destino (senão falha 39 e
  pede NodeInfo), NAK 35/6 quando não decifra, NodeInfo ao receber um NAK 35,
  chave nova anunciada não substitui a guardada (aviso "chave mudou!"), nada de
  PKI em modo radioamador. A chave privada fica na NVS (`pki`), fora do blob
  das definições. As DMs PKI entre terceiros continuam ilegíveis (é o objectivo).
- **Administração remota** de outros nós (`ADMIN_APP`): não suportada.
- **Sem cartão SD não há persistência**: nós e mensagens ficam só na PSRAM.
- Gravar no cartão bloqueia o ciclo principal uns 0,1–0,3 s (ficheiros até
  ~84 KB). Um pacote que chegue nesse instante pode perder-se.
- Retransmissão (papel `CLIENT`) desligada por defeito (`CLIENT_MUTE`), para não
  gastar airtime enquanto não estiver validada no ar.

## Feedback

Sugestões e problemas: ct7bra.radio@gmail.com. Indique a app, a versão
(aparece no ecrã de arranque) e o que aconteceu.

## Licença

O FieldDeck é software livre, com a licença
[GNU General Public License v3.0](../../LICENSE). Pode usar, estudar, alterar e
partilhar. Quem o distribuir, alterado ou não, tem de dar também o código-fonte,
com a mesma licença. Os componentes de terceiros mantêm as suas licenças, e o
logótipo M-Powered e as outras marcas não estão cobertos pela GPL.

## Aviso legal e duty cycle

O FieldDeck é um projeto independente e não oficial. Não é afiliado nem aprovado
pelos projetos Meshtastic ou MeshCore, nem pelas outras tecnologias e serviços
que usa (OpenStreetMap, CelesTrak, REP, HamQSL, QRZ).

- Meshtastic® é uma marca registada da Meshtastic LLC. Os componentes de
  software do Meshtastic são distribuídos sob várias licenças (ver o GitHub do
  projeto). O FieldDeck M-Powered é uma implementação de raiz, compatível
  com o protocolo, e não inclui código do Meshtastic. As apps não usam o nome
  nem o logótipo principal do Meshtastic. Mostram só o logótipo "M-Powered",
  que as regras de marca deixam usar sem autorização a projetos compatíveis e
  que não implica aprovação nem patrocínio. A imagem é a oficial
  (github.com/meshtastic/design), apenas reduzida por `tools/mklogo.py`.
- O MeshCore é software livre (licença MIT, © Scott Powell / rippleradios.com).
  O núcleo copiado para `lib/MeshCore` mantém o aviso de copyright e a licença.
  O nome MeshCore aparece só para indicar a rede compatível. As apps não usam o
  logótipo do MeshCore: não há regras públicas de uso por terceiros e a marca
  está em disputa.
- O FieldDeck Voz usa o Codec2 (© David Rowe e colaboradores, LGPL 2.1),
  através do pacote Arduino sh123/esp32_codec2 (que traz um ficheiro de licença
  GPL 3). O firmware da Voz deve ser distribuído com o código-fonte, ou de forma
  a poder voltar a ligar-se com outra versão do Codec2. O controlador do ES7210
  (`lib/es7210`) é da Espressif (MIT), tal como vem no repositório da LILYGO.
- Sem garantia: use por sua conta e risco.

**Duty cycle.** O utilizador é responsável por cumprir as regras de rádio do
seu país. Na Europa (ETSI EN 300 220), as apps limitam o tempo de emissão:

- **Meshtastic**: o limite vem da região, por exemplo EU_868 a 10 % por hora,
  medido numa janela deslizante de uma hora. Antes de emitir, a app escuta o
  canal (CAD). Também respeita o limite de potência da região. Quando o limite
  se esgota, as mensagens ficam em fila ("DUTY" na barra) e as retransmissões
  são descartadas.
- **MeshCore**: o limite é o da sub-banda ETSI em que o canal cai
  (`src/app/etsi.h`), por exemplo 869,4–869,65 MHz a 10 %. O núcleo do MeshCore,
  por si só, deixa emitir até 50 %. A potência também fica no máximo da
  sub-banda: 27 dBm (500 mW) nos 869,4–869,65 MHz e 14 dBm (25 mW) na maior
  parte das restantes. Fora das bandas europeias valem as regras locais.
- **Cobertura**: usa os mesmos limites que as apps acima para cada rede.
- **Rádio**: não emite em LoRa.
- **Voz**: o limite é o da sub-banda ETSI do perfil (10 % nos 869,4–869,65 MHz,
  1 % nos 868,0–868,6 MHz), numa janela de uma hora. A app escuta o canal antes
  de cada pacote, deixa pausas entre pacotes, só deixa começar a falar com
  tempo para 2 s e pára a fala no limite. Em radioamador (licença precisa) não há limite de tempo, a voz não vai
  cifrada e cada pacote leva o indicativo.

**O limite é obrigatório e sobrevive a desligar.** Por baixo das regras de cada
app, o próprio rádio (`src/hw/airguard.*`, `src/app/airledger.h`) recusa
qualquer pacote que passe do limite da última hora. Nenhuma app nem nenhuma
definição passa por cima. Vale o mais apertado entre o limite da app e o da
sub-banda ETSI da frequência; só o perfil de radioamador dispensa o da banda.

- O tempo emitido conta-se **em conjunto por todas as apps**: falar na Voz
  gasta o tempo do M-Powered e do MeshCore na mesma hora, mesmo que estejam
  noutra sub-banda (conta a mais, nunca a menos). Assim o mesmo T-Deck nunca
  passa do limite.
- Fica guardado na NVS, que é comum a todas as apps. Grava-se logo que haja
  3 s por guardar, de resto no máximo a cada minuto, e também antes de
  reiniciar. **Desligar, reiniciar ou mudar de app pelo Launcher não apaga a
  conta.** Num corte de energia perdem-se no máximo uns 3 s.
- Com hora de confiança (GPS, telemóvel, ou reinício sem corte de energia), o
  tempo que esteve desligado desconta-se. Sem ela, o que estava guardado conta
  como se fosse de agora, por cautela, até o GPS acertar a hora, e envelhece com
  o tempo ligado. Enquanto houver tempo na conta, regrava-se a cada 5 minutos,
  para essa idade não se perder ao reiniciar.
- A hora é deslizante: cada emissão deixa de contar 60 minutos depois. O valor
  vê-se nas *Métricas* (M-Powered e MeshCore), na *Medição* (Cobertura) e na Voz.
- Com o limite esgotado:
  - o M-Powered guarda as mensagens na fila ("DUTY" na barra);
  - o MeshCore espera para enviar ("DUTY" na barra);
  - a Cobertura deixa de sondar ("DUTY" na barra);
  - a Voz não deixa falar ("DUTY" na barra).
