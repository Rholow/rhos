// RH-Emu — PSP: sceMpeg, sceMpegbase, scePsmf e scePsmfPlayer (S9, D-121).
#include "video.hpp"

#include <algorithm>

#include "io.hpp"

namespace rhemu::psp {
namespace {
enum : uint32_t {
    MpArg = 0x80610022, MpVersao = 0x80610002, MpValor = 0x806101FE, MpSemDados = 0x80618001, MpRepetido = 0x80618005, MpInst = 0x80618009,
    MpAvcValor = 0x806201FE, MpAvc = 0x80628002, MpAtrac = 0x807F00FD, MpAtracParam = 0x807F0001,
    PsArg = 0x806151FE, PsAchar = 0x80615025, PsId = 0x80615100, PsTempo = 0x80615500, PsRuim = 0x80615501,
    TcEstado = 0x80616001, TcCodec = 0x80616003, TcTamanho = 0x80616005, TcFluxo = 0x80616006, TcParam = 0x80616008, TcSemDados = 0x8061600C,
};
constexpr uint32_t kMe = 0x00200000;        // endereços de faz de conta das imagens que ficam na memória do Media Engine
constexpr uint32_t kMeCodec = kMe + 0x80000;     // e das do sceVideocodec: 0x200 por imagem, 0x40 por pedaço
constexpr int kPacote = 2048;

// ------------------------------------------------------------------ cores (BT.601, faixa de vídeo, como o conversor do PSP)
uint32_t cor(int y, int cb, int cr) {
    const int l = (y - 16) * 298 + 128;
    cb -= 128, cr -= 128;
    const auto c = [](int v) { v >>= 8; return (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v); };
    return c(l + 409 * cr) | c(l - 100 * cb - 208 * cr) << 8 | c(l + 516 * cb) << 16;
}
void por_ponto(uint8_t* d, int x, int fmt, uint32_t c) {
    const uint32_t r = c & 255, g = c >> 8 & 255, b = c >> 16 & 255;
    if (fmt == 3) return void(std::memcpy(d + x * 4, &c, 4));
    const uint16_t v = (uint16_t)(fmt == 0 ? r >> 3 | g >> 2 << 5 | b >> 3 << 11 : fmt == 1 ? r >> 3 | g >> 3 << 5 | b >> 3 << 10 : r >> 4 | g >> 4 << 4 | b >> 4 << 8);
    std::memcpy(d + x * 2, &v, 2);
}
struct Planos { const uint8_t *y, *cb, *cr; int l, a; };
Planos planos(const Quadro& q) { return {q.y(), q.cb(), q.cr(), q.l, q.a}; }
void escrever_rgb(Psp& p, uint32_t dest, int passo, int fmt, const Planos& q, int x0, int y0, int l, int a) {
    const uint32_t bp = fmt == 3 ? 4 : 2;
    l = std::min({l, q.l - x0, passo}), a = std::min(a, q.a - y0);
    if (l <= 0 || x0 < 0 || y0 < 0) return;
    for (int y = 0; y < a; y++) {
        const uint32_t e = dest + (uint32_t)(y * passo) * bp;
        uint8_t* d = p.ptr(e, (uint32_t)l * bp);
        if (!d) return;
        const uint8_t *ly = q.y + (y0 + y) * q.l, *b = q.cb + (y0 + y) / 2 * (q.l / 2), *r = q.cr + (y0 + y) / 2 * (q.l / 2);
        for (int x = 0; x < l; x++) por_ponto(d, x, fmt, cor(ly[x0 + x], b[(x0 + x) / 2], r[(x0 + x) / 2]));
        p.mudou(e, (uint32_t)l * bp);
    }
}

// ------------------------------------------------------------------ pacotes
int64_t tempo(const uint8_t* b) { return (int64_t)(b[0] >> 1 & 7) << 30 | b[1] << 22 | (b[2] >> 1) << 15 | b[3] << 7 | b[4] >> 1; }
// Chama f(identidade, subfluxo, dados, tamanho, pts, dts) para cada pedaço; falso = isto não é um pacote.
template <class F> bool separar(const uint8_t* k, F&& f) {
    if (k[0] || k[1] || k[2] != 1 || k[3] != 0xBA) return false;
    int q = 14 + (k[13] & 7);
    while (q + 6 <= kPacote) {
        const uint8_t* b = k + q;
        if (b[0] || b[1] || b[2] != 1) break;
        const int id = b[3], n = std::min(b[4] << 8 | b[5], kPacote - q - 6);
        q += 6 + n;
        if ((id != 0xBD && (id & 0xF0) != 0xE0) || n < 3) continue;
        const uint8_t* d = b + 6;
        int resto = n - 3 - d[2];
        const uint8_t* o = d + 3 + d[2];
        if (resto <= 0) continue;
        int64_t pts = -1, dts = -1;
        if (d[1] & 0x80 && d[2] >= 5) pts = dts = tempo(d + 3);
        if ((d[1] & 0xC0) == 0xC0 && d[2] >= 10) dts = tempo(d + 8);
        int sub = -1;
        if (id == 0xBD) {
            if (resto < 4) continue;
            sub = o[0], o += 4, resto -= 4;
        }
        f(id, sub, o, (size_t)resto, pts, dts);
    }
    return true;
}
bool do_tipo(int tipo, int canal, int id, int sub) {
    switch (tipo) {
        case FlxVideo: return id == 0xE0 + canal;
        case FlxAtrac: return id == 0xBD && sub == canal;
        case FlxPcm: return id == 0xBD && sub == 0x10 + canal;
        case FlxDados: return id == 0xBD && sub == 0x20 + canal;
        case FlxSom: return id == 0xBD && sub < 0x20 && (sub & 15) == canal;
    }
    return false;
}
// Um quadro de ATRAC3+ com o cabeçalho de 8 bytes, em estéreo; falso = não presta.
bool som_atrac(DecAtrac& d, const uint8_t* q, uint32_t tem, bool recomecar, int16_t* s) {
    if (q[0] != 0x0F || q[1] != 0xD0) return false;
    const int cn = q[2] >> 2 & 7, n = (((q[2] & 3) << 8 | q[3]) + 1) * 8;
    if (cn < 1 || cn > 2 || (uint32_t)n + 8 > tem) return false;
    if (recomecar || !d.aberto() || d.canais != cn || d.bytes != n)
        if (!d.abrir(true, cn, n, false)) return false;
    if (!d.quadro(q + 8, s, 2)) std::memset(s, 0, 2048 * 4);
    return true;
}
}  // namespace

// ------------------------------------------------------------------ cabeçalho PSMF
CabPsmf::Item CabPsmf::item(int k) const {
    Item i;
    if (k < 0 || k >= fluxos()) return i.tipo = -1, i;
    const size_t o = 0x82 + (size_t)k * 16;
    const int id = d[o], sub = d[o + 1];
    i.tipo = (id & 0xF0) == 0xE0 ? FlxVideo : (sub & 0xF0) == 0 ? FlxAtrac : (sub & 0xF0) == 0x10 ? FlxPcm : FlxDados;
    i.canal = i.tipo == FlxVideo ? id & 15 : sub & 15;
    i.ep = b32(o + 4), i.n_ep = b32(o + 8);
    i.x = d[o + (i.tipo == FlxVideo ? 12 : 14)], i.y = d[o + (i.tipo == FlxVideo ? 13 : 15)];
    return i;
}
static bool mesmo_tipo(int pedido, int tem) { return pedido == tem || (pedido == FlxSom && (tem == FlxAtrac || tem == FlxPcm)); }
int CabPsmf::contar(int tipo) const {
    int n = 0;
    for (int k = 0; k < fluxos(); k++) n += mesmo_tipo(tipo, item(k).tipo);
    return n;
}
int CabPsmf::procurar(int tipo, int canal, int ordem) const {
    for (int k = 0; k < fluxos(); k++) {
        const Item i = item(k);
        if (mesmo_tipo(tipo, i.tipo) && (canal < 0 || i.canal == canal) && (ordem < 0 || !ordem--)) return k;
    }
    return -1;
}
bool CabPsmf::entrada(const Item& i, uint32_t k, Entrada& e) const {
    const size_t o = (size_t)i.ep + (size_t)k * 10;
    if (!i.ep || k >= i.n_ep || o + 10 > d.size()) return false;
    return e = {d[o], d[o + 1], b32(o + 2), b32(o + 6)}, true;
}

// ------------------------------------------------------------------ sceMpeg
void Mpeg::receber(Psp& p, uint32_t e, uint32_t n) {
    for (uint32_t k = 0; k < n; k++, recebidos++) {
        const uint8_t* b = p.ptr(e + k * kPacote, kPacote);
        if (!b) continue;
        separar(b, [&](int id, int sub, const uint8_t* o, size_t t, int64_t pts, int64_t dts) {
            for (Reg& r : regs)
                if (!r.pular && do_tipo(r.tipo, r.canal, id, sub)) r.f.por(o, t, recebidos, pts, dts);
        });
    }
}
uint32_t Mpeg::presos() {
    uint64_t s = recebidos;
    for (const Reg& r : regs)
        if (!r.f.pacotes.empty()) s = std::min(s, r.f.pacotes.front().n);
    return (uint32_t)(recebidos - (soltos = std::max(soltos, s)));
}
void Mpeg::limpar_fluxos() {
    for (Reg& r : regs) r.f.limpar();
    recebidos = soltos = 0;
}
void Mpeg::arq(Arq& a) {
    a.vs(end, anel, formato, largura, regs, prox_reg, total, recebidos, soltos, buffers, au_pts, dec, som, ultimo, tem);
    for (auto& x : au) a.v(x);
}
Tocador::~Tocador() = default;
void Tocador::arq(Arq& x) {
    x.vs(end, buf, estado, prio, repetir, formato, caminho, desloc, cab, lidos, modo, vel, cod_v, num_v, cod_a, num_a, canal_v, canal_a, tiques, tiques_som,
         esquenta, pronto, passo, no_fim, pts, pts_som, v, a, v_fim, dec, som, ultimo);
    if (x.lendo) f.reset();     // abre de novo quando precisar
}
void Video::arq(Psp&, Arq& a) {
    a.vs(psmf, psmf_atual, t, csc_largura, csc_formato, mp4, pista, mp4_som, codec, avcc, mp4_dono, avc_es, me_prox);
    for (Quadro& q : me) q.arq(a);
    uint32_t n = (uint32_t)mpeg.size();
    a.v(n);
    if (!a.lendo) {
        for (auto& [k, m] : mpeg) { uint32_t e = k; a.v(e), m->arq(a); }
        return;
    }
    mpeg.clear();
    for (uint32_t i = 0; i < n && a.ok; i++) {
        uint32_t e = 0;
        a.v(e);
        auto m = std::make_unique<Mpeg>();
        m->arq(a), mpeg[e] = std::move(m);
    }
}

namespace {
struct Anel {       // SceMpegRingbuffer
    uint32_t total, lido, escrito, usado, passo, dados, func, arg, fim, sema, mpeg, gp;
};
Anel* anel(Psp& p, uint32_t e) { return e & 3 ? nullptr : reinterpret_cast<Anel*>(p.ptr(e, sizeof(Anel))); }
Mpeg* pelo_end(Psp& p, uint32_t e) {
    const auto it = p.midia->video->mpeg.find(e);
    return it == p.midia->video->mpeg.end() ? nullptr : it->second.get();
}
// O jogo passa o endereço da variável com o número do sceMpeg.
template <class F> void com(Psp& p, F&& f) {
    if (Mpeg* m = pelo_end(p, p.r32(p.a(0)))) return f(*m);
    p.ret(MpInst);
}
Mpeg::Reg* registro(Mpeg& m, uint32_t id) {
    for (auto& r : m.regs) if (r.id == id) return &r;
    return nullptr;
}
uint32_t livres(Psp& p, const Anel& r, bool& erro) {
    erro = false;
    uint32_t usado = r.usado;
    if (r.mpeg) {
        Mpeg* m = pelo_end(p, p.r32(r.mpeg));
        if (!m) return erro = true, 0;
        usado += m->presos();
    }
    return r.total - usado;
}
void por_tempos(Psp& p, uint32_t au, int64_t pts, int64_t dts, uint32_t n) {
    p.w32(au, (uint32_t)(pts >> 32)), p.w32(au + 4, (uint32_t)pts), p.w32(au + 8, (uint32_t)(dts >> 32)), p.w32(au + 12, (uint32_t)dts);
    p.w32(au + 20, n);
}

// w: anel, quanto falta, quanto veio, pedido desta vez.
void put_passo(Psp& p, uint32_t e, uint32_t falta, uint32_t veio) {
    Anel* r = anel(p, e);
    if (!r || !falta || !r->func) return p.ret(veio);
    const uint32_t pos = r->escrito % std::max(r->total, 1u), n = std::min(falta, r->total - pos);
    const uint32_t w[5] = {e, falta, veio, n, 0};
    p.rodar_na_thread(r->func, r->dados + pos * kPacote, n, r->arg, r->gp, w);
}

void criar_mpeg(Psp& p) {       // número*, memória, tamanho, anel, largura, modo, topo
    const uint32_t onde = p.a(0), mem = p.a(1), tam = p.a(2), an = p.a(3);
    if (tam < 0x10000 || !p.ptr(mem, 0x10000)) return p.ret(MpArg);
    const uint32_t h = (mem + 63) & ~63u;
    auto m = std::make_unique<Mpeg>();
    m->end = h, m->anel = an, m->largura = p.s(4) > 0 ? p.s(4) : 512;
    std::memset(p.ptr(h, 0x40), 0, 0x40);
    std::memcpy(p.ptr(h, 12), "LIBMPEG\0" "001", 12);
    p.w32(h + 12, ~0u), p.w32(h + 16, an);
    if (Anel* r = anel(p, an); an && r) p.w32(h + 20, r->fim), r->mpeg = onde, r->lido = r->escrito = r->usado = 0;
    // O que o sceMpegAvcDecodeDetail2 mostra: o contexto do sceVideocodec e as imagens.
    const uint32_t ctx = h + 0xB300;
    p.w32(h + 0x6C0, ctx);
    std::memset(p.ptr(ctx, 0x260), 0, 0x260);
    p.w32(ctx, 0x05100601), p.w32(ctx + 4, 0x78), p.w32(ctx + 0x10, ctx + 0x80), p.w32(ctx + 0x2C, ctx + 0x180), p.w32(ctx + 0x30, ctx + 0xC0);
    p.w32(ctx + 0x3C, 4), p.w32(ctx + 0x40, 480), p.w32(ctx + 0x44, 272), p.w32(ctx + 0x48, 2);
    p.w32(onde, h);
    p.midia->video->mpeg[h] = std::move(m);
    devolver(p, 0, 5000);
}
uint32_t us_do_quadro(const Quadro& q) { return 800 + (uint32_t)(q.l * q.a) / 40; }
// Decodifica a unidade do jogo e deixa em `ultimo` a imagem que sai desta vez (o PSP atrasa uma). Falso = não havia unidade.
bool decodificar(Psp& p, Mpeg& m, uint32_t au) {
    const uint32_t es = p.r32(au + 16);
    m.tem = 0;
    if (const uint8_t* b = es > 2 ? p.ptr(es, p.r32(au + 20)) : nullptr) {      // unidade na memória do jogo: veio do sceMp4
        m.dec.como_no_me = 1;
        m.dec.decodificar(em_codigos(b, p.r32(au + 20), p.midia->video->avcc, !m.dec.aus), (int64_t)p.r32(au + 4));
        p.w32(au + 20, 0);
        if (m.dec.recusado) return false;
        m.tem = m.dec.sair(m.ultimo);
    } else {
        if (!p.r32(au + 20) || es < 1 || es > 2 || m.au[es].empty()) return false;
        m.dec.como_no_me = 0, m.dec.decodificar(m.au[es], m.au_pts[es]);
        m.au[es].clear(), p.w32(au + 20, 0);
    }
    if (!m.dec.como_no_me && m.dec.aus >= 2 && !m.dec.prontos.empty()) m.ultimo = std::move(m.dec.prontos.front()), m.dec.prontos.pop_front(), m.tem = 1;
    const uint32_t ctx = m.end + 0xB300;
    if (m.tem) {
        for (uint32_t i = 0; i < 8; i++) p.w32(ctx + 0x180 + i * 4, kMe + i * 0x10000);
        p.w32(ctx + 0x1A0, 1), p.w32(ctx + 0x80 + 8, (uint32_t)m.ultimo.l), p.w32(ctx + 0x80 + 12, (uint32_t)m.ultimo.a);
    }
    return true;
}
// Entrega o que faltava mostrar, chamando f(ordem) com cada imagem em `ultimo`; devolve quantas. No PSMF é sempre uma; as do
// MP4 saem todas de uma vez, cada uma no seu buffer (pspautotests video/mp4/avchold).
template <class F> uint32_t parar(Mpeg& m, F&& f) {
    uint32_t n = 0;
    m.dec.fim();
    if (m.dec.como_no_me) {
        for (; n < 4 && m.dec.sair(m.ultimo); n++) f(n);
        return m.dec.limpar(), m.tem = n != 0, n;
    }
    m.tem = !m.dec.prontos.empty();
    if (m.tem) m.ultimo = std::move(m.dec.prontos.front()), m.dec.prontos.pop_front();
    if (m.dec.prontos.empty()) m.dec.limpar();
    if (m.tem) f(0);
    return m.tem;
}
// Imagem 4:2:0 guardada no buffer do jogo (o formato só interessa ao próprio sceMpeg): 128 bytes de cabeçalho e os planos.
void guardar_yuv(Psp& p, uint32_t e, const Quadro& q) {
    uint8_t* d = p.ptr(e, 128 + (uint32_t)q.d.size());
    if (!d) return;
    std::memcpy(d, "RHYC", 4), p.w32(e + 4, (uint32_t)q.l), p.w32(e + 8, (uint32_t)q.a);
    std::memcpy(d + 128, q.d.data(), q.d.size()), p.mudou(e, 128 + (uint32_t)q.d.size());
}
bool ler_yuv(Psp& p, uint32_t e, Planos& q, uint32_t* tam = nullptr) {
    const uint8_t* d = p.ptr(e, 128);
    if (!d || std::memcmp(d, "RHYC", 4)) return false;
    q.l = (int)p.r32(e + 4), q.a = (int)p.r32(e + 8);
    if (q.l <= 0 || q.a <= 0 || q.l > 720 || q.a > 576) return false;
    const uint32_t n = (uint32_t)(q.l * q.a);
    if (!(d = p.ptr(e, 128 + n * 3 / 2))) return false;
    q.y = d + 128, q.cb = q.y + n, q.cr = q.cb + n / 4;
    if (tam) *tam = 128 + n * 3 / 2;
    return true;
}
void nada(Psp& p) { p.ret(0); }
void unidade_video(Psp& p) {
    com(p, [&](Mpeg& m) {
        Mpeg::Reg* r = registro(m, p.a(1));
        const uint32_t au = p.a(2);
        if (!r || !p.valido4(au, 24)) return p.ret(MpValor);
        std::vector<uint8_t> d;
        int64_t pts, dts;
        if (!r->f.video(m.total && m.recebidos >= m.total, d, pts, dts)) return devolver(p, MpSemDados, 100);
        const uint32_t es = std::clamp(p.r32(au + 16), 1u, 2u);
        por_tempos(p, au, pts, dts, (uint32_t)d.size()), p.w32(au + 16, es);
        m.au[es] = std::move(d), m.au_pts[es] = pts;
        if (p.valido4(p.a(3))) p.w32(p.a(3), 1);
        devolver(p, 0, 100);
    });
}
void unidade_som(Psp& p, int tipo) {
    com(p, [&](Mpeg& m) {
        Mpeg::Reg* r = registro(m, p.a(1));
        const uint32_t au = p.a(2);
        if (!r || !p.valido4(au, 24)) return p.ret(MpValor);
        std::vector<uint8_t> d;
        int64_t pts, dts;
        const bool ok = tipo == FlxAtrac ? r->f.atrac(d, pts, dts) : r->f.d.size() >= 320 && r->f.pedaco(320, d, pts, dts);
        if (!ok) return p.ret(MpSemDados);
        const uint32_t es = p.r32(au + 16);
        if (uint8_t* q = p.ptr(es, (uint32_t)d.size())) std::memcpy(q, d.data(), d.size()), p.mudou(es, (uint32_t)d.size());
        por_tempos(p, au, pts, dts, (uint32_t)d.size());
        if (p.valido4(p.a(3))) p.w32(p.a(3), 0);
        devolver(p, 0, 100);
    });
}
void mudar_modo(Psp& p) {
    com(p, [&](Mpeg& m) {
        Mpeg::Reg* r = registro(m, p.a(1));
        if (!r) return p.ret(MpValor);
        r->pular = p.a(2) == 1;
        if (r->pular) r->f.limpar();
        p.ret(0);
    });
}

const Funcao kMpeg[] = {
    {"sceMpegInit", [](Psp& p) { devolver(p, 0, 700); }},
    {"sceMpegFinish", nada},
    {"sceMpegQueryMemSize", [](Psp& p) { p.ret(0x10000); }},
    {"sceMpegCreate", criar_mpeg},
    {"sceMpegDelete", [](Psp& p) {
        const uint32_t h = p.r32(p.a(0));
        if (!p.midia->video->mpeg.erase(h)) return p.ret(MpInst);
        devolver(p, 0, 35000);
    }},
    {"sceMpegRingbufferQueryMemSize", [](Psp& p) { p.ret(p.a(0) * 0x868); }},
    {"sceMpegRingbufferQueryPackNum", [](Psp& p) { p.ret(p.a(0) / 0x868); }},
    {"sceMpegRingbufferConstruct", [](Psp& p) {      // anel, pacotes, dados, tamanho, função, argumento
        Anel* r = anel(p, p.a(0));
        if (!r || (int)(p.a(1) * 0x868) > p.s(3)) return p.ret(MpArg);
        *r = {p.a(1), 0, 0, 0, kPacote, p.a(2), p.a(4), p.a(5), p.a(2) + p.a(1) * kPacote, 0, 0, p.c.ctx.regs[28]};
        p.ret(0);
    }},
    {"sceMpegRingbufferDestruct", nada},
    {"sceMpegRingbufferAvailableSize", [](Psp& p) {
        const Anel* r = anel(p, p.a(0));
        if (!r) return p.ret(MpArg);
        bool erro;
        const uint32_t n = livres(p, *r, erro);
        p.ret(erro ? (uint32_t)MpInst : n);
    }},
    {"sceMpegRingbufferPut", [](Psp& p) {           // anel, pacotes, livres
        const Anel* r = anel(p, p.a(0));
        if (!r) return p.ret(MpArg);
        bool erro;
        const int cabe = (int)livres(p, *r, erro), n = std::min({p.s(1), p.s(2), cabe});
        if (erro) return p.ret(MpInst);
        if (n <= 0) return p.ret(0);
        put_passo(p, p.a(0), (uint32_t)n, 0);
    }},
    {"sceMpegQueryStreamOffset", [](Psp& p) {       // número, cabeçalho, onde
        CabPsmf c;
        if (const uint8_t* b = p.ptr(p.a(1), 0x800)) c.d.assign(b, b + 0x800);
        if (!c.bom()) return p.w32(p.a(2), 0), p.ret(MpValor);
        if (std::memcmp(&c.d[4], "0012", 4) && std::memcmp(&c.d[4], "0013", 4) && std::memcmp(&c.d[4], "0014", 4) && std::memcmp(&c.d[4], "0015", 4))
            return p.w32(p.a(2), 0), p.ret(MpVersao);
        if (Mpeg* m = pelo_end(p, p.r32(p.a(0)))) m->total = c.tamanho() / kPacote;
        p.w32(p.a(2), c.inicio()), p.ret(0);
    }},
    {"sceMpegQueryStreamSize", [](Psp& p) {         // cabeçalho, onde
        CabPsmf c;
        if (const uint8_t* b = p.ptr(p.a(0), 0x800)) c.d.assign(b, b + 0x800);
        if (!c.bom()) return p.w32(p.a(1), 0), p.ret(MpValor);
        const uint32_t n = c.tamanho();
        if (n % kPacote) return p.w32(p.a(1), 0), p.ret(MpValor);
        p.w32(p.a(1), n), p.ret(0);
    }},
    {"sceMpegRegistStream", [](Psp& p) {            // número, tipo, canal
        com(p, [&](Mpeg& m) {
            uint32_t k = 0;
            while (registro(m, m.end + 0x12C0 + k * 0x440)) k++;
            m.regs.push_back({m.end + 0x12C0 + k * 0x440, (uint8_t)p.a(1), (uint8_t)(p.a(2) & 15), 0, {}});
            p.ret(m.regs.back().id);
        });
    }},
    {"sceMpegUnRegistStream", [](Psp& p) {
        com(p, [&](Mpeg& m) {
            std::erase_if(m.regs, [&](const Mpeg::Reg& r) { return r.id == p.a(1); });
            p.ret(0);
        });
    }},
    {"sceMpegMallocAvcEsBuf", [](Psp& p) {
        com(p, [&](Mpeg& m) {
            for (uint8_t k = 1; k <= 2; k++) if (!(m.buffers & k)) return void((m.buffers |= k, p.ret(k)));
            p.ret(0);
        });
    }},
    {"sceMpegFreeAvcEsBuf", [](Psp& p) { com(p, [&](Mpeg& m) { m.buffers &= (uint8_t)~p.a(1), p.ret(0); }); }},
    {"sceMpegQueryAtracEsSize", [](Psp& p) { com(p, [&](Mpeg&) { p.w32(p.a(1), 2112), p.w32(p.a(2), 8192), p.ret(0); }); }},
    {"sceMpegQueryPcmEsSize", [](Psp& p) { com(p, [&](Mpeg&) { p.w32(p.a(1), 320), p.w32(p.a(2), 320), p.ret(0); }); }},
    {"sceMpegInitAu", [](Psp& p) {                  // número, buffer, unidade
        com(p, [&](Mpeg&) {
            if (!p.valido4(p.a(2), 24)) return p.ret(MpValor);
            por_tempos(p, p.a(2), 0, 0, 0), p.w32(p.a(2) + 16, p.a(1)), p.ret(0);
        });
    }},
    {"sceMpegChangeGetAvcAuMode", mudar_modo}, {"sceMpegChangeGetAuMode", mudar_modo},
    {"sceMpegGetAvcAu", unidade_video},
    {"sceMpegGetAtracAu", [](Psp& p) { unidade_som(p, FlxAtrac); }},
    {"sceMpegGetPcmAu", [](Psp& p) { unidade_som(p, FlxPcm); }},
    {"sceMpegGetUserdataAu", [](Psp& p) { p.ret(MpSemDados); }},
    {"sceMpegAvcDecodeMode", [](Psp& p) {           // número, {modo, formato}
        com(p, [&](Mpeg& m) {
            if (const int f = (int)p.r32(p.a(1) + 4); p.valido4(p.a(1), 8) && f >= 0 && f <= 3) m.formato = f;
            p.ret(0);
        });
    }},
    {"sceMpegAvcDecode", [](Psp& p) {               // número, unidade, largura, onde*, saiu imagem*
        com(p, [&](Mpeg& m) {
            if (!decodificar(p, m, p.a(1))) return p.ret(MpAvc);
            const int l = p.s(2) > 0 ? p.s(2) : m.largura;
            if (m.tem) escrever_rgb(p, p.r32(p.a(3)), l, m.formato, planos(m.ultimo), 0, 0, m.ultimo.l, m.ultimo.a);
            p.w32(p.a(4), m.tem);
            devolver(p, 0, m.tem ? us_do_quadro(m.ultimo) : 2000);
        });
    }},
    {"sceMpegAvcDecodeStop", [](Psp& p) {           // número, largura, onde*, saiu imagem*
        com(p, [&](Mpeg& m) {
            const uint32_t n = parar(m, [&](uint32_t i) {
                escrever_rgb(p, p.r32(p.a(2) + i * 4), p.s(1) > 0 ? p.s(1) : m.largura, m.formato, planos(m.ultimo), 0, 0, m.ultimo.l, m.ultimo.a);
            });
            p.w32(p.a(3), n), devolver(p, 0, 500);
        });
    }},
    {"sceMpegAvcDecodeFlush", [](Psp& p) { com(p, [&](Mpeg& m) { m.dec.limpar(), m.tem = 0, p.ret(0); }); }},
    {"sceMpegAvcDecodeDetail", [](Psp& p) {
        com(p, [&](Mpeg& m) {
            const uint32_t e = p.a(1);
            if (!p.valido4(e, 52)) return p.ret(MpAvcValor);
            p.w32(e, 0);
            if (!m.tem) return p.ret(MpAvcValor);
            const uint32_t v[13] = {0, 1, (uint32_t)m.ultimo.l, (uint32_t)m.ultimo.a, 0, 0, 0, 0, 1, 0, m.end + 0xB480, 0, 0};
            for (uint32_t i = 0; i < 13; i++) p.w32(e + i * 4, v[i]);
            p.ret(0);
        });
    }},
    {"sceMpegAvcDecodeDetail2", [](Psp& p) { com(p, [&](Mpeg& m) { p.w32(p.a(1), m.end + 0xB300), p.ret(0); }); }},
    {"sceMpegAvcQueryYCbCrSize", [](Psp& p) {       // número, modo, largura, altura, onde
        const uint32_t l = p.a(2), a = p.a(3);
        if ((l & 15) || (a & 15) || l > 480 || a > 272) return p.ret(MpValor);
        p.w32(p.a(4), l * a * 3 / 2 + 128), p.ret(0);
    }},
    {"sceMpegAvcInitYCbCr", nada},
    {"sceMpegAvcDecodeYCbCr", [](Psp& p) {          // número, unidade, onde*, saiu imagem*
        com(p, [&](Mpeg& m) {
            if (!decodificar(p, m, p.a(1))) return p.ret(MpAvc);
            if (m.tem) guardar_yuv(p, p.r32(p.a(2)), m.ultimo);
            p.w32(p.a(3), m.tem), devolver(p, 0, m.tem ? us_do_quadro(m.ultimo) : 2000);
        });
    }},
    {"sceMpegAvcDecodeStopYCbCr", [](Psp& p) {      // número, onde*, saiu imagem*
        com(p, [&](Mpeg& m) {
            const uint32_t n = parar(m, [&](uint32_t i) { guardar_yuv(p, p.r32(p.a(1) + i * 4), m.ultimo); });
            p.w32(p.a(2), n), devolver(p, 0, 500);
        });
    }},
    {"sceMpegAvcCopyYCbCr", [](Psp& p) {            // número, destino, origem
        Planos q;
        uint32_t n = 0;
        if (ler_yuv(p, p.a(2), q, &n))
            if (uint8_t* d = p.ptr(p.a(1), n)) std::memmove(d, p.ptr(p.a(2), n), n), p.mudou(p.a(1), n);
        devolver(p, 0, 500);
    }},
    {"sceMpegAvcCsc", [](Psp& p) {                  // número, imagem, {x, y, largura, altura}, passo, destino
        com(p, [&](Mpeg& m) {
            Planos q;
            const uint32_t f = p.a(2);
            const int x = (int)p.r32(f), y = (int)p.r32(f + 4), l = (int)p.r32(f + 8), a = (int)p.r32(f + 12);
            if (!p.valido4(f, 16) || x < 0 || y < 0 || l < 0 || a < 0) return p.ret(MpArg);
            if (ler_yuv(p, p.a(1), q)) escrever_rgb(p, p.a(4), p.s(3) > 0 ? p.s(3) : m.largura, m.formato, q, x, y, l, a);
            devolver(p, 0, 1000);
        });
    }},
    {"sceMpegAtracDecode", [](Psp& p) {             // número, unidade, som, recomeçar
        com(p, [&](Mpeg& m) {
            const uint32_t au = p.a(1), n = p.r32(au + 20), es = p.r32(au + 16);
            const uint8_t* b = n >= 16 && n <= 2112 ? p.ptr(es, n) : nullptr;
            int16_t s[2048 * 2];
            uint8_t* d = p.ptr(p.a(2), sizeof s);
            if (!b || !d) return devolver(p, p.a(3) > 1 ? MpAtracParam : MpAtrac, 100);
            if (!som_atrac(m.som, b, n, p.a(3) == 1, s)) return devolver(p, MpAtrac, 200);
            std::memcpy(d, s, sizeof s), p.mudou(p.a(2), sizeof s);
            devolver(p, 0, 1500);
        });
    }},
    {"sceMpegFlushAllStream", [](Psp& p) {
        com(p, [&](Mpeg& m) {
            m.limpar_fluxos();
            if (Anel* r = anel(p, m.anel); m.anel && r) r->lido = r->escrito = r->usado = 0;
            p.ret(0);
        });
    }},
    {"sceMpegFlushStream", [](Psp& p) {
        com(p, [&](Mpeg& m) {
            Mpeg::Reg* r = registro(m, p.a(1));
            if (!r) return p.ret(MpValor);
            r->f.limpar(), p.ret(0);
        });
    }},
    // O buffer das unidades de vídeo de quem não usa o anel do sceMpeg (o MP4): um bloco de 128 KB na memória do jogo.
    {"sceMpegAvcResourceInit", [](Psp& p) {
        uint32_t& es = p.midia->video->avc_es;
        if (p.a(0) != 1) return p.ret(MpValor);
        if (es) return p.ret(MpRepetido);
        if (!(es = p.part_usuario.alocar(0x20000, false, "SceMpegAvcResource"))) return p.ret(ErrMemoria);
        devolver(p, 0, 100);
    }},
    {"sceMpegAvcResourceFinish", [](Psp& p) {
        uint32_t& es = p.midia->video->avc_es;
        if (es) p.part_usuario.soltar(es);
        es = 0, p.ret(0);
    }},
    {"sceMpegAvcResourceGetAvcDecTopAddr", [](Psp& p) { p.ret(p.midia->video->avc_es & 0xFFC00000); }},
    {"sceMpegAvcResourceGetAvcEsBuf", [](Psp& p) { p.ret(p.midia->video->avc_es); }},
};

// ------------------------------------------------------------------ sceMpegbase: a conversão de cores com as imagens em pedaços
// Quatro pedaços de brilho (coluna de 16 par ou ímpar, linha par ou ímpar) e quatro de cor na mesma ordem, com Cb e Cr alternados.
struct Pedacos {
    std::vector<uint8_t> b[8];
    int l = 0, a = 0;           // em blocos de 16
    uint8_t* y(int x, int y_) { return &b[(x >> 4 & 1) + 2 * (y_ & 1)][(size_t)((x >> 5) * 8 * a * 16 + (y_ >> 1) * 16 + (x & 15))]; }
    uint8_t* c(int x, int y_) { return &b[4 + (x >> 3 & 1) + 2 * (y_ & 1)][(size_t)((x >> 4) * 4 * a * 16 + (y_ >> 1) * 16 + (x & 7) * 2)]; }
    void tamanhos() {
        for (int i = 0; i < 8; i++) b[i].assign((size_t)((l + 1 - (i & 1)) / 2 * a * 16 * (i < 4 ? 8 : 4)), 0);
    }
};
const Quadro* imagem_me(Psp& p) {
    for (auto& [k, m] : p.midia->video->mpeg) if (!m->ultimo.d.empty()) return &m->ultimo;
    return nullptr;
}
bool ler_pedacos(Psp& p, uint32_t e, Pedacos& t) {      // {altura, largura, ?, ?, 8 endereços}
    t.a = (int)p.r32(e), t.l = (int)p.r32(e + 4);
    if (t.a <= 0 || t.l <= 0 || t.a > 36 || t.l > 45) return false;
    t.tamanhos();
    if (const uint32_t d = p.r32(e + 16) - kMe; d < 0x80000 + 8 * 0x200) {
        const Quadro* q = d < 0x80000 ? imagem_me(p) : &p.midia->video->me[(d - 0x80000) / 0x200];
        if (!q || q->d.empty()) return false;
        for (int y = 0; y < std::min(q->a, t.a * 16); y++)
            for (int x = 0; x < std::min(q->l, t.l * 16); x++) {
                *t.y(x, y) = q->y()[y * q->l + x];
                if (!((x | y) & 1)) t.c(x / 2, y / 2)[0] = q->cb()[y / 2 * (q->l / 2) + x / 2], t.c(x / 2, y / 2)[1] = q->cr()[y / 2 * (q->l / 2) + x / 2];
            }
        return true;
    }
    for (int i = 0; i < 8; i++)
        if (const uint8_t* b = t.b[i].empty() ? nullptr : p.ptr(p.r32(e + 16 + (uint32_t)i * 4), (uint32_t)t.b[i].size())) std::memcpy(t.b[i].data(), b, t.b[i].size());
    return true;
}
// Uma linha da saída. `segundo`: onde vão as linhas ímpares, separadas das pares.
template <class F> void converter(Psp& p, uint32_t dest, uint32_t segundo, int passo, bool so_pares, int l, int a, F&& ponto) {
    const int fmt = p.midia->video->csc_formato;
    const uint32_t bp = fmt == 3 ? 4 : 2, n = (uint32_t)std::min(l, passo) * bp;
    for (int impar = so_pares ? 0 : 1; impar >= 0; impar--)
        for (int y = impar; y < a; y += 2) {
            const uint32_t e = !segundo ? dest + (uint32_t)(y * passo) * bp : (impar ? segundo : dest) + (uint32_t)(y / 2 * passo) * bp;
            uint8_t* d = p.ptr(e, n);
            if (!d) return;
            for (int x = 0; x < (int)(n / bp); x++) por_ponto(d, x, fmt, ponto(x, y));
            p.mudou(e, n);
        }
}
void csc_avc(Psp& p, uint32_t dest, uint32_t segundo, int passo, uint32_t e, int x0, int y0, int l, int a) {
    Pedacos t;
    if (!p.valido4(e, 48) || !ler_pedacos(p, e, t)) return p.ret(ErrPonteiro);
    if (passo <= 0) passo = p.midia->video->csc_largura;
    l = std::min(l < 0 ? t.l * 16 : l, t.l * 16 - x0), a = std::min(a < 0 ? t.a * 16 : a, t.a * 16 - y0);
    converter(p, dest, segundo, passo, p.r32(e + 8) != 0, l, a, [&](int x, int y) {
        const uint8_t* c = t.c((x0 + x) / 2, (y0 + y) / 2);
        return cor(*t.y(x0 + x, y0 + y), c[0], c[1]);
    });
    devolver(p, 0, 1000);
}
const Funcao kBase[] = {
    {"sceMpegBaseCscInit", [](Psp& p) { p.midia->video->csc_largura = p.s(0) > 0 ? p.s(0) : 512, p.ret(0); }},
    {"sceMpegBaseCscSetPixelMode", [](Psp& p) { p.midia->video->csc_formato = (int)p.a(0) & 3, p.ret(0); }, 0, 0x0530BE4E},
    {"sceMpegBaseCscAvc", [](Psp& p) { csc_avc(p, p.a(0), p.a(1), p.s(2), p.a(3), 0, 0, -1, -1); }},
    {"sceMpegBaseCscAvcRange", [](Psp& p) {         // destino, segundo, {x, y, largura, altura} em blocos de 16, passo, imagem
        const uint32_t f = p.a(2);
        csc_avc(p, p.a(0), p.a(1), p.s(3), p.a(4), (int)p.r32(f) * 16, (int)p.r32(f + 4) * 16, (int)p.r32(f + 8) * 16, (int)p.r32(f + 12) * 16);
    }},
    {"sceMpegBaseYCrCbCopy", [](Psp& p) {           // destino, origem, 1 = linhas pares, 2 = ímpares
        Pedacos t;
        if (!p.valido4(p.a(0), 48) || !p.valido4(p.a(1), 48) || !ler_pedacos(p, p.a(1), t)) return p.ret(ErrPonteiro);
        for (uint32_t i = 0; i < 8; i++) {
            const uint32_t e = p.r32(p.a(0) + 16 + i * 4), n = (uint32_t)t.b[i].size();
            if (!(p.a(2) >> (i >> 1 & 1) & 1) || !n) continue;
            if (uint8_t* d = p.ptr(e, n)) std::memcpy(d, t.b[i].data(), n), p.mudou(e, n);
        }
        devolver(p, 0, 700);
    }},
    {"sceMpegBaseYCrCbCopyVme", [](Psp& p) {        // {altura, largura, ?, ?, 6 endereços}: brilho em duas metades, Cb e Cr de cada uma
        const uint32_t dst = p.a(0), src = p.a(1);
        if (!p.valido4(dst, 40) || !p.valido4(src, 40)) return p.ret(ErrPonteiro);
        const uint32_t a = p.r32(src), l = p.r32(src + 4), n = (l + ((l & 0x7F) == 0x50 ? 48 : 32)) * a / 2;
        if (a > 4096 || l > 4096 || n > 0x100000) return p.ret(ErrTamanhoG);
        for (uint32_t i = 0; i < 6; i++) {
            const uint32_t metade = i == 1 || i > 3 ? 2 : 1, t = i < 2 ? n : n / 4;
            const uint32_t e = p.r32(dst + 16 + i * 4);
            uint8_t* d = p.a(2) & metade ? p.ptr(e, t) : nullptr;
            if (const uint8_t* s = p.ptr(p.r32(src + 16 + i * 4), t); d && s) std::memmove(d, s, t), p.mudou(e, t);
        }
        devolver(p, 0, 500);
    }},
    {"sceMpegBaseCscVme", [](Psp& p) {              // destino, segundo, passo, imagem
        const uint32_t e = p.a(3);
        const int a = (int)p.r32(e) * 16, l = (int)p.r32(e + 4) * 16;
        if (!p.valido4(e, 40) || a <= 0 || l <= 0 || a > 1024 || l > 1024) return p.ret(ErrPonteiro);
        const uint8_t* b[6];
        for (uint32_t i = 0; i < 6; i++)
            if (!(b[i] = p.ptr(p.r32(e + 16 + i * 4), (uint32_t)(l * a) / (i < 2 ? 2 : 8)))) return p.ret(ErrPonteiro);
        converter(p, p.a(0), p.a(1), p.s(2) > 0 ? p.s(2) : p.midia->video->csc_largura, false, l, a, [&](int x, int y) {
            const int m = y & 1, c = y / 4 * (l / 2) + x / 2;
            return cor(b[m][y / 2 * l + x], b[2 + m * 2][c], b[3 + m * 2][c]);
        });
        devolver(p, 0, 1000);
    }},
};

// ------------------------------------------------------------------ scePsmf
// O número é um bloco do jogo; o cabeçalho fica guardado aqui, porque o jogo pode soltar o dele.
template <class F> void com_psmf(Psp& p, F&& f) {
    Video& v = *p.midia->video;
    auto it = v.psmf.find(p.a(0));
    if (it == v.psmf.end() && p.valido4(p.a(0), 32)) it = v.psmf.find(p.r32(p.a(0) + 28));     // o jogo copiou o bloco
    if (it == v.psmf.end()) return p.ret(0x80615001);
    f(it->second, v.psmf_atual[it->first]);
}
void abrir_psmf(Psp& p) {       // bloco, cabeçalho
    const uint32_t e = p.a(0), c = p.a(1);
    CabPsmf h;
    if (const uint8_t* b = p.ptr(c, 0x800)) h.d.assign(b, b + 0x800);
    if (!h.bom() || !p.valido4(e, 32)) return p.ret(PsRuim);
    const uint32_t n = std::clamp(h.inicio(), 0x800u, 0x10000u);
    if (const uint8_t* b = p.ptr(c, n)) h.d.assign(b, b + n);
    const uint32_t w[8] = {p.r32(c + 4), h.inicio(), c, h.tamanho(), h.inicio(), (uint32_t)h.fluxos(), 0, e};
    for (uint32_t i = 0; i < 8; i++) p.w32(e + i * 4, w[i]);
    p.midia->video->psmf[e] = std::move(h), p.midia->video->psmf_atual[e] = 0;
    p.ret(0);
}
void escolher_fluxo(Psp& p, int canal, int ordem) {
    com_psmf(p, [&](CabPsmf& c, int32_t& k) {
        const int n = c.procurar(p.s(1), canal, ordem);
        if (n < 0) return p.ret(PsId);
        k = n, p.w32(p.a(0) + 24, (uint32_t)n), p.ret(0);
    });
}
void por_entrada(Psp& p, uint32_t onde, const CabPsmf::Entrada& e) {
    p.w32(onde, e.indice), p.w32(onde + 4, e.foto), p.w32(onde + 8, e.pts), p.w32(onde + 12, e.pos), p.ret(0);
}
// A última entrada antes do tempo pedido; negativo = erro.
int entrada_do_tempo(const CabPsmf& c, int k, uint32_t t, CabPsmf::Entrada& e) {
    if (t < c.pts_ini()) return -1;
    const auto i = c.item(k);
    int r = -1;
    CabPsmf::Entrada x;
    for (uint32_t n = 0; c.entrada(i, n, x) && x.pts <= t; n++) e = x, r = (int)n;
    return r;
}
const Funcao kPsmf[] = {
    {"scePsmfSetPsmf", abrir_psmf},
    {"scePsmfVerifyPsmf", [](Psp& p) { const uint8_t* b = p.ptr(p.a(0), 0x100); p.ret(b && !std::memcmp(b, "PSMF", 4) ? 0 : (uint32_t)PsRuim); }},
    {"scePsmfQueryStreamOffset", [](Psp& p) {
        CabPsmf c;
        if (const uint8_t* b = p.ptr(p.a(0), 0x100)) c.d.assign(b, b + 0x100);
        p.w32(p.a(1), c.bom() ? c.inicio() : 0), p.ret(c.bom() ? 0 : (uint32_t)PsRuim);
    }},
    {"scePsmfQueryStreamSize", [](Psp& p) {
        CabPsmf c;
        if (const uint8_t* b = p.ptr(p.a(0), 0x100)) c.d.assign(b, b + 0x100);
        p.w32(p.a(1), c.bom() ? c.tamanho() : 0), p.ret(c.bom() ? 0 : (uint32_t)PsRuim);
    }},
    {"scePsmfGetPsmfVersion", [](Psp& p) { com_psmf(p, [&](CabPsmf& c, int32_t&) { uint32_t v; std::memcpy(&v, &c.d[4], 4), p.ret(v); }); }},
    {"scePsmfGetHeaderSize", [](Psp& p) { com_psmf(p, [&](CabPsmf& c, int32_t&) { p.w32(p.a(1), c.inicio()), p.ret(0); }); }},
    {"scePsmfGetStreamSize", [](Psp& p) { com_psmf(p, [&](CabPsmf& c, int32_t&) { p.w32(p.a(1), c.tamanho()), p.ret(0); }); }},
    {"scePsmfGetPresentationStartTime", [](Psp& p) { com_psmf(p, [&](CabPsmf& c, int32_t&) { p.w32(p.a(1), c.pts_ini()), p.ret(0); }); }},
    {"scePsmfGetPresentationEndTime", [](Psp& p) { com_psmf(p, [&](CabPsmf& c, int32_t&) { p.w32(p.a(1), c.pts_fim()), p.ret(0); }); }},
    {"scePsmfGetNumberOfStreams", [](Psp& p) { com_psmf(p, [&](CabPsmf& c, int32_t&) { p.ret((uint32_t)c.fluxos()); }); }},
    {"scePsmfGetNumberOfSpecificStreams", [](Psp& p) { com_psmf(p, [&](CabPsmf& c, int32_t&) { p.ret((uint32_t)c.contar(p.s(1))); }); }},
    {"scePsmfSpecifyStreamWithStreamType", [](Psp& p) { escolher_fluxo(p, p.s(2), -1); }},
    {"scePsmfSpecifyStreamWithStreamTypeNumber", [](Psp& p) { escolher_fluxo(p, -1, p.s(2) < 0 ? 1000 : p.s(2)); }},
    {"scePsmfSpecifyStream", [](Psp& p) {
        com_psmf(p, [&](CabPsmf& c, int32_t& k) {
            if (p.s(1) < 0 || p.s(1) >= c.fluxos()) return p.ret(PsId);
            k = p.s(1), p.w32(p.a(0) + 24, p.a(1)), p.ret(0);
        });
    }},
    {"scePsmfGetCurrentStreamType", [](Psp& p) {
        com_psmf(p, [&](CabPsmf& c, int32_t& k) { const auto i = c.item(k); p.w32(p.a(1), (uint32_t)i.tipo), p.w32(p.a(2), (uint32_t)i.canal), p.ret(0); });
    }},
    {"scePsmfGetCurrentStreamNumber", [](Psp& p) { com_psmf(p, [&](CabPsmf&, int32_t& k) { p.ret((uint32_t)k); }); }},
    {"scePsmfGetVideoInfo", [](Psp& p) {
        com_psmf(p, [&](CabPsmf& c, int32_t& k) {
            const auto i = c.item(k);
            if (i.tipo != FlxVideo) return p.ret(PsId);
            p.w32(p.a(1), i.x * 16u), p.w32(p.a(1) + 4, i.y * 16u), p.ret(0);
        });
    }},
    {"scePsmfGetAudioInfo", [](Psp& p) {
        com_psmf(p, [&](CabPsmf& c, int32_t& k) {
            const auto i = c.item(k);
            if (i.tipo != FlxAtrac && i.tipo != FlxPcm) return p.ret(PsId);
            p.w32(p.a(1), i.x), p.w32(p.a(1) + 4, i.y), p.ret(0);
        });
    }},
    {"scePsmfCheckEPMap", [](Psp& p) { com_psmf(p, [&](CabPsmf& c, int32_t& k) { p.ret(c.item(k).n_ep ? 0 : (uint32_t)PsAchar); }); }, 0, 0x971A3A90},
    {"scePsmfGetNumberOfEPentries", [](Psp& p) { com_psmf(p, [&](CabPsmf& c, int32_t& k) { p.ret(c.item(k).n_ep); }); }},
    {"scePsmfGetEPWithId", [](Psp& p) {             // bloco, número, onde
        com_psmf(p, [&](CabPsmf& c, int32_t& k) {
            CabPsmf::Entrada e;
            if (!c.entrada(c.item(k), p.a(1), e)) return p.ret(PsAchar);
            por_entrada(p, p.a(2), e);
        });
    }},
    {"scePsmfGetEPWithTimestamp", [](Psp& p) {      // bloco, tempo, onde
        com_psmf(p, [&](CabPsmf& c, int32_t& k) {
            CabPsmf::Entrada e;
            if (p.a(1) < c.pts_ini()) return p.ret(PsTempo);
            if (entrada_do_tempo(c, k, p.a(1), e) < 0) return p.ret(PsAchar);
            por_entrada(p, p.a(2), e);
        });
    }},
    {"scePsmfGetEPidWithTimestamp", [](Psp& p) {
        com_psmf(p, [&](CabPsmf& c, int32_t& k) {
            CabPsmf::Entrada e;
            if (p.a(1) < c.pts_ini()) return p.ret(PsTempo);
            const int n = entrada_do_tempo(c, k, p.a(1), e);
            p.ret(n < 0 ? (uint32_t)PsAchar : (uint32_t)n);
        });
    }},
    {"scePsmfGetNumberOfPsmfMarks", nada},
    {"scePsmfGetPsmfMark", [](Psp& p) { p.ret(PsAchar); }},
};

// ------------------------------------------------------------------ scePsmfPlayer
enum : uint32_t { TcNada = 0, TcCriado = 1, TcEspera = 2, TcTocando = 4, TcFim = 0x200 };
constexpr int kTick = 3003, kTickSom = 4180;    // um quadro de vídeo e um de som, em 1/90000 s
Tocador& tc(Psp& p) { return p.midia->video->t; }
bool abrir_arq(Psp& p, Tocador& t) {
    if (t.f) return true;
    std::unique_ptr<ArqAberto> f;
    if (p.io->abrir(p, t.caminho, 1, f)) return false;
    return t.f = std::move(f), true;
}
// Lê mais um pedaço do arquivo pela memória que o jogo deu ao tocador. Falso = acabou.
bool ler_mais(Psp& p, Tocador& t) {
    constexpr uint32_t kN = 32 * kPacote;
    if (t.lidos >= t.cab.tamanho() || !abrir_arq(p, t)) return false;
    const uint32_t onde = t.buf + 0x1000;
    t.f->pos = (uint64_t)t.desloc + t.cab.inicio() + t.lidos;
    const int64_t n = p.io->ler(p, *t.f, onde, std::min(kN, t.cab.tamanho() - t.lidos));
    if (n < kPacote) return t.lidos = t.cab.tamanho(), false;
    for (uint32_t k = 0; k + kPacote <= (uint64_t)n; k += kPacote, t.lidos += kPacote) {
        const bool ok = separar(p.ptr(onde + k, kPacote), [&](int id, int sub, const uint8_t* o, size_t tam, int64_t pts, int64_t dts) {
            if (do_tipo(FlxVideo, t.canal_v, id, sub)) t.v.por(o, tam, 0, pts, dts);
            else if (t.num_a >= 0 && do_tipo(FlxAtrac, t.canal_a, id, sub)) t.a.por(o, tam, 0, pts, dts);
        });
        if (!ok) return t.lidos = t.cab.tamanho(), false;
    }
    if (t.a.d.size() > (1u << 20)) t.a.andar(t.a.d.size() - (1u << 19));     // o jogo não quer o som
    return true;
}
// Garante uma imagem na fila. Falso = o vídeo acabou.
bool garantir(Psp& p, Tocador& t) {
    std::vector<uint8_t> au;
    int64_t pts, dts;
    while (t.dec.prontos.empty()) {
        if (t.v.video(t.lidos >= t.cab.tamanho(), au, pts, dts)) t.dec.decodificar(au, pts);
        else if (ler_mais(p, t) || !t.v.d.empty()) { if (t.lidos >= t.cab.tamanho() && t.v.d.size() <= 5) t.v.limpar(); }
        else if (!t.v_fim) t.v_fim = 1, t.dec.fim();
        else return false;
    }
    return true;
}
bool avancar(Psp& p, Tocador& t) {
    if (!garantir(p, t)) return false;
    t.ultimo = std::move(t.dec.prontos.front()), t.dec.prontos.pop_front();
    t.pts = t.ultimo.pts >= 0 ? t.ultimo.pts - t.cab.pts_ini() : t.pts + kTick;
    t.no_fim = !garantir(p, t);
    return true;
}
void recomecar(Tocador& t) {
    t.lidos = 0, t.v.limpar(), t.a.limpar(), t.v_fim = t.no_fim = 0, t.pts = -kTick, t.pts_som = 0;
    t.tiques = 0, t.dec.limpar(), t.som.fechar();
}
void terminar(Psp& p, Tocador& t) {
    if (!t.repetir) return void(t.estado = TcFim);
    recomecar(t), avancar(p, t);
}
template <class F> void com_tc(Psp& p, F&& f) {
    Tocador& t = tc(p);
    if (!t.estado || !p.r32(p.a(0)) || p.r32(p.a(0)) != t.end) return p.ret(TcEstado);
    f(t);
}
bool rodando(const Tocador& t) { return t.estado == TcTocando || t.estado == TcFim; }
void criar_tocador(Psp& p) {    // número*, {memória, tamanho, prioridade}
    Tocador& t = tc(p);
    const uint32_t onde = p.a(0), d = p.a(1), buf = p.r32(d), tam = p.r32(d + 4);
    const int pr = (int)p.r32(d + 8);
    if (t.estado) return p.ret(MpRepetido);
    p.w32(onde, 0);
    if (pr < 16 || pr >= 110) return p.ret(TcParam);
    if (tam < 0x285800) return p.ret(TcTamanho);
    p.midia->video->t.~Tocador(), new (&p.midia->video->t) Tocador;
    t.estado = TcCriado, t.buf = (buf + 63) & ~63u, t.end = t.buf + 0x10, t.prio = pr;
    p.w32(t.end, 0), p.w32(onde, t.end), devolver(p, 0, 20000);
}
void por_arquivo(Psp& p) {      // número, caminho, deslocamento (só nas do Offset)
    const uint32_t desl = p.a(2);
    com_tc(p, [&](Tocador& t) {
        if (t.estado != TcCriado) return p.ret(TcEstado);
        if (!p.a(1)) return p.ret(TcParam);
        t.caminho = p.txt(p.a(1)), t.desloc = desl, t.f.reset(), t.cab.d.clear();
        if (abrir_arq(p, t)) {
            const uint32_t onde = t.buf + 0x1000;
            t.f->pos = desl;
            int64_t n = p.io->ler(p, *t.f, onde, 0x800);
            if (n == 0x800) t.cab.d.assign(p.ptr(onde, 0x800), p.ptr(onde, 0x800) + 0x800);
            if (const uint32_t h = t.cab.bom() ? t.cab.inicio() : 0; h > 0x800 && h <= 0x10000) {
                t.f->pos = desl, n = p.io->ler(p, *t.f, onde, h);
                if (n == (int64_t)h) t.cab.d.assign(p.ptr(onde, h), p.ptr(onde, h) + h);
            }
        }
        if (!t.cab.bom()) return t.f.reset(), t.cab.d.clear(), devolver(p, ErrArgumento, 1000);
        t.estado = TcEspera, t.modo = 0, t.vel = 1, t.cod_v = t.num_v = t.cod_a = t.num_a = -1, devolver(p, 0, 10000);
    });
}
void sem_desloc(Psp& p) { p.c.ctx.regs[6] = 0, por_arquivo(p); }
void tocar(Psp& p) {            // número, {codec e número do vídeo, do som, modo, velocidade}, tempo inicial
    com_tc(p, [&](Tocador& t) {
        if (t.estado < TcEspera) return p.ret(TcEstado);
        const uint32_t d = p.a(1);
        const int cv = (int)p.r32(d), nv = (int)p.r32(d + 4), cs = (int)p.r32(d + 8), ns = (int)p.r32(d + 12), modo = (int)p.r32(d + 16);
        const int nvid = t.cab.contar(FlxVideo), nsom = t.cab.contar(FlxSom), pts = p.s(2);
        const auto iv = t.cab.item(t.cab.procurar(FlxVideo, -1, std::max(nv, 0)));
        if (modo < 0 || modo > (iv.n_ep ? 5 : 3)) return p.ret(TcParam);
        if (pts && (pts < 0 || !iv.n_ep || (uint32_t)pts > t.cab.pts_fim() - t.cab.pts_ini())) return p.ret(TcParam);
        if (cv != 0 && cv != 0x0E) return p.ret(TcCodec);
        if (nsom && cs != 1 && cs != 0x0F) return p.ret(TcCodec);
        if (nv < 0 || nv >= nvid || (nsom && (ns < 0 || ns >= nsom))) return p.ret(TcFluxo);
        recomecar(t);
        t.modo = modo, t.vel = (int)p.r32(d + 20), t.cod_v = 0, t.num_v = nv, t.canal_v = iv.canal;
        t.cod_a = nsom ? 1 : -1, t.num_a = nsom ? ns : -1, t.canal_a = nsom ? t.cab.item(t.cab.procurar(FlxSom, -1, ns)).canal : 0;
        t.estado = TcTocando, t.pronto = 0, t.esquenta = 0, t.passo = 0, t.tiques_som = 0;
        if (pts) {      // decodifica do ponto de entrada até o tempo pedido
            CabPsmf::Entrada e;
            const int k = t.cab.procurar(FlxVideo, -1, nv);
            if (entrada_do_tempo(t.cab, k, t.cab.pts_ini() + (uint32_t)pts, e) >= 0 && (uint64_t)e.pos * kPacote < t.cab.tamanho())
                t.lidos = e.pos * kPacote, t.pts = (int64_t)e.pts - t.cab.pts_ini() - kTick;
            for (int i = 0; i < 1000 && t.pts + kTick < pts && avancar(p, t); i++) {}
        }
        p.gastar_us(1000), p.ret(0);
    });
}
bool esquentou(Psp& p, Tocador& t) {
    if (t.pronto) return true;
    if (++t.esquenta < 3) return false;
    if (!avancar(p, t)) return t.estado = TcFim, false;
    return t.pronto = 1, t.tiques = 0, true;
}
void dar_video(Psp& p) {        // número, {largura, onde, tempo}
    com_tc(p, [&](Tocador& t) {
        const uint32_t d = p.a(1);
        if (!rodando(t)) return p.ret(TcEstado);
        if (!esquentou(p, t)) return p.ret(TcSemDados);
        int l = (int)p.r32(d);
        const uint32_t e = p.r32(d + 4);
        if (l < 0) return p.ret(0x80000023);
        if (!e) return p.ret(ErrPonteiro);
        if (!l) l = 512;
        l &= ~1;
        if (l < t.ultimo.l) return p.ret(ErrValor);
        const uint32_t passo = t.modo == 1 ? 6 : 2;
        bool andou = false;
        if (t.estado == TcTocando && (t.modo == 2 || t.modo == 3 ? t.passo != 0 : t.tiques >= passo)) {
            // O jogo toca o som no ritmo dele: o vídeo espera ou pula uma imagem quando se afasta demais.
            const bool ouve = t.num_a >= 0 && t.tiques_som < 60 && t.pts_som > 0 && t.modo == 0;
            const int64_t dif = t.pts + kTick - t.pts_som;
            if (t.no_fim) { if (t.tiques >= passo) terminar(p, t); }
            else if (!ouve || dif < 5 * kTick) {
                andou = avancar(p, t);
                for (int i = 0; i < (t.modo >= 4 ? 3 : ouve && dif < -4 * kTick ? 1 : 0) && !t.no_fim; i++) avancar(p, t);
            }
            t.tiques = 0, t.passo = 0;
        }
        escrever_rgb(p, e, l, t.formato, planos(t.ultimo), 0, 0, t.ultimo.l, t.ultimo.a);
        p.w32(d + 8, (uint32_t)t.pts), devolver(p, 0, andou ? 1500 : 500);
    });
}
void dar_som(Psp& p) {          // número, 8192 bytes
    com_tc(p, [&](Tocador& t) {
        if (!rodando(t)) return p.ret(TcEstado);
        if (t.num_a < 0 || t.estado != TcTocando || (!t.pronto && !t.esquenta) || t.modo) return p.ret(TcSemDados);
        std::vector<uint8_t> q;
        int64_t pts, dts;
        while (!t.a.atrac(q, pts, dts)) if (!ler_mais(p, t)) return p.ret(TcSemDados);
        int16_t s[2048 * 2] = {};
        som_atrac(t.som, q.data(), (uint32_t)q.size(), false, s);
        if (uint8_t* d = p.ptr(p.a(1), sizeof s)) std::memcpy(d, s, sizeof s), p.mudou(p.a(1), sizeof s);
        t.pts_som = pts >= 0 ? pts - t.cab.pts_ini() + kTickSom : t.pts_som + kTickSom, t.tiques_som = 0;
        devolver(p, 0, 1500);
    });
}
void escolher_som(Psp& p, int n) {
    com_tc(p, [&](Tocador& t) {
        const int tem = t.cab.contar(FlxSom);
        if (t.estado != TcTocando) return p.ret(TcEstado);
        if (tem < 2) return p.ret(TcCodec);
        if (n >= tem) return p.ret(TcFluxo);
        t.num_a = n < 0 ? (t.num_a + 1) % tem : n, t.canal_a = t.cab.item(t.cab.procurar(FlxSom, -1, t.num_a)).canal;
        t.a.limpar(), p.ret(0);
    });
}
void qual_fluxo(Psp& p, bool som) {
    com_tc(p, [&](Tocador& t) {
        if (t.estado < TcEspera) return p.ret(TcEstado);
        p.w32(p.a(1), (uint32_t)(som ? t.cod_a : t.cod_v)), p.w32(p.a(2), (uint32_t)(som ? t.num_a : t.num_v)), p.ret(0);
    });
}
void escolher_video(Psp& p) { com_tc(p, [&](Tocador& t) { p.ret(t.estado == TcTocando ? TcCodec : TcEstado); }); }

const Funcao kTocador[] = {
    {"scePsmfPlayerCreate", criar_tocador},
    {"scePsmfPlayerDelete", [](Psp& p) {
        com_tc(p, [&](Tocador& t) { t.~Tocador(), new (&t) Tocador, p.w32(p.a(0), 0), devolver(p, 0, 20000); });
    }},
    {"scePsmfPlayerSetTempBuf", [](Psp& p) {
        com_tc(p, [&](Tocador& t) { p.ret(t.estado != TcCriado ? TcEstado : p.a(2) < 0x10000 ? (uint32_t)TcParam : 0); });
    }},
    {"scePsmfPlayerSetPsmf", sem_desloc}, {"scePsmfPlayerSetPsmfCB", sem_desloc},
    {"scePsmfPlayerSetPsmfOffset", por_arquivo}, {"scePsmfPlayerSetPsmfOffsetCB", por_arquivo},
    {"scePsmfPlayerReleasePsmf", [](Psp& p) {
        com_tc(p, [&](Tocador& t) {
            if (t.estado < TcEspera) return p.ret(TcEstado);
            t.f.reset(), recomecar(t), t.estado = TcCriado, devolver(p, 0, 3000);
        });
    }},
    {"scePsmfPlayerGetPsmfInfo", [](Psp& p) {
        com_tc(p, [&](Tocador& t) {
            if (t.estado < TcEspera) return p.ret(TcEstado);
            const uint32_t v[5] = {t.cab.pts_fim() - t.cab.pts_ini() - kTick, (uint32_t)t.cab.contar(FlxVideo), (uint32_t)t.cab.contar(FlxAtrac),
                                   (uint32_t)t.cab.contar(FlxPcm), 1};
            for (uint32_t i = 0; i < 5; i++) p.w32(p.a(1) + i * 4, v[i]);
            p.ret(0);
        });
    }},
    {"scePsmfPlayerGetAudioOutSize", [](Psp& p) { com_tc(p, [&](Tocador&) { p.ret(8192); }); }},
    {"scePsmfPlayerGetCurrentStatus", [](Psp& p) { com_tc(p, [&](Tocador& t) { p.ret(t.estado); }); }},
    {"scePsmfPlayerStart", tocar},
    {"scePsmfPlayerStop", [](Psp& p) {
        com_tc(p, [&](Tocador& t) {
            if (!rodando(t)) return p.ret(TcEstado);
            recomecar(t), t.pronto = 0, t.estado = TcEspera, p.gastar_us(1000), p.ret(0);
        });
    }},
    {"scePsmfPlayerBreak", [](Psp& p) { com_tc(p, [&](Tocador&) { p.ret(0); }); }},
    {"scePsmfPlayerUpdate", [](Psp& p) {
        com_tc(p, [&](Tocador& t) {
            if (!rodando(t)) return p.ret(TcEstado);
            t.tiques++, t.tiques_som++;
            const Thread* th = p.eu();
            if (t.estado == TcTocando && t.pronto && t.no_fim && t.tiques >= 2 && t.modo != 2 && t.modo != 3 && (!th || t.prio <= th->prio)) terminar(p, t);
            p.ret(0);
        });
    }},
    {"scePsmfPlayerGetVideoData", dar_video},
    {"scePsmfPlayerGetAudioData", dar_som},
    {"scePsmfPlayerGetCurrentPts", [](Psp& p) {
        com_tc(p, [&](Tocador& t) {
            if (t.estado < TcEspera) return p.ret(TcEstado);
            if (!t.pronto) return p.ret(TcSemDados);
            p.w32(p.a(1), (uint32_t)t.pts), p.ret(0);
        });
    }},
    {"scePsmfPlayerConfigPlayer", [](Psp& p) {      // número, 0 = repetir ou 1 = formato dos pontos, valor
        com_tc(p, [&](Tocador& t) {
            const int v = p.s(2);
            if (p.a(1) > 1) return p.ret(TcFluxo);
            if (p.a(1) ? v < -1 || v > 3 : v != 0 && v != 1) return p.ret(TcParam);
            if (p.a(1)) t.formato = v < 0 ? 3 : v;
            else t.repetir = !v;
            p.ret(0);
        });
    }},
    {"scePsmfPlayerGetCurrentPlayMode", [](Psp& p) { com_tc(p, [&](Tocador& t) { p.w32(p.a(1), (uint32_t)t.modo), p.w32(p.a(2), (uint32_t)t.vel), p.ret(0); }); }},
    {"scePsmfPlayerChangePlayMode", [](Psp& p) {
        com_tc(p, [&](Tocador& t) {
            const int m = p.s(1);
            if (!rodando(t)) return p.ret(TcEstado);
            if (m < 0 || m > 5) return p.ret(TcFluxo);
            if (m > 3 && !t.cab.item(t.cab.procurar(FlxVideo, -1, 0)).n_ep) return p.ret(TcCodec);
            t.modo = m, t.passo = m == 2, p.ret(0);
        });
    }},
    {"scePsmfPlayerGetCurrentVideoStream", [](Psp& p) { qual_fluxo(p, false); }},
    {"scePsmfPlayerGetCurrentAudioStream", [](Psp& p) { qual_fluxo(p, true); }},
    {"scePsmfPlayerSelectVideo", escolher_video}, {"scePsmfPlayerSelectSpecificVideo", escolher_video},
    {"scePsmfPlayerSelectAudio", [](Psp& p) { escolher_som(p, -1); }},
    {"scePsmfPlayerSelectSpecificAudio", [](Psp& p) { escolher_som(p, p.s(2) < 0 ? 1000 : p.s(2)); }},
};
}  // namespace

uint32_t por_no_me(Psp& p, uint32_t i) { return kMeCodec + p.midia->video->me_prox % 8 * 0x200 + i * 0x40; }
void guardar_no_me(Psp& p, Quadro&& q) { p.midia->video->me[p.midia->video->me_prox++ % 8] = std::move(q); }

void mpeg_put_volta(Psp& p, const uint32_t* w, uint32_t r) {
    if (w[4]) return mp4_volta(p, w, r);
    Anel* a = anel(p, w[0]);
    if (!a || (int)r <= 0) return p.ret(w[2] ? w[2] : r);
    r = std::min(r, w[3]);
    if (Mpeg* m = pelo_end(p, p.r32(a->mpeg))) m->receber(p, a->dados + a->escrito % std::max(a->total, 1u) * kPacote, r);
    a->escrito = (a->escrito + r) % std::max(a->total, 1u), a->lido = a->escrito;
    put_passo(p, w[0], w[1] - r, w[2] + r);
}

void registrar_videos(Psp& p) {
    PSP_FUNCS(p, "sceMpeg", kMpeg);
    PSP_FUNCS(p, "sceMpegbase", kBase);
    PSP_FUNCS(p, "scePsmf", kPsmf);
    PSP_FUNCS(p, "scePsmfPlayer", kTocador);
    registrar_mp4(p);
}
}  // namespace rhemu::psp
