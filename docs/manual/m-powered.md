# FieldDeck M-Powered

[← Manual](README.md)

## What it is

A complete [Meshtastic](https://meshtastic.org)-compatible node on the T-Deck. It
uses the device's own LoRa radio and GPS and talks to any other Meshtastic node:
channels with keys, direct messages with confirmation, position, telemetry and
traceroute.

| Nodes | Messages | Map |
|:---:|:---:|:---:|
| ![Nodes](../screenshots/m-powered/nodes.png) | ![Messages](../screenshots/m-powered/messages.png) | ![Map](../screenshots/m-powered/map-route.png) |

## What it is for

Chatting and following the network **without a phone**: in the field, on a hike
or in an emergency. It shows who is nearby, how far away and how strong, and
helps you understand how the network behaves. If you like, the Meshtastic phone
app can connect to the T-Deck over Bluetooth at the same time.

## First steps

1. Attach the antenna and switch the T-Deck on. Wait for the boot animation.
2. In **Settings › User**, enter the node's long name and short name.
3. In **Settings › LoRa**, check the region (EU_868 in Europe) and the preset.
   They must match your network (usually LongFast).
4. Add your network's channels (see [below](#adding-channels-without-typing-keys)).
5. Finish with **Settings › Save & apply**.
6. Take the T-Deck outdoors until the GPS gets a fix: the icon turns green.

After 30 seconds the T-Deck announces itself to the network. Neighbours start to
appear in **Nodes**.

## Tabs

| | What it shows |
|---|---|
| **Nodes** | every node heard, as cards, two per row: name, signal (SNR), hops, battery and when it was last heard (distance and model are in the details) |
| **Messages** | the channels (0 to 7) and the direct conversations |
| **Map** | the nodes on the map (online over Wi-Fi and saved on the card, or a radar), with the last traceroute and the links between neighbours |
| **Navigation** | compass, distance and bearing to a chosen node, and the GPS status |
| **Traceroute** | the path to a node and back, with the signal at each hop. `M` shows it on the map |
| **Metrics** | eight pages: channel use, airtime (10 % limit), signal quality, traffic, reliability, range and battery |
| **Automations** | a "bot" that answers commands sent by other nodes |
| **Sniffer** | every packet heard, even those it cannot decrypt |
| **Spectrum** | the 868 MHz band, with the noise and how busy the network's channel is (below) |
| **Settings** | user, LoRa (with MQTT), channels, position, sound, Bluetooth, security (PKI), map, system, actions |

## Spectrum

![Spectrum](../screenshots/m-powered/spectrum.png)

The **Spectrum** tab shows the 868 MHz band: who is transmitting, where the noise
is and how the network's channel is doing. The radio measures the signal level on
one frequency at a time as it steps through the span.

- **graph:** the last sweep (bars), the peaks (yellow) and the noise floor (grey).
  The MP line marks the network's frequency, and the mark below it the width of
  the channel. The EU sub-bands with 1 % and 10 % limits are shaded;
- **waterfall:** one line per sweep, newest at the top, coloured by the signal
  above the noise;
- **channel indicators** (below the waterfall):

| Indicator | What it tells you |
|---|---|
| noise | the noise floor on the network's channel. Green below −105 dBm; orange or red means interference nearby (a charger, a screen, another radio) |
| decodes down to | the weakest signal that can still be read with this noise and the network's SF (LoRa's minimum SNR). More noise means less range |
| busy | in how many recent sweeps someone was transmitting on the channel (6 dB above the floor) |
| max. off-channel | the strongest signal in the rest of the span since the last `X`: a noisy neighbour or another network |
| sub-band | the transmit limit of the network's sub-band (10 % per hour in 869.4–869.65 MHz) |

| Key | |
|---|---|
| OK | start or stop sweeping |
| ↑ / ↓ | ↑ detail: 2 MHz centred on the network's frequency (25 kHz steps); ↓ whole band: 863–870 MHz (100 kHz steps) |
| ← → or a tap on the graph | while sweeping, moves the frequency cursor; when stopped, changes tab |
| `C` | cursor on the network's channel |
| `F` | fixed mode: measures only the cursor's frequency and shows the last 12 s and how busy it is |
| `S` | sound in fixed mode: the stronger the signal, the faster the ticks (to find a source or aim an antenna) |
| `X` | clear the peaks and the busy figure |

While sweeping, the T-Deck **neither receives nor transmits**. Messages you
write, and those from the phone app, wait in the queue. When you leave the tab,
lock the T-Deck or the screen turns off, the radio returns to the network by
itself. `ESP` shows in the top bar while sweeping.

## Adding channels without typing keys

Channel keys (PSK) are too long to type by hand. There are three ways:

1. **From the Meshtastic phone app** (the easiest): connect the T-Deck to the app
   (see *Phone app*, below). In the app, under *Channels*, scan another node's QR
   code or open the channel link. The app sends the channels to the T-Deck.
2. **From the SD card**: create the file `/fielddeck/meshtastic/channels.txt` with
   one entry per line and use **Settings › Channels › Import channels from SD**:

   ```text
   # the full URL from another node replaces all the channels
   https://meshtastic.org/e/#CgcSAQE6AggN...
   # a URL with ?add=true adds channels without deleting yours
   https://meshtastic.org/e/?add=true#CgUS...
   # or one channel per line: Name;PSK;MQTT (MQTT is optional)
   Club;Base64KeyOf16or32Bytes=;off
   Emergency;default;updown
   Open;none
   ```

   The third field says what the channel does with MQTT: `updown` (send and
   receive), `up` (send only), `down` (receive only) or `off` (radio only).
   Without it, the channel has no MQTT. You can also change it in
   **Settings › Channels › MQTT** or from the app.

   The T-Deck has no MQTT connection of its own. These options are saved and
   passed to the app, but only take effect on a node connected to MQTT (a gateway).

   A channel that already exists with the same name gets the new key. The others
   take the free slots (up to 8). After importing, delete the file: it holds keys.
3. **From the serial console** (USB): `url https://meshtastic.org/e/#…`.

## Encrypted direct messages (PKI)

![Encrypted direct message](../screenshots/m-powered/direct-message-pki.png)

Since version 2.5, Meshtastic encrypts direct messages end to end. Each node has
a key pair, and the public key travels with its name (NodeInfo). FieldDeck does
the same:

- On first boot it creates the key pair and keeps it in the T-Deck's memory.
  Changing app in the Launcher or restoring the defaults does not change the keys.
- A direct message only goes out **encrypted with the recipient's key**. If that
  key is not known yet, the message is marked *failed: no key for them* and the
  T-Deck asks for the NodeInfo. Try again shortly. Official nodes do the same.
- The conversation header shows **encrypted (PKI)** with a padlock. The node's
  details (*Nodes* › click) show `PKI`, `no key` or, in red, `key changed!`.
- **Key changed!** means the node announced a different key from the one the
  T-Deck stored. It may have been reinstalled, or someone may be impersonating it.
  The T-Deck keeps the old key. If you know the node was reinstalled, use
  **Reset key** (`k` twice) and the T-Deck learns the new one.
- **Settings › Security** shows the status and your public key. You can also
  **export** the keys to `keys.txt` on the card as a backup. Move that file
  somewhere safe and delete it from the card, because the private key is the
  node's identity. You can also **import** a private key (for example the one the
  Meshtastic app showed when the T-Deck ran the official firmware) or **generate
  new keys**.
- With **Licensed ham (no DM crypto)** on, nothing is encrypted with PKI, because
  amateur radio rules do not allow it. Direct messages use the channel key.

> **If this T-Deck used to run the official Meshtastic firmware**, other nodes may
> still hold its old key (the node number is the same). On those nodes, delete the
> T-Deck from the node list (or import the old private key on the T-Deck). They
> then learn the new key.

## How to…

**Send a message on a channel:** in *Messages*, choose the channel, type and press
Enter. Below the message you see whether it was confirmed (another node relayed
it) or "sent, not confirmed".

**Reply to a message:** in the conversation, use ↑ to choose the message and
click. What you type next goes as a reply to it.

**Send a direct message:** in *Nodes*, choose the node and press `d`.

**Delete conversations:** in the *Messages* list, choose the conversation and
press `d` twice. A direct conversation disappears. On a channel, only the history
is cleared. To delete every direct message at once, use **Settings › Actions ›
Delete all DMs** and press OK twice.

**Act on a node** (in *Nodes*, with the node selected):

| Key | |
|---|---|
| `b` | search by name or ID (Enter closes the search; Backspace in the list removes the filter) |
| `s` | change the order: recent, signal, distance, name, **RF only** (heard by radio) and **MQTT only** |
| `f` | mark as a favourite ★ |
| `d` | direct message |
| `t` | traceroute |
| `n` | navigate to it |
| `m` | show it on the map |
| `p` / `i` | request its position / request its node information |
| `k` (twice) | reset the PKI key stored for that node |

**See a traceroute on the map:** choose the node, press `t` and wait for the reply
on the *Traceroute* tab. Then press `M`. The map shows the way out (bright green,
thick) and the way back (dark green, thin), side by side, with the SNR of each
hop. A relay with no known position is skipped, and the line to the next one is
dashed.

**Use the online map:** in *Settings › Map*, turn on *Online map (Wi-Fi)* and enter
the Wi-Fi network. See [Maps](README.md#maps).

**Walk to someone:** choose the node and press `n`. *Navigation* shows the distance
and an arrow. While you move, the top of the compass is the direction you are
walking. If you prefer north always at the top, choose *Settings › System ›
Navigation compass › north up*. Your course then shows as a yellow triangle on
the rim.

**Automations:** with the bot on, other nodes can send it `ping`, `info`, `signal`,
`nodes`, `dist`, `pos`, `time` or `help`, and the T-Deck answers by itself. Space
turns each command on and off, `w` chooses between answering everyone or only
favourites, and a click edits the reply (with a preview). To create your own, write
`word: reply` (the `:` is on Alt + H; `word=reply` also works). Rate limits keep
the bot from filling the channel.

Variables in replies start with `$`, for example
`hello: Hi $short, I heard you at $signal ($hops)`. With an empty reply, the
preview lists them: `$short`, `$name`, `$hops`, `$signal`, `$snr`, `$rssi`, `$via`,
`$dist`, `$bearing`, `$pos`, `$alt`, `$date`, `$time`, `$battery` and more. The
`{short}` form also works.

**Sound:** each channel and the direct messages can have an alert (two notes for a
channel, three rising notes for a direct message). In *Messages*, `M` or a long
press turns the sound of that conversation on or off.

**Phone app:** in **Settings › Phone app (Bluetooth)**, turn Bluetooth on. In the
Meshtastic app, look for `FieldDeck_xxxx` and pair with the 6-digit PIN shown on
the T-Deck. What you write on one side appears on the other.

Each app has its own PIN: M-Powered's does not work in MeshCore. The PIN stays on
the screen while you pair, and a wrong one is reported. If pairing keeps failing,
the T-Deck waits longer between attempts: remove it from the phone's Bluetooth list
and pair again.

When it connects, the T-Deck's settings apply: what the app sends by itself in the
first seconds is refused. After that, what you change in the app is accepted, and
what you change on the T-Deck shows up in the app. This includes two modules, also
found in **Settings**:

- **Neighbour info**: sends the list of nodes you hear directly, every 4 hours or
  more. The list always goes to the phone app. *over LoRa too* also sends it over
  the radio, except on the default public channel, as in the official firmware.
- **MQTT**: server, username, password, root topic and options. The T-Deck stores
  them, shows them and returns them to the app, but **does not connect to the MQTT
  server**, either by itself or through the phone.

**Settings memory:** all apps share a small internal memory for settings and
pairings. **Settings › System** shows how much is free. If you used this project when it
was called MeshDeck, **Clear MeshDeck leftovers** deletes those old settings and keys.

## What is saved

In the `/fielddeck/meshtastic/` folder on the card:

- `nodes.bin` and `messages.bin`: nodes and messages. They are restored at boot and
  their ages stay correct;
- `packets.csv`: the Sniffer log;
- `bluetooth.csv`: phone app connections, useful when the app does not connect;
- `channels.txt`: channels to import (URLs or `Name;PSK` lines);
- `keys.txt`: only if you export the keys (delete it once you have stored it).

Switching off loses at most the last few seconds of messages and the last 5
minutes of nodes. Without a card, nothing is kept after switching off.

## Troubleshooting

| At boot | What to do |
|---|---|
| `Keyboard not responding` | switch off and on again; the keyboard takes a while to start |
| `No SD card` | check that the card is FAT32 and up to 32 GB |
| `LoRa ERROR …` | the radio did not answer; check the antenna and restart |

| In messages | What to do |
|---|---|
| *failed: no key for them* | the T-Deck asked for the NodeInfo; wait a little and send again |
| *failed: they lack our key* | the other node does not know the T-Deck's key. The T-Deck sent it its NodeInfo; try again |
| the other node shows a PKI error | it stored an old key for the T-Deck: delete the T-Deck from its node list |
| *key changed!* | see *Encrypted direct messages*, above |
| no nodes appear | check the region, preset and channels; go outdoors |
