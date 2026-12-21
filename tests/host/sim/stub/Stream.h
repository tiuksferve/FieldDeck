// Stream.h falso: o MeshCore só o usa para imprimir chaves (não usado no Linux).
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

class Stream {
 public:
  virtual ~Stream() {}
  virtual size_t write(const uint8_t* b, size_t n) { return n; }
  virtual size_t readBytes(uint8_t* b, size_t n) { return 0; }
  size_t print(const char* s) { return 0; }
  size_t print(char c) { return 0; }
  size_t println() { return 0; }
};
