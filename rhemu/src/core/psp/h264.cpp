// RH-Emu — PSP: o H.264 dos vídeos (edge264, BSD-3, D-121) e a separação dos pacotes MPEG-2 PS em unidades.
#include <algorithm>

#include "../../../third_party/edge264/edge264.h"
#include "video.hpp"

namespace rhemu::psp {
namespace {
// ------------------------------------------------------------------ parâmetros do fluxo (SPS)
struct Bits {
    const std::vector<uint8_t>& d;
    size_t p = 0;
    bool acabou = false;
    uint32_t u(int n) {
        uint32_t v = 0;
        for (int i = 0; i < n; i++, p++) {
            if (p >= d.size() * 8) return acabou = true, 0;
            v = v << 1 | (d[p >> 3] >> (7 - (p & 7)) & 1);
        }
        return v;
    }
    uint32_t ue() {
        int z = 0;
        while (!u(1)) if (++z > 31 || acabou) return acabou = true, 0;
        return (1u << z) - 1 + (z ? u(z) : 0);
    }
    int32_t se() {
        const uint32_t v = ue();
        return v & 1 ? (int32_t)((v + 1) / 2) : -(int32_t)(v / 2);
    }
};
struct Escritor {
    std::vector<uint8_t> d;
    int n = 0;
    void u(uint32_t v, int k) {
        while (k--) {
            if (!(n & 7)) d.push_back(0);
            d.back() |= (uint8_t)((v >> k & 1) << (7 - (n & 7))), n++;
        }
    }
    void ue(uint32_t v) {
        int k = 0;
        while ((v + 1) >> (k + 1)) k++;
        u(0, k), u(v + 1, k + 1);
    }
};
// O codificador da Sony não escreve no SPS quantas imagens saem fora de ordem, e o decodificador então guardaria até 16 antes
// de mostrar a primeira. O PSP atrasa sempre uma só: completa o SPS com esse limite. Sem entender, devolve como veio.
struct InfoSps { uint32_t refs = 0, bits_cpb = 0, bits_dpb = 0; };
std::vector<uint8_t> completar_sps(const uint8_t* p, size_t n, uint32_t atraso, InfoSps* info = nullptr) {
    const std::vector<uint8_t> igual(p, p + n);
    std::vector<uint8_t> r;
    for (size_t i = 0; i < n; i++) {
        if (i >= 2 && p[i] == 3 && !p[i - 1] && !p[i - 2] && r.size() > 2) continue;
        r.push_back(p[i]);
    }
    Bits b{r};
    b.u(8);
    const uint32_t perfil = b.u(8);
    b.u(16), b.ue();
    static const uint8_t altos[] = {100, 110, 122, 244, 44, 83, 86, 118, 128};
    if (std::find(std::begin(altos), std::end(altos), perfil) != std::end(altos)) {
        const uint32_t croma = b.ue();
        if (croma == 3) b.u(1);
        b.ue(), b.ue(), b.u(1);
        if (b.u(1))
            for (int i = 0; i < (croma == 3 ? 12 : 8); i++)
                if (b.u(1))
                    for (int j = 0, ant = 8, prox = 8; j < (i < 6 ? 16 : 64) && !b.acabou; j++) {
                        if (prox) prox = (ant + b.se() + 256) & 255;
                        ant = prox ? prox : ant;
                    }
    }
    b.ue();
    const uint32_t ordem = b.ue();
    if (ordem == 0) b.ue();
    if (ordem == 1) {
        b.u(1), b.se(), b.se();
        for (uint32_t k = b.ue(); k && !b.acabou; k--) b.se();
    }
    const uint32_t refs = b.ue();
    if (info) info->refs = refs;
    b.u(1), b.ue(), b.ue();
    if (!b.u(1)) b.u(1);
    b.u(1);
    if (b.u(1)) b.ue(), b.ue(), b.ue(), b.ue();
    const size_t antes_vui = b.p;
    const bool vui = b.u(1);
    if (vui) {
        if (b.u(1) && b.u(8) == 255) b.u(32);
        if (b.u(1)) b.u(1);
        if (b.u(1)) { b.u(4); if (b.u(1)) b.u(24); }
        if (b.u(1)) b.ue(), b.ue();
        if (b.u(1)) b.u(32), b.u(32), b.u(1);
        const auto hrd = [&] {
            const uint32_t k = b.ue() + 1;
            b.u(8);
            for (uint32_t i = 0; i < k && !b.acabou; i++) b.ue(), b.ue(), b.u(1);
            b.u(5);
            const uint32_t cpb = b.u(5) + 1, dpb = b.u(5) + 1;
            b.u(5);
            if (info && !b.acabou) info->bits_cpb = cpb, info->bits_dpb = dpb;
        };
        const bool h1 = b.u(1);
        if (h1) hrd();
        const bool h2 = b.u(1);
        if (h2) hrd();
        if (h1 || h2) b.u(1);
        b.u(1);
    }
    const size_t ate = vui ? b.p : antes_vui;
    if (vui && b.u(1)) return igual;    // já diz
    if (b.acabou) return igual;
    Escritor e;
    Bits c{r};
    for (size_t i = 0; i < ate; i++) e.u(c.u(1), 1);
    if (!vui) e.u(1, 1), e.u(0, 8);
    if (ordem == 2) atraso = 0;
    e.u(1, 1), e.u(1, 1);               // os limites vêm; vetores podem sair da imagem
    e.ue(2), e.ue(1), e.ue(16), e.ue(16);
    e.ue(atraso), e.ue(std::max(refs, std::max(atraso, 1u)));
    e.u(1, 1);
    std::vector<uint8_t> s;
    int zeros = 0;
    for (uint8_t x : e.d) {
        if (zeros >= 2 && x <= 3) s.push_back(3), zeros = 0;
        s.push_back(x), zeros = x ? 0 : zeros + 1;
    }
    return s;
}
// O começo do próximo código 00 00 01, a partir de `i`; n se não houver.
size_t codigo(const uint8_t* p, size_t n, size_t i) {
    while (i + 3 <= n) {
        const uint8_t* z = static_cast<const uint8_t*>(std::memchr(p + i + 2, 1, n - i - 2));
        if (!z) return n;
        i = (size_t)(z - p) - 2;
        if (!p[i] && !p[i + 1]) return i;
        i++;
    }
    return n;
}
}  // namespace

// ------------------------------------------------------------------ decodificador
void DecH264::abrir() {
    if (d_) return;
    Edge264Settings s{};
    s.n_threads = 1, s.min_reorder_depth = -1;
    if (edge264_open(&d_, &s)) d_ = nullptr;
    for (const auto* v : {&sps_, &pps_})
        for (size_t i = codigo(v->data(), v->size(), 0); i < v->size();) {
            const size_t f = codigo(v->data(), v->size(), i + 3);
            nal(v->data() + i + 3, f - i - 3, 0), i = f;
        }
}
void DecH264::fechar() {
    if (d_) edge264_close(&d_);
    d_ = nullptr;
}
void DecH264::nal(const uint8_t* p, size_t n, uint32_t au) {
    if (!d_ || !n) return;
    for (int i = 0; i < 20 && edge264_decode_nal(d_, p, n, nullptr, reinterpret_cast<void*>((uintptr_t)au + 1)) == EDGE264_FULL; i++) recolher(nullptr);
}
void DecH264::recolher(const std::vector<uint32_t>* pular) {
    Edge264Frame q;
    while (d_ && !edge264_get_frame(d_, &q)) {
        Quadro s;
        s.au = (uint32_t)((uintptr_t)q.frame_ref - 1);
        if (pular && std::find(pular->begin(), pular->end(), s.au) != pular->end()) continue;
        s.l = q.fmt.width & ~1, s.a = q.fmt.height & ~1;
        if (const auto it = pts_.find(s.au); it != pts_.end()) s.pts = it->second, pts_.erase(pts_.begin(), std::next(it));
        s.d.resize((size_t)s.l * s.a * 3 / 2);
        uint8_t* o = s.d.data();
        for (int k = 0; k < 3; k++) {
            const int l = k ? s.l / 2 : s.l, a = k ? s.a / 2 : s.a, passo = k ? q.fmt.stride_chroma : q.fmt.stride_luma;
            for (int y = 0; y < a; y++, o += l) std::memcpy(o, q.samples[k] + (size_t)y * passo, l);
        }
        if (const auto k = std::find(inteiras_.begin(), inteiras_.end(), s.au); k != inteiras_.end()) s.inteira = 1, inteiras_.erase(inteiras_.begin(), k + 1);
        saidas_.push_back(s.au);
        prontos.push_back(std::move(s));
    }
}
// Lê, antes de decodificar, quanto o PSP seguraria as imagens deste fluxo.
void DecH264::ver_tempo(const std::vector<uint8_t>& au) {
    const uint8_t* p = au.data();
    bool idr = false;
    int64_t atraso = -1;
    for (size_t i = codigo(p, au.size(), 0); i < au.size();) {
        const size_t f = codigo(p, au.size(), i + 3), t = f - i - 3;
        const uint8_t* q = p + i + 3;
        i = f;
        if (!t) continue;
        const int tipo = q[0] & 31;
        idr |= tipo == 5;
        if (tipo == 7) {
            InfoSps s;
            completar_sps(q, t, 0, &s);
            bits_cpb_ = s.bits_cpb, bits_dpb_ = s.bits_dpb, recusado = s.refs > 3;
        }
        if (tipo != 6 || !bits_dpb_) continue;
        std::vector<uint8_t> r;
        for (size_t k = 1; k < t; k++)
            if (!(k >= 3 && q[k] == 3 && !q[k - 1] && !q[k - 2])) r.push_back(q[k]);
        for (size_t k = 0; k + 2 < r.size() && atraso < 0;) {
            uint32_t qual = 0, n = 0;
            while (k < r.size() && r[k] == 255) qual += 255, k++;
            if (k < r.size()) qual += r[k++];
            while (k < r.size() && r[k] == 255) n += 255, k++;
            if (k < r.size()) n += r[k++];
            if (qual == 1) {
                Bits b{r, k * 8};
                b.u((int)bits_cpb_);
                atraso = b.u((int)bits_dpb_);
                if (b.acabou) atraso = -1;
            }
            k += n;
        }
    }
    if (idr || !aus) segura_ = atraso >= 0 ? (uint32_t)std::min<int64_t>(atraso / 2, 16) : 3;
}
bool DecH264::sair(Quadro& q) {
    if (prontos.empty() || (!acabou_ && aus - soltas_ <= segura_)) return false;
    q = std::move(prontos.front()), prontos.pop_front(), soltas_++;
    return true;
}
void DecH264::decodificar(const std::vector<uint8_t>& au, int64_t pts) {
    if (como_no_me) {
        ver_tempo(au);
        if (recusado) return;
    }
    const uint32_t n = aus++;
    if (pts >= 0) pts_[n] = pts;
    const uint8_t* p = au.data();
    bool primeira = false;
    std::vector<uint8_t> novo;              // o que foi mesmo para o decodificador
    abrir();
    for (size_t i = codigo(p, au.size(), 0); i < au.size();) {
        const size_t f = codigo(p, au.size(), i + 3);
        const uint8_t* q = p + i + 3;
        const size_t t = f - i - 3;
        i = f;
        if (!t) continue;
        const int tipo = q[0] & 31;
        std::vector<uint8_t> s;
        if (tipo == 7) {
            s = completar_sps(q, t, como_no_me ? std::min(segura_, 3u) : 1);
            sps_ = {0, 0, 1}, sps_.insert(sps_.end(), s.begin(), s.end()), pps_.clear();
            nal(s.data(), s.size(), n);
            continue;
        }
        if (tipo == 8) pps_.insert(pps_.end(), {0, 0, 1}), pps_.insert(pps_.end(), q, q + t);
        if (tipo == 5 && !primeira) primeira = true, inteiras_.push_back(n);
        if (tipo != 8) novo.insert(novo.end(), {0, 0, 1}), novo.insert(novo.end(), q, q + t);
        nal(q, t, n);
    }
    if (d_) edge264_end_access_unit(d_);
    if (primeira) hist_.clear(), saidas_.clear(), hist_bytes_ = 0;
    recolher(nullptr);
    if (hist_bytes_ += novo.size(); hist_bytes_ > (6u << 20)) hist_.clear(), hist_bytes_ = 0;
    hist_.push_back({n, pts, std::move(novo)});
}
void DecH264::fim() {
    if (!d_) return;
    edge264_end_stream(d_);
    recolher(nullptr);
    fechar(), hist_.clear(), saidas_.clear(), pts_.clear(), inteiras_.clear(), hist_bytes_ = 0, acabou_ = 1;
}
void DecH264::limpar() { fechar(), prontos.clear(), hist_.clear(), saidas_.clear(), pts_.clear(), inteiras_.clear(), hist_bytes_ = 0, aus = 0, soltas_ = 0, acabou_ = 0; }
void DecH264::arq(Arq& a) {
    std::map<uint32_t, int64_t> pts = pts_;
    a.vs(prontos, aus, sps_, pps_, hist_, saidas_, hist_bytes_, pts, como_no_me, recusado, segura_, soltas_, bits_cpb_, bits_dpb_, acabou_, inteiras_);
    if (!a.lendo || !a.ok) return;
    fechar(), pts_.clear();
    if (hist_.empty()) return pts_.swap(pts);
    auto tem = prontos;
    abrir();
    for (const Unidade& u : hist_) {
        for (size_t i = codigo(u.d.data(), u.d.size(), 0); i < u.d.size();) {
            const size_t f = codigo(u.d.data(), u.d.size(), i + 3);
            nal(u.d.data() + i + 3, f - i - 3, u.n), i = f;
        }
        if (d_) edge264_end_access_unit(d_);
        const auto ja = saidas_;
        recolher(&ja);
    }
    prontos = std::move(tem), pts_.swap(pts);
}

// ------------------------------------------------------------------ unidades do MP4
std::vector<uint8_t> em_codigos(const uint8_t* b, size_t n, const AvcC& c, bool primeira) {
    std::vector<uint8_t> r;
    bool idr = primeira;
    size_t o = 0;
    while (o + c.bytes <= n) {
        size_t t = 0;
        for (uint32_t i = 0; i < c.bytes; i++) t = t << 8 | b[o + i];
        if (!t || t > n - o - c.bytes) break;
        o += c.bytes, idr |= (b[o] & 31) == 5;
        r.insert(r.end(), {0, 0, 1}), r.insert(r.end(), b + o, b + o + t), o += t;
    }
    if (o != n) return {b, b + n};      // já tem os códigos
    if (idr) r.insert(r.begin(), c.param.begin(), c.param.end());
    return r;
}

// ------------------------------------------------------------------ fluxos
void Fluxo::por(const uint8_t* p, size_t n, uint64_t pacote, int64_t pts, int64_t dts) {
    if (pts >= 0) marcas.push_back({base + d.size(), pts, dts});
    d.insert(d.end(), p, p + n);
    if (!pacotes.empty() && pacotes.back().n == pacote) pacotes.back().fim = base + d.size();
    else pacotes.push_back({pacote, base + d.size()});
}
void Fluxo::andar(size_t n) {
    n = std::min(n, d.size());
    base += n, procurado = 0;
    d.erase(d.begin(), d.begin() + (ptrdiff_t)n);
    while (!pacotes.empty() && pacotes.front().fim <= base) pacotes.pop_front();
}
bool Fluxo::pedaco(size_t n, std::vector<uint8_t>& au, int64_t& pts, int64_t& dts) {
    au.assign(d.begin(), d.begin() + (ptrdiff_t)n);
    pts = dts = -1;
    // O tempo do pacote vale para a primeira unidade que começa nele.
    while (!marcas.empty() && marcas.front().pos <= base) pts = marcas.front().pts, dts = marcas.front().dts, marcas.pop_front();
    andar(n);
    return true;
}
// No vídeo o PSP só dá o tempo quando a unidade começa junto com o pacote.
bool Fluxo::unidade(size_t n, std::vector<uint8_t>& au, int64_t& pts, int64_t& dts) {
    while (!marcas.empty() && marcas.front().pos < base) marcas.pop_front();
    const bool junto = !marcas.empty() && marcas.front().pos == base;
    pedaco(n, au, pts, dts);
    if (!junto) pts = dts = -1;
    return true;
}
bool Fluxo::video(bool fim, std::vector<uint8_t>& au, int64_t& pts, int64_t& dts) {
    const auto delim = [&](size_t i) {      // o próximo delimitador de unidade
        for (; (i = codigo(d.data(), d.size(), i)) + 3 < d.size(); i++)
            if ((d[i + 3] & 31) == 9) return i && !d[i - 1] ? i - 1 : i;
        return d.size();
    };
    if (!procurado) {
        const size_t i = delim(0);
        if (i >= d.size()) return false;
        if (i) andar(i);
        procurado = 5;
    }
    const size_t f = delim(procurado);
    if (f >= d.size()) {
        if (fim && d.size() > 5) return unidade(d.size(), au, pts, dts);
        procurado = std::max<size_t>(5, d.size() > 8 ? d.size() - 4 : 0);
        return false;
    }
    return unidade(f, au, pts, dts);
}
bool Fluxo::atrac(std::vector<uint8_t>& au, int64_t& pts, int64_t& dts) {
    size_t i = 0;
    while (i + 1 < d.size() && !(d[i] == 0x0F && d[i + 1] == 0xD0)) i++;
    if (i) andar(i);
    if (d.size() < 8) return false;
    const size_t n = (((size_t)(d[2] & 3) << 8 | d[3]) + 1) * 8 + 8;
    return d.size() >= n && pedaco(n, au, pts, dts);
}
}  // namespace rhemu::psp
