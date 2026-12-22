#include "hw/clock.h"

#include <esp_attr.h>
#include <time.h>

#include "hw/gps.h"

namespace clk {

static constexpr uint32_t MAGIC = 0x7C10C4ED;
RTC_NOINIT_ATTR static uint32_t s_magic;
static bool s_trusted = false;

static bool valid() { return time(nullptr) > 1700000000; }

void begin() {
  s_trusted = s_magic == MAGIC && valid();
  if (!s_trusted) s_magic = 0;
}

void markTrusted() {
  if (!valid()) return;
  s_trusted = true;
  s_magic = MAGIC;
}

void poll() {
  if (!s_trusted && gps::state().timeSet) markTrusted();
}

bool trusted() { return s_trusted && valid(); }

uint32_t trustedEpoch() { return trusted() ? uint32_t(time(nullptr)) : 0; }

}  // namespace clk
