// RH-Emu — PSP: decodificadores de som (MP3 e ATRAC) e as bibliotecas sceMp3 e sceAudiocodec.
#include "midia.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "atrac_porta.h"
#include "minimp3.h"
#include "video.hpp"

namespace rhemu::psp {

int16_t para_s16(float x) {
    const long v = std::lrintf(x * 32768.0f);
    return (int16_t)std::clamp(v, -32768L, 32767L);
}
void devolver(Psp& p, uint32_t v, uint32_t us) {
    p.ret(v);
    if (p.eu() && p.despacho && p.intr && !p.em_intr) p.esperar_ate(EspOcupada, 0, p.t + (uint64_t)us * 222, false);
}

// ------------------------------------------------------------------ MP3
bool CabMp3::ler(const uint8_t* b, CabMp3& c) {
    static const uint16_t kTaxa[2][15] = {{0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320},
                                          {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160}};
    static const uint16_t kHz3[3] = {44100, 48000, 32000};
    c = {};
    if (b[0] != 0xFF || (b[1] & 0xE0) != 0xE0) return false;
    c.versao = b[1] >> 3 & 3, c.camada = 4 - (b[1] >> 1 & 3);
    const int t = b[2] >> 4, r = b[2] >> 2 & 3;
    if (c.versao == 1 || c.camada != 3 || t == 0 || t == 15 || r == 3) return false;
    c.kbps = kTaxa[c.versao != 3][t], c.hz = kHz3[r] >> (c.versao == 3 ? 0 : c.versao == 2 ? 1 : 2);
    c.canais = b[3] >> 6 == 3 ? 1 : 2, c.amostras = c.versao == 3 ? 1152 : 576;
    c.bytes = c.amostras / 8 * c.kbps * 1000 / c.hz + (b[2] >> 1 & 1);
    return true;
}
void DecMp3::quadro(const uint8_t* d, const CabMp3& c, int16_t* sai) {
    if (e.size() != sizeof(mp3dec_t)) e.assign(sizeof(mp3dec_t), 0), mp3dec_init(reinterpret_cast<mp3dec_t*>(e.data()));
    int16_t s[MINIMP3_MAX_SAMPLES_PER_FRAME] = {};
    mp3dec_frame_info_t i{};
    mp3dec_decode_frame(reinterpret_cast<mp3dec_t*>(e.data()), d, c.bytes, s, &i);
    for (int k = 0; k < c.amostras; k++) sai[2 * k] = s[k * c.canais], sai[2 * k + 1] = s[k * c.canais + c.canais - 1];
}

// ------------------------------------------------------------------ ATRAC3 e ATRAC3+
bool DecAtrac::abrir(bool pl, int cn, int by, bool ju) {
    fechar();
    plus = pl, canais = cn, bytes = by, junto = ju;
    if (cn >= 1 && cn <= 2 && by > 0) d_ = ::at_abrir(pl, cn, by, ju);
    return d_ != nullptr;
}
void DecAtrac::fechar() {
    if (d_) ::at_fechar(d_);
    d_ = nullptr, ultimos_.clear();
}
bool DecAtrac::quadro(const uint8_t* dados, int16_t* sai, int n) {
    if (!d_ || !dados) return false;
    float a[2048], b[2048], *pl[2] = {a, b};
    const int k = ::at_quadro(d_, dados, pl);
    if (k <= 0) return false;
    ultimos_.emplace_back(dados, dados + bytes);
    if (ultimos_.size() > 4) ultimos_.pop_front();
    if (sai)
        for (int i = 0; i < k; i++) {
            const float e = pl[0][i], d = pl[1][i];
            if (n == 1) sai[i] = para_s16(canais == 1 ? e : (e + d) * 0.5f);
            else sai[2 * i] = para_s16(e), sai[2 * i + 1] = para_s16(d);
        }
    return true;
}
void DecAtrac::arq(Arq& a) {
    uint8_t ab = d_ != nullptr;
    a.vs(ab, plus, junto, canais, bytes, ultimos_);
    if (!a.lendo) return;
    const std::deque<std::vector<uint8_t>> q = ultimos_;
    fechar();
    if (!ab) return;
    if (!abrir(plus, canais, bytes, junto)) return void(a.ok = false);
    for (const auto& x : q)
        if ((int)x.size() == bytes) quadro(x.data(), nullptr, 2);
}

Midia::Midia() : video(std::make_unique<Video>()) {}
Midia::~Midia() = default;
void Midia::arq(Psp& p, Arq& a) {
    a.vs(mp3_ligado, codec, aac, at_tipo, at_usado, at_canais);
    for (Mp3& m : mp3) m.arq(a);
    for (DecAtrac& d : at) d.arq(a);
    for (VozAtrac& v : voz) v.arq(a);
    video->arq(p, a);
}

namespace {
// ------------------------------------------------------------------ sceMp3
// O anel de entrada tem 1472 bytes de reserva (onde a biblioteca da Sony junta o quadro que dá a volta) e duas metades.
constexpr uint32_t kReserva = 1472;
constexpr uint32_t kMp3Id = 0x80671001, kMp3Sem = 0x80671102, kMp3SemInfo = 0x80671103;

uint32_t metade(const Mp3& m) { return (m.tam - kReserva) / 2; }
uint32_t lugar(const Mp3& m, int64_t pos) {
    const int64_t n = metade(m) * 2;
    return m.buf + kReserva + (uint32_t)((pos % n + n) % n);
}
// Tudo entregue: a fonte só volta ao começo quando o decodificador chega ao fim da volta.
bool acabou_fonte(const Mp3& m) { return (int64_t)m.fonte >= (int64_t)m.fim; }
void outra_volta(Mp3& m) {
    m.tocando = m.fonte = m.ini, m.lido = m.posto, m.soma = 0;
    if (m.laco > 0) m.laco--;
}
int64_t livre(const Mp3& m) { return (int64_t)metade(m) * 2 + std::max<int64_t>(m.lido, 0) / metade(m) * metade(m) - m.posto; }

Mp3* mp3_de(Psp& p, uint32_t sem) {
    if (p.a(0) >= 2) return p.ret(kMp3Id), nullptr;
    Mp3& m = p.midia->mp3[p.a(0)];
    if (!m.usado || !m.com_dados) return p.ret(sem), nullptr;
    return &m;
}
// GetBitRate e as parecidas: o cabeçalho lido no Init, ou zero no modo de baixo nível.
template <int Mp3::*Campo, uint32_t Sem>
void info(Psp& p) {
    if (p.a(0) >= 2) return p.ret(kMp3Id);
    const Mp3& m = p.midia->mp3[p.a(0)];
    if (!m.usado || (!m.pronto && !m.baixo)) return p.ret(Sem);
    p.ret(m.pronto ? (uint32_t)(m.*Campo) : 0);
}
uint32_t quadros_no_total(const Mp3& m) {
    const int64_t bytes = (int64_t)(uint32_t)m.fim - (int64_t)(uint32_t)m.ini;
    return m.kbps ? (uint32_t)(bytes * m.hz / ((m.versao == 3 ? 144000LL : 72000LL) * m.kbps)) : 0;
}
void ler_anel(Psp& p, const Mp3& m, int64_t de, uint8_t* sai, uint32_t n) {
    for (uint32_t i = 0; i < n; i++) sai[i] = p.r8(lugar(m, de + i));
}
void mp3_init(Psp& p) {
    Mp3* m = mp3_de(p, kMp3Sem);
    if (!m) return;
    m->pronto = 0;
    for (uint32_t i = 0; i < 1440; i++) {
        const uint8_t* b = p.ptr(m->buf + kReserva + i, 4);
        if (!b) break;
        if (b[0] != 0xFF || (b[1] & 0xE0) != 0xE0) continue;
        CabMp3 c;
        const bool ok = CabMp3::ler(b, c);
        if (c.camada == 3 && c.versao != 3 && p.versao_sdk < 0x06000000) return devolver(p, 0x80671301, 200);
        if (!ok) break;
        if (c.hz != 44100 && c.versao == 3 && p.versao_sdk < 0x03090500) return devolver(p, 0x80671302, 200);
        m->versao = c.versao, m->kbps = c.kbps, m->hz = c.hz, m->canais = c.canais, m->max = c.amostras;
        m->lido += i, m->tocando += i;
        m->pronto = 1, m->dec.zerar();
        return devolver(p, 0, 200);
    }
    devolver(p, 0x807F00FD, 200);
}
void mp3_decodificar(Psp& p) {
    if (p.a(0) >= 2) return p.ret(kMp3Id);
    Mp3& m = p.midia->mp3[p.a(0)];
    if (!m.usado || !m.pronto) return p.ret(kMp3SemInfo);
    for (;;) {
        if (m.tocando >= m.fim && m.laco == 0) {
            // No fim ele ainda aponta para o próximo lugar de saída.
            if (p.valido4(p.a(1))) p.w32(p.a(1), m.pcm + m.saida * 4608);
            return devolver(p, 0, 100);
        }
        uint8_t q[1500];
        const int64_t ha = m.posto - m.lido;
        CabMp3 c;
        if (ha < 4) {
            if (m.tocando + 4 > m.fim && m.laco == 0) { m.tocando = m.fim; continue; }
            return p.ret(0x80671402);
        }
        ler_anel(p, m, m.lido, q, 4);
        if (!CabMp3::ler(q, c) || c.hz != m.hz || (m.tocando + c.bytes > m.fim && m.laco == 0)) {
            m.lido++, m.tocando++;
        } else {
            if (ha < c.bytes) return p.ret(0x80671402);
            ler_anel(p, m, m.lido, q, (uint32_t)c.bytes);
            int16_t s[1152 * 2];
            m.dec.quadro(q, c, s);
            const uint32_t onde = m.pcm + m.saida * 4608, n = (uint32_t)c.amostras * 4;
            if (uint8_t* b = p.ptr(onde, n)) std::memcpy(b, s, n);
            if (p.valido4(p.a(1))) p.w32(p.a(1), onde);
            m.saida ^= 1, m.soma += (uint32_t)c.amostras;
            m.lido += c.bytes, m.tocando += (uint64_t)c.bytes;
            if (m.tocando + 4 > m.fim && m.laco != 0) outra_volta(m);     // era o último quadro da volta
            return devolver(p, n, 2300);
        }
        if (m.tocando >= m.fim && m.laco != 0) outra_volta(m);    // lixo até o fim do arquivo
    }
}
void mp3_ir_para(Psp& p, uint32_t quadro) {
    if (p.a(0) >= 2) return p.ret(kMp3Id);
    Mp3& m = p.midia->mp3[p.a(0)];
    if (!m.usado || !m.pronto) return p.ret(kMp3SemInfo);
    if (quadro >= quadros_no_total(m) && quadro) return p.ret(0x80671501);
    m.tocando = m.fonte = m.ini + (quadro ? (uint64_t)quadro * ((m.versao == 3 ? 144000u : 72000u) * (uint64_t)m.kbps) / (uint64_t)m.hz - 1 : 0);
    m.posto = m.lido = 0, m.soma = quadro * (uint32_t)m.max;
    m.dec.zerar();
    p.ret(0);
}
const Funcao kMp3[] = {
    {"sceMp3InitResource", [](Psp& p) {
        if (p.midia->mp3_ligado++) return p.midia->mp3_ligado = 1, p.ret(0);
        devolver(p, 0, 100);
    }},
    {"sceMp3TermResource", [](Psp& p) {
        const bool l = p.midia->mp3_ligado;
        p.midia->mp3_ligado = 0;
        for (Mp3& m : p.midia->mp3) m = {};
        if (l) devolver(p, 0, 100);
        else p.ret(0);
    }},
    {"sceMp3StartEntry", [](Psp& p) { p.ret(0); }}, {"sceMp3EndEntry", [](Psp& p) { p.ret(0); }},
    {"sceMp3ReserveMp3Handle", [](Psp& p) {
        Mp3 m;
        m.usado = 1;
        if (const uint32_t e = p.a(0); p.valido4(e) && p.valido4(e + 28)) {
            m.com_dados = 1;
            m.ini = p.r32(e) | (uint64_t)p.r32(e + 4) << 32, m.fim = p.r32(e + 8) | (uint64_t)p.r32(e + 12) << 32;
            m.buf = p.r32(e + 16), m.tam = p.r32(e + 20), m.pcm = p.r32(e + 24), m.tam_pcm = p.r32(e + 28);
            if (m.ini >= m.fim) return p.ret(0x80671003);
            if (!m.buf || !m.pcm) return p.ret(0x80671002);
            if ((int32_t)m.tam < 8192 || (int32_t)m.tam_pcm < 9216) return p.ret(0x80671003);
            m.fonte = m.tocando = m.ini;
        } else if (e) {
            return p.ret(0x80671002);
        }
        if (p.midia->mp3_ligado)
            for (uint32_t i = 0; i < 2; i++)
                if (!p.midia->mp3[i].usado) return p.midia->mp3[i] = std::move(m), p.ret(i);
        p.ret(0x80671201);
    }},
    {"sceMp3ReleaseMp3Handle", [](Psp& p) {
        if (p.a(0) >= 2) return p.ret(kMp3Id);
        p.midia->mp3[p.a(0)] = {}, p.ret(0);
    }},
    {"sceMp3Init", mp3_init}, {"sceMp3Decode", mp3_decodificar},
    {"sceMp3GetInfoToAddStreamData", [](Psp& p) {
        Mp3* m = mp3_de(p, kMp3Sem);
        if (!m) return;
        uint32_t onde = 0, n = 0, pos = 0;
        if (!acabou_fonte(*m)) {
            const int64_t l = livre(*m);
            onde = lugar(*m, m->posto), pos = (uint32_t)m->fonte;
            n = (uint32_t)std::min<int64_t>(l, m->posto > 0 ? m->buf + m->tam - onde : l);
            if ((int32_t)n <= 0) n = 0;
        }
        if (p.valido4(p.a(1))) p.w32(p.a(1), onde);
        if (p.valido4(p.a(2))) p.w32(p.a(2), n);
        if (p.valido4(p.a(3))) p.w32(p.a(3), pos);
        p.ret(0);
    }},
    {"sceMp3NotifyAddStreamData", [](Psp& p) {
        if (Mp3* m = mp3_de(p, kMp3Sem)) m->posto += p.s(1), m->fonte += (int64_t)p.s(1), p.ret(0);
    }},
    {"sceMp3CheckStreamDataNeeded", [](Psp& p) {
        if (Mp3* m = mp3_de(p, kMp3Sem)) p.ret(!acabou_fonte(*m) && livre(*m) > 0);
    }},
    {"sceMp3SetLoopNum", [](Psp& p) { if (Mp3* m = mp3_de(p, kMp3Sem)) m->laco = std::max(p.s(1), -1), p.ret(0); }},
    {"sceMp3GetLoopNum", [](Psp& p) { if (Mp3* m = mp3_de(p, kMp3Sem)) p.ret((uint32_t)m->laco); }},
    {"sceMp3GetSumDecodedSample", [](Psp& p) { if (Mp3* m = mp3_de(p, kMp3Sem)) p.ret(m->soma); }},
    {"sceMp3GetBitRate", info<&Mp3::kbps, kMp3SemInfo>}, {"sceMp3GetMp3ChannelNum", info<&Mp3::canais, kMp3SemInfo>},
    {"sceMp3GetMaxOutputSample", info<&Mp3::max, kMp3SemInfo>}, {"sceMp3GetSamplingRate", info<&Mp3::hz, kMp3SemInfo>},
    {"sceMp3GetMPEGVersion", info<&Mp3::versao, kMp3Sem>, 0, 0xAE6D2027},
    {"sceMp3GetFrameNum", [](Psp& p) {
        if (p.a(0) >= 2) return p.ret(kMp3Id);
        const Mp3& m = p.midia->mp3[p.a(0)];
        p.ret(m.usado && m.pronto ? quadros_no_total(m) : kMp3SemInfo);
    }, 0, 0x3548AEC8},
    {"sceMp3ResetPlayPosition", [](Psp& p) { mp3_ir_para(p, 0); }},
    {"sceMp3ResetPlayPositionByFrame", [](Psp& p) { mp3_ir_para(p, p.a(1)); }, 0, 0x0840E808},
    {"sceMp3LowLevelInit", [](Psp& p) {
        if (p.a(0) >= 2) return p.ret(kMp3Id);
        Mp3& m = p.midia->mp3[p.a(0)];
        if (!m.usado) return p.ret(kMp3Sem);
        m.baixo = 1, m.dec.zerar(), devolver(p, 0, 200);
    }, 0, 0x1B839B83},
    {"sceMp3LowLevelDecode", [](Psp& p) {   // número, dados, bytes lidos, som, bytes escritos
        if (p.a(0) >= 2) return p.ret(kMp3Id);
        Mp3& m = p.midia->mp3[p.a(0)];
        if (!m.usado || !m.baixo) return p.ret(kMp3Sem);
        const uint8_t* b = p.ptr(p.a(1), 4);
        CabMp3 c;
        if (!b || !CabMp3::ler(b, c) || !(b = p.ptr(p.a(1), (uint32_t)c.bytes))) return devolver(p, 0x807F00FD, 200);
        int16_t s[1152 * 2];
        m.dec.quadro(b, c, s);
        const uint32_t n = (uint32_t)c.amostras * 4;
        if (uint8_t* d = p.ptr(p.a(3), n)) std::memcpy(d, s, n);
        if (p.valido4(p.a(2))) p.w32(p.a(2), (uint32_t)c.bytes);
        if (p.valido4(p.a(4))) p.w32(p.a(4), n);
        devolver(p, 0, 2300);
    }, 0, 0xE3EE2C81},
};

// ------------------------------------------------------------------ sceAudiocodec
// O contexto fica na memória do jogo; cada chamada lê e escreve nele. Endereços da memória do Media Engine, que o jogo só repassa.
enum { AcMagica = 0x00, AcErro = 0x08, AcEdram = 0x0C, AcPrecisa = 0x10, AcAberto = 0x14, AcEnt = 0x18, AcLeu = 0x1C, AcSai = 0x20, AcFez = 0x24, AcFmt = 0x28,
       AcEdram2 = 0x68 };
constexpr uint32_t kAcRuim = 0x807F00FD, kAcParam = 0x807F00FF;
constexpr uint32_t kAt3p = 0x1000, kAt3 = 0x1001, kMp3c = 0x1002, kAac = 0x1003;

struct Plus { uint32_t hz, canais, bytes; };
Plus formato_plus(uint8_t b1, uint8_t b2) {
    static const uint32_t kHzPlus[8] = {32000, 44100, 48000, 0, 0, 0, 0, 0};
    return {kHzPlus[b1 >> 5], (uint32_t)(b1 >> 2 & 7), ((uint32_t)(b1 & 3) << 8 | b2) * 8 + 8};
}
struct Layout { uint16_t bytes; uint8_t canais, junto; uint16_t por_canal; };
bool layout_at3(uint32_t p, Layout& l) {
    static const Layout k[16] = {{0x200, 2, 0, 0x100}, {}, {}, {0x1A8, 2, 0, 0xD4}, {0x180, 2, 0, 0xC0}, {}, {0x130, 2, 0, 0x98}, {}, {}, {0x110, 2, 0, 0x88}, {},
                                 {0xC0, 2, 1, 0x60}, {0x88, 2, 1, 0x44}, {0x60, 2, 1, 0x30}, {0xC0, 1, 0, 0xC0}, {0x98, 1, 0, 0x98}};
    if (p >= 16 || !k[p].bytes) return false;
    return l = k[p], true;
}
bool hz_do_aac(uint32_t hz) {
    for (uint32_t h : {96000u, 88200u, 64000u, 48000u, 44100u, 32000u, 24000u, 22050u, 16000u, 11025u, 8000u})
        if (h == hz) return true;
    return false;
}
bool codec_ok(Psp& p) {
    if (!p.valido4(p.a(0)) || !p.ptr(p.a(0), 128)) return p.ret(0x80000103), false;
    if (p.a(1) < kAt3p || p.a(1) > 0x1005) return p.ret(0x80000004), false;
    return true;
}
void ac_erro(Psp& p, uint32_t c, uint32_t e, uint32_t r = kAcRuim) { p.w32(c + AcErro, e), devolver(p, r, 60); }

void ac_memoria(Psp& p) {
    if (!codec_ok(p)) return;
    const uint32_t c = p.a(0), k = p.a(1);
    p.w32(c + AcMagica, 0x05100601), p.w32(c + AcErro, 0);
    uint32_t n = 0;
    if (k == kAt3p) {
        static const uint32_t kMem[8] = {0, 0x4340, 0x7BC0, 0xBE40, 0x100C0, 0x17BC0, 0x1BE40, 0x1F6C0};
        const Plus f = formato_plus(p.r8(c + AcFmt), p.r8(c + AcFmt + 1));
        if (f.canais) p.w32(c + 0x3C, f.canais);
        if (!f.hz) return devolver(p, kAcRuim, 60);
        p.w32(c + 0x34, f.hz), p.w32(c + 0x40, f.bytes);
        if (!f.canais) return ac_erro(p, c, 0x20F);
        if (f.hz == 32000 && !p.r8(c + AcFmt)) return ac_erro(p, c, 0x20F);
        n = kMem[f.canais];
    } else if (k == kAt3) {
        n = 0x3DE0;
    } else if (k == kMp3c) {
        n = 0x3B68;
    } else if (k == kAac) {
        n = 0x658C;
    } else if (k == 0x1004) {
        return p.ret(kAcParam);
    } else {
        return p.w32(c + AcPrecisa, 0x80000003), p.ret(0);
    }
    p.w32(c + AcPrecisa, n), devolver(p, 0, 60);
}
template <bool Mono>
void ac_abrir(Psp& p) {
    if (!codec_ok(p)) return;
    const uint32_t c = p.a(0), k = p.a(1);
    Midia::Codec& d = p.midia->codec[c];
    d.comecou = 0, d.at.fechar(), d.aac.fechar(), d.mp3.zerar();
    p.w32(c + AcMagica, 0x05100601);
    if (k == kAt3p) {
        const Plus f = formato_plus(p.r8(c + AcFmt), p.r8(c + AcFmt + 1));
        if (!f.hz) return devolver(p, kAcRuim, 60);
        if (!f.canais) return ac_erro(p, c, 0x202);
        if (Mono && f.canais != 1) return devolver(p, kAcParam, 60);
        p.w32(c + 0x48, Mono ? 1 : f.canais == 1 ? 2 : f.canais < 5 ? f.canais : f.canais + 1);
        if (f.hz == 32000) return ac_erro(p, c, 0x201);
        if (f.bytes > 0x1000) return ac_erro(p, c, 0x203);
        p.w32(c + 0x44, (uint32_t)((uint64_t)f.bytes * 8 * f.hz / 2048 / 1000));
        if (p.r32(c + AcAberto) != 1) return ac_erro(p, c, 0x8001);
        d.at.abrir(true, (int)f.canais, (int)f.bytes, false);
    } else if (k == kAt3) {
        Layout l;
        if (!layout_at3(p.r32(c + AcFmt), l)) return ac_erro(p, c, 0x186);
        if (Mono && l.canais != 1) return devolver(p, kAcParam, 60);
        p.w32(c + 0x2C, 44100), p.w32(c + 0x30, l.por_canal);
        if (l.canais == 1) p.w32(c + 0x34, Mono ? 1 : 2);
        d.at.abrir(false, l.canais, l.bytes, l.junto);
    } else if (k == kMp3c) {
        p.w32(c + 0x38, 9999);
        if (Mono) return p.ret(kAcParam);
    } else if (k == kAac) {
        if (Mono || !hz_do_aac(p.r32(c + AcFmt))) return p.ret(kAcParam);
        if (p.r8(c + 0x2C) || p.r8(c + 0x2D)) return devolver(p, kAcParam, 60);
        d.aac.abrir((int)p.r32(c + AcFmt), 2);
    } else {
        return p.ret(kAcParam);
    }
    p.w32(c + AcErro, 0), devolver(p, 0, 200);
}
// O cabeçalho do quadro MP3 vai para o contexto.
bool ac_info_mp3(Psp& p, uint32_t c, CabMp3& cab) {
    const uint8_t* b = p.ptr(p.r32(c + AcEnt), 4);
    if (!b || !CabMp3::ler(b, cab) || (uint32_t)cab.bytes > p.r32(c + AcFmt)) {
        p.w32(c + AcErro, (uint32_t)-2);
        for (uint32_t o = 0x2C; o <= 0x64; o += 4)
            if (o != 0x30 && o != 0x34) p.w32(c + o, ~0u);
        return false;
    }
    const uint8_t v[4] = {b[0], b[1], b[2], b[3]};
    p.w32(c + AcErro, 0), p.w32(c + 0x2C, 0);
    p.w32(c + 0x38, cab.versao == 3 ? 1 : cab.versao == 2 ? 0 : 2), p.w32(c + 0x3C, 3), p.w32(c + 0x40, !(v[1] & 1)), p.w32(c + 0x44, v[2] >> 4);
    p.w32(c + 0x48, cab.versao == 3 ? v[2] >> 2 & 3 : (uint32_t)(v[2] >> 2 & 3)), p.w32(c + 0x4C, v[2] >> 1 & 1), p.w32(c + 0x50, v[2] & 1);
    p.w32(c + 0x54, v[3] >> 6), p.w32(c + 0x58, v[3] >> 4 & 3), p.w32(c + 0x5C, v[3] >> 3 & 1), p.w32(c + 0x60, v[3] >> 2 & 1), p.w32(c + 0x64, v[3] & 3);
    return true;
}
void ac_decodificar(Psp& p) {
    if (!codec_ok(p)) return;
    const uint32_t c = p.a(0), k = p.a(1), ent = p.r32(c + AcEnt), sai = p.r32(c + AcSai);
    Midia::Codec& d = p.midia->codec[c];
    const auto falhou = [&](uint32_t e) { p.w32(c + AcLeu, 0), p.w32(c + AcFez, 0), ac_erro(p, c, e); };
    uint32_t leu = 0, fez = 0, us = 2300;
    int16_t s[2048 * 2];
    if (k == kAt3p) {
        const uint8_t b1 = p.r8(c + AcFmt), b2 = p.r8(c + AcFmt + 1);
        Plus f = formato_plus(b1, b2);
        uint32_t cab = 0;
        if (p.r32(c + 0x30)) {
            if (p.r8(ent) != 0x0F || p.r8(ent + 1) != 0xD0) return falhou(0x211);
            f = formato_plus(p.r8(ent + 2), p.r8(ent + 3)), cab = 8;
            if (f.canais != (uint32_t)(b1 >> 2 & 7)) return falhou(0x213);
        }
        if (!f.canais || f.canais > 2 || f.bytes > 0x1000) return falhou(0x214);
        if (!d.at.aberto() || d.at.bytes != (int)f.bytes || !d.at.plus) d.at.abrir(true, (int)f.canais, (int)f.bytes, false);
        const int n = p.r32(c + 0x48) == 1 ? 1 : 2;
        if (!d.at.quadro(p.ptr(ent + cab, f.bytes), s, n)) return falhou(0x20A);
        leu = f.bytes + cab, fez = d.comecou ? 2048u * 2 * (uint32_t)n : 0, d.comecou = 1, us = 4000;
    } else if (k == kAt3) {
        Layout l;
        if (!layout_at3(p.r32(c + AcFmt), l)) return falhou(0x186);
        if (!d.at.aberto() || d.at.plus) d.at.abrir(false, l.canais, l.bytes, l.junto);
        const uint8_t* b = p.ptr(ent, l.bytes);
        const int n = l.canais == 1 && p.r32(c + 0x34) != 2 ? 1 : 2;
        if (!d.at.quadro(b, s, n)) return falhou(l.junto && b && b[0] >> 2 == 0x28 ? 0x183 : 0x182);
        leu = l.bytes, fez = 1024u * 2 * (uint32_t)n;
    } else if (k == kMp3c) {
        CabMp3 cab;
        const uint8_t* b = ac_info_mp3(p, c, cab) ? p.ptr(ent, (uint32_t)cab.bytes) : nullptr;
        if (!b) return falhou((uint32_t)-2);
        d.mp3.quadro(b, cab, s);
        p.w32(c + 0x30, (uint32_t)cab.canais), p.w32(c + 0x34, cab.versao == 3 ? 2 : 1);
        leu = (uint32_t)cab.bytes, fez = (uint32_t)cab.amostras * 4;
    } else if (k == kAac) {     // os dois primeiros quadros não dão som (pspautotests audio/audiocodec/basic)
        if (!d.aac.aberto()) d.aac.abrir((int)p.r32(c + AcFmt), 2);
        const uint8_t* b = p.ptr(ent, 0x600);
        const int n = d.aac.quadro(b, 0x600, s);
        if (!n) return falhou(0x182);
        leu = (uint32_t)n, fez = d.aac.quadros > 2 ? 4096 : 0, us = 1400 + std::min(leu, 400u) * 16 / 10;
    } else {
        return p.ret(kAcParam);
    }
    if (uint8_t* b = fez ? p.ptr(sai, fez) : nullptr) std::memcpy(b, s, fez);
    p.w32(c + AcErro, 0), p.w32(c + AcLeu, leu), p.w32(c + AcFez, fez), devolver(p, 0, us);
}
void ac_tamanho(Psp& p) {
    if (!codec_ok(p)) return;
    const uint32_t c = p.a(0), k = p.a(1);
    uint32_t n = 0;
    if (k == kAt3p) n = p.r32(c + 0x48) * 0x1000;
    else if (k == kAt3) n = p.r32(c + AcFmt) >= 0xE && p.r32(c + 0x34) != 2 ? 0x800 : 0x1000;
    else if (k == kAac) n = p.r8(c + 0x2D) ? 0x2000 : 0x1000;
    else if (k == kMp3c) {
        if (p.r32(c + 0x38) == 9999) return p.w32(c + AcErro, (uint32_t)-21), devolver(p, kAcRuim, 60);
        n = p.r32(c + 0x38) == 1 ? 0x1200 : 0x900;
    }
    if (p.valido4(p.a(2))) p.w32(p.a(2), n);
    p.ret(0);
}
const Funcao kAudiocodec[] = {
    {"sceAudiocodecCheckNeedMem", ac_memoria}, {"sceAudiocodecInit", ac_abrir<false>}, {"sceAudiocodecInitMono", ac_abrir<true>, 0, 0x3DD7EE1A},
    {"sceAudiocodecDecode", ac_decodificar}, {"sceAudiocodecGetBlockSize", ac_tamanho, 0, 0x59176A0F},
    {"sceAudiocodecGetInfo", [](Psp& p) {
        if (!codec_ok(p)) return;
        CabMp3 c;
        if (p.a(1) == kMp3c && !ac_info_mp3(p, p.a(0), c)) return devolver(p, kAcRuim, 60);
        devolver(p, 0, 60);
    }},
    {"sceAudiocodecGetEDRAM", [](Psp& p) {
        if (codec_ok(p)) p.w32(p.a(0) + AcEdram, 0x18EAC0), p.w32(p.a(0) + AcEdram2, 0x18EA90), devolver(p, 0, 60);
    }},
    {"sceAudiocodecReleaseEDRAM", [](Psp& p) {
        if (!p.valido4(p.a(0)) || !p.ptr(p.a(0), 128)) return p.ret(0x80000103);
        p.midia->codec.erase(p.a(0));
        p.w32(p.a(0) + AcEdram, 0), p.w32(p.a(0) + AcEdram2, 0), devolver(p, 0, 60);
    }},
};
}  // namespace

void registrar_midia(Psp& p) {
    PSP_FUNCS(p, "sceMp3", kMp3);
    PSP_FUNCS(p, "sceAudiocodec", kAudiocodec);
    registrar_atrac(p);
    registrar_aac(p);
    registrar_videos(p);
}

}  // namespace rhemu::psp
