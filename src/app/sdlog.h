// sdlog.h — registos CSV do Meshtastic no cartão (pacotes e mensagens).
#pragma once
#include "app/messages.h"
#include "mesh/router.h"

namespace sdlog {
void packet(const PacketLog& p);
void message(const Message& m, const char* fromLabel);
}  // namespace sdlog
