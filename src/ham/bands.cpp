#include "ham/bands.h"

#include <strings.h>

namespace bands {
namespace {

const Band BANDS[] = {
    {"2190m", 0.1357, 0.1378, nullptr}, {"630m", 0.472, 0.479, nullptr},  {"160m", 1.8, 2.0, nullptr},
    {"80m", 3.5, 4.0, nullptr},         {"60m", 5.06, 5.45, nullptr},     {"40m", 7.0, 7.3, nullptr},
    {"30m", 10.1, 10.15, nullptr},      {"20m", 14.0, 14.35, nullptr},    {"17m", 18.068, 18.168, nullptr},
    {"15m", 21.0, 21.45, nullptr},      {"12m", 24.89, 24.99, nullptr},   {"10m", 28.0, 29.7, nullptr},
    {"6m", 50.0, 54.0, "50"},           {"4m", 70.0, 71.0, "70"},         {"2m", 144.0, 148.0, "144"},
    {"1.25m", 222.0, 225.0, "222"},     {"70cm", 420.0, 450.0, "432"},    {"33cm", 902.0, 928.0, "902"},
    {"23cm", 1240.0, 1300.0, "1.2G"},   {"13cm", 2300.0, 2450.0, "2.3G"}, {"9cm", 3300.0, 3500.0, "3.4G"},
    {"6cm", 5650.0, 5925.0, "5.7G"},    {"3cm", 10000.0, 10500.0, "10G"}, {"1.25cm", 24000.0, 24250.0, "24G"},
};

#define S(lo, hi, pt, en) {lo, hi, pt, en}
const Segment SEGS[] = {
    S(1.810, 1.838, "CW", "CW"),
    S(1.838, 1.840, "Digital estreito", "Narrow digital"),
    S(1.840, 1.843, "Todos os modos (FT8 1,840)", "All modes (FT8 1.840)"),
    S(1.843, 2.000, "Todos os modos (SSB LSB)", "All modes (SSB LSB)"),
    S(3.500, 3.570, "CW (3,500\xE2\x80\x93" "3,510 DX)", "CW (3.500\xE2\x80\x93" "3.510 DX)"),
    S(3.570, 3.600, "Digital estreito (FT8 3,573)", "Narrow digital (FT8 3.573)"),
    S(3.600, 3.800, "Todos os modos (SSB LSB)", "All modes (SSB LSB)"),
    S(5.3515, 5.354, "CW e digital estreito", "CW and narrow digital"),
    S(5.354, 5.3665, "Todos os modos (USB)", "All modes (USB)"),
    S(7.000, 7.040, "CW", "CW"),
    S(7.040, 7.050, "Digital estreito", "Narrow digital"),
    S(7.050, 7.200, "Todos os modos (SSB LSB, FT8 7,074)", "All modes (SSB LSB, FT8 7.074)"),
    S(10.100, 10.130, "CW", "CW"),
    S(10.130, 10.150, "Digital estreito (FT8 10,136)", "Narrow digital (FT8 10.136)"),
    S(14.000, 14.070, "CW", "CW"),
    S(14.070, 14.099, "Digital estreito (FT8 14,074)", "Narrow digital (FT8 14.074)"),
    S(14.099, 14.101, "Balizas IBP", "IBP beacons"),
    S(14.101, 14.350, "Todos os modos (SSB USB, SSTV 14,230)", "All modes (SSB USB, SSTV 14.230)"),
    S(18.068, 18.095, "CW", "CW"),
    S(18.095, 18.109, "Digital estreito (FT8 18,100)", "Narrow digital (FT8 18.100)"),
    S(18.109, 18.111, "Balizas IBP", "IBP beacons"),
    S(18.111, 18.168, "Todos os modos (SSB USB)", "All modes (SSB USB)"),
    S(21.000, 21.070, "CW", "CW"),
    S(21.070, 21.149, "Digital estreito (FT8 21,074)", "Narrow digital (FT8 21.074)"),
    S(21.149, 21.151, "Balizas IBP", "IBP beacons"),
    S(21.151, 21.450, "Todos os modos (SSB USB)", "All modes (SSB USB)"),
    S(24.890, 24.915, "CW", "CW"),
    S(24.915, 24.929, "Digital estreito (FT8 24,915)", "Narrow digital (FT8 24.915)"),
    S(24.929, 24.931, "Balizas IBP", "IBP beacons"),
    S(24.931, 24.990, "Todos os modos (SSB USB)", "All modes (SSB USB)"),
    S(28.000, 28.070, "CW", "CW"),
    S(28.070, 28.190, "Digital estreito (FT8 28,074)", "Narrow digital (FT8 28.074)"),
    S(28.190, 28.225, "Balizas", "Beacons"),
    S(28.225, 29.200, "Todos os modos (SSB USB)", "All modes (SSB USB)"),
    S(29.200, 29.300, "Todos os modos (digital, FM estreito)", "All modes (digital, narrow FM)"),
    S(29.300, 29.510, "Sat\xC3\xA9lites", "Satellites"),
    S(29.520, 29.700, "FM (repetidores 29,62\xE2\x80\x93" "29,68)", "FM (repeaters 29.62\xE2\x80\x93" "29.68)"),
    S(50.000, 50.100, "CW (balizas at\xC3\xA9 50,030)", "CW (beacons up to 50.030)"),
    S(50.100, 50.500, "SSB e CW (chamada 50,150, FT8 50,313)", "SSB and CW (call 50.150, FT8 50.313)"),
    S(50.500, 52.000, "Todos os modos (FM 51,510)", "All modes (FM 51.510)"),
    S(70.000, 70.500, "Todos os modos (confirmar licen\xC3\xA7" "a)", "All modes (check licence)"),
    S(144.000, 144.110, "CW e EME (chamada 144,050)", "CW and EME (call 144.050)"),
    S(144.110, 144.150, "CW e digital", "CW and digital"),
    S(144.150, 144.400, "SSB e CW (chamada 144,300, FT8 144,174)", "SSB and CW (call 144.300, FT8 144.174)"),
    S(144.400, 144.490, "Balizas", "Beacons"),
    S(144.500, 144.794, "Todos os modos (SSTV 144,500)", "All modes (SSTV 144.500)"),
    S(144.794, 144.990, "Digital (APRS 144,800)", "Digital (APRS 144.800)"),
    S(144.990, 145.194, "FM: entradas de repetidores", "FM: repeater inputs"),
    S(145.194, 145.593, "FM simplex (chamada 145,500)", "FM simplex (call 145.500)"),
    S(145.593, 145.794, "FM: sa\xC3\xAD" "das de repetidores", "FM: repeater outputs"),
    S(145.794, 145.806, "ISS (voz 145,800)", "ISS (voice 145.800)"),
    S(145.806, 146.000, "Sat\xC3\xA9lites", "Satellites"),
    S(430.000, 432.000, "Todos os modos (entradas -7,6 MHz)", "All modes (-7.6 MHz inputs)"),
    S(432.000, 432.100, "CW e EME (chamada 432,050)", "CW and EME (call 432.050)"),
    S(432.100, 432.400, "SSB e CW (chamada 432,200)", "SSB and CW (call 432.200)"),
    S(432.400, 432.490, "Balizas", "Beacons"),
    S(432.500, 433.000, "Todos os modos", "All modes"),
    S(433.000, 433.400, "FM: entradas de repetidores (-1,6 MHz)", "FM: repeater inputs (-1.6 MHz)"),
    S(433.400, 434.000, "FM simplex (chamada 433,500)", "FM simplex (call 433.500)"),
    S(434.000, 434.594, "Todos os modos", "All modes"),
    S(434.594, 435.000, "FM: sa\xC3\xAD" "das de repetidores", "FM: repeater outputs"),
    S(435.000, 438.000, "Sat\xC3\xA9lites", "Satellites"),
    S(438.000, 440.000, "Todos os modos (repetidores, DV)", "All modes (repeaters, DV)"),
    S(1240.000, 1260.000, "ATV e todos os modos", "ATV and all modes"),
    S(1260.000, 1270.000, "Sat\xC3\xA9lites (subida)", "Satellites (uplink)"),
    S(1270.000, 1296.000, "Todos os modos", "All modes"),
    S(1296.000, 1296.150, "CW e EME", "CW and EME"),
    S(1296.150, 1296.800, "SSB e CW (chamada 1296,200)", "SSB and CW (call 1296.200)"),
    S(1296.800, 1296.994, "Balizas", "Beacons"),
    S(1297.000, 1300.000, "FM e digital (simplex 1297,500)", "FM and digital (simplex 1297.500)"),
    S(2300.000, 2400.000, "Todos os modos", "All modes"),
    S(2400.000, 2450.000, "Sat\xC3\xA9lites (QO-100 subida)", "Satellites (QO-100 uplink)"),
    S(10489.500, 10490.000, "QO-100 descida (banda estreita)", "QO-100 downlink (narrowband)"),
};
#undef S

const double PRESETS[] = {1.840,  3.573,   3.700,   5.357,   7.074,   7.150,   10.136,  14.074,  14.200, 18.100,
                          21.074, 21.250,  24.915,  28.074,  28.500,  50.313,  51.510,  144.174, 144.300, 145.500,
                          432.200, 433.500, 1296.200};

}  // namespace

const Band* byFreq(double mhz) {
  for (const Band& b : BANDS)
    if (mhz >= b.lo && mhz <= b.hi) return &b;
  return nullptr;
}
const Band* byName(const char* adif) {
  for (const Band& b : BANDS)
    if (!strcasecmp(b.adif, adif)) return &b;
  return nullptr;
}
int count() { return int(sizeof(BANDS) / sizeof(BANDS[0])); }
const Band& at(int i) { return BANDS[i]; }

const Segment* segment(double mhz) {
  for (const Segment& s : SEGS)
    if (mhz >= s.lo && mhz < s.hi) return &s;
  return nullptr;
}
int segmentCount() { return int(sizeof(SEGS) / sizeof(SEGS[0])); }
const Segment& segmentAt(int i) { return SEGS[i]; }

int presetCount() { return int(sizeof(PRESETS) / sizeof(PRESETS[0])); }
double preset(int i) { return PRESETS[i]; }

}  // namespace bands
