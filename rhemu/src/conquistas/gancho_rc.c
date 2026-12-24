/* RH-Emu — o que o RH-Emu usa do rcheevos fora do rc_client.h (D-170). O rcheevos continua sem mudança: este arquivo só lê os
 * cabeçalhos internos dele, para ligar o gancho que o RAIntegration também usa e para tratar a resposta do site como ele trata. */
#include "rc_client_internal.h"
#include "rc_client_server.h"
#include "rc_api_runtime.h"
#include "rc_error.h"

#include <string.h>

#include "gancho_rc.h"

void rhemu_rc_gancho_desbloqueio(rc_client_t* c, int (*f)(uint32_t id, rc_client_t* c)) {
  c->callbacks.can_submit_achievement_unlock = f;
}

int rhemu_rc_tentar_de_novo(int codigo, const char* corpo, size_t n) {
  rc_api_server_response_t s;
  s.http_status_code = codigo;
  s.body = corpo;
  s.body_length = n;
  return rc_client_should_retry(&s);
}

int rhemu_rc_resposta_desbloqueio(int codigo, const char* corpo, size_t n, char* erro, size_t erro_n) {
  rc_api_server_response_t s;
  rc_api_award_achievement_response_t r;
  const char* m;
  int res;
  s.http_status_code = codigo;
  s.body = corpo;
  s.body_length = n;
  res = rc_api_process_award_achievement_server_response(&r, &s);
  m = rc_client_server_error_message(&res, codigo, &r.response);
  if (erro_n) erro[0] = 0;
  if (m && erro_n) {
    strncpy(erro, m, erro_n - 1);
    erro[erro_n - 1] = 0;
  }
  if (!m) res = RC_OK;
  rc_api_destroy_award_achievement_response(&r);
  return res;
}
