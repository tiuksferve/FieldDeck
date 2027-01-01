# Developer notes

[← FieldDeck](../README.md) · [User manual](manual/README.md)

How FieldDeck is built, tested and put together. The source comments, test output
and some file names are in Portuguese.

- [One firmware per app](#one-firmware-per-app)
- [Flashing and first boot](#flashing-and-first-boot)
- [Serial console](#serial-console)
- [Architecture](#architecture)
- [Tests](#tests) · [Screenshots and layout check](#screenshots-and-layout-check)
- [Storage](#storage)
- [Duty cycle enforcement](#duty-cycle-enforcement)
- [Phone app over Bluetooth](#phone-app-over-bluetooth)
- [Maps](#maps) · [Offline tile packs](#offline-tile-packs)
- App notes: [M-Powered](#m-powered) · [MeshCore](#meshcore) · [Coverage and spectrum](#coverage-and-spectrum) · [Radio](#radio) · [Voice](#voice)
- [Fonts and emoji](#fonts-and-emoji)
- [Known limitations](#known-limitations)

## One firmware per app

The five apps share the hardware layer, the interface kit and the SD card, but each
is its own PlatformIO environment and its own binary:

| App | Environment | Main code |
|---|---|---|
| M-Powered | `tdeck` | `src/main.cpp`, `src/mesh/`, `src/app/`, `src/ui/ui.cpp` |
| MeshCore | `tdeck-meshcore` | `src/mc/`, `lib/MeshCore` |
| Coverage | `tdeck-mapper` | `src/mapper/` and both stacks |
| Radio | `tdeck-radio` | `src/ham/` |
| Voice | `tdeck-voice` | `src/voice/`, `lib/es7210` |

`tdeck-voice-mic` is Voice plus a raw microphone recording, for diagnosis.

After each build, `scripts/dist.py` writes two files to `dist/`:

- `<name>.bin`: for the [Launcher](https://github.com/bmorcelli/Launcher);
- `<name>-full.bin`: a full image to flash at `0x0`.

The Launcher is not an app system with an SDK. It stores complete `.bin` firmwares
and writes the chosen one to the app partition, so any normal ESP32-S3 firmware
works. FieldDeck keeps its settings in NVS and its records on the SD card. It uses
no SPIFFS/LittleFS partition, so it does not clash with the Launcher's partitions.

## Flashing and first boot

Attach the LoRa antenna first: M-Powered transmits its NodeInfo 30 s after boot.

```bash
pio run -e tdeck -t upload
pio device monitor -e tdeck      # serial console, 115200
```

If the port does not appear, enter download mode: **hold the trackball** (GPIO 0/BOOT)
while you switch on or press reset. Without PlatformIO, flash
`dist/FieldDeck-TDeck-full.bin` at `0x0` with esptool or a web flasher.

The boot screen prints one line per component:

| Line | Expected | If it fails |
|---|---|---|
| node ID | `!xxxxxxxx`, the last 4 bytes of the MAC, as in Meshtastic | – |
| `Keyboard OK` | the keyboard's ESP32-C3 on I2C 0x55 | switch off and on; the C3 is slow to start |
| `SD card OK` | creates the app's folder in `/fielddeck/` | format as FAT32 |
| `LoRa 869.525 MHz EU_868 LongFast` | SX1262 receiving | `LoRa ERROR <code>`: see the RadioLib codes |

Where to adjust the hardware:

- **Screen inverted or wrong colours**: `src/ui/display.h` (`invert`, `rgb_order`) and
  `tft.setRotation(1)` in `src/ui/ui.cpp`.
- **Trackball too sensitive or not enough**: `STEP` in `src/hw/input.cpp`.
- **Touch rotated or mirrored**: `src/hw/touch.cpp`. The `touch` console command prints
  the raw coordinates of the last touch.
- **Brightness**: the T-Deck uses a pulse-driven controller (16 levels), in `backlightSet()`.
- **GPS**: tries 38400, 9600, then 115200 baud until it sees valid NMEA.
- **Battery**: 1:2 divider on GPIO 4. Above 4.25 V it assumes USB power.

### Testing against another Meshtastic node

With a `meshtasticd` node and the official command line on a computer:

```bash
meshtastic --host localhost --nodes | grep -i fielddeck
meshtastic --host localhost --sendtext "Hello T-Deck"
meshtastic --host localhost --sendtext "ping" --dest '!xxxxxxxx'
meshtastic --host localhost --traceroute '!xxxxxxxx'
```

To copy its channels, take the "Complete URL" printed by `meshtastic --info` and
import it from the SD card or the console (`url <URL>`). That URL contains your
channel keys: do not publish it.

## Serial console

115200 baud. Every app has `info`, `beep`, `reboot` and `launcher`.

| App | Other commands |
|---|---|
| M-Powered | `nodes`, `send [channel] text`, `dm !id text`, `trace !id`, `url <URL>`, `nodeinfo`, `save`, `touch` |
| MeshCore | `contacts`, `send [channel] text`, `dm <8 hex> text`, `advert`, `save`, `touch` |
| Coverage | `mode mt\|mc\|alt`, `probe`, `export`, `touch` |
| Radio | `tle`, `rpt`, `solar`, `ntp`, `qrz`, `cw <text>` |

## Architecture

```
src/
  main.cpp            M-Powered: boot, wiring, serial console, time zone
  board.h             T-Deck pins
  mesh/pb.h           minimal protobuf (no nanopb)
  mesh/meshproto.*    16-byte header, AES-CTR, channel hash, regions/presets, frequency,
                      airtime, Data/User/Position/Telemetry/Routing/…, channel URLs
  mesh/router.*       the node: dedupe, ACKs, retries, traceroute, managed flooding,
                      periodic broadcasts, duty cycle, packet log
  mesh/pki.*          encrypted direct messages
  mesh/phoneapi.*     the Meshtastic phone app: ToRadio/FromRadio, config, admin
  app/nodedb.*        nodes heard, and their direct signal over the last hour
  app/messages.*      conversations, unread, states
  app/metrics.*       ChU, airtime, histograms, latency, links
  app/automations.*   the bot
  app/config.*        settings (NVS) and channel import
  app/persist.*       state file format and age correction
  app/spectrum.*      spectrum: sweep, peaks, floor, waterfall, fixed mode, indicators
  app/airledger.h     airtime ledger of the last hour
  app/etsi.h          European sub-bands: duty cycle and power
  app/appinfo.h       each app's NVS namespace, SD folder and version
  hw/                 radio (RadioLib), airguard, gps, input, touch (GT911), power, clock,
                      storage (SD), ble (NimBLE), sound (I2S → MAX98357A), net, tilenet
  ui/kit.h            shared interface parts (palette, cards, map, compass, bubbles)
  ui/                 display.h, gesture.h, bootanim.h, specview.h (spectrum screen),
                      ui.cpp (the 10 M-Powered tabs)
  mc/                 MeshCore: boot, node (BaseChatMesh), settings, companion, 10 tabs
  mapper/             Coverage: samples, CSV and KML, NetPort per network, engine, 5 tabs
  ham/                Radio: satellites, log, repeaters, DX cluster, Sun/Moon, CW, 8 tabs
  voice/              Voice: packets (vproto), engine, audio, settings, 5 tabs
lib/                  bundled libraries (see lib/README.md)
tests/host/           tests and simulator on Linux
tools/                maps, fonts, emoji and logo generators
```

The logic in `mesh/` and `app/` is portable and never touches the hardware. The radio
comes in through `RadioIface` and the clock through `platform.h`, so it builds and
runs on Linux.

## Tests

```bash
make -C tests/host test
```

Build the firmwares once first: the tests use libraries that PlatformIO downloads
(SGP4 for Radio, Codec2 for Voice, LovyanGFX for the simulator).

| Test | What it checks |
|---|---|
| `test_interop.py` | C++ packets are **byte-for-byte equal** to the official `meshtastic` library and `cryptography` (AES-CTR): channel hash, frequencies, every decoded type, wrong keys, channel URLs |
| `unit_tests` | a simulated network A–B–C where A and C cannot hear each other: NodeInfo, confirmations, DM with ACK and failure after 3 tries, traceroute, bot, private channel, PKI, persistence |
| `gesture_tests` | taps, double taps, long presses, drags and pinches from simulated readings |
| `mc_tests` | a simulated network running the official MeshCore code on every node (T-Deck, repeater, room server, clients): adverts, learned paths, channels, login, rooms, restarts |
| `mapper_tests` | both stacks in one program: samples, two-way probes, unanswered probes, alternating, CSV, KML, spectrum |
| `test_phoneapi.py` | the official `meshtastic` Python library connected to the node as if it were the phone app |
| `test_companion.py` | the same with the official `meshcore` library. Needs `pip install meshcore` in the Python given by `MCPY=…`; skipped without it |
| `ham_tests` | compared with PyEphem: Sun (~0.003°), Moon (~0.01°), rise and set (~5 s), satellites (~0.001°, passes ~1 s). Also locator, ADIF, Cabrillo, repeaters, CW, spots and calculators |
| `voice_tests` | the real Codec2: packing, airtime against the Semtech calculator, tampered packets, loss, resends, busy channel, duty cycle, position |

### Screenshots and layout check

The simulator compiles the real interface with LovyanGFX for Linux and writes PNGs. Nodes,
names and positions are made up.

```bash
export FIELDDECK_LANG_EN=1           # English (Portuguese without it)
export FIELDDECK_SD=/path/to/card    # optional: a folder with maps/{z}/{x}/{y}
export FIELDDECK_FULL_DAY=1          # optional: 24 h of made-up traffic in the M-Powered metrics
make -C tests/host screenshots       # M-Powered → tests/host/sim/out/
make -C tests/host screenshots-mc    # MeshCore  → out-mc/
make -C tests/host screenshots-map   # Coverage  → out-map/
make -C tests/host screenshots-radio # Radio     → out-radio/
make -C tests/host screenshots-voice # Voice     → out-voice/
make -C tests/host layout-check      # fails if any text is cut off, in both languages
```

The images in [`docs/screenshots`](screenshots) come from there.

## Storage

Each app has its own NVS namespace and SD folder (`src/app/appinfo.h`):

| App | NVS | SD card |
|---|---|---|
| M-Powered | `fd-meshtastic` | `/fielddeck/meshtastic/` |
| MeshCore | `fd-meshcore` | `/fielddeck/meshcore/` |
| Coverage | `fd-mapper` | `/fielddeck/mapper/` |
| Radio | `fd-radio` | `/fielddeck/radio/` |
| Voice | `fd-voice` | `/fielddeck/voz/` |
| *shared* | `fd-shared` (Wi-Fi, map style) | `/maps/`, `/maps/osm/` |

NVS is only 20 KB, shared by every app, and one page is always kept in reserve. M-Powered
settings are packed (`src/app/nvspack.h`); free space and the old MeshDeck namespaces are in
`src/hw/nvsroom.h`. Large, rarely used buffers go to PSRAM with `psram::cold` (`src/app/psram.h`),
leaving internal RAM for Bluetooth, Wi-Fi and TLS.

Coverage also **reads** the settings of M-Powered and MeshCore, and the MeshCore contacts.
Its only write there is a MeshCore identity, if none exists yet.

**State on the card.** M-Powered saves `nodes.bin` every 5 min if there were packets, and
`messages.bin` 5 s after each change. MeshCore does the same with `contacts.bin`, `heard.bin`
and `messages.bin`. Everything is also saved on restart, on return to the Launcher and with
`save`. When it is restored:

- **ages stay correct.** The time spent switched off is only known with a trusted clock (GPS or
  phone). If there is none at boot, ages are corrected when it arrives;
- **unfinished work does not resume:** a queued message, or a DM waiting for its ACK, becomes
  failed;
- **no duplicates:** a known message that arrives again is ignored;
- **files from another version** are ignored, never read as garbage.

`hw/clock.*` tracks the trusted time because MeshCore, without GPS, sets the clock to the build
date, and that clock survives a restart and a change of app.

## Duty cycle enforcement

Each app applies its own rules, and below them the radio (`src/hw/airguard.*`,
`src/app/airledger.h`) refuses any packet over the limit of the last hour. The stricter of the
app's limit and the frequency's ETSI sub-band applies. Only Voice's amateur profile skips the
band limit. **Every transmission must go through `LoRaRadio::transmit`.**

- All the apps share one count, even across sub-bands. It can overcount, never undercount.
- It is kept in NVS: written as soon as 3 s are pending, otherwise at most once a minute, and
  before a restart. A power cut loses about 3 s at most.
- With a trusted clock, the time spent switched off is deducted. Without one, stored usage counts
  as recent, and it ages with uptime. While the ledger is not empty it is rewritten every
  5 minutes, so that age survives restarts without a clock.
- `LoRaRadio::airInfo` fills an `AirInfo` (used, limit, per minute, when it frees up) for the
  screens; `kit.h` draws it (`airCardFull`, `airStrip`).
- `airguard_tests` covers power cuts and restarts, with and without a clock.

Limits per app:

- **M-Powered:** from the region, e.g. EU_868 at 10 % per hour. It listens before transmitting
  (CAD), respects the region's power limit, queues messages and drops relays when the limit runs
  out.
- **MeshCore:** from the channel's ETSI sub-band (the MeshCore core alone would allow up to 50 %).
  Power is capped too: 27 dBm in 869.4–869.65 MHz, 14 dBm in most of the others. Outside the
  European bands, local rules apply.
- **Coverage:** the same limits as the apps above, per network.
- **Voice:** from the profile's sub-band. It only starts with room for 2 s and stops at the limit.
- **Radio:** does not transmit on LoRa.

## Phone app over Bluetooth

M-Powered and MeshCore can connect to the official phone app **while the T-Deck keeps working**.
The app is one more client of the same node.

| App | Protocol | Bluetooth name |
|---|---|---|
| Meshtastic (Android/iOS) | PhoneAPI (ToRadio/FromRadio), as in firmware 2.7 | `FieldDeck_xxxx` |
| MeshCore (Android/iOS) | Companion (`companion_radio` frames, version 14) | `MeshCore-<node name>` |

Bluetooth is off by default, and does not even start when off. Pairing uses a random 6-digit PIN
created on first boot, over LE Secure Connections, one phone at a time. *Change PIN* also forgets
paired phones.

- **Meshtastic app:** nodes, channel and direct messages, traceroute, position, owner, channels, and
  the LoRa, device and position settings. Modules appear disabled.
- **MeshCore app:** contacts, direct messages, channels, rooms, login and repeater status, telemetry,
  path discovery, trace, name, position, radio and power. The private key never leaves the T-Deck.

`phone_sim` and `mc_phone_sim` serve the same code over TCP, for testing without a phone.

## Maps

The map uses 256 × 256 Web Mercator tiles, in this order:

1. `/maps/osm/{z}/{x}/{y}.png`: the **online map** cache. What is missing on screen is downloaded
   from `tile.openstreetmap.org` and stays on the card.
2. `/maps/{z}/{x}/{y}.jpg` or `.png`: a pack prepared beforehand.
3. Neither: a radar with distance rings.

- The card keeps the original tile and the style is applied on the T-Deck, so changing style
  downloads nothing.
- Downloads run in a separate task (core 0) that **never touches the card**. The card shares the SPI
  bus with the LoRa radio and the screen, so the main loop does the writing.
- Wi-Fi turns on with the first missing tile and off 90 s after the last. It retries a minute after
  losing the network, and 30 s after a server error.
- Zoom goes from 1 to 18 with the online map (auto zoom stops at 16). Six tiles are cached in PSRAM.

**OpenStreetMap's [tile policy](https://operations.osmfoundation.org/policies/tiles):** FieldDeck uses
its own User-Agent with no personal data, requests only what someone is looking at, never whole areas,
and does not ask again for what is on the card. The attribution always shows on the map. To refresh the
map, delete `/maps/osm`.

### Offline tile packs

`tools/vecmap.py` draws tiles in the dark style from a [Protomaps](https://docs.protomaps.com/basemaps/downloads)
vector extract (OSM data, ODbL). For example, Europe to z7 and Portugal to z14:

```bash
pip install pmtiles mapbox-vector-tile pillow   # and the pmtiles binary (go-pmtiles)
B=https://build.protomaps.com/YYYYMMDD.pmtiles
pmtiles extract $B europe.pmtiles   --bbox=-25,34,45,72        --maxzoom=7
pmtiles extract $B portugal.pmtiles --bbox=-9.6,36.9,-6.1,42.2 --maxzoom=14
python3 tools/vecmap.py europe.pmtiles   maps --minzoom 1 --maxzoom 7
python3 tools/vecmap.py portugal.pmtiles maps --minzoom 8 --maxzoom 14
# copy maps/ to /maps on the card
```

`tools/maptiles.py` converts a folder of existing tiles to the dark style:

```bash
python3 tools/maptiles.py source/ /media/SD/maps   # dark JPEG; --png, --light
```

The source must allow bulk downloads; `tile.openstreetmap.org` does not. For one city, z10–z14 takes a
few tens of MB.

## M-Powered

Inspired by [MeshDeckWeb](https://github.com/tiuksferve/MeshDeckWeb), a web interface for a Meshtastic
node. There, `meshtasticd` does the work; here, the T-Deck **is** the node.

**PKI direct messages** (`src/mesh/pki.*`): X25519 with the arithmetic in `lib/ed25519`, SHA-256 and
AES-256-CCM from mbedtls. The nonce and format match the firmware's `CryptoEngine` (the official test
vectors are in the tests). As in firmware 2.7:

- DMs need the recipient's key; otherwise they fail with error 39 and NodeInfo is requested;
- a NAK 35/6 is sent when decryption fails, and NodeInfo on receiving a NAK 35;
- a newly announced key does not replace the stored one ("key changed!");
- there is no PKI in licensed amateur mode.

The private key is in NVS (`pki`), apart from the settings.

The default role is `CLIENT_MUTE`, so the T-Deck does not relay other nodes' packets.

## MeshCore

Uses the official library (`lib/MeshCore`), so encryption, packets, ACKs and paths match other nodes.
The Ed25519 identity is created on first boot and kept in NVS. Without GPS, the clock starts at the
build time and adopts the most recent time in the adverts heard.

Channels heard on the air are matched by their 1-byte hash and named only when a candidate name decrypts
the packet: configured channels, Public, a list of common `#hashtags` and
`/fielddeck/meshcore/hashtags.txt`.

## Coverage and spectrum

The T-Deck has one radio, so Coverage runs both stacks and switches between them, never in the middle of
a probe. Each stack only transmits with the radio on its own frequency. Meshtastic probes are traceroutes
(at most one every 30 s); MeshCore probes are traces along the known path. Coverage keeps no messages and
sends no MeshCore adverts.

**Spectrum.** The SX1262 measures the instantaneous RSSI on one frequency at a time. The whole band is
863–870 MHz in 100 kHz steps: a sweep takes about 0.2 s (71 frequencies × ~2 ms). The detail span is 2 MHz
around the network in 25 kHz steps. Outside the EU, the spans centre on the networks' frequencies. While
sweeping, `LoRaRadio` refuses to transmit and `channelBusy()` stays true, so sending waits in the queue.
M-Powered and MeshCore use the same screen (`src/ui/specview.h`) with the channel indicators added.

## Radio

- **Sources:** TLE from [CelesTrak](https://celestrak.org) (*amateur* group); repeaters from
  [repetidores.rep.pt](https://www.repetidores.rep.pt) (REP; data courtesy of RepeaterBook); propagation from
  [hamqsl.com](https://www.hamqsl.com) (N0NBH). The lists are not in this repository: the T-Deck downloads them.
- **SGP4/SDP4:** [hopperpop/Sgp4](https://github.com/Hopperpop/Sgp4-Library) (MIT, Vallado's code).
- **QRZ:** the API key stays in NVS. Uploads use HTTPS with the certificate verified (ISRG Root X1/X2,
  `src/hw/net_roots.h`); public downloads do not verify it. Up to 50 QSOs at a time, marked in the ADIF as
  `QRZCOM_QSO_UPLOAD_STATUS`.
- **Log:** ADIF 3.1.4, written at once. Contests export Cabrillo 3.0.
- There is no CAT: the app does not control any radio. The satellite frequency table is the one built into
  this version; `satelites.csv` on the card replaces it.

## Voice

**Audio.** ES7210 microphone (I2C 0x40, I2S1 at 16 kHz) → half-band filter to 8 kHz → Codec2 in a task on
core 0. Playback decodes in another task, interpolates to 16 kHz and goes out through the MAX98357A (I2S0).
Modes: 3200, 2400, 1600, 1300, 1200 (default) and 700C bit/s.

**Packets** (`src/voice/vproto.*`, version 2). A 15-byte header (sender, stream, first frame, key hash, step)
and the frames packed bit by bit. Sync word 0x56 (not Meshtastic, MeshCore or LoRaWAN). Recorded messages use
full, **interleaved** packets: with P packets, packet k carries frames k, k+P, k+2P… A lost packet becomes
40 ms gaps across the message instead of a 1.5 s hole, for ~11 % more airtime. Version 1 packets (14-byte
header) can still be read.

**Sending** (`src/voice/engine.*`). Recorded by default: nothing is sent until you let go. Between packets there
is a pause at least as long as the packet (250 ms to 2.5 s, plus up to 200 ms at random), and the channel is
checked for up to 4 s before each one. The channel is then at most ~50 % busy. Live mode sends a packet per
second if it takes less airtime than the speech it carries, with a 35 % margin.

**Confirmations.** 0.3–3 s after a message, each receiver sends a control packet (mode 0xFF) with the message it
refers to, the SNR and up to 64 missing packets. It does not ask again for what another receiver already
requested. The speaker gathers requests for 1.5 s and resends once, up to 15 s after the last packet. A resend
is **byte-for-byte the same packet**: the nonce repeats with the same content, which reveals nothing in CCM.

**Encryption.** AES-256-CCM with a 4-byte tag and an authenticated header. Key = PBKDF2-HMAC-SHA256 (4096
rounds) of the passphrase. The nonce is sender · stream · frame · step · version, and must never repeat with
different content. Amateur mode has no encryption and the callsign goes in every packet.

**Position** (optional, off by default). 11 bytes inside the encrypted part: latitude and longitude (i32,
1e-7°), altitude (i16, m) and age of the fix (u8, s). Only sent if the fix is under 2 min old.

**Emergency.** Each repetition is the same voice with a new message number and the current position. To
listeners it is a normal message; the protocol does not change.

**Airtime per profile**, for recorded speech at 1200 bit/s and SF7:

| Profile | Channel | Limit | Speech |
|---|---|---|---|
| Europe 869.525 MHz | 250 kHz, up to 500 mW | 10 %/h (360 s) | ~42 min per hour |
| Europe 868.3 MHz | 250 kHz, 25 mW | 1 %/h (36 s) | ~4 min per hour |
| Amateur 70 cm | 433.650 MHz, 125 kHz (433 MHz T-Deck) | none | – |
| Custom | your choice | the ETSI sub-band's | – |

Tried on a real T-Deck at 2400 bit/s and SF7.

## Fonts and emoji

- [Inter](../src/ui/fonts/LICENSE-Inter.txt) (SIL OFL) at 10, 12, 16 and 34 px with anti-aliasing.
  `tools/mkvlw.py` generates the VLW headers from a TTF.
- [Twemoji](https://github.com/jdecked/twemoji) ([CC-BY 4.0](../src/ui/LICENSE-Twemoji.txt)): 1698 images of
  14 px, generated by `tools/mkemoji.py`. Skin tones and ZWJ sequences show the base emoji.
- The M-Powered logo is the official image (github.com/meshtastic/design), only reduced by `tools/mklogo.py`.

## Known limitations

- **Remote administration** of other Meshtastic nodes (`ADMIN_APP`) is not supported.
- **Without an SD card nothing persists**: nodes and messages stay in PSRAM only.
- Writing to the card blocks the main loop for about 0.1–0.3 s. A packet arriving at that moment may be lost.
- Voice is half duplex and has no routing: it only reaches T-Decks in direct range. Missing packets are resent
  once. Apart from favourites, messages are not reloaded from the card at boot.
- In the 869.525 MHz Voice profile, speech shares the channel with the European Meshtastic network.
- The IARU band plan in Radio is a summary.
