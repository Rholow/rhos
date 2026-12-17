// Gerador ARM64 (Switch e PCs ARM). Registradores fixos:
//   x19 = Contexto*, x20 = área dos valores (valor i em [x20 + 4*i]); w0..w2 e x16 de rascunho.
#include "gerador.h"

namespace rh::tr {
namespace {

class EmissorA64 {
public:
    explicit EmissorA64(std::vector<uint8_t>& c) : c_(c) {}
    void w(uint32_t x) { for (int i = 0; i < 4; i++) c_.push_back((uint8_t)(x >> (8 * i))); }
    size_t pos() const { return c_.size() / 4; }  // em instruções
    void corrigir(size_t onde, uint32_t x) { for (int i = 0; i < 4; i++) c_[onde * 4 + i] = (uint8_t)(x >> (8 * i)); }
    uint32_t ler(size_t onde) const {
        uint32_t x = 0;
        for (int i = 0; i < 4; i++) x |= (uint32_t)c_[onde * 4 + i] << (8 * i);
        return x;
    }

    void ldr_w(int rt, int rn, uint32_t off) { w(0xB9400000u | ((off / 4) << 10) | (rn << 5) | rt); }
    void str_w(int rt, int rn, uint32_t off) { w(0xB9000000u | ((off / 4) << 10) | (rn << 5) | rt); }
    void ldr_x(int rt, int rn, uint32_t off) { w(0xF9400000u | ((off / 8) << 10) | (rn << 5) | rt); }
    void val(int rt, uint32_t v) { ldr_w(rt, 20, 4 * v); }
    void guardar(int rt, uint32_t v) { str_w(rt, 20, 4 * v); }
    void mov_imm(int rd, uint32_t imm) {
        w(0x52800000u | ((imm & 0xFFFF) << 5) | rd);                     // movz wd, lo
        if (imm >> 16) w(0x72800000u | (1u << 21) | ((imm >> 16) << 5) | rd);  // movk wd, hi, lsl 16
    }
    void rrr(uint32_t base, int rd, int rn, int rm) { w(base | (rm << 16) | (rn << 5) | rd); }
    void blr(int rn) { w(0xD63F0000u | (rn << 5)); }
    void sp_sub(uint32_t q) {  // sub sp, sp, #q (q múltiplo de 16, < 16 MB)
        if (q & 0xFFF) w(0xD10003FFu | ((q & 0xFFF) << 10));
        if (q >> 12) w(0xD10003FFu | (1u << 22) | ((q >> 12) << 10));
    }

private:
    std::vector<uint8_t>& c_;
};

uint32_t off_fn(Op op) {
    switch (op) {
        case Op::Ler8: return (uint32_t)kOffLer8;
        case Op::Ler16: return (uint32_t)kOffLer16;
        case Op::Ler32: return (uint32_t)kOffLer32;
        case Op::Esc8: return (uint32_t)kOffEsc8;
        case Op::Esc16: return (uint32_t)kOffEsc16;
        default: return (uint32_t)kOffEsc32;
    }
}

}  // namespace

bool gerar_arm64(const Bloco& bl, std::vector<uint8_t>& codigo, std::string* erro) {
    const uint32_t n = (uint32_t)bl.insts.size();
    if (n == 0 || n > kMaxValoresGerador) {  // ldr/str com deslocamento de 12 bits (×4) chega a 4095
        if (erro) *erro = "bloco vazio ou grande demais";
        return false;
    }
    codigo.clear();
    EmissorA64 e(codigo);
    const uint32_t quadro = (4 * n + 15) & ~15u;

    e.w(0xA9800000u | (0x7Cu << 15) | (30u << 10) | (31u << 5) | 29u);  // stp x29, x30, [sp, #-32]!
    e.w(0xA9000000u | (2u << 15) | (20u << 10) | (31u << 5) | 19u);     // stp x19, x20, [sp, #16]
    e.w(0x910003FDu);                                                     // mov x29, sp
    e.sp_sub(quadro);
    e.w(0xAA0003F3u);  // mov x19, x0
    e.w(0x910003F4u);  // mov x20, sp

    std::vector<size_t> para_fim;  // instruções "b fim"
    for (uint32_t i = 0; i < n; i++) {
        const Inst& in = bl.insts[i];
        switch (in.op) {
            case Op::Nop: break;
            case Op::Const: e.mov_imm(0, in.a); e.guardar(0, i); break;
            case Op::LerReg: e.ldr_w(0, 19, 4u * in.aux); e.guardar(0, i); break;
            case Op::EscReg: e.val(0, in.a); e.str_w(0, 19, 4u * in.aux); break;
            case Op::Soma: case Op::Sub: case Op::E: case Op::Ou: case Op::Xou: case Op::Mul:
            case Op::Shl: case Op::Shr: case Op::Sar: {
                e.val(0, in.a);
                e.val(1, in.b);
                uint32_t base = 0;
                switch (in.op) {
                    case Op::Soma: base = 0x0B000000u; break;
                    case Op::Sub: base = 0x4B000000u; break;
                    case Op::E: base = 0x0A000000u; break;
                    case Op::Ou: base = 0x2A000000u; break;
                    case Op::Xou: base = 0x4A000000u; break;
                    case Op::Mul: base = 0x1B007C00u; break;  // madd w0, w0, w1, wzr
                    case Op::Shl: base = 0x1AC02000u; break;  // lslv
                    case Op::Shr: base = 0x1AC02400u; break;  // lsrv
                    default: base = 0x1AC02800u; break;       // asrv
                }
                e.rrr(base, 0, 0, 1);
                e.guardar(0, i);
                break;
            }
            case Op::Nao:
                e.val(0, in.a);
                e.w(0x2A2003E0u | (0u << 16) | 0u);  // mvn w0, w0  (orn w0, wzr, w0)
                e.guardar(0, i);
                break;
            case Op::Igual: case Op::Dif: case Op::MenorU: case Op::MenorS: {
                e.val(0, in.a);
                e.val(1, in.b);
                e.w(0x6B00001Fu | (1u << 16) | (0u << 5));  // cmp w0, w1
                // cset = csinc wd, wzr, wzr, cond invertida
                uint32_t inv = in.op == Op::Igual ? 1 /*ne*/ : in.op == Op::Dif ? 0 /*eq*/
                             : in.op == Op::MenorU ? 2 /*hs*/ : 10 /*ge*/;
                e.w(0x1A9F07E0u | (inv << 12) | 0u);
                e.guardar(0, i);
                break;
            }
            case Op::Sel:
                e.val(2, in.a);
                e.val(0, in.b);
                e.val(1, in.c);
                e.w(0x7100001Fu | (2u << 5));                               // cmp w2, #0
                e.w(0x1A800000u | (1u << 16) | (1u << 12) | (0u << 5) | 0u);  // csel w0, w0, w1, ne
                e.guardar(0, i);
                break;
            case Op::Ext8s: case Op::Ext16s:
                e.val(0, in.a);
                e.w((in.op == Op::Ext8s ? 0x13001C00u : 0x13003C00u) | (0u << 5) | 0u);  // sxtb/sxth w0, w0
                e.guardar(0, i);
                break;
            case Op::Ler8: case Op::Ler16: case Op::Ler32:
                e.ldr_x(0, 19, (uint32_t)kOffUsuario);
                e.val(1, in.a);
                e.ldr_x(16, 19, off_fn(in.op));
                e.blr(16);
                e.guardar(0, i);
                break;
            case Op::Esc8: case Op::Esc16: case Op::Esc32:
                e.ldr_x(0, 19, (uint32_t)kOffUsuario);
                e.val(1, in.a);
                e.val(2, in.b);
                e.ldr_x(16, 19, off_fn(in.op));
                e.blr(16);
                break;
            case Op::Ajuda:
                e.w(0xAA1303E0u);  // mov x0, x19
                e.val(1, in.a);
                e.val(2, in.b);
                e.ldr_x(16, 19, (uint32_t)kOffAjudas + 8u * in.aux);
                e.blr(16);
                e.guardar(0, i);
                break;
            case Op::SaiSe:
                e.val(1, in.a);
                e.w(0x34000000u | (3u << 5) | 1u);  // cbz w1, +3 instruções
                e.val(0, in.b);
                para_fim.push_back(e.pos());
                e.w(0x14000000u);  // b fim
                break;
            case Op::Sai:
                e.val(0, in.a);
                if (i + 1 < n) { para_fim.push_back(e.pos()); e.w(0x14000000u); }
                break;
            case Op::Total:
                if (erro) *erro = "operação inválida";
                return false;
        }
    }
    const size_t fim = e.pos();
    for (size_t p : para_fim) e.corrigir(p, 0x14000000u | (uint32_t)((fim - p) & 0x3FFFFFF));
    e.w(0x910003BFu);                                                   // mov sp, x29
    e.w(0xA9400000u | (2u << 15) | (20u << 10) | (31u << 5) | 19u);    // ldp x19, x20, [sp, #16]
    e.w(0xA8C00000u | (4u << 15) | (30u << 10) | (31u << 5) | 29u);    // ldp x29, x30, [sp], #32
    e.w(0xD65F03C0u);                                                   // ret
    return true;
}

}  // namespace rh::tr
