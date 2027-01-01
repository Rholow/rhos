// RH-Emu — PS2: o desenho do GS noutra thread. Ver gs_fila.hpp.
#include "gs_fila.hpp"

#include <algorithm>

namespace rhemu::ps2 {
namespace {
template <class T> constexpr uint32_t palavras = (sizeof(T) + 3) / 4;
}  // namespace

NaFila::NaFila(std::unique_ptr<Desenhista> d, bool duas) : placa_(d->pela_placa()) {
    m_[0].d = std::move(d);
    fila_.no_nucleo_do_dono(true);
    fila_.ligar(true);
    if (!duas || placa_ || !fila_.ligada()) return;
    fila2_.no_nucleo_2();
    fila2_.ligar(true);
    // As duas metades se esperam no meio do caminho: ou as duas têm thread, ou só existe uma.
    if (fila2_.ligada() && !(m_[1].d = m_[0].d->metade())) fila2_.ligar(false);
}

uint32_t* NaFila::reservar(Cmd c, uint32_t n) {
    const uint64_t fp = jit::fp_guardar() & ~0x3Full;   // sem as marcas de exceção do x86
    if (na_leva_ && fp != fp_) publicar();
    n++;
    if (onde_ + n > kParte) {
        publicar();
        senha_parte_[parte_] = senha_;
        parte_ = (parte_ + 1) % kPartes, onde_ = ini_ = 0;
        esperar(senha_parte_[parte_]);
    }
    if (!na_leva_) fp_ = fp;
    uint32_t* p = arena_.data() + (size_t)parte_ * kParte + onde_;
    *p = (uint32_t)c << 28 | n;
    onde_ += n, na_leva_++;
    return p + 1;
}
void NaFila::publicar() {
    if (!na_leva_) return;
    const uint32_t* b = arena_.data() + (size_t)parte_ * kParte;
    for (int k = 0; k < (m_[1].d ? 2 : 1); k++)
        senha_ = (k ? fila2_ : fila_).pedir([this, k, a = b + ini_, f = b + onde_, fp = fp_] {
            jit::fp_repor(fp);
            executar(m_[k], a, f);
        });
    ini_ = onde_, na_leva_ = 0, my0_ = 1 << 20, my1_ = -1;
}
void NaFila::executar(Metade& m, const uint32_t* p, const uint32_t* fim) {
    for (; p < fim; p += *p & 0xFFFFFFF) {
        const uint32_t* d = p + 1;
        switch (*p >> 28) {
            case Estado: std::memcpy(&m.est, d, sizeof m.est); m.est.paleta = m.pal; break;
            case Prim: {
                VerticeGs v[3] = {};
                std::memcpy(v, d + 1, std::min(sizeof v, ((size_t)(*p & 0xFFFFFFF) - 2) * 4));
                m.d->primitiva(m.est, v, (int)*d);
                break;
            }
            case Paleta: m.est.paleta = m.pal = m.d->paleta(d); break;
            case Imagem: {
                ImagemGs i;
                std::memcpy((void*)&i, d, sizeof i);
                const uint32_t* q = d + palavras<ImagemGs>;
                m.d->imagem(i, reinterpret_cast<const uint8_t*>(q + 3), q[0], q[1], q[2]);
                break;
            }
            default: m.d->fim_do_quadro();
        }
    }
    if (m.d->falhou()) falhou_.store(true, std::memory_order_release);
}

void NaFila::marcar(uint32_t ini, uint32_t n, bool sombra) {
    const uint32_t np = std::min(512u, ((ini & 8191) + n + 8191) >> 13);
    for (uint32_t k = 0, q = ini >> 13; k < np; k++, q++) {
        pag_[q & 511] = senha_ + 1;
        if (!sombra) vale_[q & 511] = false;
    }
}
void NaFila::marcar(uint32_t psm, uint32_t bp, uint32_t bw, uint32_t y0, uint32_t y1, uint32_t largura) {
    uint32_t ini, n;
    faixa_gs(psm, bp, bw, y0, y1, largura, ini, n);
    marcar(ini, n, false);
}
void NaFila::primitiva(const EstadoGs& e, const VerticeGs* v, int tipo) {
    const uint32_t nv = tipo == 3 ? 3 : tipo == 0 ? 1 : 2, pv = palavras<VerticeGs> * nv;
    if (!tem_est_ || !(est_ == e)) {
        std::memcpy(reservar(Estado, palavras<EstadoGs>), &e, sizeof e);
        est_ = e, tem_est_ = true, my0_ = 1 << 20, my1_ = -1;
    }
    uint32_t* p = reservar(Prim, 1 + pv);
    *p = (uint32_t)tipo, std::memcpy(p + 1, v, sizeof(VerticeGs) * nv);
    int a = v[0].y, b = v[0].y;
    for (uint32_t k = 1; k < nv; k++) a = std::min(a, v[k].y), b = std::max(b, v[k].y);
    a = std::max((a >> 4) - 1, e.sy0), b = std::min((b >> 4) + 1, e.sy1);
    if (a <= b && (a < my0_ || b > my1_)) {
        // As linhas marcadas só crescem, e em passos de uma página, para não fazer isto a cada primitiva.
        my0_ = std::min(my0_, a & ~63), my1_ = std::max(my1_, std::min(b | 63, std::max(e.sy1, b)));
        marcar(e.fpsm, e.fbp, e.fbw, (uint32_t)my0_, (uint32_t)my1_, (uint32_t)e.sx1 + 1);
        if (!e.zmsk) marcar(e.zpsm, e.zbp, e.fbw, (uint32_t)my0_, (uint32_t)my1_, (uint32_t)e.sx1 + 1);
    }
    if (na_leva_ >= kPorLeva || fila_.pronta(senha_)) publicar();
}
uint32_t NaFila::paleta(const uint32_t* c) {
    std::memcpy(reservar(Paleta, 256), c, 1024);
    return 0;   // o número que vale é o da thread de vídeo (Metade::pal)
}
void NaFila::imagem(ImagemGs& i, const uint8_t* d, uint32_t bytes, uint32_t ini, uint32_t n) {
    // Um pacote do GIF pode ser maior que uma parte da arena.
    for (uint32_t o = 0; o < bytes;) {
        const uint32_t b = std::min(bytes - o, 1u << 19), w = (b + 3) / 4;
        uint32_t* p = reservar(Imagem, palavras<ImagemGs> + 3 + w);
        std::memcpy(p, &i, sizeof i), p += palavras<ImagemGs>;
        p[0] = b, p[1] = ini, p[2] = n;
        std::memcpy(p + 3, d + o, b);
        marcar(ini, n, true);
        escrever_imagem(sombra_.data(), i, d + o, b);
        o += b;
    }
    if (na_leva_ >= kPorLeva || fila_.pronta(senha_)) publicar();
}
uint8_t* NaFila::para_cpu(bool escreve, uint32_t ini, uint32_t n) {
    const uint32_t np = n ? std::min(512u, ((ini & 8191) + n + 8191) >> 13) : 0, q0 = ini >> 13;
    if (escreve) {
        terminar();
        for (uint32_t k = 0; k < np; k++) vale_[(q0 + k) & 511] = false;
        if (m_[1].d) m_[1].d->para_cpu(true, ini, n);
        return m_[0].d->para_cpu(true, ini, n);
    }
    bool vale = true;
    for (uint32_t k = 0; k < np && vale; k++) vale = vale_[(q0 + k) & 511];
    if (vale) return sombra_.data();
    if (placa_) {
        terminar();   // a placa entrega tudo o que foi pedido de uma vez, e só uma thread fala com ela
    } else {
        for (uint32_t k = 0; k < np; k++) {
            const uint32_t s = pag_[(q0 + k) & 511];
            if (s == senha_ + 1) publicar();
            esperar(s);
        }
    }
    uint8_t* m = placa_ ? m_[0].d->para_cpu(false, ini, n) : m_[0].d->para_cpu(false, 0, 0);
    if (placa_ && lida_n_) {
        const uint8_t* q = m_[0].d->para_cpu(false, lida_, lida_n_);
        for (uint32_t k = 0; k < lida_n_; k += 8192) {
            const uint32_t o = (lida_ + k) & (kVram - 1);
            std::memcpy(&sombra_[o], q + o, std::min({8192u, lida_n_ - k, kVram - o}));
        }
    }
    if (np <= 4)
        for (uint32_t k = 0; k < np; k++) {
            const uint32_t q = (q0 + k) & 511;
            if (!vale_[q]) std::memcpy(&sombra_[(size_t)q << 13], m + ((size_t)q << 13), 8192), vale_[q] = true;
        }
    return m;
}
const uint8_t* NaFila::sem_esperar(uint32_t ini, uint32_t n) {
    if (!placa_) return m_[0].d->para_cpu(false, 0, 0);
    if (!lida_n_ || lida_ != ini || lida_n_ != n) {   // a primeira vez espera
        const uint8_t* m = para_cpu(false, ini, n);
        lida_ = ini, lida_n_ = n;
        return m;
    }
    return sombra_.data();
}
void NaFila::fim_do_quadro() { reservar(Quadro, 0), publicar(); }

std::unique_ptr<Desenhista> desenhista_na_fila(std::unique_ptr<Desenhista> d, bool duas) { return std::make_unique<NaFila>(std::move(d), duas); }

}  // namespace rhemu::ps2
