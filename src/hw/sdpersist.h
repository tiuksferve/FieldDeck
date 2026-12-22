// sdpersist.h — o persist (app/persist.h) sobre ficheiros do cartão SD.
#pragma once
#include "app/persist.h"
#include "hw/storage.h"

namespace sdpersist {

struct SdSink : persist::Sink {
  bool write(const void* data, size_t len) override { return storage::writeChunk(data, len); }
};
struct SdSource : persist::Source {
  size_t read(void* data, size_t len) override { return storage::readChunk(data, len); }
};

// Grava por cima de forma atómica: um erro a meio deixa o ficheiro anterior.
template <typename F>
bool save(const char* path, F fn) {
  if (!storage::writeBegin(path)) return false;
  SdSink s;
  const bool ok = fn(s);
  return storage::writeEnd(ok) && ok;
}

// fn(source) devolve quantos registos leu (-1 = ficheiro inválido); sem ficheiro, 0.
template <typename F>
int load(const char* path, F fn) {
  if (!storage::readBegin(path)) return 0;
  SdSource s;
  const int n = fn(s);
  storage::readEnd();
  return n;
}

}  // namespace sdpersist
