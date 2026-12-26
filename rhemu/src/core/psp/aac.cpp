// RH-Emu — PSP: som AAC (D-390): o decodificador e a biblioteca sceAac. O AAC-LC é do FAAD2 (GPL 2 ou mais nova). O que cada
// função do sceAac faz foi conferido no PPSSPP e no JPCSP (GPL); nenhum programa livre de teste passa por ela.
#include <algorithm>
#include <cstring>

#include "aac_ponte.h"
#include "midia.hpp"

namespace rhemu::psp {

// ------------------------------------------------------------------ decodificador
bool DecAac::abrir(int f, int cn) {
    fechar();
    hz = f, canais = cn;
    d_ = ::aac_abrir(f, cn);
    return d_ != nullptr;
}
void DecAac::fechar() {
    if (d_) ::aac_fechar(d_);
    d_ = nullptr, ultimo_.clear(), quadros = 0;
}
int DecAac::quadro(const uint8_t* d, size_t n, int16_t* sai) {
    if (!d_ || !d || !n) return 0;
    uint32_t s[2];
    ::aac_semente(d_, s, 0);
    const int leu = ::aac_quadro(d_, d, (int)n, sai);
    if (leu <= 0) {     // recomeça: o próximo quadro bom não herda nada do ruim
        const uint32_t q = quadros;
        if (!abrir(hz, canais)) return 0;
        quadros = q;
        return 0;
    }
    ultimo_.assign(d, d + std::min((size_t)leu, n)), semente_[0] = s[0], semente_[1] = s[1], quadros++;
    return leu;
}
void DecAac::arq(Arq& a) {
    uint8_t ab = d_ != nullptr;
    a.vs(ab, hz, canais, quadros, ultimo_, semente_[0], semente_[1]);
    if (!a.lendo) return;
    // O AAC-LC só herda do quadro anterior a metade da janela e a semente do ruído: decodifica esse quadro de novo.
    const std::vector<uint8_t> u = ultimo_;
    const uint32_t q = quadros, s0 = semente_[0], s1 = semente_[1];
    fechar();
    if (!ab) return;
    if (!abrir(hz, canais)) return void(a.ok = false);
    if (u.empty()) return;
    semente_[0] = s0, semente_[1] = s1;
    ::aac_semente(d_, semente_, 1);
    quadro(u.data(), u.size(), nullptr);
    quadros = q;
}
// O tamanho do cabeçalho ADTS (0 = não há) e o do quadro inteiro.
int cab_adts(const uint8_t* b, size_t n, int& quadro) {
    if (n < 7 || b[0] != 0xFF || (b[1] & 0xF6) != 0xF0) return 0;
    quadro = (b[3] & 3) << 11 | b[4] << 3 | b[5] >> 5;
    const int c = b[1] & 1 ? 7 : 9;
    return quadro > c ? c : 0;
}

namespace {
// ------------------------------------------------------------------ sceAac
// O buffer de entrada tem 1600 bytes de reserva e um anel de duas metades; o de saída é usado aos pedaços de um quadro.
constexpr uint32_t kReserva = 1600;
constexpr uint32_t AaNumero = 0x80691001, AaEnd = 0x80691002, AaParam = 0x80691003, AaSemInit = 0x80691103, AaCheio = 0x80691201, AaDados = 0x80691401;

uint32_t anel(const TocaAac& a) { return (a.tam - kReserva) & ~1u; }
uint32_t lugar(const TocaAac& a, uint64_t pos) { return a.buf + kReserva + (uint32_t)(pos % anel(a)); }
uint32_t cabe(const TocaAac& a) { return anel(a) - (uint32_t)(a.posto - a.lido); }
uint32_t resta(const TocaAac& a) { return a.fonte < a.fim ? (uint32_t)std::min<uint64_t>(a.fim - a.fonte, 0x7FFFFFFF) : 0; }
void voltar(TocaAac& a) { a.posto = a.lido = 0, a.fonte = a.ini; }

TocaAac* aac_de(Psp& p) {
    if (p.a(0) >= p.midia->aac.size()) return p.ret(AaNumero), nullptr;
    TocaAac& a = p.midia->aac[p.a(0)];
    return a.usado ? &a : (p.ret(AaSemInit), nullptr);
}
void aac_init(Psp& p) {
    const uint32_t e = p.a(0);
    if (!p.valido4(e, 40)) return p.ret(AaEnd);
    TocaAac a;
    a.ini = p.r32(e) | (uint64_t)p.r32(e + 4) << 32, a.fim = p.r32(e + 8);
    a.buf = p.r32(e + 16), a.tam = p.r32(e + 20), a.pcm = p.r32(e + 24), a.tam_pcm = p.r32(e + 28), a.hz = (int)p.r32(e + 32);
    if (!a.buf || !a.pcm) return p.ret(AaEnd);
    if (a.ini > a.fim || (int32_t)a.tam < 8192 || (int32_t)a.tam_pcm < 8192) return p.ret(AaParam);
    if (a.hz != 24000 && a.hz != 32000 && a.hz != 44100 && a.hz != 48000) return p.ret(AaParam);
    a.usado = 1, voltar(a);
    auto& v = p.midia->aac;
    if (v.empty()) v.resize(2);     // sem o InitResource
    for (uint32_t i = 0; i < v.size(); i++)
        if (!v[i].usado) return v[i] = std::move(a), v[i].dec.abrir(v[i].hz, 2), devolver(p, i, 230);
    p.ret(AaCheio);
}
void aac_decodificar(Psp& p) {
    TocaAac* a = aac_de(p);
    if (!a) return;
    const uint32_t onde = a->pcm + a->saida;
    if (p.valido4(p.a(1))) p.w32(p.a(1), onde);
    std::vector<uint8_t> q((size_t)std::min<uint64_t>(a->posto - a->lido, 1600));
    for (size_t i = 0; i < q.size(); i++) q[i] = p.r8(lugar(*a, a->lido + i));
    int16_t s[1024 * 2] = {};
    int inteiro = 0;
    const int cab = cab_adts(q.data(), q.size(), inteiro);
    if (q.empty() || (cab && (size_t)inteiro > q.size() && !resta(*a))) return devolver(p, 0, 100);     // o fim do som
    int leu = 0;
    if (!cab || (size_t)inteiro <= q.size()) leu = a->dec.quadro(q.data() + cab, (cab ? (size_t)inteiro : q.size()) - (size_t)cab, s);
    if (!leu) {
        a->lido += cab && (size_t)inteiro <= q.size() ? (uint64_t)inteiro : 0;
        return devolver(p, AaDados, 200);
    }
    a->lido += cab ? (uint64_t)inteiro : (uint64_t)leu;
    if (uint8_t* b = p.ptr(onde, sizeof s)) std::memcpy(b, s, sizeof s), p.mudou(onde, sizeof s);
    a->soma += 1024, a->saida += sizeof s;
    if (a->saida + sizeof s > a->tam_pcm) a->saida = 0;
    if (a->laco && a->posto == a->lido && !resta(*a)) voltar(*a), a->laco -= a->laco > 0;
    devolver(p, sizeof s, 1400 + (uint32_t)std::min(leu, 400) * 16 / 10);
}
const Funcao kAac[] = {
    {"sceAacInitResource", [](Psp& p) { p.midia->aac.clear(), p.midia->aac.resize(std::clamp<uint32_t>(p.a(0), 1, 16)), devolver(p, 0, 100); }},
    {"sceAacTermResource", [](Psp& p) { p.midia->aac.clear(), p.ret(0); }},
    {"sceAacInit", aac_init},
    {"sceAacExit", [](Psp& p) {
        if (p.a(0) >= p.midia->aac.size()) return p.ret(AaNumero);
        p.midia->aac[p.a(0)] = {}, p.ret(0);
    }},
    {"sceAacDecode", aac_decodificar},
    {"sceAacGetLoopNum", [](Psp& p) { if (TocaAac* a = aac_de(p)) p.ret((uint32_t)a->laco); }},
    {"sceAacSetLoopNum", [](Psp& p) { if (TocaAac* a = aac_de(p)) a->laco = std::max(p.s(1), -1), p.ret(0); }},
    {"sceAacCheckStreamDataNeeded", [](Psp& p) {
        if (TocaAac* a = aac_de(p)) p.ret(resta(*a) && (cabe(*a) >= anel(*a) / 2 || cabe(*a) >= resta(*a)));
    }},
    {"sceAacGetInfoToAddStreamData", [](Psp& p) {       // número, onde*, quanto*, posição no arquivo*
        TocaAac* a = aac_de(p);
        if (!a) return;
        const uint32_t onde = lugar(*a, a->posto), n = std::min({cabe(*a), resta(*a), a->buf + kReserva + anel(*a) - onde});
        if (p.valido4(p.a(1))) p.w32(p.a(1), n ? onde : 0);
        if (p.valido4(p.a(2))) p.w32(p.a(2), n);
        if (p.valido4(p.a(3))) p.w32(p.a(3), n ? (uint32_t)a->fonte : 0);
        p.ret(0);
    }},
    {"sceAacNotifyAddStreamData", [](Psp& p) {
        if (TocaAac* a = aac_de(p)) {
            const uint32_t n = std::min(p.a(1), cabe(*a));
            a->posto += n, a->fonte += n, p.ret(0);
        }
    }},
    {"sceAacGetMaxOutputSample", [](Psp& p) { if (TocaAac* a = aac_de(p)) p.ret(a->tam_pcm / 4); }},
    {"sceAacGetSumDecodedSample", [](Psp& p) { if (TocaAac* a = aac_de(p)) p.ret(a->soma); }},
    {"sceAacResetPlayPosition", [](Psp& p) {
        if (TocaAac* a = aac_de(p)) voltar(*a), a->soma = 0, a->dec.abrir(a->hz, 2), p.ret(0);
    }},
};
}  // namespace

void registrar_aac(Psp& p) { PSP_FUNCS(p, "sceAac", kAac); }

}  // namespace rhemu::psp
