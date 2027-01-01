// RH-Emu — controles e VMU do Dreamcast. Ver maple.hpp.
#include "maple.hpp"

#include <algorithm>
#include <cstring>

namespace rhemu::dc {
namespace {
enum : uint32_t { FnControle = 0x01000000, FnMemoria = 0x02000000, FnTela = 0x04000000, FnRelogio = 0x08000000, FnVibra = 0x00010000 };   // na ordem do fio
enum : uint32_t { CmdInfo = 1, CmdInfoTudo, CmdReset, CmdDesligar, RespInfo, RespInfoTudo, RespOk, RespDados, CmdLer, CmdMidia, CmdLerBloco, CmdGravar, CmdFim, CmdPor };
constexpr uint32_t kSemFuncao = 0xFE, kSemComando = 0xFD, kErroArquivo = 0xFB;

void info(uint32_t* r, uint32_t funcao, uint32_t f1, uint32_t f2, uint32_t f3, const char* nome, uint32_t consumo) {
    r[0] = funcao, r[1] = f1, r[2] = f2, r[3] = f3;
    auto* t = reinterpret_cast<uint8_t*>(r + 4);
    t[0] = 0xFF, t[1] = 0;
    std::memset(t + 2, ' ', 90);
    std::memcpy(t + 2, nome, std::strlen(nome));
    static constexpr char kLic[] = "Produced By or Under License From SEGA ENTERPRISES,LTD.";
    std::memcpy(t + 32, kLic, sizeof kLic - 1);
    std::memcpy(t + 92, &consumo, 4);
}
void p16(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8); }
}  // namespace

// Um cartão vazio, como o console formata: 200 blocos livres para os jogos.
void Maple::formatar() {
    std::fill(vmu.begin(), vmu.end(), 0);
    uint8_t* raiz = &vmu[255 * kBloco];
    std::memset(raiz, 0x55, 16);
    raiz[0x10] = 0;   // a cor de fábrica
    static constexpr uint8_t kData[8] = {0x20, 0x00, 0x01, 0x01, 0x00, 0x00, 0x00, 0x05};
    std::memcpy(raiz + 0x30, kData, 8);
    const uint32_t v[] = {255, 0, 255, 254, 1, 253, 13, 0, 200, 31, 0, 0x80};
    for (uint32_t k = 0; k < 12; k++) p16(raiz + 0x40 + 2 * k, v[k]);
    uint8_t* fat = &vmu[254 * kBloco];
    for (uint32_t k = 0; k < 256; k++) p16(fat + 2 * k, 0xFFFC);
    p16(fat + 510, 0xFFFA), p16(fat + 508, 0xFFFA);
    for (uint32_t k = 242; k <= 253; k++) p16(fat + 2 * k, k - 1);
    p16(fat + 2 * 241, 0xFFFA);
}

uint32_t Maple::atender(const uint32_t* p, uint32_t n, uint32_t* r) {
    const uint32_t cmd = p[0] & 255, para = p[0] >> 8 & 255, de = p[0] >> 16 & 255, porta = para >> 6, sub = para & 0x3F;
    if (porta >= (uint32_t)kPortas) return 0;
    const bool tem_vmu = com_vmu && porta == 0;
    const bool no_vmu = sub == 1, no_puru = sub == 2;
    if (!(sub == 0x20 || sub == 0 || (no_vmu && tem_vmu) || (no_puru && com_puru))) return 0;
    uint32_t resp = kSemComando, tam = 0;
    uint32_t* d = r + 1;
    const uint32_t fn = n > 1 ? p[1] : 0;
    if (no_puru) {   // Prompt 4 (D-504): como o flycast (GPL 2, só consulta) e a documentação pública do Puru Puru
        Puru& u = puru[porta];
        switch (cmd) {
            case CmdInfo: case CmdInfoTudo: info(d, FnVibra, 0x01010000, 0, 0, "Puru Puru Pack", 0x064000C8), resp = RespInfo, tam = 28; break;
            case CmdReset: case CmdDesligar: u.forca = 0, u.ms = 0, resp = RespOk; break;
            case CmdLer: case CmdMidia: if (fn == FnVibra) d[0] = fn, d[1] = 0, resp = RespDados, tam = 2; else resp = kSemFuncao; break;
            case CmdLerBloco:
                if (fn == FnVibra) d[0] = fn, d[1] = n > 2 ? p[2] : 0, d[2] = 2 | (u.ast_ms / 250 - 1) << 16, resp = RespDados, tam = 3;
                else resp = kSemFuncao;
                break;
            case CmdGravar:   // o tempo para parar sozinho: (AST + 1) × 250 ms
                if (fn == FnVibra && n > 3) u.ast_ms = ((p[3] >> 16 & 255) + 1) * 250, resp = RespOk;
                else resp = kSemFuncao;
                break;
            case CmdPor:
                if (fn == FnVibra && n > 2) {
                    const uint32_t v = p[2];
                    u.forca = std::min(((v >> 8 & 7) + (v >> 12 & 7)) / 7.0f, 1.0f);
                    u.ms = u.forca > 0 && !(v & 1) ? u.ast_ms : 0;   // CNT (bit 0): fica até o jogo mandar parar
                    resp = RespOk;
                } else resp = kSemFuncao;
                break;
            case CmdFim: resp = RespOk; break;
            default: break;
        }
        r[0] = resp | de << 8 | ((porta << 6) | 2u) << 16 | tam << 24;
        return tam + 1;
    }
    const auto alto = [](uint32_t v) { return __builtin_bswap32(v); };
    switch (cmd) {
        case CmdInfo: case CmdInfoTudo:
            if (no_vmu) info(d, FnMemoria | FnTela | FnRelogio, 0x403F7E7E, 0x00100500, 0x00410F00, "Visual Memory", 0x0082007C);
            else info(d, FnControle, 0xFE060F00, 0, 0, "Dreamcast Controller", 0x01F401AE);
            resp = cmd == CmdInfo ? RespInfo : RespInfoTudo, tam = 28;
            if (cmd == CmdInfoTudo) {
                std::memset(d + 28, ' ', 80);
                static constexpr char kV[] = "Version 1.010,1998/09/28,315-6211-AB   ,Analog Module : The 4th Edition.5/8  +DF";
                std::memcpy(d + 28, kV, std::min<size_t>(sizeof kV - 1, 80)), tam = 48;
            }
            break;
        case CmdReset: case CmdDesligar: resp = RespOk; break;
        case CmdLer:
            if (!no_vmu && fn == FnControle) {
                const Controle& k = c[porta];
                d[0] = FnControle, d[1] = k.botoes | (uint32_t)k.rt << 16 | (uint32_t)k.lt << 24, d[2] = k.x | k.y << 8 | k.x2 << 16 | (uint32_t)k.y2 << 24;
                resp = RespDados, tam = 3;
            } else if (no_vmu && fn == FnRelogio) {
                d[0] = FnRelogio, d[1] = 0xFF, resp = RespDados, tam = 2;   // os botões da VMU, soltos
            } else resp = kSemFuncao;
            break;
        case CmdMidia:
            if (no_vmu && fn == FnMemoria) {
                d[0] = FnMemoria, std::memcpy(d + 1, &vmu[255 * kBloco + 0x40], 24), resp = RespDados, tam = 7;
            } else if (no_vmu && fn == FnTela) d[0] = FnTela, d[1] = 0x021F2F, resp = RespDados, tam = 2;
            else resp = kSemFuncao;
            break;
        case CmdLerBloco:
            if (no_vmu && fn == FnMemoria && n > 2) {
                const uint32_t b = alto(p[2]) & 0xFFFF;
                if (b > 255) { resp = kErroArquivo; break; }
                d[0] = fn, d[1] = p[2], std::memcpy(d + 2, &vmu[b * kBloco], kBloco), resp = RespDados, tam = 130;
            } else if (no_vmu && fn == FnTela) d[0] = fn, d[1] = 0, std::memcpy(d + 2, e.tela, 192), resp = RespDados, tam = 50;
            else if (no_vmu && fn == FnRelogio) std::memset(d, 0, 12), d[0] = fn, resp = RespDados, tam = 3;
            else resp = kSemFuncao;
            break;
        case CmdGravar:
            if (no_vmu && fn == FnMemoria && n > 3) {
                const uint32_t w = alto(p[2]), b = w & 0xFFFF, parte = w >> 16 & 255, nb = (n - 3) * 4;
                if (b > 255 || parte * 128 + nb > kBloco) { resp = kErroArquivo; break; }
                std::memcpy(&vmu[b * kBloco + parte * 128], p + 3, nb), resp = RespOk;
            } else if (no_vmu && fn == FnTela && n >= 51) std::memcpy(e.tela, p + 3, 192), resp = RespOk;
            else resp = no_vmu && fn == FnRelogio ? (uint32_t)RespOk : kSemFuncao;
            break;
        case CmdFim: case CmdPor: resp = RespOk; break;
        default: break;
    }
    // Quem responde diz também o que está encaixado nele.
    const uint32_t eu = (porta << 6) | (no_vmu ? 1u : 0x20u | (tem_vmu ? 1u : 0u) | (com_puru ? 2u : 0u));
    r[0] = resp | de << 8 | eu << 16 | tam << 24;
    return tam + 1;
}
}  // namespace rhemu::dc
