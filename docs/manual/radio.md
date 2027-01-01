# FieldDeck Radio

[← Manual](README.md)

## What it is

A toolbox for radio amateurs on the T-Deck: position and locator, satellite passes
with Doppler, Sun, Moon and propagation, a QSO log (ADIF, QRZ, and Cabrillo for
contests), Portuguese repeaters, DX cluster, CW training and sending, and radio
calculators.

| Satellite pass | Log | Repeaters |
|:---:|:---:|:---:|
| ![Satellite pass](../screenshots/radio/satellite-pass.png) | ![Log](../screenshots/radio/log.png) | ![Repeaters](../screenshots/radio/repeaters.png) |

## What it is for

Carrying in your pocket what usually stays on the shack computer: for a portable
activation (POTA, SOTA), a satellite pass, a contest or a trip. It does not
transmit on LoRa and does not control your radio. It uses the GPS, the clock, the
card, the speaker and **Wi-Fi**. Wi-Fi only turns on when it is needed (updating
data, uploading to QRZ, DX cluster) and off again afterwards. Without a network you
get a message, and everything else keeps working with the last data saved.

## First steps

1. In **Settings**, enter your **callsign**. Also enter your **locator**, for when
   there is no GPS.
2. Set up **Wi-Fi** (network name and password) and the **time zone**. The FieldDeck
   apps share the Wi-Fi network: if you entered it in another app for the online
   map, it is already here, and changing it here changes it there too.
3. In **Settings › Update from the Internet**, download the data: satellites
   (CelesTrak), repeaters (REP) and propagation (hamqsl.com). You can also press `U`
   on the tabs.
4. If you use QRZ, enter the **logbook API key** (on the QRZ site: *Logbook ›
   Settings*). It stays on the T-Deck.

The time comes from GPS or the internet (NTP). Without the right time there are no
satellite passes and no logging.

Digits `1` to `8` change tab outside text fields.

## Tabs

### 1. Position
The locator with 6 and 10 characters, the coordinates, and UTC and local time. `L`
asks for a target locator and shows the distance, azimuth and long path.

### 2. Satellites
![Satellites](../screenshots/radio/satellites.png)

Passes in the next 24 hours above the minimum elevation. QO-100 shows as "always", and
a satellite passing over shows "now". Open a pass to see:

- the polar plot of the track, and the azimuth and elevation now;
- the frequencies already corrected for Doppler. ← → changes transponder;
- on linear transponders, ↑ ↓ tunes in 1 kHz steps (the uplink follows, inverted);
- `R` logs the QSO with the satellite already filled in.

You can get an alert a few minutes before the satellite rises (*Settings ›
Satellites › Alert before AOS*). The frequencies come from a built-in table: check
them on the AMSAT site before a pass. You can also use your own table (see *What is
saved*).

### 3. Sun & Moon
Sunrise and sunset, twilight and the grey line (good for HF DX). For the Moon:
position, rise and set, phase, distance and the EME loss at 2 m. It also shows
propagation: solar indices (SFI, SSN, A, K, X-ray) and band conditions by day and
by night.

### 4. Log
- **Logging:** type in the selected field; ↑ ↓ changes field and Enter logs. ← → goes
  through the usual frequencies or the modes.
- **Warnings:** the T-Deck tells you if you have already worked that callsign and, in a
  contest, if the contact is a duplicate (same band and mode). The contest serial
  number is automatic.
- **List:** `Q` uploads to QRZ (up to 50 QSOs at a time; uploaded ones are marked),
  `C` exports the contest Cabrillo and `D` twice deletes a QSO.

**Contest:** in *Settings › Log and contests*, start the contest before you begin and
end it when you finish. The QSOs in between go to the Cabrillo file.

### 5. Repeaters
Repeaters from REP (the Portuguese national society), nearest first. `B` filters by
band, `M` by mode and `O` shows only those on the air. The details show the output and
input frequencies, tone, modes, place, whether it is on the air and a compass pointing
to it. `R` logs a QSO made through it.

### 6. DX cluster
`C` connects to or disconnects from the cluster. It logs in with your callsign and shows
the last 30 spots. `B` filters by band, `X` clears the list and Enter passes the spot to
the log.

### 7. Tools
- **Calculators:** antennas (dipole, vertical), SWR and power (dBm, S units), coax loss,
  radio path (horizon, Fresnel zone, free-space loss).
- **Reference:** IARU Region 1 band plan, CTCSS tones, Q codes and phonetic alphabet.
- **CW:** Koch-method trainer (with Farnsworth spacing), a CW sender through the speaker
  and a timer that reminds you to identify.

### 8. Settings
Callsign, locator, Wi-Fi, QRZ key, cluster server, satellites (minimum elevation and
alerts), contest, CW speed, sound, time zone and screen.

## What is saved

In the `/fielddeck/radio/` folder on the card:

| File | |
|---|---|
| `registo.adi` | the log, in ADIF. Each QSO is written at once. Opens in Log4OM, N1MM, WSJT-X and other programs |
| `concurso.log` | the contest Cabrillo, to send to the organisers |
| `amateur.tle` | the satellites' orbital data |
| `repetidores.csv` | the repeater list |
| `solar.xml` | the last propagation data |
| `satelites.csv` | optional: your own frequency table. Copy `satelites-exemplo.csv` and edit it |

The Wi-Fi password and the QRZ key stay in the T-Deck's memory, never on the card. The
Wi-Fi network is stored in a space shared by all the FieldDeck apps.

## Troubleshooting

| | What to do |
|---|---|
| no network when updating | check Wi-Fi in *Settings*; the old data is still used |
| no passes appear | the right time (GPS or NTP) or the satellite data is missing: update |
| QRZ refuses the upload | check the logbook API key; QSOs already there are marked as duplicates |
| the cluster does not connect | it needs your callsign and Wi-Fi |
