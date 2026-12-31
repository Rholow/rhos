// RH-Emu — testes do tradutor da S2 (rhemu-core/jit + 6502).
//
//  1. IR aleatória: otimizada x sem otimizar no interpretador da IR; e, em ARM64, gerador x interpretador.
//  2. nestest (kevtris): o interpretador de referência confere linha a linha com o nestest.log; depois o
//     executor roda o mesmo programa com o modo de comparação ligado.
//  3. Teste funcional do 6502 (Klaus Dormann, com modo decimal): executor (tradutor) do começo ao fim,
//     com o modo de comparação nos primeiros milhões de ciclos e a ligação de blocos ligada.
//  4. Comparação acha erro de propósito (tradutor sabotado).
// Uso: teste_jit <pasta tests/externos> [so-ir]
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "../src/core/cpu6502/interpretador.hpp"
#include "../src/core/cpu6502/tradutor.hpp"
#include "../src/core/jit/executor.hpp"
#include "../src/core/jit/fp_host.hpp"
#include "../src/core/jit/gerador_arm64.hpp"
#include "../src/core/jit/interp.hpp"
#include "../src/core/jit/memexec.hpp"
#include "../src/core/jit/otimizador.hpp"

using namespace rhemu;
using namespace rhemu::jit;

static int falhas = 0;
#define CONFERE(c, ...)                                  \
    do {                                                 \
        if (!(c)) {                                      \
            std::printf("FALHOU %s:%d: ", __FILE__, __LINE__); \
            std::printf(__VA_ARGS__);                    \
            std::printf("\n");                           \
            falhas++;                                    \
        }                                                \
    } while (0)

static std::vector<uint8_t> ler_arquivo(const std::string& c) {
    std::ifstream f(c, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

// ======================================================================= 1. IR aleatória
namespace ir_aleatoria {

struct Maquina {
    std::vector<uint8_t> ram = std::vector<uint8_t>(0x8010);
    std::vector<uint8_t*> ler, esc;
    std::vector<std::string> log;
    Contexto ctx;
    explicit Maquina(bool grande = false) {
        ctx.grande_endian = grande;
        ler.assign(256, nullptr);
        esc.assign(256, nullptr);
        for (int p = 0; p < 128; p++) ler[p] = esc[p] = ram.data() + p * 256;
        for (size_t i = 0; i < ram.size(); i++) ram[i] = (uint8_t)(i * 7 + 3);
        ctx.ler_pag = ler.data();
        ctx.esc_pag = esc.data();
        ctx.bits_pagina = 8;
        ctx.mascara_end = 0xFFFF;
        ctx.usuario = this;
        ctx.ler_lento = [](Contexto* c, uint32_t e, uint32_t l) -> uint32_t {
            auto* m = (Maquina*)c->usuario;
            l &= 0xFF;
            if (c->ram && e < 0x8000) {  // S6: com a RAM num bloco só, a leitura desalinhada também é direta
                uint32_t v = 0;
                std::memcpy(&v, c->ram + e, l / 8);
                return v;
            }
            char t[64];
            std::snprintf(t, sizeof t, "L%u %04X @%u", l, e, c->ciclos);
            m->log.push_back(t);
            if (l == 8 && m->ler[e >> 8]) return m->ler[e >> 8][e & 0xFF];
            return (e * 2654435761u) >> (32 - l) & (l == 32 ? 0xFFFFFFFFu : (1u << l) - 1);
        };
        ctx.esc_lento = [](Contexto* c, uint32_t e, uint32_t v, uint32_t l) {
            auto* m = (Maquina*)c->usuario;
            char t[64];
            std::snprintf(t, sizeof t, "E%u %04X=%X @%u", l, e, v, c->ciclos);
            m->log.push_back(t);
        };
        ctx.vler_lento = [](Contexto* c, uint32_t e, uint32_t l) {
            if (l & kLargLocal) { for (uint32_t k = 0; k < (l & 0xFF) / 8; k++) ((uint8_t*)c->vet)[k] = (uint8_t)c->ler_lento(c, e + k, 8); return; }
            for (uint32_t k = 0; k < l / 32; k++) c->vet[k] = c->ler_lento(c, e + 4 * k, 32); };
        ctx.vesc_lento = [](Contexto* c, uint32_t e, uint32_t l) {
            if (l & kLargLocal) { for (uint32_t k = 0; k < (l & 0xFF) / 8; k++) c->esc_lento(c, e + k, ((uint8_t*)c->vet)[k], 8); return; }
            for (uint32_t k = 0; k < l / 32; k++) c->esc_lento(c, e + 4 * k, c->vet[k], 32); };
        ctx.ajudas[0] = [](Contexto* c, uint32_t a, uint32_t b) -> uint32_t { return a * 31 + b + c->regs[3]; };
        for (int i = 0; i < kMaxRegs; i++) ctx.regs[i] = 0x1000u * i + 0x55u;
        for (int i = 0; i < kLinhasEspera * 16; i++) ctx.espera[i / 16][i % 16] = (int8_t)(i * 37 % 23 - 5);
        ctx.ciclos = 100;
        ctx.limite = 0;  // a ligação nunca pula: os pontos de ligação saem
    }
};

// S6: uma operação de vetor qualquer (menos memória e registradores).
void vetor_qualquer(std::mt19937& rng, Montador& m, std::vector<uint32_t>& vals, std::vector<uint32_t>& vets) {
    const auto v = [&] { return vets[rng() % vets.size()]; };
    const auto x = [&] { return vals[rng() % vals.size()]; };
    Op op;
    do op = (Op)((int)Op::VSplat + rng() % ((int)Op::VTotal - (int)Op::VSplat));
    while (op == Op::VTotal);
    const uint8_t todos[] = {8, 16, 32, 64};
    uint8_t larg = 32;
    uint16_t aux = 0;
    switch (op) {
        case Op::VSplat: vets.push_back(m.splat(x(), todos[rng() % 3])); return;
        case Op::VTira: larg = todos[rng() % 3], vals.push_back(m.tira(v(), (uint16_t)(rng() % (128 / larg)), larg)); return;
        case Op::VPoe: larg = rng() & 1 ? 16 : 32, vets.push_back(m.poe(v(), (uint16_t)(rng() % (128 / larg)), x(), larg)); return;
        case Op::VJunta: vets.push_back(m.v3(op, 8, v(), v(), rng() & 1 ? m.k(rng() % 33 - 16) : m.sub(m.ek(x(), 31), m.k(16)))); return;
        case Op::VMasc16: vals.push_back(m.emitir(op, v())); return;
        case Op::VMulLS: case Op::VMulLU: case Op::VMacLS: case Op::VAlargS: case Op::VAlargU: case Op::VSomaLU: case Op::VSubLS: larg = 16, aux = rng() & 1; break;
        case Op::VSomaSar: case Op::VSomaShr: case Op::VSarArr: aux = (uint16_t)(1 + rng() % 31); break;
        case Op::VEstreitaSS: case Op::VTrocaB: larg = 16; break;
        case Op::VDup: larg = 16, aux = rng() % 8; break;
        case Op::VMul: larg = todos[1 + rng() % 2]; break;
        case Op::VMascS: case Op::VMascZ: vals.push_back(m.emitir(op, v())); return;
        case Op::VMescla: aux = rng() % 16; break;
        case Op::VPerm: case Op::VPermH: { const uint8_t c[] = {0, 0x55, 0xAA, 0xFF, 0xB1, 0x4E, 0x1B, 0xE4}; aux = rng() & 1 ? c[rng() % 8] : rng() % 256; break; }
        case Op::VSoma: case Op::VSub: case Op::VSomaSS: case Op::VSomaSU: case Op::VSubSS: case Op::VSubSU: case Op::VIgual:
        case Op::VMaiorS: case Op::VMaiorU: case Op::VMaxS: case Op::VMinS: case Op::VAbsSS: larg = todos[rng() % 3]; break;
        case Op::VShl: case Op::VShr: case Op::VSar: larg = todos[rng() % 3], aux = (uint16_t)(rng() % larg); break;
        case Op::VZip1: case Op::VZip2: case Op::VUzp1: case Op::VUzp2: case Op::VTrn1: case Op::VTrn2: larg = todos[rng() % 4]; break;
        default: break;
    }
    const int n = info(op).operandos;
    vets.push_back(m.emitir(op, v(), n > 1 ? v() : 0, n > 2 ? v() : 0, aux, larg));
}

// S6: cada operação de vetor sozinha (o erro do gerador aparece com o nome da operação).
Bloco gerar_um_vetor(std::mt19937& rng) {
    Bloco b;
    Montador m(b);
    std::vector<uint32_t> vals{m.ler(12), m.ler(13)}, vets{m.vler(0), m.vler(4), m.vler(8)};
    const size_t nv = vets.size(), nx = vals.size();
    if (rng() % 16 == 0) vals.push_back(m.fprende(vals[0]));
    else vetor_qualquer(rng, m, vals, vets);
    if (vets.size() > nv) m.vesc(16, vets.back());
    if (vals.size() > nx) m.esc(20, vals.back());
    m.sai_k(0);
    return b;
}

Bloco gerar_bloco(std::mt19937& rng, bool fp, bool vetores) {
    Bloco b;
    Montador m(b);
    std::vector<uint32_t> vals;
    auto qualquer = [&]() { return vals[rng() % vals.size()]; };
    auto larg = [&]() -> uint8_t { const uint8_t l[3] = {8, 16, 32}; return l[rng() % 3]; };
    auto mascara = [&](uint32_t v, uint8_t l) { return l == 32 ? v : m.ek(v, (1u << l) - 1); };
    vals.push_back(m.k(rng()));
    vals.push_back(m.ler((uint16_t)(rng() % 12)));
    std::vector<uint32_t> vets;
    if (vetores) vets.push_back(m.vler((uint16_t)(4 * (rng() % 6)))), vets.push_back(m.splat(vals[0]));
    const int n = 10 + rng() % (vetores ? 120 : 60);
    for (int i = 0; i < n; i++) {
        if (vetores && rng() % 4) {
            const auto v = [&] { return vets[rng() % vets.size()]; };
            const uint16_t r = (uint16_t)(4 * (rng() % 6));
            const uint8_t l = rng() & 1 ? 128 : 64;
            const uint32_t end = rng() & 1 ? m.k(rng() & 0xFFFF) : qualquer();
            const auto le = [&] { return rng() & 1 ? m.k(rng() % 3 ? rng() & 0x7FFF : 0x7FF0 + rng() % 16) : rng() & 1 ? m.ek(qualquer(), 0x7FF0) : qualquer(); };
            switch (rng() % 14) {
                case 0: case 1: vets.push_back(m.vler(r)); break;
                case 7: if (rng() & 1) vets.push_back(m.vler_local(le(), l)); else m.vesc_local(le(), v(), l); break;   // D-416
                case 8: if (rng() & 1) vals.push_back(m.ler_local(le(), larg())); else m.esc_local(le(), qualquer(), larg()); break;
                case 2: case 3: m.vesc(r, v(), l); break;
                case 4: vets.push_back(m.vmem(end, l)); break;
                case 5: m.vmem_esc(end, v(), l); break;
                case 6: vals.push_back(m.fprende(qualquer())); break;
                default: vetor_qualquer(rng, m, vals, vets);
            }
            continue;
        }
        if (fp && rng() % 2) {  // S5: contas de ponto flutuante, com valores comuns e padrões de bits quaisquer
            switch (rng() % 8) {
                case 0: case 1: case 2: case 3: {
                    const Op ops[] = {Op::FSoma, Op::FSub, Op::FMul, Op::FDiv, Op::FMenor, Op::FMenorIg, Op::FIgual};
                    vals.push_back(m.emitir(ops[rng() % 7], qualquer(), qualquer()));
                    break;
                }
                case 4: vals.push_back(m.fraiz(m.fabs(qualquer()))); break;
                case 5: vals.push_back(m.fmulsoma(qualquer(), qualquer(), qualquer())); break;
                case 6: vals.push_back(m.fdeint(m.sark(qualquer(), rng() % 32))); break;
                default:
                    if (rng() % 4 == 0 && !vetores) m.fmodo(rng() & 1 ? m.k(rng() & 7) : m.ek(qualquer(), 7));
                    else vals.push_back(m.fparaint(qualquer(), (uint16_t)(rng() % 5)));
                    break;
            }
            continue;
        }
        switch (rng() % 16) {
            case 0: vals.push_back(m.k(rng() % 4 == 0 ? rng() % 300 : rng())); break;
            case 1: vals.push_back(m.ler((uint16_t)(rng() % 12))); break;
            case 2: m.esc((uint16_t)(rng() % 12), qualquer()); break;
            case 3: case 4: {
                const Op ops[] = {Op::Soma, Op::Sub, Op::E, Op::Ou, Op::Xou, Op::Shl, Op::Shr, Op::Sar, Op::Mul,
                                  Op::Igual, Op::Dif, Op::MenorU, Op::MenorS, Op::MulAltoU, Op::MulAltoS, Op::Ror};
                vals.push_back(m.emitir(ops[rng() % 16], qualquer(), qualquer()));
                break;
            }
            case 5: {
                const Op ops[] = {Op::Nao, Op::Ext8s, Op::Ext16s};
                vals.push_back(m.emitir(ops[rng() % 3], qualquer()));
                break;
            }
            case 6: vals.push_back(m.sel(qualquer(), qualquer(), qualquer())); break;
            case 7: case 8: {
                const uint8_t l = larg();
                const uint32_t a = mascara(qualquer(), l), bb = mascara(qualquer(), l), c = m.ek(qualquer(), 1);
                const uint32_t s = rng() & 1 ? m.somaf(l, a, bb, c) : m.subf(l, a, bb, c);
                vals.push_back(s);
                if (rng() & 1) vals.push_back(m.carry(s));
                if (rng() & 1) vals.push_back(m.overflow(s));
                break;
            }
            case 9: case 10: {
                const uint32_t end = rng() & 1 ? m.k(rng() & (rng() & 1 ? 0xFFFC : 0xFFFF)) : qualquer();
                if (rng() & 1) vals.push_back(m.emitir(Op::Ler, end, 0, 0, 0, rng() % 4 ? 8 : larg()));
                else m.emitir(Op::Esc, end, qualquer(), 0, 0, rng() % 4 ? 8 : larg());
                break;
            }
            case 11: m.ciclos(1 + rng() % 7); if (rng() % 3 == 0) vals.push_back(m.agora()); break;
            case 12:
                if (rng() & 1) m.ciclos_v(m.ek(qualquer(), 7));
                else m.ciclos_tab((uint16_t)(rng() % kLinhasEspera), qualquer(), 1 + rng() % 9);
                break;
            case 13: vals.push_back(m.ajuda(0, qualquer(), qualquer())); break;
            case 14: if (rng() % 3 == 0) m.sai_se(m.ek(qualquer(), 1), rng() & 0xFFFF); break;
            default: vals.push_back(m.soma(m.shlk(qualquer(), rng() % 32), m.k(rng() % 5000))); break;
        }
    }
    if (rng() & 1) m.sai_k(rng() & 0xFFFF);
    else m.sai(qualquer());
    return b;
}

// D-251 a D-255: as formas que o gerador junta (comparação usada uma vez só, deslocamento dentro da conta, flags da própria
// conta, registradores vizinhos, endereço conhecido), sempre perto uma da outra e com valores de ponta.
Bloco gerar_formas(std::mt19937& rng) {
    Bloco b;
    Montador m(b);
    std::vector<uint32_t> vals;
    const auto q = [&] { return vals[vals.size() - 1 - rng() % std::min<size_t>(vals.size(), 6)]; };
    const auto kk = [&] { const uint32_t t[] = {0, 1, 4, 0xFF, 0xFFF, 0x1000, 0xFFFFFFFFu, 0xFFFFF001u, 0x80000000u, 0x7FFFFFFFu, 0xFFFFu, 0x404}; return m.k(rng() % 5 ? t[rng() % 12] : rng()); };
    const auto y = [&] { return rng() % 3 ? q() : kk(); };
    const auto comp = [&] { const Op o[] = {Op::Igual, Op::Dif, Op::MenorU, Op::MenorS}; return m.emitir(o[rng() % 4], q(), y()); };
    const auto desl = [&] { const Op o[] = {Op::Shl, Op::Shr, Op::Sar, Op::Ror}; return rng() % 5 ? m.emitir(o[rng() % 4], q(), m.k(rng() % 33)) : m.nao(q()); };
    for (int k = 0; k < 4; k++) vals.push_back(m.ler((uint16_t)(rng() % 12)));
    for (int i = 0, n = 6 + rng() % 40; i < n; i++) {
        switch (rng() % 11) {
            case 0: m.sai_se(comp(), rng() & 0xFFFF); break;
            case 1: { const uint32_t c = rng() & 1 ? comp() : m.ek(q(), 1u << rng() % 32); vals.push_back(m.sel(c, y(), y())); break; }
            case 2: { const uint32_t c = comp(); vals.push_back(m.sel(c, y(), y())); if (rng() & 1) vals.push_back(m.sel(c, y(), q())); vals.push_back(c); break; }
            case 3: case 4: {
                const Op o[] = {Op::Soma, Op::Sub, Op::E, Op::Ou, Op::Xou};
                const uint32_t d = desl(), z = q();
                vals.push_back(rng() & 1 ? m.emitir(o[rng() % 5], z, d) : m.emitir(o[rng() % 5], d, z));
                break;
            }
            case 5: vals.push_back(m.ek(m.shrk(q(), rng() % 32), (uint32_t)((1ull << (1 + rng() % 32)) - 1))); break;
            case 6: case 7: {
                const uint8_t l = rng() % 4 ? 32 : rng() & 1 ? 16 : 8;
                const auto corta = [&](uint32_t v) { return l == 32 ? v : m.ek(v, (1u << l) - 1); };
                const uint32_t x = corta(q()), w = corta(y()), c = rng() % 3 ? m.k(rng() & 1) : m.ek(q(), 1);
                const uint32_t s = rng() & 1 ? m.somaf(l, x, w, c) : m.subf(l, x, w, c);
                const uint16_t r = (uint16_t)(rng() % 8);
                for (int k = 0, f = rng() % 5; k < f; k++) {
                    const uint32_t v = rng() % 4 == 0 ? m.igualk(s, 0) : rng() % 3 == 0 ? m.menor_s(s, m.k(0)) : rng() & 1 ? m.carry(s) : m.overflow(s);
                    if (rng() & 1) m.esc((uint16_t)(r + k), v); else vals.push_back(v);
                }
                vals.push_back(s);
                break;
            }
            case 8: { const uint16_t r = (uint16_t)(rng() % 8); for (int k = 0; k < 4; k++) m.esc((uint16_t)(rng() % 4 ? r + k : r + 3 - k), rng() % 3 ? q() : kk()); break; }
            case 9: { const uint16_t r = (uint16_t)(rng() % 8); for (int k = 0; k < 3; k++) vals.push_back(m.ler((uint16_t)(rng() & 1 ? r + k : r + 2 - k))); break; }
            default: {
                const uint8_t l = rng() % 3 ? 32 : rng() & 1 ? 16 : 8;
                const uint32_t e = rng() & 1 ? m.k(rng() & (rng() % 4 ? 0xFFFC : 0xFFFFF)) : rng() & 1 ? m.somak(m.ek(q(), ~3u), 4 * (rng() % 64)) : rng() & 1 ? m.shlk(q(), rng() % 4) : q();
                if (rng() & 1) vals.push_back(m.emitir(Op::Ler, e, 0, 0, 0, l));
                else m.emitir(Op::Esc, e, y(), 0, 0, l);
            }
        }
    }
    if (rng() & 1) m.sai_k(rng() & 0xFFFF);
    else m.sai(q());
    return b;
}

std::string estado(const Maquina& mq, uint32_t pc) {
    std::string s;
    char t[64];
    std::snprintf(t, sizeof t, "pc=%X ciclos=%u", pc, mq.ctx.ciclos);
    s += t;
    for (int i = 0; i < 24; i++) {
        std::snprintf(t, sizeof t, " r%d=%X", i, mq.ctx.regs[i]);
        s += t;
    }
    uint64_t h = 1469598103934665603ull;
    for (uint8_t c : mq.ram) h = (h ^ c) * 1099511628211ull;
    std::snprintf(t, sizeof t, " ram=%llx", (unsigned long long)h);
    s += t;
    for (auto& l : mq.log) s += " [" + l + "]";
    return s;
}

// Padrões que acham os casos de ponta: floats comuns, infinito, NaN, denormais, zeros e bits quaisquer.
void sortear_regs(std::mt19937& rng, Contexto& c) {
    for (int i = 0; i < 24; i++) {
        const uint32_t v = rng();
        switch (v % 6) {
            case 0: { const float f = (float)((int32_t)(rng() % 4096) - 2048) / 16.0f; std::memcpy(&c.regs[i], &f, 4); break; }
            case 1: { const uint32_t e[] = {0x7F800000u, 0xFF800000u, 0x7FFFFFFFu, 0xFFFFFFFFu, 0x80000000u, 0, 0x7F7FFFFFu, 0x00000001u}; c.regs[i] = e[rng() % 8]; break; }
            case 2: c.regs[i] = (rng() % 3 * 0x7FFF0000u) | (rng() % 3 * 0x7FFFu); break;
            default: c.regs[i] = rng();
        }
    }
}

void testar(int quantos, bool fp, bool vetores = false, bool um = false, bool formas = false) {
    std::mt19937 rng(vetores ? 987 : fp ? 4321 : 1234);
    const FpDoConsole volta(fp, 0);
    std::vector<uint32_t> rasc;
#if defined(__aarch64__)
    MemoriaExec mem(8u << 20);
    std::vector<uint8_t> tr;
    uint32_t off_saida = 0;
    gerar_trampolim_arm64(tr, off_saida, fp);
    uint8_t* trampolim = mem.colocar(tr.data(), tr.size());
    mem.fixar_inicio();
    int gerados = 0;
#endif
    int dif_otim = 0;
#if defined(__aarch64__)
    int dif_ger = 0;
#endif
    for (int k = 0; k < quantos; k++) {
        Bloco b = formas ? gerar_formas(rng) : um ? gerar_um_vetor(rng) : gerar_bloco(rng, fp, vetores);
        const uint32_t semente = rng();
        const auto preparar = [&](Maquina& mq) { std::mt19937 r2(semente); if (vetores || formas) sortear_regs(r2, mq.ctx); if (vetores) mq.ctx.ram = mq.ram.data(), mq.ctx.local_masc = 0x7FFF, mq.ctx.local_livre = !(k & 4); };
        const uint32_t modo = vetores ? FpZero | (rng() & 4) : rng() & 7;  // S6: o PS2 sempre corta para o zero
        std::string erro;
        if (!validar(b, &erro)) { CONFERE(false, "bloco aleatório inválido: %s", erro.c_str()); return; }
        const bool gr = (k & 1) && (!vetores || !(k & 2));  // metade dos blocos com a memória big-endian (68000)
        Maquina a(gr);
        a.ctx.fp_modo = modo;
        preparar(a);
        if (fp) fp_aplicar(modo);
        const uint32_t pa = interpretar(b, a.ctx, rasc);
        Bloco o = b;
        otimizar(o);
        if (!validar(o, &erro)) { CONFERE(false, "bloco otimizado inválido: %s\n%s", erro.c_str(), listar(o).c_str()); return; }
        Maquina c(gr);
        c.ctx.fp_modo = modo;
        preparar(c);
        if (fp) fp_aplicar(modo);
        const uint32_t pc_o = interpretar(o, c.ctx, rasc);
        if (estado(a, pa) != estado(c, pc_o)) {
            if (dif_otim++ < 3)
                CONFERE(false, "otimizador mudou o resultado (bloco %d)\nantes: %s\ndepois: %s\n%s\n%s", k,
                        estado(a, pa).c_str(), estado(c, pc_o).c_str(), listar(b).c_str(), listar(o).c_str());
        }
#if defined(__aarch64__)
        for (const Bloco* bl : {&b, &o}) {
            CodigoGerado cg;
            ConfigGerador cfg;
            cfg.despacho_rapido = false;
            cfg.grande_endian = gr;
            cfg.fp = fp;
            if (vetores && (k & 2)) cfg.fora_da_ram = 0x8000;  // S6: RAM num bloco só
            if (vetores) cfg.mascara_ram = 0x7FFF, cfg.local = true, cfg.local_livre = !(k & 4);
            if (!gerar_arm64(*bl, cfg, cg, &erro)) { CONFERE(false, "gerador recusou: %s", erro.c_str()); continue; }
            if (mem.usado() + cg.codigo.size() + 64 > mem.tamanho()) mem.limpar();
            uint8_t* cod = mem.colocar(cg.codigo.data(), cg.codigo.size());
            Maquina g(gr);
            g.ctx.fp_modo = modo;
        preparar(g);
            if (fp) fp_aplicar(modo);
            g.ctx.saida = trampolim + off_saida;
            reinterpret_cast<void (*)(Contexto*, const void*)>(trampolim)(&g.ctx, cod);
            gerados++;
            const uint32_t pi = bl == &b ? pa : pc_o;
            const Maquina& ref = bl == &b ? a : c;
            if (estado(ref, pi) != estado(g, g.ctx.pc) && dif_ger++ < 3)
                CONFERE(false, "gerador ARM64 diferente do interpretador (bloco %d)\ninterp: %s\ngerado: %s\n%s", k,
                        estado(ref, pi).c_str(), estado(g, g.ctx.pc).c_str(), listar(*bl).c_str());
        }
#endif
    }
#if defined(__aarch64__)
    std::printf("IR aleatória%s: %d blocos, %d gerados em ARM64; diferenças: otimizador %d, gerador %d\n",
                formas ? " com as formas juntadas" : vetores ? " com vetores" : fp ? " com ponto flutuante" : "", quantos,
                gerados, dif_otim, dif_ger);
#else
    std::printf("IR aleatória: %d blocos (sem ARM64 aqui: só otimizador); diferenças: %d\n", quantos, dif_otim);
#endif
}

}  // namespace ir_aleatoria

// ======================================================================= máquina 6502 simples
struct Maquina6502 {
    std::vector<uint8_t> mem;   // 64 KB
    Mapa mapa;
    Contexto ctx;
    cpu6502::Interpretador interp;
    cpu6502::Tradutor trad;
    std::unique_ptr<Executor> ex;
    explicit Maquina6502(bool bcd, bool rom_alta, Motor motor, bool ligar = true)
        : mem(0x10000), interp(bcd), trad(bcd) {
        mapa.preparar(16, 8);
        mapa.ligar(0, 0x10000, mem.data(), true, true);
        if (rom_alta) {  // NES: $2000-$5FFF chips; $8000-$FFFF só leitura
            for (uint32_t p = 0x20; p < 0x60; p++) mapa.ler[p] = mapa.esc[p] = nullptr;
            for (uint32_t p = 0x80; p < 0x100; p++) mapa.esc[p] = nullptr;
            for (uint32_t p = 0x08; p < 0x20; p++) mapa.ler[p] = mapa.esc[p] = mem.data() + ((p & 7) << 8);
        }
        mapa.chip = this;
        mapa.chip_ler = [](void*, uint32_t) -> uint32_t { return 0xFF; };
        mapa.chip_esc = [](void*, uint32_t, uint32_t) {};
        OpcoesExecutor o;
        o.motor = motor;
        o.ligar_blocos = ligar;
        ex = std::make_unique<Executor>(trad, interp, ctx, mapa, o);
    }
};

// ======================================================================= 2. nestest
static bool nestest(const std::string& pasta) {
    const auto rom = ler_arquivo(pasta + "/nestest.nes");
    std::ifstream logf(pasta + "/nestest.log");
    if (rom.size() < 16 + 16384 || !logf) {
        std::printf("nestest: arquivos ausentes (rode tests/baixar-externos.sh) — pulado\n");
        return false;
    }
    auto carregar = [&](Maquina6502& m) {
        for (int i = 0; i < 0x4000; i++) m.mem[0x8000 + i] = m.mem[0xC000 + i] = rom[16 + i];
        m.ctx.pc = 0xC000;
        m.ctx.regs[cpu6502::S] = 0xFD;
        cpu6502::Interpretador::aplicar_p(m.ctx, 0x24);
        m.ctx.ciclos = 7;
    };
    // (a) interpretador x nestest.log
    {
        Maquina6502 m(false, true, Motor::Referencia);
        carregar(m);
        std::string linha;
        int n = 0, erros = 0;
        while (std::getline(logf, linha) && erros < 3) {
            unsigned pc, a, x, y, p, sp, cyc;
            if (std::sscanf(linha.c_str(), "%4x", &pc) != 1) continue;
            const char* r = std::strstr(linha.c_str(), "A:");
            const char* c = std::strstr(linha.c_str(), "CYC:");
            if (!r || !c || std::sscanf(r, "A:%x X:%x Y:%x P:%x SP:%x", &a, &x, &y, &p, &sp) != 5 ||
                std::sscanf(c, "CYC:%u", &cyc) != 1)
                continue;
            const auto& g = m.ctx.regs;
            const unsigned pp = cpu6502::Interpretador::montar_p(m.ctx, false) | 0x20;
            if (m.ctx.pc != pc || g[cpu6502::A] != a || g[cpu6502::X] != x || g[cpu6502::Y] != y ||
                (pp & 0xEF) != (p & 0xEF) || g[cpu6502::S] != sp || m.ctx.ciclos != cyc) {
                CONFERE(false, "nestest linha %d:\n  esperado: %s\n  obtido:   %s", n + 1, linha.c_str(),
                        m.interp.registradores(m.ctx).c_str());
                erros++;
            }
            m.interp.passo(m.ctx, m.ex->barramento());
            n++;
        }
        std::printf("nestest (interpretador x nestest.log): %d linhas, %d erro(s)\n", n, erros);
    }
    // (b) executor com comparação, fatias de ~114 ciclos (uma linha do NES)
    {
        Maquina6502 m(false, true, motor_padrao());
        carregar(m);
        m.ex->comparar(true);
        while (m.ctx.ciclos < 26554 && !m.ex->diferenca()) m.ex->rodar(m.ctx.ciclos + 114);
        CONFERE(!m.ex->diferenca(), "nestest com comparação:\n%s", m.ex->relatorio().c_str());
        CONFERE(m.mem[2] == 0 && m.mem[3] == 0, "nestest pelo tradutor: códigos de erro $02=%02X $03=%02X", m.mem[2], m.mem[3]);
        std::printf("nestest (tradutor + comparação): $02=%02X $03=%02X. %s", m.mem[2], m.mem[3], m.ex->descrever().c_str());
    }
    return true;
}

// ======================================================================= 3. teste funcional do 6502
static void klaus(const std::string& pasta, Motor motor, bool ligar, uint32_t ciclos_comparando) {
    const auto bin = ler_arquivo(pasta + "/6502_functional_test.bin");
    if (bin.size() != 0x10000) {
        std::printf("6502_functional_test.bin ausente — pulado\n");
        return;
    }
    Maquina6502 m(true, false, motor, ligar);
    std::memcpy(m.mem.data(), bin.data(), 0x10000);
    m.ctx.pc = 0x400;
    m.ctx.regs[cpu6502::S] = 0xFF;
    m.ex->comparar(ciclos_comparando > 0);
    uint32_t anterior = 0xFFFFFFFF;
    int parado = 0;
    uint64_t total = 0;
    while (true) {
        if (m.ex->comparando() && total >= ciclos_comparando) m.ex->comparar(false);
        const uint32_t c0 = m.ctx.ciclos;
        m.ex->rodar(m.ctx.ciclos + (m.ex->comparando() ? 200 : 20000));
        total += m.ctx.ciclos - c0;
        if (m.ex->diferenca()) break;
        // Armadilha do teste: JMP para si mesmo ou desvio para si mesmo.
        const uint32_t pc = m.ctx.pc & 0xFFFF;
        const bool armadilha = (m.mem[pc] == 0x4C && (uint32_t)(m.mem[pc + 1] | (m.mem[pc + 2] << 8)) == pc) ||
                               ((m.mem[pc] & 0x1F) == 0x10 && m.mem[pc + 1] == 0xFE);
        parado = armadilha && pc == anterior ? parado + 1 : 0;
        anterior = pc;
        if (parado > 1 || total > 200000000ull) break;
    }
    CONFERE(!m.ex->diferenca(), "teste funcional com comparação:\n%s", m.ex->relatorio().c_str());
    CONFERE(m.ctx.pc == 0x3469, "teste funcional (%s, ligação %s) parou em $%04X (sucesso é $3469)", nome_motor(m.ex->motor()),
            ligar ? "sim" : "não", m.ctx.pc);
    std::printf("teste funcional do 6502 (%s, ligação %s, comparando %u ciclos): parou em $%04X, %llu ciclos. %s",
                nome_motor(m.ex->motor()), ligar ? "sim" : "não", ciclos_comparando, m.ctx.pc,
                (unsigned long long)total, m.ex->descrever().c_str());
}

// ======================================================================= 4. sabotagem
// Tradutor que erra de propósito o INX (soma 2): a comparação tem de parar nele.
class TradutorSabotado final : public Tradutor {
public:
    cpu6502::Tradutor bom{false};
    const char* nome() const override { return "sabotado"; }
    void instalar_ajudas(Contexto& c) override { bom.instalar_ajudas(c); }
    bool traduzir(uint32_t pc, const Mapa& mapa, Bloco& b) override {
        if (!bom.traduzir(pc, mapa, b)) return false;
        // INX: troca a constante 1 somada a X por 2 (procura LerReg X seguido de soma com k(1)).
        for (size_t i = 0; i + 2 < b.insts.size(); i++)
            if (b.insts[i].op == Op::LerReg && b.insts[i].aux == cpu6502::X && b.insts[i + 1].op == Op::Const &&
                b.insts[i + 1].a == 1 && b.insts[i + 2].op == Op::Soma)
                b.insts[i + 1].a = 2;
        return true;
    }
};

static void sabotagem() {
    std::vector<uint8_t> mem(0x10000, 0xEA);
    // $0200: LDX #0; INX; INX; STX $10; JMP $0200
    const uint8_t prog[] = {0xA2, 0x00, 0xE8, 0xE8, 0x86, 0x10, 0x4C, 0x00, 0x02};
    std::memcpy(&mem[0x200], prog, sizeof prog);
    Mapa mapa;
    mapa.preparar(16, 8);
    mapa.ligar(0, 0x10000, mem.data(), true, true);
    Contexto ctx;
    ctx.pc = 0x200;
    cpu6502::Interpretador ref(false);
    TradutorSabotado t;
    Executor ex(t, ref, ctx, mapa);
    ex.comparar(true);
    for (int i = 0; i < 10 && !ex.diferenca(); i++) ex.rodar(ctx.ciclos + 100);
    CONFERE(ex.diferenca(), "a comparação não achou o INX sabotado");
    const bool cita = ex.relatorio().find("escreveu") != std::string::npos ||
                      ex.relatorio().find("registradores") != std::string::npos;
    CONFERE(cita, "relatório sem o motivo:\n%s", ex.relatorio().c_str());
    std::printf("sabotagem: a comparação parou. Primeira linha do motivo: %s\n",
                ex.relatorio().substr(ex.relatorio().find("Motivo"), 120).c_str());
}

int main(int argc, char** argv) {
    const std::string pasta = argc > 1 ? argv[1] : "tests/externos";
    uint32_t campos = 0;
    CONFERE(imediato_logico32(0xFF, campos) && imediato_logico32(0xFFFF, campos) && imediato_logico32(0x80000001u, campos) &&
                !imediato_logico32(0, campos) && !imediato_logico32(0x1234, campos),
            "imediatos lógicos");
    // Partes (o ctest roda uma de cada vez, em paralelo): ir1 a ir5 = só aquele tipo de bloco; so-ir = as cinco;
    // so-cpu = só o 6502; sem nada = tudo.
    const std::string parte = argc > 2 ? argv[2] : "";
    const auto ir = [&](int n) { return parte.empty() || parte == "so-ir" || parte == "ir" + std::to_string(n); };
    if (ir(1)) ir_aleatoria::testar(3000, false);
    if (ir(2)) ir_aleatoria::testar(3000, true);
    if (ir(3)) ir_aleatoria::testar(12000, false, false, false, true);
    if (ir(4)) ir_aleatoria::testar(12000, true, true, true);
    if (ir(5)) ir_aleatoria::testar(4000, true, true);
    if (parte.compare(0, 2, "ir") == 0 || parte == "so-ir") {
        std::printf(falhas ? "%d falha(s)\n" : "teste_jit (só a IR aleatória): tudo certo\n", falhas);
        return falhas ? 1 : 0;
    }
    sabotagem();
    const bool tem = nestest(pasta);
    klaus(pasta, motor_padrao(), true, 3000000);
    klaus(pasta, motor_padrao(), false, 0);
    klaus(pasta, Motor::Referencia, false, 0);
    if (falhas) {
        std::printf("%d falha(s)\n", falhas);
        return 1;
    }
    std::printf("teste_jit: tudo certo\n");
    return tem ? 0 : 77;
}
