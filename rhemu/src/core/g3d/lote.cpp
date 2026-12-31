#include "lote.hpp"

#include <cstring>

namespace rhemu::g3d {

namespace {

class PorLote final : public Desenhista {
public:
    explicit PorLote(std::unique_ptr<Aparelho> a) : ap_(std::move(a)), nome_(ap_->nome()) {
        for (int k = 0; k < kNumBlocos; k++) b_[k] = ap_->bloco((Bloco)k);
        tri_.reserve(kMaxTri);
    }
    const char* nome() const override { return nome_.c_str(); }
    void alvo(const Alvo& a) override {
        if (a == alvo_) return;
        fechar();
        alvo_ = a;
        if (reserva_) reserva_->alvo(a);
    }
    void desenhar(const Estado& e, const Textura& t, Prim p, const Vertice* v, uint32_t n) override {
        if (!alvo_.cor || !alvo_.passo) return;
        if (reserva_) return pela_reserva(e, t, p, v, n);
        const bool tex = e.textura && t.px && !e.limpar;
        est_ = -1;
        const auto fn = [&](const Tri& r) { juntar(e, t, tex, r); };
        const int L = (int)alvo_.passo, A = (int)std::min<uint32_t>(alvo_.linhas, kMaxLinha);
        if (p == Prim::Triangulos) {
            Tri r{};
            for (uint32_t i = 0; i + 2 < n; i += 3)
                if (preparar(e, tex, L, A, v[i], v[i + 1], v[i + 2], r)) {
                    triangulos++;
                    pixels += (uint64_t)std::abs((v[i + 1].x - v[i].x) * (v[i + 2].y - v[i].y) - (v[i + 1].y - v[i].y) * (v[i + 2].x - v[i].x)) / 2;
                    fn(r);
                }
        } else if (p == Prim::Linhas) {
            for (uint32_t i = 0; i + 1 < n; i += 2) preparar_linha(e, tex, L, A, v[i], v[i + 1], fn);
        } else {
            for (uint32_t i = 0; i < n; i++) preparar_ponto(e, tex, L, A, v[i], fn);
        }
    }
    // D-400: o lote vai para a placa e fica lá; quem espera por ele é terminar() ou o envio do lote seguinte. A memória do console
    // continua como antes do lote até a espera: se a placa falhar no caminho, o lote sai inteiro pelo processador.
    void fechar() override {
        if (tri_.empty()) return;
        receber();
        if (reserva_) return perdido();
        const uint32_t grupos = separar();
        copiar(alvo_, quanto_, true);
        std::memcpy(b_[BlTriangulos], tri_.data(), tri_.size() * sizeof(Tri));
        int32_t c[16] = {};
        c[0] = kMaxLinha, c[1] = alvo_.formato, c[2] = alvo_.z ? (int32_t)alvo_.passo_z : 0, c[3] = alvo_.z ? (int32_t)std::min<uint32_t>(alvo_.linhas_z, kMaxLinha) : 0;
        std::memcpy(b_[BlEstados], c, sizeof c);
        std::memcpy(b_[BlEstados] + 16, estados_.data(), estados_.size() * 4);
        const uint32_t usadas[kNumBlocos] = {16 + (uint32_t)estados_.size(), 52 * (uint32_t)tri_.size(), 4 * kQuadrados + (uint32_t)refs_.size(), n_tex_,
                                             kMaxLinha * (uint32_t)(quanto_.y1 + 1), kMaxLinha * (uint32_t)(quanto_.y1 + 1)};
        const bool ok = ap_->enviar(grupos, usadas);
        std::copy(std::begin(usadas), std::end(usadas), voo_.usadas);
        voo_.alvo = alvo_, voo_.quanto = quanto_, voo_.tri.swap(tri_), voo_.estados.swap(estados_);
        voando_ = true;
        esvaziar();
        if (!ok) refazer();
    }
    void terminar() override { fechar(), receber(); }
    bool adia() const override { return true; }

private:
    std::unique_ptr<Aparelho> ap_;
    std::string nome_;
    std::unique_ptr<Desenhista> reserva_;
    uint32_t* b_[kNumBlocos] = {};
    Alvo alvo_;
    std::vector<Tri> tri_;
    struct Ref { uint32_t quadrado, tri; };
    std::vector<Ref> refs_;
    std::vector<uint32_t> conta_ = std::vector<uint32_t>(kQuadrados);
    std::vector<uint32_t> estados_;                   // kPalavrasEstado para cada um; vão para a placa no envio
    uint32_t n_tex_ = 0;
    int est_ = -1;                                    // estado do desenho de agora, se já foi escrito
    struct Quanto {                                   // o pedaço do alvo que o lote toca
        int x0 = kMaxLinha, y0 = kMaxLinha, x1 = -1, y1 = -1;
        bool le_z = false, grava_z = false;           // o lote usa a profundidade? Ela pode estar na memória da cor
    } quanto_;
    struct { Alvo alvo; Quanto quanto; std::vector<Tri> tri; std::vector<uint32_t> estados; uint32_t usadas[kNumBlocos]; } voo_;
    bool voando_ = false;                             // voo_ está na placa
    struct Guardada { uint32_t versao, larg, alt, ini; };
    std::unordered_map<uint32_t, Guardada> tex_;      // texturas que já estão na memória da placa

    void pela_reserva(const Estado& e, const Textura& t, Prim p, const Vertice* v, uint32_t n) {
        const uint64_t a = reserva_->pixels, b = reserva_->triangulos;
        reserva_->desenhar(e, t, p, v, n);
        pixels += reserva_->pixels - a, triangulos += reserva_->triangulos - b;
    }
    void esvaziar() { tri_.clear(), refs_.clear(), estados_.clear(), est_ = -1, quanto_ = {}; }
    void receber() {
        if (!voando_) return;
        if (!ap_->esperar(voo_.usadas)) return refazer();
        voando_ = false;
        copiar(voo_.alvo, voo_.quanto, false);
    }
    // A placa falhou com o lote no caminho: ele e tudo o que vier depois saem pelo processador.
    void refazer() {
        voando_ = false;
        pintar_lote(voo_.alvo, voo_.tri, voo_.estados.data(), b_[BlTexels]);
        reserva_ = criar_software();
        reserva_->alvo(alvo_);
        nome_ += " (falhou: seguindo pelo processador)";
    }
    void perdido() {   // o que se juntava quando a placa falhou
        pintar_lote(alvo_, tri_, estados_.data(), b_[BlTexels]);
        esvaziar();
    }
    uint32_t por_textura(const Textura& t) {
        const uint32_t n = t.larg * t.alt;
        if (auto i = tex_.find(t.id); t.id && i != tex_.end() && i->second.versao == t.versao && i->second.larg == t.larg && i->second.alt == t.alt) return i->second.ini;
        if (n_tex_ + n > kMaxTexels) {
            terminar();
            tex_.clear(), n_tex_ = 0;
        }
        const uint32_t ini = n_tex_;
        std::memcpy(b_[BlTexels] + ini, t.px, (size_t)n * 4);
        n_tex_ += n;
        if (t.id) tex_[t.id] = {t.versao, t.larg, t.alt, ini};
        return ini;
    }
    // Um triângulo já preparado, quando a placa falhou no meio de um desenho.
    void na_reserva(const Estado& e, const Textura& t, bool tex, const Tri& r) {
        std::vector<uint32_t> s(kPalavrasEstado);
        std::memcpy(s.data(), &e, sizeof e);
        s[57] = t.larg, s[58] = t.alt, s[59] = tex;
        std::vector<Tri> um(1, r);
        um[0].estado = 0;
        pintar_lote(alvo_, um, s.data(), t.px);
    }
    void juntar(const Estado& e, const Textura& t, bool tex, Tri r) {
        const uint32_t cabe = (uint32_t)((r.x1 / 8 - r.x0 / 8 + 1) * (r.y1 / 8 - r.y0 / 8 + 1));
        if (tri_.size() == kMaxTri || refs_.size() + cabe > kMaxRefs || (est_ < 0 && estados_.size() == kPalavrasEstado * kMaxEstados)) fechar();
        if (reserva_) return na_reserva(e, t, tex, r);
        if (est_ < 0) {
            const uint32_t ini = tex ? por_textura(t) : 0;  // pode esvaziar o lote
            if (reserva_) return na_reserva(e, t, tex, r);
            est_ = (int)(estados_.size() / kPalavrasEstado);
            estados_.resize(estados_.size() + kPalavrasEstado);
            uint32_t* s = &estados_[kPalavrasEstado * (uint32_t)est_];
            std::memcpy(s, &e, sizeof e);
            s[56] = ini, s[57] = t.larg, s[58] = t.alt, s[59] = tex;
            const bool g = e.limpar ? e.limpa_z : e.grava_z;
            quanto_.grava_z |= g, quanto_.le_z |= g || (!e.limpar && e.testa_z != 1);
        }
        r.estado = est_;
        const uint32_t k = (uint32_t)tri_.size();
        bool algum = false;
        // Só os quadrados que o triângulo toca: o canto mais favorável de cada aresta tem de estar dentro.
        for (int qy = r.y0 / 8; qy <= r.y1 / 8; qy++)
            for (int qx = r.x0 / 8; qx <= r.x1 / 8; qx++) {
                bool toca = true;
                for (int i = 0; i < 3 && toca; i++) {
                    const int px = std::clamp(r.dx[i] > 0 ? 8 * qx + 7 : 8 * qx, r.x0, r.x1) - r.x0, py = std::clamp(r.dy[i] > 0 ? 8 * qy + 7 : 8 * qy, r.y0, r.y1) - r.y0;
                    toca = r.w[i] + r.dx[i] * px + r.dy[i] * py >= 0;
                }
                if (toca) refs_.push_back({(uint32_t)(qy * (kMaxLinha / 8) + qx), k}), algum = true;
            }
        if (!algum) return;
        tri_.push_back(r);
        Quanto& q = quanto_;
        q.x0 = std::min(q.x0, r.x0), q.y0 = std::min(q.y0, r.y0), q.x1 = std::max(q.x1, r.x1), q.y1 = std::max(q.y1, r.y1);
    }
    // Lista de triângulos de cada quadrado, na ordem do desenho. Devolve quantos quadrados têm algum.
    uint32_t separar() {
        std::fill(conta_.begin(), conta_.end(), 0u);
        for (const Ref& r : refs_) conta_[r.quadrado]++;
        uint32_t* q = b_[BlQuadrados];
        uint32_t grupos = 0, pos = 4 * kQuadrados;
        for (uint32_t k = 0; k < kQuadrados; k++) {
            const uint32_t n = conta_[k];
            if (!n) continue;
            const uint32_t g[4] = {k % (kMaxLinha / 8) | k / (kMaxLinha / 8) << 16, pos, n, 0};
            std::memcpy(q + 4 * grupos++, g, sizeof g);
            conta_[k] = pos, pos += n;
        }
        for (const Ref& r : refs_) q[conta_[r.quadrado]++] = r.tri;
        return grupos;
    }
    // O pedaço do alvo que o lote toca, entre a memória do console e a da placa (sempre RGBA8888 e 32 bits por pixel).
    void copiar(const Alvo& a, const Quanto& t, bool ida) {
        for (int y = t.y0; y <= t.y1; y++) {
            uint32_t* c = b_[BlCor] + y * kMaxLinha + t.x0;
            const size_t n = (size_t)(t.x1 - t.x0 + 1);
            uint8_t* m = a.cor + ((size_t)y * a.passo + (size_t)t.x0) * (a.formato == F8888 ? 4 : 2);
            uint16_t* m16 = reinterpret_cast<uint16_t*>(m);
            const auto todos = [&](auto abre, auto fecha) {
                if (ida) for (size_t i = 0; i < n; i++) c[i] = abre(m16[i]);
                else for (size_t i = 0; i < n; i++) m16[i] = fecha(c[i]);
            };
            switch (a.formato) {
                case F565: todos(abrir565, fechar565); break;
                case F5551: todos(abrir5551, fechar5551); break;
                case F4444: todos(abrir4444, fechar4444); break;
                default: ida ? std::memcpy(c, m, 4 * n) : std::memcpy(m, c, 4 * n);
            }
            if (!a.z || (uint32_t)y >= a.linhas_z || !(ida ? t.le_z : t.grava_z)) continue;
            uint32_t* f = b_[BlFundo] + y * kMaxLinha + t.x0;
            uint16_t* z = a.z + (size_t)y * a.passo_z + (size_t)t.x0;
            const size_t nz = std::min<size_t>(n, a.passo_z > (uint32_t)t.x0 ? a.passo_z - (uint32_t)t.x0 : 0);
            if (ida) for (size_t i = 0; i < nz; i++) f[i] = z[i];
            else for (size_t i = 0; i < nz; i++) z[i] = (uint16_t)f[i];
        }
    }
};

}  // namespace

std::unique_ptr<Desenhista> (*fabrica_de_teste)() = nullptr;

int conferir(Desenhista& a, Desenhista& b, int folga, uint32_t semente, uint32_t desenhos) {
    constexpr uint32_t L = 480, A = 272, P = 512;
    uint32_t rs = semente * 2654435761u | 1;
    const auto r = [&](uint32_t n) { rs ^= rs << 13, rs ^= rs >> 17, rs ^= rs << 5; return rs % n; };
    std::vector<uint32_t> tex[4];
    for (int k = 0; k < 4; k++) {
        tex[k].resize((size_t)(8 << k) * (size_t)(8 << k));
        for (uint32_t& x : tex[k]) x = r(3) ? r(0xFFFFFFFF) : r(0xFFFFFF) | 0xFF000000u;
    }
    const int32_t formato = (int32_t)(semente % 4);
    const size_t bpp = formato == F8888 ? 4 : 2;
    std::vector<uint8_t> cor[2] = {std::vector<uint8_t>(P * A * bpp), {}};
    std::vector<uint16_t> z[2] = {std::vector<uint16_t>(P * A), {}};
    for (uint8_t& x : cor[0]) x = (uint8_t)r(256);
    for (uint16_t& x : z[0]) x = (uint16_t)r(65536);
    cor[1] = cor[0], z[1] = z[0];
    Desenhista* d[2] = {&a, &b};
    for (int k = 0; k < 2; k++) d[k]->alvo({cor[k].data(), z[k].data(), P, P, A, A, formato});
    for (uint32_t n = 0; n < desenhos; n++) {
        Estado e;
        const uint32_t kt = r(4);
        e.textura = r(4) != 0, e.func = (int32_t)r(5), e.usa_alfa = (int32_t)r(2), e.dobra = r(5) == 0;
        e.min_linear = (int32_t)r(2), e.mag_linear = (int32_t)r(2), e.borda_s = (int32_t)r(3), e.borda_t = (int32_t)r(3);
        e.tex_larg = e.tex_alt = 8 << kt, e.cor_ambiente = (int32_t)r(0xFFFFFF), e.plano = r(4) == 0;
        if (r(3) == 0) e.testa_alfa = (int32_t)r(8), e.ref_alfa = (int32_t)r(256), e.masc_alfa = r(3) ? 255 : (int32_t)r(256);
        if (r(4) == 0) e.neblina = 1, e.cor_neblina = (int32_t)r(0xFFFFFF);
        if (r(8) == 0) e.testa_cor = (int32_t)r(4), e.ref_cor = (int32_t)r(0xFFFFFF), e.masc_cor = 0x808080;
        e.testa_z = (int32_t)r(8), e.grava_z = (int32_t)r(2);
        if (r(8) == 0) e.z_min = (int32_t)r(20000), e.z_max = 65535 - (int32_t)r(20000);
        if (r(4) == 0) {
            e.estencil = 1, e.est_func = (int32_t)r(8), e.est_ref = (int32_t)r(256), e.est_masc = r(2) ? 255 : (int32_t)r(256);
            e.est_falha = (int32_t)r(6), e.est_zfalha = (int32_t)r(6), e.est_passa = (int32_t)r(6);
        }
        e.alfa_estencil = (int32_t)r(2);
        if (r(10) == 0) e.logica = (int32_t)r(16);
        if (r(2)) e.mistura = 1, e.eq = r(2) ? 0 : (int32_t)r(6), e.fator_s = (int32_t)r(11), e.fator_d = (int32_t)r(11), e.fixo_s = (int32_t)r(0xFFFFFF), e.fixo_d = (int32_t)r(0xFFFFFF);
        if (r(10) == 0) e.protege = (int32_t)r(0xFFFFFFFF);
        if (r(6) == 0) for (int k = 0; k < 4; k++) e.pontilha = 1, e.pont[k] = (int32_t)r(65536);
        e.tes_x1 = (int32_t)L - 1, e.tes_y1 = (int32_t)A - 1;
        if (r(4) == 0) e.tes_x0 = (int32_t)r(200), e.tes_y0 = (int32_t)r(100), e.tes_x1 -= (int32_t)r(200), e.tes_y1 -= (int32_t)r(100);
        if (r(20) == 0) e.limpar = 1, e.limpa_cor = (int32_t)r(2), e.limpa_alfa = (int32_t)r(2), e.limpa_z = (int32_t)r(2);
        e.formato = formato;
        const Prim p = r(12) == 0 ? Prim::Linhas : r(15) == 0 ? Prim::Pontos : Prim::Triangulos;
        Vertice v[36];
        const float raio = r(4) ? 40.f : 400.f, cx = (float)r(L), cy = (float)r(A);
        const bool persp = r(2), cor2 = r(4) == 0;
        for (Vertice& q : v) {
            q.x = cx + ((float)r(2001) / 1000.f - 1) * raio, q.y = cy + ((float)r(2001) / 1000.f - 1) * raio, q.z = (float)r(65536);
            q.w = persp ? 1.f + (float)r(1000) / 250.f : 1.f;
            q.u = (float)r(1000) / 10.f - 20, q.v = (float)r(1000) / 10.f - 20, q.neblina = (float)r(1001) / 1000.f, q.sobra = 0;
            q.cor = r(0xFFFFFFFF), q.cor2 = cor2 ? r(0x606060) : 0;
        }
        const Textura t{tex[kt].data(), (uint32_t)(8 << kt), (uint32_t)(8 << kt), semente * 4 + kt + 1, 1};
        const uint32_t nv = r(10) == 0 ? 36 : 6;
        for (Desenhista* q : d) q->desenhar(e, t, p, v, nv);
    }
    for (Desenhista* q : d) q->terminar(), q->alvo({});
    uint64_t ruins = 0;
    for (uint32_t k = 0; k < P * A; k++) {
        const auto le = [&](int q) {
            if (formato == F8888) { uint32_t x; std::memcpy(&x, cor[q].data() + 4 * k, 4); return x; }
            uint16_t x;
            std::memcpy(&x, cor[q].data() + 2 * k, 2);
            return formato == F565 ? abrir565(x) : formato == F5551 ? abrir5551(x) : abrir4444(x);
        };
        const uint32_t x = le(0), y = le(1);
        bool ruim = std::abs((int)z[0][k] - (int)z[1][k]) > folga;
        for (int s = 0; s < 32; s += 8) ruim |= std::abs((int)(x >> s & 255) - (int)(y >> s & 255)) > folga;
        ruins += ruim;
    }
    return (int)((ruins * 1000 + L * A - 1) / (L * A));
}

std::unique_ptr<Desenhista> criar_por_lote(std::unique_ptr<Aparelho> a) { return std::make_unique<PorLote>(std::move(a)); }

}  // namespace rhemu::g3d
