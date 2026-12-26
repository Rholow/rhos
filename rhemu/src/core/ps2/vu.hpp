// RH-Emu — unidades vetoriais do PS2 (VU0 e VU1) no tradutor universal (S6, D-102). O microcódigo vira a mesma IR das
// CPUs; o interpretador de referência usa a mesma decodificação e o mesmo modelo de tempo, com contas próprias.
//
// Estado em regs[] a partir de 256, com a mesma numeração no Contexto do EE (instruções COP2, o "modo macro").
//
// Tempo (um par de instruções por ciclo, mais as esperas):
//  * VF escrito fica pronto 4 ciclos depois; quem lê antes espera (por componente). ILW: idem, no VI.
//  * As marcas (MAC, status, clip) aparecem 4 ciclos depois da conta, sem espera: FMAND e companhia leem as de antes.
//  * Q (DIV, SQRT: 7 ciclos; RSQRT: 13) e P (EFU: 11 a 54) também aparecem depois; WAITQ/WAITP e outra conta esperam.
//  * Desvio lê o VI de antes da instrução anterior, se foi ela que escreveu.
// Tudo isso é resolvido na tradução. A conta recomeça na fronteira de cada bloco: o fim do delay slot de um desvio, ou
// kMaxPares pares seguidos. O que ainda está para aparecer passa para o bloco seguinte: as marcas em 4 valores (os
// vistos 0, 1, 2 e 3 ou mais ciclos depois) e os ciclos que faltam para Q e P nos bits de cima do PC.
//
// PC: bits 3-13 = endereço em bytes na memória de microcódigo; 0-2 = o programa lê MAC, status, clip (sem isso as marcas
// não são calculadas); 16-19 = ciclos que faltam para Q; 20-25 = para P.
// Memória vista pela VU: 0x0000 microcódigo, 0x4000 dados, 0x8000 chip (escrita = XGKICK; 0x8004 = fim do programa).
//
// Não modelado: marcas de estouro (O/U), bits D/T, a VU0 lendo os registradores da VU1, desvio no delay slot de outro.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "../jit/contexto.hpp"
#include "../jit/executor.hpp"
#include "../jit/ir.hpp"
#include "../jit/referencia.hpp"

namespace rhemu::vu {

enum Reg : uint16_t {
    VF = 256,          // 32 x 4 palavras (x, y, z, w)
    VI = 384,          // 16, com 16 bits cada
    ACC = 400,         // 4
    Q = 404, P = 405, I = 406, R = 407,
    MAC = 408, STATUS = 412, CLIP = 416,  // 4 valores cada; o último é o definitivo
    Q_NOVO = 420, DI = 421, DI_NOVO = 422, P_NOVO = 423,  // DI: marcas I e D do status, que saem junto com Q
    VI_REG = 424, VI_ANTES = 425,         // VI escrito pelo último par do bloco e o valor de antes
    TOP = 426, ITOP = 427,
    CMSAR0 = 428, FBRST = 429, VPU_STAT = 430,
    TPC = 431,
    kFim = 432,
};
constexpr uint32_t kUm = 0x3F800000u;
// CFC2 dos registradores reservados 19 e 24 e do CMSAR1 (31, só de escrita): o que um PS2 de verdade devolveu no ps2autotests.
constexpr uint32_t reservado(uint32_t r) { return r == 19 ? 0x2E30 : r == 24 ? 0x0C0C : r == 31 ? 0xFFFF : 0; }
constexpr uint32_t kPcMac = 1, kPcStatus = 2, kPcClip = 4;
constexpr int kPcQ = 16, kPcP = 20, kPcVf = 26;
constexpr int kMaxPares = 48;
constexpr uint32_t kDados = 0x4000, kChip = 0x8000;
constexpr uint32_t kVu0NoEe = 0x11004000;  // memória de dados da VU0 no mapa do EE (VLQI, VSQI... do COP2)

// ---------------------------------------------------------------- decodificação
enum class S : uint8_t { Nop, Soma, Sub, Madd, Msub, Max, Mini, Mul, OpMula, OpMsub, Itof, Ftoi, Abs, Clip, Ruim };
struct Sup {
    S op = S::Nop;
    uint8_t dest = 0, fs = 0, ft = 0, fd = 0;   // dest: bit 3 = x ... bit 0 = w
    uint8_t origem = 0;                         // 0 = ft, 1 = um componente (k) de ft, 2 = Q, 3 = I
    uint8_t k = 0;                              // componente, ou os bits de fração de ITOF/FTOI
    bool acc = false;                           // resultado no ACC
};
enum class L : uint8_t {
    Nop, Lq, Sq, Ilw, Isw, Iaddiu, Fceq, Fcset, Fcand, Fcor, Fseq, Fsset, Fsand, Fsor, Fmeq, Fmand, Fmor, Fcget,
    B, Bal, Jr, Jalr, Ibeq, Ibne, Ibltz, Ibgtz, Iblez, Ibgez,
    Iadd, Isub, Iand, Ior, Move, Mr32, Lqi, Sqi, Lqd, Sqd, Div, Sqrt, Rsqrt, Waitq, Mtir, Mfir, Ilwr, Iswr,
    Rnext, Rget, Rinit, Rxor, Mfp, Xtop, Xitop, Xgkick, Waitp,
    Esadd, Eatanxy, Esqrt, Esin, Ersadd, Eatanxz, Ersqrt, Eatan, Eleng, Esum, Ercpr, Eexp, Erleng,
    Ruim,
};
struct Inf {
    L op = L::Nop;
    uint8_t dest = 0, is = 0, it = 0, id = 0, fsf = 0, ftf = 0;
    int32_t imm = 0;                            // com sinal; em pares de instruções nos desvios
};
Sup decod_sup(uint32_t i);
Inf decod_inf(uint32_t i);
Inf decod_macro_inf(uint32_t i);                // instrução COP2 com função de "lower"; Ruim se for "upper"
inline bool eh_desvio(L o) { return o >= L::B && o <= L::Ibgez; }
inline bool eh_fmac(S o) { return (o >= S::Soma && o <= S::Msub) || (o >= S::Mul && o <= S::OpMsub); }
int latencia_efu(L o);                          // 0 se não é da EFU

// O que um par lê e escreve (para as esperas).
struct Uso {
    struct Vf { uint8_t r = 0, c = 0; };        // registrador e componentes (bit 3 = x)
    Vf le[4];
    int n = 0;
    uint16_t le_vi = 0, esc_vi = 0;
    void vf(uint8_t r, uint8_t c) { if (r && c) le[n++] = Vf{r, c}; }
};
Uso uso_do_par(const Sup& s, const Inf& f);

// Marcas que este microcódigo lê: bits kPc*.
uint32_t leitores(const uint8_t* micro, uint32_t tamanho);

// ---------------------------------------------------------------- tempo dentro de um bloco
// T = valor da IR (tradutor) ou número (interpretador). O ciclo 0 é o primeiro par do bloco.
template <class T>
struct Tempo {
    static constexpr int kLonge = 1 << 20;
    struct Vista { int quando; T v; };
    struct Fila {  // valores na ordem em que aparecem
        std::vector<Vista> f;
        T visto(int t) const { T r = f[0].v; for (const Vista& x : f) if (x.quando <= t) r = x.v; return r; }
        T ultimo() const { return f.back().v; }
        void por(int quando, T v) { while (f.size() > 1 && f.back().quando >= quando) f.pop_back(); f.push_back(Vista{quando, v}); }
    };
    int t = 0;                 // ciclo do par de agora
    int pares = 0;
    int vf[32][4] = {};
    int vi[16] = {};
    Fila mac, status, clip;
    T q{}, q_novo{}, di{}, di_novo{}, p{}, p_novo{};
    int q_quando = 0, p_quando = 0;   // 0 = nada para aparecer
    int minimo[3] = {};               // os três primeiros pares não saem antes disto: VF escritos pelo bloco anterior (kPcVf)
    // Para em que ciclo o par sai; o par anterior saiu em `t` (ou é o primeiro).
    int sair(const Uso& u, const Inf& f) {
        int s = pares ? t + 1 : 0;
        if (pares < 3) s = std::max(s, minimo[pares]);
        for (int k = 0; k < u.n; k++)
            for (int c = 0; c < 4; c++)
                if (u.le[k].c >> (3 - c) & 1) s = std::max(s, vf[u.le[k].r][c]);
        for (int k = 1; k < 16; k++)
            if (u.le_vi >> k & 1) s = std::max(s, vi[k]);
        const bool usa_q = f.op == L::Div || f.op == L::Sqrt || f.op == L::Rsqrt || f.op == L::Waitq;
        if (usa_q && q_quando) s = std::max(s, q_quando);
        if ((latencia_efu(f.op) || f.op == L::Waitp) && p_quando) s = std::max(s, p_quando - (f.op == L::Waitp ? 0 : 1));
        const int d = pares ? s - t : s + 1;
        t = s;
        pares++;
        if (q_quando && t >= q_quando) q = q_novo, di = di_novo, q_quando = 0;
        if (p_quando && t >= p_quando) p = p_novo, p_quando = 0;
        return d;
    }
    void escreveu_vf(uint32_t r, uint32_t c, int lat = 4) {
        for (int k = 0; k < 4; k++) if (c >> (3 - k) & 1) vf[r][k] = t + lat;
    }
    int falta(int quando) const { return quando ? std::max(0, quando - (t + 1)) : 0; }
    // Q ou P ainda por aparecer: a espera pelos VF que este bloco escreveu muda qual valor o bloco seguinte lê. `par(i)` = o que
    // o par i de lá usa. O resultado vai no PC (kPcVf); `ler_espera` desfaz.
    template <class F> uint32_t espera_vf(F&& par) const {
        int m[3] = {};
        for (int i = 0; i < 3; i++) {
            const Uso u = par(i);
            for (int k = 0; k < u.n; k++)
                for (int c = 0; c < 4; c++)
                    if (u.le[k].c >> (3 - c) & 1) m[i] = std::max(m[i], falta(vf[u.le[k].r][c]));
        }
        const int b = m[1] > m[0] + 1 ? m[1] - 1 : 0, c = m[2] > 2 && !m[0] && !b;
        return (uint32_t)(m[0] | b << 2 | c << 4) << kPcVf;
    }
    void ler_espera(uint32_t pc) {
        const int v = (int)(pc >> kPcVf & 31);
        minimo[0] = v & 3, minimo[1] = v >> 2 & 3 ? (v >> 2 & 3) + 1 : 0, minimo[2] = v >> 4 ? 3 : 0;
    }
};

// ---------------------------------------------------------------- contas usadas pelos dois
// ADDi e SUBi: o somador da VU joga fora os bits do número menor que passam do bit de guarda. Os jogos da tri-Ace (Star Ocean 3,
// Valkyrie Profile 2, Radiata Stories) decifram dados com isso e não abrem com a soma exata.
inline bool soma_curta(const Sup& s) { return s.origem == 3 && (s.op == S::Soma || s.op == S::Sub); }
uint32_t efu(L op, const uint32_t* fs, uint32_t fsf);   // no modo de agora (corta para o zero)

// ---------------------------------------------------------------- COP2 do EE (modo macro)
bool macro_fecha(uint32_t i);                           // VCALLMS, CTC2 que mexe na VU: o bloco do EE termina ali
void macro_traduzir(jit::Montador& m, uint32_t i);
void macro_interpretar(jit::Contexto& c, uint32_t i, jit::Barramento& bus);  // também QMFC2, CFC2...
void instalar_ajudas(jit::Contexto& c, uint32_t base);  // base: ajudas[base ..]
enum Ajudas : uint16_t { AjEfu = 0, AjFim, AjGancho };  // somar a base (0 na VU, ee::AjVu no EE)

constexpr uint16_t kGanchoEe = 16 + AjGancho;  // ee::AjVu + AjGancho

struct GanchosVu { void* dono = nullptr; void (*fim)(void* dono) = nullptr; };

// ---------------------------------------------------------------- CPU
class Interpretador final : public jit::Referencia {
public:
    explicit Interpretador(uint32_t mascara_dados = 0x3FF0, uint32_t mascara_pc = 0x3FF8) : md_(mascara_dados), mp_(mascara_pc) {}
    void passo(jit::Contexto& ctx, jit::Barramento& b) override;
    bool iguais(const jit::Contexto& a, const jit::Contexto& b) const override;
    std::string registradores(const jit::Contexto& c) const override;
    std::string desmontar(uint32_t pc, jit::Barramento& b) const override;
    bool ocupado(const jit::Contexto&) const override { return no_meio_; }
    void esquecer() { no_meio_ = false; }

private:
    uint32_t md_, mp_;
    bool no_meio_ = false;
    Tempo<uint32_t> t_;
    int desvio_ = -1;          // pares até o desvio acontecer
    int fim_ = -1;
    bool calculado_ = false;   // o desvio é um JR ou JALR
    uint32_t alvo_ = 0, vi_reg_ = 0, vi_antes_ = 0;
};

class Tradutor final : public jit::Tradutor {
public:
    explicit Tradutor(uint32_t mascara_dados = 0x3FF0, uint32_t mascara_pc = 0x3FF8, const char* nome = "VU1") : md_(mascara_dados), mp_(mascara_pc), nome_(nome) {}
    const char* nome() const override { return nome_; }
    bool traduzir(uint32_t pc, const jit::Mapa& mapa, jit::Bloco& b) override;
    void instalar_ajudas(jit::Contexto& c) override { vu::instalar_ajudas(c, 0); }
    uint32_t desloc_pc() const override { return 0; }
    bool usa_fp() const override { return true; }
    uint32_t versao() const override { return prender ? 3 : 4; }
    bool prender = true;       // perfil por jogo: false = não troca infinito e NaN das entradas (mais rápido)

private:
    uint32_t md_, mp_;
    const char* nome_;
};

// Registradores de uma VU recém-ligada, e o mapa de memória dela.
void reiniciar(jit::Contexto& c);
void preparar_mapa(jit::Mapa& m, uint8_t* micro, uint8_t* dados, uint32_t tamanho, void* dono,
                   void (*chip_esc)(void*, uint32_t, uint32_t, uint32_t));
}  // namespace rhemu::vu
