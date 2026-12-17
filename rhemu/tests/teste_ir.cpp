// Teste diferencial da IR: blocos aleatórios rodados (1) no interpretador, (2) no interpretador depois
// de otimizados nos dois níveis e (3) no gerador nativo (x86-64 no PC, ARM64 no qemu/Switch), sem e
// com otimização. Registradores, memória, sequência de escritas e próximo PC têm que bater.
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "../src/tradutor/gerador.h"
#include "../src/tradutor/interp.h"
#include "../src/tradutor/memexec.h"
#include "../src/tradutor/otimizador.h"

using namespace rh::tr;

namespace {

int falhas = 0;
#define CONFERIR(c, ...)                                  \
    do {                                                  \
        if (!(c)) {                                       \
            falhas++;                                     \
            std::printf("FALHOU %s:%d: ", __FILE__, __LINE__); \
            std::printf(__VA_ARGS__);                     \
            std::printf("\n");                            \
        }                                                 \
    } while (0)

struct Maquina {
    uint8_t mem[256];
    std::vector<uint32_t> escritas;
};
uint32_t ler8(void* u, uint32_t e) { return ((Maquina*)u)->mem[e & 0xFF]; }
uint32_t ler16(void* u, uint32_t e) { auto* m = (Maquina*)u; return m->mem[e & 0xFF] | m->mem[(e + 1) & 0xFF] << 8; }
uint32_t ler32(void* u, uint32_t e) { return ler16(u, e) | ler16(u, e + 2) << 16; }
void esc8(void* u, uint32_t e, uint32_t v) {
    auto* m = (Maquina*)u;
    m->mem[e & 0xFF] = (uint8_t)v;
    m->escritas.push_back((e & 0xFF) << 24 | (v & 0xFFFFFF));
}
void esc16(void* u, uint32_t e, uint32_t v) { esc8(u, e, v); esc8(u, e + 1, v >> 8); }
void esc32(void* u, uint32_t e, uint32_t v) { esc16(u, e, v); esc16(u, e + 2, v >> 16); }
uint32_t ajuda0(Contexto* c, uint32_t a, uint32_t b) {
    c->regs[1] ^= a;  // ajuda lê e escreve registrador: o otimizador tem que respeitar
    return a * 3 + (b ^ c->regs[0]);
}

Bloco aleatorio(std::mt19937& rng, int n) {
    Bloco b;
    Montador m(b);
    std::vector<uint32_t> vals;
    auto qualquer = [&]() { return vals[rng() % vals.size()]; };
    auto constante = [&]() -> uint32_t {
        switch (rng() % 6) {
            case 0: return 0;
            case 1: return 1;
            case 2: return 0xFFFFFFFFu;
            case 3: return rng() % 40;
            default: return rng();
        }
    };
    vals.push_back(m.k(constante()));
    vals.push_back(m.ler(rng() % 8));
    for (int i = 0; i < n; i++) {
        int r = rng() % 100;
        if (r < 12) vals.push_back(m.k(constante()));
        else if (r < 22) vals.push_back(m.ler(rng() % 8));
        else if (r < 32) m.esc(rng() % 8, qualquer());
        else if (r < 70) {
            static const Op ops[] = {Op::Soma, Op::Sub, Op::E, Op::Ou, Op::Xou, Op::Shl, Op::Shr, Op::Sar, Op::Mul,
                                     Op::Igual, Op::Dif, Op::MenorU, Op::MenorS};
            Op op = ops[rng() % (sizeof ops / sizeof ops[0])];
            uint32_t x = qualquer(), y = rng() % 4 == 0 ? x : qualquer();
            vals.push_back(m.emitir(op, x, y));
        } else if (r < 76) {
            static const Op ops[] = {Op::Nao, Op::Ext8s, Op::Ext16s};
            vals.push_back(m.emitir(ops[rng() % 3], qualquer()));
        } else if (r < 80) vals.push_back(m.sel(qualquer(), qualquer(), qualquer()));
        else if (r < 86) {
            static const Op ops[] = {Op::Ler8, Op::Ler16, Op::Ler32};
            vals.push_back(m.emitir(ops[rng() % 3], qualquer()));
        } else if (r < 92) {
            static const Op ops[] = {Op::Esc8, Op::Esc16, Op::Esc32};
            m.emitir(ops[rng() % 3], qualquer(), qualquer());
        } else if (r < 95) vals.push_back(m.ajuda(0, qualquer(), qualquer()));
        else if (r < 98) {
            uint32_t c = m.e(qualquer(), m.k(rng() % 3 == 0 ? 0 : 7));  // saída lateral nem sempre tomada
            vals.push_back(c);
            m.sai_se(c, qualquer());
        } else {
            vals.push_back(m.k(0x1000 + i));
        }
    }
    m.sai(qualquer());
    return b;
}

struct Resultado {
    uint32_t pc;
    uint32_t regs[8];
    uint8_t mem[256];
    std::vector<uint32_t> escritas;
    bool operator==(const Resultado& o) const {
        return pc == o.pc && !std::memcmp(regs, o.regs, sizeof regs) && !std::memcmp(mem, o.mem, sizeof mem) &&
               escritas == o.escritas;
    }
};

struct Inicial {
    uint32_t regs[8];
    uint8_t mem[256];
};

template <class F>
Resultado rodar(const Inicial& ini, F executar) {
    Maquina maq;
    std::memcpy(maq.mem, ini.mem, 256);
    Contexto ctx;
    std::memcpy(ctx.regs, ini.regs, sizeof ini.regs);
    ctx.usuario = &maq;
    ctx.ler8 = ler8; ctx.ler16 = ler16; ctx.ler32 = ler32;
    ctx.esc8 = esc8; ctx.esc16 = esc16; ctx.esc32 = esc32;
    ctx.ajudas[0] = ajuda0;
    Resultado r;
    r.pc = executar(ctx);
    std::memcpy(r.regs, ctx.regs, sizeof r.regs);
    std::memcpy(r.mem, maq.mem, 256);
    r.escritas = maq.escritas;
    return r;
}

}  // namespace

int main(int argc, char** argv) {
    const int rodadas = argc > 1 ? std::atoi(argv[1]) : 3000;
    std::mt19937 rng(12345);
    MemoriaExec mem(64u << 20);
    std::vector<uint32_t> rascunho;
    std::vector<uint8_t> codigo;
    std::printf("alvo nativo: %s\n", !kTemAlvoNativo ? "nenhum" : kAlvoNativo == Alvo::X64 ? "x86-64" : "arm64");
    uint64_t antes = 0, depois_r = 0, depois_o = 0;

    // Casos fixos do otimizador.
    {
        Bloco b;
        Montador m(b);
        uint32_t x = m.ler(0);
        uint32_t s = m.soma(m.k(2), m.k(3));          // dobra: 5
        uint32_t t = m.soma(x, m.k(0));               // x + 0 = x
        m.esc(1, m.soma(t, s));
        m.esc(2, m.k(9));                             // morta: sobrescrita antes de ler
        m.esc(2, m.ler(1));                           // encaminhamento: r1 já é conhecido
        m.sai(m.k(0x42));
        otimizar(b, {Nivel::Otimizado, 0});
        std::string e;
        CONFERIR(validar(b, &e), "%s", e.c_str());
        int escs = 0, lers = 0;
        for (auto& i : b.insts) { escs += i.op == Op::EscReg; lers += i.op == Op::LerReg; }
        CONFERIR(escs == 2 && lers == 1, "otimizador fixo: %d escritas, %d leituras\n%s", escs, lers, listar(b).c_str());
    }

    for (int k = 0; k < rodadas; k++) {
        Bloco b = aleatorio(rng, 5 + (int)(rng() % 120));
        std::string erro;
        if (!validar(b, &erro)) { CONFERIR(false, "bloco aleatório inválido: %s", erro.c_str()); continue; }
        Inicial ini;
        for (auto& r : ini.regs) r = rng() % 3 == 0 ? rng() % 4 : rng();
        for (auto& x : ini.mem) x = (uint8_t)rng();

        Bloco rap = b, oti = b;
        otimizar(rap, {Nivel::Rapido, 0});
        otimizar(oti, {Nivel::Otimizado, 0});
        CONFERIR(validar(rap, &erro), "rápido inválido: %s", erro.c_str());
        CONFERIR(validar(oti, &erro), "otimizado inválido: %s", erro.c_str());
        antes += b.insts.size();
        depois_r += rap.insts.size();
        depois_o += oti.insts.size();

        auto ref = rodar(ini, [&](Contexto& c) { return interpretar(b, c, rascunho); });
        auto r1 = rodar(ini, [&](Contexto& c) { return interpretar(rap, c, rascunho); });
        auto r2 = rodar(ini, [&](Contexto& c) { return interpretar(oti, c, rascunho); });
        CONFERIR(ref == r1, "rodada %d: otimizado (rápido) diverge\n%s", k, listar(b).c_str());
        CONFERIR(ref == r2, "rodada %d: otimizado (completo) diverge\n%s", k, listar(b).c_str());

        if (kTemAlvoNativo) {
            for (const Bloco* bl : {&b, &oti}) {
                if (!gerar(kAlvoNativo, *bl, codigo, &erro)) { CONFERIR(false, "gerador: %s", erro.c_str()); continue; }
                void* p = mem.colocar(codigo);
                if (!p) { mem.limpar(); p = mem.colocar(codigo); }
                auto fn = (FnBloco)p;
                auto rn = rodar(ini, [&](Contexto& c) { return fn(&c); });
                CONFERIR(ref == rn, "rodada %d: gerador nativo diverge (pc %x vs %x)\n%s", k, rn.pc, ref.pc,
                         listar(*bl).c_str());
            }
        }
        if (falhas > 5) break;
    }
    std::printf("instruções da IR: %llu -> rápido %llu (%.0f%%) -> otimizado %llu (%.0f%%)\n",
                (unsigned long long)antes, (unsigned long long)depois_r, 100.0 * depois_r / antes,
                (unsigned long long)depois_o, 100.0 * depois_o / antes);
    std::printf("%s: %d rodadas, %d falhas\n", falhas ? "FALHOU" : "OK", rodadas, falhas);
    return falhas ? 1 : 0;
}
