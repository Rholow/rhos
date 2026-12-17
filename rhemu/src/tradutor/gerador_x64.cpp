// Gerador x86-64 (PC). Registradores fixos:
//   rbx = Contexto*, r12 = área dos valores (valor i em [r12 + 4*i]); eax/ecx/edx de rascunho.
#include <cstring>

#include "gerador.h"

namespace rh::tr {
namespace {

class EmissorX64 {
public:
    EmissorX64(std::vector<uint8_t>& c, ConvencaoX64 conv) : c_(c), conv_(conv) {}

    void b(uint8_t x) { c_.push_back(x); }
    void d32(uint32_t x) { for (int i = 0; i < 4; i++) b((uint8_t)(x >> (8 * i))); }
    size_t pos() const { return c_.size(); }
    void corrigir32(size_t onde, uint32_t x) { std::memcpy(&c_[onde], &x, 4); }

    // mov r32, [r12 + 4*v]   (r = 0 eax, 1 ecx, 2 edx, 6 esi, 7 edi; r8d com r8 = true)
    void carregar(int r, uint32_t v, bool r8 = false) {
        b(r8 ? 0x45 : 0x41); b(0x8B); b((uint8_t)(0x84 | (r << 3))); b(0x24); d32(4 * v);
    }
    void guardar_eax(uint32_t v) { b(0x41); b(0x89); b(0x84); b(0x24); d32(4 * v); }
    void guardar_imm(uint32_t v, uint32_t imm) { b(0x41); b(0xC7); b(0x84); b(0x24); d32(4 * v); d32(imm); }
    // mov rd, [rbx + off] (64 bits)
    void carregar_ctx64(int r, uint32_t off) { b(0x48); b(0x8B); b((uint8_t)(0x83 | (r << 3))); d32(off); }
    void call_ctx(uint32_t off) { b(0xFF); b(0x93); d32(off); }  // call [rbx + off]

    // Argumentos das chamadas: (usuario|ctx, valor a, valor b).
    void args(bool primeiro_eh_ctx, int n, uint32_t va, uint32_t vb) {
        const bool w = conv_ == ConvencaoX64::Win64;
        if (primeiro_eh_ctx) {
            b(0x48); b(0x89); b(w ? 0xD9 : 0xDF);  // mov rcx|rdi, rbx
        } else {
            carregar_ctx64(w ? 1 : 7, (uint32_t)kOffUsuario);
        }
        if (n >= 1) carregar(w ? 2 : 6, va);               // edx | esi
        if (n >= 2) { if (w) carregar(0, vb, true); else carregar(2, vb); }  // r8d | edx
    }

private:
    std::vector<uint8_t>& c_;
    ConvencaoX64 conv_;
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

bool gerar_x64(const Bloco& bl, std::vector<uint8_t>& codigo, ConvencaoX64 conv, std::string* erro) {
    const uint32_t n = (uint32_t)bl.insts.size();
    if (n == 0 || n > kMaxValoresGerador) {
        if (erro) *erro = "bloco vazio ou grande demais";
        return false;
    }
    codigo.clear();
    EmissorX64 e(codigo, conv);
    const uint32_t sombra = conv == ConvencaoX64::Win64 ? 32 : 0;
    const uint32_t quadro = ((4 * n + 15) & ~15u) + sombra;

    // Prólogo: push rbx; push r12; push r13 (alinha a pilha em 16); sub rsp, quadro.
    e.b(0x53); e.b(0x41); e.b(0x54); e.b(0x41); e.b(0x55);
    e.b(0x48); e.b(0x81); e.b(0xEC); e.d32(quadro);
    // mov rbx, rdi|rcx
    e.b(0x48); e.b(0x89); e.b(conv == ConvencaoX64::Win64 ? 0xCB : 0xFB);
    // lea r12, [rsp + sombra]
    e.b(0x4C); e.b(0x8D); e.b(0xA4); e.b(0x24); e.d32(sombra);

    std::vector<size_t> para_fim;  // saltos (rel32) até o epílogo
    for (uint32_t i = 0; i < n; i++) {
        const Inst& in = bl.insts[i];
        switch (in.op) {
            case Op::Nop: break;
            case Op::Const: e.guardar_imm(i, in.a); break;
            case Op::LerReg:
                e.b(0x8B); e.b(0x83); e.d32(4u * in.aux);  // mov eax, [rbx + 4r]
                e.guardar_eax(i);
                break;
            case Op::EscReg:
                e.carregar(0, in.a);
                e.b(0x89); e.b(0x83); e.d32(4u * in.aux);  // mov [rbx + 4r], eax
                break;
            case Op::Soma: case Op::Sub: case Op::E: case Op::Ou: case Op::Xou: case Op::Mul:
                e.carregar(0, in.a);
                e.carregar(1, in.b);
                switch (in.op) {
                    case Op::Soma: e.b(0x01); e.b(0xC8); break;
                    case Op::Sub: e.b(0x29); e.b(0xC8); break;
                    case Op::E: e.b(0x21); e.b(0xC8); break;
                    case Op::Ou: e.b(0x09); e.b(0xC8); break;
                    case Op::Xou: e.b(0x31); e.b(0xC8); break;
                    default: e.b(0x0F); e.b(0xAF); e.b(0xC1); break;  // imul eax, ecx
                }
                e.guardar_eax(i);
                break;
            case Op::Shl: case Op::Shr: case Op::Sar:
                e.carregar(0, in.a);
                e.carregar(1, in.b);  // cl
                e.b(0xD3); e.b(in.op == Op::Shl ? 0xE0 : in.op == Op::Shr ? 0xE8 : 0xF8);
                e.guardar_eax(i);
                break;
            case Op::Nao:
                e.carregar(0, in.a);
                e.b(0xF7); e.b(0xD0);
                e.guardar_eax(i);
                break;
            case Op::Igual: case Op::Dif: case Op::MenorU: case Op::MenorS:
                e.carregar(0, in.a);
                e.carregar(1, in.b);
                e.b(0x39); e.b(0xC8);  // cmp eax, ecx
                e.b(0x0F);
                e.b(in.op == Op::Igual ? 0x94 : in.op == Op::Dif ? 0x95 : in.op == Op::MenorU ? 0x92 : 0x9C);
                e.b(0xC0);                          // setcc al
                e.b(0x0F); e.b(0xB6); e.b(0xC0);    // movzx eax, al
                e.guardar_eax(i);
                break;
            case Op::Sel:
                e.carregar(2, in.a);
                e.carregar(0, in.b);
                e.carregar(1, in.c);
                e.b(0x85); e.b(0xD2);              // test edx, edx
                e.b(0x0F); e.b(0x44); e.b(0xC1);   // cmove eax, ecx
                e.guardar_eax(i);
                break;
            case Op::Ext8s: case Op::Ext16s:
                e.carregar(0, in.a);
                e.b(0x0F); e.b(in.op == Op::Ext8s ? 0xBE : 0xBF); e.b(0xC0);
                e.guardar_eax(i);
                break;
            case Op::Ler8: case Op::Ler16: case Op::Ler32:
                e.args(false, 1, in.a, 0);
                e.call_ctx(off_fn(in.op));
                e.guardar_eax(i);
                break;
            case Op::Esc8: case Op::Esc16: case Op::Esc32:
                e.args(false, 2, in.a, in.b);
                e.call_ctx(off_fn(in.op));
                break;
            case Op::Ajuda:
                e.args(true, 2, in.a, in.b);
                e.call_ctx((uint32_t)kOffAjudas + 8u * in.aux);
                e.guardar_eax(i);
                break;
            case Op::SaiSe:
                e.carregar(0, in.a);
                e.b(0x85); e.b(0xC0);  // test eax, eax
                e.b(0x74); e.b(13);    // jz +13 (mov 8 bytes + jmp 5 bytes)
                e.carregar(0, in.b);
                e.b(0xE9); para_fim.push_back(e.pos()); e.d32(0);
                break;
            case Op::Sai:
                e.carregar(0, in.a);
                if (i + 1 < n) { e.b(0xE9); para_fim.push_back(e.pos()); e.d32(0); }
                break;
            case Op::Total:
                if (erro) *erro = "operação inválida";
                return false;
        }
    }
    const size_t fim = e.pos();
    for (size_t p : para_fim) e.corrigir32(p, (uint32_t)(fim - (p + 4)));
    // Epílogo: add rsp, quadro; pop r13; pop r12; pop rbx; ret
    e.b(0x48); e.b(0x81); e.b(0xC4); e.d32(quadro);
    e.b(0x41); e.b(0x5D); e.b(0x41); e.b(0x5C); e.b(0x5B); e.b(0xC3);
    return true;
}

}  // namespace rh::tr
