<p align="center">
  <a href="FieldDeck-Overview.pdf"><img src="docs/images/overview-cover.png" alt="FieldDeck: the LILYGO T-Deck Plus as a field radio. Complete LoRa mesh nodes, coverage mapping, amateur radio tools and voice over LoRa. No phone needed." width="100%"></a>
</p>

<p align="center">
  <a href="FieldDeck-Overview.pdf"><b>📘 Brochure (PDF)</b></a> ·
  <a href="FieldDeck-Quick-Guide.pdf"><b>🚀 Quick guide (PDF)</b></a> ·
  <a href="docs/manual/README.md"><b>📖 User manual</b></a> ·
  <a href="docs/DEVELOPMENT.md"><b>🛠 Developer notes</b></a> ·
  <a href="docs/pt/README.md"><b>🇵🇹 Português</b></a>
</p>

# FieldDeck

**FieldDeck turns the [LILYGO T-Deck Plus](https://github.com/Xinyuan-LilyGO/T-Deck) into a standalone field radio.**
It is a set of five firmwares for the T-Deck's own LoRa radio, GPS, keyboard and
trackball. You don't need a phone or a computer to use them.

![The five FieldDeck boot screens](docs/images/five-apps.jpg)

| App | What it does | Manual |
|---|---|---|
| 🟢 **FieldDeck M-Powered** | A complete node for Meshtastic networks: channels, encrypted direct messages, map, traceroute, metrics, bot | [m-powered.md](docs/manual/m-powered.md) |
| 🔵 **FieldDeck for MeshCore** | A complete MeshCore client: contacts, repeaters, rooms, #hashtag channels | [meshcore.md](docs/manual/meshcore.md) |
| 🟠 **FieldDeck Coverage** | Maps how far both networks reach, with two-way probes and KML export | [coverage.md](docs/manual/coverage.md) |
| 🟣 **FieldDeck Radio** | Amateur radio tools: satellites with Doppler, ADIF log, repeaters, DX cluster, CW | [radio.md](docs/manual/radio.md) |
| 🔴 **FieldDeck Voice** *(prototype)* | Encrypted voice messages over LoRa, with position and an emergency mode | [voice.md](docs/manual/voice.md) |

All five share the same interface and the same SD card. With the
[Launcher](https://github.com/bmorcelli/Launcher) you can switch between them
without a cable. Each app keeps its own settings and data.

> [!NOTE]
> **Status: beta 0.3.1.** Some features may be missing, and not every situation
> has been tested on the device yet. Voice is a prototype. The screenshots come
> from the real interface code running in a simulator with made-up data.

## Highlights

### 🟢 Real conversations on a real keyboard

| Messages | Encrypted direct message | Nodes |
|:---:|:---:|:---:|
| ![Messages](docs/screenshots/m-powered/messages.png) | ![Direct message](docs/screenshots/m-powered/direct-message-pki.png) | ![Nodes](docs/screenshots/m-powered/nodes.png) |

- Channels, direct messages, replies and emoji, with the delivery status of every message.
- End-to-end encrypted direct messages (PKI), compatible with Meshtastic 2.5 and later.
- A long press locks the T-Deck in your pocket. Only a direct message wakes the screen.
- The official Meshtastic or MeshCore phone app can connect over Bluetooth *at the same time*.

### 🗺 Maps that stay on the card

| Route on the map | Navigation | Traceroute |
|:---:|:---:|:---:|
| ![Map with a route](docs/screenshots/m-powered/map-route.png) | ![Navigation](docs/screenshots/m-powered/navigation.png) | ![Traceroute](docs/screenshots/m-powered/traceroute.png) |

- OpenStreetMap over Wi-Fi. Whatever you look at is saved on the SD card for use with no network.
- Traceroutes are drawn hop by hop, out and back, with the SNR of each hop.
- Compass, distance and bearing to any node with a position.

### 📊 The mesh seen from the inside

| Metrics | Spectrum | Sniffer |
|:---:|:---:|:---:|
| ![Metrics](docs/screenshots/m-powered/metrics-overview.png) | ![Spectrum](docs/screenshots/m-powered/spectrum.png) | ![Sniffer](docs/screenshots/m-powered/sniffer.png) |

- Eight metrics pages: channel use, airtime, signal, traffic, reliability, latency, range and batteries.
- A spectrum analyser with a waterfall, using the SX1262 itself.
- A sniffer for every packet heard, and a bot that answers other nodes.

### 🔵 MeshCore: repeaters, rooms and learned routes

| Contacts | Channels heard on the air | Repeater status |
|:---:|:---:|:---:|
| ![Contacts](docs/screenshots/meshcore/contacts.png) | ![Channels](docs/screenshots/meshcore/channels.png) | ![Repeater](docs/screenshots/meshcore/repeater-status.png) |

- Built on the official MeshCore library, so its packets match those of other MeshCore nodes.
- Log in to repeaters, open rooms and discover channels from what is heard on the air.

### 🟠 Coverage: measure where the mesh reaches

| Samples on the map | Both networks live | Spectrum |
|:---:|:---:|:---:|
| ![Coverage map](docs/screenshots/coverage/map.png) | ![Live](docs/screenshots/coverage/live.png) | ![Spectrum](docs/screenshots/coverage/spectrum.png) |

- Every packet heard becomes a GPS sample. Probes measure the signal **in both directions**.
- Covers Meshtastic, MeshCore, or both by turns. Exports to Google Earth and QGIS.

### 🟣 Radio: amateur radio tools in your pocket

| Satellite pass | Sun, Moon, propagation | QSO log |
|:---:|:---:|:---:|
| ![Satellite pass](docs/screenshots/radio/satellite-pass.png) | ![Sun and Moon](docs/screenshots/radio/sun-moon.png) | ![Log](docs/screenshots/radio/log.png) |

- Satellite passes with Doppler-corrected frequencies.
- An ADIF log with QRZ upload and Cabrillo for contests.
- Portuguese repeaters by distance, DX cluster, CW trainer, and antenna and coax calculators.

### 🔴 Voice: voice messages over LoRa

| Recording | Messages | Emergency |
|:---:|:---:|:---:|
| ![Recording](docs/screenshots/voice/recording.png) | ![Voice messages](docs/screenshots/voice/messages.png) | ![Emergency](docs/screenshots/voice/emergency.png) |

- Hold the trackball, speak, let go. Codec2 voice, encrypted with AES-256-CCM.
- Receivers confirm what they heard and ask once for missing packets.
- Emergency mode repeats a short message with your current position.

### ⚖️ Duty cycle enforced by the radio

In Europe, the radio driver itself refuses any packet over the legal airtime
limit. All the apps share one count, which survives power-off and switching apps.
See [Duty cycle](#duty-cycle).

## Install

**You need** a T-Deck Plus, a microSD card (up to 32 GB, FAT32) and the LoRa antenna.

> [!WARNING]
> **Attach the LoRa antenna before you switch the T-Deck on.** Transmitting
> without an antenna can damage the radio.

### With the Launcher (recommended)

1. Install the [Launcher](https://github.com/bmorcelli/Launcher) on the T-Deck.
2. Get the `.bin` files from [Releases](../../releases), when available, or [build them](#build-from-source).
3. Copy them to the SD card. In the Launcher, choose *SD*, then the app.

To change app, use *Settings › Back to Launcher*.

### Over USB, one app only

```bash
pio run -e tdeck -t upload
```

This replaces the Launcher, if you have it.

### Language

The apps start in English and also speak Portuguese. To switch, open **Settings**
(the last tab) in each app and set **System › Language** to *Português*. In
M-Powered and MeshCore, finish with **Actions › Save & apply**. Updating an app
keeps the language you already had.

The [Quick guide](FieldDeck-Quick-Guide.pdf) takes you from there.

## Build from source

You need [PlatformIO](https://platformio.org).

```bash
git clone <this repository>
cd FieldDeck
pio run -e tdeck            # or any environment below
```

| App | Environment | File for the Launcher |
|---|---|---|
| M-Powered | `tdeck` | `dist/FieldDeck-TDeck.bin` |
| MeshCore | `tdeck-meshcore` | `dist/FieldDeck-MeshCore-TDeck.bin` |
| Coverage | `tdeck-mapper` | `dist/FieldDeck-Cobertura-TDeck.bin` |
| Radio | `tdeck-radio` | `dist/FieldDeck-Radio-TDeck.bin` |
| Voice | `tdeck-voice` | `dist/FieldDeck-Voz-TDeck.bin` |

Each build also writes a `-full.bin` image, to flash at address `0x0`.

The protocol and app logic also build and run on Linux, with no hardware:

```bash
make -C tests/host test
```

Architecture, tests, protocols and the simulator are in the
[developer notes](docs/DEVELOPMENT.md). The source comments are in Portuguese.

## Documentation

| | English | Português |
|---|---|---|
| Brochure | [FieldDeck-Overview.pdf](FieldDeck-Overview.pdf) | [FieldDeck-apresentacao.pdf](docs/pt/FieldDeck-apresentacao.pdf) |
| Quick guide | [FieldDeck-Quick-Guide.pdf](FieldDeck-Quick-Guide.pdf) | [FieldDeck-guia-rapido.pdf](docs/pt/FieldDeck-guia-rapido.pdf) |
| User manual | [docs/manual](docs/manual/README.md) | [docs/pt/manual](docs/pt/manual/README.md) |
| Technical notes | [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md) | [docs/pt/README.md](docs/pt/README.md) |

## Duty cycle

You are responsible for following the radio rules of your country. In Europe
(ETSI EN 300 220) the apps limit airtime and power to what each sub-band allows,
for example 10 % per hour and 500 mW in 869.4–869.65 MHz.

- The limit is checked in the radio driver, below every app. No setting bypasses it.
- All the apps share one count over a sliding hour. It is kept in flash, so
  switching off, restarting or changing app does not clear it.
- The hour slides: it does not reset on the hour. Each transmission stops counting 60 minutes
  after it was sent, so airtime comes back little by little.
- M-Powered and MeshCore (*Metrics*), Coverage (*Live*) and Voice show the airtime used, the
  limit and when the next part frees up.
- When the limit runs out, `DUTY` appears in the top bar and sending waits.
- The amateur radio profile in Voice has no airtime limit. It needs a licence,
  sends unencrypted and puts the callsign in every packet.

## Feedback

Suggestions and problems: open an issue, or write to ct7bra.radio@gmail.com.
Say which app and version you use (shown on the boot screen) and what happened.

## Licence

FieldDeck is free software under the [GNU General Public License v3.0](LICENSE).
You may use, study, change and share it. If you distribute it, changed or not,
the source code must go with it under the same licence.

Third-party parts keep their own licences, listed below. The M-Powered logo and
the other trademarks are not covered by the GPL.

## Credits and legal notice

FieldDeck is an independent, unofficial project by CT7BRA. It is not affiliated
with or endorsed by Meshtastic, MeshCore or any other technology or service it uses.

- **Meshtastic®** is a registered trademark of Meshtastic LLC. FieldDeck
  M-Powered is a from-scratch implementation compatible with the protocol and
  contains no Meshtastic code. The "M-Powered" logo marks compatible projects
  and does not imply endorsement.
- **[MeshCore](https://github.com/meshcore-dev/MeshCore)** is free software (MIT,
  © Scott Powell / rippleradios.com). A copy of its core is in `lib/MeshCore`,
  with its licence.
- **Codec2** (© David Rowe and contributors, LGPL 2.1) is used by Voice through
  [sh123/esp32_codec2](https://github.com/sh123/esp32_codec2_arduino), which ships
  a GPL 3 licence file.
- **Libraries:** RadioLib, LovyanGFX, TinyGPSPlus, NimBLE-Arduino, Crypto, base64,
  [Sgp4](https://github.com/Hopperpop/Sgp4-Library), Ed25519 (Orson Peters) and the
  Espressif ES7210 driver, each under its own licence.
- **Graphics:** [Inter](src/ui/fonts/LICENSE-Inter.txt) (SIL OFL) and
  [Twemoji](src/ui/LICENSE-Twemoji.txt) (CC-BY 4.0).
- **Data:** © OpenStreetMap contributors (ODbL), [CelesTrak](https://celestrak.org),
  [REP](https://www.repetidores.rep.pt) and [hamqsl.com](https://www.hamqsl.com).

No warranty: use at your own risk.
