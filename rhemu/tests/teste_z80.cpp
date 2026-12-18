// RH-Emu — teste do tradutor do Zilog Z80 (S4, D-75): SingleStepTests/z80 (o começo de cada um dos 1.604
// arquivos, baixado na hora por tests/baixar-externos.sh). Cada teste roda uma instrução pelo executor com o modo
// de comparação ligado (tradutor × z80.h do floooh/chips) e o resultado é conferido com o arquivo: registradores,
// memória, portas e T-states.
// Uso: teste_z80 <pasta tests/externos> [máximo de testes por arquivo]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../src/core/jit/executor.hpp"
#include "../src/core/z80/interpretador.hpp"
#include "../src/core/z80/tradutor.hpp"
#include "json_mini.hpp"

using namespace rhemu;
using namespace rhemu::jit;
namespace z = rhemu::z80;

static int falhas = 0;
#define CONFERE(c, ...)                                         \
    do {                                                        \
        if (!(c)) {                                             \
            std::printf("FALHOU %s:%d: ", __FILE__, __LINE__);  \
            std::printf(__VA_ARGS__);                           \
            std::printf("\n");                                  \
            falhas++;                                           \
        }                                                       \
    } while (0)

namespace {

struct Maquina {
    Mapa mapa;
    Contexto ctx;
    z::Interpretador ref;
    z::Tradutor trad;
    std::vector<uint8_t> ram = std::vector<uint8_t>(0x10000, 0);
    std::vector<uint32_t> tocados;
    std::map<uint32_t, uint32_t> portas_ler;        // porta -> valor (do arquivo)
    std::vector<std::pair<uint32_t, uint32_t>> escritas_porta;
    std::unique_ptr<Executor> exec;

    Maquina() {
        mapa.preparar(17, 10);
        mapa.bits_pc = 16;
        trad.max_instrucoes = 1;
        mapa.ligar(0, 0x10000, ram.data(), true, true);
        mapa.chip = this;
        mapa.chip_ler = [](void* c, uint32_t e) -> uint32_t {
            auto* mq = static_cast<Maquina*>(c);
            auto it = mq->portas_ler.find(e & 0xFFFF);
            return it == mq->portas_ler.end() ? 0xFF : it->second;
        };
        mapa.chip_esc = [](void* c, uint32_t e, uint32_t v) {
            static_cast<Maquina*>(c)->escritas_porta.push_back({e & 0xFFFF, v & 0xFF});
        };
        OpcoesExecutor o;
        o.memoria = 8u << 20;
        exec = std::make_unique<Executor>(trad, ref, ctx, mapa, o);
        exec->comparar(true);
    }
};

struct Contagem {
    uint64_t rodados = 0, errados = 0, ciclos_errados = 0, arquivos = 0;
};

void por_estado(Maquina& mq, const json_mini::Valor& s) {
    Contexto& c = mq.ctx;
    c.regs[z::A] = s["a"].u();
    c.regs[z::F] = s["f"].u();
    c.regs[z::B] = s["b"].u();
    c.regs[z::C] = s["c"].u();
    c.regs[z::D] = s["d"].u();
    c.regs[z::E] = s["e"].u();
    c.regs[z::H] = s["h"].u();
    c.regs[z::L] = s["l"].u();
    c.regs[z::IX] = s["ix"].u();
    c.regs[z::IY] = s["iy"].u();
    c.regs[z::SP] = s["sp"].u();
    c.regs[z::I] = s["i"].u();
    c.regs[z::R] = s["r"].u() & 0x7F;
    c.regs[z::R7] = s["r"].u() & 0x80;
    c.regs[z::AF2] = s["af_"].u();
    c.regs[z::BC2] = s["bc_"].u();
    c.regs[z::DE2] = s["de_"].u();
    c.regs[z::HL2] = s["hl_"].u();
    c.regs[z::WZ] = s["wz"].u();
    c.regs[z::IM] = s["im"].u();
    c.regs[z::IFF1] = s["iff1"].u();
    c.regs[z::IFF2] = s["iff2"].u();
    c.regs[z::EI] = s["ei"].u();
    c.regs[z::HALT] = 0;
    c.pc = s["pc"].u();
    for (const auto& par : s["ram"].lista) {
        mq.ram[par[0].u() & 0xFFFF] = (uint8_t)par[1].u();
        mq.tocados.push_back(par[0].u() & 0xFFFF);
    }
}

bool rodar_teste(Maquina& mq, const json_mini::Valor& t, std::string& erro, bool& ciclo_errado) {
    for (uint32_t a : mq.tocados) mq.ram[a] = 0;
    mq.tocados.clear();
    mq.portas_ler.clear();
    mq.escritas_porta.clear();
    mq.exec->esquecer_tudo();
    for (const auto& p : t["ports"].lista)
        if (p[2].texto == "r") mq.portas_ler[p[0].u() & 0xFFFF] = p[1].u();
    por_estado(mq, t["initial"]);
    const uint32_t c0 = mq.ctx.ciclos;
    mq.exec->rodar(c0 + 1);
    if (mq.exec->diferenca()) {
        erro = "diferença tradutor × referência:\n" + mq.exec->relatorio();
        return false;
    }
    const auto& f = t["final"];
    const Contexto& c = mq.ctx;
    struct Par {
        const char* nome;
        uint32_t tem, esp;
    };
    const Par pares[] = {
        {"pc", c.pc & 0xFFFF, f["pc"].u()},       {"a", c.regs[z::A], f["a"].u()},
        {"f", c.regs[z::F], f["f"].u()},          {"b", c.regs[z::B], f["b"].u()},
        {"c", c.regs[z::C], f["c"].u()},          {"d", c.regs[z::D], f["d"].u()},
        {"e", c.regs[z::E], f["e"].u()},          {"h", c.regs[z::H], f["h"].u()},
        {"l", c.regs[z::L], f["l"].u()},          {"ix", c.regs[z::IX], f["ix"].u()},
        {"iy", c.regs[z::IY], f["iy"].u()},       {"sp", c.regs[z::SP], f["sp"].u()},
        {"i", c.regs[z::I], f["i"].u()},          {"r", z::ler_r(c), f["r"].u()},
        {"af_", c.regs[z::AF2], f["af_"].u()},    {"bc_", c.regs[z::BC2], f["bc_"].u()},
        {"de_", c.regs[z::DE2], f["de_"].u()},    {"hl_", c.regs[z::HL2], f["hl_"].u()},
        {"wz", c.regs[z::WZ], f["wz"].u()},       {"im", c.regs[z::IM], f["im"].u()},
        {"iff1", c.regs[z::IFF1], f["iff1"].u()}, {"iff2", c.regs[z::IFF2], f["iff2"].u()},
    };
    char buf[200];
    for (const Par& p : pares)
        if (p.tem != p.esp) {
            std::snprintf(buf, sizeof buf, "%s = %X, esperado %X", p.nome, p.tem, p.esp);
            erro = buf;
            return false;
        }
    for (const auto& par : f["ram"].lista) {
        const uint32_t a = par[0].u() & 0xFFFF;
        mq.tocados.push_back(a);
        if (mq.ram[a] != par[1].u()) {
            std::snprintf(buf, sizeof buf, "memória $%04X = %02X, esperado %02X", a, mq.ram[a], par[1].u());
            erro = buf;
            return false;
        }
    }
    size_t n_esc = 0;
    for (const auto& p : t["ports"].lista)
        if (p[2].texto == "w") {
            if (n_esc >= mq.escritas_porta.size() || mq.escritas_porta[n_esc].first != (p[0].u() & 0xFFFF) ||
                mq.escritas_porta[n_esc].second != p[1].u()) {
                std::snprintf(buf, sizeof buf, "escrita na porta %04X = %02X não veio", p[0].u(), p[1].u());
                erro = buf;
                return false;
            }
            n_esc++;
        }
    ciclo_errado = c.ciclos - c0 != t["cycles"].lista.size();
    return true;
}

void single_step(const std::string& pasta, int maximo) {
    Maquina mq;
    Contagem tot;
    std::map<std::string, int> errados_por_op, ciclos_por_op;
    std::map<std::string, std::string> primeiro_por_op;
    const char* so = std::getenv("SO_OP");
    std::ifstream lista(pasta + "/../dados/z80-arquivos.txt");
    std::string nome;
    while (std::getline(lista, nome)) {
        if (nome.empty()) continue;
        if (so && std::string(so) != nome) continue;
        std::ifstream in(pasta + "/z80/" + nome, std::ios::binary);
        if (!in) continue;
        const std::string dados((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        json_mini::Leitor l(dados.data(), dados.data() + dados.size());
        if (!l.comecar_lista()) continue;
        tot.arquivos++;
        json_mini::Valor t;
        for (int n = 0; n < maximo && l.proximo(t); n++, t = json_mini::Valor{}) {
            std::string erro;
            bool ciclo = false;
            tot.rodados++;
            if (!rodar_teste(mq, t, erro, ciclo)) {
                tot.errados++;
                errados_por_op[nome]++;
                if (erro.rfind("diferença", 0) == 0) {
                    CONFERE(false, "%s %s: %s", nome.c_str(), t["name"].texto.c_str(), erro.c_str());
                    return;
                }
                if (!primeiro_por_op.count(nome)) primeiro_por_op[nome] = t["name"].texto + ": " + erro;
            } else if (ciclo) {
                tot.ciclos_errados++;
                ciclos_por_op[nome]++;
            }
        }
    }
    if (tot.arquivos == 0) {
        std::printf("SingleStepTests/z80: arquivos não encontrados (rode tests/baixar-externos.sh); pulado\n");
        return;
    }
    std::printf("SingleStepTests/z80: %llu arquivos, %llu testes com comparação, %llu diferentes do arquivo, %llu com "
                "ciclos diferentes\n", (unsigned long long)tot.arquivos, (unsigned long long)tot.rodados,
                (unsigned long long)tot.errados, (unsigned long long)tot.ciclos_errados);
    for (const auto& [k, v] : errados_por_op)
        std::printf("  %s: %d diferentes (1º: %s)\n", k.c_str(), v, primeiro_por_op[k].c_str());
    for (const auto& [k, v] : ciclos_por_op) std::printf("  %s: %d com ciclos diferentes\n", k.c_str(), v);
    std::printf("  executor: %llu fatias comparadas\n", (unsigned long long)mq.exec->estatistica().janelas);
    CONFERE(tot.errados * 50 < tot.rodados, "diferentes do arquivo demais: %llu", (unsigned long long)tot.errados);
    CONFERE(tot.ciclos_errados * 50 < tot.rodados, "ciclos diferentes demais: %llu",
            (unsigned long long)tot.ciclos_errados);
}

// Programas aleatórios: os 64 KB inteiros com bytes sorteados (código em qualquer lugar, saltos para qualquer lugar,
// código que se reescreve), blocos longos e uma interrupção (IM 1/IM 2/NMI) de vez em quando. Cada fatia é comparada.
void aleatorios(int programas, int fatias) {
    uint64_t instrucoes = 0, interrupcoes = 0;
    uint32_t semente = 12345;
    auto sorteio = [&] {
        semente = semente * 1664525u + 1013904223u;
        return semente >> 8;
    };
    for (int pr = 0; pr < programas; pr++) {
        Maquina mq;
        mq.trad.max_instrucoes = 48;
        for (auto& b : mq.ram) b = (uint8_t)sorteio();
        z::reiniciar(mq.ctx);
        for (int r : {z::A, z::F, z::B, z::C, z::D, z::E, z::H, z::L, z::I}) mq.ctx.regs[r] = sorteio() & 0xFF;
        for (int r : {z::IX, z::IY, z::SP, z::AF2, z::BC2, z::DE2, z::HL2, z::WZ}) mq.ctx.regs[r] = sorteio() & 0xFFFF;
        mq.ctx.regs[z::IM] = pr % 3;
        mq.ctx.pc = sorteio() & 0xFFFF;
        mq.portas_ler[0x1234] = 0x5A;
        for (int f = 0; f < fatias && !mq.exec->diferenca(); f++) {
            if (mq.ctx.regs[z::HALT] || f % 7 == 6) {
                if (f % 3 == 0) {
                    z::interromper(mq.ctx, mq.exec->barramento(), true);
                    interrupcoes++;
                } else if (z::aceita_int(mq.ctx) || mq.ctx.regs[z::HALT]) {
                    mq.ctx.regs[z::IFF1] = 1;
                    z::interromper(mq.ctx, mq.exec->barramento(), false, (uint8_t)sorteio());
                    interrupcoes++;
                }
            }
            mq.exec->rodar(mq.ctx.ciclos + 300);
        }
        if (mq.exec->diferenca()) {
            CONFERE(false, "programa aleatório %d:\n%s", pr, mq.exec->relatorio().c_str());
            return;
        }
        instrucoes += mq.exec->estatistica().instrucoes_comparadas;
    }
    std::printf("Programas aleatórios Z80: %d programas, %llu instruções comparadas sem diferença, %llu interrupções\n",
                programas, (unsigned long long)instrucoes, (unsigned long long)interrupcoes);
}

}  // namespace

int main(int argc, char** argv) {
    const std::string pasta = argc > 1 ? argv[1] : "tests/externos";
    const int maximo = argc > 2 ? std::atoi(argv[2]) : 1000;
    aleatorios(maximo >= 100 ? 40 : 4, maximo >= 100 ? 400 : 100);
    single_step(pasta, maximo);
    if (falhas) {
        std::printf("%d falha(s)\n", falhas);
        return 1;
    }
    std::printf("teste_z80: tudo certo\n");
    return 0;
}
