// RH-Emu — IR comum do tradutor universal (S2), em rhemu-core/jit.
//
// Todo tradutor de entrada (6502 hoje; 65816, 68000, Z80, ARM, MIPS, SH e VU depois) gera esta IR.
// O otimizador, o interpretador da IR e os geradores só conhecem ela. Ideias tiradas do MAME UML e do
// Dynarmic: docs/decisoes.md, D-44 e D-46.
//
//  * SSA: a instrução i produz o valor i ("registrador virtual"); o gerador escolhe onde ele mora.
//  * Registradores do console: ctx.regs[] por LerReg/EscReg (o otimizador junta leituras e apaga
//    escritas sobrescritas).
//  * Flags preguiçosas: SomaF/SubF fazem a conta na largura do console (8, 16 ou 32 bits) e as
//    pseudo-operações CarryDe/OverflowDe só existem (e só custam) se alguém usar a flag.
//  * Memória: Ler/Esc com largura e espaço; o mapa de páginas do console diz o que é RAM direta e o
//    que chama o chip (D-47).
//  * Ciclos: Ciclos (constante) e CiclosV (valor) somam em ctx.ciclos (D-48).
//  * Saídas: SaiK/SaiSeK têm destino fixo e podem ser ligadas direto ao próximo bloco; Sai tem destino
//    calculado e passa pelo despacho rápido.
//  * Vetores (S6): valores V128 na faixa 0xC0–0xFF, para a MMI do EE e as VUs do PS2. No Contexto, um vetor são 4
//    registradores seguidos (o de baixo primeiro).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace rhemu::jit {

// Muda quando o formato ou o significado de uma operação muda.
constexpr uint32_t kVersaoIR = 8;  // 8: RSP do N64 (memória local e os vetores de VMul em diante, D-416); 7: laços de espera (EsperaIni, SaiLimite e a marca nas saídas, D-245); 6: S6 (512 registradores, vetores de 128 bits, FPrende); 5: S5 (256 registradores, 64 ajudas, ponto flutuante de 32 bits); 4: CiclosTab; 3: S4 (64 registradores, 32 ajudas, MulAltoU/MulAltoS/Ror, Ler/Esc de 16/32 bits direto)

enum class Tipo : uint8_t { Nada = 0, I32, V128 };

enum class Op : uint8_t {
    Nop = 0,
    Const,       // v = a
    LerReg,      // v = regs[aux]
    EscReg,      // regs[aux] = v[a]
    Soma, Sub, E, Ou, Xou,
    Shl, Shr, Sar,   // contagem & 31
    Mul,             // 32 bits de baixo
    Nao,             // ~v[a]
    Igual, Dif, MenorU, MenorS,  // 0 ou 1
    Sel,             // v[a] ? v[b] : v[c]
    Ext8s, Ext16s,   // extensão de sinal
    // Flags preguiçosas. larg = 8, 16 ou 32. Os operandos já vêm na largura (bits de cima zerados).
    SomaF,       // v = (a + b + c) & máscara(larg); c = carry de entrada (0 ou 1)
    SubF,        // v = (a - b - c) & máscara(larg); c = empréstimo de entrada (0 ou 1)
    CarryDe,     // pseudo: carry de saída de v[a] (SomaF: vai-um; SubF: 1 = sem empréstimo, como no 6502/ARM)
    OverflowDe,  // pseudo: estouro com sinal de v[a]
    // Memória do console. larg = 8, 16 ou 32; aux = espaço de endereços: 0 = o mapa; 1 = a memória local (D-416: a DMEM do
    // RSP, Mapa::ram com Mapa::mascara_ram), que dá a volta no fim e aceita qualquer alinhamento. No mapa, leitura e
    // escrita de 16/32 bits alinhadas numa página direta vão direto à memória, na ordem de bytes do
    // console (Contexto::grande_endian); o resto passa por ler_lento/esc_lento.
    Ler,         // v = mem[v[a]]
    Esc,         // mem[v[a]] = v[b]
    // Ciclos do console.
    Ciclos,      // ctx.ciclos += a (imediato)
    CiclosV,     // ctx.ciclos += v[a]
    // Chamada a uma função do tradutor de entrada (instrução rara, HLE).
    Ajuda,       // v = ajudas[aux](ctx, v[a], v[b])
    // Saídas.
    SaiSeK,      // se v[a] != 0: sai para o PC b (imediato, ligável)
    SaiK,        // sai para o PC a (imediato, ligável). Última instrução.
    Sai,         // sai para o PC v[a] (calculado). Última instrução.
    // S4 (MIPS, ARM, 68000): multiplicação de 32×32 bits com os 32 bits de cima e rotação.
    MulAltoU,    // (uint64(a) * uint64(b)) >> 32
    MulAltoS,    // (int64(a) * int64(b)) >> 32
    Ror,         // gira a para a direita (b & 31) bits
    // S4b (GBA): estados de espera da memória, pela região do endereço (bits 24-27).
    CiclosTab,   // ctx.ciclos += b (imediato) * ctx.espera[aux][(v[a] >> 24) & 15]
    // S5: ponto flutuante de 32 bits (os bits do float vão num valor I32), no modo de Contexto::fp_modo. NaN de
    // resultado é sempre 0x7FC00000. O otimizador não dobra constantes aqui (o modo só se sabe rodando).
    FSoma, FSub, FMul, FDiv,
    FRaiz,
    FMulSoma,    // a * b + c com um arredondamento só
    FMenor, FMenorIg, FIgual,  // 0 ou 1; com NaN, 0
    FDeInt,      // int32 -> float
    FParaInt,    // float -> int32; aux = 0 perto (par), 1 zero, 2 +inf, 3 -inf, 4 modo de agora; satura; NaN = 0
    FModo,       // ctx.fp_modo = v[a], e a conta seguinte já sai nesse modo
    // S6 (PS2, que não tem infinito nem NaN): expoente 255 vira o maior número finito, com o mesmo sinal.
    FPrende,
    // Laço de espera (D-245, espera.hpp). EsperaIni abre uma volta do laço: guarda os ciclos de agora. A saída SaiSeK ou SaiK
    // com aux = 1 volta para o começo do próprio laço: dali os ciclos pulam para o fim da fatia (Contexto::pular).
    EsperaIni,
    SaiLimite,   // se os ciclos já chegaram ao fim da fatia, sai para o PC a (imediato): o ponto entre dois blocos juntados
    LerCiclos,   // v = ctx.ciclos, com os que este bloco já somou (D-421: a espera com hora marcada do GSU)
    Total,
    // S6: vetores. larg = largura do elemento (8, 16, 32 ou 64).
    VetorPrimeira = 0xC0,
    VLerReg = VetorPrimeira,  // v = regs[aux .. aux+3]
    VEscReg,     // regs[aux ..] = v[a]; larg = 128, ou 64 (só a metade de baixo)
    VLer,        // v = mem[v[a]], alinhado para baixo; larg = 128, ou 64 (o resto fica zero)
    VEsc,        // mem[v[a]] = v[b]; idem
    VSplat,      // todos os elementos = v[a] (I32)
    VTira,       // I32 = elemento aux de v[a], sem sinal
    VPoe,        // v[a] com o elemento aux (32 ou 16 bits) = v[b] (I32)
    VE, VOu, VXou, VNao,
    VSel,        // bit a bit: a ? b : c
    VMescla,     // elementos de 32 bits: os de aux (bit k = elemento k) vêm de b, os outros de a
    VSoma, VSub,
    VSomaSS, VSomaSU, VSubSS, VSubSU,  // saturadas, com e sem sinal
    VIgual, VMaiorS,                   // máscara de uns ou zero
    VMaxS, VMinS,
    VAbsSS,      // valor absoluto; o menor número vira o maior
    VShl, VShr, VSar,        // contagem fixa em aux
    VZip1, VZip2,            // intercala as metades de baixo / de cima: a0 b0 a1 b1 ...
    VUzp1, VUzp2,            // junta os pares / ímpares: os de a embaixo, os de b em cima
    VPerm,       // elementos de 32 bits: o k vem de (aux >> 2k) & 3
    VPermH,      // elementos de 16 bits, dentro de cada metade: idem
    VFSoma, VFSub, VFMul,    // no modo de Contexto::fp_modo
    VFPrende,
    VFMax, VFMin,            // pela ordem dos bits (sinal e magnitude), como o PS2 compara
    VFDeInt, VFParaInt,      // com sinal; para inteiro corta e satura
    VMascS,      // I32: bit de sinal de cada elemento de 32 bits, o elemento 0 no bit 3 (a ordem da VU)
    VMascZ,      // I32: idem, 1 onde o float é +0 ou -0
    // RSP do N64 (D-416). `metade` em aux: 0 = os elementos 0 a 3, 1 = os 4 a 7. VLer e VEsc com aux = 1 são na memória local:
    // sem alinhar, dando a volta no fim.
    VMul,        // a parte de baixo do produto; 16 ou 32
    VMulLS, VMulLU,          // 4 produtos de 16 × 16 → 32, com e sem sinal; aux = metade
    VMacLS,      // c + VMulLS(a, b)
    VAlargS, VAlargU,        // 16 → 32; aux = metade
    VSomaLU,     // a (4 × 32) + metade de b (16, sem sinal)
    VSubLS,      // a (4 × 32) − metade de b (16, com sinal)
    VSomaSar, VSomaShr,      // a + (b >> aux), 32 bits
    VSarArr,     // >> aux arredondando (meio para cima), 32 bits, sem perder o vai-um
    VEstreitaSS, // 8 × 16 com saturação: a embaixo, b em cima
    VTrocaB,     // troca os bytes de cada elemento de 16
    VDup,        // todos = o elemento aux (16 bits)
    VTrn1, VTrn2,            // pares / ímpares de a e b lado a lado: a0 b0 a2 b2 ... / a1 b1 a3 b3 ...
    VMaiorU,
    VJunta,      // byte k = b[k + c] se 0 <= k + c < 16, senão a[k]; c é I32, de -16 a 16
    VMasc16,     // I32: bit k = bit k do elemento k (16 bits); numa máscara, o elemento 0 no bit 0
    VTotal,
};

struct Inst {
    Op op = Op::Nop;
    uint8_t larg = 32;
    uint16_t aux = 0;
    uint32_t a = 0, b = 0, c = 0;
};
static_assert(sizeof(Inst) == 16, "Inst tem 16 bytes");

// Tabela por operação (ideia do opcode_info do MAME UML).
struct InfoOp {
    const char* nome;
    uint8_t operandos;   // quantos de a, b, c são valores (os outros são imediatos)
    Tipo tipo;           // tipo do valor produzido (Nada = não produz)
    bool efeito;         // não pode ser apagada pelo código morto
    bool chama;          // pode chamar uma função (o gerador salva registradores)
    bool pseudo;         // depende da operação mãe (a)
    bool termina;        // última instrução do bloco
};
const InfoOp& info(Op op);
Tipo tipo_operando(Op op, int k);
inline bool eh_vetor(Op op) { return op >= Op::VetorPrimeira && op < Op::VTotal; }

// Um trecho de código do console já na memória do aparelho: usado para saber quando o código mudou.
struct Trecho {
    uint32_t pagina = 0;            // índice da página no mapa do console
    const uint8_t* real = nullptr;  // ponteiro da página na hora da tradução
    uint32_t ini = 0, fim = 0;      // bytes usados dentro da página: [ini, fim)
};

struct Bloco {
    uint32_t pc = 0;
    uint32_t bytes = 0;            // bytes de código do console cobertos
    uint32_t instrucoes = 0;       // instruções do console
    std::vector<Trecho> trechos;   // páginas de onde veio o código
    std::vector<Inst> insts;
    // Volta provável de uma chamada (JSR/BRK do 6502): só a descoberta estática usa (S3b); não vai
    // para o cache. kSemRetorno = o bloco não termina numa chamada.
    static constexpr uint32_t kSemRetorno = 0xFFFFFFFFu;
    uint32_t retorno = kSemRetorno;
    // O mesmo para uma saída que só se calcula rodando, quando o tradutor sabe os destinos possíveis (S7: REP, SEP, XCE, BL).
    uint32_t talvez[2] = {kSemRetorno, kSemRetorno};
    // Chamada de função em outro banco (Game Boy): "LD HL,função" e "LD B,banco" antes do CALL da rotina que troca o banco.
    uint32_t longe = kSemRetorno;
    uint8_t bancos[4] = {}, nbancos = 0;
};

// Construtor de blocos usado pelos tradutores de entrada.
class Montador {
public:
    explicit Montador(Bloco& b) : b_(b) {}
    uint32_t emitir(Op op, uint32_t a = 0, uint32_t b = 0, uint32_t c = 0, uint16_t aux = 0, uint8_t larg = 32);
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
    uint32_t ror(uint32_t x, uint32_t y) { return emitir(Op::Ror, x, y); }
    uint32_t mul(uint32_t x, uint32_t y) { return emitir(Op::Mul, x, y); }
    uint32_t nao(uint32_t x) { return emitir(Op::Nao, x); }
    uint32_t menor_s(uint32_t x, uint32_t y) { return emitir(Op::MenorS, x, y); }
    uint32_t ext8(uint32_t x) { return emitir(Op::Ext8s, x); }
    uint32_t ext16(uint32_t x) { return emitir(Op::Ext16s, x); }
    uint32_t igual(uint32_t x, uint32_t y) { return emitir(Op::Igual, x, y); }
    uint32_t dif(uint32_t x, uint32_t y) { return emitir(Op::Dif, x, y); }
    uint32_t menor_u(uint32_t x, uint32_t y) { return emitir(Op::MenorU, x, y); }
    uint32_t sel(uint32_t c, uint32_t x, uint32_t y) { return emitir(Op::Sel, c, x, y); }
    uint32_t somaf(uint8_t larg, uint32_t x, uint32_t y, uint32_t cin) { return emitir(Op::SomaF, x, y, cin, 0, larg); }
    uint32_t subf(uint8_t larg, uint32_t x, uint32_t y, uint32_t bin) { return emitir(Op::SubF, x, y, bin, 0, larg); }
    uint32_t carry(uint32_t op) { return emitir(Op::CarryDe, op); }
    uint32_t overflow(uint32_t op) { return emitir(Op::OverflowDe, op); }
    uint32_t ler8(uint32_t end) { return emitir(Op::Ler, end, 0, 0, 0, 8); }
    void esc8(uint32_t end, uint32_t v) { escreveu_ = true; emitir(Op::Esc, end, v, 0, 0, 8); }
    uint32_t ler16(uint32_t end) { return emitir(Op::Ler, end, 0, 0, 0, 16); }
    void esc16(uint32_t end, uint32_t v) { escreveu_ = true; emitir(Op::Esc, end, v, 0, 0, 16); }
    uint32_t ler32(uint32_t end) { return emitir(Op::Ler, end, 0, 0, 0, 32); }
    void esc32(uint32_t end, uint32_t v) { escreveu_ = true; emitir(Op::Esc, end, v, 0, 0, 32); }
    // Memória local (D-416): não pode ter código, e não liga kRegCodigoEscrito.
    uint32_t ler_local(uint32_t end, uint8_t larg) { return emitir(Op::Ler, end, 0, 0, 1, larg); }
    void esc_local(uint32_t end, uint32_t v, uint8_t larg) { emitir(Op::Esc, end, v, 0, 1, larg); }
    uint32_t vler_local(uint32_t end, uint8_t larg) { return emitir(Op::VLer, end, 0, 0, 1, larg); }
    void vesc_local(uint32_t end, uint32_t v, uint8_t larg) { emitir(Op::VEsc, end, v, 0, 1, larg); }
    void ciclos(uint32_t n) { if (n) emitir(Op::Ciclos, n); }
    void ciclos_v(uint32_t v) { emitir(Op::CiclosV, v); }
    uint32_t agora() { return emitir(Op::LerCiclos); }
    void ciclos_tab(uint16_t linha, uint32_t end, uint32_t n = 1) { if (n) emitir(Op::CiclosTab, end, n, 0, linha); }
    uint32_t ajuda(uint16_t id, uint32_t x, uint32_t y) { return emitir(Op::Ajuda, x, y, 0, id); }
    void sai_se(uint32_t cond, uint32_t pc) { emitir(Op::SaiSeK, cond, pc); }
    void sai_k(uint32_t pc) { emitir(Op::SaiK, pc); }
    void sai(uint32_t v) { emitir(Op::Sai, v); }
    // S5: ponto flutuante
    uint32_t fsoma(uint32_t x, uint32_t y) { return emitir(Op::FSoma, x, y); }
    uint32_t fsub(uint32_t x, uint32_t y) { return emitir(Op::FSub, x, y); }
    uint32_t fmul(uint32_t x, uint32_t y) { return emitir(Op::FMul, x, y); }
    uint32_t fdiv(uint32_t x, uint32_t y) { return emitir(Op::FDiv, x, y); }
    uint32_t fraiz(uint32_t x) { return emitir(Op::FRaiz, x); }
    uint32_t fmulsoma(uint32_t x, uint32_t y, uint32_t z) { return emitir(Op::FMulSoma, x, y, z); }
    uint32_t fmenor(uint32_t x, uint32_t y) { return emitir(Op::FMenor, x, y); }
    uint32_t fmenorig(uint32_t x, uint32_t y) { return emitir(Op::FMenorIg, x, y); }
    uint32_t figual(uint32_t x, uint32_t y) { return emitir(Op::FIgual, x, y); }
    uint32_t fdeint(uint32_t x) { return emitir(Op::FDeInt, x); }
    uint32_t fparaint(uint32_t x, uint16_t modo) { return emitir(Op::FParaInt, x, 0, 0, modo); }
    void fmodo(uint32_t v) { emitir(Op::FModo, v); }
    uint32_t fprende(uint32_t x) { return emitir(Op::FPrende, x); }
    // S6: vetores
    uint32_t vler(uint16_t r) { return emitir(Op::VLerReg, 0, 0, 0, r, 128); }
    void vesc(uint16_t r, uint32_t v, uint8_t larg = 128) { emitir(Op::VEscReg, v, 0, 0, r, larg); }
    uint32_t vmem(uint32_t end, uint8_t larg = 128) { return emitir(Op::VLer, end, 0, 0, 0, larg); }
    void vmem_esc(uint32_t end, uint32_t v, uint8_t larg = 128) { escreveu_ = true; emitir(Op::VEsc, end, v, 0, 0, larg); }
    uint32_t v2(Op o, uint8_t larg, uint32_t x, uint32_t y, uint16_t aux = 0) { return emitir(o, x, y, 0, aux, larg); }
    uint32_t v1(Op o, uint8_t larg, uint32_t x, uint16_t aux = 0) { return emitir(o, x, 0, 0, aux, larg); }
    uint32_t splat(uint32_t v, uint8_t larg = 32) { return emitir(Op::VSplat, v, 0, 0, 0, larg); }
    uint32_t tira(uint32_t v, uint16_t k, uint8_t larg = 32) { return emitir(Op::VTira, v, 0, 0, k, larg); }
    uint32_t poe(uint32_t v, uint16_t k, uint32_t x, uint8_t larg = 32) { return emitir(Op::VPoe, v, x, 0, k, larg); }
    uint32_t v3(Op o, uint8_t larg, uint32_t x, uint32_t y, uint32_t z, uint16_t aux = 0) { return emitir(o, x, y, z, aux, larg); }
    uint32_t mescla(uint32_t x, uint32_t y, uint16_t de_y) { return de_y == 15 ? y : emitir(Op::VMescla, x, y, 0, de_y, 32); }
    uint32_t vsel(uint32_t c, uint32_t x, uint32_t y) { return emitir(Op::VSel, c, x, y); }
    uint32_t fneg(uint32_t x) { return xou(x, k(0x80000000u)); }
    uint32_t fabs(uint32_t x) { return e(x, k(0x7FFFFFFFu)); }
    // atalhos com constante
    uint32_t somak(uint32_t x, uint32_t v) { return soma(x, k(v)); }
    uint32_t ek(uint32_t x, uint32_t v) { return e(x, k(v)); }
    uint32_t ouk(uint32_t x, uint32_t v) { return ou(x, k(v)); }
    uint32_t xouk(uint32_t x, uint32_t v) { return xou(x, k(v)); }
    uint32_t shrk(uint32_t x, uint32_t v) { return shr(x, k(v)); }
    uint32_t shlk(uint32_t x, uint32_t v) { return shl(x, k(v)); }
    uint32_t sark(uint32_t x, uint32_t v) { return sar(x, k(v)); }
    uint32_t subk(uint32_t x, uint32_t v) { return sub(x, k(v)); }
    uint32_t igualk(uint32_t x, uint32_t v) { return igual(x, k(v)); }
    uint32_t difk(uint32_t x, uint32_t v) { return dif(x, k(v)); }
    uint32_t tamanho() const { return (uint32_t)b_.insts.size(); }
    // Fim de uma instrução do console que não fecha o bloco: se ela escreveu na memória, sai para prox_pc
    // quando o executor marcou kRegCodigoEscrito (a escrita caiu numa página com código, talvez a das
    // próximas instruções deste mesmo bloco). Sem escrita não emite nada (D-75).
    void fim_instrucao(uint32_t prox_pc);
    // Esquece a escrita (a instrução foi desfeita pelo tradutor).
    void esquecer_escrita() { escreveu_ = false; }

private:
    Bloco& b_;
    bool escreveu_ = false;
};

// Confere operandos (sempre valores anteriores e do tipo certo), pseudo-operações presas a SomaF/SubF,
// larguras válidas, operações reservadas e a última instrução (SaiK ou Sai).
bool validar(const Bloco& b, std::string* erro = nullptr);
std::string listar(const Bloco& b);

}  // namespace rhemu::jit
