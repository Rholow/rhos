// RH-Emu — teste do tradutor do MIPS R3000A (S4):
//  1. SingleStepTests/r3000 (arquivos .json.bin, baixados na hora por tests/baixar-externos.sh): cada teste
//     roda pelo executor com o modo de comparação ligado (tradutor × interpretador) e o resultado é
//     conferido com o estado final do arquivo. Pula o que o modelo não emula (D-71): erro de endereço de
//     dados desalinhado e testes que começam com load pendente ou dentro de um delay slot.
//  2. Programa aleatório longo (gerado aqui): desvios com delay slot, loads com atraso, LWL/LWR/SWL/SWR,
//     MULT/DIV, GTE e exceções, rodado em fatias com o modo de comparação ligado.
// Uso: teste_r3000 <pasta tests/externos> [maximo por arquivo]
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>

#include "../src/core/jit/executor.hpp"
#include "../src/core/mips/gte.hpp"
#include "../src/core/mips/interpretador.hpp"
#include "../src/core/mips/tradutor.hpp"

using namespace rhemu;
using namespace rhemu::jit;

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

// Memória esparsa de 32 bits em páginas de 4 KB criadas quando usadas.
struct Maquina {
    Mapa mapa;
    Contexto ctx;
    mips::Gte gte;
    mips::Interpretador ref;
    mips::Tradutor trad;
    std::unordered_map<uint32_t, std::unique_ptr<uint8_t[]>> paginas;
    std::vector<uint32_t> ligadas;
    std::unique_ptr<Executor> exec;

    Maquina(uint32_t max_instr, bool comparar) {
        mapa.preparar(32, 12);
        trad.max_instrucoes = max_instr;
        ctx.extra = reinterpret_cast<uint8_t*>(&gte);
        ctx.extra_bytes = sizeof gte;
        mapa.chip = this;
        mapa.chip_ler = [](void*, uint32_t) -> uint32_t { return 0; };
        mapa.chip_esc = [](void*, uint32_t, uint32_t) {};
        OpcoesExecutor o;
        o.memoria = 8u << 20;
        exec = std::make_unique<Executor>(trad, ref, ctx, mapa, o);
        exec->comparar(comparar);
    }
    uint8_t* pagina(uint32_t end) {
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
    void esc(uint32_t end, uint32_t v, uint32_t n) {
        for (uint32_t k = 0; k < n; k++) pagina(end + k)[(end + k) & 0xFFF] = (uint8_t)(v >> (8 * k));
    }
    uint32_t ler(uint32_t end, uint32_t n) {
        uint32_t v = 0;
        for (uint32_t k = 0; k < n; k++) {
            auto it = paginas.find((end + k) >> 12);
            v |= (it == paginas.end() ? 0u : it->second[(end + k) & 0xFFF]) << (8 * k);
        }
        return v;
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

// ------------------------------------------------------------------ 1. SingleStepTests
struct Estado {
    uint32_t r[32], hi, lo, epc, tar, cause, pc;
    uint32_t br_alvo, br_slot, br_toma;
    int32_t ld_alvo;
    uint32_t ld_val;
};
struct Ciclo {
    int64_t val;
    uint32_t acao;
    int64_t end;
    uint32_t tam;
};
struct Teste {
    std::string nome;
    uint32_t op, end_op;
    Estado ini, fim;
    std::vector<Ciclo> ciclos;
};

bool ler_estado(const uint8_t*& p, const uint8_t* fim, Estado& e) {
    if (fim - p < 172) return false;
    std::memcpy(e.r, p, 128);
    std::memcpy(&e.hi, p + 128, 24);
    std::memcpy(&e.br_alvo, p + 152, 12);
    std::memcpy(&e.ld_alvo, p + 164, 4);
    std::memcpy(&e.ld_val, p + 168, 4);
    p += 172;
    return true;
}

std::vector<Teste> ler_arquivo(const std::string& c) {
    std::ifstream f(c, std::ios::binary);
    std::vector<uint8_t> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::vector<Teste> v;
    if (d.size() < 4) return v;
    const uint8_t* p = d.data() + 4;
    const uint8_t* fim = d.data() + d.size();
    int32_t n;
    std::memcpy(&n, d.data(), 4);
    for (int k = 0; k < n; k++) {
        if (fim - p < 59) break;
        Teste t;
        t.nome.assign((const char*)p + 1, std::min<size_t>(p[0], 50));
        p += 51;
        std::memcpy(&t.op, p, 4);
        std::memcpy(&t.end_op, p + 4, 4);
        p += 8;
        if (!ler_estado(p, fim, t.ini) || !ler_estado(p, fim, t.fim) || fim - p < 4) break;
        uint32_t nc;
        std::memcpy(&nc, p, 4);
        p += 4;
        if ((size_t)(fim - p) < nc * 24u) break;
        for (uint32_t j = 0; j < nc; j++) {
            Ciclo cc;
            std::memcpy(&cc.val, p, 8);
            std::memcpy(&cc.acao, p + 8, 4);
            std::memcpy(&cc.end, p + 12, 8);
            std::memcpy(&cc.tam, p + 20, 4);
            p += 24;
            t.ciclos.push_back(cc);
        }
        v.push_back(std::move(t));
    }
    return v;
}

struct Contagem {
    int rodados = 0, pulados = 0, errados = 0;
};

void rodar_teste(Maquina& mq, const Teste& t, Contagem& cont, const std::string& arq) {
    const uint32_t op = t.op;
    const bool eh_load_store = (op >> 26) >= 0x20;
    if (t.ini.ld_alvo >= 0 || t.ini.br_slot || (eh_load_store && t.fim.pc == 0x80000080u)) {
        cont.pulados++;
        return;
    }
    mq.limpar();
    for (int k = 0; k < 32; k++) mq.ctx.regs[k] = t.ini.r[k];
    for (int k = 32; k < kMaxRegs; k++) mq.ctx.regs[k] = 0;
    mq.ctx.regs[mips::HI] = t.ini.hi;
    mq.ctx.regs[mips::LO] = t.ini.lo;
    mq.ctx.regs[mips::EPC] = t.ini.epc;
    mq.ctx.regs[mips::CAUSE] = t.ini.cause;
    mq.ctx.regs[mips::SR] = 0;
    mq.ctx.pc = t.ini.pc;
    mq.ctx.ciclos = 1000;
    // memória: dados lidos pelo teste, a instrução e um NOP depois (o 2º passo fecha o load pendente)
    for (const Ciclo& c : t.ciclos) {
        if (c.acao == 1) mq.esc((uint32_t)c.end, (uint32_t)c.val, c.tam);
        if (c.acao == 2) mq.pagina((uint32_t)c.end), mq.pagina((uint32_t)c.end + c.tam - 1);
    }
    mq.esc(t.end_op, op, 4);
    mq.esc(t.end_op + 4, 0, 4);
    const uint32_t c0 = mq.ctx.ciclos;
    mq.exec->rodar(c0 + 1);
    cont.rodados++;

    Estado esp = t.fim;
    if (esp.ld_alvo > 0) esp.r[esp.ld_alvo] = esp.ld_val;
    uint32_t pc_esp = esp.pc;
    // Blocos de 1 instrução; o load continua até o NOP seguinte (o bloco não termina com load pendente) e o
    // desvio até o delay slot.
    if (esp.br_slot) pc_esp = esp.br_toma ? esp.br_alvo : t.end_op + 8;
    else if (t.fim.ld_alvo > 0) pc_esp = esp.pc + 4;
    std::string dif;
    char b[160];
    if (mq.exec->diferenca()) dif += "\n" + mq.exec->relatorio();
    if (mq.ctx.pc != pc_esp) { std::snprintf(b, sizeof b, " PC=%08X (esperado %08X)", mq.ctx.pc, pc_esp); dif += b; }
    for (int k = 1; k < 32; k++)
        if (mq.ctx.regs[k] != esp.r[k]) { std::snprintf(b, sizeof b, " r%d=%08X (esperado %08X)", k, mq.ctx.regs[k], esp.r[k]); dif += b; }
    if (mq.ctx.regs[mips::HI] != esp.hi) { std::snprintf(b, sizeof b, " HI=%08X (%08X)", mq.ctx.regs[mips::HI], esp.hi); dif += b; }
    if (mq.ctx.regs[mips::LO] != esp.lo) { std::snprintf(b, sizeof b, " LO=%08X (%08X)", mq.ctx.regs[mips::LO], esp.lo); dif += b; }
    if (mq.ctx.regs[mips::EPC] != esp.epc) { std::snprintf(b, sizeof b, " EPC=%08X (%08X)", mq.ctx.regs[mips::EPC], esp.epc); dif += b; }
    if ((mq.ctx.regs[mips::CAUSE] ^ esp.cause) & 0x8000007Cu) { std::snprintf(b, sizeof b, " CAUSE=%08X (%08X)", mq.ctx.regs[mips::CAUSE], esp.cause); dif += b; }
    for (const Ciclo& c : t.ciclos)
        if (c.acao == 2) {
            const uint32_t m = c.tam == 4 ? 0xFFFFFFFFu : (1u << (8 * c.tam)) - 1;
            const uint32_t v = mq.ler((uint32_t)c.end, c.tam);
            if (v != ((uint32_t)c.val & m)) { std::snprintf(b, sizeof b, " mem[%08X]=%X (esperado %X)", (uint32_t)c.end, v, (uint32_t)c.val & m); dif += b; }
        }
    if (!dif.empty()) {
        if (cont.errados++ < 3)
            CONFERE(false, "%s %s (%s):%s", arq.c_str(), t.nome.c_str(), mips::desmontar_r3000(op, t.end_op).c_str(), dif.c_str());
        else
            falhas++;
    }
}

void single_step(const std::string& pasta, int maximo) {
    const std::string dir = pasta + "/r3000";
    DIR* d = opendir(dir.c_str());
    if (!d) {
        std::printf("SingleStepTests/r3000: pasta %s não existe (sem internet?)\n", dir.c_str());
        return;
    }
    std::vector<std::string> arqs;
    while (dirent* e = readdir(d)) {
        std::string n = e->d_name;
        if (n.size() > 9 && n.compare(n.size() - 9, 9, ".json.bin") == 0) arqs.push_back(n);
    }
    closedir(d);
    std::sort(arqs.begin(), arqs.end());
    Maquina mq(1, true);
    Contagem total;
    for (const auto& a : arqs) {
        const auto testes = ler_arquivo(dir + "/" + a);
        Contagem c;
        int n = 0;
        for (const Teste& t : testes) {
            if (n++ >= maximo) break;
            rodar_teste(mq, t, c, a);
        }
        total.rodados += c.rodados;
        total.pulados += c.pulados;
        total.errados += c.errados;
        if (c.errados) std::printf("  %s: %d de %d errados\n", a.c_str(), c.errados, c.rodados);
    }
    std::printf("SingleStepTests/r3000: %zu arquivos, %d testes rodados com comparação, %d pulados (fora do modelo, "
                "D-71), %d errados\n", arqs.size(), total.rodados, total.pulados, total.errados);
    CONFERE(arqs.size() >= 50 && total.rodados > 0, "SingleStepTests/r3000 incompleto: %zu arquivos", arqs.size());
    const auto& e = mq.exec->estatistica();
    std::printf("  executor: %s; %u blocos traduzidos; %llu fatias comparadas\n", nome_motor(mq.exec->motor()),
                e.traduzidos, (unsigned long long)e.janelas);
}

// ------------------------------------------------------------------ 2. programa aleatório
uint32_t R(uint32_t op, uint32_t rs, uint32_t rt, uint32_t rd, uint32_t sa, uint32_t fn) {
    return op << 26 | rs << 21 | rt << 16 | rd << 11 | sa << 6 | fn;
}
uint32_t I(uint32_t op, uint32_t rs, uint32_t rt, uint32_t imm) { return op << 26 | rs << 21 | rt << 16 | (imm & 0xFFFF); }

// Programa em 0x80010000 (código) com dados em 0x80100000 (r28 = base). r28 e r29 não são mexidos.
std::vector<uint32_t> gerar_programa(std::mt19937& rng, uint32_t base_pc, size_t n) {
    std::vector<uint32_t> p;
    auto reg = [&]() { uint32_t r; do r = rng() % 28; while (r == 0 && rng() % 4); return r; };
    auto alu = [&]() -> uint32_t {
        switch (rng() % 30) {
            case 0: return R(0, 0, reg(), reg(), rng() % 32, 0x00);
            case 1: return R(0, 0, reg(), reg(), rng() % 32, 0x02);
            case 2: return R(0, 0, reg(), reg(), rng() % 32, 0x03);
            case 3: return R(0, reg(), reg(), reg(), 0, 0x04 | (rng() % 2 ? 2 : 0) | (rng() % 2));
            case 4: return R(0, reg(), reg(), reg(), 0, 0x21);
            case 5: return R(0, reg(), reg(), reg(), 0, 0x23);
            case 6: return R(0, reg(), reg(), reg(), 0, 0x24 + rng() % 4);
            case 7: return R(0, reg(), reg(), reg(), 0, 0x2A + rng() % 2);
            case 8: return R(0, reg(), reg(), 0, 0, 0x18 + rng() % 4);  // mult/multu/div/divu
            case 9: return R(0, 0, 0, reg(), 0, 0x10 + 2 * (rng() % 2));  // mfhi/mflo
            case 10: return R(0, reg(), 0, 0, 0, 0x11 + 2 * (rng() % 2));  // mthi/mtlo
            case 11: return I(0x09, reg(), reg(), rng());
            case 12: return I(0x0A + rng() % 2, reg(), reg(), rng());
            case 13: return I(0x0C + rng() % 3, reg(), reg(), rng());
            case 14: return I(0x0F, 0, reg(), rng());
            case 15: case 16: case 17: {  // loads/stores na área de dados
                const uint32_t ops[] = {0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x28, 0x29, 0x2A, 0x2B, 0x2E};
                uint32_t o = ops[rng() % 12];
                uint32_t off = rng() % 0x1000;
                if (o == 0x21 || o == 0x25 || o == 0x29) off &= ~1u;
                if (o == 0x23 || o == 0x2B) off &= ~3u;
                return I(o, 28, reg(), off);
            }
            case 18: return R(0x12, 0x04 + 2 * (rng() % 2), reg(), rng() % 32, 0, 0);  // mtc2/ctc2
            case 19: return R(0x12, 2 * (rng() % 2), reg(), rng() % 32, 0, 0);          // mfc2/cfc2
            case 20: {  // comando do GTE
                const uint32_t cmds[] = {0x01, 0x30, 0x06, 0x0C, 0x10, 0x2A, 0x11, 0x29, 0x28, 0x12, 0x1E, 0x20, 0x1B,
                                         0x3F, 0x13, 0x16, 0x1C, 0x14, 0x2D, 0x2E, 0x3D, 0x3E};
                return 0x4A000000u | (rng() & 0x01FFFC0u) | cmds[rng() % 22];
            }
            case 21: return I(0x32, 28, rng() % 32, (rng() % 0x400) * 4);  // lwc2
            case 22: return I(0x3A, 28, rng() % 32, (rng() % 0x400) * 4);  // swc2
            case 23: return R(0, reg(), reg(), reg(), 0, 0x20 + 2 * (rng() % 2));  // add/sub (estouro)
            case 24: return I(0x08, reg(), reg(), rng());                            // addi
            case 25: return R(0x10, 0, reg(), 12 + rng() % 3, 0, 0);                 // mfc0 SR/CAUSE/EPC
            default: return R(0, reg(), reg(), reg(), 0, 0x25);
        }
    };
    while (p.size() < n) {
        const uint32_t r = rng() % 12;
        const uint32_t pc = base_pc + 4 * (uint32_t)p.size();
        if (r == 0 && p.size() + 8 < n) {  // desvio para a frente (com delay slot)
            const uint32_t salto = 2 + rng() % 5;
            const uint32_t tipo = rng() % 5;
            if (tipo == 0) p.push_back(I(0x04 + rng() % 4, reg(), reg(), salto));
            else if (tipo == 1) p.push_back(I(0x01, reg(), (rng() % 2) | (rng() % 2 ? 0x10 : 0), salto));
            else if (tipo == 2) p.push_back(0x08000000u | (((pc + 4 + 4 * salto) >> 2) & 0x03FFFFFF));
            else if (tipo == 3) p.push_back(0x0C000000u | (((pc + 4 + 4 * salto) >> 2) & 0x03FFFFFF));
            else p.push_back(I(0x04, 0, 0, salto));
            p.push_back(alu());  // delay slot
        } else if (r == 1 && p.size() + 6 < n) {  // jr por registrador (lui/ori + jr)
            const uint32_t destino = pc + 4 * (4 + rng() % 4);
            p.push_back(I(0x0F, 0, 27, destino >> 16));
            p.push_back(I(0x0D, 27, 27, destino & 0xFFFF));
            p.push_back(rng() % 2 ? R(0, 27, 0, 0, 0, 0x08) : R(0, 27, 0, 31, 0, 0x09));
            p.push_back(alu());
        } else {
            p.push_back(alu());
        }
    }
    p.push_back(I(0x04, 0, 0, (uint32_t)-1));  // laço final: beq r0, r0, -1
    p.push_back(0);
    return p;
}

void programa_aleatorio(int rodadas) {
    std::mt19937 rng(4242);
    uint64_t total_instr = 0, fatias = 0;
    int excecoes = 0;
    for (int k = 0; k < rodadas; k++) {
        Maquina mq(64, true);
        const uint32_t base = 0x80010000u;
        const auto prog = gerar_programa(rng, base, 3000);
        for (size_t j = 0; j < prog.size(); j++) mq.esc(base + 4 * (uint32_t)j, prog[j], 4);
        for (uint32_t a = 0; a < 0x1100; a += 4) mq.esc(0x80100000u + a, rng(), 4);
        // vetor de exceção: volta para EPC + 4 (rfe no delay slot); o desvio no slot pula para o próximo
        const uint32_t vec[] = {R(0x10, 0, 26, 14, 0, 0), 0, I(0x09, 26, 26, 4), R(0, 26, 0, 0, 0, 0x08),
                                R(0x10, 0x10, 0, 0, 0, 0x10)};
        for (int j = 0; j < 5; j++) mq.esc(0x80000080u + 4 * j, vec[j], 4);
        for (int j = 1; j < 28; j++) mq.ctx.regs[j] = rng();
        mq.ctx.regs[28] = 0x80100000u;
        mq.ctx.regs[mips::SR] = 0;
        for (int j = 0; j < 16; j++) mips::gte_esc(mq.gte, 32 + j * 2, rng());
        mq.ctx.pc = base;
        const uint32_t fim = base + 4 * (uint32_t)(prog.size() - 2);
        for (int f = 0; f < 4000 && mq.ctx.pc != fim && !mq.exec->diferenca(); f++) {
            mq.exec->rodar(mq.ctx.ciclos + 1 + rng() % 200);
            // o delay slot de um desvio que sai pelo vetor de exceção pode cair fora do programa
            if (mq.ctx.pc < 0x80000080u || (mq.ctx.pc > 0x80000094u && mq.ctx.pc < base) || mq.ctx.pc > fim + 4) break;
        }
        if (mq.exec->diferenca()) {
            CONFERE(false, "programa aleatório %d: diferença\n%s", k, mq.exec->relatorio().c_str());
            return;
        }
        total_instr += mq.exec->estatistica().instrucoes_comparadas;
        fatias += mq.exec->estatistica().janelas;
        excecoes += (mq.ctx.regs[mips::EPC] != 0);
    }
    std::printf("Programa aleatório R3000: %d programas, %llu fatias e %llu instruções comparadas sem diferença "
                "(%d com exceção)\n", rodadas, (unsigned long long)fatias, (unsigned long long)total_instr, excecoes);
    CONFERE(total_instr > 10000u * (uint64_t)rodadas / 4, "o programa aleatório rodou pouco (%llu)", (unsigned long long)total_instr);
}

}  // namespace

int main(int argc, char** argv) {
    const std::string pasta = argc > 1 ? argv[1] : "tests/externos";
    const int maximo = argc > 2 ? std::atoi(argv[2]) : 1000;
    programa_aleatorio(argc > 3 ? std::atoi(argv[3]) : 20);
    single_step(pasta, maximo);
    if (falhas) {
        std::printf("%d falha(s)\n", falhas);
        return 1;
    }
    std::printf("teste_r3000: tudo certo\n");
    return 0;
}
