# FieldDeck Coverage

[← Manual](README.md)

## What it is

A LoRa coverage mapper for **both networks, Meshtastic and MeshCore, in one app**.
As you move around with the T-Deck, it records where and how well you hear the
network, and measures whether the network hears you. It includes a **spectrum
analyser** for the 868 MHz band.

| Map | Live | Samples |
|:---:|:---:|:---:|
| ![Map](../screenshots/coverage/map.png) | ![Live](../screenshots/coverage/live.png) | ![Samples](../screenshots/coverage/samples.png) |

## What it is for

Finding out how far the network reaches and where repeaters are missing: before
installing a node on a hill, to compare antennas, or to show the coverage of an
area. At the end you can export everything to Google Earth or QGIS. The spectrum
helps you find interference and choose frequencies.

Coverage is not for chatting: use M-Powered or MeshCore for that. It uses those two
apps' settings (frequency, channels, contacts) without changing them. The one
exception: if the MeshCore app has no identity yet, Coverage creates it there, so
that both use the same one.

## First steps

1. Set up M-Powered and/or MeshCore on the same T-Deck first. Coverage uses their
   frequencies and contacts.
2. Attach the antenna and open Coverage.
3. Choose the network with `R` (or in *Settings › Network*):
   - **M-Powered** or **MeshCore**: listens only to that network;
   - **Alternate**: changes network every N seconds (60 by default), never in the
     middle of a measurement.
4. In *Settings*, choose a **target** on each network to answer the probes: an
   M-Powered node and/or a MeshCore repeater.
5. Wait for a GPS fix (green icon) and start moving.

## How it works

**Samples:** with GPS, every packet heard is a sample: position, network, who
transmitted it (the last relay, not the author of the message), SNR and RSSI. This
shows whether you **hear** the network at that spot.

**Probes:** every N metres or N seconds, the T-Deck sends a probe to the target:

- on Meshtastic, a traceroute (at most one every 30 s);
- on MeshCore, a trace to the repeater, along the known path.

If the target answers, you get the signal in **both directions**: ↓ how the T-Deck
heard it and ↑ how it heard the T-Deck. If it does not, the spot gets a red cross
on the map. `P` sends a probe now.

**Sounds:** a "tick" for each answered probe and two low tones for each unanswered
one, so you can move without watching the screen.

## Tabs

| | What it shows |
|---|---|
| **Map** | samples coloured by signal (green for 5 dB or more, then yellow, orange, and red below −10 dB). Circle = Meshtastic, square = MeshCore, ring = probe. The route of each network's last probe is drawn hop by hop with its SNR: out in bright green, back in dark green, dashed where a position is missing. `F` filters by network |
| **Live** | both networks side by side: last packet heard, last probe, replies / probes sent. Below, the airtime used in the last hour |
| **Samples** | the list of samples; OK shows the chosen one on the map |
| **Spectrum** | the spectrum analyser (below) |
| **Settings** | network, alternate, targets, distance and time between probes, sound, KML export, delete, online map (Wi-Fi and style, shared by the apps) |

## Spectrum

![Spectrum](../screenshots/coverage/spectrum.png)

The radio measures the signal level on one frequency at a time as it steps through
the span. The screen shows:

- **graph:** the last sweep (bars), the peaks (yellow) and the noise floor (grey).
  The MP and MC lines mark the frequencies of the two networks, and the EU
  sub-bands with 1 % and 10 % limits are shaded;
- **waterfall:** one line per sweep, newest at the top, coloured by the signal above
  the noise.

| Key | |
|---|---|
| OK | start or stop sweeping |
| ↑ / ↓ | ↑ detail: 2 MHz centred on the network's frequency (25 kHz steps); ↓ whole band: 863–870 MHz (100 kHz steps) |
| ← → or a tap on the graph | while sweeping, moves the frequency cursor; when stopped, changes tab |
| `M` / `C` | cursor on the M-Powered / MeshCore frequency |
| `F` | fixed mode: measures only the cursor's frequency and shows the last 12 s |
| `S` | sound in fixed mode: the stronger the signal, the faster the ticks (to find a source or aim an antenna) |
| `X` | clear the peaks |

While sweeping, both networks are paused and the T-Deck does not transmit. When you
leave the tab, it returns to the network it was on.

## Exporting the results

In the `/fielddeck/mapper/` folder on the card:

- `samples.csv`: one line per sample. It is read again at boot, so you can continue a
  survey another day;
- `cobertura.kml`: created by *Settings › Export KML*. Opens in Google Earth or QGIS.

## Troubleshooting

| | What to do |
|---|---|
| no samples appear | there are no samples without a GPS position: wait for the green icon |
| probes are never answered | check the target; on MeshCore, the repeater must be in the MeshCore app's contacts |
| `no settings (defaults)` at boot | open M-Powered or MeshCore first and set it up |
