// storage.h — cartão microSD: registos CSV em /meshdeck (pacotes e mensagens).
// O mesmo cartão serve ao Launcher (FAT32, SDHC até 32 GB).
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "app/messages.h"
#include "mesh/router.h"

namespace storage {
bool begin();
bool ok();
uint64_t freeBytes();
void logPacket(const PacketLog& p);
void logMessage(const Message& m, const char* fromLabel);
void flush();  // fecha os ficheiros abertos (antes de reiniciar)
// Lê um ficheiro de texto pequeno inteiro; false se não existir.
bool readText(const char* path, char* out, size_t cap);
}  // namespace storage
