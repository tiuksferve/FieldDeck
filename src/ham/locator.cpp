#include "ham/locator.h"

#include <ctype.h>
#include <math.h>
#include <string.h>

namespace loc {

bool toLocator(double lat, double lon, int chars, char* out, size_t cap) {
  if (!(lat >= -90 && lat <= 90 && lon >= -180 && lon <= 180) || chars < 2 || chars > 10 || (chars & 1) ||
      cap < size_t(chars) + 1)
    return false;
  double x = lon + 180, y = lat + 90;
  if (x >= 360) x = 360 - 1e-9;
  if (y >= 180) y = 180 - 1e-9;
  // tamanhos de cada par: campo 20°×10°, quadrado 2°×1°, subquadrado 5'×2.5', …
  double w = 20, h = 10;
  for (int i = 0; i < chars; i += 2) {
    const int pair = i / 2;
    const int base = pair % 2 == 0 ? (pair == 0 ? 18 : 24) : 10;
    if (i) {
      w /= base;
      h /= base;
    }
    int a = int(x / w), b = int(y / h);
    if (a >= base) a = base - 1;
    if (b >= base) b = base - 1;
    x -= a * w;
    y -= b * h;
    if (base == 10) {
      out[i] = char('0' + a);
      out[i + 1] = char('0' + b);
    } else {
      const char c = pair == 0 ? 'A' : 'a';
      out[i] = char(c + a);
      out[i + 1] = char(c + b);
    }
  }
  out[chars] = 0;
  return true;
}

bool fromLocator(const char* s, double& lat, double& lon) {
  const size_t n = s ? strlen(s) : 0;
  if (n < 2 || n > 10 || (n & 1)) return false;
  double x = 0, y = 0, w = 20, h = 10;
  for (size_t i = 0; i < n; i += 2) {
    const int pair = int(i / 2);
    const int base = pair % 2 == 0 ? (pair == 0 ? 18 : 24) : 10;
    if (i) {
      w /= base;
      h /= base;
    }
    int a, b;
    if (base == 10) {
      if (!isdigit((unsigned char)s[i]) || !isdigit((unsigned char)s[i + 1])) return false;
      a = s[i] - '0';
      b = s[i + 1] - '0';
    } else {
      a = toupper((unsigned char)s[i]) - 'A';
      b = toupper((unsigned char)s[i + 1]) - 'A';
      if (a < 0 || a >= base || b < 0 || b >= base) return false;
    }
    x += a * w;
    y += b * h;
  }
  lon = x + w / 2 - 180;
  lat = y + h / 2 - 90;
  return true;
}

bool valid(const char* s) {
  double a, b;
  return fromLocator(s, a, b);
}

}  // namespace loc
