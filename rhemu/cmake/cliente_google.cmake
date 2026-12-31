# RH-Emu — Prompt N (D-580): o cliente do Google embutido no rhemu.nro.
#
# rhemu_cliente_google(<saída .h> <identificador> <segredo>) escreve um cabeçalho com os dois textos embaralhados
# (cada byte com um XOR de uma sequência fixa), só para não aparecerem num "strings" nem na conferência do pack. Não é
# criptografia: quem tiver o .nro e quiser muito acha os dois. Os valores vêm do ambiente na hora do build
# (RHEMU_GOOGLE_ID e RHEMU_GOOGLE_SEGREDO, que o Actions tira dos secrets do repositório); vazios, o cabeçalho sai vazio e
# a nuvem fica como antes (só com o nuvem.ini do cartão). Nada aqui imprime os valores: nem message(), nem o cache do
# CMake (são variáveis comuns), nem a linha do compilador (vão num arquivo, não num -D).
#
# O mesmo embaralhamento está em src/nuvem/embutido.cpp (revelar); os dois têm de mudar juntos.
function(rhemu_embaralhar texto saida_var)
  string(HEX "${texto}" hex)
  string(LENGTH "${hex}" n)
  set(r "")
  set(k 92)
  set(i 0)
  set(pos 0)
  while(i LESS n)
    string(SUBSTRING "${hex}" ${i} 2 par)
    math(EXPR k "(${k} * 29 + 113 + ${pos}) & 255")
    math(EXPR b "0x${par} ^ ${k}")
    string(APPEND r "${b},")
    math(EXPR i "${i} + 2")
    math(EXPR pos "${pos} + 1")
  endwhile()
  set(${saida_var} "${r}" PARENT_SCOPE)
  set(${saida_var}_n ${pos} PARENT_SCOPE)
endfunction()

function(rhemu_cliente_google saida id segredo)
  string(STRIP "${id}" id)
  string(STRIP "${segredo}" segredo)
  rhemu_embaralhar("${id}" a)
  rhemu_embaralhar("${segredo}" b)
  # Um byte a mais em cada (0) para o vetor nunca ficar vazio; o tamanho de verdade vai no _n. file(WRITE) só quando
  # muda (o app não recompila à toa) e sem @VAR@, para nenhum aviso do CMake repetir o conteúdo no log.
  set(t "// Gerado pelo CMake (cmake/cliente_google.cmake). Fica só na pasta do build, nunca no git.\n#pragma once\n#include <cstddef>\n")
  string(APPEND t "static const unsigned char kClienteId[] = {${a}0};\nstatic const size_t kClienteIdN = ${a_n};\n")
  string(APPEND t "static const unsigned char kClienteSegredo[] = {${b}0};\nstatic const size_t kClienteSegredoN = ${b_n};\n")
  set(antes "")
  if(EXISTS "${saida}")
    file(READ "${saida}" antes)
  endif()
  if(NOT antes STREQUAL t)
    file(WRITE "${saida}" "${t}")
  endif()
endfunction()
