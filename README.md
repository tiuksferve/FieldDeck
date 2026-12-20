# MeshDeck T-Deck

Firmware **standalone** para o **LILYGO T-Deck Plus** (ESP32-S3 + SX1262 + GPS
u-blox + teclado), inspirado no [MeshDeckWeb](../MeshDeckWeb). É um nó
Meshtastic completo no próprio T-Deck: usa o rádio LoRa e o GPS do aparelho e
não precisa de telemóvel, de PC nem do firmware Meshtastic.

Fala o protocolo Meshtastic pelo ar e é compatível com os nós da rede: canais
com PSK, NodeInfo, posição, telemetria, ACKs, traceroute e mensagens directas.

> Estado: compilado e testado no Linux (protocolo, rede simulada, automações).
> **Ainda não correu no hardware.** A secção [Quando o T-Deck chegar](#quando-o-t-deck-chegar)
> é a lista de verificação.

---

![Ecrãs do MeshDeck (simulação)](docs/screenshots/galeria.jpg)

*Capturas geradas no Linux com `make -C tests/host screenshots`: o `ui.cpp` verdadeiro desenhado num sprite LovyanGFX, com uma rede fictícia a enviar pacotes Meshtastic reais ao router do firmware.*

## App solo ou Launcher?

**As duas coisas.** O [Launcher](https://github.com/bmorcelli/Launcher) não é um
sistema de apps com SDK. Guarda firmwares `.bin` completos no cartão SD e grava
o escolhido na partição de app. Qualquer firmware normal do ESP32-S3 já é uma
"app do Launcher", por isso não há nada a escolher no código:

| | USB directo (PlatformIO) | Launcher (cartão SD) |
|---|---|---|
| Para quê | desenvolvimento: gravar em segundos, monitor série | uso diário: trocar entre MeshDeck, Meshtastic oficial, Bruce… sem PC |
| Ficheiro | `pio run -t upload` | `dist/MeshDeck-TDeck.bin` |
| Apaga o Launcher? | sim, grava a tabela de partições própria | não |

Recomendação: desenvolver por USB. Quando estiver estável, instalar o
Launcher e pôr no SD o `MeshDeck-TDeck.bin` e o firmware Meshtastic oficial. Assim
dá para comparar os dois na mesma rede. O MeshDeck guarda as definições na NVS
e os registos no SD, e não usa partição SPIFFS/LittleFS, para não chocar com as
partições do Launcher. Em *Configuração → Voltar ao Launcher* reinicia para ele.

---

## Do MeshDeckWeb para o T-Deck

| MeshDeckWeb | MeshDeck T-Deck |
|---|---|
| 📋 Nós: cartões, favoritos, SNR, saltos, bateria, frescura | **Nós**: lista ordenável (recentes/SNR/distância/nome), ★ favoritos, menu de acções por nó |
| 💬 Mensagens: canais 0–7, DMs, respostas `reply_id`, ACK/NAK, "⚠ enviada, não confirmada" | **Mensagens**: o mesmo, incluindo respostas e a confirmação por retransmissão ouvida |
| 🗺 Mapa Leaflet | **Mapa** com mosaicos offline do cartão SD (zoom automático ou manual); sem mosaicos, um radar com anéis de distância. Ambos mostram traceroute e ligações NeighborInfo |
| 🧭 Navegação + bússola | **Navegação**: rosa dos ventos (cima = curso GPS em movimento), distância e rumo, nós por distância, estado do GPS |
| 📡 Traceroute | **Traceroute**: ida e volta com SNR por salto, 30 s entre pedidos |
| ⚙️ Configuração (21 secções do nó) | **Configuração**: utilizador, LoRa, 8 canais, posição, sistema. **Importa o URL de canais** |
| 📊 Métricas (13 secções) | **Métricas** (8 páginas): visão geral, nó local, canal e airtime (duty cycle vs 10 %), RF, tráfego, fiabilidade e latência, vizinhança e alcance, bateria |
| 🤖 Automações | **Automações**: porte do `core/automations.py`, com os mesmos comandos, modelos, travões e registo |
| — | **Sniffer**: todos os pacotes (também os que não decifra), detalhe do cabeçalho, CSV no SD |

As DMs, a configuração e a telemetria do nó, que o MeshDeckWeb pede ao
`meshtasticd`, aqui são feitas pelo próprio firmware: o T-Deck **é** o nó.

---

## Quando o T-Deck chegar

### 0. Antes de ligar

- **Ligar a antena LoRa antes de ligar o aparelho.** Transmitir sem antena pode
  danificar o SX1262. O MeshDeck transmite a NodeInfo 30 s depois de arrancar.
- Cartão microSD **SDHC até 32 GB, FAT32** (exigência do Launcher, e serve aos dois).

### 1. Gravar por USB

```bash
cd ~/PycharmProjects/tDeck
~/.venvs/pio/bin/pio run -e tdeck -t upload
~/.venvs/pio/bin/pio device monitor -e tdeck      # consola série, 115200
```

Se a porta não aparecer, entrar em modo de gravação: **manter o trackball
carregado** (é o GPIO 0/BOOT) enquanto se liga o interruptor ou se carrega no reset.

Alternativa sem PlatformIO: gravar `dist/MeshDeck-TDeck-full.bin` no endereço
`0x0` (esptool ou um flasher web).

### 2. Primeiro arranque

O ecrã de arranque mostra uma linha por componente:

| Linha | Esperado | Se falhar |
|---|---|---|
| `Nó !xxxxxxxx` | o ID (últimos 4 bytes do MAC, como no Meshtastic) | — |
| `Teclado OK` | ESP32-C3 do teclado em I2C 0x55 | desligar/ligar; o C3 demora a arrancar |
| `Cartão SD OK` | cria `/meshdeck` | formatar FAT32 |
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

O `meshtasticd` deste Pi está em EU_868 / LongFast / slot 1, com hop limit 5 e
**8 canais**. As predefinições do MeshDeck já são EU_868 + LongFast. Para ter
os 8 canais e as chaves, importa o URL de canais por uma de duas vias:

```bash
# o URL completo (todos os canais) do nó do Pi
~/PycharmProjects/MeshDeckWeb/.venv/bin/meshtastic --host localhost --info | grep "Complete URL"
```

- **Pelo cartão**: guarda o URL em `/meshdeck/channels.txt` e escolhe
  *Configuração → Importar URL do SD*.
- **Pela consola série**: `url https://meshtastic.org/e/#…`

A importação aplica os canais, a região, o preset, o slot e o hop limit, e guarda.
Foi testada com o URL do teu nó: dá os 8 canais, EU_868, LongFast, slot 1, hop 5.

### 4. Testar contra o nó do Pi

Com o T-Deck ligado perto do Pi:

```bash
M="$HOME/PycharmProjects/MeshDeckWeb/.venv/bin/meshtastic --host localhost"
$M --nodes | grep -i meshdeck                              # o T-Deck apareceu (NodeInfo)?
$M --sendtext "Olá T-Deck"                                 # aparece em Mensagens › # LongFast
$M --sendtext "ping" --dest '!xxxxxxxx'                    # DM (com o bot ligado responde pong)
$M --traceroute '!xxxxxxxx'                                # o T-Deck responde ao traceroute
```

No T-Deck (ou pela consola série: `send Olá Pi`, `dm !id texto`, `trace !id`):

1. *Mensagens*: escrever e Enter. No Pi/MeshDeckWeb a mensagem deve chegar.
2. *Nós*: o nó do Pi com SNR, bateria e posição.
3. *Nós → menu → Traceroute* ao nó do Pi.
4. *Automações*: ligar, e mandar `ping` do Pi por DM.
5. *Sniffer* e `/meshdeck/packets.csv`: tudo o que se ouve.

---

## Comandos

| Tecla | Acção |
|---|---|
| trackball ← → | separador anterior/seguinte (nas definições numéricas muda o valor) |
| `1`…`9` | saltar para um separador (fora da escrita) |
| trackball ↑ ↓ | escolher / deslocar |
| clique | abrir, confirmar, executar |
| Enter | enviar / confirmar |
| Backspace | apagar; com o campo vazio volta atrás |
| clique a escrever | **acentos**: `a`→`á`→`à`→`â`→`ã`, `c`→`ç`, `e`→`é`→`ê`… |

Nos *Nós*: `s` ordenar, `f` favorito, `d` DM, `t` traceroute, `n` navegar, `m` mapa,
`p` pedir posição, `i` pedir NodeInfo.
Nas *Mensagens*: ↑ escolhe uma mensagem, e um clique responde a ela (`reply_id`).
Nas *Automações*: espaço liga/desliga, `w` alterna todos/favoritos, clique edita o modelo
(com pré-visualização ao vivo). Os personalizados escrevem-se `palavra=resposta`.

Consola série (115200): `info`, `nodes`, `send [canal] texto`, `dm !id texto`,
`trace !id`, `url <URL>`, `nodeinfo`, `reboot`, `launcher`.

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
  hw/                 radio (RadioLib), gps (TinyGPSPlus), input, power, storage (SD)
  ui/                 LovyanGFX: display.h + ui.cpp (os 9 separadores)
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
- **`unit_tests`** monta uma rede simulada A — B — C (A e C não se ouvem):
  NodeInfo a 1 salto, mensagem de canal confirmada pela retransmissão de B,
  DM com ACK por B (e latência), DM falhada após 3 tentativas, traceroute ida
  e volta com SNR, bot (pong com saltos, intervalo, frase ignorada, favoritos,
  ajuda), canal privado e CLIENT_MUTE.

### Capturas de ecrã

`make -C tests/host screenshots` compila o `ui.cpp` com o LovyanGFX para Linux (sprite em memória, `tests/host/sim/`) e grava os PNG em `tests/host/sim/out/`. Com `MESHDECK_SD=pasta` (onde existe `pasta/maps/…`) o mapa usa mosaicos. Os nós, nomes e posições são inventados.

### Mapa offline (cartão SD)

O separador *Mapa* lê mosaicos de `/maps/{z}/{x}/{y}.jpg` (ou `.png`) no cartão,
256×256 em Web Mercator, como os do OpenStreetMap. Sem a pasta `/maps`, mostra o radar.
Os zooms presentes detectam-se sozinhos; ↑↓ muda o zoom e `0` volta ao automático.
Os mosaicos ficam numa cache de 6 em PSRAM.

`tools/maptiles.py` converte uma pasta de mosaicos para o estilo escuro da interface:

```bash
python3 tools/maptiles.py origem/ /media/SD/maps   # JPEG escuro; --png, --light
```

Use uma fonte que permita descarregar mosaicos em lote: a política de uso do
`tile.openstreetmap.org` proíbe-o. Boas opções são um extracto próprio com
OpenMapTiles/TileMill, ou um fornecedor com plano para uso offline. Para uma
cidade, z10–z14 cabe em poucas dezenas de MB.

### Tipos de letra

A interface usa a Inter (SIL Open Font License, `src/ui/fonts/LICENSE-Inter.txt`)
em 10, 12, 16 e 34 px com anti-aliasing. `tools/mkvlw.py` gera os cabeçalhos VLW a partir
de um TTF.

## Limitações e próximos passos

- **DMs PKI (Meshtastic ≥ 2.5)**: o MeshDeck não anuncia chave pública. Os
  outros nós mandam-lhe DMs com a PSK do canal, o que funciona. Não lê DMs PKI
  trocadas entre terceiros (aparecem no Sniffer como "PKI"). Próximo passo:
  Curve25519 + AES-CCM com o mbedtls do ESP32.
- **Administração remota** de outros nós (`ADMIN_APP`): não suportada.
- **Nós e mensagens não sobrevivem a um reinício** (estão em PSRAM). O histórico
  fica nos CSV do SD. Guardar e recarregar fica para depois.
- **Sem som e sem touchscreen** (GT911) por agora.
- Retransmissão (papel `CLIENT`) desligada por defeito (`CLIENT_MUTE`), para não
  gastar airtime enquanto não estiver validada no ar.
