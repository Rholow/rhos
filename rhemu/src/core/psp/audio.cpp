// RH-Emu — PSP: som (S5).
#include "audio.hpp"
#include "midia.hpp"

#include <algorithm>

namespace rhemu::psp {

namespace {
enum : uint32_t {
    SomSemInicio = 0x80260001, SomOcupado = 0x80260002, SomCanal = 0x80260003, SomSemCanal = 0x80260005, SomTamanho = 0x80260006,
    SomFormato = 0x80260007, SomNaoReservado = 0x80260008, SomFreq = 0x8026000A, SomVolume = 0x8026000B, SomJaReservado = 0x80268002,
};
constexpr int64_t kEnvMax = 0x40000000;
}  // namespace

void Audio::reiniciar(Psp& p) {
    for (auto& c : ch) c = {};
    for (auto& v : voz) v = {};
    std::fill(anel.begin(), anel.end(), 0);
    lido = agora(p), sas_ok = 0, grao = 256, vozes = 32, modo_saida = 0;
}
void Audio::arq(Arq& a) {
    a.vs(ch, voz, lido, grao, vozes, modo_saida, sas_ok, freq_sas, semente);
    if (a.lendo) std::fill(anel.begin(), anel.end(), 0);
}
void Audio::somar(Psp& p, Canal& c, uint32_t e, int ve, int vd) {
    const uint64_t ini = std::max(agora(p), c.fim), n = (uint64_t)c.n * 44100 / c.hz;
    c.fim = ini + n;
    c.ultimo = e, c.tocou = 1;
    if (!e) return;
    const uint8_t* b = p.ptr(e, c.n * (c.mono ? 2 : 4));
    if (!b) return;
    for (uint64_t i = 0; i < n; i++) {
        if (ini + i >= lido + kAnel) break;
        const size_t k = c.hz == 44100 ? i : i * c.hz / 44100;
        int16_t s[2];
        if (c.mono) std::memcpy(s, b + 2 * k, 2), s[1] = s[0];
        else std::memcpy(s, b + 4 * k, 4);
        int32_t* o = &anel[((ini + i) % kAnel) * 2];
        o[0] += s[0] * ve >> 15, o[1] += s[1] * vd >> 15;
    }
}
void Audio::levar(Psp& p, std::vector<int16_t>& s) {
    const uint64_t ate = agora(p);
    for (; lido < ate; lido++) {
        int32_t* o = &anel[(lido % kAnel) * 2];
        s.push_back((int16_t)std::clamp(o[0], -32768, 32767)), s.push_back((int16_t)std::clamp(o[1], -32768, 32767));
        o[0] = o[1] = 0;
    }
}

// ------------------------------------------------------------------ mixador SAS
namespace {
void vag_bloco(Psp& p, Voz& v, int32_t n) {
    static const int f0[5] = {0, 60, 115, 98, 122}, f1[5] = {0, 0, -52, -55, -60};
    const uint32_t e = v.end + 16 * (uint32_t)n;
    const uint8_t* b = p.ptr(e, 16);
    if (n < v.bloco || n == 0) { if (n == 0) v.hist[0] = v.hist[1] = 0; }
    v.bloco = n;
    if (!b) return std::fill(std::begin(v.amostra), std::end(v.amostra), 0), void(v.acabou = 1);
    const int f = std::min(b[0] >> 4, 4), s = b[0] & 15;
    if (b[1] & 4) v.laco_bloco = n;
    for (int i = 0; i < 28; i++) {
        const int q = (int16_t)((b[2 + i / 2] >> (i & 1 ? 4 : 0) & 15) << 12) >> s;
        const int x = std::clamp(q + ((v.hist[0] * f0[f] + v.hist[1] * f1[f]) >> 6), -32768, 32767);
        v.hist[1] = v.hist[0], v.hist[0] = x, v.amostra[i] = x;
    }
}
// Uma amostra da voz e o passo dela.
int proxima(Psp& p, Voz& v, uint32_t k, uint32_t& sem) {
    int r = 0;
    switch (v.tipo) {
        case Voz::Vag: {
            const int32_t b = (int32_t)(v.pos / 28);
            if (b != v.bloco) {
                // O fim está nas marcas do bloco ou no tamanho.
                const uint8_t fl = p.r8(v.end + 16 * (uint32_t)b + 1);
                if ((uint32_t)b * 16 >= v.tam || (fl & 7) == 7) {
                    v.acabou = 1, v.fase = 4;
                    return 0;
                }
                vag_bloco(p, v, b);
            }
            r = v.amostra[v.pos % 28];
            v.frac += (uint32_t)v.pitch;
            while (v.frac >= 0x1000) {
                v.frac -= 0x1000, v.pos++;
                if (v.pos % 28 == 0 && (p.r8(v.end + 16 * (uint32_t)(v.pos / 28 - 1) + 1) & 3) == 3 && v.repete) v.pos = (uint32_t)v.laco_bloco * 28;
            }
            return r;
        }
        case Voz::Pcm:
            if (v.pos >= v.tam) {
                if (v.repete && v.laco < v.tam) v.pos = v.laco;
                else return v.acabou = 1, v.fase = 4, 0;
            }
            r = (int16_t)p.r16(v.end + 2 * v.pos);
            v.frac += (uint32_t)v.pitch, v.pos += v.frac >> 12, v.frac &= 0xFFF;
            return r;
        case Voz::Atrac: {
            // Sempre uma amostra na frente, como o PSP: é por isso que ele pega o pedaço seguinte um pouco antes de precisar.
            v.frac += (uint32_t)v.pitch;
            if (!v.pos) {
                bool a = false;
                v.pos = 1, v.ant = p.midia->voz[k].proxima(p, a);
                if (a) return v.acabou = 1, v.fase = 4, v.alt = 0, 0;
            }
            const int r0 = v.ant;
            for (; v.frac >= 0x1000; v.frac -= 0x1000) {
                bool acabou = false;
                v.ant = p.midia->voz[k].proxima(p, acabou);
                if (acabou) return v.acabou = 1, v.fase = 4, v.alt = 0, r0;
            }
            return r0;
        }
        case Voz::Ruido:
            sem = sem * 1664525 + 1013904223;
            v.frac += (uint32_t)(v.ruido + 1);
            if (v.frac >= 64) v.frac = 0, v.ant = (int16_t)(sem >> 16);
            return v.ant;
        case Voz::Onda: v.frac += (uint32_t)v.pitch, v.frac &= 0xFFFFF; return v.frac < 0x80000 ? 0x3FFF : -0x3FFF;
        case Voz::Triangulo: v.frac += (uint32_t)v.pitch, v.frac &= 0xFFFFF; return (int)(v.frac < 0x80000 ? v.frac >> 4 : (0xFFFFF - v.frac) >> 4) - 0x3FFF;
        default: return 0;
    }
}
void envelope(Voz& v) {
    const auto anda = [&](int taxa, int modo) {
        const int64_t r = taxa;
        switch (modo) {
            case 0: v.alt += r; break;
            case 1: v.alt -= r; break;
            case 2: v.alt += v.alt <= kEnvMax * 3 / 4 ? r : r / 4; break;
            case 3: v.alt -= ((v.alt * r) >> 32) + 1; break;
            case 4: v.alt += (((kEnvMax - v.alt) * r) >> 32) + 1; break;
            default: v.alt = r;
        }
    };
    switch (v.fase) {
        case 0:
            anda(v.taxa[0], v.modo[0]);
            if (v.alt >= kEnvMax || v.alt < 0) v.alt = kEnvMax, v.fase = 1;
            break;
        case 1:
            anda(v.taxa[1], v.modo[1]);
            if (v.alt < v.nivel) v.fase = 2;
            break;
        case 2:
            anda(v.taxa[2], v.modo[2]);
            v.alt = std::clamp<int64_t>(v.alt, 0, kEnvMax);
            if (v.alt == 0) v.fase = 4, v.acabou = 1;
            break;
        case 3:
            anda(v.taxa[3], v.modo[3]);
            if (v.alt <= 0) v.alt = 0, v.fase = 4, v.acabou = 1;
            break;
    }
}
}  // namespace

void Audio::sas(Psp& p, uint32_t, uint32_t saida, bool mistura, int ve, int vd) {
    static thread_local std::vector<int32_t> m;
    m.assign(grao * 2, 0);
    for (auto& v : voz) {
        if (!v.ligada || v.pausa || v.fase == 4 || v.tipo == Voz::Nada) continue;
        for (uint32_t i = 0; i < grao && v.fase != 4; i++) {
            const int s = proxima(p, v, (uint32_t)(&v - voz), semente);
            const int x = (int)((int64_t)s * (v.alt >> 15) >> 15);
            // O efeito de eco não é imitado: a parte "molhada" entra seca, com metade do volume.
            m[2 * i] += x * (v.vol[0] + v.vol[2] / 2) >> 12, m[2 * i + 1] += x * (v.vol[1] + v.vol[3] / 2) >> 12;
            envelope(v);
        }
        if (v.fase == 4) v.acabou = 1, v.ligada = 0;
    }
    uint8_t* o = p.ptr(saida, grao * 4);
    if (!o) return;
    for (uint32_t i = 0; i < grao * 2; i++) {
        int32_t x = m[i];
        if (mistura) {
            int16_t q;
            std::memcpy(&q, o + 2 * i, 2);
            x += q * (i & 1 ? vd : ve) >> 12;
        }
        const int16_t s = (int16_t)std::clamp(x, -32768, 32767);
        std::memcpy(o + 2 * i, &s, 2);
    }
}

namespace {

// ------------------------------------------------------------------ sceAudio
void tocar(Psp& p, uint32_t k, int ve, int vd, uint32_t e, bool espera, uint32_t erro_livre) {
    Canal& c = p.som->ch[k];
    if (ve > 0xFFFF || vd > 0xFFFF) return p.ret(SomVolume);
    if (!c.reservado) return p.ret(erro_livre);
    if (espera) {
        if (!p.intr || !p.despacho) return p.ret(ErrNaoPodeEsperar);
        if (p.em_intr) return p.ret(ErrContexto);
    }
    const uint64_t agora = p.som->agora(p);
    const bool cheio = c.fim > agora;
    if (cheio && !espera) return p.ret(SomOcupado);
    if (ve >= 0) c.vol_e = (uint32_t)ve;
    if (vd >= 0) c.vol_d = (uint32_t)vd;
    const uint64_t fim = c.fim;
    p.som->somar(p, c, e, (int)c.vol_e, (int)c.vol_d);
    p.ret(c.n);
    p.gastar(1000);
    if (cheio) p.esperar_ate(EspAudio, (int)k + 1, (fim * kHz + 44099) / 44100, false);
}
bool canal(Psp& p, uint32_t k) {
    if (k < 8) return true;
    p.ret(SomCanal);
    return false;
}
void reservar(Psp& p, int k, uint32_t n, uint32_t f) {
    Audio& s = *p.som;
    if (k < 0) {
        for (k = 7; k >= 0 && (s.ch[k].reservado || s.ch[k].fim > s.agora(p));) k--;     // um canal solto só volta quando o som dele acaba
        if (k < 0) return p.ret(SomSemCanal);
    }
    if (k >= 8) return p.ret(SomCanal);
    if ((n & 63) || !n || n > 0xFFC0) return p.ret(SomTamanho);
    if (f != 0 && f != 0x10) return p.ret(SomFormato);
    if (s.ch[k].reservado) return p.ret(SomCanal);
    const uint64_t fim = s.ch[k].fim;
    s.ch[k] = {};
    s.ch[k].reservado = 1, s.ch[k].mono = f == 0x10, s.ch[k].n = n, s.ch[k].fim = fim;
    p.ret((uint32_t)k);
}
void soltar(Psp& p, uint32_t k) {
    if (!canal(p, k)) return;
    Canal& c = p.som->ch[k];
    if (!c.reservado) return p.ret(SomSemInicio);
    const uint64_t fim = c.fim;
    c = {}, c.fim = fim;
    p.ret(0);
}
void resto(Psp& p) {
    if (!canal(p, p.a(0))) return;
    const Canal& c = p.som->ch[p.a(0)];
    const uint64_t a = p.som->agora(p);
    p.ret(c.reservado && c.fim > a ? (uint32_t)std::min<uint64_t>(c.fim - a, c.n) : 0);
}
void reservar_src(Psp& p, uint32_t n, uint32_t hz, uint32_t f) {
    static const uint32_t ok[] = {0, 44100, 22050, 11025, 32000, 16000, 8000, 48000, 24000, 12000};
    if (n < 17 || n > 4111) return p.ret(SomTamanho);
    if (f != 2) return p.ret(f == 4 ? 0x80000003 : (uint32_t)SomTamanho);
    if (std::find(std::begin(ok), std::end(ok), hz) == std::end(ok)) return p.ret(SomFreq);
    Canal& c = p.som->ch[8];
    if (c.reservado) return p.ret(SomJaReservado);
    c = {};
    c.reservado = 1, c.n = n, c.hz = hz ? hz : 44100;
    p.ret(0);
}
void soltar_src(Psp& p) {
    Canal& c = p.som->ch[8];
    if (!c.reservado) return p.ret(SomNaoReservado);
    if (c.fim > p.som->agora(p)) return p.ret(SomOcupado);
    c = {};
    p.ret(0);
}
void tocar_src(Psp& p, uint32_t vol, uint32_t e) {
    if (vol > 0xFFFFF) return p.ret(SomVolume);
    Canal& c = p.som->ch[8];
    if (!c.reservado) return p.ret(SomNaoReservado);
    if (!e && !c.tocou) return p.ret(0);
    tocar(p, 8, (int)std::min(vol, 0xFFFFu), (int)std::min(vol, 0xFFFFu), e, true, SomNaoReservado);
}
void entrada_som(Psp& p, uint32_t n, uint32_t hz, uint32_t e, bool espera) {
    if ((n & 63) || !n || n > 0x40000000) return p.ret(SomTamanho);
    if (hz != 44100 && hz != 22050 && hz != 11025) return p.ret(SomFreq);
    if (uint8_t* b = p.ptr(e, n * 2)) std::memset(b, 0, n * 2);
    p.ret(n);
    if (espera && p.despacho && p.intr && !p.em_intr) p.esperar_ate(EspAudio, 100, p.t + (uint64_t)n * kHz / hz, false);
}
void nada(Psp& p) { p.ret(0); }
const Funcao kAudio[] = {
    {"sceAudioOutput", [](Psp& p) { if (canal(p, p.a(0))) tocar(p, p.a(0), p.s(1), p.s(1), p.a(2), false, SomSemInicio); }},
    {"sceAudioOutputBlocking", [](Psp& p) { if (canal(p, p.a(0))) tocar(p, p.a(0), p.s(1), p.s(1), p.a(2), true, SomSemInicio); }},
    {"sceAudioOutputPanned", [](Psp& p) { if (canal(p, p.a(0))) tocar(p, p.a(0), p.s(1), p.s(2), p.a(3), false, SomSemInicio); }},
    {"sceAudioOutputPannedBlocking", [](Psp& p) { if (canal(p, p.a(0))) tocar(p, p.a(0), p.s(1), p.s(2), p.a(3), true, SomSemInicio); }},
    {"sceAudioChReserve", [](Psp& p) { reservar(p, p.s(0), p.a(1), p.a(2)); }},
    {"sceAudioOneshotOutput", nada},
    {"sceAudioChRelease", [](Psp& p) { soltar(p, p.a(0)); }},
    {"sceAudioGetChannelRestLen", resto},
    {"sceAudioGetChannelRestLength", resto},
    {"sceAudioSetChannelDataLen", [](Psp& p) {
        if (!canal(p, p.a(0))) return;
        Canal& c = p.som->ch[p.a(0)];
        if (!c.reservado) return p.ret(SomSemInicio);
        const uint32_t n = p.a(1);
        if ((n & 63) || !n || n > 0xFFC0) return p.ret(SomTamanho);
        c.n = n, p.ret(0);
    }},
    {"sceAudioChangeChannelConfig", [](Psp& p) {
        if (!canal(p, p.a(0))) return;
        Canal& c = p.som->ch[p.a(0)];
        if (!c.reservado) return p.ret(SomSemInicio);
        if (p.a(1) != 0 && p.a(1) != 0x10) return p.ret(SomFormato);
        c.mono = p.a(1) == 0x10, p.ret(0);
    }},
    {"sceAudioChangeChannelVolume", [](Psp& p) {
        if (!canal(p, p.a(0))) return;
        Canal& c = p.som->ch[p.a(0)];
        if (p.s(1) > 0xFFFF || p.s(2) > 0xFFFF) return p.ret(SomVolume);
        if (!c.reservado) return p.ret(SomSemInicio);
        if (p.s(1) >= 0) c.vol_e = p.a(1);
        if (p.s(2) >= 0) c.vol_d = p.a(2);
        p.ret(0);
    }},
    {"sceAudioOutput2Reserve", [](Psp& p) { reservar_src(p, p.a(0), 44100, 2); }},
    {"sceAudioOutput2Release", soltar_src},
    {"sceAudioOutput2OutputBlocking", [](Psp& p) { tocar_src(p, p.a(0), p.a(1)); }},
    {"sceAudioOutput2ChangeLength", [](Psp& p) {
        Canal& c = p.som->ch[8];
        if (p.a(0) < 17 || p.a(0) > 4111) return p.ret(SomTamanho);
        if (!c.reservado) return p.ret(SomNaoReservado);
        c.n = p.a(0), p.ret(0);
    }},
    {"sceAudioOutput2GetRestSample", [](Psp& p) {
        const Canal& c = p.som->ch[8];
        if (!c.reservado) return p.ret(SomNaoReservado);
        const uint64_t a = p.som->agora(p);
        p.ret(c.fim > a ? (uint32_t)std::min<uint64_t>((c.fim - a) * c.hz / 44100, c.n) : 0);
    }},
    {"sceAudioSRCChReserve", [](Psp& p) { reservar_src(p, p.a(0), p.a(1), p.a(2)); }},
    {"sceAudioSRCChRelease", soltar_src},
    {"sceAudioSRCOutputBlocking", [](Psp& p) { tocar_src(p, p.a(0), p.a(1)); }},
    {"sceAudioInputInit", nada},
    {"sceAudioInputInitEx", nada},
    {"sceAudioInput", [](Psp& p) { entrada_som(p, p.a(0), p.a(1), p.a(2), false); }},
    {"sceAudioInputBlocking", [](Psp& p) { entrada_som(p, p.a(0), p.a(1), p.a(2), true); }},
    {"sceAudioWaitInputEnd", nada},
    {"sceAudioPollInputEnd", nada},
    {"sceAudioGetInputLength", nada},
};
const Funcao kVaudio[] = {
    {"sceVaudioChReserve", [](Psp& p) { reservar_src(p, p.a(0), p.a(1), p.a(2)); }},
    {"sceVaudioChRelease", soltar_src},
    {"sceVaudioOutputBlocking", [](Psp& p) { tocar_src(p, p.a(0), p.a(1)); }},
    {"sceVaudioSetEffectType", nada},
    {"sceVaudioSetAlcMode", nada},
};

// ------------------------------------------------------------------ sceSasCore
enum : uint32_t {
    SasEnd = 0x80420001, SasVozes = 0x80420002, SasGrao = 0x80420003, SasModo = 0x80420004, SasFreq = 0x80420005, SasVoz = 0x80420010,
    SasCurva = 0x80420013, SasParam = 0x80420014, SasPausada = 0x80420016, SasVolume = 0x80420018, SasAdsr = 0x80420019, SasTam = 0x8042001A,
    SasRuido = 0x80420011, SasPitch = 0x80420012, SasPausadaOuAtiva = 0x80420016, SasEco = 0x80420020, SasSemInicio = 0x80420100,
};
Voz* voz_de(Psp& p) {
    if (p.a(0) & 63) return p.ret(SasEnd), nullptr;
    if (p.a(1) >= 32) return p.ret(SasVoz), nullptr;
    if (!p.som->sas_ok) return p.ret(SasSemInicio), nullptr;
    return &p.som->voz[p.a(1)];
}
int taxa_simples(int n) {
    n &= 0x7F;
    if (n == 0x7F) return 0;
    const int r = ((7 - (n & 3)) << 26) >> (n >> 2);
    return r ? r : 1;
}
const Funcao kSas[] = {
    {"__sceSasInit", [](Psp& p) {
        Audio& s = *p.som;
        const uint32_t core = p.a(0), grao = p.a(1), n = p.a(2), modo = p.a(3), hz = p.a(4);
        if (core & 63) return p.ret(SasEnd);
        if (n < 1 || n > 32) return p.ret(SasVozes);
        if (grao < 0x40 || grao > 0x800 || (grao & 0x1F)) return p.ret(SasGrao);
        if (modo > 1) return p.ret(SasModo);
        if (hz != 44100 && hz != 48000) return p.ret(SasFreq);
        for (auto& v : s.voz) v = {};
        s.grao = grao, s.vozes = n, s.modo_saida = modo, s.sas_ok = 1, s.freq_sas = hz;
        p.ret(0);
    }},
    {"__sceSasCore", [](Psp& p) {
        if (!p.som->sas_ok) return p.ret(SasSemInicio);
        p.som->sas(p, p.a(0), p.a(1), false, 0, 0);
        p.ret(0);
        p.gastar_us(60 + p.som->grao / 4);
    }},
    {"__sceSasCoreWithMix", [](Psp& p) {
        if (!p.som->sas_ok) return p.ret(SasSemInicio);
        p.som->sas(p, p.a(0), p.a(1), true, p.s(2), p.s(3));
        p.ret(0);
        p.gastar_us(60 + p.som->grao / 4);
    }},
    {"__sceSasGetEndFlag", [](Psp& p) {
        uint32_t f = 0;
        for (uint32_t i = 0; i < 32; i++) f |= (uint32_t)(p.som->voz[i].acabou || !p.som->voz[i].ligada) << i;
        p.ret(f);
    }},
    {"__sceSasSetVoice", [](Psp& p) {
        Voz* v = voz_de(p);
        if (!v) return;
        const int tam = p.s(3);
        if (tam == 0 || (tam & 15)) return p.ret(SasParam);
        if (p.a(4) > 1) return p.ret(0x80420015);
        if (!p.valido(p.a(2))) return p.ret(0);
        v->tipo = Voz::Vag, v->end = p.a(2), v->tam = tam < 0 ? 0 : (uint32_t)tam, v->repete = (uint8_t)p.a(4), v->bloco = -1, v->laco_bloco = 0;
        p.ret(0);
    }},
    {"__sceSasSetVoicePCM", [](Psp& p) {
        Voz* v = voz_de(p);
        if (!v) return;
        const int n = p.s(3), laco = p.s(4);
        if (n <= 0 || n > 0x10000) return p.ret(SasParam);
        if (laco >= n) return p.ret(0x80420015);
        v->tipo = Voz::Pcm, v->end = p.a(2), v->tam = (uint32_t)n, v->repete = laco >= 0, v->laco = laco >= 0 ? (uint32_t)laco : 0;
        p.ret(0);
    }},
    {"__sceSasSetPitch", [](Psp& p) {
        Voz* v = voz_de(p);
        if (!v) return;
        if (p.s(2) < 0 || p.s(2) > 0x4000) return p.ret(SasPitch);
        v->pitch = p.s(2), p.ret(0);
    }},
    {"__sceSasSetVolume", [](Psp& p) {
        Voz* v = voz_de(p);
        if (!v) return;
        for (int i = 0; i < 4; i++)
            if (std::abs((int64_t)p.s(2 + i)) > 0x1000) return p.ret(SasVolume);
        for (int i = 0; i < 4; i++) v->vol[i] = p.s(2 + i);
        p.ret(0);
    }},
    {"__sceSasSetKeyOn", [](Psp& p) {
        Voz* v = voz_de(p);
        if (!v) return;
        if (v->pausa || v->ligada) return p.ret(SasPausada);
        v->ligada = 1, v->acabou = 0, v->pos = v->frac = 0, v->bloco = -1, v->fase = 0, v->alt = 0;
        p.ret(0);
    }},
    {"__sceSasSetKeyOff", [](Psp& p) {
        Voz* v = voz_de(p);
        if (!v) return;
        if (v->pausa || !v->ligada) return p.ret(SasPausada);
        v->fase = 3;
        p.ret(0);
    }},
    {"__sceSasSetPause", [](Psp& p) {
        for (uint32_t i = 0; i < 32; i++)
            if (p.a(1) >> i & 1) p.som->voz[i].pausa = p.a(2) != 0;
        p.ret(0);
    }},
    {"__sceSasGetPauseFlag", [](Psp& p) {
        uint32_t f = 0;
        for (uint32_t i = 0; i < 32; i++) f |= (uint32_t)p.som->voz[i].pausa << i;
        p.ret(f);
    }},
    {"__sceSasSetADSR", [](Psp& p) {
        Voz* v = voz_de(p);
        if (!v) return;
        uint32_t ruim = 0;
        for (int i = 0; i < 4; i++) ruim |= p.s(3 + i) < 0 ? 1u << i : 0;
        if (ruim & p.a(2)) return p.ret(SasAdsr);
        for (int i = 0; i < 4; i++)
            if (p.a(2) >> i & 1) v->taxa[i] = p.s(3 + i);
        p.ret(0);
    }},
    {"__sceSasSetADSRmode", [](Psp& p) {
        Voz* v = voz_de(p);
        if (!v) return;
        for (int i = 0; i < 4; i++) {
            const int m = p.s(3 + i);
            if (!(p.a(2) >> i & 1)) continue;
            if (m < 0 || m > 5 || (i == 0 && (m & 1)) || ((i == 1 || i == 3) && !(m & 1))) return p.ret(SasCurva);
        }
        for (int i = 0; i < 4; i++)
            if (p.a(2) >> i & 1) v->modo[i] = p.s(3 + i);
        p.ret(0);
    }},
    {"__sceSasSetSimpleADSR", [](Psp& p) {
        Voz* v = voz_de(p);
        if (!v) return;
        const uint32_t e1 = p.a(2) & 0xFFFF, e2 = p.a(3) & 0xFFFF;
        if ((e2 >> 13) == 7 || (e2 >> 13) == 5) return p.ret(SasAdsr);
        v->taxa[0] = taxa_simples((int)(e1 >> 8)), v->modo[0] = e1 & 0x8000 ? 2 : 0;
        const int d = (int)(e1 >> 4 & 15);
        v->taxa[1] = d ? (int32_t)(0x80000000u >> d) : 0x7FFFFFFF, v->modo[1] = 3;
        v->nivel = (int32_t)(((e1 & 15) + 1) << 26);
        static const int ms[8] = {0, 1, 0, 1, 2, 3, 4, 3};
        v->modo[2] = (e2 >> 13) == 0 ? 0 : (e2 >> 13) == 2 ? 1 : (e2 >> 13) == 4 ? 2 : (e2 >> 13) == 6 ? 3 : ms[e2 >> 13];
        v->taxa[2] = taxa_simples((int)(e2 >> 6));
        if (v->modo[2] == 3) v->taxa[2] = (e2 >> 6 & 0x7F) >= 0x7C ? 0 : (int32_t)(0x80000000u >> std::min(e2 >> 8 & 31, 31u));
        const uint32_t r = e2 & 31;
        v->modo[3] = e2 & 0x20 ? 3 : 1;
        if (r == 31) v->taxa[3] = 0;
        else if (v->modo[3] == 3) v->taxa[3] = r ? (int32_t)(0x80000000u >> r) : 0x7FFFFFFF;
        else v->taxa[3] = r == 30 ? 0x40000000 : r == 29 ? 1 : (int32_t)(0x10000000u >> r);
        p.ret(0);
    }},
    {"__sceSasSetSL", [](Psp& p) {
        if (Voz* v = voz_de(p)) v->nivel = p.s(2), p.ret(0);
    }},
    {"__sceSasGetEnvelopeHeight", [](Psp& p) {
        if (Voz* v = voz_de(p)) p.ret((uint32_t)v->alt);
    }},
    {"__sceSasGetAllEnvelopeHeights", [](Psp& p) {
        for (uint32_t i = 0; i < 32; i++) p.w32(p.a(1) + 4 * i, (uint32_t)p.som->voz[i].alt);
        p.ret(0);
    }},
    {"__sceSasSetNoise", [](Psp& p) {
        Voz* v = voz_de(p);
        if (!v) return;
        if (p.a(2) >= 64) return p.ret(SasRuido);
        v->tipo = Voz::Ruido, v->ruido = p.s(2), p.ret(0);
    }},
    {"__sceSasSetSteepWave", [](Psp& p) {
        if (Voz* v = voz_de(p)) v->tipo = Voz::Onda, p.ret(0);
    }},
    {"__sceSasSetTriangularWave", [](Psp& p) {
        if (Voz* v = voz_de(p)) v->tipo = Voz::Triangulo, p.ret(0);
    }},
    {"__sceSasSetGrain", [](Psp& p) { p.som->grao = std::clamp(p.a(1), 64u, 2048u), p.ret(0); }},
    {"__sceSasGetGrain", [](Psp& p) { p.ret(p.som->grao); }},
    {"__sceSasSetOutputmode", [](Psp& p) {
        if (p.a(1) > 1) return p.ret(SasModo);
        p.som->modo_saida = p.a(1), p.ret(0);
    }},
    {"__sceSasGetOutputmode", [](Psp& p) { p.ret(p.som->modo_saida); }},
    {"__sceSasRevType", [](Psp& p) { p.ret(p.s(1) < -1 || p.s(1) > 8 ? (uint32_t)SasEco : 0); }},
    {"__sceSasRevParam", [](Psp& p) { p.ret(p.a(1) >= 128 ? 0x80420021 : p.a(2) >= 128 ? 0x80420022 : 0); }},
    {"__sceSasRevEVOL", [](Psp& p) { p.ret(p.a(1) > 0x1000 || p.a(2) > 0x1000 ? 0x80420023 : 0); }},
    {"__sceSasRevVON", nada},
    // O ATRAC3 vem direto do contexto do sceAtrac; o que falta do arquivo chega em pedaços pelo Concatenate.
    {"__sceSasSetVoiceATRAC3", [](Psp& p) {
        Voz* v = voz_de(p);
        if (!v) return;
        VozAtrac& a = p.midia->voz[p.a(1)];
        a.fechar(), a.ctx = p.a(2);
        v->tipo = Voz::Atrac, v->ant = 0, p.ret(0);
    }, 0, 0x4AA9EAD6},
    {"__sceSasConcatenateATRAC3", [](Psp& p) {
        Voz* v = voz_de(p);
        if (!v) return;
        const uint32_t c = p.midia->voz[p.a(1)].ctx + 128;
        if (v->tipo != Voz::Atrac || !p.ptr(c, 128)) return p.ret(0x80420042);
        if (p.r32(c + 60) != ~0u) return p.ret(0x80420042);
        p.w32(c + 60, p.a(2)), p.w32(c + 68, p.a(3)), p.ret(0);
    }, 0, 0x7497EA85},
    {"__sceSasUnsetATRAC3", [](Psp& p) {
        Voz* v = voz_de(p);
        if (!v) return;
        if (v->tipo == Voz::Atrac) v->tipo = Voz::Nada, v->ligada = 0, v->acabou = 1, v->fase = 4, v->alt = 0;
        p.midia->voz[p.a(1)].fechar();
        p.ret(0);
    }, 0, 0xF6107F00},
};
}  // namespace

void registrar_som(Psp& p) {
    PSP_FUNCS(p, "sceAudio", kAudio);
    PSP_FUNCS(p, "sceVaudio", kVaudio);
    PSP_FUNCS(p, "sceSasCore", kSas);
}

}  // namespace rhemu::psp
