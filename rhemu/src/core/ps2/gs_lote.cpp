// RH-Emu — GS na placa de vídeo: os lotes (S6, D-104). Ver gs_gpu.hpp.
#include "gs_gpu.hpp"

#include <array>
#include <random>
#include <unordered_map>

#include "rhemu/libretro_core.hpp"

namespace rhemu::ps2 {
std::unique_ptr<Desenhista> (*fabrica_gs_de_teste)() = nullptr;
namespace {

constexpr uint32_t kFim = ~0u, kQx = 128, kQy = 256, kMaxAlvos = 32;   // quadrados de 16×8 num plano de 2048×2048
bool e16(uint32_t psm) { return bits_gs(psm) == 16; }
uint32_t classe(uint32_t psm) { return e16(psm) ? psm : psm & 0x30; }     // 32 e 24 bits dividem os endereços

class PorLote final : public Desenhista {
public:
    explicit PorLote(std::unique_ptr<PlacaGs> p) : p_(std::move(p)), m_(kVram + 80), pals_(kGuardadas * 256) {
        for (auto& s : suja_) s = true;
        abrir_lote();
    }
    const char* nome() const override { return p_->nome(); }
    bool falhou() const override { return falhou_; }
    bool pela_placa() const override { return true; }

    void primitiva(const EstadoGs& e, const VerticeGs* v, int tipo) override {
        PrimGs p;
        if (!preparar_gs(e, v, tipo, p)) return;
        if (!cabe(e, p)) return pelo_processador(e, v, tipo);
        const bool usa_z = !e.zmsk || ((e.test_lo >> 16 & 1) && (e.test_lo >> 17 & 3) >= 2);
        const bool mesmo = tem_ult_ && ult_ == e;
        // Páginas novas para este lote? Compara a caixa com a que este estado já marcou.
        if (!mesmo || p.x0 < cx0_ || p.y0 < cy0_ || p.x1 > cx1_ || p.y1 > cy1_ || (realimenta_ && tipo == 6)) {
            if (!mesmo) cx0_ = p.x0, cy0_ = p.y0, cx1_ = p.x1, cy1_ = p.y1;
            else cx0_ = std::min(cx0_, p.x0), cy0_ = std::min(cy0_, p.y0), cx1_ = std::max(cx1_, p.x1), cy1_ = std::max(cy1_, p.y1);
            marcar(e, usa_z);
        }
        const uint32_t quads = (uint32_t)(((p.x1 >> 4) - (p.x0 >> 4) + 1) * ((p.y1 >> 3) - (p.y0 >> 3) + 1));
        if (nprim_ >= kMaxPrimsGs || nest_ >= kMaxEstadosGs || nlista_ + quads > kMaxListaGs || nnos_ + quads > kMaxNosGs || npal_ >= kMaxPaletasGs) {
            fechar();
            marcar(e, usa_z);
        }
        if (!est_posto_ || !mesmo) por_estado(e), ult_ = e, tem_ult_ = true, est_posto_ = true;
        p.estado = (int32_t)nest_ - 1;
        const uint32_t np = nprim_++;
        std::memcpy(prims_ + 46 * np, &p, sizeof p);
        Alvo& a = alvos_[alvo_];
        const uint32_t bits = bits_gs(e.fpsm);
        const bool cobre = tipo == 6 && !(e.prim & 64) && !(e.test_lo & 1) && !(e.test_lo >> 14 & 1) && !((e.test_lo >> 16 & 1) && (e.test_lo >> 17 & 3) != 1) && !e.fbmsk &&
                           bits != 24 && (!a.tem_z || (!e.zmsk && bits_gs(e.zpsm) != 24));
        uint32_t *const nos = nos_, *const lista = lista_;
        const int32_t qx0 = p.x0 >> 4, qx1 = p.x1 >> 4;
        for (int32_t qy = p.y0 >> 3; qy <= p.y1 >> 3; qy++) {
            const int32_t ty0 = std::max(qy << 3, p.y0), ty1 = std::min((qy << 3) + 7, p.y1);
            int32_t ini = qx0, fim = qx1;
            if (tipo == 3) {
                // Cada lado do triângulo deixa de fora um começo ou um fim da linha de quadrados: os que tocam nele são vizinhos (D-445).
                int32_t c[3];
                for (int k = 0; k < 3; k++) c[k] = p.b[k] * (p.b[k] > 0 ? ty1 : ty0) + p.c[k];
                const auto fora = [&](int32_t qx) {
                    const int32_t tx0 = std::max(qx << 4, p.x0), tx1 = std::min((qx << 4) + 15, p.x1);
                    return ((p.a[0] * (p.a[0] > 0 ? tx1 : tx0) + c[0]) | (p.a[1] * (p.a[1] > 0 ? tx1 : tx0) + c[1]) | (p.a[2] * (p.a[2] > 0 ? tx1 : tx0) + c[2])) < 0;
                };
                while (ini <= fim && fora(ini)) ini++;
                while (fim > ini && fora(fim)) fim--;
            }
            for (int32_t qx = ini; qx <= fim; qx++) {
                const uint32_t q = (uint32_t)qy * kQx + (uint32_t)qx, no = nnos_++;
                nos[2 * no] = np, nos[2 * no + 1] = kFim;
                uint32_t& l = a.onde[q];
                if (l < a.primeiro || l >= nlista_ || quem_[l] != (alvo_ << 16 | q)) {
                    l = nlista_++;
                    quem_[l] = alvo_ << 16 | q;
                    uint32_t* i = lista + 8 * l;
                    i[0] = (uint32_t)qx | (uint32_t)qy << 16, i[1] = no, i[2] = 0;
                } else if (cobre && qx << 4 >= p.x0 && (qx << 4) + 15 <= p.x1 && qy << 3 >= p.y0 && (qy << 3) + 7 <= p.y1) {
                    lista[8 * l + 1] = no;   // tampa tudo o que veio antes neste quadrado
                } else {
                    nos[2 * cauda_[l] + 1] = no;
                }
                cauda_[l] = no;
            }
        }
        pixels += (uint64_t)(p.x1 - p.x0 + 1) * (uint64_t)(p.y1 - p.y0 + 1) / (tipo == 3 ? 2 : 1);
    }
    uint32_t paleta(const uint32_t* c) override {
        uint64_t h = 1469598103934665603ull;
        for (int k = 0; k < 256; k++) h = (h ^ c[k]) * 1099511628211ull;
        const auto i = achar_.find(h);
        if (i != achar_.end() && !std::memcmp(&pals_[i->second * 256], c, 1024)) return i->second;
        const uint32_t id = prox_pal_++ % kGuardadas;
        if (hash_[id]) achar_.erase(hash_[id]);
        std::memcpy(&pals_[id * 256], c, 1024);
        achar_[h] = id, hash_[id] = h, no_lote_[id] = kFim;
        tem_ult_ = false;   // o mesmo número pode ser outra tabela
        return id;
    }
    uint8_t* para_cpu(bool escreve, uint32_t ini, uint32_t n) override {
        if (!n) return m_.data();
        const uint32_t p0 = ini >> 13, np = std::min(kPaginasGs, ((ini & 8191) + n + 8191) >> 13);
        bool volta = false, fecha = false;
        for (uint32_t k = 0; k < np; k++) {
            const uint32_t q = (p0 + k) & (kPaginasGs - 1);
            volta |= na_placa_[q] || dono_[q], fecha |= dono_[q] || (escreve && lida_[q]);
        }
        if (volta || fecha) fechar();
        if (volta) {
            // D-445: só até o lote que mexeu nestas páginas. A tela que o jogo mostra é a do quadro passado, já pronta: ler essa não
            // pode esperar pelo que acabou de ir para a placa. Os lotes acabam na ordem em que foram mandados.
            uint32_t idade = kFatiasGs;
            for (uint32_t k = 0; k < np; k++) if (const uint32_t q = (p0 + k) & (kPaginasGs - 1); na_placa_[q]) idade = std::min(idade, lotes_ - lote_[q]);
            for (uint32_t i = kFatiasGs - 1; i >= idade; i--) if (lotes_ >= i) falhou_ |= !p_->esperar((int)((lotes_ - i) % kFatiasGs));
            esperas++;
            for (uint32_t k = 0; k < np;) {
                const uint32_t q = (p0 + k) & (kPaginasGs - 1);
                uint32_t n = 0;
                while (k + n < np && q + n < kPaginasGs && na_placa_[q + n]) na_placa_[q + n++] = false;
                if (n) falhou_ |= !p_->trazer(m_.data() + (q << 13), q << 13, n << 13);
                k += std::max(n, 1u);
            }
        }
        if (escreve) for (uint32_t k = 0; k < np; k++) suja_[(p0 + k) & (kPaginasGs - 1)] = true;
        return m_.data();
    }
    void fim_do_quadro() override { fechar(); }

private:
    static constexpr uint32_t kGuardadas = 1024;
    struct Alvo {
        uint32_t fbp, fbw, fpsm, zbp, zpsm;
        bool tem_z;
        uint32_t primeiro;
        std::vector<uint32_t> onde;
    };
    static bool psm_certo(uint32_t p) {
        switch (p) {
            case PSMCT32: case PSMCT24: case PSMCT16: case PSMCT16S: case PSMT8: case PSMT4: case PSMT8H: case PSMT4HL: case PSMT4HH:
            case PSMZ32: case PSMZ24: case PSMZ16: case PSMZ16S: return true;
            default: return false;
        }
    }
    // D-371: tudo o que o sombreador usa como endereço ou tamanho tem de estar dentro do que ele conhece.
    static bool cabe(const EstadoGs& e, const PrimGs& p) {
        return e.fbw >= 1 && e.fbw <= 63 && e.fbp <= 0x3FFF && e.zbp <= 0x3FFF && psm_certo(e.fpsm) && ((e.zmsk && !(e.test_lo >> 18 & 1)) || psm_certo(e.zpsm)) && e.paleta < kGuardadas &&
               (!(e.prim & 16) || psm_certo(e.tex0_lo >> 20 & 63)) && p.x0 >= 0 && p.y0 >= 0 && p.x0 <= p.x1 && p.y0 <= p.y1 && p.x1 < 2048 && p.y1 < 2048;
    }
    // O que não couber é desenhado pelo processador na mesma memória, e a placa segue do resultado.
    void pelo_processador(const EstadoGs& e, const VerticeGs* v, int tipo) {
        if (!sw_) {
            sw_ = desenhista_software();
            char t[160];
            std::snprintf(t, sizeof t, "GS: um desenho foi pelo processador (alvo 0x%x, largura %u, formato 0x%x; Z 0x%x; textura 0x%x)", e.fbp, e.fbw, e.fpsm, e.zpsm, e.tex0_lo >> 20 & 63);
            registrar(2, t);
        }
        uint8_t* m = para_cpu(true, 0, kVram);
        std::memcpy(sw_->para_cpu(true, 0, kVram), m, kVram);
        EstadoGs c = e;
        c.paleta = sw_->paleta(&pals_[(e.paleta % kGuardadas) * 256]);
        sw_->primitiva(c, v, tipo);
        std::memcpy(m, sw_->para_cpu(false, 0, kVram), kVram);
        tem_ult_ = false;
    }
    uint32_t* bl(BlocoGs b) { return p_->bloco(fatia_, b); }

    void abrir_lote() {
        falhou_ |= !p_->esperar(fatia_);
        nos_ = bl(BgNos), lista_ = bl(BgLista), prims_ = bl(BgPrims);
        nest_ = nprim_ = nnos_ = npal_ = 0, nlista_ = kPaginasGs;   // o começo da lista é das cópias de páginas
        nalvos_ = alvo_ = 0, tem_ult_ = est_posto_ = realimenta_ = false;
        dono_.fill(0), lida_.fill(false), no_lote_.fill(kFim);
    }
    void fechar() {
        if (nlista_ == kPaginasGs || !lote_certo()) return abrir_lote();   // nada a desenhar, ou o que a placa não pode receber
        uint32_t copias = 0;
        uint32_t *l = bl(BgLista), *pg = bl(BgPaginas);
        for (uint32_t q = 0; q < kPaginasGs; q++) {
            if (!suja_[q]) continue;
            // Só as que o lote usa: as outras esperam a vez delas.
            if (!dono_[q] && !lida_[q]) continue;
            std::memcpy(pg + 2048 * copias, m_.data() + (q << 13), 8192);
            uint32_t* i = l + 8 * copias;
            i[0] = q, i[1] = copias++, i[2] = 1;
            suja_[q] = false;
        }
        for (uint32_t k = kPaginasGs; k < nlista_; k++) {
            const Alvo& a = alvos_[quem_[k] >> 16];
            uint32_t* i = l + 8 * k;
            i[3] = a.fbp, i[4] = a.fbw, i[5] = a.fpsm, i[6] = a.zbp, i[7] = a.zpsm | (uint32_t)a.tem_z << 8;
        }
        const uint32_t usadas[kBlocosGs] = {0, 36 * nest_, 46 * nprim_, 8 * nlista_, 2 * nnos_, 256 * npal_, 2048 * copias};
        falhou_ |= !p_->enviar(fatia_, copias, kPaginasGs, nlista_ - kPaginasGs, usadas);
        for (uint32_t q = 0; q < kPaginasGs; q++) if (dono_[q]) na_placa_[q] = true, lote_[q] = lotes_;
        envios++;
        fatia_ = (int)(++lotes_ % kFatiasGs);
        abrir_lote();
    }
    // D-562: a última porta antes da placa. cabe() já olha cada primitiva; aqui, o lote inteiro: passou do tamanho de um bloco ou
    // tem alvo fora da memória do GS, ele não é mandado e vira uma linha no log. Só olha o que está do lado do processador: a
    // memória dos blocos não passa pelo cache no Switch, e ler dela custaria mais que desenhar.
    bool lote_certo() {
        const char* o = nullptr;
        uint32_t onde = 0;
        if (nest_ > kMaxEstadosGs || nprim_ > kMaxPrimsGs || nlista_ > kMaxListaGs || nnos_ > kMaxNosGs || npal_ > kMaxPaletasGs) o = "um bloco passou do tamanho";
        else if (!nest_ || !nprim_ || !nnos_) o = "quadrados sem primitiva";
        for (uint32_t k = 0; k < nalvos_ && !o; k++)
            if (const Alvo& a = alvos_[k]; a.fbp > 0x3FFF || a.fbw < 1 || a.fbw > 63 || (a.tem_z && a.zbp > 0x3FFF)) o = "alvo fora da memória do GS", onde = k;
        for (uint32_t k = kPaginasGs; k < nlista_ && !o; k++)
            if (quem_[k] >> 16 >= nalvos_ || (quem_[k] & 0xFFFF) >= kQx * kQy || cauda_[k] >= nnos_) o = "quadrado fora do alvo", onde = k - kPaginasGs;
        if (!o) return true;
        if (descartados_++ < 8) {
            char t[200];
            std::snprintf(t, sizeof t, "GS: lote %u descartado, não foi para a placa: %s (item %u; %u estados, %u primitivas, %u quadrados, %u nós)", lotes_ + 1, o, onde, nest_, nprim_, nlista_ - kPaginasGs, nnos_);
            registrar(kRegistroJa, t);
        }
        return false;
    }
    void por_estado(const EstadoGs& e) {
        EstadoGs c = e;
        uint32_t& s = no_lote_[e.paleta];
        if ((e.prim & 16) && bits_gs(e.tex0_lo >> 20 & 63) <= 8) {
            if (s == kFim) s = npal_++, std::memcpy(bl(BgPaletas) + 256 * s, &pals_[e.paleta * 256], 1024);
            c.paleta = s;
        }
        std::memcpy(bl(BgEstados) + 36 * nest_++, &c, sizeof c);
    }
    template <class F>
    static void paginas(uint32_t psm, uint32_t bp, uint32_t bw, int x0, int y0, int x1, int y1, F f) {
        const uint32_t b = bits_gs(psm), lx = psm == PSMT8 || psm == PSMT4 ? 7 : 6, ly = psm == PSMT4 ? 7 : psm == PSMT8 || b == 16 ? 6 : 5;
        const uint32_t por = lx == 7 ? bw >> 1 : bw, base = bp >> 5, extra = bp & 31 ? 1 : 0;
        for (uint32_t y = (uint32_t)y0 >> ly; y <= (uint32_t)y1 >> ly; y++)
            for (uint32_t x = (uint32_t)x0 >> lx; x <= ((uint32_t)x1 >> lx) + extra; x++) f((base + y * por + x) & (kPaginasGs - 1));
    }
    template <class F>
    static void da_textura(const EstadoGs& e, F f) {
        if (!(e.prim & 16)) return;
        const uint32_t psm = e.tex0_lo >> 20 & 63, tw = std::min(e.tex0_lo >> 26 & 15, 10u), th = std::min(e.tex0_lo >> 30 | (e.tex0_hi & 3) << 2, 10u);
        int x0 = 0, y0 = 0, x1 = (1 << tw) - 1, y1 = (1 << th) - 1;
        if ((e.clamp_lo & 3) == 2) x0 = (int)(e.clamp_lo >> 4 & 1023), x1 = std::max(x0, (int)(e.clamp_lo >> 14 & 1023));
        if ((e.clamp_lo >> 2 & 3) == 2) y0 = (int)((e.clamp_lo >> 24 | e.clamp_hi << 8) & 1023), y1 = std::max(y0, (int)(e.clamp_hi >> 2 & 1023));
        if ((e.clamp_lo & 3) == 3) x1 = 1023;
        if ((e.clamp_lo >> 2 & 3) == 3) y1 = 1023;
        paginas(psm, e.tex0_lo & 0x3FFF, e.tex0_lo >> 14 & 63, x0, y0, x1, y1, f);
        const uint32_t mxl = std::min(e.tex1_lo >> 2 & 7, 6u);
        if ((e.tex1_lo >> 6 & 7) >= 2) for (uint32_t n = 1; n <= mxl; n++) {
            const uint32_t k = (n - 1) % 3, w = (n - 1) / 3 * 2, m0 = e.mip[w], m1 = e.mip[w + 1];
            paginas(psm, k == 0 ? m0 & 0x3FFF : k == 1 ? (m0 >> 20 | m1 << 12) & 0x3FFF : m1 >> 8 & 0x3FFF, k == 0 ? m0 >> 14 & 63 : k == 1 ? m1 >> 2 & 63 : m1 >> 22 & 63,
                    x0 >> n, y0 >> n, x1 >> n, y1 >> n, f);
        }
    }
    bool achar_alvo(const EstadoGs& e, bool usa_z) {
        const uint32_t fc = classe(e.fpsm), zc = classe(e.zpsm);
        for (uint32_t k = 0; k < nalvos_; k++) {
            Alvo& a = alvos_[k];
            if (a.fbp != e.fbp || a.fbw != e.fbw || classe(a.fpsm) != fc) continue;
            if (usa_z && a.tem_z && (a.zbp != e.zbp || classe(a.zpsm) != zc)) continue;
            if (usa_z && !a.tem_z) a.tem_z = true, a.zbp = e.zbp, a.zpsm = e.zpsm;
            alvo_ = k;
            return true;
        }
        if (nalvos_ >= kMaxAlvos) return false;
        if (alvos_.size() <= nalvos_) alvos_.emplace_back().onde.assign(kQx * kQy, 0);
        Alvo& a = alvos_[nalvos_];
        a.fbp = e.fbp, a.fbw = e.fbw, a.fpsm = e.fpsm, a.zbp = e.zbp, a.zpsm = e.zpsm, a.tem_z = usa_z, a.primeiro = nlista_;
        alvo_ = nalvos_++;
        return true;
    }
    // Anota as páginas que este estado lê e escreve, fechando o lote antes se alguma delas ainda depende dele.
    void marcar(const EstadoGs& e, bool usa_z) {
        for (int volta = 0;; volta++) {
            bool bate = !achar_alvo(e, usa_z);
            const uint32_t eu = alvo_ * 2 + 1;
            const auto cor = [&](uint32_t q) { bate |= lida_[q] || (dono_[q] && dono_[q] != eu); };
            const auto prof = [&](uint32_t q) { bate |= lida_[q] || (dono_[q] && dono_[q] != eu + 1); };
            if (!bate && !volta && nprim_) {
                da_textura(e, [&](uint32_t q) { bate |= dono_[q] != 0; });
                paginas(e.fpsm, e.fbp, e.fbw, cx0_, cy0_, cx1_, cy1_, cor);
                if (usa_z) paginas(e.zpsm, e.zbp, e.fbw, cx0_, cy0_, cx1_, cy1_, prof);
            }
            if (!bate || volta) break;
            fechar();
        }
        const uint16_t eu = (uint16_t)(alvo_ * 2 + 1);
        da_textura(e, [&](uint32_t q) { lida_[q] = true; });
        bool re = false;
        paginas(e.fpsm, e.fbp, e.fbw, cx0_, cy0_, cx1_, cy1_, [&](uint32_t q) { re |= lida_[q], dono_[q] = eu; });
        if (usa_z) paginas(e.zpsm, e.zbp, e.fbw, cx0_, cy0_, cx1_, cy1_, [&](uint32_t q) { re |= lida_[q], dono_[q] = (uint16_t)(eu + 1); });
        realimenta_ = re;
    }

    std::unique_ptr<PlacaGs> p_;
    std::unique_ptr<Desenhista> sw_;
    std::vector<uint8_t> m_;
    std::array<bool, kPaginasGs> na_placa_{}, suja_{}, lida_{};
    std::array<uint16_t, kPaginasGs> dono_{};
    std::vector<uint32_t> pals_;
    std::unordered_map<uint64_t, uint32_t> achar_;
    std::array<uint64_t, kGuardadas> hash_{};
    std::array<uint32_t, kGuardadas> no_lote_{};
    uint32_t prox_pal_ = 0;
    int fatia_ = 0;
    uint32_t descartados_ = 0;
    uint32_t lotes_ = 0;                             // mandados até agora; o lote n usou a fatia n % kFatiasGs
    std::array<uint32_t, kPaginasGs> lote_{};        // o último que mexeu em cada página
    uint32_t *nos_ = nullptr, *lista_ = nullptr, *prims_ = nullptr;   // os blocos da fatia de agora
    uint32_t nest_ = 0, nprim_ = 0, nnos_ = 0, npal_ = 0, nlista_ = 0, nalvos_ = 0, alvo_ = 0;
    std::vector<Alvo> alvos_;
    std::vector<uint32_t> quem_ = std::vector<uint32_t>(kMaxListaGs), cauda_ = std::vector<uint32_t>(kMaxListaGs);
    EstadoGs ult_{};
    bool tem_ult_ = false, est_posto_ = false, realimenta_ = false, falhou_ = false;
    int cx0_ = 0, cy0_ = 0, cx1_ = 0, cy1_ = 0;
};
}  // namespace

std::unique_ptr<Desenhista> desenhista_por_lote(std::unique_ptr<PlacaGs> p) { return std::make_unique<PorLote>(std::move(p)); }

int conferir_gs(Desenhista& a, Desenhista& b, int folga, uint32_t semente, uint32_t desenhos) {
    std::mt19937 g(semente);
    const auto R = [&](uint32_t n) { return (uint32_t)(g() % n); };
    // Memória com um fundo ao acaso, igual nos dois.
    {
        std::vector<uint32_t> f(kVram / 4);
        for (uint32_t& x : f) x = g();
        std::memcpy(a.para_cpu(true, 0, kVram), f.data(), kVram), std::memcpy(b.para_cpu(true, 0, kVram), f.data(), kVram);
    }
    static const uint32_t cores[] = {PSMCT32, PSMCT32, PSMCT24, PSMCT16, PSMCT16S}, profs[] = {PSMZ32, PSMZ24, PSMZ16, PSMZ16S}, texs[] = {PSMCT32, PSMCT24, PSMCT16, PSMCT16S, PSMT8, PSMT4, PSMT8H, PSMT4HL, PSMT4HH};
    const uint32_t fpsm = cores[R(5)], zpsm = profs[R(4)], fbw = 4 + R(7);
    std::vector<uint32_t> pal(256);
    for (uint32_t k = 0; k < desenhos; k++) {
        EstadoGs e{};
        e.fbp = R(6) ? 0 : 0x0E00, e.fbw = fbw, e.fpsm = fpsm, e.fbmsk = R(4) ? 0 : g();
        e.zbp = 0x1C00, e.zpsm = zpsm, e.zmsk = !R(3);
        const int tipo = R(8) == 0 ? (int)R(2) : R(3) ? 3 : 6;
        e.prim = R(256) & 0xF8, e.prim |= R(2) << 8;
        e.test_lo = R(4) ? 0 : R(1u << 16);
        e.test_lo |= 1u << 16 | (R(3) ? 2 + R(2) : 1) << 17;
        e.alpha_lo = R(3) | R(3) << 2 | R(3) << 4 | R(3) << 6, e.fix = R(256), e.pabe = !R(8);
        e.fba = !R(8), e.colclamp = R(4) != 0, e.dthe = !R(3), e.fogcol = g() & 0xFFFFFF, e.dimx_lo = g() & 0x77777777, e.dimx_hi = g() & 0x77777777;
        const uint32_t tw = 3 + R(6), th = 3 + R(6), tpsm = texs[R(9)];
        const uint32_t tbp = R(10) ? 0x2800 + R(0x800) : e.fbp ? 0 : 0x0E00;   // de vez em quando lê o que acabou de ser desenhado
        e.tex0_lo = tbp | std::max(2u, 1u << tw >> 6) << 14 | tpsm << 20 | tw << 26 | th << 30, e.tex0_hi = th >> 2 | R(8) << 2;
        e.tex1_lo = R(2) | (R(3) ? 0 : R(4)) << 2 | R(2) << 5 | R(6) << 6 | R(4) << 19, e.tex1_k = R(4096);
        e.clamp_lo = R(4) | R(4) << 2 | R(1024) << 4 | R(1024) << 14 | R(256) << 24, e.clamp_hi = R(4) | R(1024) << 2;
        e.texa_lo = R(256) | R(2) << 15, e.texa_hi = R(256);
        for (uint32_t& x : e.mip) x = g();
        e.sx0 = (int)R(64), e.sx1 = 128 + (int)R(fbw * 64 - 128), e.sy0 = (int)R(64), e.sy1 = 128 + (int)R(128);
        for (uint32_t& c : pal) c = g();
        const uint32_t pa = a.paleta(pal.data()), pb = b.paleta(pal.data());
        for (uint32_t n = 1 + R(6); n--;) {
            VerticeGs v[3];
            const int cx = (int)R(fbw * 1024), cy = (int)R(4096), raio = 64 << R(6);
            for (VerticeGs& q : v) {
                q.x = cx + (int)R((uint32_t)raio) - raio / 2, q.y = cy + (int)R((uint32_t)raio) - raio / 2;
                q.z = R(4) ? R(1u << 24) : g(), q.rgba = g(), q.fog = R(256), q.uv = R(8192) | R(8192) << 16;
                q.q = 0.25f + (float)R(1000) / 500.f, q.s = (float)R(2000) / 700.f * q.q, q.t = (float)R(2000) / 700.f * q.q;
            }
            if (R(4)) v[1].z = v[2].z = v[0].z;
            e.paleta = pa, a.primitiva(e, v, tipo);
            e.paleta = pb, b.primitiva(e, v, tipo);
        }
    }
    const uint8_t *x = a.para_cpu(false, 0, kVram), *y = b.para_cpu(false, 0, kVram);
    const bool c16 = bits_gs(fpsm) == 16, z16 = bits_gs(zpsm) == 16;
    uint64_t ruins = 0, vistos = 0;
    for (uint32_t o = 0; o < 0x280000; o += 4) {
        uint32_t p, q;
        std::memcpy(&p, x + o, 4), std::memcpy(&q, y + o, 4);
        vistos++;
        if (p == q) continue;
        bool ruim = false;
        const bool prof = o >= 0x1C0000;
        if (prof) ruim = z16 ? std::abs((int)(p & 0xFFFF) - (int)(q & 0xFFFF)) > 1 || std::abs((int)(p >> 16) - (int)(q >> 16)) > 1 : (p > q ? p - q : q - p) > 256;
        else if (c16) for (uint32_t h : {0u, 16u}) { const uint32_t p2 = abrir16_gs(p >> h), q2 = abrir16_gs(q >> h); for (int s = 0; s < 32; s += 8) ruim |= std::abs((int)(p2 >> s & 255) - (int)(q2 >> s & 255)) > folga + 8; }
        else for (int s = 0; s < 32; s += 8) ruim |= std::abs((int)(p >> s & 255) - (int)(q >> s & 255)) > folga;
        ruins += ruim;
    }
    return (int)(ruins * 1000 / vistos);
}
}  // namespace rhemu::ps2
