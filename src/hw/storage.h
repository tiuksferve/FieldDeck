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
bool remove(const char* path);
size_t readFile(const char* path, uint8_t* out, size_t cap);  // 0 = não existe, vazio ou maior que cap
bool writeFile(const char* path, const uint8_t* data, size_t len);  // substitui de forma atómica
// Ficheiros grandes, linha a linha (fn devolve false para parar). Devolve as linhas lidas.
size_t forEachLine(const char* path, bool (*fn)(const char* line, void* ctx), void* ctx);
// Escrever um ficheiro grande aos bocados (um de cada vez); substitui no fim.
bool writeBegin(const char* path);
bool writeChunk(const void* data, size_t len);
bool writeEnd(bool commit = true);  // commit = false: deita fora (o ficheiro antigo fica)
// Ler um ficheiro grande aos bocados (um de cada vez).
bool readBegin(const char* path);
size_t readChunk(void* data, size_t len);
void readEnd();
}  // namespace storage
