// RH-Emu — teste do tradutor do WDC 65C816 (SNES), S4: SingleStepTests/65816 (o começo de cada um dos 512
// arquivos, baixado na hora por tests/baixar-externos.sh). Cada teste roda uma instrução pelo executor com o
// modo de comparação ligado (tradutor × CPU do LakeSnes) e o resultado é conferido com o arquivo: registradores,
// memória e os ciclos mestres (a velocidade de cada acesso do arquivo pela tabela do SNES).
// Uso: teste_65816 <pasta tests/externos> [máximo de testes por arquivo]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "../src/core/jit/executor.hpp"
#include "../src/core/w65816/interpretador.hpp"
#include "../src/core/w65816/tradutor.hpp"
#include "json_mini.hpp"

using namespace rhemu;
using namespace rhemu::jit;
namespace w = rhemu::w65816;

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
    w::Interpretador ref;
    w::Tradutor trad;
    std::unordered_map<uint32_t, std::unique_ptr<uint8_t[]>> paginas;
    std::vector<uint32_t> ligadas;
    std::unique_ptr<Executor> exec;

    Maquina() {
        mapa.preparar(24, 12);
        mapa.bits_pc = 27;
        trad.max_instrucoes = 1;
        mapa.chip = this;
        mapa.chip_ler = [](void*, uint32_t) -> uint32_t { return 0; };
        mapa.chip_esc = [](void*, uint32_t, uint32_t) {};
        OpcoesExecutor o;
        o.memoria = 8u << 20;
        exec = std::make_unique<Executor>(trad, ref, ctx, mapa, o);
        exec->comparar(true);
    }
    uint8_t* pagina(uint32_t end) {
        end &= 0xFFFFFF;
        const uint32_t p = end >> 12;
        auto& pg = paginas[p];
        if (!pg) {
            pg = std::make_unique<uint8_t[]>(4096);
            std::memset(pg.get(), 0, 4096);
        }
        if (mapa.ler[p] != pg.get()) {
            mapa.ler[p] = mapa.esc[p] = pg.get();
            exec->mapa_mudou(p, 1);
            ligadas.push_back(p);
        }
        return pg.get();
    }
    void limpar() {
        for (uint32_t p : ligadas) {
            mapa.ler[p] = mapa.esc[p] = nullptr;
            exec->mapa_mudou(p, 1);
        }
        ligadas.clear();
        paginas.clear();
        exec->esquecer_tudo();
    }
};

struct Contagem {
    uint64_t rodados = 0, errados = 0, ciclos_errados = 0, arquivos = 0;
};

void por_estado(Maquina& mq, const json_mini::Valor& s) {
    Contexto& c = mq.ctx;
    const uint32_t p = s["p"].u(), e = s["e"].u();
    c.regs[w::A] = s["a"].u();
    c.regs[w::X] = s["x"].u();
    c.regs[w::Y] = s["y"].u();
    c.regs[w::S] = s["s"].u();
    c.regs[w::D] = s["d"].u();
    c.regs[w::DB] = s["dbr"].u();
    c.regs[w::FN] = (p >> 7) & 1;
    c.regs[w::FV] = (p >> 6) & 1;
    c.regs[w::FD] = (p >> 3) & 1;
    c.regs[w::FI] = (p >> 2) & 1;
    c.regs[w::FZ] = (p >> 1) & 1;
    c.regs[w::FC] = p & 1;
    c.regs[w::FE] = e;
    c.regs[w::FM] = e ? 1 : (p >> 5) & 1;
    c.regs[w::FX] = e ? 1 : (p >> 4) & 1;
    c.regs[w::ESPERA] = c.regs[w::PARADO] = 0;
    c.regs[w::VEL_RAPIDA] = 8;
    // estado que a CPU não pode ter (o arquivo sorteia): pilha fora da página 1 no modo de emulação, X/Y com
    // o byte de cima com X = 1
    if (e) c.regs[w::S] = 0x100 | (c.regs[w::S] & 0xFF);
    if (c.regs[w::FX]) {
        c.regs[w::X] &= 0xFF;
        c.regs[w::Y] &= 0xFF;
    }
    c.pc = w::montar_pc(s["pbr"].u(), s["pc"].u(), e, c.regs[w::FM], c.regs[w::FX]);
    for (const auto& par : s["ram"].lista) mq.pagina(par[0].u())[par[0].u() & 0xFFF] = (uint8_t)par[1].u();
}

bool rodar_teste(Maquina& mq, const json_mini::Valor& t, std::string& erro, bool& ciclo_errado) {
    mq.limpar();
    for (const auto& cy : t["cycles"].lista)
        if (!cy[0].nulo()) mq.pagina(cy[0].u());
    por_estado(mq, t["initial"]);
    const uint32_t c0 = mq.ctx.ciclos;
    mq.exec->rodar(c0 + 1);
    if (mq.exec->diferenca()) {
        erro = "diferença tradutor × referência:\n" + mq.exec->relatorio();
        return false;
    }
    const auto& f = t["final"];
    const Contexto& c = mq.ctx;
    char buf[300];
    const uint32_t e = f["e"].u();
    const uint32_t pmask = e ? 0xCF : 0xFF;
    const uint32_t pc_esp = f["pbr"].u() << 16 | f["pc"].u();
    if ((c.pc & 0xFFFFFF) != pc_esp || c.regs[w::A] != f["a"].u() || c.regs[w::X] != f["x"].u() ||
        c.regs[w::Y] != f["y"].u() || c.regs[w::S] != f["s"].u() || c.regs[w::D] != f["d"].u() ||
        c.regs[w::DB] != f["dbr"].u() || (w::ler_p(c) & pmask) != (f["p"].u() & pmask) || c.regs[w::FE] != e) {
        std::snprintf(buf, sizeof buf,
                      "registradores: tem pc=%06X a=%04X x=%04X y=%04X s=%04X d=%04X db=%02X p=%02X e=%u; "
                      "esperado pc=%06X a=%04X x=%04X y=%04X s=%04X d=%04X db=%02X p=%02X e=%u",
                      c.pc & 0xFFFFFF, c.regs[w::A], c.regs[w::X], c.regs[w::Y], c.regs[w::S], c.regs[w::D], c.regs[w::DB],
                      w::ler_p(c), c.regs[w::FE], pc_esp, f["a"].u(), f["x"].u(), f["y"].u(), f["s"].u(), f["d"].u(),
                      f["dbr"].u(), f["p"].u(), e);
        erro = buf;
        return false;
    }
    for (const auto& par : f["ram"].lista) {
        const uint32_t a = par[0].u();
        const uint32_t v = mq.pagina(a)[a & 0xFFF];
        if (v != par[1].u()) {
            std::snprintf(buf, sizeof buf, "memória $%06X = %02X, esperado %02X", a, v, par[1].u());
            erro = buf;
            return false;
        }
    }
    uint32_t esperado = 0;
    for (const auto& cy : t["cycles"].lista) {
        const std::string& fl = cy[2].texto;
        const bool acesso = fl.size() > 1 && (fl[0] == 'd' || fl[1] == 'p');
        esperado += acesso && !cy[0].nulo() ? w::velocidade(cy[0].u(), 8) : 6;
    }
    ciclo_errado = c.ciclos - c0 != esperado;
    return true;
}

void single_step(const std::string& pasta, int maximo) {
    Maquina mq;
    Contagem tot;
    std::unordered_map<std::string, int> errados_por_op, ciclos_por_op;
    std::string primeiro;
    const char* so = std::getenv("SO_OP");
    for (int op = 0; op < 256; op++)
        for (const char* modo : {"e", "n"}) {
            char nome[32];
            std::snprintf(nome, sizeof nome, "%02x.%s.json", op, modo);
            if (so && std::string(so) != nome) continue;
            std::ifstream in(pasta + "/65816/" + nome, std::ios::binary);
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
                        CONFERE(false, "%s %s: %s", nome, t["name"].texto.c_str(), erro.c_str());
                        return;
                    }
                    if (primeiro.empty()) primeiro = std::string(nome) + " " + t["name"].texto + ": " + erro;
                } else if (ciclo) {
                    tot.ciclos_errados++;
                    ciclos_por_op[nome]++;
                }
            }
        }
    if (tot.arquivos == 0) {
        std::printf("SingleStepTests/65816: arquivos não encontrados (rode tests/baixar-externos.sh); pulado\n");
        return;
    }
    std::printf("SingleStepTests/65816: %llu arquivos, %llu testes com comparação, %llu diferentes do arquivo, %llu com "
                "ciclos diferentes\n", (unsigned long long)tot.arquivos, (unsigned long long)tot.rodados,
                (unsigned long long)tot.errados, (unsigned long long)tot.ciclos_errados);
    if (!primeiro.empty()) std::printf("  primeiro: %s\n", primeiro.c_str());
    for (const auto& [k, v] : errados_por_op) std::printf("  %s: %d diferentes\n", k.c_str(), v);
    for (const auto& [k, v] : ciclos_por_op) std::printf("  %s: %d com ciclos diferentes\n", k.c_str(), v);
    std::printf("  executor: %llu fatias comparadas\n", (unsigned long long)mq.exec->estatistica().janelas);
    // O que sobra é do modelo do LakeSnes (D-73): RTI e "dp" no modo de emulação, cruzar página nos desvios do
    // modo de emulação, WAI/STP/WDM. Mais que isso é regressão.
    CONFERE(tot.errados * 100 < tot.rodados, "diferentes do arquivo demais: %llu", (unsigned long long)tot.errados);
    CONFERE(tot.ciclos_errados * 20 < tot.rodados, "ciclos diferentes demais: %llu", (unsigned long long)tot.ciclos_errados);
}

}  // namespace

int main(int argc, char** argv) {
    const std::string pasta = argc > 1 ? argv[1] : "tests/externos";
    single_step(pasta, argc > 2 ? std::atoi(argv[2]) : 1000);
    if (falhas) {
        std::printf("%d falha(s)\n", falhas);
        return 1;
    }
    std::printf("teste_65816: tudo certo\n");
    return 0;
}
