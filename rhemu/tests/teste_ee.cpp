// RH-Emu — Emotion Engine (CPU do PS2, S6): o tradutor contra a referência, com programas aleatórios (64 e 128 bits,
// MMI, FPU, desvios comuns e "likely", memória desalinhada, COP2 em modo macro), com e sem a RAM num bloco só.
// O gabarito do chip de verdade são os programas do ps2autotests (teste_ps2).
// Uso: teste_ee [programas]
#include <cstdlib>
#include <random>

#include "../src/core/mips/ee.hpp"
#include "../src/core/ps2/vu.hpp"
#include "maquina32.hpp"

using namespace rhemu;
using namespace teste;
namespace V = rhemu::ee;

namespace {
constexpr uint32_t kBase = 0x00100000, kDados = 0x00200000, kRam = 0x400000;

struct Maq {
    jit::Mapa mapa;
    jit::Contexto ctx;
    V::Tradutor trad;
    V::Interpretador ref;
    std::vector<uint8_t> ram = std::vector<uint8_t>(kRam + 16);
    std::vector<uint8_t> vu0 = std::vector<uint8_t>(0x1000);
    V::Ganchos g;
    int syscalls = 0, paradas = 0;
    std::unique_ptr<jit::Executor> exec;
    explicit Maq(bool rapida) {
        mapa.preparar(31, 12);
        mapa.chip = this;
        mapa.chip_ler = [](void*, uint32_t) -> uint32_t { return 0; };
        mapa.chip_esc = [](void*, uint32_t, uint32_t) {};
        for (uint32_t e = 0; e < 0x2000000; e += kRam) mapa.ligar(e, kRam, ram.data(), true, true);
        mapa.ligar(0x11004000, 0x1000, vu0.data(), true, true);
        if (rapida) mapa.ram = ram.data(), mapa.fora_da_ram = 0x1E000000, mapa.mascara_ram = kRam - 1;
        g.dono = this;
        g.syscall = [](void* d, uint32_t) { static_cast<Maq*>(d)->syscalls++; };
        g.parada = [](void* d, uint32_t, uint32_t) { static_cast<Maq*>(d)->paradas++; };
        jit::OpcoesExecutor o;
        o.memoria = 8u << 20;
        exec = std::make_unique<jit::Executor>(trad, ref, ctx, mapa, o);
        ctx.usuario = &g;
        exec->comparar(true);
    }
    void esc32(uint32_t e, uint32_t v) { std::memcpy(&ram[e], &v, 4); }
};

uint32_t R(uint32_t rs, uint32_t rt, uint32_t rd, uint32_t sa, uint32_t fn, uint32_t op = 0) { return op << 26 | rs << 21 | rt << 16 | rd << 11 | sa << 6 | fn; }
uint32_t I(uint32_t op, uint32_t rs, uint32_t rt, uint32_t im) { return op << 26 | rs << 21 | rt << 16 | (im & 0xFFFF); }

struct Gerador {
    std::mt19937& rng;
    uint32_t a(uint32_t n) { return rng() % n; }
    uint32_t reg() { return a(20); }
    template <size_t N> uint8_t um(const uint8_t (&v)[N]) { return v[a(N)]; }
    uint32_t alu() {
        static const uint8_t imed[] = {0, 2, 3, 0x38, 0x3A, 0x3B, 0x3C, 0x3E, 0x3F}, var[] = {4, 6, 7, 0x14, 0x16, 0x17};
        static const uint8_t tres[] = {0x0A, 0x0B, 0x20, 0x21, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x2A, 0x2B, 0x2C, 0x2D, 0x2D, 0x2E, 0x2F};
        static const uint8_t im[] = {8, 9, 9, 10, 11, 12, 13, 14, 0x18, 0x19}, move[] = {0x10, 0x12}, md[] = {0x18, 0x19, 0x1A, 0x1B};
        switch (a(8)) {
            case 0: return R(0, reg(), reg(), a(32), um(imed));
            case 1: return R(reg(), reg(), reg(), 0, um(var));
            case 2: return R(reg(), reg(), a(2) ? reg() : 0, 0, um(md));
            case 3: return a(3) ? R(0, 0, reg(), 0, um(move)) : R(reg(), 0, 0, 0, a(2) ? 0x11 : 0x13);
            case 4: case 5: return R(reg(), reg(), reg(), 0, um(tres));
            case 6: return I(um(im), reg(), reg(), rng());
            default: return a(3) ? I(0x0F, 0, reg(), rng()) : a(2) ? R(reg(), 0, reg(), 0, 0x28 + a(2)) : I(1, reg(), 0x18 + a(2), rng());
        }
    }
    uint32_t mmi() {
        static const uint8_t soltas[] = {0, 1, 4, 0x10, 0x11, 0x12, 0x13, 0x18, 0x19, 0x1A, 0x1B, 0x20, 0x21, 0x34, 0x36, 0x37, 0x3C, 0x3E, 0x3F};
        static const uint8_t m0[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1E, 0x1F};
        static const uint8_t m1[] = {1, 2, 3, 4, 5, 6, 7, 10, 0x10, 0x11, 0x12, 0x14, 0x15, 0x16, 0x18, 0x19, 0x1A, 0x1B};
        static const uint8_t m2[] = {0, 2, 3, 4, 8, 9, 10, 0xC, 0xD, 0xE, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F};
        static const uint8_t m3[] = {0, 3, 8, 9, 10, 0xC, 0xD, 0xE, 0x12, 0x13, 0x1A, 0x1B, 0x1E};
        switch (a(7)) {
            case 0: return R(reg(), reg(), reg(), a(32), um(soltas), 0x1C);
            case 1: return R(reg(), 0, reg(), a(5), 0x30 + a(4) / 3, 0x1C) & (a(2) ? ~0u : ~0x7C0u);
            case 2: case 3: return R(reg(), reg(), reg(), um(m0), 8, 0x1C);
            case 4: return R(reg(), reg(), reg(), um(m1), 0x28, 0x1C);
            case 5: return R(reg(), reg(), reg(), um(m2), 9, 0x1C);
            default: return R(reg(), reg(), reg(), um(m3), 0x29, 0x1C);
        }
    }
    uint32_t fpu() {
        static const uint8_t f[] = {0, 1, 2, 3, 4, 5, 6, 7, 0x16, 0x18, 0x19, 0x1A, 0x1C, 0x1D, 0x1E, 0x1F, 0x24, 0x28, 0x29, 0x30, 0x32, 0x34, 0x36}, t[] = {0, 2, 4, 6};
        switch (a(8)) {
            case 0: return R(um(t), reg(), a(3) ? a(32) : 31, 0, 0, 0x11);
            case 1: return R(20, 0, a(32), a(32), 32, 0x11);
            default: return R(16, a(32), a(32), a(32), um(f), 0x11);
        }
    }
    uint32_t mem() {
        static const uint8_t ops[] = {0x1A, 0x1B, 0x1E, 0x1E, 0x1F, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x2B, 0x2C, 0x2D, 0x2E, 0x31, 0x37, 0x37, 0x39, 0x3F, 0x3F};
        const uint32_t o = um(ops);
        uint32_t off = a(0x1000);
        if (o == 0x21 || o == 0x25 || o == 0x29) off &= ~1u;
        if (o == 0x23 || o == 0x27 || o == 0x2B || o == 0x31 || o == 0x39) off &= ~3u;
        return I(o, 28, o == 0x31 || o == 0x39 ? a(32) : reg(), off);
    }
    uint32_t cop0() {
        switch (a(5)) {
            case 0: return R(16, 0, 0, 0, 0x38 + a(2), 0x10);
            case 1: return R(0, reg(), 9, 0, 0, 0x10);
            case 2: return R(4, reg(), 25, 0, a(4), 0x10);
            case 3: return R(0, reg(), 25, 0, a(4), 0x10);
            default: return a(2) ? 0x0000000C : 0x0000000D;
        }
    }
    uint32_t cop2() {
        static const uint8_t mov[] = {1, 1, 2, 5, 5, 6}, cr[] = {1, 2, 3, 4, 15, 16, 17, 18, 20, 21, 22, 27}, baixas[] = {0x30, 0x31, 0x32, 0x34, 0x35};
        static const uint8_t esp[] = {0x30, 0x31, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40, 0x41, 0x42, 0x43};
        const uint32_t co = 1u << 25 | 0x12u << 26;
        switch (a(8)) {
            case 0: { const uint32_t o = um(mov); return R(o, reg(), o & 2 ? um(cr) : a(32), 0, 0, 0x12); }
            case 1: return I(a(2) ? 0x36 : 0x3E, 28, a(32), a(0x100) * 16);
            case 2: return co | R(a(16), a(16), a(16), a(16), um(baixas));
            case 3: { const uint32_t n = um(esp); return co | R(a(16), a(32), a(32), n >> 2, 0x3C | (n & 3)); }
            case 4: case 5: { const uint32_t n = a(0x30); return n == 0x2B ? 0 : co | R(a(16), a(32), a(32), n >> 2, 0x3C | (n & 3)); }
            default: return co | R(a(16), a(32), a(32), a(32), a(0x30));
        }
    }
    uint32_t simples() { if (a(6) == 0) return cop2(); const uint32_t k = a(24); return k < 7 ? alu() : k < 12 ? mem() : k < 17 ? fpu() : k < 23 ? mmi() : cop0(); }
    std::vector<uint32_t> programa(size_t n) {
        std::vector<uint32_t> p;
        while (p.size() < n) {
            const uint32_t pc = kBase + 4 * (uint32_t)p.size(), s = 2 + a(5);
            if (a(9)) { p.push_back(simples()); continue; }
            switch (a(6)) {
                case 0: case 1: p.push_back(I(4 + a(4) + (a(2) ? 0x10 : 0), reg(), reg(), s)); break;
                case 2: p.push_back(I(1, reg(), a(4) | (a(2) ? 0x10 : 0), s)); break;
                case 3: p.push_back((a(2) ? 0x08000000u : 0x0C000000u) | (((pc + 4 + 4 * s) >> 2) & 0x03FFFFFF)); break;
                case 4: p.push_back(0x11u << 26 | 8u << 21 | a(4) << 16 | s); break;
                default: {
                    for (int q = 0; q < 8; q++) p.push_back(alu());
                    const uint32_t d = kBase + 4 * (uint32_t)p.size() + 4 * (4 + a(4));
                    p.push_back(I(0x0F, 0, 25, d >> 16)), p.push_back(I(0x0D, 25, 25, d)), p.push_back(a(2) ? R(25, 0, 0, 0, 8) : R(25, 0, 31, 0, 9));
                }
            }
            p.push_back(simples());
        }
        for (int q = 0; q < 8; q++) p.push_back(0);
        p.push_back(0x1000FFFF), p.push_back(0);
        return p;
    }
};

void aleatorios(int rodadas) {
    std::mt19937 rng(5900);
    uint64_t instr = 0;
    int chegaram = 0;
    for (int k = 0; k < rodadas && !falhas; k++) {
        Maq mq(k & 1);
        Gerador g{rng};
        const auto p = g.programa(3000);
        for (size_t j = 0; j < p.size(); j++) mq.esc32(kBase + 4 * (uint32_t)j, p[j]);
        for (uint32_t e = 0; e < 0x1100; e += 4) mq.esc32(kDados + e, valor(rng));
        V::reiniciar(mq.ctx, kBase);
        uint32_t* r = mq.ctx.regs;
        for (int j = 4; j < 80; j++) r[j] = valor(rng);
        for (int j = V::HI; j < V::C0; j++) r[j] = valor(rng);
        for (int j = 0; j < 33; j++) r[V::FPR + j] = valor(rng);
        r[V::ACC] &= 0xFF7FFFFF;
        for (int j = rhemu::vu::VF + 4; j < rhemu::vu::VI; j++) r[j] = valor(rng);
        for (int j = 1; j < 16; j++) r[rhemu::vu::VI + j] = rng() & 0xFFFF;
        for (int j = 0; j < 7; j++) r[rhemu::vu::ACC + j] = valor(rng) & 0xFF7FFFFF;
        r[4 * 28] = kDados;
        const uint32_t fim = kBase + 4 * (uint32_t)(p.size() - 2);
        for (int f = 0; f < 9000 && mq.ctx.pc != fim && !mq.exec->diferenca(); f++) mq.exec->rodar(mq.ctx.ciclos + 1 + rng() % 300);
        if (mq.exec->diferenca()) {
            CONFERE(false, "programa %d:\n%s", k, mq.exec->relatorio().c_str());
            break;
        }
        chegaram += mq.ctx.pc == fim;
        if (mq.ctx.pc != fim) std::printf("  programa %d parou em %X\n", k, (unsigned)mq.ctx.pc);
        instr += mq.exec->estatistica().instrucoes_comparadas;
    }
    std::printf("EE: %d programas aleatórios (%d até o fim), %llu instruções comparadas (%s)\n", rodadas, chegaram,
                (unsigned long long)instr, jit::nome_motor(jit::motor_padrao()));
    CONFERE(chegaram == rodadas, "nem todo programa chegou ao fim");
}
}  // namespace

int main(int argc, char** argv) {
    aleatorios((argc > 1 ? std::atoi(argv[1]) : 60) * 2);
    std::printf(falhas ? "%d falha(s)\n" : "teste_ee: tudo certo\n", falhas);
    return falhas != 0;
}
