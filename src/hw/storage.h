// storage.h — cartão microSD (FAT32, SDHC até 32 GB; o mesmo cartão serve ao Launcher).
// Comum às apps: cada uma escreve na sua pasta (MD_SD_DIR, ver app/appinfo.h).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace storage {
bool begin();
bool ok();
uint64_t freeBytes();
uint64_t totalBytes();
// Ocupado: contar os clusters livres de um FAT32 grande demora; calcula-se uma vez.
uint64_t usedBytesCached();
// Acrescenta uma linha a um registo (CSV); header vai na 1.ª linha de um ficheiro novo.
bool appendLine(const char* path, const char* header, const char* line);
void flush();  // fecha os ficheiros abertos (antes de reiniciar)
// Lê um ficheiro de texto pequeno inteiro; false se não existir.
bool readText(const char* path, char* out, size_t cap);
bool exists(const char* path);
size_t readFile(const char* path, uint8_t* out, size_t cap);  // 0 = não existe, vazio ou maior que cap
bool writeFile(const char* path, const uint8_t* data, size_t len);  // substitui de forma atómica
}  // namespace storage
