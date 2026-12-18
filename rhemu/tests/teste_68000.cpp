// RH-Emu — teste do tradutor do Motorola 68000 (Mega Drive; S4, D-77): SingleStepTests/680x0 (o começo de cada um
// dos 123 arquivos do 68000, baixado e descompactado na hora por tests/baixar-externos.sh) e programas aleatórios.
// Cada teste roda pelo executor com o modo de comparação ligado (tradutor × Musashi) e o resultado é conferido com
// o arquivo: registradores, memória e ciclos.
// Uso: teste_68000 <pasta tests/externos> [máximo de testes por arquivo]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../src/core/jit/executor.hpp"
#include "../src/core/m68k/interpretador.hpp"
#include "../src/core/m68k/tradutor.hpp"
#include "json_mini.hpp"

using namespace rhemu;
using namespace rhemu::jit;
namespace k68 = rhemu::m68k;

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

// RAM de `tam` bytes espelhada nos 16 MB; `chip` = uma página de 4 KB em $A00000 vai pelo chip (caminho lento).
struct Maquina {
    Mapa mapa;
    Contexto ctx;
    k68::Interpretador ref;
    k68::Tradutor trad;
    std::vector<uint8_t> ram;
    std::vector<uint32_t> tocados;
    std::unique_ptr<Executor> exec;

    explicit Maquina(uint32_t tam, bool chip = false) : ram(tam, 0) {
        mapa.preparar(24, 12);
        mapa.grande_endian = true;
        trad.max_instrucoes = 1;
        for (uint32_t a = 0; a < (1u << 24); a += tam) mapa.ligar(a, tam, ram.data(), true, true);
        if (chip) {
            mapa.ler[0xA00000 >> 12] = nullptr;
            mapa.esc[0xA00000 >> 12] = nullptr;
        }
        mapa.chip = this;
        mapa.chip_ler = [](void* c, uint32_t e) -> uint32_t {
            auto* mq = static_cast<Maquina*>(c);
            return mq->ram[e & (mq->ram.size() - 1)];
        };
        mapa.chip_esc = [](void* c, uint32_t e, uint32_t v) {
            auto* mq = static_cast<Maquina*>(c);
            mq->ram[e & (mq->ram.size() - 1)] = (uint8_t)v;
        };
        OpcoesExecutor o;
        o.memoria = 8u << 20;
        exec = std::make_unique<Executor>(trad, ref, ctx, mapa, o);
        exec->comparar(true);
    }
    void poke(uint32_t a, uint32_t v) {
        a &= (uint32_t)ram.size() - 1;
        ram[a] = (uint8_t)v;
        tocados.push_back(a);
    }
};

struct Contagem {
    uint64_t rodados = 0, errados = 0, ciclos_errados = 0, arquivos = 0, erro_endereco = 0, traduzidos = 0;
};

void por_estado(Maquina& mq, const json_mini::Valor& e) {
    Contexto& c = mq.ctx;
    for (int i = 0; i < 8; i++) c.regs[k68::D0 + i] = e["d" + std::to_string(i)].u();
    for (int i = 0; i < 7; i++) c.regs[k68::A0 + i] = e["a" + std::to_string(i)].u();
    const uint32_t sr = e["sr"].u();
    c.regs[k68::SR] = sr;
    const bool s = sr & k68::SF;
    c.regs[k68::A7] = s ? e["ssp"].u() : e["usp"].u();
    c.regs[k68::OUTRO_SP] = s ? e["usp"].u() : e["ssp"].u();
    c.regs[k68::PARADO] = 0;
    c.pc = e["pc"].u() & 0xFFFFFF;
    const auto& pf = e["prefetch"].lista;
    for (size_t i = 0; i < pf.size() && i < 2; i++) {
        mq.poke(c.pc + 2 * (uint32_t)i, pf[i].u() >> 8);
        mq.poke(c.pc + 2 * (uint32_t)i + 1, pf[i].u() & 0xFF);
    }
    for (const auto& par : e["ram"].lista) mq.poke(par[0].u(), par[1].u());
}

bool rodar_teste(Maquina& mq, const json_mini::Valor& t, std::string& erro, bool& ciclo_errado, bool& traduzido) {
    for (uint32_t a : mq.tocados) mq.ram[a] = 0;
    mq.tocados.clear();
    mq.exec->esquecer_tudo();
    por_estado(mq, t["initial"]);
    const uint64_t ref0 = mq.exec->estatistica().passos_referencia;
    const uint32_t c0 = mq.ctx.ciclos;
    mq.exec->rodar(c0 + 1);
    traduzido = mq.exec->estatistica().passos_referencia == ref0;
    if (mq.exec->diferenca()) {
        erro = "diferença tradutor × referência:\n" + mq.exec->relatorio();
        return false;
    }
    const auto& f = t["final"];
    const Contexto& c = mq.ctx;
    char buf[200];
    auto compara = [&](const char* nome, uint32_t tem, uint32_t esp) {
        if (tem == esp) return true;
        std::snprintf(buf, sizeof buf, "%s = %X, esperado %X", nome, tem, esp);
        erro = buf;
        return false;
    };
    for (int i = 0; i < 8; i++)
        if (!compara(("d" + std::to_string(i)).c_str(), c.regs[k68::D0 + i], f["d" + std::to_string(i)].u()))
            return false;
    for (int i = 0; i < 7; i++)
        if (!compara(("a" + std::to_string(i)).c_str(), c.regs[k68::A0 + i], f["a" + std::to_string(i)].u()))
            return false;
    const bool s = c.regs[k68::SR] & k68::SF;
    if (!compara("sr", c.regs[k68::SR], f["sr"].u())) return false;
    if (!compara("ssp", s ? c.regs[k68::A7] : c.regs[k68::OUTRO_SP], f["ssp"].u())) return false;
    if (!compara("usp", s ? c.regs[k68::OUTRO_SP] : c.regs[k68::A7], f["usp"].u())) return false;
    if (!compara("pc", c.pc & 0xFFFFFF, f["pc"].u() & 0xFFFFFF)) return false;
    for (const auto& par : f["ram"].lista) {
        const uint32_t a = par[0].u() & ((uint32_t)mq.ram.size() - 1);
        mq.tocados.push_back(a);
        if (mq.ram[a] != par[1].u()) {
            std::snprintf(buf, sizeof buf, "memória $%06X = %02X, esperado %02X", a, mq.ram[a], par[1].u());
            erro = buf;
            return false;
        }
    }
    ciclo_errado = c.ciclos - c0 != t["length"].u();
    return true;
}

// O arquivo espera erro de endereço (vetor 3), que fica fora do modelo (D-77)?
bool espera_erro_endereco(const json_mini::Valor& t) {
    uint32_t v[4] = {0, 0, 0, 0}, achou = 0;
    for (const auto& par : t["initial"]["ram"].lista) {
        const uint32_t a = par[0].u();
        if (a >= 12 && a < 16) v[a - 12] = par[1].u(), achou++;
    }
    if (achou < 4) return false;
    const uint32_t vetor = v[0] << 24 | v[1] << 16 | v[2] << 8 | v[3];
    return (t["final"]["pc"].u() & 0xFFFFFF) == (vetor & 0xFFFFFF);
}

void single_step(const std::string& pasta, int maximo) {
    Maquina mq(1u << 24);
    Contagem tot;
    std::map<std::string, int> errados_por_op, ciclos_por_op;
    std::map<std::string, std::string> primeiro_por_op;
    const char* so = std::getenv("SO_OP");
    std::ifstream lista(pasta + "/../dados/680x0-arquivos.txt");
    std::string nome;
    while (std::getline(lista, nome)) {
        if (nome.empty()) continue;
        nome = nome.substr(0, nome.size() - 3);  // sem o .gz
        if (so && std::string(so) != nome) continue;
        std::ifstream in(pasta + "/680x0/" + nome, std::ios::binary);
        if (!in) continue;
        const std::string dados((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        json_mini::Leitor l(dados.data(), dados.data() + dados.size());
        if (!l.comecar_lista()) continue;
        tot.arquivos++;
        json_mini::Valor t;
        for (int n = 0; n < maximo && l.proximo(t); n++, t = json_mini::Valor{}) {
            std::string erro;
            bool ciclo = false, traduzido = false;
            tot.rodados++;
            if (!rodar_teste(mq, t, erro, ciclo, traduzido)) {
                if (erro.rfind("diferença", 0) == 0) {
                    CONFERE(false, "%s %s: %s", nome.c_str(), t["name"].texto.c_str(), erro.c_str());
                    return;
                }
                if (espera_erro_endereco(t)) {
                    tot.erro_endereco++;
                    continue;
                }
                tot.errados++;
                errados_por_op[nome]++;
                if (!primeiro_por_op.count(nome)) primeiro_por_op[nome] = t["name"].texto + ": " + erro;
            } else if (ciclo) {
                tot.ciclos_errados++;
                ciclos_por_op[nome]++;
            }
            if (traduzido) tot.traduzidos++;
        }
    }
    if (tot.arquivos == 0) {
        std::printf("SingleStepTests/680x0: arquivos não encontrados (rode tests/baixar-externos.sh); pulado\n");
        return;
    }
    std::printf("SingleStepTests/680x0 (68000): %llu arquivos, %llu testes com comparação (%llu pelo tradutor), %llu "
                "com erro de endereço (fora do modelo), %llu diferentes do arquivo, %llu com ciclos diferentes\n",
                (unsigned long long)tot.arquivos, (unsigned long long)tot.rodados,
                (unsigned long long)tot.traduzidos, (unsigned long long)tot.erro_endereco,
                (unsigned long long)tot.errados, (unsigned long long)tot.ciclos_errados);
    for (const auto& [k, v] : errados_por_op)
        std::printf("  %s: %d diferentes (1º: %s)\n", k.c_str(), v, primeiro_por_op[k].c_str());
    if (std::getenv("VER_CICLOS"))
        for (const auto& [k, v] : ciclos_por_op) std::printf("  %s: %d com ciclos diferentes\n", k.c_str(), v);
    std::printf("  executor: %llu fatias comparadas\n", (unsigned long long)mq.exec->estatistica().janelas);
    CONFERE(tot.errados * 20 < tot.rodados, "diferentes do arquivo demais: %llu", (unsigned long long)tot.errados);
    CONFERE(tot.traduzidos * 2 > tot.rodados, "poucos testes pelo tradutor: %llu", (unsigned long long)tot.traduzidos);
}

// Programas aleatórios: 1 MB sorteado (espelhado nos 16 MB; uma página como chip), blocos longos, interrupções de
// vez em quando. Cada fatia é comparada.
void aleatorios(int programas, int fatias) {
    uint64_t instrucoes = 0, interrupcoes = 0;
    uint32_t semente = 777;
    auto sorteio = [&] {
        semente = semente * 1664525u + 1013904223u;
        return semente >> 8;
    };
    for (int pr = 0; pr < programas; pr++) {
        Maquina mq(1u << 20, true);
        mq.trad.max_instrucoes = 32;
        for (auto& b : mq.ram) b = (uint8_t)sorteio();
        // muitas instruções comuns: troca metade das palavras por opcodes do 68000 que o tradutor cobre
        static const uint16_t comuns[] = {0x3010, 0x2018, 0x1219, 0xD041, 0x9282, 0xB0A9, 0x4A40, 0x6604, 0x51C8,
                                          0x4E75, 0x7001, 0xE548, 0xC0C1, 0x48E7, 0x4CDF, 0x41F9, 0x0640, 0x0C41,
                                          0x5240, 0x4240, 0xE2D0, 0x0800, 0x08C1, 0xC342, 0x4E71, 0x6100, 0x4EB9};
        for (uint32_t a = 0; a + 1 < mq.ram.size(); a += 2)
            if (sorteio() & 1) {
                const uint16_t o = comuns[sorteio() % (sizeof comuns / sizeof comuns[0])];
                mq.ram[a] = (uint8_t)(o >> 8);
                mq.ram[a + 1] = (uint8_t)o;
            }
        Contexto& c = mq.ctx;
        for (int i = 0; i < 16; i++) c.regs[i] = sorteio() << 8 | (sorteio() & 0xFF);
        for (int i = 8; i < 16; i++) c.regs[i] &= 0xFFFFFE;
        c.regs[k68::OUTRO_SP] = (sorteio() << 1) & 0xFFFFFE;
        c.regs[k68::SR] = 0x2700 | (sorteio() & 0x1F);
        c.pc = (sorteio() << 1) & 0xFFFFFE;
        for (int f = 0; f < fatias && !mq.exec->diferenca(); f++) {
            if (c.regs[k68::PARADO] || f % 9 == 8) {
                const uint32_t nivel = 1 + sorteio() % 7;
                if (k68::aceita(c, nivel)) {
                    k68::interromper(c, mq.exec->barramento(), nivel);
                    interrupcoes++;
                } else {
                    c.regs[k68::PARADO] = 0;
                }
            }
            if (c.pc & 1) c.pc = (sorteio() << 1) & 0xFFFFFE;  // erro de endereço: fora do modelo
            mq.exec->rodar(c.ciclos + 400);
        }
        if (mq.exec->diferenca()) {
            CONFERE(false, "programa aleatório %d:\n%s", pr, mq.exec->relatorio().c_str());
            return;
        }
        instrucoes += mq.exec->estatistica().instrucoes_comparadas;
    }
    std::printf("Programas aleatórios 68000: %d programas, %llu instruções comparadas sem diferença, %llu "
                "interrupções\n", programas, (unsigned long long)instrucoes, (unsigned long long)interrupcoes);
}

}  // namespace

int main(int argc, char** argv) {
    const std::string pasta = argc > 1 ? argv[1] : "tests/externos";
    const int maximo = argc > 2 ? std::atoi(argv[2]) : 1000;
    single_step(pasta, maximo);
    aleatorios(maximo >= 100 ? 30 : 3, maximo >= 100 ? 300 : 60);
    if (falhas) {
        std::printf("%d falha(s)\n", falhas);
        return 1;
    }
    std::printf("teste_68000: tudo certo\n");
    return 0;
}
