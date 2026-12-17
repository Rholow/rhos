// RH-Emu — IR comum do tradutor universal.
//
// Todo tradutor de entrada (6502, 65816, 68000, Z80, ARM, MIPS, SH, VU) gera esta IR; o otimizador
// e os geradores (ARM64, x86-64) só conhecem ela.
//
// Modelo (decisões D-3 e D-4 em docs/decisoes.md):
//  - um Bloco é uma lista linear de instruções em SSA: a instrução i produz o valor i;
//  - valores de 32 bits; deslocamentos usam só os 5 bits de baixo da contagem;
//  - registradores do console num vetor regs[] do Contexto (cada flag é um registrador próprio);
//  - memória do console só por funções (Ler8/Esc8...), nunca direto;
//  - SaiSe é uma saída lateral (condição, próximo PC); Sai encerra o bloco;
//  - Ajuda chama uma função C++ do tradutor de entrada (HLE, BCD, instrução rara).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace rh::tr {

// Muda quando o formato da IR ou o significado de uma operação muda: invalida todo o cache em disco.
constexpr uint32_t kVersaoIR = 1;

enum class Op : uint8_t {
    Nop = 0,     // removida pelo otimizador
    Const,       // v = a (imediato)
    LerReg,      // v = regs[aux]
    EscReg,      // regs[aux] = v[a]
    Soma, Sub, E, Ou, Xou,
    Shl, Shr, Sar,  // contagem & 31
    Mul,         // 32 bits de baixo
    Nao,         // ~v[a]
    Igual, Dif, MenorU, MenorS,  // 0 ou 1
    Sel,         // v[a] ? v[b] : v[c]
    Ext8s, Ext16s,
    Ler8, Ler16, Ler32,     // v = mem[v[a]] (zero-estendido)
    Esc8, Esc16, Esc32,     // mem[v[a]] = v[b]
    Ajuda,       // v = ajudas[aux](ctx, v[a], v[b])
    SaiSe,       // se v[a] != 0: sai com próximo PC = v[b]
    Sai,         // sai com próximo PC = v[a]
    Total
};

struct Inst {
    Op op = Op::Nop;
    uint8_t reservado = 0;
    uint16_t aux = 0;   // registrador (LerReg/EscReg) ou número da ajuda
    uint32_t a = 0, b = 0, c = 0;
};
static_assert(sizeof(Inst) == 16, "Inst vai para o cache em disco: 16 bytes");

// Nível de otimização de um bloco (D-8).
enum class Nivel : uint8_t { Rapido = 0, Otimizado = 1 };

struct Bloco {
    uint32_t pc = 0;          // endereço do console onde o bloco começa
    uint32_t bytes = 0;       // quantos bytes de código do console ele cobre (para o hash)
    uint64_t hash = 0;        // xxh3-64 desses bytes
    Nivel nivel = Nivel::Rapido;
    std::vector<Inst> insts;
};

// Construtor de blocos usado pelos tradutores de entrada.
class Montador {
public:
    explicit Montador(Bloco& b) : b_(b) {}
    uint32_t emitir(Op op, uint32_t a = 0, uint32_t b = 0, uint32_t c = 0, uint16_t aux = 0);
    uint32_t k(uint32_t v) { return emitir(Op::Const, v); }
    uint32_t ler(uint16_t r) { return emitir(Op::LerReg, 0, 0, 0, r); }
    void esc(uint16_t r, uint32_t v) { emitir(Op::EscReg, v, 0, 0, r); }
    uint32_t soma(uint32_t x, uint32_t y) { return emitir(Op::Soma, x, y); }
    uint32_t sub(uint32_t x, uint32_t y) { return emitir(Op::Sub, x, y); }
    uint32_t e(uint32_t x, uint32_t y) { return emitir(Op::E, x, y); }
    uint32_t ou(uint32_t x, uint32_t y) { return emitir(Op::Ou, x, y); }
    uint32_t xou(uint32_t x, uint32_t y) { return emitir(Op::Xou, x, y); }
    uint32_t shl(uint32_t x, uint32_t y) { return emitir(Op::Shl, x, y); }
    uint32_t shr(uint32_t x, uint32_t y) { return emitir(Op::Shr, x, y); }
    uint32_t sar(uint32_t x, uint32_t y) { return emitir(Op::Sar, x, y); }
    uint32_t igual(uint32_t x, uint32_t y) { return emitir(Op::Igual, x, y); }
    uint32_t dif(uint32_t x, uint32_t y) { return emitir(Op::Dif, x, y); }
    uint32_t menor_u(uint32_t x, uint32_t y) { return emitir(Op::MenorU, x, y); }
    uint32_t sel(uint32_t c, uint32_t x, uint32_t y) { return emitir(Op::Sel, c, x, y); }
    uint32_t ler8(uint32_t end) { return emitir(Op::Ler8, end); }
    void esc8(uint32_t end, uint32_t v) { emitir(Op::Esc8, end, v); }
    uint32_t ajuda(uint16_t id, uint32_t x, uint32_t y) { return emitir(Op::Ajuda, x, y, 0, id); }
    void sai_se(uint32_t cond, uint32_t pc) { emitir(Op::SaiSe, cond, pc); }
    void sai(uint32_t pc) { emitir(Op::Sai, pc); }
    // atalhos com constante
    uint32_t somak(uint32_t x, uint32_t v) { return soma(x, k(v)); }
    uint32_t ek(uint32_t x, uint32_t v) { return e(x, k(v)); }
    uint32_t shrk(uint32_t x, uint32_t v) { return shr(x, k(v)); }
    uint32_t shlk(uint32_t x, uint32_t v) { return shl(x, k(v)); }
    uint32_t tamanho() const { return (uint32_t)b_.insts.size(); }

private:
    Bloco& b_;
};

// Informações por operação.
bool op_tem_efeito(Op op);      // não pode ser apagada pelo código morto
int op_operandos(Op op);        // quantos de a/b/c são valores (os outros são imediatos)
const char* op_nome(Op op);

// Confere que todo operando aponta para um valor anterior e que o bloco termina em Sai.
bool validar(const Bloco& b, std::string* erro = nullptr);
std::string listar(const Bloco& b);  // texto, para depuração e testes

}  // namespace rh::tr
