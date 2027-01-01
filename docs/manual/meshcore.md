# FieldDeck for MeshCore

[← Manual](README.md)

## What it is

A complete [MeshCore](https://github.com/meshcore-dev/MeshCore) client on the
T-Deck, like the companion app but without a phone. It uses the official MeshCore
library, so it talks to any MeshCore node, repeater or room.

| Contacts | Direct message | Channels |
|:---:|:---:|:---:|
| ![Contacts](../screenshots/meshcore/contacts.png) | ![Direct message](../screenshots/meshcore/direct-message.png) | ![Channels](../screenshots/meshcore/channels.png) |

## What it is for

Chatting on a MeshCore network, where messages travel through fixed **repeaters**
rather than through every node. The network is organised differently, and so is
the interface:

- instead of *nodes* there are **contacts**. Each has a key and a type (person,
  repeater, room or sensor) and appears when its announcement (*advert*) is heard;
- direct messages follow a **path** of repeaters, and the T-Deck shows when they
  were delivered;
- **rooms** are chat rooms kept on a server in the network.

## First steps

1. Attach the antenna and switch the T-Deck on. On first boot, the node's identity
   (its key) is created and saved.
2. In **Settings › Identity**, enter the node's name.
3. Choose your community's radio preset. In Portugal: *Portugal 868* (869.618 MHz,
   SF7, 62.5 kHz, 4/6). There are also EU/UK Narrow and Wide, USA, Australia and
   New Zealand presets, or manual values.
   - *Path hash* sets how many bytes each repeater uses to identify itself in the
     path of the messages you send: 2 bytes by default (up to 32 hops and far less
     confusion between repeaters), 1 byte for networks with old repeaters, 3 bytes
     for very large networks. Messages sent to you arrive whatever the size. The
     MeshCore phone app can change it too.
   - *Region (flood scope)*: if the repeaters in your area use regions, enter the
     region's name (for example `pt`, with or without `#`), exactly as on the
     repeaters, including capitals. Messages you flood then carry that region's
     code. Empty means no region, which is the usual case.
4. Finish with **Settings › Save & apply**.
5. In **Contacts**, press `A` to send your advert, so that others can see you.
6. Wait for your neighbours' adverts. Contacts appear by themselves if *Settings ›
   Add on advert* is on. If it is off, they stay *discovered* and you add them with
   *Settings › Add discovered*.

## Tabs

| | What it shows |
|---|---|
| **Contacts** | people, repeaters, rooms and sensors heard, as cards, two per row: type, hops, signal (if heard directly) or distance, and when last heard |
| **Messages** | channels, direct conversations and rooms. On a channel, ↑↓ chooses a message and `OK` replies (sent as `@[Name] text`, as in the MeshCore app; replies show the quoted message). `Del` twice deletes the conversation (on a channel, only the messages) |
| **Channels** | the group channels heard on the air, even those you don't have yet, and a search by `#name` |
| **Map** | contacts with a position (discovered ones not added yet are grey) and the path to the chosen contact, repeater by repeater: bright green and thick for the direct route, dark green and thin for the path of the last advert, dashed where a repeater's position is missing. Without a GPS fix, your position is the last one known |
| **Navigation** | compass, distance and bearing to a contact (the top follows your GPS course or stays north: *Settings › System*) |
| **Repeaters** | log in to a repeater, see its status and open rooms |
| **Metrics** | overview, signal quality, time to confirmation, last-hop repeaters, radio reception (CRC errors and delays reading packets) and the airtime used in the last hour |
| **Sniffer** | every packet heard, with the MeshCore types |
| **Spectrum** | the 868 MHz band, with the noise and how busy the network's channel is (below) |
| **Settings** | name, public key, adverts, radio, channels, position, sound, Bluetooth, online map (Wi-Fi and style, shared by the apps), system |

## Spectrum

![Spectrum](../screenshots/meshcore/spectrum.png)

The **Spectrum** tab shows the 868 MHz band: who is transmitting, where the noise
is and how the network's channel is doing. The radio measures the signal level on
one frequency at a time as it steps through the span.

- **graph:** the last sweep (bars), the peaks (yellow) and the noise floor (grey).
  The MC line marks the network's frequency, and the mark below it the width of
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

## How to…

**Contacts:** `B` searches by name or by the start of the key, `T` filters by type,
`S` changes the order and `A` sends your advert. On the chosen contact you can mark
it as a favourite, reset the path (the next message floods to find it again) or
remove it. The path shows as "flood", "direct" or the list of repeaters (for
example `Mons › Sint`).

**Direct message:** choose the contact, type and press Enter. The status goes from
*sent* to *relayed*, and then to *delivered · 1.2 s* when the confirmation arrives.
Without one, the T-Deck tries 3 times, the last one by flood. If none works, it
shows *no ACK*.

**Channels:** besides the *Public* channel, you can create:

- `#hashtag` channels: the key comes from the name, so anyone who knows the name
  can join;
- private channels with a random key, to share only with the people you choose.

In **Settings › Channels**, click a channel to type its name (starting with `#` for
a hashtag channel). The **Space** key turns the channel on and off.

Channels have no delivery confirmation. The T-Deck counts how many repeaters
echoed the message.

**Find channels:** the *Channels* tab lists every group channel heard on the air.
Each packet only carries a 1-byte code (for example `D6`). The T-Deck tries to name
it using the channels you already have, *Public* and a list of common `#hashtags`.
It only shows a name when that name decrypts the message, so there are no false
names.

- **added**: already in your settings. `OK` opens the conversation.
- **add**: the name was found. `OK` puts it in the first free slot and opens the
  conversation.
- **private**: it can be heard, but without the key it can be neither read nor
  named. Ask someone who uses the channel for the key.

`B` searches for a name: type it (with or without `#`) and press Enter. If the
channel has been heard, it is selected in the list. If not, a second Enter adds it
anyway. To test more names automatically, put them on the card in
`/fielddeck/meshcore/hashtags.txt`, one per line.

**Repeaters and rooms:** in *Repeaters*, choose one and log in with the password
(empty to enter as a guest). You can request its status: battery, noise, airtime,
packets and duplicates. Rooms open from here and work like a conversation.

**Sound:** alerts per channel, for direct messages and for rooms. In *Messages*, `M`
or a long press turns the conversation's sound on or off.

**Phone app:** in **Settings › MeshCore phone app (Companion)**, turn Bluetooth on.
In the MeshCore app, look for `MeshCore-<node name>` and pair with the 6-digit PIN
shown on the T-Deck. The private key never leaves the T-Deck.

Each app has its own PIN: M-Powered's does not work in MeshCore. The PIN stays on
the screen while you pair, and a wrong one is reported. If pairing keeps failing,
the T-Deck waits longer between attempts: remove it from the phone's Bluetooth list
and pair again.

**Settings memory:** all apps share a small internal memory for settings and
pairings. **Settings › System** shows how much is free. If you used this project when it
was called MeshDeck, **Clear MeshDeck leftovers** deletes those old settings and keys.

## The clock

MeshCore needs the right time for its messages. With GPS, the time comes from it.
Without GPS, the T-Deck starts at the firmware's build date and adopts the most
recent time in the adverts it hears.

## What is saved

- In the T-Deck's memory: the identity (key) and the settings.
- In the `/fielddeck/meshcore/` folder on the card: the contacts (`contacts.bin`),
  each one's last signal and path (`heard.bin`) and the messages. Everything is
  restored at boot.

## Troubleshooting

| | What to do |
|---|---|
| no contacts appear | check the radio preset; send your advert (`A`) and wait a few minutes |
| a direct message shows *no ACK* | the path may have changed: reset the contact's path and try again |
| cannot log in to a repeater | check the password; without one, enter as a guest |
| `No SD card` | contacts are only kept until you switch off; use a FAT32 card up to 32 GB |
