# FieldDeck manual

FieldDeck is a set of five apps for the **LILYGO T-Deck Plus**. Each one turns
the T-Deck into a complete device, with no phone or computer:

| App | What it is for | Manual |
|---|---|---|
| **M-Powered** | chat on a Meshtastic network and keep an eye on it | [m-powered.md](m-powered.md) |
| **MeshCore** | chat on a MeshCore network, with contacts, repeaters and rooms | [meshcore.md](meshcore.md) |
| **Coverage** | measure how far the Meshtastic and MeshCore networks reach, and analyse the spectrum | [coverage.md](coverage.md) |
| **Radio** | amateur radio tools: satellites, QSO log, repeaters, DX cluster, CW | [radio.md](radio.md) |
| **Voice** (prototype) | encrypted voice messages between T-Decks over LoRa, sent when you release the button (or live) | [voice.md](voice.md) |

> This is a beta. Some features may be missing and not every situation has been
> tested on the device yet. The screenshots use made-up data.

In a hurry? Start with the [Quick guide (PDF)](../../FieldDeck-Quick-Guide.pdf).

## Before you switch on

- **Attach the LoRa antenna before you switch the T-Deck on.** Transmitting
  without an antenna can damage the radio. This applies to M-Powered, MeshCore,
  Coverage and Voice. Radio does not use LoRa.
- Use a microSD card **up to 32 GB, formatted as FAT32**. Each app keeps its data
  in its own folder inside `/fielddeck/`.

## Installing and switching apps

There are two ways to install:

- **One app only**: flash it over USB and the T-Deck always starts in it.
- **Several apps with the Launcher** ([bmorcelli/Launcher](https://github.com/bmorcelli/Launcher)):
  copy the `FieldDeck-*.bin` files to the card and choose the app in the Launcher
  menu. In each app, *Settings › Back to Launcher* restarts into that menu.

To update an app, copy the new `.bin` over the old one and use **Update** in the
Launcher, not *Install*. Each *Install* adds another copy.

The apps do not erase each other's data. Each has its own settings (in the
T-Deck's memory) and its own folder on the card.

## Language

The apps start in English. To use one in Portuguese, do this once in each app:

1. Open the last tab, **Settings**.
2. Under **System**, select **Language** and press OK. Choose *Português* and
   press OK again.
3. In M-Powered and MeshCore, finish with **Save & apply** under *Actions*. The
   other apps save at once.

Menu paths in this manual use the English names.

## At boot

An animation shows the FieldDeck name in the app's colour, the app's name and a
drawing of what it does. Below it are the credits and, in small print, what the
T-Deck is getting ready (keyboard, card, GPS, radio…). If one of those lines says
something failed, see *Troubleshooting* in that app's manual.

The animation lasts about 5 seconds. Once the T-Deck is ready, any key skips it.

## Controls shared by all the apps

![The keys window, opened with the ? key](../screenshots/m-powered/help.png)

| Key | What it does |
|---|---|
| hold the trackball ~1 s | **lock**: turns off the screen and the keyboard light. While locked (also after the screen times out), the keys, the trackball and the touchscreen do nothing. Only a **trackball click** unlocks. Only a new **direct message** wakes the screen (M-Powered and MeshCore), with an animated alert and the sender's name. It stays for 8 s, still locked; a trackball click unlocks and opens the conversation. Channel messages only play their sound, if it is on. In **Voice**, on the *Talk* tab, holding the trackball is for talking and does not lock; an incoming voice message lights the screen |
| trackball ← → | previous or next tab (stops at the first and last). Small sideways movements are ignored while you roll up or down |
| click on a value in the settings | starts **adjusting**: the field turns blue, ← → change the value and another click confirms (↑ ↓ or Backspace also leave). An accidental roll never changes anything |
| trackball ↑ ↓ | choose in a list, or scroll |
| trackball click (OK) | open, confirm |
| Enter | send or confirm |
| Backspace (Del) | delete; goes back when the field is empty |
| digits `1`…`9` and `0` | jump to a tab (outside text fields). `0` is the 10th (Settings in M-Powered and MeshCore), except on the map, where it is auto zoom |
| click while typing | accents: `a` → `á` → `à` → `â` → `ã`, `c` → `ç`, `e` → `é` → `ê`… |
| `?` | **help**: the keys for the current screen (outside text fields). Any key or a tap anywhere closes it |

**Theme:** dark by default. For a light screen, easier to read in sunlight,
choose *Settings › System › Theme › light*. It changes at once, in every app.

**Touchscreen** (can be turned off in *Settings*):

| Gesture | What it does |
|---|---|
| tap an icon in the bottom bar | go to that tab |
| tap the ⓘ next to the title | the keys for this screen. A tap anywhere closes the window and does nothing else |
| tap the notice at the bottom | close it (a tap elsewhere also closes it, and does what it normally does) |
| tap the title | grid with all the tabs |
| `‹` before the title | go back |
| swipe sideways | next or previous tab. On the map a finger drags the map: to change tab, swipe from the top bar, the bottom bar or the edge of the screen |
| drag up or down | the list follows your finger without selecting anything. A quick flick keeps it moving and a tap stops it |
| drag inside a conversation | the messages follow your finger in the same way. You can type and send from there, and a new message does not move what you are reading |
| tap a row | open it; in the settings, select it (switches change at once) |
| on the map: drag, pinch, double tap | move and zoom |

**Top bar:** the tab name with the blue help ⓘ; then the time, GPS (green with a
fix, yellow while searching), battery, Bluetooth (grey waiting, yellow pairing,
blue with the app connected) and unread messages. A radio notice can appear on
the right: **LoRa!** (the radio did not start), **ESP** (sweeping the spectrum)
or **DUTY**.

**DUTY: the airtime for this hour is used up.** In Europe you may only transmit
for part of each hour (for example 10 % in 869.4–869.65 MHz). The radio itself
enforces the limit, in every app:

- messages wait in the queue and go out when there is airtime again;
- all the apps share the same count;
- the hour slides: the count does not reset on the hour. Each transmission stops counting 60
  minutes after it was sent, so airtime comes back little by little;
- switching off, restarting or changing app does not clear it;
- with GPS time, the time spent switched off is deducted. Without GPS, stored
  usage counts as recent until the clock is set, and then ages only while the T-Deck is on.

**Where to see the airtime used:**

| App | Where |
|---|---|
| M-Powered | *Metrics*, page 3 (Channel & airtime) |
| MeshCore | *Metrics*, page 5 (Airtime), with each minute of the last hour |
| Coverage | *Live*, the line at the bottom |
| Voice | *Talk* (bottom bar) and *Airtime* |

It shows the seconds used and the limit, for example *20 of 360 s*, how much is free and when the
next part frees up. The figure is the same in every app.

**Bottom bar:** one icon per tab, always visible. The current tab sits in a green
pill, and Messages has a red dot when there are unread messages.

**Card lists:** *Nodes* (M-Powered) and *Contacts* (MeshCore) are shown as cards,
two per row. ↑ ↓ goes through them in reading order, and ← → still changes tab.

**Scrolling:** with the trackball, the list follows the selected row. With a
finger, the list follows the finger and nothing is selected. Afterwards, tapping
a row selects it, and moving the trackball selects the first row in view. When
there are more rows, the next one shows cut off at the bottom.

## Maps

![A route on the map](../screenshots/m-powered/map-route.png)

The map in M-Powered, MeshCore, Coverage and Voice comes from OpenStreetMap over
Wi-Fi and is saved on the card for use without a network.

1. In *Settings › Map*, turn on **Online map (Wi-Fi)**.
2. Enter the **Wi-Fi network** and the **Password**.
3. Open the map and move around. Whatever is missing on screen downloads in the
   background and appears a moment later. The same happens when you zoom.

What you have seen stays in `/maps/osm` on the card. Next time, even in the field
with no network, the map is already there. Wi-Fi only turns on when a tile is
missing, and turns itself off a minute and a half later.

**The apps share everything**: the saved map, the Wi-Fi network and the style.
Set them up in one app and they are ready in the others. Radio uses the same
Wi-Fi network.

**Map style:** *dark* or *light*, independent of the app's theme. Both have less
colour than OpenStreetMap, so that nodes and routes stand out.

**Routes:** the M-Powered traceroute (`M` on the *Traceroute* tab), the path to a
MeshCore contact and the last Coverage probe are drawn hop by hop. The way out is
bright green and the way back dark green, each with the signal (SNR) of every
hop. Where a node's position is missing, the line is dashed.

With no online map and no tiles on the card, the map is a radar with distance
rings. For areas without a network you can also prepare a tile pack on a computer
and copy it to `/maps` (see [Offline tile packs](../DEVELOPMENT.md#offline-tile-packs)).
Packs must come from a source that allows bulk downloads; openstreetmap.org does not.

---

Suggestions and problems: ct7bra.radio@gmail.com.

The FieldDeck apps are independent and unofficial. They are not affiliated with
or endorsed by the Meshtastic or MeshCore projects. Meshtastic® is a registered
trademark of Meshtastic LLC. No warranty: use at your own risk.
