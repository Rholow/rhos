# RH-Emu — build com dois alvos (decisoes.md, D-25):
#   pc     : Windows e Linux (testes, front-end headless; o app com SDL3 + Vulkan entra na P1)
#   switch : homebrew do Switch com devkitPro/libnx (toolchain /opt/devkitpro/cmake/Switch.cmake)
# Jeito fácil: os presets de CMakePresets.json ("pc", "switch") ou tools/compilar.sh.
cmake_minimum_required(VERSION 3.20)
project(rhemu VERSION 0.1.0 LANGUAGES CXX)

if(NINTENDO_SWITCH)
  set(RHEMU_ALVO switch)
else()
  set(RHEMU_ALVO pc)
endif()
message(STATUS "RH-Emu: alvo ${RHEMU_ALVO}")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
if(MSVC)
  add_compile_options(/W4 /utf-8)
  add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX)
else()
  add_compile_options(-Wall -Wextra -Wno-unused-parameter)
endif()
if(WIN32)
  add_compile_definitions(NOMINMAX)
endif()

find_package(Threads REQUIRED)

# ---------------------------------------------------------------- tradutor universal
add_library(rhtradutor STATIC
  src/tradutor/ir.cpp
  src/tradutor/interp.cpp
  src/tradutor/otimizador.cpp
  src/tradutor/gerador_x64.cpp
  src/tradutor/gerador_arm64.cpp
  src/tradutor/memexec.cpp
  src/tradutor/hash.cpp
  src/tradutor/cache.cpp
  src/tradutor/reotimizador.cpp
  src/tradutor/despachante.cpp
)
target_link_libraries(rhtradutor PUBLIC Threads::Threads)

# Tradutores de entrada (um por CPU).
add_library(rhcpu STATIC
  src/cpu/mos6502.cpp
)
target_link_libraries(rhcpu PUBLIC rhtradutor)

# ---------------------------------------------------------------- rhemu-core
# Interface rhemu::Core, adaptador libretro (só PC), estados, ajustes, trapaças, som, medidor.
add_library(rhemu-core STATIC
  src/core/util.cpp
  src/core/estados.cpp
  src/core/ajustes.cpp
  src/core/trapacas.cpp
  src/core/audio.cpp
  src/core/medidor.cpp
  src/core/threads_cpu.cpp
  src/core/libretro_core.cpp
  src/core/nucleo_teste.cpp
)
target_include_directories(rhemu-core PUBLIC include)
target_link_libraries(rhemu-core PUBLIC rhcpu Threads::Threads)
if(RHEMU_ALVO STREQUAL "pc" AND NOT WIN32)
  target_link_libraries(rhemu-core PUBLIC ${CMAKE_DL_LIBS})
endif()

# ---------------------------------------------------------------- front-end headless
add_executable(rhemu-headless src/headless/main.cpp)
target_link_libraries(rhemu-headless PRIVATE rhemu-core)
if(WIN32)
  target_link_libraries(rhemu-headless PRIVATE shell32)
endif()
if(MINGW)
  # Executável que roda sozinho no Windows (sem as DLLs do MinGW ao lado).
  target_link_options(rhemu-headless PRIVATE -static)
endif()

if(RHEMU_ALVO STREQUAL "switch")
  nx_generate_nacp(rhemu-headless.nacp NAME "RH-Emu headless" AUTHOR "RH Pack" VERSION "${PROJECT_VERSION}")
  nx_create_nro(rhemu-headless NACP rhemu-headless.nacp)
endif()

# ---------------------------------------------------------------- testes (só no PC)
if(RHEMU_ALVO STREQUAL "pc")
  enable_testing()
  add_executable(teste_ir tests/teste_ir.cpp)
  target_link_libraries(teste_ir rhtradutor)
  add_test(NAME ir COMMAND teste_ir)

  add_executable(teste_6502 tests/teste_6502.cpp)
  target_link_libraries(teste_6502 rhcpu)
  add_test(NAME 6502 COMMAND teste_6502 ${CMAKE_SOURCE_DIR}/tests/externos/6502_functional_test.bin)
  set_tests_properties(6502 PROPERTIES SKIP_RETURN_CODE 77)

  # Núcleo libretro de teste (imita o LRPS2: threads "EE" e "MTVU", GS na thread do retro_run).
  add_library(nucleo_libretro_teste MODULE tests/nucleo_libretro_teste.cpp)
  set_target_properties(nucleo_libretro_teste PROPERTIES PREFIX "" CXX_VISIBILITY_PRESET hidden)
  target_link_libraries(nucleo_libretro_teste PRIVATE Threads::Threads)
  if(MINGW)
    target_link_options(nucleo_libretro_teste PRIVATE -static)
  endif()

  add_executable(teste_core tests/teste_core.cpp)
  target_link_libraries(teste_core rhemu-core)
  add_dependencies(teste_core nucleo_libretro_teste)
  add_test(NAME core COMMAND teste_core $<TARGET_FILE:nucleo_libretro_teste>
           ${CMAKE_BINARY_DIR}/tmp-teste-core ${CMAKE_SOURCE_DIR}/tests/dados/jogo-teste.txt)

  # Front-end headless de ponta a ponta: núcleo próprio "teste" com hash conhecido, e o núcleo
  # libretro de teste com o medidor.
  set(RHEMU_HASH_TESTE "6d1e52e838002f5e" CACHE STRING "hash esperado do núcleo teste em 600 quadros")
  add_test(NAME headless-teste COMMAND rhemu-headless --nucleo teste
           --jogo ${CMAKE_SOURCE_DIR}/tests/dados/jogo-teste.txt --segundos 10 --medidor
           --raiz ${CMAKE_BINARY_DIR}/tmp-headless --saida ${CMAKE_BINARY_DIR}/tmp-headless/saida-teste
           --esperado ${RHEMU_HASH_TESTE})
  add_test(NAME headless-libretro COMMAND rhemu-headless --nucleo $<TARGET_FILE:nucleo_libretro_teste>
           --jogo ${CMAKE_SOURCE_DIR}/tests/dados/jogo-teste.txt --quadros 120 --medidor
           --opcao teste_cor=1 --entrada ${CMAKE_SOURCE_DIR}/tests/dados/roteiro-teste.txt
           --regras ${CMAKE_SOURCE_DIR}/tests/dados/regras-ps2.txt
           --raiz ${CMAKE_BINARY_DIR}/tmp-headless --saida ${CMAKE_BINARY_DIR}/tmp-headless/saida-libretro)
  # 120 quadros = 2 blocos de 60 do perfil imitado: SPU2 mix 2 × 1,20 ms = 2,4 ms.
  set_tests_properties(headless-libretro PROPERTIES
           PASS_REGULAR_EXPRESSION "SPU2 mix +2\\.4 +0\\.020.*Resultado em")
endif()
