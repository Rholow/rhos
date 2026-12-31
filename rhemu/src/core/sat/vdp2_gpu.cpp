// RH-Emu — o VDP2 do Saturn na placa de vídeo (D-135) e a conferência dele contra o processador. Ver vdp2.hpp.
#include <algorithm>
#include <cstring>
#include <random>

#include "../g3d/computo.hpp"
#include "vdp2.hpp"

#ifdef __SWITCH__
extern const unsigned char kVdp2Comp[];
extern const unsigned kVdp2CompTam;
#endif

namespace rhemu::sat {
namespace {
enum { BSai, BTela, BLinhas, BExtras, BCores, BVram, BQuadro, kBlocos };
constexpr uint32_t kFicha = 184, kPag = 4096;
constexpr uint32_t kCabe[kBlocos] = {704 * 256, 2, kFicha * 256, 1u << 18, 2048 * 65, kVram2 / 4, kQuadro1 / 4};

class PelaPlaca final : public DesenhistaVdp2 {
public:
    explicit PelaPlaca(std::unique_ptr<g3d::Computo> p) : p_(std::move(p)), sw_(vdp2_software()), copia_(kVram2, 0) { std::memset(p_->bloco(0, BVram), 0, kVram2); }
    ~PelaPlaca() override { pronto(); }
    const char* nome() const override { return falhou_ ? "processador (a placa falhou)" : p_->nome(); }
    bool pela_placa() const override { return true; }
    bool falhou() const override { return falhou_; }

    void desenhar(const Quadro2& q) override {
        pronto();
        pontos_ = (uint32_t)(q.larg * q.alt);
        const std::vector<int32_t>* b[kBlocos] = {nullptr, nullptr, &q.linhas, &q.x, &q.cor, nullptr, nullptr};
        bool cabe = !falhou_ && pontos_ <= kCabe[BSai];
        for (int k = BLinhas; k <= BCores; k++) cabe &= b[k]->size() <= kCabe[k];
        if (!cabe) {
            sw_->desenhar(q);
            tela_.assign(sw_->pronto(), sw_->pronto() + pontos_);
            return;
        }
        uint32_t usadas[kBlocos] = {0, 2};
        const int32_t t[2] = {q.larg, q.alt};
        std::memcpy(p_->bloco(0, BTela), t, sizeof t);
        for (int k = BLinhas; k <= BCores; k++) {
            usadas[k] = (uint32_t)b[k]->size();
            if (usadas[k]) std::memcpy(p_->bloco(0, k), b[k]->data(), (size_t)usadas[k] * 4);
        }
        auto* d = reinterpret_cast<uint8_t*>(p_->bloco(0, BVram));
        for (uint32_t k = 0; k < kVram2; k += kPag)   // só o que mudou
            if (nova_ || std::memcmp(&copia_[k], q.vram + k, kPag)) std::memcpy(&copia_[k], q.vram + k, kPag), std::memcpy(d + k, q.vram + k, kPag), usadas[BVram] = (k + kPag) / 4;
        nova_ = false, q_ = &q;
        std::memcpy(p_->bloco(0, BQuadro), q.quadro, kQuadro1), usadas[BQuadro] = kQuadro1 / 4;
        if (!p_->enviar(0, (uint32_t)(q.larg / 8 * ((q.alt + 7) / 8)), usadas)) refazer();
        else voando_ = true;
    }
    const uint32_t* pronto() override {
        if (!voando_) return tela_.data();
        voando_ = false;
        const uint32_t voltam[kBlocos] = {pontos_};
        tela_.resize(pontos_);
        if (!p_->esperar(0, voltam)) return refazer(), tela_.data();
        std::copy_n(p_->bloco(0, BSai), pontos_, tela_.data());
        return tela_.data();
    }

private:
    // A placa falhou, no envio ou com a tela no caminho: esta sai pelo processador (D-400). Quem pede a tela não mexe no quadro antes.
    void refazer() {
        falhou_ = true;
        sw_->desenhar(*q_);
        tela_.assign(sw_->pronto(), sw_->pronto() + pontos_);
    }
    std::unique_ptr<g3d::Computo> p_;
    std::unique_ptr<DesenhistaVdp2> sw_;
    std::vector<uint8_t> copia_;
    std::vector<uint32_t> tela_ = std::vector<uint32_t>(704 * 256);
    uint32_t pontos_ = 0;
    const Quadro2* q_ = nullptr;
    bool voando_ = false, falhou_ = false, nova_ = true;
};
}  // namespace

// Uma tela com registradores e memórias ao acaso, desenhada pelos dois. Volta quantos pontos saíram diferentes.
int conferir_vdp2(DesenhistaVdp2& a, DesenhistaVdp2& b, uint32_t semente) {
    std::mt19937 sorte(semente);
    const auto R = [&](uint32_t n) { return (uint32_t)(sorte() % n); };
    std::vector<uint8_t> vram(kVram2), quadro(kQuadro1);
    // Metade ao acaso, metade com poucos valores (assim há pontos transparentes e pedaços repetidos).
    const auto encher = [&](std::vector<uint8_t>& v) {
        for (size_t k = 0; k < v.size(); k += 256) {
            const uint32_t modo = R(4), x = (uint32_t)sorte();
            for (size_t j = k; j < k + 256; j++) v[j] = modo == 0 ? 0 : modo == 1 ? (uint8_t)(x >> (j & 3) * 8) : (uint8_t)sorte();
        }
    };
    encher(vram), encher(quadro);
    Vdp2 v;
    v.reiniciar();
    for (uint32_t k = 0; k < kCram; k += 2) v.esc_cram(k, (uint16_t)sorte());
    const auto mexer = [&](uint32_t n) {
        for (uint32_t k = 0; k < n; k++) {
            const uint32_t o = 8 + 2 * R(0x118 / 2 - 4);
            v.esc(o, (uint16_t)sorte());
        }
    };
    mexer(600);
    v.esc(0x00, (uint16_t)(0x8000 | R(4) | R(3) << 4));
    v.esc(0x0E, (uint16_t)(R(4) << 12 | R(256)));
    v.esc(0x20, (uint16_t)(R(3) ? 0x0F0F | R(0x40) : sorte()));
    if (R(4)) for (uint32_t o = 0xF0; o <= 0xFC; o += 2) v.esc(o, (uint16_t)((1 + R(7)) << 8 | (1 + R(7))));
    if (R(2)) for (uint32_t o = 0xD0; o <= 0xD6; o += 2) v.esc(o, 0);   // sem janelas
    else for (uint32_t o = 0; o < 16; o += 2) v.esc(0xC0 + o, (uint16_t)(o & 4 ? 100 + R(o & 2 ? 156 : 600) : R(o & 2 ? 100 : 300)));
    if (R(4)) for (uint32_t o = 0x70; o <= 0x8E; o += 2) v.esc(o, o & 2 ? (uint16_t)sorte() : (uint16_t)R(3));   // ampliação que se vê
    if (R(2)) for (uint32_t o = 0x10; o <= 0x1E; o += 2) v.esc(o, (uint16_t)((sorte() & 0x7777) | (R(4) ? 0 : 0xCD00)));   // a memória atende a quem pedir
    if (R(2)) v.esc(0xEC, (uint16_t)(0x007F | R(256) << 8));
    if (R(2)) v.esc(0xE0, (uint16_t)(R(16) | 1u << 4 | R(4) << 8 | R(8) << 12));   // com janela de sprites
    if (R(2)) v.esc(0xB0, (uint16_t)R(4)), v.esc(0xB4, (uint16_t)(0x0101 | R(16) << 1 | R(16) << 9));
    if (R(2)) v.esc(0x9A, (uint16_t)(0x0101 | R(64) << 1 | R(64) << 9));
    const int tvm = (int)R(4), campo = (int)R(2), alt = v.alt(false);
    Quadro2 q;
    v.comecar(q);
    for (int y = 0; y < alt; y++) {
        if (y && R(40) == 0) mexer(1 + R(3));
        if (y && R(60) == 0) v.esc_cram(R(kCram), (uint16_t)sorte());
        v.contador(y);
        v.linha(q, y, campo, vram.data(), tvm);
    }
    q.vram = vram.data(), q.quadro = quadro.data();
    a.desenhar(q);
    const std::vector<uint32_t> ta(a.pronto(), a.pronto() + q.larg * q.alt);
    b.desenhar(q);
    const uint32_t* tb = b.pronto();
    int ruins = 0;
    for (size_t k = 0; k < ta.size(); k++) ruins += ta[k] != tb[k];
    return ruins;
}

std::unique_ptr<DesenhistaVdp2> vdp2_placa() {
    const auto novo = []() -> std::unique_ptr<DesenhistaVdp2> {
        g3d::DescricaoComputo d{};
        d.sombreador = "sat/vdp2";
#ifdef __SWITCH__
        d.codigo = kVdp2Comp, d.tam_codigo = kVdp2CompTam;
#endif
        d.fatias = 1, d.blocos = kBlocos, d.voltam = 1u << BSai;
        std::copy(kCabe, kCabe + kBlocos, d.palavras);
        auto p = g3d::abrir_computo(d);
        return p ? std::make_unique<PelaPlaca>(std::move(p)) : nullptr;
    };
#ifdef __SWITCH__
    // Uma vez por abertura do app: a placa deste aparelho tem de dar o mesmo que o processador, senão não é usada.
    static int conferida = -1;
    if (conferida < 0) {
        auto a = novo(), b = vdp2_software();
        if (!a) return nullptr;
        conferida = 1;
        for (uint32_t k = 1; k <= 3; k++) conferida &= conferir_vdp2(*a, *b, k) == 0 && !a->falhou();
    }
    if (!conferida) return nullptr;
#endif
    return novo();
}
}  // namespace rhemu::sat
