// RH-Emu — declarações do que há no PrxDecrypter.cpp do PPSSPP (D-375). Escrito aqui: o cabeçalho original é só GPL 2.0.
#pragma once
#include "Common/Common.h"

// O cabeçalho ~PSP tem 0x150 bytes; o .cpp só usa o tamanho. Os campos que o RH-Emu lê estão no cripto.cpp.
struct PSP_Header { u8 bytes[0x150]; };

// Um arquivo de dentro de um pacote de instalação de atualização de jogo.
struct DrmBBFile {
    std::string name;
    std::vector<u8> data;
};

// Devolve o tamanho do conteúdo aberto em outbuf (que tem size bytes), ou um número negativo.
int pspDecryptPRX(const u8* inbuf, u8* outbuf, u32 size, const u8* seed = nullptr, const u32* fuseId = nullptr);
bool pspLooksSignChecked(const u8* header);
bool pspSignCheckHeader(u8* header, const u32* fuseId);
bool pspUnwrapDNASPGD(std::vector<u8>& data, const u8* secureId, const u32* fuseId);
bool pspReadDrmBBPackage(const std::vector<u8>& pbp, const u8* secureId, std::vector<DrmBBFile>& files, u8* secureIdOut = nullptr);
bool pspParseFuseId(std::string_view text, u32 fuseId[2]);
