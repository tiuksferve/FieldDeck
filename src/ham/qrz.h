// qrz.h — envio de QSOs para o logbook do QRZ.com (API "INSERT").
//
// POST https://logbook.qrz.com/api  KEY=…&ACTION=INSERT&ADIF=<registo ADIF>
// Resposta: RESULT=OK&LOGID=…  ou  RESULT=FAIL&REASON=…  ou  RESULT=AUTH.
#pragma once
#include <stddef.h>

namespace qrz {

constexpr const char* URL = "https://logbook.qrz.com/api";

// Corpo do pedido (x-www-form-urlencoded). Devolve o comprimento (0 = não cabe).
size_t insertBody(const char* key, const char* adifRecord, char* out, size_t cap);

enum Result { Q_OK, Q_DUPLICATE, Q_AUTH, Q_FAIL };
// reason: o motivo dado pelo QRZ (pode vir vazio).
Result parse(const char* resp, char* reason, size_t cap);

}  // namespace qrz
