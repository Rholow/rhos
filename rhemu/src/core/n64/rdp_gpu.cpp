// RH-Emu — RDP do N64 na placa de vídeo (D-124): junta as formas de um mesmo alvo num lote, separadas por quadrados de 8×8
// pixels, e manda para rdp.comp sem esperar. O alvo vai aberto (32 bits por pixel, com os bits escondidos da RDRAM) e volta
// para a memória do console quando alguém precisa dele ou quando a interrupção do RDP vai sair. A conta é a mesma do
// processador, em inteiros: os dois dão os mesmos bits.
#include <algorithm>
#include <atomic>
#include <random>

#include "../g3d/computo.hpp"
#include "rdp.hpp"

#ifdef __SWITCH__
extern const unsigned char kRdpComp[];
extern const unsigned kRdpCompTam;
#endif

namespace rhemu::n64 {
namespace {
enum { BCor, BProf, BEstado, BForma, BLinha, BTmem, BLista, BNo, BTabela, kBlocos };
constexpr uint32_t kPixels = 1u << 19, kEstados = 4096, kFormas = 16384, kLinhas = 65536, kTmems = 512, kNos = 1u << 18, kQx = 128, kQy = 64 * 2, kFim = ~0u;
constexpr int kFatias = 2, kPorForma = 24;

g3d::DescricaoComputo descricao() {
    g3d::DescricaoComputo d{};
    d.sombreador = "n64/rdp";
#ifdef __SWITCH__
    d.codigo = kRdpComp, d.tam_codigo = kRdpCompTam;
#endif
    d.fatias = kFatias, d.blocos = kBlocos;
    const uint32_t p[kBlocos] = {kPixels, kPixels, kEstados * kEstadoRdp, kFormas * kPorForma, kLinhas * kLinhaRdp, kTmems * 1024, kQx * kQy * 4, kNos * 2, 8192 + 64};
    std::copy(p, p + kBlocos, d.palavras);
    d.voltam = 1u << BCor | 1u << BProf, d.fixos = 1u << BTabela;
    return d;
}

class PorLote final : public DesenhistaRdp {
public:
    PorLote(MemoriaRdp m, std::unique_ptr<g3d::Computo> p) : m_(m), p_(std::move(p)), sw_(rdp_software(m)) {
        uint32_t* t = p_->bloco(0, BTabela);
        std::memcpy(t, divisor_rdp(), 0x8000), std::memcpy(t + 8192, kInversoW, sizeof kInversoW);
        quad_.assign(kQx * kQy, 0);
    }
    ~PorLote() override { terminar(); }
    const char* nome() const override { return falhou_ ? "processador (a placa falhou)" : p_->nome(); }
    bool falhou() const override { return falhou_; }
    bool pela_placa() const override { return true; }

    void desenhar(const PedidoRdp& p) override {
        const bool mesmo = aberto_.formas && aberto_.alvo.cor == p.alvo.cor && aberto_.alvo.larg == p.alvo.larg && aberto_.alvo.fb == p.alvo.fb &&
                           (!p.usa_z || !aberto_.usa_z || aberto_.alvo.prof == p.alvo.prof);
        const bool preenche = (p.estado[0] >> 20 & 3) == 3;
        // Limpar a tela ou a profundidade é mais rápido pela memória; o resto do que a placa não faz também vai por aqui.
        const uint32_t n0 = (uint32_t)p.y0 * p.alvo.larg, n1 = (uint32_t)(p.y1 + 1) * p.alvo.larg;
        const Faixa cor{p.alvo.cor + p.alvo.bytes(n0), p.alvo.cor + p.alvo.bytes(n1)}, prof{p.alvo.prof + 2 * n0, p.alvo.prof + 2 * n1};
        const bool nao_da = p.alvo.fb == FbI4 || n1 > kPixels || (uint32_t)p.y1 >= kQy * 8 || cor.fim > kRam || (p.usa_z && (prof.fim > kRam || bate(cor, prof)));
        if (falhou_ || nao_da || (preenche && !mesmo)) {
            antes(cor.ini, cor.fim - cor.ini, true);
            if (p.usa_z) antes(prof.ini, prof.fim - prof.ini, true);
            return sw_->desenhar(p);
        }
        const uint32_t linhas = (uint32_t)(p.y1 - p.y0 + 2), quads = (uint32_t)((p.x1 >> 3) - (p.x0 >> 3) + 1) * (uint32_t)((p.y1 >> 3) - (p.y0 >> 3) + 1);
        // Outra forma no lote já escreve onde esta lê (ou o contrário)?
        const bool cruza = aberto_.formas && !mesmo;
        if (cruza || nest_ >= kEstados || nform_ >= kFormas || nlin_ + linhas > kLinhas || ntmem_ >= kTmems || nno_ + quads > kNos) fechar();
        if (!aberto_.formas) aberto_ = {p.alvo, p.y0, p.y1, p.y0, p.y1, false, 0};
        const Lote antes_desta = aberto_;
        // A profundidade nova não pode cair em cima da cor do lote, nem o contrário.
        aberto_.y0 = std::min(aberto_.y0, p.y0), aberto_.y1 = std::max(aberto_.y1, p.y1);
        if (p.usa_z) {   // só as linhas de quem usa a profundidade: as outras não são da placa (D-423)
            aberto_.z0 = aberto_.usa_z ? std::min(aberto_.z0, p.y0) : p.y0, aberto_.z1 = aberto_.usa_z ? std::max(aberto_.z1, p.y1) : p.y1;
            aberto_.alvo.prof = p.alvo.prof, aberto_.usa_z = true;
        }
        if (aberto_.usa_z && bate(aberto_.cor(), aberto_.prof())) {
            if (aberto_.formas) {   // só acontece se o lote cresceu: fecha o que havia e recomeça com esta
                aberto_ = antes_desta;
                fechar();
                return desenhar(p);
            }
        }
        aberto_.formas++;

        if (!nest_ || versao_est_ != p.versao_estado) std::memcpy(bl(BEstado) + kEstadoRdp * nest_++, p.estado, 4 * kEstadoRdp), versao_est_ = p.versao_estado;
        if (p.usa_tmem && (!ntmem_ || versao_tmem_ != p.versao_tmem)) std::memcpy(bl(BTmem) + 1024 * ntmem_++, p.tmem, 4096), versao_tmem_ = p.versao_tmem;
        const uint32_t f = nform_++;
        int32_t w[kPorForma];
        std::memcpy(w, p.forma, 4 * kFormaRdp);
        w[20] = (int32_t)((nest_ - 1) * kEstadoRdp), w[21] = (int32_t)((ntmem_ ? ntmem_ - 1 : 0) * 1024), w[22] = (int32_t)(nlin_ * kLinhaRdp), w[23] = (p.y1 - p.y0 + 1) | p.x1 << 16;
        std::memcpy(bl(BForma) + kPorForma * f, w, sizeof w);
        std::memcpy(bl(BLinha) + kLinhaRdp * nlin_, p.linhas, (size_t)linhas * 4 * kLinhaRdp);
        nlin_ += linhas;
        uint32_t *nos = bl(BNo), *lis = bl(BLista);
        for (int qy = p.y0 >> 3; qy <= p.y1 >> 3; qy++) {
            int a = 0xFFFF, b = -1;
            for (int y = std::max(qy << 3, p.y0); y <= std::min((qy << 3) + 7, p.y1); y++) {
                const int32_t* l = p.linhas + (y - p.y0) * kLinhaRdp;
                if (l[14] & 1) a = std::min(a, (int)(l[13] & 0xFFFF)), b = std::max(b, (int)(l[13] >> 16 & 0xFFFF));
            }
            for (int qx = a >> 3; qx <= std::min(b, p.x1) >> 3; qx++) {
                const uint32_t q = (uint32_t)qy * kQx + (uint32_t)qx, no = nno_++;
                nos[2 * no] = f, nos[2 * no + 1] = kFim;
                uint32_t& l = quad_[q];
                if (l >= nlista_ || quem_[l] != q) l = nlista_++, quem_[l] = q, lis[4 * l] = (uint32_t)qx | (uint32_t)qy << 16, lis[4 * l + 1] = no;
                else nos[2 * cauda_[l] + 1] = no;
                cauda_[l] = no;
            }
        }
    }
    void antes(uint32_t ini, uint32_t n, bool) override {
        const Faixa f{ini, ini + n};
        if (aberto_.formas && aberto_.toca(f)) fechar();
        if (voo_.formas && voo_.toca(f)) trazer();
    }
    void enviar() override { fechar(); }
    void terminar() override { fechar(), trazer(); }

private:
    struct Faixa { uint32_t ini, fim; };
    static bool bate(Faixa a, Faixa b) { return a.ini < b.fim && b.ini < a.fim; }
    struct Lote {
        AlvoRdp alvo;
        int y0, y1, z0, z1;   // as linhas pintadas e, delas, as que usam a profundidade
        bool usa_z;
        uint32_t formas;
        Faixa cor() const { return {alvo.cor + alvo.bytes((uint32_t)y0 * alvo.larg), alvo.cor + alvo.bytes((uint32_t)(y1 + 1) * alvo.larg)}; }
        Faixa prof() const { return {alvo.prof + 2 * ini_z(), alvo.prof + 2 * fim_z()}; }
        bool toca(Faixa f) const { return bate(cor(), f) || (usa_z && bate(prof(), f)); }
        // Pixels do lote que cabem na memória do console.
        uint32_t ini() const { return (uint32_t)y0 * alvo.larg; }
        uint32_t fim() const { return (uint32_t)(y1 + 1) * alvo.larg; }
        uint32_t ini_z() const { return (uint32_t)z0 * alvo.larg; }
        uint32_t fim_z() const { return (uint32_t)(z1 + 1) * alvo.larg; }
    };
    uint32_t* bl(int b) { return p_->bloco(fatia_, b); }

    void fechar() {
        if (!aberto_.formas) return;
        trazer();   // o lote anterior pode ser do mesmo alvo
        const Lote& a = aberto_;
        const uint32_t n0 = a.ini(), n1 = a.fim(), por = a.alvo.bytes(1);
        int32_t *cor = reinterpret_cast<int32_t*>(bl(BCor)), *prof = reinterpret_cast<int32_t*>(bl(BProf));
        for (uint32_t n = n0; n < n1; n++) {
            const uint32_t o = a.alvo.cor + n * por;
            cor[n] = abrir_cor_rdp(m_.ram + o, m_.oculto + (o >> 1), a.alvo.fb);
        }
        if (a.usa_z) for (uint32_t n = a.ini_z(); n < a.fim_z(); n++) {
            const uint32_t o = a.alvo.prof + 2 * n;
            prof[n] = m_.ram[o] << 10 | m_.ram[o + 1] << 2 | (m_.oculto[o >> 1] & 3);
        }
        uint32_t* lis = bl(BLista);
        for (uint32_t k = 0; k < nlista_; k++) lis[4 * k + 2] = a.alvo.larg | (uint32_t)a.alvo.fb << 16 | (uint32_t)a.usa_z << 20, lis[4 * k + 3] = a.alvo.cor / por & 3;
        const uint32_t usadas[kBlocos] = {n1, a.usa_z ? a.fim_z() : 0, nest_ * kEstadoRdp, nform_ * kPorForma, nlin_ * kLinhaRdp, ntmem_ * 1024, nlista_ * 4, nno_ * 2, 8192 + 64};
        if (falhou_ || !p_->enviar(fatia_, nlista_, usadas)) falhou_ = true, refazer(a, fatia_, nform_);
        else voo_ = a, voo_fatia_ = fatia_, voo_formas_ = nform_;
        fatia_ = (fatia_ + 1) % kFatias;
        aberto_ = {};
        nest_ = nform_ = nlin_ = ntmem_ = nlista_ = nno_ = 0;
        lotes++;
    }
    void trazer() {
        if (!voo_.formas) return;
        const Lote a = voo_;
        voo_ = {};
        const uint32_t n0 = a.ini(), n1 = a.fim(), por = a.alvo.bytes(1), voltam[kBlocos] = {n1, a.usa_z ? a.fim_z() : 0};
        if (!p_->esperar(voo_fatia_, voltam)) { falhou_ = true, refazer(a, voo_fatia_, voo_formas_); return; }
        const int32_t *cor = reinterpret_cast<const int32_t*>(p_->bloco(voo_fatia_, BCor)), *prof = reinterpret_cast<const int32_t*>(p_->bloco(voo_fatia_, BProf));
        for (uint32_t n = n0; n < n1; n++) {
            const uint32_t o = a.alvo.cor + n * por;
            if (abrir_cor_rdp(m_.ram + o, m_.oculto + (o >> 1), a.alvo.fb) != cor[n]) fechar_cor_rdp(m_.ram + o, m_.oculto + (o >> 1), a.alvo.fb, (uint32_t)cor[n], o & 1);
        }
        if (a.usa_z) for (uint32_t n = a.ini_z(); n < a.fim_z(); n++) {
            const uint32_t o = a.alvo.prof + 2 * n;
            m_.ram[o] = (uint8_t)(prof[n] >> 10), m_.ram[o + 1] = (uint8_t)(prof[n] >> 2), m_.oculto[o >> 1] = prof[n] & 3;
        }
    }

    // A placa falhou com o lote no caminho (D-423): nada dele chegou à memória do console, e as formas ainda estão nos blocos.
    void refazer(const Lote& a, int fatia, uint32_t formas) {
        const auto pal = [&](int b, int32_t o) { return reinterpret_cast<const int32_t*>(p_->bloco(fatia, b)) + o; };
        for (uint32_t k = 0; k < formas; k++) {
            int32_t w[kPorForma];
            std::memcpy(w, pal(BForma, (int32_t)(k * kPorForma)), sizeof w);
            const int32_t* est = pal(BEstado, w[20]);
            const int y0 = w[1];
            sw_->desenhar({est, w, pal(BLinha, w[22]), reinterpret_cast<const uint16_t*>(pal(BTmem, w[21])), 0, 0, a.alvo, y0, y0 + (w[23] & 0xFFFF) - 1, 0, w[23] >> 16,
                           (est[0] >> 20 & 3) < 2 && (est[1] & 0x30), true, 0, 0});
        }
    }

    MemoriaRdp m_;
    std::unique_ptr<g3d::Computo> p_;
    std::unique_ptr<DesenhistaRdp> sw_;
    Lote aberto_{}, voo_{};
    int fatia_ = 0, voo_fatia_ = 0;
    std::atomic<bool> falhou_{false};   // o console pergunta da thread dele
    uint32_t voo_formas_ = 0, nest_ = 0, nform_ = 0, nlin_ = 0, ntmem_ = 0, nlista_ = 0, nno_ = 0, versao_est_ = 0, versao_tmem_ = 0;
    std::vector<uint32_t> quad_, quem_ = std::vector<uint32_t>(kQx * kQy), cauda_ = std::vector<uint32_t>(kQx * kQy);
public:
    uint64_t lotes = 0;
};
}  // namespace

int conferir_rdp(DesenhistaRdp& a, MemoriaRdp ma, DesenhistaRdp& b, MemoriaRdp mb, uint32_t semente, uint32_t desenhos) {
    std::mt19937 sorte(semente);
    const auto g = [&] { return (uint32_t)sorte(); };
    const auto R = [&](uint32_t n) { return (uint32_t)(g() % n); };
    a.terminar(), b.terminar();
    for (uint32_t k = 0; k < kRam; k += 4) { const uint32_t v = g(); std::memcpy(ma.ram + k, &v, 4), std::memcpy(mb.ram + k, &v, 4); }
    for (uint32_t k = 0; k < kRam / 2; k++) ma.oculto[k] = mb.oculto[k] = (uint8_t)R(4);
    Rdp r[2];
    r[0].reiniciar(), r[1].reiniciar();
    r[0].memoria(ma), r[0].desenhista(&a), r[1].memoria(mb), r[1].desenhista(&b);
    const auto manda = [&](std::initializer_list<uint32_t> w) { for (Rdp& x : r) x.comando(w.begin()); };
    const uint32_t larg = 64 + 8 * R(33), tam = R(4) ? 2 : 1 + 2 * R(2), z = 0x300000;
    manda({0x3F000000 | tam << 19 | (larg - 1), 0x100000}), manda({0x3E000000, z});
    manda({0x2D000000 | R(32) << 14 | R(32) << 2, (larg * 4 - R(32)) << 12 | (128 * 4 - R(32))});
    for (uint32_t k = 0; k < desenhos; k++) {
        if (!k || !R(3)) {   // textura: um ladrilho de qualquer formato, às vezes lido do que acabou de ser desenhado
            const uint32_t t = 1 + R(3), fmt = R(5), pal = R(16);
            manda({0x3D000000 | t << 19 | (larg - 1), R(6) ? 0x500000 + (R(0x10000) & ~7u) : 0x100000u});
            manda({0x35000000 | fmt << 21 | t << 19 | 8 << 9, 7u << 24});
            if (R(4)) manda({0x34000000, 7u << 24 | (31 << 2) << 12 | 15 << 2});
            else manda({0x33000000, 7u << 24 | (R(1024) + 63) << 12 | (R(2) ? 0x400 : 0)});
            manda({0x35000000 | 256, 6u << 24}), manda({0x3D100000, 0x600000}), manda({0x30000000, 6u << 24 | (255 << 2) << 12});
            for (uint32_t l = 0; l < 3; l++) {
                manda({0x35000000 | R(5) << 21 | R(4) << 19 | 8 << 9 | R(32), l << 24 | pal << 20 | R(4) << 18 | R(7) << 14 | R(16) << 10 | R(4) << 8 | R(7) << 4 | R(16)});
                manda({0x32000000 | R(16) << 12 | R(16), l << 24 | R(256) << 12 | R(128)});
            }
        }
        if (!k || R(2)) {
            const uint32_t ciclo = R(8) ? R(2) : 2 + R(2);
            manda({0x2F000000 | (ciclo >= 2 && tam == 3 ? 3 : ciclo) << 20 | (g() & 0x000FFFF0), g()});
            manda({0x3C000000 | (g() & 0xFFFFFF), g()});
            for (uint32_t c : {0x37u, 0x38u, 0x39u, 0x3Bu}) manda({c << 24, g()});
            manda({0x3A000000 | R(0x2000), g()}), manda({0x2C000000 | R(1u << 22), g()}), manda({0x2A000000 | (g() & 0xFFFFFF), g()}), manda({0x2B000000 | (g() & 0xFFFFFF), g()});
            manda({0x2E000000, g()});
        }
        if (R(3) == 0) {
            const uint32_t x = R(larg * 4), y = R(500), xl = std::min(x + 4 + R(400), 4095u), yl = std::min(y + 4 + R(200), 1023u);
            if (R(4)) manda({(R(4) ? 0x24000000u : 0x25000000u) | xl << 12 | yl, R(3) << 24 | x << 12 | y, g(), R(4096) << 16 | R(4096)});
            else manda({0x36000000 | xl << 12 | yl, x << 12 | y});
            continue;
        }
        uint32_t w[44] = {};
        const bool vira = R(2);
        const uint32_t yh = R(400), ym = yh + R(80), yl = ym + R(80);
        const auto inc = [&] { return (uint32_t)((int32_t)R(0x20000) - 0x10000) << 2; };
        w[0] = 0x0F000000 | (uint32_t)vira << 23 | R(8) << 19 | R(3) << 16 | yl, w[1] = ym << 16 | yh;
        const uint32_t xm = R(larg << 16), lado = (8 + R(60)) << 16, xo = vira ? xm + lado : xm - lado;
        w[4] = xm & 0x0FFFFFFF, w[5] = inc() & ~7u, w[6] = xm & 0x0FFFFFFF, w[7] = inc() & ~7u, w[2] = xo & 0x0FFFFFFF, w[3] = inc() & ~7u;
        for (int n = 8; n < 40; n++) w[n] = g();
        for (int n : {10, 11, 14, 15, 26, 27, 30, 31}) w[n] = n & 4 ? g() : (R(64) - 32) << 16 | ((R(64) - 32) & 0xFFFF);   // passos pequenos na parte inteira
        w[25] = R(4) ? (0x1000 + R(0x6000)) << 16 : g();
        w[40] = R(0x7FFF0000), w[41] = (uint32_t)((int32_t)R(0x1000000) - 0x800000), w[42] = (uint32_t)((int32_t)R(0x1000000) - 0x800000), w[43] = w[42];
        for (Rdp& x : r) x.comando(w);
        if (!R(20)) manda({0x3E000000, z + (R(3) << 16)});
    }
    a.terminar(), b.terminar();
    int ruins = 0;
    for (uint32_t k = 0; k < kRam; k++) ruins += ma.ram[k] != mb.ram[k];
    if (tam == 2) for (uint32_t k = 0; k < kRam / 2; k++) ruins += (ma.oculto[k] ^ mb.oculto[k]) & 3 ? 1 : 0;
    return ruins;
}

std::unique_ptr<DesenhistaRdp> rdp_gpu(MemoriaRdp m) {
    const auto novo = [](MemoriaRdp onde) -> std::unique_ptr<DesenhistaRdp> {
        auto p = g3d::abrir_computo(descricao());
        return p ? std::make_unique<PorLote>(onde, std::move(p)) : nullptr;
    };
#ifdef __SWITCH__
    // Uma vez por abertura do app: a placa deste aparelho tem de dar o mesmo que o processador, senão não é usada.
    static int conferida = -1;
    if (conferida < 0) {
        std::vector<uint8_t> ram[2] = {std::vector<uint8_t>(kRam), std::vector<uint8_t>(kRam)}, oc[2] = {std::vector<uint8_t>(kRam / 2), std::vector<uint8_t>(kRam / 2)};
        const MemoriaRdp ma{ram[0].data(), oc[0].data()}, mb{ram[1].data(), oc[1].data()};
        auto a = novo(ma), b = rdp_software(mb);
        if (!a) return nullptr;
        conferida = 1;
        for (uint32_t k = 1; k <= 3; k++) conferida &= conferir_rdp(*a, ma, *b, mb, k, 60) == 0 && !a->falhou();
    }
    if (!conferida) return nullptr;
#endif
    return novo(m);
}
}  // namespace rhemu::n64
