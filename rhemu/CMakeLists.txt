# RH-Emu — build do PC (Windows/Linux) e dos testes. O .nro do Switch usa o Makefile do devkitPro (S1).
cmake_minimum_required(VERSION 3.20)
project(rhemu CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
if(MSVC)
  add_compile_options(/W4 /utf-8)
else()
  add_compile_options(-Wall -Wextra -Wno-unused-parameter)
endif()

find_package(Threads REQUIRED)

# Tradutor universal (IR, otimizador, geradores, cache, reotimizador, despachante).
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

enable_testing()
add_executable(teste_ir tests/teste_ir.cpp)
target_link_libraries(teste_ir rhtradutor)
add_test(NAME ir COMMAND teste_ir)

add_executable(teste_6502 tests/teste_6502.cpp)
target_link_libraries(teste_6502 rhcpu)
add_test(NAME 6502 COMMAND teste_6502 ${CMAKE_SOURCE_DIR}/tests/externos/6502_functional_test.bin)
set_tests_properties(6502 PROPERTIES SKIP_RETURN_CODE 77)
