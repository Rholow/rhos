// RH-Emu — PSP: sceAtrac3plus (som ATRAC3 e ATRAC3+ dos jogos) e as vozes de ATRAC3 do sceSasCore.
// O estado de cada número (posições, anel de leitura, repetição) mora no contexto que a biblioteca da Sony deixa o jogo ver
// (_sceAtracGetContextAddress): os jogos que tocam ATRAC3 pelo sceSas leem e mudam esses campos.
#include <algorithm>
#include <cstring>

#include "midia.hpp"

namespace rhemu::psp {
namespace {
enum : uint32_t {
    AtParam = 0x80630002, AtSemId = 0x80630003, AtCodec = 0x80630004, AtId = 0x80630005, AtFormato = 0x80630006, AtTipo = 0x80630007, AtFato = 0x80630008,
    AtTudo = 0x80630009, AtSemDados = 0x80630010, AtCurto = 0x80630011, AtFaltaSegundo = 0x80630012, AtPrimeiro = 0x80630016, AtSegundo = 0x80630017,
    AtDemais = 0x80630018, AtNaoMono = 0x80630019, AtSemLaco = 0x80630021, AtSemSegundo = 0x80630022, AtVazio = 0x80630023, AtFim = 0x80630024,
    AtPosicao = 0x80630015, AtBaixo = 0x80630031, AtNoSas = 0x80630040,
};
enum : uint8_t { StNada = 0, StPedido = 1, StTudo = 2, StMetade = 3, StFluxo = 4, StLaco = 5, StLacoResto = 6, StBaixo = 8, StSas = 0x10 };

// A segunda metade do contexto (128 bytes), no formato da memória do PSP.
struct Info {
    int32_t pos, fim, laco_ini, laco_fim, primeira;     // em amostras do arquivo inteiro
    uint8_t pular, estado, qual, canais;
    uint16_t bloco, codec;
    uint32_t dados, no_arq, fim_dados;                  // em bytes do arquivo
    int32_t lacos;
    uint32_t tem, no_buf, no_seg;
    uint32_t buf, seg, buf_n, seg_n;
    uint32_t zero[13], id;
};
static_assert(sizeof(Info) == 128);

struct At {
    Psp& p;
    uint32_t id;
    Info& i;
    uint32_t* c;            // a primeira metade: o contexto do sceAudiocodec
    DecAtrac& dec;

    uint32_t passo() const { return i.codec == 0x1000 ? 2048 : 1024; }
    uint32_t atraso() const { return i.codec == 0x1000 ? 0x170 : 0x45; }
    bool fluxo() const { return i.estado >= StFluxo && i.estado <= StLacoResto; }
    bool tem_laco() const { return i.laco_fim > 0; }
    uint32_t fim_laco_arq() const { return i.dados + ((uint32_t)i.laco_fim / passo() + 1) * i.bloco; }
    uint32_t ini_laco_arq() const { return i.dados + ((uint32_t)i.laco_ini / passo() - 1) * i.bloco; }
    // O anel: na primeira passada os dados começam depois do cabeçalho; nas outras, no começo do buffer.
    uint32_t fim_primeira() const { return i.buf_n > i.dados ? i.dados + (i.buf_n - i.dados) / i.bloco * i.bloco : i.dados; }
    uint32_t fim_anel() const { return i.buf_n / i.bloco * i.bloco; }
    bool primeira_passada() const { return i.no_buf == i.no_arq && i.no_buf >= i.dados && (i.no_buf - i.dados) % i.bloco == 0; }
    uint32_t fim_atual() const { return primeira_passada() ? fim_primeira() : fim_anel(); }
    // Posição no arquivo do próximo byte que falta pedir.
    uint32_t falta() const {
        uint32_t q = i.no_arq + i.tem;
        if ((i.estado == StLaco || i.estado == StLacoResto) && !i.qual) {
            const uint32_t f = fim_laco_arq(), v = ini_laco_arq();
            if (q >= f && f > v) q = v + (q - f) % (f - v);
        }
        return q;
    }
    uint32_t limite() const { return (i.estado == StLaco || i.estado == StLacoResto) && !i.qual ? fim_laco_arq() : i.fim_dados; }
    void espaco(uint32_t& onde, uint32_t& livre, uint32_t& arq) const {
        onde = i.buf, livre = 0, arq = 0;
        if (i.estado == StMetade) {
            const uint32_t l = i.dados + i.tem;
            if (l < i.fim_dados) onde = i.buf + l, livre = i.fim_dados - l, arq = l;
            return;
        }
        if (!fluxo() || i.qual) return;
        if (i.estado == StFluxo && i.no_arq + i.tem >= i.fim_dados) return;
        const uint32_t f = fim_atual();
        uint32_t w = i.no_buf + i.tem;
        const uint32_t l = w >= f ? (w -= f, i.no_buf > w ? i.no_buf - w : 0) : f - w;
        arq = falta();
        onde = i.buf + w, livre = std::min(l, limite() - arq);
    }
    int32_t sobra() const {
        if (i.estado == StTudo) return -1;
        if (i.estado == StMetade) return (int32_t)((i.dados + i.tem - std::min(i.no_arq, i.dados + i.tem)) / i.bloco) - i.pular;
        if (i.estado == StFluxo && i.no_arq + i.tem >= i.fim_dados) return -2;
        if (i.qual || (i.estado == StLacoResto && i.pos > i.laco_fim)) return -2;
        if (i.estado != StFluxo && !i.lacos && i.no_arq + i.tem >= fim_laco_arq()) return -3;
        const uint32_t f = fim_laco_arq(), v = ini_laco_arq(), q = i.no_arq + i.tem;
        // Cada volta já lida gasta um quadro só para preparar o decodificador.
        const int32_t voltas = i.estado != StFluxo && q > f && f > v ? (int32_t)((q - f - 1) / (f - v)) + 1 : 0;
        return std::max(0, (int32_t)(i.tem / i.bloco) - i.pular - voltas);
    }
    int32_t proximas() const {
        return i.pos > i.fim ? 0 : std::min<int32_t>((int32_t)(passo() - (uint32_t)i.pos % passo()), i.fim + 1 - i.pos);
    }
    bool abrir_dec() {
        const bool mono = i.codec == 0x1001 && !junto() && (i.bloco == 0xC0 || i.bloco == 0x98);
        return dec.abrir(i.codec == 0x1000, i.codec == 0x1000 ? i.canais : mono ? 1 : 2, i.bloco, junto());
    }
    bool junto() const { return c[11] != 0; }
    // Decodifica o próximo quadro e anda. 0, ou o erro.
    uint32_t um_quadro(int16_t* sai) {
        uint32_t e = i.buf + i.no_arq;
        if (i.estado == StMetade && i.no_arq + i.bloco > i.dados + i.tem) return AtVazio;
        if (fluxo()) {
            if (i.tem < i.bloco) return AtVazio;
            e = i.qual ? i.seg + i.no_seg : i.buf + i.no_buf;
        }
        c[6] = e;
        const uint8_t* b = p.ptr(e, i.bloco);
        if (!dec.aberto()) abrir_dec();
        const bool ok = b && dec.quadro(b, sai, 2);
        c[2] = ok ? 0 : i.codec == 0x1000 ? 0x20A : 0x182;
        if (!ok) return AtParam;
        andar();
        return 0;
    }
    void andar() {
        if (fluxo()) {
            const uint32_t f = fim_atual();
            i.tem -= i.bloco;
            if (i.qual) i.no_seg += i.bloco;
            else if ((i.no_buf += i.bloco) >= f) i.no_buf = 0;
        }
        i.no_arq += i.bloco;
    }
};

bool tem_ctx(Psp& p, uint32_t id) { return id < 6 && p.midia->at_tipo[id] && p.midia->at_usado[id]; }
At at(Psp& p, uint32_t id) {
    uint8_t* b = p.ptr(kCtxAtrac + id * 256, 256);
    return {p, id, *reinterpret_cast<Info*>(b + 128), reinterpret_cast<uint32_t*>(b), p.midia->at[id]};
}
// Chama `f` se o número existe e tem dados; se não, devolve o erro certo.
template <class F>
void com(Psp& p, F f) {
    if (!tem_ctx(p, p.a(0))) return p.ret(AtId);
    At a = at(p, p.a(0));
    if (a.i.estado == StNada || a.i.estado == StPedido) return p.ret(AtSemDados);
    if (a.i.estado == StBaixo) return p.ret(AtBaixo);
    if (a.i.estado == StSas) return p.ret(AtNoSas);
    f(a);
}
void w(Psp& p, uint32_t e, uint32_t v) { if (p.valido4(e)) p.w32(e, v); }

// O tamanho do segundo buffer é o único campo que a biblioteca não limpa.
void limpar(At& a) {
    const uint32_t n = a.i.seg_n;
    std::memset(a.c, 0, 128), a.i = {}, a.i.seg_n = n;
}
int novo(Psp& p, uint32_t codec) {
    for (int i = 0; i < 6; i++)
        if (p.midia->at_tipo[i] == codec && !p.midia->at_usado[i]) {
            p.midia->at_usado[i] = 1, p.midia->at_canais[i] = 2, p.midia->at[i].fechar();
            At a = at(p, (uint32_t)i);
            limpar(a);
            a.i.estado = StPedido, a.i.codec = (uint16_t)codec, a.i.id = (uint32_t)i;
            return i;
        }
    return -1;
}
void soltar(Psp& p, uint32_t id) { p.midia->at_usado[id] = 0, p.midia->at[id].fechar(); }

// O que o cabeçalho do arquivo (RIFF ou AA3) diz.
struct Arquivo {
    uint32_t codec = 0, canais = 0, bloco = 0, junto = 0, dados = 0, dados_n = 0, amostras = 0, inicio = 0;
    int32_t laco_ini = -1, laco_fim = -1;
    bool tem_fato = false;
};
uint32_t ler_riff(Psp& p, uint32_t e, uint32_t n, Arquivo& f) {
    if (n < 12 || !p.ptr(e, n)) return n < 12 ? AtCurto : AtFormato;
    if (p.r32(e) != 0x46464952 || p.r32(e + 8) != 0x45564157) return AtFormato;
    for (uint32_t q = 12; q + 8 <= n;) {
        const uint32_t id = p.r32(e + q), t = p.r32(e + q + 4), d = e + q + 8;
        if (id == 0x61746164) { f.dados = q + 8, f.dados_n = t; break; }
        if (q + 8 + (uint64_t)t > n) break;
        if (id == 0x20746D66 && t >= 32) {
            const uint32_t tipo = p.r16(d);
            f.codec = tipo == 0xFFFE ? 0x1000 : tipo == 0x270 ? 0x1001 : 0, f.canais = p.r16(d + 2), f.bloco = p.r16(d + 12);
            if (f.codec == 0x1001) f.junto = p.r16(d + 24);
        } else if (id == 0x74636166) {
            f.tem_fato = true;
            if (t >= 4) f.amostras = p.r32(d);
            if (t >= 8) f.inicio = p.r32(d + 4);
        } else if (id == 0x6C706D73 && t >= 60 && p.r32(d + 28)) {
            f.laco_ini = (int32_t)p.r32(d + 44), f.laco_fim = (int32_t)p.r32(d + 48);
            if (f.laco_ini < 0 || f.laco_ini >= f.laco_fim) return AtFato;
        }
        q += 8 + ((t + 1) & ~1u);
    }
    if (!f.codec || !f.bloco || !f.dados || f.canais < 1 || f.canais > 2) return AtFormato;
    return 0;
}
uint32_t ler_aa3(Psp& p, uint32_t e, uint32_t n, uint32_t arquivo, Arquivo& f) {
    if (n < 10 || !p.ptr(e, n)) return n < 10 ? AtCurto : AtFormato;
    uint32_t q = 0;
    if ((p.r8(e) == 'e' || p.r8(e) == 'I') && (p.r8(e + 1) == 'a' || p.r8(e + 1) == 'D') && p.r8(e + 2) == '3')
        q = 10 + ((p.r8(e + 6) & 0x7Fu) << 21 | (p.r8(e + 7) & 0x7Fu) << 14 | (p.r8(e + 8) & 0x7Fu) << 7 | (p.r8(e + 9) & 0x7Fu));
    if (q + 96 > n || p.r8(e + q) != 'E' || p.r8(e + q + 1) != 'A' || p.r8(e + q + 2) != '3') return AtFormato;
    const uint32_t k = p.r8(e + q + 33) << 16 | p.r8(e + q + 34) << 8 | p.r8(e + q + 35);
    if (p.r8(e + q + 32) == 0) f.codec = 0x1001, f.canais = 2, f.bloco = (k & 0x3FF) * 8, f.junto = k >> 17 & 1;
    else if (p.r8(e + q + 32) == 1) f.codec = 0x1000, f.canais = k >> 10 & 7, f.bloco = (k & 0x3FF) * 8 + 8;
    if (!f.codec || !f.bloco || f.canais < 1 || f.canais > 2) return AtFormato;
    f.dados = q + 96, f.dados_n = arquivo > f.dados ? arquivo - f.dados : 0;
    return 0;
}
uint32_t conferir(Arquivo& f) {
    const uint32_t passo = f.codec == 0x1000 ? 2048 : 1024, atraso = f.codec == 0x1000 ? 0x170 : 0x45;
    if (!f.inicio) f.inicio = passo;
    const uint64_t cabem = (uint64_t)(f.dados_n / f.bloco) * passo;
    if (!f.tem_fato) f.amostras = cabem > f.inicio + atraso ? (uint32_t)(cabem - f.inicio - atraso) : 0;
    return (uint64_t)f.amostras + f.inicio + atraso > cabem ? (uint32_t)AtFato : 0;
}
uint32_t montar(Psp& p, uint32_t id, const Arquivo& f, uint32_t buf, uint32_t tem, uint32_t buf_n) {
    At a = at(p, id);
    Info& i = a.i;
    limpar(a);
    i.id = id, i.codec = (uint16_t)f.codec, i.canais = (uint8_t)f.canais, i.bloco = (uint16_t)f.bloco, i.buf = buf, i.buf_n = buf_n;
    a.c[11] = f.junto;
    i.dados = f.dados, i.fim_dados = f.dados + f.dados_n;
    i.primeira = (int32_t)(f.inicio + a.atraso()), i.fim = (int32_t)f.amostras + i.primeira - 1;
    if (f.laco_fim > 0) i.laco_ini = f.laco_ini + (int32_t)a.atraso(), i.laco_fim = std::min(f.laco_fim + (int32_t)a.atraso(), i.fim);
    i.pos = i.primeira;
    const uint32_t antes = (uint32_t)i.pos / a.passo();
    i.pular = (uint8_t)std::min(antes, 2u), i.no_arq = f.dados + (antes - i.pular) * f.bloco;
    if (tem >= i.fim_dados) i.estado = StTudo;
    else if (buf_n >= i.fim_dados) i.estado = StMetade;
    else i.estado = !a.tem_laco() ? StFluxo : i.laco_fim >= i.fim ? StLaco : StLacoResto;
    tem = std::min(tem, i.fim_dados);
    i.no_buf = i.dados, i.tem = tem > i.dados ? tem - i.dados : 0;
    if (a.fluxo()) {
        i.no_buf = i.no_arq, i.tem = tem > i.no_arq ? tem - i.no_arq : 0;
    }
    if (!a.abrir_dec()) return AtFormato;
    uint32_t r = 0;
    for (; i.pular && !r; i.pular -= !r) r = a.um_quadro(nullptr);
    // A sobra do fim do buffer (menos de um quadro) vai para o começo dele, onde o resto do quadro chega depois.
    if (a.fluxo())
        if (uint8_t* b = p.ptr(buf, buf_n)) std::memmove(b, b + a.fim_primeira(), buf_n - a.fim_primeira());
    return r == AtVazio ? 0 : r;
}
// As doze funções que recebem os dados do jogo são esta. id < 0 = escolhe um número.
void definir(Psp& p, int id, uint32_t buf, uint32_t tem, uint32_t buf_n, bool mono, bool aa3 = false, uint32_t arquivo = 0) {
    const bool novo_id = id < 0;
    if (!novo_id && !tem_ctx(p, (uint32_t)id)) return p.ret(AtId);
    if (!novo_id && at(p, (uint32_t)id).i.estado == StSas) return p.ret(AtNoSas);
    if (tem > buf_n) return p.ret(AtCurto);
    Arquivo f;
    if (const uint32_t r = aa3 ? ler_aa3(p, buf, tem, arquivo, f) : ler_riff(p, buf, tem, f)) return p.ret(r);
    if (!novo_id && p.midia->at_tipo[id] != f.codec) return p.ret(AtTipo);
    if (mono && f.canais != 1) return p.ret(AtNaoMono);
    if (const uint32_t r = conferir(f)) return p.ret(r);
    if (novo_id && (id = novo(p, f.codec)) < 0) return p.ret(AtSemId);
    p.midia->at_canais[id] = mono ? 1 : 2;
    const uint32_t r = montar(p, (uint32_t)id, f, buf, tem, buf_n);
    if (r && novo_id) soltar(p, (uint32_t)id);
    devolver(p, r ? r : novo_id ? (uint32_t)id : 0, 1500);
}

void decodificar(Psp& p, At& a) {
    Info& i = a.i;
    const uint32_t pn = p.a(2), pfim = p.a(3), presta = p.a(4), sai = p.a(1);
    const auto falhar = [&](uint32_t r, uint32_t fim) { w(p, pn, 0), w(p, pfim, fim), devolver(p, r, 100); };
    if (i.pos > i.fim) return falhar(AtFim, 1);
    while (i.pular) {
        if (const uint32_t r = a.um_quadro(nullptr)) return falhar(r, 0);
        i.pular--;
    }
    int16_t s[2048 * 2];
    const int32_t n = a.proximas();
    const uint32_t fora = (uint32_t)i.pos % a.passo(), quadro = (uint32_t)i.pos / a.passo();
    if (const uint32_t r = a.um_quadro(s)) return falhar(r, 0);
    const int cn = p.midia->at_canais[a.id];
    if (sai && n > 0)
        if (uint8_t* b = p.ptr(sai, (uint32_t)n * 2 * (uint32_t)cn)) {
            if (cn == 2) std::memcpy(b, s + 2 * fora, (size_t)n * 4);
            else for (int32_t k = 0; k < n; k++) std::memcpy(b + 2 * k, &s[2 * (fora + (uint32_t)k)], 2);
        }
    i.pos += n;
    if (a.tem_laco() && quadro == (uint32_t)i.laco_fim / a.passo()) {
        if (i.lacos) {
            if (i.lacos > 0) i.lacos--;
            i.pos = i.laco_ini, i.no_arq = a.ini_laco_arq(), i.pular = 1;
        } else if (i.estado == StLacoResto && !i.qual) {
            i.qual = 1, i.tem = i.seg_n, i.no_seg = 0;
        }
    }
    const bool fim = i.pos > i.fim;
    if (fim && i.qual) i.qual = 2, i.no_buf = i.no_seg = 0;
    w(p, pn, (uint32_t)n), w(p, pfim, fim), w(p, presta, (uint32_t)a.sobra());
    devolver(p, 0, a.passo() == 2048 ? 4000 : 2300);
}

// Para onde o jogo precisa voltar a ler se quiser tocar a partir da amostra `s`.
struct Volta { uint32_t onde = 0, cabe = 0, minimo = 0, arq = 0; };
uint32_t voltar_para(At& a, int32_t s, Volta& v, uint32_t& quadros, uint32_t& arq) {
    const Info& i = a.i;
    const int32_t passo = (int32_t)a.passo(), ini = i.primeira - (int32_t)a.atraso();
    if ((uint32_t)s + (uint32_t)i.primeira > (uint32_t)i.fim) return AtPosicao;   // D-241: sem estourar o int (s vem do jogo)
    if (i.estado == StLacoResto && !i.seg) return AtFaltaSegundo;
    const int32_t t = s + ini - passo;
    quadros = 2 + ((uint32_t)(s & (passo - 1)) + a.atraso() >= (uint32_t)passo), arq = i.dados + (uint32_t)(t / passo * (int32_t)i.bloco);
    const uint32_t min = quadros * i.bloco;
    v.onde = i.buf;
    if (i.estado == StMetade) {
        const uint32_t l = i.dados + i.tem;
        v = {i.buf + l, i.fim_dados - l, arq + min > l ? arq + min - l : 0, l};
    } else if (a.fluxo()) {
        const uint32_t fl = a.fim_laco_arq();
        if (i.estado == StLacoResto && (int32_t)arq >= (int32_t)fl) {
            const uint32_t l = fl + i.seg_n / i.bloco * i.bloco;
            if (fl + i.seg_n >= i.fim_dados) return 0;
            v.arq = std::max(l, arq), v.cabe = i.fim_dados - v.arq;
            v.minimo = arq + min > v.arq ? arq + min - v.arq : 0;
            return 0;
        }
        v.cabe = std::min(a.fim_anel(), (i.estado == StLacoResto ? fl : i.fim_dados) - arq), v.minimo = std::min(min, v.cabe), v.arq = arq;
    }
    return 0;
}
void info_volta(Psp& p) {
    com(p, [&](At& a) {
        Volta v;
        uint32_t q = 0, arq = 0;
        if (const uint32_t r = voltar_para(a, p.s(1), v, q, arq)) return p.ret(r);
        const uint32_t e = p.a(2);
        if (p.ptr(e, 32)) {
            p.w32(e, v.onde), p.w32(e + 4, v.cabe), p.w32(e + 8, v.minimo), p.w32(e + 12, v.arq);
            p.w32(e + 16, a.i.buf), p.w32(e + 20, 0), p.w32(e + 24, 0), p.w32(e + 28, 0);
        }
        p.ret(a.c[2] ? (uint32_t)AtParam : 0);
    });
}
void voltar(Psp& p) {
    com(p, [&](At& a) {
        Info& i = a.i;
        Volta v;
        uint32_t q = 0, arq = 0;
        if (const uint32_t r = voltar_para(a, p.s(1), v, q, arq)) return p.ret(r);
        if (p.a(2) < v.minimo || p.a(2) > v.cabe) return p.ret(AtPrimeiro);
        if (p.a(3)) return p.ret(AtSegundo);
        i.pos = p.s(1) + i.primeira, i.no_arq = arq, i.pular = (uint8_t)(q - 1);
        if (i.estado == StMetade) {
            i.tem += p.a(2);
            if (i.dados + i.tem >= i.fim_dados) i.estado = StTudo;
        } else if (a.fluxo()) {
            if (i.estado == StLacoResto && (int32_t)arq >= (int32_t)a.fim_laco_arq()) i.qual = 1, i.no_seg = arq - a.fim_laco_arq(), i.tem = i.seg_n > i.no_seg ? i.seg_n - i.no_seg : 0;
            else i.qual = 0, i.tem = p.a(2);
            i.no_buf = 0;
        }
        a.dec.fechar(), a.abrir_dec();
        while (i.pular) {
            if (const uint32_t r = a.um_quadro(nullptr)) return devolver(p, r == AtVazio ? 0 : r, 1500);
            i.pular--;
        }
        devolver(p, 0, 1500);
    });
}
void reiniciar(Psp& p) {
    Midia& m = *p.midia;
    for (uint8_t u : m.at_usado)
        if (u) return p.ret(ErrOcupado);
    std::fill(std::begin(m.at_tipo), std::end(m.at_tipo), 0);
    int livre = 6, k = 0;
    bool faltou = false;
    for (int n = p.s(1); n > 0; n--) {
        if (livre < 2) { faltou = true; break; }
        m.at_tipo[k++] = 0x1000, livre -= 2;
    }
    for (int n = p.s(0); n > 0; n--) {
        if (livre < 1) { faltou = true; break; }
        m.at_tipo[k++] = 0x1001, livre--;
    }
    if (!p.a(0) && !p.a(1)) return devolver(p, 0, 100);
    p.ret(faltou ? (uint32_t)ErrSemMem : 0);
}
const Funcao kAtrac[] = {
    {"sceAtracStartEntry", [](Psp& p) { p.ret(0); }}, {"sceAtracEndEntry", [](Psp& p) { p.ret(0); }}, {"sceAtracReinit", reiniciar},
    {"sceAtracGetAtracID", [](Psp& p) {
        if (p.a(0) != 0x1000 && p.a(0) != 0x1001) return p.ret(AtCodec);
        const int i = novo(p, p.a(0));
        p.ret(i < 0 ? (uint32_t)AtSemId : (uint32_t)i);
    }},
    {"sceAtracReleaseAtracID", [](Psp& p) {
        if (!tem_ctx(p, p.a(0)) || at(p, p.a(0)).i.estado == StSas) return p.ret(AtId);
        soltar(p, p.a(0)), p.ret(0);
    }},
    {"sceAtracSetData", [](Psp& p) { definir(p, (int)std::min(p.a(0), 6u), p.a(1), p.a(2), p.a(2), false); }},
    {"sceAtracSetDataAndGetID", [](Psp& p) { definir(p, -1, p.a(0), p.a(1), p.a(1), false); }},
    {"sceAtracSetHalfwayBuffer", [](Psp& p) { definir(p, (int)std::min(p.a(0), 6u), p.a(1), p.a(2), p.a(3), false); }},
    {"sceAtracSetHalfwayBufferAndGetID", [](Psp& p) { definir(p, -1, p.a(0), p.a(1), p.a(2), false); }},
    {"sceAtracSetMOutData", [](Psp& p) { definir(p, (int)std::min(p.a(0), 6u), p.a(1), p.a(2), p.a(2), true); }, 0, 0xF6837A1A},
    {"sceAtracSetMOutDataAndGetID", [](Psp& p) { definir(p, -1, p.a(0), p.a(1), p.a(1), true); }, 0, 0x472E3825},
    {"sceAtracSetMOutHalfwayBuffer", [](Psp& p) { definir(p, (int)std::min(p.a(0), 6u), p.a(1), p.a(2), p.a(3), true); }, 0, 0x5CF9D852},
    {"sceAtracSetMOutHalfwayBufferAndGetID", [](Psp& p) { definir(p, -1, p.a(0), p.a(1), p.a(2), true); }, 0, 0x9CD7DE03},
    {"sceAtracSetAA3DataAndGetID", [](Psp& p) { definir(p, -1, p.a(0), p.a(1), p.a(1), false, true, p.a(2)); }, 0, 0x5622B7C1},
    {"sceAtracSetAA3HalfwayBufferAndGetID", [](Psp& p) { definir(p, -1, p.a(0), p.a(1), p.a(2), false, true, p.a(3)); }, 0, 0x5DD66588},
    {"sceAtracDecodeData", [](Psp& p) { com(p, [&](At& a) { decodificar(p, a); }); }},
    {"sceAtracGetRemainFrame", [](Psp& p) { com(p, [&](At& a) { w(p, p.a(1), (uint32_t)a.sobra()), p.ret(0); }); }},
    {"sceAtracGetStreamDataInfo", [](Psp& p) {
        com(p, [&](At& a) {
            uint32_t onde = 0, livre = 0, arq = 0;
            a.espaco(onde, livre, arq);
            w(p, p.a(1), onde), w(p, p.a(2), livre), w(p, p.a(3), arq), p.ret(0);
        });
    }},
    {"sceAtracAddStreamData", [](Psp& p) {
        if (tem_ctx(p, p.a(0)) && at(p, p.a(0)).i.estado <= StPedido) return p.ret(AtId);
        com(p, [&](At& a) {
            uint32_t onde = 0, livre = 0, arq = 0;
            a.espaco(onde, livre, arq);
            if (a.i.estado == StTudo || (!livre && p.a(1) && a.i.estado == StFluxo && a.i.no_arq + a.i.tem >= a.i.fim_dados)) return p.ret(AtTudo);
            if (p.a(1) > livre) return p.ret(AtDemais);
            a.i.tem += p.a(1);
            if (a.i.estado == StMetade && a.i.dados + a.i.tem >= a.i.fim_dados) a.i.estado = StTudo;
            p.ret(0);
        });
    }},
    {"sceAtracGetNextDecodePosition", [](Psp& p) {
        com(p, [&](At& a) {
            if (a.i.pos > a.i.fim) return p.ret(AtFim);
            w(p, p.a(1), (uint32_t)(a.i.pos - a.i.primeira)), p.ret(0);
        });
    }},
    {"sceAtracGetNextSample", [](Psp& p) { com(p, [&](At& a) { w(p, p.a(1), (uint32_t)a.proximas()), p.ret(0); }); }},
    {"sceAtracGetSoundSample", [](Psp& p) {
        if (p.a(0) < 6 && p.midia->at_tipo[p.a(0)] && !p.midia->at_usado[p.a(0)]) return p.ret(AtSemDados);
        com(p, [&](At& a) {
            const Info& i = a.i;
            w(p, p.a(1), (uint32_t)(i.fim - i.primeira));
            w(p, p.a(2), a.tem_laco() ? (uint32_t)(i.laco_ini - i.primeira) : ~0u);
            w(p, p.a(3), a.tem_laco() ? (uint32_t)(i.laco_fim - i.primeira) : ~0u);
            p.ret(0);
        });
    }},
    {"sceAtracGetChannel", [](Psp& p) { com(p, [&](At& a) { w(p, p.a(1), a.i.canais), p.ret(0); }); }},
    {"sceAtracGetOutputChannel", [](Psp& p) { com(p, [&](At& a) { w(p, p.a(1), p.midia->at_canais[a.id]), p.ret(0); }); }, 0, 0xB3B5D042},
    {"sceAtracGetMaxSample", [](Psp& p) { com(p, [&](At& a) { w(p, p.a(1), a.passo()), p.ret(0); }); }},
    {"sceAtracGetBitrate", [](Psp& p) {
        com(p, [&](At& a) { w(p, p.a(1), (uint32_t)((uint64_t)a.i.bloco * 352800 / a.passo() / 1000)), p.ret(0); });
    }},
    {"sceAtracGetLoopStatus", [](Psp& p) {
        com(p, [&](At& a) { w(p, p.a(1), (uint32_t)a.i.lacos), w(p, p.a(2), a.tem_laco() && a.i.pos <= a.i.laco_fim), p.ret(0); });
    }},
    {"sceAtracSetLoopNum", [](Psp& p) {
        com(p, [&](At& a) {
            if (!a.tem_laco()) return p.ret(AtSemLaco);
            a.i.lacos = p.s(1), p.ret(0);
        });
    }},
    {"sceAtracGetInternalErrorInfo", [](Psp& p) { com(p, [&](At& a) { w(p, p.a(1), a.c[2]), p.ret(0); }); }},
    {"sceAtracGetBufferInfoForResetting", info_volta}, {"sceAtracGetBufferInfoForReseting", info_volta, 0, 0xCA3CA3D2},
    {"sceAtracResetPlayPosition", voltar},
    {"sceAtracIsSecondBufferNeeded", [](Psp& p) { com(p, [&](At& a) { p.ret(a.i.estado == StLacoResto); }); }},
    {"sceAtracGetSecondBufferInfo", [](Psp& p) {
        com(p, [&](At& a) {
            const bool s = a.i.estado == StLacoResto;
            w(p, p.a(1), s ? a.fim_laco_arq() : 0), w(p, p.a(2), s ? a.i.fim_dados - a.fim_laco_arq() : 0), p.ret(s ? 0 : (uint32_t)AtSemSegundo);
        });
    }},
    {"sceAtracSetSecondBuffer", [](Psp& p) {
        com(p, [&](At& a) {
            const bool s = a.i.estado == StLacoResto;
            const uint32_t resto = s ? a.i.fim_dados - a.fim_laco_arq() : ~0u;
            if (p.a(2) < std::min(3u * a.i.bloco, resto)) return p.ret(AtCurto);
            if (!s) return p.ret(AtSemSegundo);
            a.i.seg = p.a(1), a.i.seg_n = std::min(p.a(2), resto), p.ret(0);
        });
    }},
    {"sceAtracLowLevelInitDecoder", [](Psp& p) {    // número, {canais do arquivo, canais da saída, bytes por quadro}
        if (!tem_ctx(p, p.a(0))) return p.ret(AtId);
        At a = at(p, p.a(0));
        if (!p.ptr(p.a(1), 12)) return p.ret(AtParam);
        const uint32_t cn = p.r32(p.a(1)), sai = p.r32(p.a(1) + 4), bl = p.r32(p.a(1) + 8);
        const uint16_t codec = a.i.codec;
        a.i = {};
        a.i.id = a.id, a.i.codec = codec, a.i.canais = (uint8_t)cn, a.i.bloco = (uint16_t)bl;
        std::memset(a.c, 0, 128);
        a.c[11] = codec == 0x1001 && cn == 2 && (bl == 0xC0 || bl == 0x88 || bl == 0x60);
        if (cn < 1 || cn > 2 || !a.abrir_dec()) return p.ret(AtParam);
        a.i.estado = StBaixo, p.midia->at_canais[a.id] = sai == 1 ? 1 : 2, devolver(p, 0, 200);
    }, 0, 0x1575D64B},
    {"sceAtracLowLevelDecode", [](Psp& p) {         // número, dados, bytes lidos, som, bytes escritos
        if (!tem_ctx(p, p.a(0))) return p.ret(AtId);
        At a = at(p, p.a(0));
        if (a.i.estado != StBaixo) return p.ret(AtBaixo);
        int16_t s[2048 * 2];
        const int cn = p.midia->at_canais[a.id];
        const uint8_t* b = p.ptr(p.a(1), a.i.bloco);
        if (!a.dec.aberto()) a.abrir_dec();
        if (!b || !a.dec.quadro(b, s, cn)) return w(p, p.a(2), 0), w(p, p.a(4), 0), devolver(p, AtParam, 200);
        const uint32_t n = a.passo() * 2 * (uint32_t)cn;
        if (uint8_t* d = p.ptr(p.a(3), n)) std::memcpy(d, s, n);
        w(p, p.a(2), a.i.bloco), w(p, p.a(4), n), devolver(p, 0, a.passo() == 2048 ? 4000 : 2300);
    }, 0, 0x0C116E1B},
    {"_sceAtracGetContextAddress", [](Psp& p) { p.ret(tem_ctx(p, p.a(0)) ? kCtxAtrac + p.a(0) * 256 : 0); }, 0, 0x231FC6B7},
};
}  // namespace

// ------------------------------------------------------------------ vozes de ATRAC3 do sceSasCore
int VozAtrac::proxima(Psp& psp, bool& acabou) {
    acabou = false;
    if (pos < som.size()) return som[pos++];
    som.clear(), pos = 0;
    if (morta) return acabou = true, 0;
    uint8_t* b = psp.ptr(ctx, 256);
    if (!b) return acabou = true, 0;
    Info& i = *reinterpret_cast<Info*>(b + 128);
    if (!lendo) {           // o jogo acabou de entregar o contexto: o primeiro pedaço é o buffer do sceAtrac
        lendo = 1, fim = 0, meio.clear();
        p = i.buf, resta = i.tem, bloco = i.bloco;
        const bool junto = reinterpret_cast<uint32_t*>(b)[11] != 0;
        dec.abrir(false, !junto && (bloco == 0xC0 || bloco == 0x98) ? 1 : 2, bloco, junto);
        i.buf = 0;
    }
    if (!bloco) return morta = 1, acabou = true, 0;
    while (meio.size() < bloco) {
        if (!resta) {
            if (fim) return morta = 1, acabou = true, 0;
            if (i.seg == ~0u) return 0;             // ainda não chegou o próximo pedaço: silêncio
            p = i.seg, resta = i.seg_n;
            if (!p || !resta) fim = 1, resta = 0;   // (0, 0) é o aviso de que não vem mais nada
            else i.seg = ~0u;
            continue;
        }
        const uint32_t n = std::min<uint32_t>(bloco - (uint32_t)meio.size(), resta);
        const uint8_t* d = psp.ptr(p, n);
        if (!d) return morta = 1, acabou = true, 0;
        meio.insert(meio.end(), d, d + n), p += n, resta -= n;
    }
    int16_t s[2048];
    const bool ok = dec.quadro(meio.data(), s, 1);
    meio.clear();
    if (!ok) return morta = 1, acabou = true, 0;
    som.assign(s, s + 1024);
    return som[pos++];
}

void registrar_atrac(Psp& p) { PSP_FUNCS(p, "sceAtrac3plus", kAtrac); }

}  // namespace rhemu::psp
