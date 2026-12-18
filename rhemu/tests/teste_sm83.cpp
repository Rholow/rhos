// RH-Emu — teste do tradutor do Sharp SM83 (Game Boy e Color; S4, D-76): SingleStepTests/sm83 (o começo de cada
// um dos 500 arquivos, baixado na hora por tests/baixar-externos.sh) e programas aleatórios. Cada teste roda pelo
// executor com o modo de comparação ligado (tradutor × interpretador de referência) e o resultado é conferido com
// o arquivo: registradores, memória e ciclos.
// Uso: teste_sm83 <pasta tests/externos> [máximo de testes por arquivo]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../src/core/jit/executor.hpp"
#include "../src/core/sm83/interpretador.hpp"
#include "../src/core/sm83/tradutor.hpp"
#include "json_mini.hpp"

using namespace rhemu;
using namespace rhemu::jit;
namespace s = rhemu::sm83;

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

// 64 KB de RAM; $FF00–$FF7F é chip (como os registradores de E/S do Game Boy) para exercitar o caminho lento.
struct Maquina {
    Mapa mapa;
    Contexto ctx;
    s::Interpretador ref;
    s::Tradutor trad;
    std::vector<uint8_t> ram = std::vector<uint8_t>(0x10000, 0);
    std::vector<uint32_t> tocados;
    std::unique_ptr<Executor> exec;

    explicit Maquina(bool chip_es = false) {
        mapa.preparar(16, 7);
        trad.max_instrucoes = 1;
        mapa.ligar(0, 0x10000, ram.data(), true, true);
        if (chip_es) {
            mapa.ler[0xFF00 >> 7] = nullptr;
            mapa.esc[0xFF00 >> 7] = nullptr;
        }
        mapa.chip = this;
        mapa.chip_ler = [](void* c, uint32_t e) -> uint32_t { return static_cast<Maquina*>(c)->ram[e & 0xFFFF]; };
        mapa.chip_esc = [](void* c, uint32_t e, uint32_t v) { static_cast<Maquina*>(c)->ram[e & 0xFFFF] = (uint8_t)v; };
        OpcoesExecutor o;
        o.memoria = 8u << 20;
        exec = std::make_unique<Executor>(trad, ref, ctx, mapa, o);
        exec->comparar(true);
    }
};

struct Contagem {
    uint64_t rodados = 0, errados = 0, ciclos_errados = 0, arquivos = 0;
};

void por_estado(Maquina& mq, const json_mini::Valor& e) {
    Contexto& c = mq.ctx;
    c.regs[s::A] = e["a"].u();
    c.regs[s::F] = e["f"].u();
    c.regs[s::B] = e["b"].u();
    c.regs[s::C] = e["c"].u();
    c.regs[s::D] = e["d"].u();
    c.regs[s::E] = e["e"].u();
    c.regs[s::H] = e["h"].u();
    c.regs[s::L] = e["l"].u();
    c.regs[s::SP] = e["sp"].u();
    c.regs[s::IME] = e["ime"].u();
    c.regs[s::EI] = 0;
    c.regs[s::HALT] = 0;
    c.regs[s::PARADO] = 0;
    c.pc = e["pc"].u();
    for (const auto& par : e["ram"].lista) {
        mq.ram[par[0].u() & 0xFFFF] = (uint8_t)par[1].u();
        mq.tocados.push_back(par[0].u() & 0xFFFF);
    }
}

bool rodar_teste(Maquina& mq, const json_mini::Valor& t, std::string& erro, bool& ciclo_errado) {
    for (uint32_t a : mq.tocados) mq.ram[a] = 0;
    mq.tocados.clear();
    mq.exec->esquecer_tudo();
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
        {"pc", c.pc & 0xFFFF, f["pc"].u()}, {"a", c.regs[s::A], f["a"].u()},   {"f", c.regs[s::F], f["f"].u()},
        {"b", c.regs[s::B], f["b"].u()},    {"c", c.regs[s::C], f["c"].u()},   {"d", c.regs[s::D], f["d"].u()},
        {"e", c.regs[s::E], f["e"].u()},    {"h", c.regs[s::H], f["h"].u()},   {"l", c.regs[s::L], f["l"].u()},
        {"sp", c.regs[s::SP], f["sp"].u()}, {"ime", c.regs[s::IME], f["ime"].u()},
        {"ei", c.regs[s::EI], f["ei"].u()},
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
    ciclo_errado = c.ciclos - c0 != 4 * t["cycles"].lista.size();
    return true;
}

void single_step(const std::string& pasta, int maximo) {
    Maquina mq;
    Contagem tot;
    std::map<std::string, int> errados_por_op, ciclos_por_op;
    std::map<std::string, std::string> primeiro_por_op;
    const char* so = std::getenv("SO_OP");
    std::ifstream lista(pasta + "/../dados/sm83-arquivos.txt");
    std::string nome;
    while (std::getline(lista, nome)) {
        if (nome.empty()) continue;
        if (so && std::string(so) != nome) continue;
        std::ifstream in(pasta + "/sm83/" + nome, std::ios::binary);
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
        std::printf("SingleStepTests/sm83: arquivos não encontrados (rode tests/baixar-externos.sh); pulado\n");
        return;
    }
    std::printf("SingleStepTests/sm83: %llu arquivos, %llu testes com comparação, %llu diferentes do arquivo, %llu "
                "com ciclos diferentes\n", (unsigned long long)tot.arquivos, (unsigned long long)tot.rodados,
                (unsigned long long)tot.errados, (unsigned long long)tot.ciclos_errados);
    for (const auto& [k, v] : errados_por_op)
        std::printf("  %s: %d diferentes (1º: %s)\n", k.c_str(), v, primeiro_por_op[k].c_str());
    for (const auto& [k, v] : ciclos_por_op) std::printf("  %s: %d com ciclos diferentes\n", k.c_str(), v);
    std::printf("  executor: %llu fatias comparadas\n", (unsigned long long)mq.exec->estatistica().janelas);
    CONFERE(tot.errados == 0, "diferentes do arquivo: %llu", (unsigned long long)tot.errados);
    // HALT e STOP: o arquivo conta 3 ciclos de máquina; aqui são 4 T-states e o console espera à parte
    CONFERE(tot.ciclos_errados <= (uint64_t)(ciclos_por_op["76.json"] + ciclos_por_op["10.json"]) &&
                tot.ciclos_errados * 50 < tot.rodados,
            "ciclos diferentes demais: %llu", (unsigned long long)tot.ciclos_errados);
}

// Programas aleatórios: 64 KB sorteados (código em qualquer lugar, código que se reescreve, $FF00–$FF7F como
// chip), blocos longos, interrupções de vez em quando. Cada fatia é comparada.
void aleatorios(int programas, int fatias) {
    uint64_t instrucoes = 0, interrupcoes = 0;
    uint32_t semente = 4321;
    auto sorteio = [&] {
        semente = semente * 1664525u + 1013904223u;
        return semente >> 8;
    };
    for (int pr = 0; pr < programas; pr++) {
        Maquina mq(true);
        mq.trad.max_instrucoes = 48;
        for (auto& b : mq.ram) b = (uint8_t)sorteio();
        s::reiniciar(mq.ctx, pr & 1);
        for (int r : {s::A, s::B, s::C, s::D, s::E, s::H, s::L}) mq.ctx.regs[r] = sorteio() & 0xFF;
        mq.ctx.regs[s::F] = sorteio() & 0xF0;
        mq.ctx.regs[s::SP] = sorteio() & 0xFFFF;
        mq.ctx.pc = sorteio() & 0xFFFF;
        for (int f = 0; f < fatias && !mq.exec->diferenca(); f++) {
            Contexto& c = mq.ctx;
            if (c.regs[s::PARADO]) {  // STOP/travado: recomeça em outro lugar
                c.regs[s::PARADO] = 0;
                c.pc = sorteio() & 0xFFFF;
            }
            if (c.regs[s::HALT] || f % 5 == 4) {
                if (c.regs[s::IME]) {
                    s::interromper(c, mq.exec->barramento(), sorteio() % 5);
                    interrupcoes++;
                } else {
                    s::acordar(c);
                }
            }
            mq.exec->rodar(c.ciclos + 300);
        }
        if (mq.exec->diferenca()) {
            CONFERE(false, "programa aleatório %d:\n%s", pr, mq.exec->relatorio().c_str());
            return;
        }
        instrucoes += mq.exec->estatistica().instrucoes_comparadas;
    }
    std::printf("Programas aleatórios SM83: %d programas, %llu instruções comparadas sem diferença, %llu "
                "interrupções\n", programas, (unsigned long long)instrucoes, (unsigned long long)interrupcoes);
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
    std::printf("teste_sm83: tudo certo\n");
    return 0;
}
