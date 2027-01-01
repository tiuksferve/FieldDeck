# FieldDeck Voice (prototype)

[← Manual](README.md)

## What it is

Voice messages between T-Decks over LoRa. Hold the trackball, speak into the T-Deck's
microphone and let go. The voice is compressed with **Codec2** (700 to 3200 bit/s) and,
when you let go, sent in **encrypted** LoRa packets. It plays on the speaker of the other
T-Decks in the group and stays in a list to play again. There is also a **live** mode,
like a walkie-talkie.

| Talk | Messages | Map |
|:---:|:---:|:---:|
| ![Talk](../screenshots/voice/talk.png) | ![Messages](../screenshots/voice/messages.png) | ![Map](../screenshots/voice/map.png) |

> This is a **prototype**, included in the beta. It has been tried on real T-Decks, but
> the microphone, volume, gain and range are still being tuned. Everyone in the group
> must run the same version.

## How it works

- **While you talk**, the microphone records at 16 kHz. The T-Deck converts it to 8 kHz
  and compresses it with Codec2. Nothing is sent yet.
- **When you let go**, the message goes out in full packets (up to 255 bytes, ~1.5 s of
  speech each). Between packets there is a **pause** at least as long as the packet, and
  before each one the T-Deck **listens to the channel**: if another node is
  transmitting, it waits for it to finish (up to 4 s). Packets from the Meshtastic
  network and other nodes can still get through.
- **A 5 s message** takes only ~0.7 s of airtime at SF7 (4 packets), and is out in ~1.6 s
  with the pauses. The others hear it once it has all arrived.
- **Live** (*Settings › Sending*): one packet per ~1 s of speech while you talk; the
  others start hearing it after ~1.5 s. It only works on fast channels (SF7–SF9 at
  250 kHz) and fills the channel without pauses while you talk. On a slow channel, the
  message is recorded first anyway.
- **Interleaving**: in a recorded message, each packet carries frames from the whole
  message (the 1st, 5th, 9th… with 4 packets). A lost packet is heard as short gaps
  spread across it, so you can still follow, instead of losing 1.5 s in one go.
- **Confirmations**: when a message has arrived, each T-Deck answers with a short "heard
  it" packet. For recorded messages it also says which packets are missing, and the
  speaker sends them again **once**. Receivers wait a few seconds for them before
  playing. The speaker sees who heard the message.
- **Lost packets** that even the resend did not bring are silent; the rest plays. The
  list shows the percentage lost.
- **Half duplex**: while someone talks, the others wait (the screen says *Channel busy*).

## First steps

1. In **Settings › Identity**, enter the **name** the others will see.
2. In **Settings › Encryption**, set the **group passphrase**. *New random passphrase*
   makes a strong one (four groups of four characters). Read it out to the others and
   check that everyone sees the same **key fingerprint** (e.g. `3FA1 C2D0`).
3. Everyone in the group must use the **same profile, SF, bandwidth and codec**.
4. On the **Talk** tab, hold the trackball and speak. Or press `Space` to start and again
   to stop.

Digits `1` to `5` change tab outside text fields.

## Tabs

### 1. Talk
The big button is in the middle. Hold the **trackball** (or the on-screen button) to talk
and let go to send. While recording, the screen shows how much airtime the message will
take and in how many packets. While sending, the button counts the packets (`2/3`). The
bars at the sides show the level of the microphone (red) or of the incoming voice (blue).
Above are the frequency, SF, codec and the padlock with the key fingerprint. Below are the
**airtime used in the last hour** and how long you can still talk.

| Colour | State |
|---|---|
| green | ready to talk |
| red | recording (or transmitting, in live mode) |
| orange | sending, after you let go |
| blue | playing someone |
| grey | cannot talk now (the reason is shown below) |

An indicator on the right of the top bar shows what the radio is doing:

| Indicator | When it appears |
|---|---|
| **TX** (red) | recording or sending a message |
| **RX** (blue) | a message is arriving, or a Voice packet arrived less than 1.5 s ago (also from another group with another passphrase) |
| **SOS** (red) | emergency mode is on (see *Emergency*, below) |
| **DUTY** (orange) | the airtime for this hour is used up: you cannot talk until there is airtime again (the other apps and what was sent before switching off also count) |
| **LoRa!** (red) | the radio did not start |

Each message can last up to **60 s**. If the hour's airtime runs out, recording stops by
itself and what you said so far is sent.

#### Emergency (`E`)

![Emergency mode](../screenshots/voice/emergency.png)

To call for help when nobody may be listening:

1. On Talk, press `E`. The screen shows **SOS**.
2. Hold and say what happened and who you are (up to **15 s**). When you let go, the
   message goes out with your **GPS position** in every packet, even if *Send position* is
   off.
3. It then repeats by itself every **5 minutes** (*Settings › Position › Emergency: repeat
   every*: 2, 5, 10, 15 or 30 min), always with the current position. The screen shows how
   many times it has gone out and when the next one is due.
4. `E` again cancels.

You can also repeat a message of yours that is already recorded (up to 15 s, for example a
favourite prepared in advance): choose it in Messages and press `E`. It starts at once.

The emergency message counts towards the **duty cycle** like any other and never goes over
the limit: with no airtime left, it waits and the screen says how long. At SF7 (1200 bit/s) a
15 s message takes ~2.3 s of airtime: every 5 minutes, that is ~28 s per hour, less than a
tenth of the 360 s in the 10 % profile. At SF9 it is ~87 s per hour. You can talk normally in
the meantime. Listeners receive normal messages, with the position on the Map. Yours is marked
**SOS** and stays in the list. Emergency mode does not stay on after you switch the T-Deck off.

> Emergency mode only reaches people in your group who are within direct radio range. It does
> not contact the emergency services.

### 2. Messages
The last 24 messages, yours and the others', each on a three-line card:

1. who spoke and when;
2. how long it was, the signal (dBm and SNR) and what was lost;
3. the speaker's **position** (latitude, longitude and altitude) and, on the right, an
   **arrow** pointing to them with the **distance**. On your own messages, once someone has
   confirmed, this line says **who heard it** and at what SNR (for example "heard by Rui +6 dB
   · Ana −4 dB · 1 resent").

The position only appears if the speaker has *Send position* on and a GPS fix. If the message
carried no position, the last one from the same person is shown with its age (for example
"12m"). The arrow needs your own GPS: without a fix it says "no GPS". It turns green when the
speaker is ahead of you (±15°, while moving).

A golden dot marks messages you have not heard. `OK` plays or stops, `Del` twice deletes, `R`
goes back to Talk to reply and `M` shows the speaker on the **Map**. `E` repeats a message of
yours as an emergency (see *Talk*).

**Managing messages:**

- `F` (or a long press) marks or unmarks a **favourite**, with a golden star. A favourite stays
  in the list when new messages arrive, is kept on the card (`fav-NN.vfav`, even with *Save to
  SD card* off) and comes back after switching off. Up to 20 favourites, so 4 places are always
  free for new messages. Without a card, they only last until you switch off.
- `W` **exports a WAV** (8 kHz, 16-bit, mono) to `/fielddeck/voz/`, with the same name as the
  `.c2`. A 60 s message takes a few seconds; the notice shows the progress.
- `Del` twice deletes the message (and its file, if it is a favourite). To delete them all at
  once: *Settings › Delete messages (keeps favourites)*, `OK` twice.

**The arrow and the compass.** The T-Deck has no magnetic compass. Direction comes from the GPS
and is only known while you move (above 3 km/h). In *Settings › Position › Pointer compass*:

- **course up (GPS)** (default): while moving, up is where you are heading; when still, up is
  north;
- **north up**: up is always north.

With north up, a red dot on the arrow's circle marks north.

### 3. Map
Who has spoken, each at the last position they sent, and your own position (the blue dot). It
uses the same map as the other apps (see [Maps](README.md#maps)). Without a map it shows a radar
with distances. Voice messages go directly from one T-Deck to another, not through repeaters, so
there are no routes here. The marker turns light blue while that person is talking or playing.

The card at the top shows the chosen person: distance, direction, age of the position and the
time of the last message. `OK` goes to the next person, `Enter` plays their last message, `R`
goes to Talk to reply, ↑↓ zoom and `0` returns to auto zoom. On the touchscreen, drag to move the
map, tap a person to choose them and tap again to play.

Only people with *Send position* on appear.

### 4. Airtime
![Airtime](../screenshots/voice/airtime.png)

How much airtime you used in the last hour, how long you can still talk and how much each second
of speech takes. The table compares SF 7 to 12 with the current codec: relative range (free
space), percentage of airtime, minutes of speech per hour and whether live mode works. `OK`
switches to the chosen SF.

At the bottom, the bars show the airtime of each minute in the last hour, from all the apps (now
is on the right). The golden bar is the oldest, the next one to leave the window: the text says
how much it frees and when.

**Suggested SF.** A golden dot in the table marks the SF the signal allows, and the line below
says "suggested SF9 · worst SNR −4.5 dB". It uses the worst SNR in the last half hour at the
current SF: of the messages you heard, and of the confirmations of yours (the SNR at which the
others heard you). It needs at least 2 measurements. With room to spare (8 dB or more above the
minimum that SF decodes), it suggests a lower SF, which uses less airtime. Close to the limit
(under 3 dB), it suggests a higher one, with more range. In between, it suggests nothing. `OK`
changes the SF, but **the whole group has to change**: agree on it first. The minimum is
−7.5 dB at SF7 and drops 2.5 dB per SF, down to −20 dB at SF12.

**Where else you see the duty cycle:**

- on *Talk*, the bar at the bottom, and "up to N s (airtime)" when there is not enough for 60 s;
- while recording near the limit: "~N s of speech left this hour". Recording stops by itself when
  it runs out;
- with no airtime: "back in X min" (for a short message) and, if it is much later, when there will
  be enough for 30 s;
- in *Messages*, each of yours shows the airtime it used and its share of the hour's limit.

### 5. Settings
Name and callsign, channel profile, SF, codec, power, sending (recorded or live), confirmations,
encryption and passphrase, position, volume, microphone gain, beep at the end of each message,
play what arrives at once, save to the card, online map (Wi-Fi and style, shared by the apps),
language, theme, time zone and screen.

**Confirm received messages** (on by default): answers each message heard with a short packet
(~50 ms of airtime at SF7) and resends the packets of yours that others asked for. This counts
towards the duty cycle. When off, it neither answers nor resends, but you still see who heard
your messages.

**Position:**

- **Send position (GPS)**: **off** by default. When on, recorded messages carry the position in
  every packet; live ones in the 1st and then every 4th, so it gets through even if the first is
  lost. It takes 11 bytes. It is only sent if the fix is less than 2 minutes old.
- **Pointer compass**: *course up (GPS)* or *north up* (see *Messages*).
- **Emergency: repeat every**: 2, 5 (default), 10, 15 or 30 minutes.

Every T-Deck in the group must have this version: older versions do not understand the new
packets and discard them. This version still understands messages from the older ones, but does
not send them confirmations.

## Which frequency? And the duty cycle?

| Profile | Frequency | Rules | Encryption |
|---|---|---|---|
| Europe 869.525 MHz · 10 % | 869.4–869.65 MHz, 250 kHz | 10 % per hour (360 s), up to 500 mW | yes |
| Europe 868.3 MHz · 1 % | 868.0–868.6 MHz, 250 kHz | 1 % per hour (36 s), up to 25 mW | yes |
| Amateur 70 cm | 433.650 MHz, 125 kHz (adjustable) | no duty cycle; callsign in every packet | **no** (not allowed on amateur bands) |
| Custom | your choice | the European limit for that frequency | yes |

Airtime is **not cleared by switching off**: it is kept on the T-Deck and shared by all the
FieldDeck apps (what M-Powered sent counts in Voice). With GPS time, the time spent switched off
is deducted. Without GPS, stored usage counts as recent until the GPS sets the clock.

At **1200 bit/s, SF7 and 250 kHz**, 1 s of speech takes ~0.14 s of airtime. With 10 % per hour,
that gives **~42 minutes of speech per hour**. At 700 bit/s (700C) it reaches ~72 minutes, with
lower quality. At SF11 (LongFast's range), 1 s of speech takes ~1.5 s of airtime: ~4 minutes per
hour. Confirmations and resends use a little more.

| 5 s message, 1200 bit/s, 250 kHz | SF7 | SF9 | SF11 | SF12 |
|---|---|---|---|---|
| Recorded (4 packets) | 0.7 s | 2.3 s | 7.7 s | 16.7 s |
| Live (5 packets) | 0.7 s | 2.3 s | 7.7 s | 16.6 s |
| Recorded, 700C codec (3 packets) | 0.5 s | 1.4 s | 4.9 s | 10.5 s |

Recorded messages use about the same airtime as live ones. The big difference is that they leave
the channel free between packets.

The 869.525 MHz profile shares the band with the European Meshtastic network. Voice uses another
SF and another sync word, so the network's nodes do not decode it, but it occupies the channel
while it transmits. That is why recorded sending is the default: it listens before each packet and
leaves pauses. Even so, keep messages short. The 868.3 MHz profile is outside that network, but
only has 36 s per hour.

The amateur profile needs a licence and a **433 MHz T-Deck** (the 868 MHz one has its antenna and
filter tuned for 868). Choose the frequency from the band plan for your region.

## Is the voice encrypted?

Yes, in the European profiles. Each packet uses **AES-256-CCM** with a 4-byte authentication tag.
The key is derived from the group passphrase (PBKDF2-HMAC-SHA256, 4096 rounds) and never goes over
the air. Without the passphrase nobody can listen, and an altered or forged packet is discarded.
The speaker's name and GPS position are encrypted too. Only the T-Deck's id, the message number and
the place in the stream are in the clear (needed to put the packets together).

Use a strong passphrase: *New random passphrase* gives 80 bits. A short word can be guessed quickly
from a recorded packet.

On amateur radio, encryption is off and every packet carries the callsign, as the rules require. If
*Send position* is on, the position is also in the clear.

## What is saved

**Card** (`/fielddeck/voz/`): each message in a `.c2` file (`YYYYMMDD-HHMMSS-name.c2`), in Codec2
format. To play one on a computer:

```bash
c2dec 1200 message.c2 - | aplay -f S16_LE -r 8000
```

`falas.csv` has one line per message: the file, sent or received, who spoke, the position (empty if
there was none), the codec and the signal. It opens in a spreadsheet or QGIS.

**Favourites** are kept in `fav-00.vfav` … `fav-19.vfav` and return to the list at boot. Exported
**WAV** files (`W`) sit next to the `.c2` files and open in any player.

**T-Deck memory**: the settings, including the passphrase (never on the card).

## Troubleshooting

- **"The microphone is not responding"**: the ES7210 did not answer on I2C (0x40). You can listen
  but not talk.
- **"Set the group passphrase"**: without one nothing is sent (except on the amateur profile).
- **"No airtime left"**: the hour's duty cycle is used up; the message says when it returns. Use a
  lower SF or the 700C codec to use less.
- **You cannot hear each other**: compare the key fingerprint and check that everyone uses the same
  profile, SF, bandwidth and codec. *Airtime* shows, in orange, how many packets came from **another
  group** (another passphrase).
- Serial console (115200): `info`, `beep`, `reboot`, `launcher`.
