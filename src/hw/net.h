// net.h — Wi-Fi do T-Deck (só no FieldDeck Rádio): ligar à rede guardada,
// descarregar dados (TLE, repetidores, propagação), enviar QSOs ao QRZ, hora
// por NTP e uma ligação telnet para o DX cluster.
//
// Os pedidos bloqueiam (alguns segundos no máximo); quem chama mostra antes
// uma mensagem no ecrã. Sem rede, devolvem false com o motivo em err.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace net {

void configure(const char* ssid, const char* pass, bool english);  // english: língua dos erros
bool configured();
// Liga (se ainda não estiver) e espera até timeoutMs. tick() é chamado durante a espera.
bool connect(uint32_t timeoutMs, void (*tick)() = nullptr);
void disconnect();  // desliga o rádio Wi-Fi (poupa bateria)
bool up();
int rssi();
void localIp(char* out, size_t cap);

// GET para memória (com o NUL no fim). ca = nullptr: sem verificar o certificado
// (só para dados públicos). Devolve os bytes lidos ou -1.
long get(const char* url, char* buf, size_t cap, char* err, size_t errCap, const char* ca = nullptr);
// POST x-www-form-urlencoded com certificado verificado. Devolve o código HTTP ou -1.
int post(const char* url, const char* body, const char* ca, char* resp, size_t cap, char* err, size_t errCap);
// Acerta o relógio por NTP (pool.ntp.org). true se conseguiu.
bool syncTime(uint32_t timeoutMs);

// Telnet (DX cluster): não bloqueia na leitura.
bool tcpOpen(const char* host, uint16_t port, uint32_t timeoutMs);
void tcpClose();
bool tcpConnected();
int tcpRead(char* buf, size_t cap);
bool tcpWrite(const char* s);

}  // namespace net
