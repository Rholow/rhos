// RH-Emu — PSP: arquivos MP4 (sceMp4) e a porta de baixo nível do decodificador de vídeo (sceVideocodec), D-390. O que cada
// função faz foi conferido no JPCSP e no PPSSPP (GPL) e no pspautotests (video/mp4/avchold, medido num PSP de verdade).
#include <algorithm>
#include <cstring>

#include "video.hpp"

namespace rhemu::psp {
namespace {
enum : uint32_t {
    M4Valor = 0x80617003, M4Numero = 0x80617006, M4Cheio = 0x80617009, M4SemDados = 0x8061700A, M4Som = 0x80617141,
    VcValor = 0x806201FE, VcFatal = 0x80628002,
};
enum { PistaVideo = 0x10, PistaSom = 0x20 };
// O bloco da trilha, na memória do jogo (240 bytes conhecidos).
enum : uint32_t {
    TrAtual = 36, TrEscala = 40, TrDuracao = 44, TrTotal = 48, TrTipo = 60, TrBase = 68, TrAmostras = 72, TrTamanho = 76, TrBytes = 100, TrGuardadas = 140,
    TrOnde = 184, TrBuf = 224, TrBufTam = 228, TrTem = 232,
};
enum : uint32_t { AnTotal = 0, AnLido = 4, AnEscrito = 8, AnTem = 12, AnBuf = 20 };     // os dois anéis dela, em TrBytes e TrGuardadas
enum : uint32_t { FzCabecalho = 1, FzCabLido, FzPor, FzPorLido, FzVez };                // o que continua quando a função do jogo volta

uint32_t b32(const uint8_t* b) { return (uint32_t)b[0] << 24 | b[1] << 16 | b[2] << 8 | b[3]; }
constexpr uint32_t nome(const char (&s)[5]) { return (uint32_t)(uint8_t)s[0] << 24 | (uint8_t)s[1] << 16 | (uint8_t)s[2] << 8 | (uint8_t)s[3]; }

// ------------------------------------------------------------------ o índice do arquivo
// Chama f(nome, dados, tamanho) para cada caixa de `b`.
template <class F> void caixas(const uint8_t* b, size_t n, F&& f) {
    while (n >= 8) {
        size_t t = b32(b), c = 8;
        if (t == 1 && n >= 16) t = b32(b + 8) ? n : b32(b + 12), c = 16;
        if (!t || t > n) t = n;
        if (t < c) return;
        f(b32(b + 4), b + c, t - c), b += t, n -= t;
    }
}
void ler_trilha(const uint8_t* b, size_t n, ArqMp4& arq) {
    TrilhaMp4 t;
    std::vector<uint8_t> avcc;
    int tipo = 0;
    std::vector<uint32_t> por_bloco, comeco, passos;     // stsc: do bloco tal em diante, tantas amostras
    std::vector<uint64_t> blocos;
    uint32_t igual = 0, quantas = 0;
    const auto tabela = [](const uint8_t* d, size_t k, size_t cab, size_t passo) { return k < cab ? 0 : std::min<size_t>(b32(d + cab - 4), (k - cab) / passo); };
    const auto stbl = [&](uint32_t q, const uint8_t* d, size_t k) {
        if (q == nome("stsd") && k >= 16) {
            const uint32_t fmt = b32(d + 12);
            if (fmt == nome("avc1") && k >= 94) {
                tipo = PistaVideo;
                caixas(d + 94, k - 94, [&](uint32_t x, const uint8_t* e, size_t m) { if (x == nome("avcC")) avcc.assign(e, e + m); });
            }
            if (fmt == nome("mp4a") && k >= 34) tipo = PistaSom, t.canais = (uint32_t)(d[32] << 8 | d[33]);
        } else if (q == nome("stsc")) {
            for (size_t i = 0, m = tabela(d, k, 8, 12); i < m; i++) comeco.push_back(b32(d + 8 + i * 12)), por_bloco.push_back(b32(d + 12 + i * 12));
        } else if (q == nome("stsz") && k >= 12) {
            igual = b32(d + 4), quantas = b32(d + 8);
            if (!igual) for (size_t i = 0, m = tabela(d, k, 12, 4); i < m; i++) t.tam.push_back(b32(d + 12 + i * 4));
        } else if (q == nome("stts")) {
            for (size_t i = 0, m = tabela(d, k, 8, 8); i < m; i++)
                passos.insert(passos.end(), std::min<size_t>(b32(d + 8 + i * 8), (1u << 22) - std::min<size_t>(passos.size(), 1u << 22)), b32(d + 12 + i * 8));
        } else if (q == nome("ctts")) {
            for (size_t i = 0, m = tabela(d, k, 8, 8); i < m; i++)
                t.atraso.insert(t.atraso.end(), std::min<size_t>(b32(d + 8 + i * 8), (1u << 22) - std::min<size_t>(t.atraso.size(), 1u << 22)), (int32_t)b32(d + 12 + i * 8));
        } else if (q == nome("stco")) {
            for (size_t i = 0, m = tabela(d, k, 8, 4); i < m; i++) blocos.push_back(b32(d + 8 + i * 4));
        } else if (q == nome("co64")) {
            for (size_t i = 0, m = tabela(d, k, 8, 8); i < m; i++) blocos.push_back((uint64_t)b32(d + 8 + i * 8) << 32 | b32(d + 12 + i * 8));
        } else if (q == nome("stss")) {
            for (size_t i = 0, m = tabela(d, k, 8, 4); i < m; i++) t.inteiras.push_back(b32(d + 8 + i * 4) - 1);
        }
    };
    caixas(b, n, [&](uint32_t q, const uint8_t* d, size_t k) {
        if (q != nome("mdia")) return;
        caixas(d, k, [&](uint32_t q2, const uint8_t* d2, size_t k2) {
            if (q2 == nome("mdhd") && k2 >= 20) {
                if (d2[0] == 1 && k2 >= 32) t.escala = b32(d2 + 20), t.duracao = b32(d2 + 28);
                else t.escala = b32(d2 + 12), t.duracao = b32(d2 + 16);
            }
            if (q2 == nome("minf")) caixas(d2, k2, [&](uint32_t q3, const uint8_t* d3, size_t k3) { if (q3 == nome("stbl")) caixas(d3, k3, stbl); });
        });
    });
    if (igual) t.tam.assign(std::min<uint32_t>(quantas, 1u << 22), igual);
    size_t s = 0;
    for (size_t c = 0, r = 0; c < blocos.size() && s < t.tam.size() && !comeco.empty(); c++) {
        while (r + 1 < comeco.size() && comeco[r + 1] <= c + 1) r++;
        uint64_t o = blocos[c];
        for (uint32_t i = 0; i < por_bloco[r] && s < t.tam.size(); i++) t.onde.push_back(o), o += t.tam[s++];
    }
    t.tam.resize(s);
    uint64_t dts = 0;
    for (size_t i = 0; i < s; i++) t.dts.push_back(dts), dts += i < passos.size() ? passos[i] : passos.empty() ? 0 : passos.back();
    t.dts.push_back(dts);
    TrilhaMp4& onde = tipo == PistaVideo ? arq.video : arq.som;
    if (!tipo || !onde.tam.empty()) return;     // de cada tipo vale a primeira
    onde = std::move(t);
    if (tipo == PistaVideo && avcc.size() >= 7) {
        arq.avcc.bytes = (avcc[4] & 3) + 1u;
        size_t o = 5;
        for (int k = 0; k < 2; k++) {
            if (o >= avcc.size()) break;
            for (int i = k ? avcc[o++] : avcc[o++] & 31; i > 0 && o + 2 <= avcc.size(); i--) {
                const size_t m = std::min<size_t>((size_t)(avcc[o] << 8 | avcc[o + 1]), avcc.size() - o - 2);
                arq.avcc.param.insert(arq.avcc.param.end(), {0, 0, 1}), o += 2;
                arq.avcc.param.insert(arq.avcc.param.end(), avcc.begin() + (ptrdiff_t)o, avcc.begin() + (ptrdiff_t)(o + m)), o += m;
            }
        }
    }
}
void ler_indice(ArqMp4& arq) {
    caixas(arq.moov.data(), arq.moov.size(), [&](uint32_t q, const uint8_t* d, size_t k) {
        if (q == nome("mvhd") && k >= 20) {
            if (d[0] == 1 && k >= 32) arq.escala = b32(d + 20), arq.duracao = b32(d + 28);
            else arq.escala = b32(d + 12), arq.duracao = b32(d + 16);
        }
        if (q == nome("trak")) arq.trilhas++, ler_trilha(d, k, arq);
    });
    arq.moov.clear(), arq.moov.shrink_to_fit();
}
// Mais um pedaço do arquivo, a partir de `arq.pos`; falso = o índice já está completo.
bool mais_indice(ArqMp4& arq, const uint8_t* b, size_t n) {
    size_t o = 0;
    while (o < n) {
        if (arq.falta) {
            const size_t m = (size_t)std::min<uint64_t>(arq.falta, n - o);
            arq.moov.insert(arq.moov.end(), b + o, b + o + m), o += m, arq.falta -= m;
            if (!arq.falta) return ler_indice(arq), false;
            continue;
        }
        if (n - o < 16) {
            if (o) break;               // lê de novo a partir daqui
            return false;               // o arquivo acabou
        }
        uint64_t t = b32(b + o), c = 8;
        if (t == 1) t = (uint64_t)b32(b + o + 8) << 32 | b32(b + o + 12), c = 16;
        if (!t || t < c) return false;
        if (b32(b + o + 4) == nome("moov")) { arq.falta = std::min<uint64_t>(t - c, 32u << 20), o += c; continue; }
        if (t > n - o) { arq.pos += o + t; return true; }
        o += t;
    }
    arq.pos += o;
    return o > 0;
}

// ------------------------------------------------------------------ as funções de leitura do jogo
struct Leitor { uint32_t param = 0, ler = 0, ir = 0, gp = 0; };
Leitor leitor(Psp& p, uint32_t e) {
    Leitor l;
    if (p.valido4(e, 16)) l = {p.r32(e), p.r32(e + 12), p.r32(e + 8), p.c.ctx.regs[28]};
    return l;
}
// SceOff ir(param, posição de 64 bits, 0 = do começo)
void ir(Psp& p, const Leitor& l, uint64_t pos, const uint32_t (&w)[5]) {
    p.c.ctx.regs[7] = (uint32_t)(pos >> 32), p.c.ctx.regs[8] = 0;
    p.rodar_na_thread(l.ir, l.param, 0, (uint32_t)pos, l.gp, w);
}
void ler(Psp& p, const Leitor& l, uint32_t onde, uint32_t n, const uint32_t (&w)[5]) { p.rodar_na_thread(l.ler, l.param, onde, n, l.gp, w); }
Leitor leitor_de(const uint32_t (&c)[4]) { return {c[0], c[1], c[2], c[3]}; }

ArqMp4* arquivo(Psp& p, uint32_t e) {
    auto& m = p.midia->video->mp4;
    const auto it = m.find(e);
    if (it != m.end()) return &it->second;
    return p.ret(M4Valor), nullptr;
}
const TrilhaMp4& trilha_de(const ArqMp4& a, uint32_t tipo) { return tipo & PistaSom ? a.som : a.video; }
uint64_t em_90k(uint64_t v, uint32_t escala) { return escala ? v * 90000 / escala : v; }

// Duas threads podem encher as trilhas ao mesmo tempo, mas o arquivo do jogo só tem uma posição: uma leitura por vez.
bool minha_vez(Psp& p, const uint32_t (&w)[5]) {
    int& dono = p.midia->video->mp4_dono;
    Thread* eu = p.eu();
    if (!eu || p.em_intr || !dono || dono == eu->uid || !p.thread(dono) || p.thread(dono)->molduras.empty()) return dono = eu ? eu->uid : 0, true;
    if (!p.despacho || !p.intr) return dono = eu->uid, true;
    p.rodar_na_thread(kRetVolta, 0, 0, 0, p.c.ctx.regs[28], w);
    p.esperar_ate(EspOcupada, 0, p.t + 500 * 222, false);
    return false;
}
void acabar(Psp& p, uint32_t r, uint32_t us) { p.midia->video->mp4_dono = 0, devolver(p, r, us); }

// w: o MP4, 0, 0, 0, o que fazer.
void pedir_indice(Psp& p, uint32_t e) {
    ArqMp4* a = arquivo(p, e);
    if (!a) return;
    ir(p, leitor_de(a->cb), a->pos, {e, 0, 0, 0, FzCabecalho});
}
// Enche a trilha com mais `falta` amostras. `resto`: o que falta copiar da amostra atual.
void por(Psp& p, uint32_t tr, uint32_t falta, uint32_t postas, uint32_t resto, bool acabou_de_ler) {
    Video& v = *p.midia->video;
    const auto it = v.pista.find(tr);
    const auto fim = [&] { acabar(p, postas, 100); };
    if (it == v.pista.end() || !v.mp4.count(it->second.mp4)) return fim();
    const TrilhaMp4& t = trilha_de(v.mp4[it->second.mp4], it->second.tipo);
    const uint32_t by = tr + TrBytes, am = tr + TrGuardadas;
    while (falta) {
        const uint32_t k = p.r32(tr + TrAtual), total = p.r32(by + AnTotal);
        if (k >= t.tam.size() || k >= t.onde.size()) break;
        if (!resto) {
            if (t.tam[k] > total - p.r32(by + AnTem) || p.r32(am + AnTem) >= p.r32(am + AnTotal)) break;
            resto = t.tam[k];
        }
        const uint64_t pos = t.onde[k] + t.tam[k] - resto, ini = p.r32(tr + TrOnde) | (uint64_t)p.r32(tr + TrOnde + 4) << 32;
        const uint32_t buf = p.r32(tr + TrBuf), cabe = p.r32(tr + TrBufTam), tem = p.r32(tr + TrTem);
        if (resto && (pos < ini || pos >= ini + tem)) {
            if (acabou_de_ler || !cabe) break;      // o arquivo acabou antes
            const uint64_t de = pos - pos % cabe;
            p.w32(tr + TrOnde, (uint32_t)de), p.w32(tr + TrOnde + 4, (uint32_t)(de >> 32)), p.w32(tr + TrTem, 0);
            return ir(p, leitor_de(it->second.cb), de, {tr, falta, postas, resto, FzPor});
        }
        acabou_de_ler = false;
        while (resto && t.onde[k] + t.tam[k] - resto < ini + tem) {
            const uint32_t o = (uint32_t)(t.onde[k] + t.tam[k] - resto - ini), esc = p.r32(by + AnEscrito);
            const uint32_t n = std::min({resto, tem - o, total - esc});
            const uint8_t* de = p.ptr(buf + o, n);
            uint8_t* para = p.ptr(p.r32(by + AnBuf) + esc, n);
            if (!n || !de || !para) return fim();
            std::memcpy(para, de, n), p.mudou(p.r32(by + AnBuf) + esc, n);
            p.w32(by + AnEscrito, (esc + n) % total), p.w32(by + AnTem, p.r32(by + AnTem) + n), resto -= n;
        }
        if (resto) continue;
        p.w32(am + AnTem, p.r32(am + AnTem) + 1), p.w32(tr + TrAtual, k + 1);
        falta--, postas++;
    }
    fim();
}
void escrever_info(Psp& p, uint32_t e, const TrilhaMp4& t, uint32_t k) {
    if (!p.valido4(e, 40)) return;
    const bool ok = k < t.tam.size();
    const uint64_t dts = ok ? t.dts[k] : 0;
    const uint32_t v[10] = {k, ok ? t.tam[k] : ~0u, ok ? (uint32_t)t.onde[k] : ~0u, 0, ok ? (uint32_t)em_90k(t.dts[k + 1] - dts, t.escala) : 0, 0, 0,
                            (uint32_t)em_90k(dts, t.escala), 0, (uint32_t)em_90k(dts + (uint64_t)(int64_t)(k < t.atraso.size() ? t.atraso[k] : 0), t.escala)};
    for (uint32_t i = 0; i < 10; i++) p.w32(e + i * 4, v[i]);
}
// A próxima amostra guardada vai para a unidade do jogo (o mesmo bloco do sceMpeg).
void unidade(Psp& p) {      // mp4, trilha, unidade, informações
    ArqMp4* a = arquivo(p, p.a(0));
    if (!a) return;
    const uint32_t tr = p.a(1), au = p.a(2), by = tr + TrBytes, am = tr + TrGuardadas;
    if (!p.valido4(tr, 240) || !p.valido4(au, 24)) return p.ret(M4Valor);
    const uint32_t guardadas = p.r32(am + AnTem), k = p.r32(tr + TrAtual) - guardadas, tipo = p.r32(tr + TrTipo);
    const TrilhaMp4& t = trilha_de(*a, tipo);
    if ((int32_t)guardadas <= 0 || k >= t.tam.size()) return p.ret(M4SemDados);
    const uint32_t n = std::min(t.tam[k], p.r32(by + AnTem)), es = p.r32(au + 16), total = p.r32(by + AnTotal), buf = p.r32(by + AnBuf);
    uint32_t de = p.r32(by + AnLido);
    if (!total || !p.ptr(es, n) || !p.ptr(buf, total)) return p.ret(M4Valor);
    for (uint32_t o = 0; o < n;) {
        de %= total;
        const uint32_t m = std::min(n - o, total - de);
        std::memmove(p.ptr(es + o, m), p.ptr(buf + de, m), m), o += m, de += m;
    }
    p.mudou(es, n);
    p.w32(by + AnLido, de % total), p.w32(by + AnTem, p.r32(by + AnTem) - n), p.w32(am + AnTem, guardadas - 1);
    p.w32(am + AnLido, (p.r32(am + AnLido) + 1) % std::max(p.r32(am + AnTotal), 1u));
    const uint64_t dts = em_90k(t.dts[k], t.escala), pts = em_90k(t.dts[k] + (uint64_t)(int64_t)(k < t.atraso.size() ? t.atraso[k] : 0), t.escala);
    p.w32(au, (uint32_t)(pts >> 32)), p.w32(au + 4, (uint32_t)pts), p.w32(au + 8, (uint32_t)(dts >> 32)), p.w32(au + 12, (uint32_t)dts), p.w32(au + 20, n);
    if (!(tipo & PistaSom)) p.midia->video->avcc = a->avcc;
    escrever_info(p, p.a(3), t, k);
    devolver(p, 0, 100);
}
void info_trilha(Psp& p) {  // mp4, trilha, onde
    ArqMp4* a = arquivo(p, p.a(0));
    if (!a) return;
    if (!p.valido4(p.a(1), 240)) return p.ret(M4Valor);
    const uint32_t tipo = p.r32(p.a(1) + TrTipo);
    const TrilhaMp4& t = trilha_de(*a, tipo);
    if (p.valido4(p.a(2), tipo & PistaSom ? 20 : 12)) {
        p.w32(p.a(2), 0), p.w32(p.a(2) + 4, t.dts.empty() ? 0 : (uint32_t)em_90k(t.dts.back(), t.escala)), p.w32(p.a(2) + 8, (uint32_t)t.tam.size());
        if (tipo & PistaSom) p.w32(p.a(2) + 12, t.escala), p.w32(p.a(2) + 16, t.canais);
    }
    p.ret(0);
}
void nada(Psp& p) { p.ret(0); }
uint32_t bytes_da_trilha(uint32_t n, uint32_t tam, uint32_t minimo) { return std::max(n * tam, minimo * 2); }

const Funcao kMp4[] = {
    {"sceMp4Init", [](Psp& p) { p.midia->video->mp4.clear(), p.midia->video->pista.clear(), p.midia->video->mp4_dono = 0, p.ret(0); }},
    {"sceMp4Finish", [](Psp& p) { p.midia->video->mp4.clear(), p.midia->video->pista.clear(), p.midia->video->mp4_dono = 0, p.ret(0); }},
    {"sceMp4Create", [](Psp& p) {               // mp4, funções de leitura, buffer, tamanho
        const Leitor l = leitor(p, p.a(1));
        if (!l.ler || !l.ir || !p.valido4(p.a(0)) || (int32_t)p.a(3) < 16 || !p.ptr(p.a(2), p.a(3))) return p.ret(M4Valor);
        ArqMp4 a;
        a.cb[0] = l.param, a.cb[1] = l.ler, a.cb[2] = l.ir, a.cb[3] = l.gp, a.buf = p.a(2), a.tam = p.a(3);
        const uint32_t e = p.a(0);
        p.midia->video->mp4[e] = std::move(a);
        if (minha_vez(p, {e, 0, 0, 0, FzVez})) pedir_indice(p, e);
    }},
    {"sceMp4Delete", [](Psp& p) {
        std::erase_if(p.midia->video->pista, [&](const auto& x) { return x.second.mp4 == p.a(0); });
        p.midia->video->mp4.erase(p.a(0)), p.ret(0);
    }},
    {"sceMp4GetNumberOfMetaData", nada}, {"sceMp4GetMetaData", nada}, {"sceMp4GetMetaDataInfo", nada}, {"sceMp4GetTrackNumOfEditList", nada},
    {"sceMp4GetTrackEditList", nada}, {"sceMp4GetAvcParamSet", nada}, {"sceMp4GetAvcAuWithoutSampleBuf", nada}, {"sceMp4GetAacAuWithoutSampleBuf", nada},
    {"sceMp4GetMovieInfo", [](Psp& p) {         // mp4, {trilhas, 0, duração}
        ArqMp4* a = arquivo(p, p.a(0));
        if (!a) return;
        if (p.valido4(p.a(1), 12)) p.w32(p.a(1), a->trilhas), p.w32(p.a(1) + 4, 0), p.w32(p.a(1) + 8, (uint32_t)em_90k(a->duracao, a->escala));
        p.ret(0);
    }},
    {"sceMp4GetNumberOfSpecificTrack", [](Psp& p) {
        if (ArqMp4* a = arquivo(p, p.a(0))) p.ret(!trilha_de(*a, p.a(1)).tam.empty());
    }},
    {"sceMp4RegistTrack", [](Psp& p) {          // mp4, tipo, ?, funções de leitura, trilha
        ArqMp4* a = arquivo(p, p.a(0));
        if (!a) return;
        const uint32_t tr = p.a(4), tipo = p.a(1);
        const Leitor l = leitor(p, p.a(3));
        if (!p.valido4(tr, 240) || !(tipo & (PistaVideo | PistaSom)) || !l.ler || !l.ir) return p.ret(M4Valor);
        const TrilhaMp4& t = trilha_de(*a, tipo);
        p.w32(tr + TrAtual, 0), p.w32(tr + TrEscala, t.escala), p.w32(tr + TrDuracao, (uint32_t)t.duracao), p.w32(tr + TrTotal, (uint32_t)t.tam.size());
        p.w32(tr + 52, tr + 240), p.w32(tr + 56, tr + 72), p.w32(tr + TrTipo, tipo);
        p.midia->video->pista[tr] = {p.a(0), tipo, {l.param, l.ler, l.ir, l.gp}};
        p.ret(0);
    }},
    {"sceMp4UnregistTrack", [](Psp& p) { p.midia->video->pista.erase(p.a(1)), p.ret(0); }},
    {"sceMp4TrackSampleBufQueryMemSize", [](Psp& p) {      // tipo, amostras, tamanho máximo, ?, leitura
        p.ret(bytes_da_trilha(p.a(1), p.a(2), p.a(3)) + p.a(1) * 64 + p.a(4) + 256);
    }},
    {"sceMp4TrackSampleBufConstruct", [](Psp& p) {         // mp4, trilha, memória, tamanho, amostras, tamanho máximo, ?, leitura
        const uint32_t tr = p.a(1), mem = p.a(2), n = p.a(4), lista = (mem + 63) & ~63u, dados = lista + n * 64, tb = bytes_da_trilha(n, p.a(5), p.a(6));
        const uint32_t le = p.a(7);
        if (!p.valido4(tr, 240) || !mem || (int32_t)n <= 0) return p.ret(M4Valor);
        for (uint32_t o = 180; o < 240; o += 4) p.w32(tr + o, 0);
        const uint32_t v[] = {mem, n, p.a(5), p.a(6), dados, tb, lista, n * 64};
        for (uint32_t i = 0; i < 8; i++) p.w32(tr + TrBase + i * 4, v[i]);
        const uint32_t by[10] = {tb, 0, 0, 0, 1, dados, 0, tr + TrOnde, 0, p.a(0)}, am[10] = {n, 0, 0, 0, 64, lista, 0, 0, 0, p.a(0)};
        for (uint32_t i = 0; i < 10; i++) p.w32(tr + TrBytes + i * 4, by[i]), p.w32(tr + TrGuardadas + i * 4, am[i]);
        p.w32(tr + 180, tr + TrOnde), p.w32(tr + TrOnde, ~0u), p.w32(tr + TrOnde + 4, ~0u), p.w32(tr + 208, p.a(0));
        p.w32(tr + TrBuf, dados + tb + 48), p.w32(tr + TrBufTam, le), p.w32(tr + TrTem, 0), p.w32(tr + 236, 1);
        p.ret(0);
    }},
    {"sceMp4TrackSampleBufDestruct", nada},
    {"sceMp4GetAvcTrackInfoData", info_trilha}, {"sceMp4GetAacTrackInfoData", info_trilha},
    {"sceMp4TrackSampleBufFlush", [](Psp& p) {
        if (!p.valido4(p.a(1), 240)) return p.ret(M4Valor);
        for (uint32_t b : {TrBytes, TrGuardadas})
            for (uint32_t o : {AnLido, AnEscrito, AnTem}) p.w32(p.a(1) + b + o, 0);
        p.ret(0);
    }},
    {"sceMp4PutSampleNum", [](Psp& p) {         // mp4, trilha, amostra
        if (!p.valido4(p.a(1), 240)) return p.ret(M4Valor);
        if (p.a(2) >= p.r32(p.a(1) + TrTotal)) return p.ret(M4Numero);
        p.w32(p.a(1) + TrAtual, p.a(2)), p.ret(0);
    }},
    {"sceMp4GetSampleNum", [](Psp& p) { p.ret(p.valido4(p.a(1), 240) ? p.r32(p.a(1) + TrAtual) : (uint32_t)M4Valor); }},
    {"sceMp4TrackSampleBufAvailableSize", [](Psp& p) {     // mp4, trilha, amostras*, bytes*
        const uint32_t tr = p.a(1);
        if (!p.valido4(tr, 240)) return p.ret(M4Valor);
        const uint32_t n = p.r32(tr + TrGuardadas) - p.r32(tr + TrGuardadas + AnTem), b = p.r32(tr + TrBytes) - p.r32(tr + TrBytes + AnTem);
        if (p.valido4(p.a(2))) p.w32(p.a(2), n);
        if (p.valido4(p.a(3))) p.w32(p.a(3), b);
        p.ret((int32_t)n < 0 || (int32_t)b < 0 ? (uint32_t)M4Cheio : 0);
    }},
    {"sceMp4TrackSampleBufPut", [](Psp& p) {    // mp4, trilha, amostras
        const uint32_t tr = p.a(1);
        if (!p.valido4(tr, 240)) return p.ret(M4Valor);
        if (p.s(2) <= 0) return p.ret(0);
        const uint32_t n = p.a(2);
        if (minha_vez(p, {tr, n, 0, 0, FzVez})) por(p, tr, n, 0, 0, false);
    }},
    {"sceMp4GetAvcAu", unidade}, {"sceMp4GetAacAu", unidade},
    {"sceMp4InitAu", [](Psp& p) {               // mp4, buffer, unidade
        if (!p.valido4(p.a(2), 24)) return p.ret(M4Valor);
        for (uint32_t o = 0; o < 24; o += 4) p.w32(p.a(2) + o, 0);
        p.w32(p.a(2) + 16, p.a(1)), p.ret(0);
    }},
    {"sceMp4GetSampleInfo", [](Psp& p) {        // mp4, trilha, amostra (-1 = a atual), onde
        ArqMp4* a = arquivo(p, p.a(0));
        if (!a) return;
        if (!p.valido4(p.a(1), 240)) return p.ret(M4Valor);
        escrever_info(p, p.a(3), trilha_de(*a, p.r32(p.a(1) + TrTipo)), p.s(2) == -1 ? p.r32(p.a(1) + TrAtual) : p.a(2)), p.ret(0);
    }},
    {"sceMp4GetSampleNumWithTimeStamp", [](Psp& p) {       // mp4, trilha, tempo* (90 kHz, metade alta antes)
        ArqMp4* a = arquivo(p, p.a(0));
        if (!a) return;
        if (!p.valido4(p.a(1), 240) || !p.valido4(p.a(2), 8)) return p.ret(M4Valor);
        const TrilhaMp4& t = trilha_de(*a, p.r32(p.a(1) + TrTipo));
        const uint64_t q = p.r32(p.a(2) + 4);
        uint32_t k = 0;
        while (k + 1 < t.tam.size() && em_90k(t.dts[k + 1], t.escala) <= q) k++;
        p.ret(k);
    }},
    {"sceMp4SearchSyncSampleNum", [](Psp& p) {  // mp4, trilha, 0 = para trás ou 1 = para a frente, amostra
        ArqMp4* a = arquivo(p, p.a(0));
        if (!a) return;
        if (p.a(2) > 1 || !p.valido4(p.a(1), 240)) return p.ret(M4Valor);
        const TrilhaMp4& t = trilha_de(*a, p.r32(p.a(1) + TrTipo));
        if (t.inteiras.empty()) return p.ret(p.a(3));      // todas começam uma imagem
        uint32_t r = 0;
        for (uint32_t k : t.inteiras) {
            if (p.a(3) > k || (p.a(3) == k && p.a(2))) r = k;
            else { if (p.a(2) && r != p.a(3)) r = k; break; }
        }
        p.ret(r);
    }},
    {"sceMp4AacDecodeInitResource", nada}, {"sceMp4AacDecodeTermResource", nada},
    {"sceMp4AacDecodeInit", [](Psp& p) {
        if (!p.valido4(p.a(0))) return p.ret(M4Valor);
        p.w32(p.a(0), 0), p.midia->video->mp4_som[p.a(0)] = {}, devolver(p, 0, 300);
    }},
    {"sceMp4AacDecodeExit", [](Psp& p) { p.midia->video->mp4_som.erase(p.a(0)), p.ret(0); }},
    {"sceMp4AacDecode", [](Psp& p) {            // decodificador, unidade, som, recomeçar, frequência
        const uint32_t au = p.a(1), n = p.r32(au + 20), onde = p.a(2);
        DecAac& d = p.midia->video->mp4_som[p.a(0)];
        if (!d.aberto() || p.a(3) || d.hz != p.s(4)) d.abrir(p.s(4), 2);
        int16_t s[1024 * 2] = {};
        uint8_t* b = p.ptr(onde, sizeof s);
        const int leu = b && p.valido4(au, 24) && n && n < 0x10000 ? d.quadro(p.ptr(p.r32(au + 16), n), n, s) : 0;
        if (!leu) return devolver(p, M4Som, 200);
        if (d.quadros <= 2) std::fill(std::begin(s), std::end(s), 0);    // como no sceAudiocodec: os dois primeiros não dão som
        std::memcpy(b, s, sizeof s), p.mudou(onde, sizeof s);
        devolver(p, 0, 1400 + (uint32_t)std::min(leu, 400) * 16 / 10);
    }},
};

// ------------------------------------------------------------------ sceVideocodec
// O contexto do jogo, 96 bytes. As imagens do tipo 0 ficam na memória do Media Engine (endereços de faz de conta, que só o
// sceMpegbase entende); as do tipo 1, em planos na memória do PSP.
enum : uint32_t { VxMagica = 0, VxVersao = 4, VxSituacao = 8, VxMem = 12, VxSaida = 16, VxEdram = 20, VxEdramTam = 24, VxDados = 36, VxTam = 40, VxImagens = 44,
                  VxEdramCru = 92 };
bool ctx_ok(Psp& p) { return p.valido4(p.a(0), 96) ? true : (p.ret(~0u), false); }
// As imagens que saíram vão para a lista do jogo; devolve quantas.
void publicar(Psp& p, VideoCodec& v, uint32_t c) {
    const uint32_t sai = p.r32(c + VxSaida), lista = p.r32(c + VxImagens);
    uint32_t n = 0;
    for (Quadro q; n < 4 && p.valido4(lista + n * 0x2C, 0x2C) && v.dec.sair(q); n++) {
        if (!n) p.w32(sai + 8, (uint32_t)q.l), p.w32(sai + 12, (uint32_t)q.a), p.w32(sai + 28, 1);
        for (uint32_t i = 0; i < 8; i++) p.w32(lista + n * 0x2C + i * 4, por_no_me(p, i));
        p.w32(lista + n * 0x2C + 0x20, q.inteira);
        guardar_no_me(p, std::move(q));
    }
    p.w32(sai + 32, n), p.w32(sai + 36, !n);
}
void vc_decodificar(Psp& p) {
    if (!ctx_ok(p)) return;
    const auto it = p.midia->video->codec.find(p.a(0));
    const uint32_t c = p.a(0), tipo = p.a(1), au = p.r32(c + VxDados), n = p.r32(c + VxTam), sai = p.r32(c + VxSaida);
    if (it == p.midia->video->codec.end() || tipo > 1 || !p.valido4(sai, 108)) return p.ret(~0u);
    VideoCodec& v = it->second;
    p.w32(c + VxSituacao, 0);
    const uint8_t* b = (int32_t)n > 0 ? p.ptr(au, n) : nullptr;
    if (!b && !tipo) return p.ret(VcFatal);     // unidade vazia
    if (b) {
        v.dec.como_no_me = 1;
        v.dec.decodificar(em_codigos(b, n, p.midia->video->avcc, !v.dec.aus), -1);
        if (v.dec.recusado) return p.ret(VcFatal);
    }
    if (!tipo) return publicar(p, v, c), devolver(p, 0, 3400);
    Quadro q;
    const bool saiu = v.dec.sair(q);
    if (saiu && (q.l != v.l || q.a != v.a)) {
        if (v.planos) p.part_usuario.soltar(v.planos);
        v.l = q.l, v.a = q.a, v.planos = p.part_usuario.alocar((uint32_t)q.d.size(), true, "videocodec");
    }
    const uint32_t l = saiu ? (uint32_t)q.l : 0, a = saiu ? (uint32_t)q.a : 0;
    const std::pair<uint32_t, uint32_t> e[] = {{0, au}, {4, n}, {12, 0x40}, {44, n}, {48, l}, {52, a}, {60, saiu ? 2 : 1}, {64, 1}, {72, ~0u}, {76, v.saidas * 100}, {80, 2997}};
    for (const auto& [o, x] : e) p.w32(sai + o, x);
    if (uint8_t* d = saiu && v.planos ? p.ptr(v.planos, (uint32_t)q.d.size()) : nullptr) {
        std::memcpy(d, q.d.data(), q.d.size()), p.mudou(v.planos, (uint32_t)q.d.size()), v.saidas++;
        p.w32(sai + 84, v.planos), p.w32(sai + 88, v.planos + l * a * 5 / 4), p.w32(sai + 92, v.planos + l * a);      // Y, Cr, Cb
        p.w32(sai + 96, l), p.w32(sai + 100, l / 2), p.w32(sai + 104, l / 2);
    }
    devolver(p, 0, 3400);
}
const Funcao kVideocodec[] = {
    {"sceVideocodecOpen", [](Psp& p) {
        if (!ctx_ok(p)) return;
        p.w32(p.a(0), 0x05100601), p.midia->video->codec[p.a(0)];
        if (!p.a(1)) p.w32(p.a(0) + VxEdramTam, 0x3C2C);
        devolver(p, 0, 96);
    }},
    {"sceVideocodecInit", [](Psp& p) {
        if (!ctx_ok(p)) return;
        p.w32(p.a(0) + VxMem, p.r32(p.a(0) + VxEdram) + 8), p.midia->video->codec[p.a(0)].dec.limpar(), devolver(p, 0, 26600);
    }},
    {"sceVideocodecGetEDRAM", [](Psp& p) {
        if (!ctx_ok(p)) return;
        if (p.r32(p.a(0) + VxEdramCru)) return p.ret(VcValor);
        p.w32(p.a(0) + VxEdram, 0x100000), p.w32(p.a(0) + VxEdramCru, 0x100000), devolver(p, 0, 146);
    }},
    {"sceVideocodecReleaseEDRAM", [](Psp& p) {
        if (!ctx_ok(p)) return;
        if (!p.r32(p.a(0) + VxEdramCru)) return p.ret(VcValor);
        p.w32(p.a(0) + VxEdram, 0), p.w32(p.a(0) + VxEdramCru, 0), devolver(p, 0, 66);
    }},
    {"sceVideocodecDecode", vc_decodificar},
    {"sceVideocodecStop", [](Psp& p) {
        if (!ctx_ok(p)) return;
        const auto it = p.midia->video->codec.find(p.a(0));
        if (it != p.midia->video->codec.end()) {
            it->second.dec.fim();
            if (!p.a(1) && p.valido4(p.r32(p.a(0) + VxSaida), 108)) publicar(p, it->second, p.a(0));
            it->second.dec.limpar();
        }
        devolver(p, 0, 132);
    }},
    {"sceVideocodecDelete", [](Psp& p) {
        const auto it = p.midia->video->codec.find(p.a(0));
        if (it != p.midia->video->codec.end()) {
            if (it->second.planos) p.part_usuario.soltar(it->second.planos);
            p.midia->video->codec.erase(it);
        }
        devolver(p, 0, 21000);
    }},
    {"sceVideocodecGetVersion", [](Psp& p) { if (ctx_ok(p)) p.w32(p.a(0) + VxVersao, 0x78), devolver(p, 0, 94); }},
    {"sceVideocodecSetMemory", nada}, {"sceVideocodecScanHeader", nada}, {"sceVideocodecGetFrameCrop", nada}, {"sceVideocodecGetSEI", nada},
    {"sceVideocodecSetMode", nada, 0, 0x893B32B1}, {"sceVideocodecCopyYCbCr", nada, 0, 0xD95C24D5},
};
}  // namespace

void indice_mp4(ArqMp4& a, const uint8_t* b, size_t n) {
    while (a.pos < n && mais_indice(a, b + a.pos, n - (size_t)a.pos)) {}
}
void mp4_volta(Psp& p, const uint32_t* w, uint32_t r) {
    Video& v = *p.midia->video;
    switch (w[4]) {
        case FzVez: {
            const uint32_t x[5] = {w[0], w[1], w[2], w[3], w[4]};
            if (!minha_vez(p, x)) return;
            return w[1] ? por(p, w[0], w[1], w[2], w[3], false) : pedir_indice(p, w[0]);
        }
        case FzCabecalho:
        case FzCabLido: {
            const auto it = v.mp4.find(w[0]);
            if (it == v.mp4.end()) return acabar(p, M4Valor, 0);
            ArqMp4& a = it->second;
            if (w[4] == FzCabecalho) return ler(p, leitor_de(a.cb), a.buf, a.tam, {w[0], 0, 0, 0, FzCabLido});
            const uint8_t* b = (int32_t)r > 0 ? p.ptr(a.buf, std::min(r, a.tam)) : nullptr;
            if (b && mais_indice(a, b, std::min(r, a.tam))) return pedir_indice(p, w[0]);
            if (a.falta) ler_indice(a);     // arquivo cortado: vale o que veio
            return acabar(p, 0, 100);
        }
        case FzPor: {
            const auto it = v.pista.find(w[0]);
            if (it == v.pista.end()) return acabar(p, w[2], 0);
            return ler(p, leitor_de(it->second.cb), p.r32(w[0] + TrBuf), p.r32(w[0] + TrBufTam), {w[0], w[1], w[2], w[3], FzPorLido});
        }
        case FzPorLido:
            p.w32(w[0] + TrTem, (int32_t)r > 0 ? std::min(r, p.r32(w[0] + TrBufTam)) : 0);
            return por(p, w[0], w[1], w[2], w[3], true);
    }
}
void registrar_mp4(Psp& p) {
    PSP_FUNCS(p, "sceMp4", kMp4);
    PSP_FUNCS(p, "sceVideocodec", kVideocodec);
}
}  // namespace rhemu::psp
