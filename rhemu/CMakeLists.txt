# RH-Emu — build com dois alvos (decisoes.md, D-25):
#   pc     : Windows e Linux (testes, front-end headless; o app com SDL3 + Vulkan entra na P1)
#   switch : homebrew do Switch com devkitPro/libnx (toolchain /opt/devkitpro/cmake/Switch.cmake)
# Jeito fácil: os presets de CMakePresets.json ("pc", "switch") ou tools/compilar.sh.
cmake_minimum_required(VERSION 3.20)
project(rhemu VERSION 0.4.4 LANGUAGES C CXX)

if(NINTENDO_SWITCH)
  set(RHEMU_ALVO switch)
else()
  set(RHEMU_ALVO pc)
endif()
message(STATUS "RH-Emu: alvo ${RHEMU_ALVO}")

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
# Prompt 9B (D-183): LTO no Release do Switch (o compilador vê o programa inteiro e junta funções entre arquivos).
# RHEMU_LTO=ON também liga em outro alvo (o ARM64 dos testes o usa para conferir que o resultado não muda).
if(NINTENDO_SWITCH AND CMAKE_BUILD_TYPE STREQUAL "Release")
  set(_rhemu_lto_padrao ON)
else()
  set(_rhemu_lto_padrao OFF)
endif()
option(RHEMU_LTO "LTO (D-183): padrão ligado só no Release do Switch" ${_rhemu_lto_padrao})
if(RHEMU_LTO)
  include(CheckIPOSupported)
  check_ipo_supported(RESULT _rhemu_ipo OUTPUT _rhemu_ipo_msg LANGUAGES C CXX)
  if(_rhemu_ipo)
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
    message(STATUS "RH-Emu: LTO ligado")
  else()
    message(WARNING "RH-Emu: LTO pedido, mas o compilador não aceita: ${_rhemu_ipo_msg}")
  endif()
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

# ---------------------------------------------------------------- núcleos de terceiros
# SNES: LakeSnes (MIT, third_party/lakesnes/ORIGEM.md), interpretador puro.
file(GLOB LAKESNES_FONTES ${CMAKE_SOURCE_DIR}/third_party/lakesnes/*.c)
add_library(lakesnes STATIC ${LAKESNES_FONTES})
target_include_directories(lakesnes PUBLIC third_party/lakesnes)
if(MSVC)
  target_compile_options(lakesnes PRIVATE /W0)
else()
  target_compile_options(lakesnes PRIVATE -w)
  target_link_libraries(lakesnes PUBLIC m)
endif()

# Game Boy e Color: chips do SameBoy (Expat, third_party/sameboy/ORIGEM.md). O sm83_cpu.c entra pela ponte, que o
# inclui. Precisa de GCC ou Clang (extensões GNU do C).
file(GLOB SAMEBOY_FONTES ${CMAKE_SOURCE_DIR}/third_party/sameboy/*.c)
list(FILTER SAMEBOY_FONTES EXCLUDE REGEX "/sm83_cpu\\.c$")
add_library(sameboy STATIC ${SAMEBOY_FONTES} src/core/gb/sameboy_ponte.c)
target_include_directories(sameboy PRIVATE third_party/sameboy)
target_compile_definitions(sameboy PRIVATE GB_INTERNAL GB_DISABLE_TIMEKEEPING GB_DISABLE_DEBUGGER GB_DISABLE_REWIND
  GB_DISABLE_CHEATS GB_DISABLE_CHEAT_SEARCH GB_VERSION="ea667ad" _GNU_SOURCE _USE_MATH_DEFINES)
target_compile_options(sameboy PRIVATE -w)
if(NOT MSVC)
  target_link_libraries(sameboy PUBLIC m)
endif()

# RetroAchievements: o rcheevos oficial (MIT, third_party/rcheevos/ORIGEM.md). O RH-Emu só o chama de uma thread.
file(GLOB RCHEEVOS_FONTES ${CMAKE_SOURCE_DIR}/third_party/rcheevos/src/*/*.c)
add_library(rcheevos STATIC ${RCHEEVOS_FONTES})
target_include_directories(rcheevos PUBLIC third_party/rcheevos/include)
target_compile_definitions(rcheevos PUBLIC RC_DISABLE_LUA RC_CLIENT_SUPPORTS_HASH RC_HASH_NO_ENCRYPTED RC_HASH_NO_ZIP RC_NO_THREADS)
if(MSVC)
  target_compile_options(rcheevos PRIVATE /W0)
else()
  target_compile_options(rcheevos PRIVATE -w)
endif()

# Imagens de disco .chd: libchdr (BSD-3), com miniz (MIT; também abre o .cso), LZMA (domínio público) e zstd (BSD-3).
file(GLOB CHDR_FONTES ${CMAKE_SOURCE_DIR}/third_party/libchdr/src/*.c)
add_library(chdr STATIC ${CHDR_FONTES} third_party/libchdr/deps/lzma-26.02/src/LzmaDec.c
  third_party/libchdr/deps/miniz-3.1.2/miniz.c third_party/libchdr/deps/zstd-1.6.0/zstddeclib.c)
target_include_directories(chdr SYSTEM PUBLIC third_party/libchdr/include third_party/libchdr/deps/miniz-3.1.2)
target_include_directories(chdr PRIVATE third_party/libchdr/deps/lzma-26.02/include third_party/libchdr/deps/zstd-1.6.0)
target_compile_definitions(chdr PUBLIC MINIZ_NO_ARCHIVE_APIS MINIZ_NO_STDIO MINIZ_NO_TIME
  PRIVATE WANT_RAW_DATA_SECTOR=1 WANT_SUBCODE=1 VERIFY_BLOCK_CRC=1 ZSTDLIB_VISIBLE=ZSTDLIB_HIDDEN ZSTDERRORLIB_VISIBLE=ZSTDERRORLIB_HIDDEN)
if(MSVC)
  target_compile_options(chdr PRIVATE /W0)
else()
  target_compile_options(chdr PRIVATE -w)
endif()

# .7z: a parte em C do 7-Zip que só lê (domínio público, third_party/sete-zip/ORIGEM.md, D-381).
file(GLOB SETE_FONTES ${CMAKE_SOURCE_DIR}/third_party/sete-zip/*.c)
add_library(sete-zip STATIC ${SETE_FONTES})
target_compile_definitions(sete-zip PUBLIC Z7_PPMD_SUPPORT Z7_EXTRACT_ONLY)
if(MSVC)
  target_compile_options(sete-zip PRIVATE /W0)
else()
  target_compile_options(sete-zip PRIVATE -w)
endif()

# PSP: ATRAC3 e ATRAC3+ do FFmpeg (LGPL 2.1+, third_party/ffmpeg-atrac/ORIGEM.md e D-121), H.264 do edge264 (BSD-3) e MP3 do
# minimp3 (CC0, só um cabeçalho). Precisam de GCC ou Clang, como o SameBoy.
file(GLOB ATRAC_FONTES ${CMAKE_SOURCE_DIR}/third_party/ffmpeg-atrac/libavcodec/*.c)
add_library(atrac STATIC ${ATRAC_FONTES} third_party/ffmpeg-atrac/cola/cola.c)
target_include_directories(atrac PRIVATE third_party/ffmpeg-atrac/libavcodec PUBLIC third_party/ffmpeg-atrac/cola)
target_compile_options(atrac PRIVATE -w)
add_library(edge264 STATIC third_party/edge264/src/edge264.c src/core/psp/mp3_ponte.c)
target_include_directories(edge264 SYSTEM PUBLIC third_party/edge264 third_party/minimp3)
target_compile_options(edge264 PRIVATE -w $<$<C_COMPILER_ID:GNU>:-flax-vector-conversions>)
target_link_libraries(edge264 PUBLIC Threads::Threads)
# D-241: no build do ASan (tools/compilar.sh asan), o edge264 fica sem a conferência de memória: ele lê de propósito o
# bloco alinhado de 16 bytes que contém o fim do NAL (nunca cruza a página), o que o ASan conta como leitura além do fim.
if(CMAKE_C_FLAGS MATCHES "sanitize=address")
  target_compile_options(edge264 PRIVATE -fno-sanitize=address)
endif()
if(RHEMU_ALVO STREQUAL "switch")
  target_compile_definitions(edge264 PRIVATE CLOCK_PROCESS_CPUTIME_ID=CLOCK_MONOTONIC sysconf=rhemu_sysconf)
endif()
# PSP: AAC-LC do FAAD2 (GPL 2 ou mais nova, third_party/faad2/ORIGEM.md e D-390).
file(GLOB FAAD_FONTES ${CMAKE_SOURCE_DIR}/third_party/faad2/libfaad/*.c)
add_library(faad2 STATIC ${FAAD_FONTES} src/core/psp/aac_ponte.c)
target_include_directories(faad2 PRIVATE third_party/faad2/include third_party/faad2/libfaad)
target_compile_definitions(faad2 PRIVATE LC_ONLY_DECODER DISABLE_SBR NDEBUG HAVE_INTTYPES_H=1 HAVE_MEMCPY=1 HAVE_STRING_H=1
  HAVE_SYS_TYPES_H=1 HAVE_LRINTF=1 PACKAGE_VERSION=\"2.11.4\")
target_compile_options(faad2 PRIVATE -w)
# PSP: executáveis ~PSP e KIRK do PPSSPP (GPL 3, third_party/ppsspp-crypto/ORIGEM.md e D-375). Os cabeçalhos que não vieram
# de lá estão em src/core/psp/cifra.
file(GLOB PSPCRYPTO_FONTES ${CMAKE_SOURCE_DIR}/third_party/ppsspp-crypto/ext/libkirk/*.c)
add_library(ppsspp-crypto STATIC third_party/ppsspp-crypto/Core/ELF/PrxDecrypter.cpp ${PSPCRYPTO_FONTES})
target_include_directories(ppsspp-crypto SYSTEM PUBLIC src/core/psp/cifra third_party/ppsspp-crypto)
target_compile_options(ppsspp-crypto PRIVATE -w -fno-strict-aliasing)
if(NOT MSVC)
  target_link_libraries(atrac PUBLIC m)
  target_link_libraries(faad2 PUBLIC m)
endif()

# ---------------------------------------------------------------- rhemu-core
# Mega Drive e Master System: YM2612 e YM2413 do ymfm (BSD-3-Clause, third_party/ymfm/ORIGEM.md).
file(GLOB YMFM_FONTES ${CMAKE_SOURCE_DIR}/third_party/ymfm/*.cpp)
add_library(ymfm STATIC ${YMFM_FONTES})
target_include_directories(ymfm SYSTEM PUBLIC third_party/ymfm)
if(NOT MSVC)
  target_compile_options(ymfm PRIVATE -w)
endif()

set(RHEMU_FP_FONTES src/core/jit/fp_host.cpp src/core/jit/vetor.cpp src/core/mips/allegrex_vfpu.cpp src/core/mips/vr4300.cpp src/core/mips/ee_interp.cpp src/core/ps2/vu.cpp src/core/ps2/vu_interp.cpp src/core/ps2/gs.cpp src/core/ps2/gs_software.cpp src/core/sh/sh.cpp src/core/arm/novas.cpp)
# A BIOS livre do PS1 (OpenBIOS, D-380), montada do código em third_party/openbios e posta dentro do app.
find_program(RHEMU_MIPS_GCC NAMES mipsel-linux-gnu-gcc mipsel-none-elf-gcc)
if(NOT RHEMU_MIPS_GCC)
  message(FATAL_ERROR "falta o compilador da BIOS livre do PS1: apt-get install gcc-mipsel-linux-gnu")
endif()
string(REGEX REPLACE "^.*/([^/]*)-gcc$" "\\1" RHEMU_MIPS ${RHEMU_MIPS_GCC})
file(GLOB_RECURSE RHEMU_OPENBIOS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/third_party/openbios/*)
add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/gerado/openbios.cpp
  COMMAND ${CMAKE_COMMAND} -E env MIPS=${RHEMU_MIPS} sh ${CMAKE_SOURCE_DIR}/third_party/openbios/montar.sh ${CMAKE_BINARY_DIR}/gerado/openbios.bin
  COMMAND ${CMAKE_COMMAND} -DENTRA=${CMAKE_BINARY_DIR}/gerado/openbios.bin -DSAI=${CMAKE_BINARY_DIR}/gerado/openbios.cpp
          -DNOME=kOpenBios -P ${CMAKE_SOURCE_DIR}/cmake/embutir.cmake
  DEPENDS ${RHEMU_OPENBIOS} ${CMAKE_SOURCE_DIR}/cmake/embutir.cmake COMMENT "OpenBIOS (BIOS livre do PS1)" VERBATIM)
# Interface rhemu::Core, adaptador libretro (só PC), estados, ajustes, trapaças, som, medidor.
add_library(rhemu-core STATIC
  src/core/util.cpp
  src/core/estados.cpp
  src/core/ajustes.cpp
  src/core/otimizacoes.cpp
  src/core/trapacas.cpp
  src/core/remendos.cpp
  src/core/audio.cpp
  src/core/medidor.cpp
  src/core/threads_cpu.cpp
  src/core/libretro_core.cpp
  src/core/nucleo_teste.cpp
  src/core/nucleo_snes.cpp
  src/core/snes/bsnes_ponte.cpp
  src/core/snes/chips.cpp
  src/core/snes/sa1.cpp
  src/core/snes/superfx.cpp
  src/core/snes/gsu.cpp
  src/core/jit/ir.cpp
  src/core/jit/otimizador.cpp
  src/core/jit/espera.cpp
  src/core/jit/interp.cpp
  src/core/jit/fp_host.cpp
  src/core/jit/vetor.cpp
  src/core/jit/gerador_arm64.cpp
  src/core/jit/memexec.cpp
  src/core/jit/executor.cpp
  src/core/jit/cache_disco.cpp
  src/core/jit/fila_traducao.cpp
  src/core/jit/descoberta.cpp
  src/core/leitor/disco.cpp
  src/core/leitor/imagem.cpp
  src/core/leitor/pacote.cpp
  src/core/leitor/leitor.cpp
  src/core/sistemas.cpp
  src/core/preconversao.cpp
  src/core/cpu6502/tabela.cpp
  src/core/cpu6502/interpretador.cpp
  src/core/cpu6502/tradutor.cpp
  src/core/nes/cartucho.cpp
  src/core/nes/mappers.cpp
  src/core/nes/som_extra.cpp
  src/core/nes/ppu.cpp
  src/core/nes/apu.cpp
  src/core/nes/nes.cpp
  src/core/nucleo_nes.cpp
  src/core/nucleo_gb.cpp
  src/core/nucleo_md.cpp
  src/core/sega/fm.cpp
  src/core/sega/vdp_md.cpp
  src/core/sega/vdp_ms.cpp
  src/core/nucleo_sms.cpp
  src/core/gba/ppu.cpp
  src/core/gba/apu.cpp
  src/core/nucleo_gba.cpp
  src/core/ps1/disco.cpp
  src/core/ps1/cdrom.cpp
  src/core/ps1/desenho.cpp
  src/core/ps1/gpu.cpp
  src/core/ps1/tempos.cpp
  src/core/ps1/mdec.cpp
  src/core/ps1/spu.cpp
  src/core/ps1/sio.cpp
  src/core/nucleo_ps1.cpp
  ${CMAKE_BINARY_DIR}/gerado/openbios.cpp
  src/core/n64/rsp.cpp
  src/core/n64/rsp_tradutor.cpp
  src/core/n64/rdp.cpp
  src/core/n64/rdp_software.cpp
  src/core/n64/rdp_gpu.cpp
  src/core/n64/rdp_fila.cpp
  src/core/g3d/computo.cpp
  src/core/g3d/fila_video.cpp
  src/core/n64/cartucho.cpp
  src/core/nucleo_n64.cpp
  src/core/nds/video.cpp
  src/core/nds/geometria.cpp
  src/core/nds/raster.cpp
  src/core/nds/raster_gpu.cpp
  src/core/nds/som.cpp
  src/core/nds/serie.cpp
  src/core/nucleo_nds.cpp
  src/core/dc/disco.cpp
  src/core/dc/aica.cpp
  src/core/dc/maple.cpp
  src/core/nucleo_dc.cpp
  src/core/dc/pvr.cpp
  src/core/dc/pvr_software.cpp
  src/core/dc/pvr_gpu.cpp
  src/core/nucleo_sat.cpp
  src/core/sat/cd.cpp
  src/core/sat/scsp.cpp
  src/core/sat/scu_dsp.cpp
  src/core/sat/sh2_chip.cpp
  src/core/sat/smpc.cpp
  src/core/sat/vdp1.cpp
  src/core/sat/vdp1_gpu.cpp
  src/core/sat/vdp1_software.cpp
  src/core/sat/vdp2.cpp
  src/core/sat/vdp2_gpu.cpp
  src/core/sat/vdp2_software.cpp
  src/core/mips/r3000.cpp
  src/core/arm/arm7.cpp
  src/core/arm/novas.cpp
  src/core/arm/interpretador.cpp
  src/core/arm/tradutor.cpp
  src/core/w65816/w65816.cpp
  src/core/w65816/interpretador.cpp
  src/core/w65816/tradutor.cpp
  src/core/z80/z80.cpp
  src/core/z80/interpretador.cpp
  src/core/z80/tradutor.cpp
  src/core/z80/z80_ponte.c
  src/core/sm83/sm83.cpp
  src/core/sm83/interpretador.cpp
  src/core/sm83/tradutor.cpp
  src/core/m68k/m68k.cpp
  src/core/m68k/interpretador.cpp
  src/core/m68k/tradutor.cpp
  src/core/m68k/m68k_ponte.c
  third_party/musashi/m68kcpu.c
  third_party/musashi/m68kops.c
  third_party/musashi/m68kdasm.c
  src/core/m68k/sem_fpu.c
  src/core/mips/gte.cpp
  src/core/mips/interpretador.cpp
  src/core/mips/tradutor.cpp
  src/core/mips/allegrex.cpp
  src/core/mips/allegrex_vfpu.cpp
  src/core/mips/allegrex_interp.cpp
  src/core/mips/allegrex_tradutor.cpp
  src/core/mips/vr4300.cpp
  src/core/mips/vr4300_interp.cpp
  src/core/mips/vr4300_tradutor.cpp
  src/core/mips/ee.cpp
  src/core/mips/ee_interp.cpp
  src/core/mips/ee_desmonta.cpp
  src/core/mips/ee_tradutor.cpp
  src/core/ps2/vu.cpp
  src/core/ps2/vu_interp.cpp
  src/core/ps2/vu_tradutor.cpp
  src/core/ps2/iop.cpp
  src/core/ps2/ipu.cpp
  src/core/ps2/estado.cpp
  src/core/ps2/preso.cpp
  src/core/ps2/iop_libs.cpp
  src/core/ps2/sio2.cpp
  src/core/ps2/spu2.cpp
  src/core/ps2/gs.cpp
  src/core/ps2/gs_software.cpp
  src/core/ps2/gs_fila.cpp
  src/core/ps2/gs_gpu.cpp
  src/core/ps2/gs_lote.cpp
  src/core/ps2/dma.cpp
  src/core/ps2/vif_unpack.cpp
  src/core/ps2/fio.cpp
  src/core/ps2/kernel.cpp
  src/core/ps2/rpc.cpp
  src/core/ps2/ps2.cpp
  src/core/sh/sh.cpp
  src/core/sh/interpretador.cpp
  src/core/sh/tradutor.cpp
  src/core/g3d/software.cpp
  src/core/g3d/gpu.cpp
  src/core/g3d/lote.cpp
  src/core/psp/sistema.cpp
  src/core/psp/threads.cpp
  src/core/psp/esperas.cpp
  src/core/psp/modulos.cpp
  src/core/psp/cripto.cpp
  src/core/psp/servicos.cpp
  src/core/psp/io.cpp
  src/core/psp/ge.cpp
  src/core/psp/ge_desenho.cpp
  src/core/psp/audio.cpp
  src/core/psp/utilidade.cpp
  src/core/psp/midia.cpp
  src/core/psp/aac.cpp
  src/core/psp/mp4.cpp
  src/core/psp/atrac.cpp
  src/core/psp/video.cpp
  src/core/psp/h264.cpp
  src/core/psp/estado.cpp
  src/core/nucleo_ps2.cpp
  src/core/nucleo_psp.cpp
  src/app/tela.cpp
  src/app/fonte8x8.c
  src/app/fonte.cpp
  src/app/stb_impl.c
  src/app/imagem.cpp
  src/app/visual.cpp
  src/app/capas.cpp
)
target_include_directories(rhemu-core PUBLIC include)
# Prompt O (D-485): a lista de otimizações por jogo (config/otimizacoes-jogos.txt, a fonte só) dentro do RH-Emu.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/config/otimizacoes-jogos.txt)
file(READ ${CMAKE_SOURCE_DIR}/config/otimizacoes-jogos.txt RHEMU_OTIMIZACOES)
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/gerado/otimizacoes_jogos.hpp @ONLY
     CONTENT "#pragma once\nstatic const char kOtimizacoesJogos[] = R\"LISTA(@RHEMU_OTIMIZACOES@)LISTA\";\n")
set_source_files_properties(src/core/otimizacoes.cpp PROPERTIES INCLUDE_DIRECTORIES ${CMAKE_BINARY_DIR}/gerado)
# Prompt V (D-455): a fonte lisa e as capas pelo stb (third_party/stb, domínio público ou MIT), compilado como está.
set_source_files_properties(src/app/fonte.cpp src/app/stb_impl.c src/app/imagem.cpp PROPERTIES INCLUDE_DIRECTORIES ${CMAKE_SOURCE_DIR}/third_party/stb)
if(NOT MSVC)
  set_source_files_properties(src/app/stb_impl.c PROPERTIES COMPILE_OPTIONS "-w;-ffp-contract=off")
  # As misturas da tela do app (1920×1080 na TV) em SIMD: só contas inteiras, o resultado é o mesmo.
  set_source_files_properties(src/app/tela.cpp PROPERTIES COMPILE_OPTIONS "-O3;-ffp-contract=off")
  # Prompt V (D-462): a tela do app com o mesmo hash no PC e no ARM64 (sem juntar multiplicação e soma).
  set_source_files_properties(src/app/visual.cpp src/app/fonte.cpp src/app/imagem.cpp src/app/barra.cpp src/app/app.cpp
    PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
endif()
# A tela de texto do app também escreve as mensagens do sistema do PSP.
set_source_files_properties(src/app/fonte8x8.c PROPERTIES COMPILE_OPTIONS "-w" INCLUDE_DIRECTORIES ${CMAKE_SOURCE_DIR}/third_party/font8x8)
# S5: contas no modo de ponto flutuante do console: o compilador não junta nem adianta contas.
if(NOT MSVC)
  set_source_files_properties(${RHEMU_FP_FONTES} PROPERTIES COMPILE_OPTIONS "-frounding-math;-ffp-contract=off")
  # O desenho do GS por software vive de laços que o compilador põe em SIMD (D-373).
  set_source_files_properties(src/core/ps2/gs_software.cpp PROPERTIES COMPILE_OPTIONS "-frounding-math;-ffp-contract=off;-O3;-fno-stack-protector")
  # Prompt 9B (D-190): o desenho 3D por software (PSP, e o g3d comum) sem juntar multiplicação e soma (FMA): no ARM64
  # o compilador juntava em lugares diferentes com e sem LTO, e a imagem mudava de hash entre o PC, o ARM64 e o Switch.
  set_source_files_properties(src/core/psp/ge.cpp src/core/psp/ge_desenho.cpp src/core/g3d/software.cpp
    src/core/g3d/lote.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
endif()
# N64: as contas do RSP e do RDP dão a volta em 32 bits, como nos chips; os vetores do RSP são do tamanho deles.
if(NOT MSVC)
  set_source_files_properties(src/core/n64/rsp.cpp src/core/n64/rsp_tradutor.cpp src/core/n64/rdp.cpp src/core/n64/rdp_software.cpp src/core/n64/rdp_gpu.cpp PROPERTIES COMPILE_OPTIONS "-fwrapv;-Wno-psabi")
  # DS: as contas do 3D e do 2D também dão a volta em 32 bits.
  set_source_files_properties(src/core/nds/video.cpp src/core/nds/geometria.cpp src/core/nds/raster.cpp src/core/nds/raster_gpu.cpp src/core/dc/pvr_software.cpp src/core/dc/pvr_gpu.cpp src/core/dc/aica.cpp src/core/sat/vdp1.cpp src/core/sat/vdp1_software.cpp src/core/sat/vdp1_gpu.cpp src/core/sat/vdp2.cpp src/core/sat/vdp2_software.cpp src/core/sat/vdp2_gpu.cpp src/core/sat/scu_dsp.cpp src/core/sat/scsp.cpp PROPERTIES COMPILE_OPTIONS "-fwrapv")
endif()
# S4: o z80.h do floooh/chips (zlib) só é visto pela ponte em C, sem avisos (código de terceiros).
set_source_files_properties(src/core/z80/z80_ponte.c PROPERTIES INCLUDE_DIRECTORIES ${CMAKE_SOURCE_DIR}/third_party/chips)
if(NOT MSVC)
  set_source_files_properties(src/core/z80/z80_ponte.c PROPERTIES COMPILE_OPTIONS "-w")
endif()
# S4: o Musashi (MIT) é a referência do 68000; compilado como está, sem avisos (código de terceiros).
set(RHEMU_MUSASHI third_party/musashi/m68kcpu.c third_party/musashi/m68kops.c third_party/musashi/m68kdasm.c
    src/core/m68k/sem_fpu.c src/core/m68k/m68k_ponte.c)
set_source_files_properties(${RHEMU_MUSASHI} PROPERTIES INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/third_party/musashi;${CMAKE_SOURCE_DIR}/src/core/m68k")
if(NOT MSVC)
  set_source_files_properties(${RHEMU_MUSASHI} PROPERTIES COMPILE_OPTIONS "-w")
endif()
target_link_libraries(rhemu-core PUBLIC rhcpu lakesnes sameboy ymfm Threads::Threads PRIVATE chdr sete-zip atrac edge264 faad2 ppsspp-crypto)
if(RHEMU_ALVO STREQUAL "pc" AND NOT WIN32)
  target_link_libraries(rhemu-core PUBLIC ${CMAKE_DL_LIBS})
endif()

if(RHEMU_ALVO STREQUAL "switch")
  # S5 e S6: os ubershaders (consoles 3D e GS do PS2), compilados aqui (na nuvem e no GitHub Actions) pelo UAM do devkitPro e posto dentro
  # do .nro: nada é compilado durante o jogo.
  find_program(RHEMU_UAM uam HINTS ${DEVKITPRO}/tools/bin $ENV{DEVKITPRO}/tools/bin REQUIRED)
  find_library(RHEMU_LIB_deko3d deko3d REQUIRED)
  foreach(par "g3d/ubershader kUbershader" "ps2/gs kGsComp" "n64/rdp kRdpComp" "nds/raster kRasterComp" "dc/pvr kPvrComp" "sat/vdp1 kVdp1Comp" "sat/vdp2 kVdp2Comp")
    separate_arguments(par UNIX_COMMAND "${par}")
    list(GET par 0 caminho)
    list(GET par 1 simbolo)
    get_filename_component(nome ${caminho} NAME)
    set(fonte ${CMAKE_SOURCE_DIR}/src/core/${caminho}.comp)
    set(pronto ${CMAKE_BINARY_DIR}/${nome}_comp)
    set(conta)
    if(EXISTS ${CMAKE_SOURCE_DIR}/src/core/${caminho}_conta.inc)
      set(conta ${CMAKE_SOURCE_DIR}/src/core/${caminho}_conta.inc)
    endif()
    add_custom_command(
      OUTPUT ${pronto}.cpp
      COMMAND ${CMAKE_COMMAND} -DENTRA=${fonte} -DCONTA=${conta} -DSAI=${pronto}.glsl -P ${CMAKE_SOURCE_DIR}/cmake/por-conta.cmake
      COMMAND ${RHEMU_UAM} -s comp -o ${pronto}.dksh ${pronto}.glsl
      COMMAND ${CMAKE_COMMAND} -DENTRA=${pronto}.dksh -DSAI=${pronto}.cpp -DNOME=${simbolo}
              -P ${CMAKE_SOURCE_DIR}/cmake/embutir.cmake
      DEPENDS ${fonte} ${conta} ${CMAKE_SOURCE_DIR}/cmake/embutir.cmake ${CMAKE_SOURCE_DIR}/cmake/por-conta.cmake
      VERBATIM)
    target_sources(rhemu-core PRIVATE ${pronto}.cpp)
  endforeach()
  target_link_libraries(rhemu-core PUBLIC ${RHEMU_LIB_deko3d})
  # D-371: o erro do deko3d volta para o app em vez de fechar o processo (src/core/g3d/guarda.cpp).
  target_sources(rhemu-core PRIVATE src/core/g3d/guarda.cpp)
  set_source_files_properties(src/core/g3d/guarda.cpp PROPERTIES COMPILE_OPTIONS "-fno-lto")
  target_link_options(rhemu-core PUBLIC -Wl,--wrap=_ZN2dk6detail10RaiseErrorE8DkResult -Wl,--wrap=nvGpuChannelGetErrorInfo)
endif()

# ---------------------------------------------------------------- app (igual no Switch e no PC)
# Lista de jogos, jogo, pausa, FPS, saves; cada plataforma só implementa rhemu::app::Plataforma.
# O rhemu.ini de fábrica (config/rhemu.ini, a fonte só) dentro do app.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/config/rhemu.ini)
file(READ ${CMAKE_SOURCE_DIR}/config/rhemu.ini RHEMU_INI)
file(CONFIGURE OUTPUT ${CMAKE_BINARY_DIR}/gerado/rhemu_ini.hpp @ONLY
     CONTENT "#pragma once\nstatic const char kIniDeFabrica[] = R\"INI(@RHEMU_INI@)INI\";\n")
# Prompt N (D-580): o cliente do Google embutido, dos secrets do repositório (só o Actions os tem); sem eles, vazio.
include(${CMAKE_SOURCE_DIR}/cmake/cliente_google.cmake)
rhemu_cliente_google(${CMAKE_BINARY_DIR}/gerado/cliente_google.h "$ENV{RHEMU_GOOGLE_ID}" "$ENV{RHEMU_GOOGLE_SEGREDO}")
# Prompt V (D-455): a Inter (OFL 1.1) dentro do app, normal e SemiBold.
foreach(par "Regular kInterNormal" "SemiBold kInterForte")
  separate_arguments(par UNIX_COMMAND "${par}")
  list(GET par 0 peso)
  list(GET par 1 simbolo)
  add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/gerado/inter_${peso}.cpp
    COMMAND ${CMAKE_COMMAND} -DENTRA=${CMAKE_SOURCE_DIR}/third_party/inter/Inter-${peso}.ttf -DSAI=${CMAKE_BINARY_DIR}/gerado/inter_${peso}.cpp
            -DNOME=${simbolo} -P ${CMAKE_SOURCE_DIR}/cmake/embutir.cmake
    DEPENDS ${CMAKE_SOURCE_DIR}/third_party/inter/Inter-${peso}.ttf ${CMAKE_SOURCE_DIR}/cmake/embutir.cmake COMMENT "Fonte Inter ${peso}" VERBATIM)
  list(APPEND RHEMU_FONTES_APP ${CMAKE_BINARY_DIR}/gerado/inter_${peso}.cpp)
endforeach()
add_library(rhemu-app STATIC
  ${RHEMU_FONTES_APP}
  src/app/app.cpp
  src/app/barra.cpp
  src/app/celular.cpp
  src/app/controles.cpp
  src/app/clocks.cpp
  src/app/fundo.cpp
  src/app/qr.cpp
  src/app/registro.cpp
  src/app/relatorio.cpp
  src/app/velocidade.cpp
  src/app/voltar.cpp
  src/video/plano.cpp
  # S7: nuvem e RetroAchievements
  src/rede/http_curl.cpp
  src/rede/json.cpp
  src/nuvem/arquivos.cpp
  src/nuvem/nuvem.cpp
  src/nuvem/embutido.cpp
  src/conquistas/conquistas.cpp
  src/conquistas/fila.cpp
  src/conquistas/gancho_rc.c
  third_party/qrcodegen/qrcodegen.c
)
target_link_libraries(rhemu-app PUBLIC rcheevos rhemu-core)
# v0.4 (D-237): o Teste de velocidade monta os nossos programas pelos ajudantes dos testes (o do disco usa o miniz).
target_include_directories(rhemu-app PRIVATE ${CMAKE_BINARY_DIR}/gerado)
target_include_directories(rhemu-app SYSTEM PRIVATE third_party/libchdr/deps/miniz-3.1.2)
# A ponte para o gancho de desbloqueio do rc_client (D-170) lê os cabeçalhos internos do rcheevos, sem mudá-los.
set_source_files_properties(src/conquistas/gancho_rc.c PROPERTIES INCLUDE_DIRECTORIES
  "${CMAKE_SOURCE_DIR}/third_party/rcheevos/src/client;${CMAKE_SOURCE_DIR}/third_party/rcheevos/src")
# A libcurl: no Switch, a do devkitPro (portlibs; TLS do próprio console). No PC ela é opcional: sem ela o app compila sem
# internet, e os testes usam servidores falsos.
if(RHEMU_ALVO STREQUAL "switch")
  find_path(RHEMU_CURL_INCLUDE curl/curl.h REQUIRED)
  find_library(RHEMU_LIB_CURL curl REQUIRED)
  find_library(RHEMU_LIB_Z z REQUIRED)
  target_compile_definitions(rhemu-app PRIVATE RHEMU_COM_CURL)
  target_include_directories(rhemu-app PRIVATE ${RHEMU_CURL_INCLUDE})
  target_link_libraries(rhemu-app PUBLIC ${RHEMU_LIB_CURL} ${RHEMU_LIB_Z})
elseif(NOT CMAKE_CROSSCOMPILING)
  find_package(CURL QUIET)
  if(CURL_FOUND)
    target_compile_definitions(rhemu-app PRIVATE RHEMU_COM_CURL)
    target_link_libraries(rhemu-app PUBLIC CURL::libcurl)
  endif()
endif()
target_include_directories(rhemu-app SYSTEM PRIVATE third_party/fsr)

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
  # O app do Switch: rhemu.nro (sdmc:/switch/rhemu/rhemu.nro). Vídeo em deko3d; o OpenGL ES do switch-mesa fica de reserva.
  # O switch-mesa vem nos portlibs do devkitPro (pacote switch-mesa, instalado com o devkitPro).
  find_path(RHEMU_EGL_INCLUDE EGL/egl.h REQUIRED)
  foreach(lib GLESv2 EGL glapi drm_nouveau)
    find_library(RHEMU_LIB_${lib} ${lib} REQUIRED)
  endforeach()
  add_executable(rhemu src/switch/main.cpp src/switch/sysclk.cpp src/switch/video_deko.cpp src/switch/video_gl.cpp
                       src/switch/excecao_pilha.c)
  set_source_files_properties(src/switch/excecao_pilha.c PROPERTIES COMPILE_OPTIONS "-fno-lto")
  # S7: os sombreadores do app (src/video), compilados aqui pelo UAM e postos dentro do .nro. O UAM não tem #include: o
  # juntar.cmake põe o FSR 1 da AMD e o dados.glsl dentro de cada um.
  file(GLOB RHEMU_VIDEO_DEPS ${CMAKE_SOURCE_DIR}/src/video/*.glsl ${CMAKE_SOURCE_DIR}/third_party/fsr/*.h ${CMAKE_SOURCE_DIR}/cmake/*.cmake)
  foreach(par "quadro vert kQuadroVert" "jogo frag kJogoFrag" "easu frag kEasuFrag" "rcas frag kRcasFrag" "tela frag kTelaFrag")
    separate_arguments(par UNIX_COMMAND "${par}")
    list(GET par 0 nome)
    list(GET par 1 estagio)
    list(GET par 2 simbolo)
    set(fonte ${CMAKE_SOURCE_DIR}/src/video/${nome}.${estagio})
    set(pronto ${CMAKE_BINARY_DIR}/video_${nome})
    add_custom_command(
      OUTPUT ${pronto}.cpp
      COMMAND ${CMAKE_COMMAND} -DENTRA=${fonte} -DSAI=${pronto}.${estagio}
              "-DPASTAS=${CMAKE_SOURCE_DIR}/src/video|${CMAKE_SOURCE_DIR}/third_party/fsr" -P ${CMAKE_SOURCE_DIR}/cmake/juntar.cmake
      COMMAND ${RHEMU_UAM} -s ${estagio} -o ${pronto}.dksh ${pronto}.${estagio}
      COMMAND ${CMAKE_COMMAND} -DENTRA=${pronto}.dksh -DSAI=${pronto}.cpp -DNOME=${simbolo} -P ${CMAKE_SOURCE_DIR}/cmake/embutir.cmake
      DEPENDS ${fonte} ${RHEMU_VIDEO_DEPS}
      VERBATIM)
    target_sources(rhemu PRIVATE ${pronto}.cpp)
  endforeach()
  # Prompt U1: o tv.glsl também vai, em texto, para o OpenGL de reserva (video_gl.cpp), que compila os filtros ao abrir.
  add_custom_command(
    OUTPUT ${CMAKE_BINARY_DIR}/video_tv_texto.cpp
    COMMAND ${CMAKE_COMMAND} -DENTRA=${CMAKE_SOURCE_DIR}/src/video/tv.glsl -DSAI=${CMAKE_BINARY_DIR}/video_tv_texto.cpp -DNOME=kTvGlsl
            -P ${CMAKE_SOURCE_DIR}/cmake/embutir.cmake
    DEPENDS ${CMAKE_SOURCE_DIR}/src/video/tv.glsl ${CMAKE_SOURCE_DIR}/cmake/embutir.cmake
    VERBATIM)
  target_sources(rhemu PRIVATE ${CMAKE_BINARY_DIR}/video_tv_texto.cpp)
  target_compile_definitions(rhemu PRIVATE RHEMU_VERSAO="${PROJECT_VERSION}")
  target_include_directories(rhemu PRIVATE ${RHEMU_EGL_INCLUDE})
  target_link_libraries(rhemu PRIVATE rhemu-app ${RHEMU_LIB_GLESv2} ${RHEMU_LIB_EGL} ${RHEMU_LIB_glapi}
                        ${RHEMU_LIB_drm_nouveau})
  nx_generate_nacp(rhemu.nacp NAME "RH-Emu" AUTHOR "RH Pack" VERSION "${PROJECT_VERSION}")
  nx_create_nro(rhemu NACP rhemu.nacp)

  nx_generate_nacp(rhemu-headless.nacp NAME "RH-Emu headless" AUTHOR "RH Pack" VERSION "${PROJECT_VERSION}")
  nx_create_nro(rhemu-headless NACP rhemu-headless.nacp)
endif()

# ---------------------------------------------------------------- rhemu/consoles.json (só no PC)
# A lista de consoles que o RH Pack lê, gerada da tabela de src/core/sistemas.cpp a cada build. O arquivo do git
# (rhemu/consoles.json) é conferido pelo teste "consoles"; para trocar: build/rhemu-consoles consoles.json.
if(RHEMU_ALVO STREQUAL "pc")
  add_executable(rhemu-consoles src/tools/consoles.cpp)
  target_link_libraries(rhemu-consoles rhemu-core)
  if(NOT CMAKE_CROSSCOMPILING)
    add_custom_command(TARGET rhemu-consoles POST_BUILD
      COMMAND rhemu-consoles ${CMAKE_BINARY_DIR}/consoles.json VERBATIM)
  endif()
endif()

# ---------------------------------------------------------------- testes (só no PC)
if(RHEMU_ALVO STREQUAL "pc")
  enable_testing()
  add_test(NAME consoles COMMAND rhemu-consoles --conferir ${CMAKE_SOURCE_DIR}/consoles.json)

  add_executable(teste_ir tests/teste_ir.cpp)
  target_link_libraries(teste_ir rhtradutor)
  add_test(NAME ir COMMAND teste_ir)

  add_executable(teste_jit tests/teste_jit.cpp)
  target_link_libraries(teste_jit rhemu-core)
  # Em partes: no qemu o teste inteiro levava ~8 min numa thread só.
  add_test(NAME jit COMMAND teste_jit ${CMAKE_SOURCE_DIR}/tests/externos so-cpu)
  foreach(k 1 2 3 4 5)
    add_test(NAME jit-ir${k} COMMAND teste_jit ${CMAKE_SOURCE_DIR}/tests/externos ir${k})
  endforeach()
  set_tests_properties(jit PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1500)

  # Laços de espera (D-245): nos processadores e nos consoles inteiros, com programas montados no próprio teste.
  add_executable(teste_espera tests/teste_espera.cpp)
  target_link_libraries(teste_espera rhemu-core chdr)
  add_test(NAME espera-cpu COMMAND teste_espera cpu)
  set_tests_properties(espera-cpu PROPERTIES TIMEOUT 900)
  foreach(c gba nds n64 dc saturn ps1 psp)
    add_test(NAME espera-${c} COMMAND teste_espera console ${CMAKE_BINARY_DIR}/tmp-espera-${c} ${CMAKE_SOURCE_DIR}/tests/externos ${c})
    set_tests_properties(espera-${c} PROPERTIES TIMEOUT 900)
  endforeach()

  add_executable(teste_nes tests/teste_nes.cpp)
  target_link_libraries(teste_nes rhemu-core)
  foreach(p cpus comparar quadros)
    add_test(NAME nes-${p} COMMAND teste_nes ${CMAKE_SOURCE_DIR}/tests/externos ${p})
    set_tests_properties(nes-${p} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1500)
  endforeach()
  add_executable(teste_mappers tests/teste_mappers.cpp)
  target_link_libraries(teste_mappers rhemu-core)
  foreach(p classe acaso roms)
    add_test(NAME nes-mappers-${p} COMMAND teste_mappers ${CMAKE_SOURCE_DIR}/tests/externos ${p})
    set_tests_properties(nes-mappers-${p} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1500)
  endforeach()

  # S3: cache em disco e thread de tradução; a mesma ROM livre duas vezes (a 2ª com menos quadros > 33 ms).
  add_executable(teste_cache tests/teste_cache.cpp)
  target_link_libraries(teste_cache rhemu-core)
  # No ARM64 (qemu) a comparação dos quadros acima de 33 ms é exigida, com a IR interpretada (D-64).
  if(CMAKE_CROSSCOMPILING)
    set(RHEMU_CACHE_ARGS 120 exigir ir)
  else()
    set(RHEMU_CACHE_ARGS 120 medir)
  endif()
  add_test(NAME cache COMMAND teste_cache ${CMAKE_SOURCE_DIR}/tests/externos ${CMAKE_BINARY_DIR}/tmp-cache
           ${RHEMU_CACHE_ARGS})
  set_tests_properties(cache PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1500)

  # S3b: leitor de jogos, Pré-converter (pré-convertida, a ROM de estresse tem menos quadros > 33 ms) e
  # Otimizar jogos. Como no "cache", a comparação dos quadros é exigida no ARM64 (qemu, IR interpretada).
  add_executable(teste_preconverter tests/teste_preconverter.cpp)
  target_link_libraries(teste_preconverter rhemu-core)
  if(CMAKE_CROSSCOMPILING)
    set(RHEMU_PRE_ARGS 3600 exigir ir)
  else()
    set(RHEMU_PRE_ARGS 7200 medir)
  endif()
  add_test(NAME preconverter COMMAND teste_preconverter ${CMAKE_SOURCE_DIR}/tests/externos
           ${CMAKE_BINARY_DIR}/tmp-preconverter ${RHEMU_PRE_ARGS})
  set_tests_properties(preconverter PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1500)

  # S7: Pré-converter nos outros consoles (D-114).
  add_executable(teste_preconverter_todos tests/teste_preconverter_todos.cpp)
  target_link_libraries(teste_preconverter_todos rhemu-core chdr)
  foreach(grupo "2d snes gb gbc sms gg md outros" "gba gba" "ps1 ps1" "3d ps2 psp n64 nds dc saturn")
    separate_arguments(grupo UNIX_COMMAND "${grupo}")
    list(POP_FRONT grupo nome)
    add_test(NAME preconverter-${nome} COMMAND teste_preconverter_todos ${CMAKE_SOURCE_DIR}/tests/externos ${CMAKE_BINARY_DIR}/tmp-pre-${nome}
             ${CMAKE_BINARY_DIR}/tmp-snes/teste-snes.sfc ${grupo})
    set_tests_properties(preconverter-${nome} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1500)
  endforeach()
  set_tests_properties(preconverter-2d PROPERTIES FIXTURES_REQUIRED cartucho_snes)

  # S4: tradutor do MIPS R3000A (SingleStepTests/r3000 e um programa aleatório, com o modo de comparação).
  add_executable(teste_r3000 tests/teste_r3000.cpp)
  target_link_libraries(teste_r3000 rhemu-core)
  if(CMAKE_CROSSCOMPILING)
    set(RHEMU_R3000_ARGS 400 10)
  else()
    set(RHEMU_R3000_ARGS 1000 20)
  endif()
  add_test(NAME r3000 COMMAND teste_r3000 ${CMAKE_SOURCE_DIR}/tests/externos ${RHEMU_R3000_ARGS})
  set_tests_properties(r3000 PROPERTIES TIMEOUT 1500)

  # S4: tradutor do ARM7TDMI (jsmolka/gba-tests e programas aleatórios ARM/Thumb, com o modo de comparação).
  add_executable(teste_arm7 tests/teste_arm7.cpp)
  target_link_libraries(teste_arm7 rhemu-core)
  if(CMAKE_CROSSCOMPILING)
    set(RHEMU_ARM7_ARGS 60)
  else()
    set(RHEMU_ARM7_ARGS 300)
  endif()
  add_test(NAME arm7 COMMAND teste_arm7 ${CMAKE_SOURCE_DIR}/tests/externos ${RHEMU_ARM7_ARGS})
  set_tests_properties(arm7 PROPERTIES TIMEOUT 1500)

  # S4: tradutor do 65C816 (SingleStepTests/65816 com o modo de comparação; referência = CPU do LakeSnes).
  add_executable(teste_65816 tests/teste_65816.cpp)
  target_link_libraries(teste_65816 rhemu-core)
  if(CMAKE_CROSSCOMPILING)
    set(RHEMU_65816_ARGS 8)
  else()
    set(RHEMU_65816_ARGS 1000)
  endif()
  add_test(NAME 65816 COMMAND teste_65816 ${CMAKE_SOURCE_DIR}/tests/externos ${RHEMU_65816_ARGS})
  set_tests_properties(65816 PROPERTIES TIMEOUT 1500)
  # S4: tradutor do Z80 (SingleStepTests/z80 com o modo de comparação; referência = z80.h do floooh/chips).
  add_executable(teste_z80 tests/teste_z80.cpp)
  target_link_libraries(teste_z80 rhemu-core)
  if(CMAKE_CROSSCOMPILING)
    set(RHEMU_Z80_ARGS 3)
  else()
    set(RHEMU_Z80_ARGS 1000)
  endif()
  add_test(NAME z80 COMMAND teste_z80 ${CMAKE_SOURCE_DIR}/tests/externos ${RHEMU_Z80_ARGS})
  set_tests_properties(z80 PROPERTIES TIMEOUT 1500)
  # S4: tradutor do SM83 (Game Boy; SingleStepTests/sm83 com o modo de comparação; referência própria).
  add_executable(teste_sm83 tests/teste_sm83.cpp)
  target_link_libraries(teste_sm83 rhemu-core)
  if(CMAKE_CROSSCOMPILING)
    set(RHEMU_SM83_ARGS 3)
  else()
    set(RHEMU_SM83_ARGS 1000)
  endif()
  add_test(NAME sm83 COMMAND teste_sm83 ${CMAKE_SOURCE_DIR}/tests/externos ${RHEMU_SM83_ARGS})
  set_tests_properties(sm83 PROPERTIES TIMEOUT 1500)
  # S4: tradutor do 68000 (SingleStepTests/680x0 com o modo de comparação; referência = Musashi).
  add_executable(teste_68000 tests/teste_68000.cpp)
  target_link_libraries(teste_68000 rhemu-core)
  if(CMAKE_CROSSCOMPILING)
    set(RHEMU_68000_ARGS 3)
  else()
    set(RHEMU_68000_ARGS 1000)
  endif()
  add_test(NAME 68000 COMMAND teste_68000 ${CMAKE_SOURCE_DIR}/tests/externos ${RHEMU_68000_ARGS})
  set_tests_properties(68000 PROPERTIES TIMEOUT 1500)

  # S5: tradutores dos consoles 3D, com o modo de comparação (no ARM64 pelo qemu, menos programas).
  if(CMAKE_CROSSCOMPILING)
    set(RHEMU_S5_ARGS 12)
  else()
    set(RHEMU_S5_ARGS 60)
  endif()
  add_executable(teste_allegrex tests/teste_allegrex.cpp)
  target_link_libraries(teste_allegrex rhemu-core)
  add_test(NAME allegrex COMMAND teste_allegrex ${RHEMU_S5_ARGS})
  set_tests_properties(allegrex PROPERTIES TIMEOUT 900)
  add_executable(teste_vr4300 tests/teste_vr4300.cpp)
  target_link_libraries(teste_vr4300 rhemu-core)
  add_test(NAME vr4300 COMMAND teste_vr4300 ${CMAKE_SOURCE_DIR}/tests/dados/vr4300-ouro.txt ${RHEMU_S5_ARGS})
  set_tests_properties(vr4300 PROPERTIES TIMEOUT 900)
  # DS e 3DS: gabarito do qemu e programas aleatórios.
  # S6: Emotion Engine (PS2).
  add_executable(teste_ee tests/teste_ee.cpp)
  target_link_libraries(teste_ee rhemu-core)
  add_test(NAME ee COMMAND teste_ee ${RHEMU_S5_ARGS})
  set_tests_properties(ee PROPERTIES TIMEOUT 1500)
  add_executable(teste_ps2 tests/teste_ps2.cpp)
  target_link_libraries(teste_ps2 rhemu-core)
  foreach(parte cpu dma kernel memory gs vu)
    add_test(NAME ps2-${parte} COMMAND teste_ps2 ${CMAKE_SOURCE_DIR}/tests/externos/ps2autotests/tests ${parte}/ --lista ${CMAKE_SOURCE_DIR}/tests/ps2_conhecidos.txt)
    set_tests_properties(ps2-${parte} PROPERTIES TIMEOUT 1800)
  endforeach()
  # Os mesmos programas com a VU1 e o GS na thread deles (D-105), nas partes em que ela muda o caminho.
  foreach(parte dma gs vu)
    add_test(NAME ps2-${parte}-thread COMMAND teste_ps2 ${CMAKE_SOURCE_DIR}/tests/externos/ps2autotests/tests ${parte}/ --thread --lista ${CMAKE_SOURCE_DIR}/tests/ps2_conhecidos.txt)
    set_tests_properties(ps2-${parte}-thread PROPERTIES TIMEOUT 1800)
  endforeach()
  # O console inteiro pelo núcleo do app, com um disco nosso: vídeo, som, controle e leitura do disco.
  add_executable(teste_ps2_disco tests/teste_ps2_disco.cpp)
  target_link_libraries(teste_ps2_disco rhemu-core)
  add_test(NAME ps2-disco COMMAND teste_ps2_disco ${CMAKE_BINARY_DIR}/tmp-ps2 ${CMAKE_SOURCE_DIR}/src/core/ps2/gs.comp)
  set_tests_properties(ps2-disco PROPERTIES TIMEOUT 900)
  # Prompt P1: as buscas na memória do kernel antes do SIF ("ps2-kernel" já é a parte do ps2autotests).
  add_executable(teste_ps2_kernel tests/teste_ps2_kernel.cpp)
  target_link_libraries(teste_ps2_kernel rhemu-core)
  add_test(NAME ps2-busca COMMAND teste_ps2_kernel ${CMAKE_BINARY_DIR}/tmp-ps2-kernel)
  set_tests_properties(ps2-busca PROPERTIES TIMEOUT 900)
  # Prompt P2: as chamadas que o jogo troca, os tratadores que não voltam, as chamadas 0 e 1 e a parada.
  add_executable(teste_ps2_remendo tests/teste_ps2_remendo.cpp)
  target_link_libraries(teste_ps2_remendo rhemu-core)
  add_test(NAME ps2-remendo COMMAND teste_ps2_remendo ${CMAKE_BINARY_DIR}/tmp-ps2-remendo)
  set_tests_properties(ps2-remendo PROPERTIES TIMEOUT 1500)
  add_executable(teste_ipu tests/teste_ipu.cpp)
  target_link_libraries(teste_ipu rhemu-core)
  add_test(NAME ipu COMMAND teste_ipu)
  add_executable(teste_imagens tests/teste_imagens.cpp)
  target_link_libraries(teste_imagens rhemu-core chdr)
  add_test(NAME imagens COMMAND teste_imagens ${CMAKE_BINARY_DIR}/tmp-imagens ${CMAKE_SOURCE_DIR}/tests/externos)
  set_tests_properties(imagens PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
  add_executable(teste_formatos tests/teste_formatos.cpp)
  target_link_libraries(teste_formatos rhemu-core chdr)
  add_test(NAME formatos COMMAND teste_formatos ${CMAKE_BINARY_DIR}/tmp-formatos)
  add_executable(teste_discos tests/teste_discos.cpp)
  target_link_libraries(teste_discos rhemu-core chdr)
  add_test(NAME discos COMMAND teste_discos ${CMAKE_BINARY_DIR}/tmp-discos)
  set_tests_properties(formatos discos PROPERTIES TIMEOUT 600)
  add_executable(teste_ps2_video tests/teste_ps2_video.cpp)
  target_link_libraries(teste_ps2_video rhemu-core)
  add_test(NAME ps2-video COMMAND teste_ps2_video ${CMAKE_BINARY_DIR}/tmp-ps2-video)
  set_tests_properties(ps2-video PROPERTIES TIMEOUT 900)
  add_executable(teste_gs_rapido tests/teste_gs_rapido.cpp)
  target_link_libraries(teste_gs_rapido rhemu-core)
  add_test(NAME gs-rapido COMMAND teste_gs_rapido)
  set_tests_properties(gs-rapido PROPERTIES TIMEOUT 1200)
  add_executable(teste_vif_unpack tests/teste_vif_unpack.cpp)
  target_link_libraries(teste_vif_unpack rhemu-core)
  add_test(NAME vif-unpack COMMAND teste_vif_unpack)
  add_executable(teste_iop tests/teste_iop.cpp)
  target_link_libraries(teste_iop rhemu-core)
  add_test(NAME iop COMMAND teste_iop ${CMAKE_SOURCE_DIR}/tests/externos/ps2autotests/tests)
  set_tests_properties(iop PROPERTIES TIMEOUT 600)
  add_executable(teste_vu tests/teste_vu.cpp)
  target_link_libraries(teste_vu rhemu-core)
  add_test(NAME vu COMMAND teste_vu ${RHEMU_S5_ARGS})
  set_tests_properties(vu PROPERTIES TIMEOUT 1500)
  add_executable(teste_arm_novas tests/teste_arm_novas.cpp)
  target_link_libraries(teste_arm_novas rhemu-core)
  add_test(NAME arm_novas COMMAND teste_arm_novas ${CMAKE_SOURCE_DIR}/tests/dados ${RHEMU_S5_ARGS})
  set_tests_properties(arm_novas PROPERTIES TIMEOUT 900)
  add_executable(teste_sh tests/teste_sh.cpp)
  target_link_libraries(teste_sh rhemu-core)
  add_test(NAME sh COMMAND teste_sh ${CMAKE_SOURCE_DIR}/tests/externos/sh4 ${RHEMU_S5_ARGS})
  set_tests_properties(sh PROPERTIES TIMEOUT 900)

  add_executable(teste_psp tests/teste_psp.cpp)
  target_link_libraries(teste_psp rhemu-core)
  add_executable(teste_psp_cifra tests/teste_psp_cifra.cpp)   # D-375: ~PSP e saves cifrados, com um programa nosso
  target_include_directories(teste_psp_cifra SYSTEM PRIVATE third_party/libchdr/deps/miniz-3.1.2)
  target_link_libraries(teste_psp_cifra rhemu-core ppsspp-crypto chdr)
  add_executable(teste_psp_imagem tests/teste_psp_imagem.cpp)   # D-568: listas do GE, a rede da imagem e a CPU parada, com programas nossos
  target_link_libraries(teste_psp_imagem rhemu-core)
  add_test(NAME psp-imagem COMMAND teste_psp_imagem ${CMAKE_BINARY_DIR}/tmp-psp-imagem)
  add_test(NAME psp-cifra COMMAND teste_psp_cifra ${CMAKE_BINARY_DIR}/tmp-psp-cifra)
  # Programas de teste livres rodados num PSP de verdade (pspautotests): a lista dos que têm de bater linha a linha.
  set(PSP_T teste_psp ${CMAKE_SOURCE_DIR}/tests/externos/pspautotests/tests)
  set(PSP_L ${CMAKE_SOURCE_DIR}/tests/dados)
  add_executable(teste_psp_midia tests/teste_psp_midia.cpp)   # D-390: sceAac e sceVideocodec
  target_include_directories(teste_psp_midia PRIVATE include)
  target_link_libraries(teste_psp_midia rhemu-core)
  add_test(NAME psp-midia COMMAND teste_psp_midia ${CMAKE_SOURCE_DIR}/tests/externos/pspautotests/tests)
  if(CMAKE_CROSSCOMPILING)
    add_test(NAME psp COMMAND ${PSP_T} ${CMAKE_BINARY_DIR}/tmp-psp @${PSP_L}/psp-curta.txt)
  else()
    foreach(k 0 1 2 3)
      add_test(NAME psp-${k} COMMAND ${PSP_T} ${CMAKE_BINARY_DIR}/tmp-psp-${k} --parte ${k} 4 @${PSP_L}/psp-aprovados.txt)
      set_tests_properties(psp-${k} PROPERTIES TIMEOUT 900)
    endforeach()
    add_test(NAME psp COMMAND ${PSP_T} ${CMAKE_BINARY_DIR}/tmp-psp --comparar @${PSP_L}/psp-curta.txt)
    add_test(NAME psp-estado COMMAND ${PSP_T} ${CMAKE_BINARY_DIR}/tmp-psp-estado --estado @${PSP_L}/psp-aprovados.txt)
    set_tests_properties(psp-estado PROPERTIES TIMEOUT 900)
  endif()
  set_tests_properties(psp PROPERTIES TIMEOUT 1500)

  # Prompt 5 (v0.3): o N64 inteiro com programas livres (PeterLemon/N64), uma ROM nossa e o tradutor contra o interpretador.
  add_executable(teste_n64 tests/teste_n64.cpp)
  target_link_libraries(teste_n64 rhemu-core)
  set(N64_P ${CMAKE_SOURCE_DIR}/tests/externos/n64)
  add_test(NAME n64 COMMAND teste_n64 console ${CMAKE_BINARY_DIR}/tmp-n64)
  # D-416: microcódigos sorteados e os programas do RSP, pelo tradutor e comparando.
  add_test(NAME n64-rsp COMMAND teste_n64 rsp ${CMAKE_BINARY_DIR}/tmp-n64 $<IF:$<BOOL:${CMAKE_CROSSCOMPILING}>,4000,20000>)
  foreach(k 0 1 2 3)
    add_test(NAME n64-rsp-programas-${k} COMMAND teste_n64 rsp-programas ${CMAKE_BINARY_DIR}/tmp-n64 ${N64_P} ${CMAKE_SOURCE_DIR}/tests/dados/n64.txt --parte ${k} $<IF:$<BOOL:${CMAKE_CROSSCOMPILING}>,24,4>)
    list(APPEND n64_rsp n64-rsp-programas-${k})
  endforeach()
  if(CMAKE_CROSSCOMPILING)
    add_test(NAME n64-programas COMMAND teste_n64 lista ${CMAKE_BINARY_DIR}/tmp-n64 ${N64_P} ${CMAKE_SOURCE_DIR}/tests/dados/n64.txt --parte 0 8)
    add_test(NAME n64-comparar COMMAND teste_n64 comparar ${CMAKE_BINARY_DIR}/tmp-n64 ${N64_P} ${CMAKE_SOURCE_DIR}/tests/dados/n64.txt --parte 0 40)
    set(n64_testes n64 n64-rsp ${n64_rsp} n64-programas n64-comparar)
  else()
    foreach(k 0 1 2 3)
      add_test(NAME n64-programas-${k} COMMAND teste_n64 lista ${CMAKE_BINARY_DIR}/tmp-n64 ${N64_P} ${CMAKE_SOURCE_DIR}/tests/dados/n64.txt --parte ${k} 4)
    endforeach()
    add_test(NAME n64-comparar COMMAND teste_n64 comparar ${CMAKE_BINARY_DIR}/tmp-n64 ${N64_P} ${CMAKE_SOURCE_DIR}/tests/dados/n64.txt --parte 0 10)
    set(n64_testes n64 n64-rsp ${n64_rsp} n64-programas-0 n64-programas-1 n64-programas-2 n64-programas-3 n64-comparar)
  endif()
  set_tests_properties(${n64_testes} PROPERTIES TIMEOUT 900)

  # E o DS inteiro, com uma ROM nossa: 72 cenas conferidas pelo hash, console e o tradutor contra o interpretador.
  add_executable(teste_nds tests/teste_nds.cpp)
  target_link_libraries(teste_nds rhemu-core)
  set(NDS_L ${CMAKE_SOURCE_DIR}/tests/dados/nds.txt)
  if(CMAKE_CROSSCOMPILING)
    set(nds_partes 8 18)
  else()
    set(nds_partes 1 6)
  endif()
  list(GET nds_partes 0 nds_c)
  list(GET nds_partes 1 nds_d)
  add_test(NAME nds COMMAND teste_nds console ${CMAKE_BINARY_DIR}/tmp-nds tradutor)
  add_test(NAME nds-interpretador COMMAND teste_nds console ${CMAKE_BINARY_DIR}/tmp-nds-i interpretador)
  add_test(NAME nds-cenas COMMAND teste_nds cenas ${CMAKE_BINARY_DIR}/tmp-nds-cenas ${NDS_L} --parte 0 ${nds_c})
  add_test(NAME nds-comparar COMMAND teste_nds comparar ${CMAKE_BINARY_DIR}/tmp-nds-comparar ${NDS_L} --parte 1 ${nds_d})
  set_tests_properties(nds nds-interpretador nds-cenas nds-comparar PROPERTIES TIMEOUT 900)

  # E o Dreamcast, com um programa nosso: 72 cenas, console, discos e o tradutor contra o interpretador.
  add_executable(teste_dc tests/teste_dc.cpp)
  target_link_libraries(teste_dc rhemu-core chdr)
  set(DC_L ${CMAKE_SOURCE_DIR}/tests/dados/dc.txt)
  if(CMAKE_CROSSCOMPILING)
    set(dc_partes 9 24)
  else()
    set(dc_partes 1 7)
  endif()
  list(GET dc_partes 0 dc_c)
  list(GET dc_partes 1 dc_d)
  add_test(NAME dc COMMAND teste_dc console ${CMAKE_BINARY_DIR}/tmp-dc tradutor)
  add_test(NAME dc-interpretador COMMAND teste_dc console ${CMAKE_BINARY_DIR}/tmp-dc-i interpretador)
  foreach(m tradutor interpretador comparar)
    add_test(NAME dc-mmu-${m} COMMAND teste_dc mmu ${CMAKE_BINARY_DIR}/tmp-dc-mmu-${m} ${m})
  endforeach()
  add_test(NAME dc-disco COMMAND teste_dc disco ${CMAKE_BINARY_DIR}/tmp-dc-disco)
  add_test(NAME dc-cenas COMMAND teste_dc cenas ${CMAKE_BINARY_DIR}/tmp-dc-cenas ${DC_L} --parte 0 ${dc_c})
  add_test(NAME dc-comparar COMMAND teste_dc comparar ${CMAKE_BINARY_DIR}/tmp-dc-comparar ${DC_L} --parte 1 ${dc_d})
  set_tests_properties(dc dc-interpretador dc-disco dc-cenas dc-comparar PROPERTIES TIMEOUT 900)

  # E o Saturn, do mesmo jeito.
  add_executable(teste_sat tests/teste_sat.cpp)
  target_link_libraries(teste_sat rhemu-core chdr)
  set(SAT_L ${CMAKE_SOURCE_DIR}/tests/dados/sat.txt)
  add_test(NAME sat COMMAND teste_sat console ${CMAKE_BINARY_DIR}/tmp-sat tradutor)
  add_test(NAME sat-interpretador COMMAND teste_sat console ${CMAKE_BINARY_DIR}/tmp-sat-i interpretador)
  add_test(NAME sat-cartucho COMMAND teste_sat cartucho ${CMAKE_BINARY_DIR}/tmp-sat-cartucho)
  add_test(NAME sat-espera COMMAND teste_sat espera ${CMAKE_BINARY_DIR}/tmp-sat-espera)
  add_test(NAME sat-disco COMMAND teste_sat disco ${CMAKE_BINARY_DIR}/tmp-sat-disco)
  math(EXPR sat_c "${dc_c} * 2")
  foreach(p 0 1)   # em duas metades, para rodarem ao mesmo tempo
    add_test(NAME sat-cenas-${p} COMMAND teste_sat cenas ${CMAKE_BINARY_DIR}/tmp-sat-cenas ${SAT_L} --parte ${p} ${sat_c})
  endforeach()
  add_test(NAME sat-comparar COMMAND teste_sat comparar ${CMAKE_BINARY_DIR}/tmp-sat-comparar ${SAT_L} --parte 1 ${dc_d})
  set_tests_properties(sat sat-interpretador sat-disco sat-cenas-0 sat-cenas-1 sat-comparar PROPERTIES TIMEOUT 900)

  # Prompt 5 (v0.4.2): a segunda thread de vídeo destes quatro. Os testes de cima rodam com ela (o de fábrica); estes repetem com
  # video_thread=0, com os mesmos hashes (D-407), e o teste_video_thread cuida do estado salvo, do voltar no tempo e da placa que falha.
  add_test(NAME nds-t0 COMMAND teste_nds console ${CMAKE_BINARY_DIR}/tmp-nds-t0 tradutor)
  add_test(NAME nds-cenas-t0 COMMAND teste_nds cenas ${CMAKE_BINARY_DIR}/tmp-nds-cenas-t0 ${NDS_L} --parte 0 ${nds_c})
  add_test(NAME dc-t0 COMMAND teste_dc console ${CMAKE_BINARY_DIR}/tmp-dc-t0 tradutor)
  add_test(NAME dc-cenas-t0 COMMAND teste_dc cenas ${CMAKE_BINARY_DIR}/tmp-dc-cenas-t0 ${DC_L} --parte 0 ${dc_c})
  add_test(NAME sat-t0 COMMAND teste_sat console ${CMAKE_BINARY_DIR}/tmp-sat-t0 tradutor)
  foreach(p 0 1)
    add_test(NAME sat-cenas-t0-${p} COMMAND teste_sat cenas ${CMAKE_BINARY_DIR}/tmp-sat-cenas-t0 ${SAT_L} --parte ${p} ${sat_c})
  endforeach()
  add_test(NAME psp-t0 COMMAND ${PSP_T} ${CMAKE_BINARY_DIR}/tmp-psp-t0 @${PSP_L}/psp-curta.txt)
  add_test(NAME n64-t0 COMMAND teste_n64 console ${CMAKE_BINARY_DIR}/tmp-n64-t0)   # D-423
  add_test(NAME n64-programas-t0 COMMAND teste_n64 lista ${CMAKE_BINARY_DIR}/tmp-n64-t0 ${CMAKE_SOURCE_DIR}/tests/externos/n64
           ${CMAKE_SOURCE_DIR}/tests/dados/n64.txt --parte 0 $<IF:$<BOOL:${CMAKE_CROSSCOMPILING}>,8,4>)
  set_tests_properties(n64-t0 n64-programas-t0 nds-t0 nds-cenas-t0 dc-t0 dc-cenas-t0 sat-t0 sat-cenas-t0-0 sat-cenas-t0-1 psp-t0
                       PROPERTIES TIMEOUT 1500 ENVIRONMENT RHEMU_TESTE_VIDEO_THREAD=0)
  add_executable(teste_video_thread tests/teste_video_thread.cpp)
  target_link_libraries(teste_video_thread rhemu-app)
  if(CMAKE_CROSSCOMPILING)
    set(vt_q 45)
  else()
    set(vt_q 90)
  endif()
  foreach(c nds dc saturn psp n64)
    add_test(NAME video-thread-${c} COMMAND teste_video_thread ${CMAKE_BINARY_DIR}/tmp-video-thread-${c}
             ${CMAKE_SOURCE_DIR}/tests/externos/pspautotests --quadros ${vt_q} ${c})
    set_tests_properties(video-thread-${c} PROPERTIES TIMEOUT 900)
  endforeach()

  # Prompt O: cada otimização ligada e desligada, e o modo Exato sem mudar nada.
  add_executable(teste_otimizacoes tests/teste_otimizacoes.cpp)
  target_link_libraries(teste_otimizacoes rhemu-app chdr)
  target_compile_definitions(teste_otimizacoes PRIVATE RHEMU_FONTE="${CMAKE_SOURCE_DIR}")
  add_test(NAME otimizacoes-perfis COMMAND teste_otimizacoes ${CMAKE_BINARY_DIR}/tmp-otimizacoes-perfis ${CMAKE_SOURCE_DIR}/tests/externos perfis)
  foreach(c nes snes gb gbc gba md sms ps1 ps2 psp n64 nds dc saturn)
    add_test(NAME otimizacoes-${c} COMMAND teste_otimizacoes ${CMAKE_BINARY_DIR}/tmp-otimizacoes-${c} ${CMAKE_SOURCE_DIR}/tests/externos
             --quadros ${vt_q} ${c})
    set_tests_properties(otimizacoes-${c} PROPERTIES TIMEOUT 1500)
  endforeach()

  # O ubershader (o mesmo arquivo que o UAM compila para o Switch) num OpenGL por software, contra o desenhista por
  # software. Sem EGL na máquina, o teste é pulado (77); o ARM64 e o Windows não têm.
  find_library(RHEMU_LIB_EGL_PC EGL)
  find_path(RHEMU_EGL_INC EGL/egl.h)
  if(RHEMU_LIB_EGL_PC AND RHEMU_EGL_INC AND NOT CMAKE_CROSSCOMPILING)
    add_executable(teste_g3d tests/teste_g3d.cpp)
    target_include_directories(teste_g3d PRIVATE ${RHEMU_EGL_INC})
    target_link_libraries(teste_g3d rhemu-core ${RHEMU_LIB_EGL_PC})
    add_test(NAME g3d COMMAND teste_g3d ${CMAKE_SOURCE_DIR}/src/core/g3d/ubershader.comp)
    set_tests_properties(g3d PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
    # S7: os sombreadores do app (src/video), juntados como no build do Switch.
    set(prontos)
    foreach(arq quadro.vert jogo.frag easu.frag rcas.frag tela.frag)
      file(GLOB deps ${CMAKE_SOURCE_DIR}/src/video/*.glsl ${CMAKE_SOURCE_DIR}/third_party/fsr/*.h)
      add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/video/video_${arq}
        COMMAND ${CMAKE_COMMAND} -DENTRA=${CMAKE_SOURCE_DIR}/src/video/${arq} -DSAI=${CMAKE_BINARY_DIR}/video/video_${arq}
                "-DPASTAS=${CMAKE_SOURCE_DIR}/src/video|${CMAKE_SOURCE_DIR}/third_party/fsr" -P ${CMAKE_SOURCE_DIR}/cmake/juntar.cmake
        DEPENDS ${CMAKE_SOURCE_DIR}/src/video/${arq} ${CMAKE_SOURCE_DIR}/cmake/juntar.cmake ${deps} VERBATIM)
      list(APPEND prontos ${CMAKE_BINARY_DIR}/video/video_${arq})
    endforeach()
    add_executable(teste_video tests/teste_video.cpp ${prontos})
    target_include_directories(teste_video PRIVATE ${RHEMU_EGL_INC})
    target_link_libraries(teste_video rhemu-app ${RHEMU_LIB_EGL_PC})
    add_test(NAME video COMMAND teste_video ${CMAKE_BINARY_DIR}/video ${CMAKE_SOURCE_DIR}/src/video)
    set_tests_properties(video PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
    # S6: o mesmo para o GS do PS2.
    add_executable(teste_gs tests/teste_gs.cpp)
    target_include_directories(teste_gs PRIVATE ${RHEMU_EGL_INC})
    target_link_libraries(teste_gs rhemu-core ${RHEMU_LIB_EGL_PC})
    add_executable(teste_rdp tests/teste_rdp.cpp)
    target_include_directories(teste_rdp PRIVATE ${RHEMU_EGL_INC})
    target_link_libraries(teste_rdp rhemu-core ${RHEMU_LIB_EGL_PC})
    add_test(NAME rdp-placa COMMAND teste_rdp ${CMAKE_SOURCE_DIR}/src/core)
    set_tests_properties(rdp-placa PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
    add_executable(teste_nds_raster tests/teste_nds_raster.cpp)
    target_include_directories(teste_nds_raster PRIVATE ${RHEMU_EGL_INC})
    target_link_libraries(teste_nds_raster rhemu-core ${RHEMU_LIB_EGL_PC})
    add_test(NAME nds-raster-placa COMMAND teste_nds_raster ${CMAKE_SOURCE_DIR}/src/core)
    set_tests_properties(nds-raster-placa PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
    add_executable(teste_dc_pvr tests/teste_dc_pvr.cpp)
    target_include_directories(teste_dc_pvr PRIVATE ${RHEMU_EGL_INC})
    target_link_libraries(teste_dc_pvr rhemu-core ${RHEMU_LIB_EGL_PC})
    add_test(NAME dc-pvr-placa COMMAND teste_dc_pvr ${CMAKE_SOURCE_DIR}/src/core)
    set_tests_properties(dc-pvr-placa PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
    add_executable(teste_sat_placa tests/teste_sat_placa.cpp)
    target_include_directories(teste_sat_placa PRIVATE ${RHEMU_EGL_INC})
    target_link_libraries(teste_sat_placa rhemu-core ${RHEMU_LIB_EGL_PC})
    add_test(NAME sat-placa COMMAND teste_sat_placa ${CMAKE_SOURCE_DIR}/src/core)
    set_tests_properties(sat-placa PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
    add_test(NAME gs-placa COMMAND teste_gs ${CMAKE_SOURCE_DIR}/src/core/ps2/gs.comp)
    set_tests_properties(gs-placa PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
    add_executable(teste_gs_casos tests/teste_gs_casos.cpp)
    target_compile_definitions(teste_gs_casos PRIVATE RHEMU_TEM_EGL)
    target_include_directories(teste_gs_casos PRIVATE ${RHEMU_EGL_INC})
    target_link_libraries(teste_gs_casos rhemu-core ${RHEMU_LIB_EGL_PC})
    add_test(NAME gs-casos COMMAND teste_gs_casos ${CMAKE_SOURCE_DIR}/src/core/ps2/gs.comp 16)
    set_tests_properties(gs-casos PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
    target_compile_definitions(teste_ps2_disco PRIVATE RHEMU_TEM_EGL)
    target_include_directories(teste_ps2_disco PRIVATE ${RHEMU_EGL_INC})
    target_link_libraries(teste_ps2_disco ${RHEMU_LIB_EGL_PC})
    target_compile_definitions(teste_n64 PRIVATE RHEMU_COM_EGL)
    target_include_directories(teste_n64 PRIVATE ${RHEMU_EGL_INC})
    target_link_libraries(teste_n64 ${RHEMU_LIB_EGL_PC})
    foreach(k 0 1)
      add_test(NAME n64-placa-${k} COMMAND teste_n64 placa ${CMAKE_BINARY_DIR}/tmp-n64 ${N64_P} ${CMAKE_SOURCE_DIR}/tests/dados/n64.txt ${CMAKE_SOURCE_DIR}/src/core --parte ${k} 2)
      set_tests_properties(n64-placa-${k} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 900)
    endforeach()
    target_compile_definitions(teste_nds PRIVATE RHEMU_COM_EGL)
    target_include_directories(teste_nds PRIVATE ${RHEMU_EGL_INC})
    target_link_libraries(teste_nds ${RHEMU_LIB_EGL_PC})
    add_test(NAME nds-placa COMMAND teste_nds placa ${CMAKE_BINARY_DIR}/tmp-nds-placa ${NDS_L} ${CMAKE_SOURCE_DIR}/src/core)
    set_tests_properties(nds-placa PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 900)
    target_compile_definitions(teste_dc PRIVATE RHEMU_COM_EGL)
    target_include_directories(teste_dc PRIVATE ${RHEMU_EGL_INC})
    target_link_libraries(teste_dc ${RHEMU_LIB_EGL_PC})
    add_test(NAME dc-placa COMMAND teste_dc placa ${CMAKE_BINARY_DIR}/tmp-dc-placa ${DC_L} ${CMAKE_SOURCE_DIR}/src/core)
    set_tests_properties(dc-placa PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 900)
    target_compile_definitions(teste_sat PRIVATE RHEMU_COM_EGL)
    target_include_directories(teste_sat PRIVATE ${RHEMU_EGL_INC})
    target_link_libraries(teste_sat ${RHEMU_LIB_EGL_PC})
    foreach(p 0 1)
      add_test(NAME sat-cenas-placa-${p} COMMAND teste_sat placa ${CMAKE_BINARY_DIR}/tmp-sat-placa ${SAT_L} ${CMAKE_SOURCE_DIR}/src/core --parte ${p} 2)
    endforeach()
    set_tests_properties(sat-cenas-placa-0 sat-cenas-placa-1 PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 900)
    # E os programas de vídeo do pspautotests, com a resposta do PSP de verdade, desenhados pelo ubershader.
    target_compile_definitions(teste_psp PRIVATE RHEMU_COM_EGL)
    target_include_directories(teste_psp PRIVATE ${RHEMU_EGL_INC})
    target_link_libraries(teste_psp ${RHEMU_LIB_EGL_PC})
    add_test(NAME psp-placa COMMAND ${PSP_T} ${CMAKE_BINARY_DIR}/tmp-psp-placa
             --placa ${CMAKE_SOURCE_DIR}/src/core/g3d/ubershader.comp --so gpu/ @${CMAKE_SOURCE_DIR}/tests/dados/psp-aprovados.txt)
    set_tests_properties(psp-placa PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 900)
    # D-407: as placas com video_thread=0 e a placa que falha com um quadro no caminho.
    add_test(NAME nds-placa-t0 COMMAND teste_nds placa ${CMAKE_BINARY_DIR}/tmp-nds-placa-t0 ${NDS_L} ${CMAKE_SOURCE_DIR}/src/core)
    add_test(NAME dc-placa-t0 COMMAND teste_dc placa ${CMAKE_BINARY_DIR}/tmp-dc-placa-t0 ${DC_L} ${CMAKE_SOURCE_DIR}/src/core)
    add_test(NAME sat-placa-t0 COMMAND teste_sat placa ${CMAKE_BINARY_DIR}/tmp-sat-placa-t0 ${SAT_L} ${CMAKE_SOURCE_DIR}/src/core --parte 0 2)
    add_test(NAME psp-placa-t0 COMMAND ${PSP_T} ${CMAKE_BINARY_DIR}/tmp-psp-placa-t0
             --placa ${CMAKE_SOURCE_DIR}/src/core/g3d/ubershader.comp --so gpu/ @${CMAKE_SOURCE_DIR}/tests/dados/psp-aprovados.txt)
    add_test(NAME n64-placa-t0 COMMAND teste_n64 placa ${CMAKE_BINARY_DIR}/tmp-n64-placa-t0 ${CMAKE_SOURCE_DIR}/tests/externos/n64
             ${CMAKE_SOURCE_DIR}/tests/dados/n64.txt ${CMAKE_SOURCE_DIR}/src/core --parte 0 4)
    set_tests_properties(n64-placa-t0 nds-placa-t0 dc-placa-t0 sat-placa-t0 psp-placa-t0
                         PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 900 ENVIRONMENT RHEMU_TESTE_VIDEO_THREAD=0)
    target_compile_definitions(teste_video_thread PRIVATE RHEMU_COM_EGL)
    target_include_directories(teste_video_thread PRIVATE ${RHEMU_EGL_INC})
    target_link_libraries(teste_video_thread ${RHEMU_LIB_EGL_PC})
    foreach(c nds dc saturn psp n64)
      add_test(NAME video-thread-placa-${c} COMMAND teste_video_thread ${CMAKE_BINARY_DIR}/tmp-video-thread-placa-${c}
               ${CMAKE_SOURCE_DIR}/tests/externos/pspautotests --placa ${CMAKE_SOURCE_DIR}/src/core --quadros 48 ${c})
      set_tests_properties(video-thread-placa-${c} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 900)
    endforeach()
    target_compile_definitions(teste_otimizacoes PRIVATE RHEMU_COM_EGL)   # Prompt O
    target_include_directories(teste_otimizacoes PRIVATE ${RHEMU_EGL_INC})
    target_link_libraries(teste_otimizacoes ${RHEMU_LIB_EGL_PC})
    foreach(c nds dc saturn psp n64 ps2)
      add_test(NAME otimizacoes-placa-${c} COMMAND teste_otimizacoes ${CMAKE_BINARY_DIR}/tmp-otimizacoes-placa-${c}
               ${CMAKE_SOURCE_DIR}/tests/externos --placa ${CMAKE_SOURCE_DIR}/src/core --quadros 36 ${c})
      set_tests_properties(otimizacoes-placa-${c} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 900)
    endforeach()
  endif()

  # S4b: núcleos dos consoles 2D e do PS1 com ROMs livres (no ARM64 pelo qemu, a versão curta).
  if(CMAKE_CROSSCOMPILING)
    set(RHEMU_S4B_ARGS rapido)
  else()
    set(RHEMU_S4B_ARGS)
  endif()
  foreach(t gb md gba ps1)
    add_executable(teste_${t} tests/teste_${t}.cpp)
    target_link_libraries(teste_${t} rhemu-core)
    add_test(NAME ${t} COMMAND teste_${t} ${CMAKE_SOURCE_DIR}/tests/externos ${CMAKE_BINARY_DIR}/tmp-${t}
             ${RHEMU_S4B_ARGS})
    set_tests_properties(${t} PROPERTIES TIMEOUT 1500)
  endforeach()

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

  # Núcleo de SNES com um cartucho de teste montado pelo próprio teste (não há jogos no repositório).
  add_executable(teste_snes tests/teste_snes.cpp)
  target_link_libraries(teste_snes rhemu-core)
  add_test(NAME snes COMMAND teste_snes ${CMAKE_BINARY_DIR}/tmp-snes/teste-snes.sfc)
  set_tests_properties(snes PROPERTIES FIXTURES_SETUP cartucho_snes)

  # D-393: os chips especiais dos cartuchos de SNES, com cartuchos montados pelo teste.
  add_executable(teste_snes_chips tests/teste_snes_chips.cpp)
  target_include_directories(teste_snes_chips PRIVATE src third_party/lakesnes)
  target_link_libraries(teste_snes_chips rhemu-core lakesnes)
  add_test(NAME snes-chips COMMAND teste_snes_chips ${CMAKE_BINARY_DIR}/tmp-snes-chips)
# Prompt 9B (D-177): os programas do PeterLemon/SNES com a PPU por linha, os mesmos quadros da PPU pixel a pixel.
add_test(NAME snes-programas COMMAND teste_snes lista ${CMAKE_SOURCE_DIR}/tests/externos/snes ${CMAKE_SOURCE_DIR}/tests/dados/snes.txt)
# No ARM64 (qemu) leva de 1420 a 1630 s; uma máquina do Actions quase 2 vezes mais lenta passou dos 1800 s (run 52955375831).
set_tests_properties(snes-programas PROPERTIES TIMEOUT 3600)

  # Os programas do "Teste de velocidade" (D-237), para o tools/medir-desempenho.sh medir os mesmos arquivos.
  add_executable(rhemu-programas tests/gravar_programas.cpp)
  target_link_libraries(rhemu-programas rhemu-app)

  # O app com uma plataforma falsa (a mesma lógica do rhemu.nro).
  # D-560 a D-562: o log na hora, o relatório do Atmosphère e as barreiras dos sombreadores.
  add_executable(teste_fechamento tests/teste_fechamento.cpp)
  target_link_libraries(teste_fechamento rhemu-app)
  add_test(NAME fechamento COMMAND teste_fechamento ${CMAKE_BINARY_DIR}/tmp-fechamento)
  add_executable(teste_app tests/teste_app.cpp)
  target_link_libraries(teste_app rhemu-app)
  target_compile_definitions(teste_app PRIVATE RHEMU_FONTE="${CMAKE_SOURCE_DIR}")
  add_test(NAME app COMMAND teste_app ${CMAKE_BINARY_DIR}/tmp-snes/teste-snes.sfc ${CMAKE_BINARY_DIR}/tmp-app
           ${CMAKE_SOURCE_DIR}/tests/externos)
  # Com o ASan leva 1330 a 1375 s, e uma máquina do Actions 40% mais lenta passou dos 1800 s de fábrica (run 52953927128); no ARM64
  # (qemu), de 2350 a 2870 s, e até 4194 s numa máquina lenta.
  set_tests_properties(app PROPERTIES FIXTURES_REQUIRED cartucho_snes TIMEOUT 8000)   # no qemu, 2900 a 5900 s conforme a máquina (D-490)

  # Overclock com serviços falsos do Horizon OC e do sys-clk (D-117).
  add_executable(teste_clocks tests/teste_clocks.cpp)
  target_link_libraries(teste_clocks rhemu-app)
  add_test(NAME clocks COMMAND teste_clocks)
  add_executable(teste_fila_som tests/teste_fila_som.cpp)
  add_test(NAME fila-som COMMAND teste_fila_som)
  # Prompt S (D-535): o caminho do som inteiro, com o código do Switch por cima de um audren de mentira.
  add_executable(teste_som tests/teste_som.cpp)
  target_link_libraries(teste_som rhemu-app)
  add_test(NAME som COMMAND teste_som ${CMAKE_SOURCE_DIR}/tests/externos fontes)
  add_test(NAME som-caminho COMMAND teste_som ${CMAKE_SOURCE_DIR}/tests/externos caminho)
  set_tests_properties(som som-caminho PROPERTIES TIMEOUT 1800)   # ~5 min cada um no qemu

  # S7: a nuvem e o RetroAchievements com servidores falsos (nenhuma conta de verdade).
  add_executable(teste_nuvem tests/teste_nuvem.cpp)
  target_link_libraries(teste_nuvem rhemu-app)
  # Prompt N (D-580): o mesmo embaralhamento com valores de teste, para conferir a volta.
  rhemu_cliente_google(${CMAKE_BINARY_DIR}/gerado/teste/cliente_google.h "123-abc.apps.googleusercontent.com" "segredo-de-teste")
  target_include_directories(teste_nuvem PRIVATE ${CMAKE_BINARY_DIR}/gerado/teste)
  add_test(NAME nuvem COMMAND teste_nuvem ${CMAKE_BINARY_DIR}/tmp-nuvem)
  set_tests_properties(nuvem PROPERTIES TIMEOUT 300)

  add_executable(teste_http tests/teste_http.cpp)
  target_link_libraries(teste_http rhemu-app)
  add_test(NAME http COMMAND teste_http)
  set_tests_properties(http PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 60)
  add_executable(teste_conquistas tests/teste_conquistas.cpp)
  target_link_libraries(teste_conquistas rhemu-app chdr)
  add_test(NAME conquistas COMMAND teste_conquistas ${CMAKE_SOURCE_DIR}/tests/externos ${CMAKE_BINARY_DIR}/tmp-conquistas ${CMAKE_BINARY_DIR}/tmp-snes/teste-snes.sfc)
  set_tests_properties(conquistas PROPERTIES FIXTURES_REQUIRED cartucho_snes TIMEOUT 300)
  # Prompt V (D-457): o desenho da lista, para medir no ARM64 pelo qemu (docs/desempenho.md).
  add_executable(rhemu-medir-lista tests/medir_lista.cpp)
  target_link_libraries(rhemu-medir-lista rhemu-app)

  # Prompt V (D-458): cada tela do app no portátil e na TV, com o texto mais longo: nada fora da tela nem por cima de outro.
  add_executable(teste_telas tests/teste_telas.cpp)
  target_link_libraries(teste_telas rhemu-app)
  add_test(NAME app-telas COMMAND teste_telas ${CMAKE_BINARY_DIR}/tmp-snes/teste-snes.sfc ${CMAKE_BINARY_DIR}/tmp-telas)
  set_tests_properties(app-telas PROPERTIES FIXTURES_REQUIRED cartucho_snes TIMEOUT 3000)
  # Prompt V (D-463): as capas com o GitHub da Libretro de mentira e a tela da lista com e sem capas, por hash.
  add_executable(teste_capas tests/teste_capas.cpp)
  target_link_libraries(teste_capas rhemu-app)
  add_test(NAME capas COMMAND teste_capas ${CMAKE_BINARY_DIR}/tmp-capas)
  set_tests_properties(capas PROPERTIES TIMEOUT 900)

  add_executable(teste_app_conquistas tests/teste_app_conquistas.cpp)
  target_link_libraries(teste_app_conquistas rhemu-app)
  add_test(NAME app-conquistas COMMAND teste_app_conquistas ${CMAKE_BINARY_DIR}/tmp-snes/teste-snes.sfc ${CMAKE_BINARY_DIR}/tmp-app-conquistas)
  set_tests_properties(app-conquistas PROPERTIES FIXTURES_REQUIRED cartucho_snes TIMEOUT 300)
  # Prompt 4: dois jogadores, vibração, trapaças e patches no app, com um núcleo falso.
  add_executable(teste_vibracao tests/teste_vibracao.cpp)
  target_link_libraries(teste_vibracao rhemu-core)
  add_test(NAME vibracao COMMAND teste_vibracao ${CMAKE_BINARY_DIR}/tmp-vibracao)
  add_executable(teste_remendos tests/teste_remendos.cpp)
  target_link_libraries(teste_remendos rhemu-core)
  add_test(NAME remendos COMMAND teste_remendos ${CMAKE_BINARY_DIR}/tmp-remendos)
  add_executable(teste_app_jogadores tests/teste_app_jogadores.cpp)
  target_link_libraries(teste_app_jogadores rhemu-app)
  add_test(NAME app-jogadores COMMAND teste_app_jogadores ${CMAKE_BINARY_DIR}/tmp-app-jogadores)
  set_tests_properties(app-jogadores PROPERTIES TIMEOUT 600)
  add_executable(teste_app_nuvem tests/teste_app_nuvem.cpp)
  target_link_libraries(teste_app_nuvem rhemu-app)
  add_test(NAME app-nuvem COMMAND teste_app_nuvem ${CMAKE_BINARY_DIR}/tmp-snes/teste-snes.sfc ${CMAKE_BINARY_DIR}/tmp-app-nuvem)
  set_tests_properties(app-nuvem PROPERTIES FIXTURES_REQUIRED cartucho_snes TIMEOUT 300)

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
  # O mesmo cartucho no headless: 10 s com START apertado de vez em quando; hash fixo nos três alvos.
  # D-177: a saída do SNES agora tem 256x224 sem alta resolução; o hash antigo (512x480) segue conferido com saida=fixa.
  set(RHEMU_HASH_SNES "6c198a7cd5ec1e09" CACHE STRING "hash esperado do cartucho de teste de SNES em 600 quadros" FORCE)
  set(RHEMU_HASH_SNES_FIXA "72c84029ad679531")
  add_test(NAME headless-snes COMMAND rhemu-headless --nucleo snes
           --jogo ${CMAKE_BINARY_DIR}/tmp-snes/teste-snes.sfc --segundos 10 --medidor
           --entrada ${CMAKE_SOURCE_DIR}/tests/dados/roteiro-teste.txt
           --raiz ${CMAKE_BINARY_DIR}/tmp-headless --saida ${CMAKE_BINARY_DIR}/tmp-headless/saida-snes
           --esperado ${RHEMU_HASH_SNES})
  set_tests_properties(headless-snes PROPERTIES FIXTURES_REQUIRED cartucho_snes)
  add_test(NAME headless-snes-fixa COMMAND rhemu-headless --nucleo snes
           --jogo ${CMAKE_BINARY_DIR}/tmp-snes/teste-snes.sfc --segundos 10 --opcao saida=fixa --sem-bmp
           --entrada ${CMAKE_SOURCE_DIR}/tests/dados/roteiro-teste.txt
           --raiz ${CMAKE_BINARY_DIR}/tmp-headless-fixa --saida ${CMAKE_BINARY_DIR}/tmp-headless/saida-snes-fixa
           --esperado ${RHEMU_HASH_SNES_FIXA})
  set_tests_properties(headless-snes-fixa PROPERTIES FIXTURES_REQUIRED cartucho_snes)
  # D-187: o cube.pbp (EBOOT antigo, ELF fixo) dava tela preta; o cubo tem de girar e chegar a este quadro.
  add_test(NAME headless-psp-cubo COMMAND rhemu-headless --nucleo psp
           --jogo ${CMAKE_SOURCE_DIR}/tests/externos/pspautotests/demos/cube.pbp --quadros 300 --sem-bmp --pular-sem-jogo
           --opcao video3d=processador
           --raiz ${CMAKE_BINARY_DIR}/tmp-headless-psp --saida ${CMAKE_BINARY_DIR}/tmp-headless/saida-psp-cubo
           --esperado a9ee3cc395254c48)
  set_tests_properties(headless-psp-cubo PROPERTIES SKIP_RETURN_CODE 77)
endif()

# v0.4, Prompt 1 (D-239): os testes que usam tests/externos saem com 77 (o ctest conta como pulado) quando falta o arquivo.
foreach(t sh psp psp-0 psp-1 psp-2 psp-3 psp-estado psp-placa n64-programas n64-programas-0 n64-programas-1 n64-programas-2
          n64-programas-3 n64-comparar ps1 snes-programas conquistas iop ps2-cpu ps2-dma ps2-kernel ps2-memory ps2-gs ps2-vu
          ps2-dma-thread ps2-gs-thread ps2-vu-thread)
  if(TEST ${t})
    set_tests_properties(${t} PROPERTIES SKIP_RETURN_CODE 77)
  endif()
endforeach()

# D-395: os mais demorados começam primeiro (o ctest usa a ordem da lista na primeira vez), para não sobrarem sozinhos no
# fim: a bateria acaba antes, e no job do ASan, que tem hora para parar, eles cabem.
foreach(t ps1 psp-estado snes-programas app)
  if(TEST ${t})
    set_tests_properties(${t} PROPERTIES COST 1000)
  endif()
endforeach()

# D-395: com o ASan e o UBSan tudo leva de 5 a 12 vezes mais; o limite de cada teste, pensado para o build normal, triplica.
if(CMAKE_CXX_FLAGS MATCHES "fsanitize=")
  get_property(todos_os_testes DIRECTORY PROPERTY TESTS)
  foreach(t ${todos_os_testes})
    get_test_property(${t} TIMEOUT limite)
    if(limite)
      math(EXPR limite "${limite} * 3")
      set_tests_properties(${t} PROPERTIES TIMEOUT ${limite})
    endif()
  endforeach()
endif()
