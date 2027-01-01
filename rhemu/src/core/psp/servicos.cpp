// RH-Emu — PSP: interrupções, utilidades do kernel, relógio, energia, UMD, controle e tela (S5, D-87).
#include <algorithm>
#include <cmath>
#include <ctime>

#include "ge.hpp"
#include "psp.hpp"

namespace rhemu::psp {

namespace {

// ------------------------------------------------------------------ interrupções
const Funcao kIntr[] = {
    {"sceKernelRegisterSubIntrHandler", [](Psp& p) {
        const uint32_t n = p.a(0), k = p.a(1);
        if (n >= 67 || k >= 32) return p.ret(ErrIntr);
        if (!p.a(2)) return p.ret(ErrIntr);
        // Só o GE (25) e o VBLANK (30) têm subtratadores livres; outras existem mas não têm, e o resto é inválido.
        if (n != 25 && n != 30) {
            static const uint64_t existem = 0xC0FBFFEF38006B2Full;
            return p.ret(n == 66 || (n < 64 && (existem >> n & 1)) || n == 64 ? (uint32_t)ErrSemTratador : (uint32_t)ErrIntr);
        }
        SubIntr& s = p.subintr[n << 8 | k];
        if (s.existe) return p.ret(ErrJaTemTratador);
        s = {p.a(2), p.a(3), 0, 1};
        p.ret(0);
    }},
    {"sceKernelReleaseSubIntrHandler", [](Psp& p) {
        if (p.a(0) >= 67 || p.a(1) >= 32) return p.ret(ErrIntr);
        p.ret(p.subintr.erase(p.a(0) << 8 | p.a(1)) ? 0 : (uint32_t)ErrSemTratador);
    }},
    {"sceKernelEnableSubIntr", [](Psp& p) {
        if (p.a(0) >= 67 || p.a(1) >= 32) return p.ret(ErrIntr);
        const auto it = p.subintr.find(p.a(0) << 8 | p.a(1));
        if (it == p.subintr.end()) return p.ret(ErrSemTratador);
        it->second.ligada = 1;
        p.ret(0);
    }},
    {"sceKernelDisableSubIntr", [](Psp& p) {
        if (p.a(0) >= 67 || p.a(1) >= 32) return p.ret(ErrIntr);
        const auto it = p.subintr.find(p.a(0) << 8 | p.a(1));
        if (it == p.subintr.end()) return p.ret(ErrSemTratador);
        it->second.ligada = 0;
        p.ret(0);
    }},
};
void liga_intr(Psp& p) {
    const bool antes = p.intr;
    p.intr = p.a(0) != 0;
    p.ret(0);
    if (p.intr && !antes) p.adiado = false, p.intr_ligada_mudou();   // quem acordou com elas desligadas entra agora (D-569)
}
void copiar(Psp& p) {
    const uint32_t d = p.a(0), n = p.a(2);
    uint8_t* a = p.ptr(d, n);
    const uint8_t* b = p.ptr(p.a(1), n);
    p.ret(d);
    if (!n || !a || !b) return;
    std::memmove(a, b, n);
    p.mudou(d, n);
    p.gastar(n / 4);
}
const Funcao kBib[] = {
    {"sceKernelCpuSuspendIntr", [](Psp& p) { p.ret(p.intr), p.intr = false; }},
    {"sceKernelCpuResumeIntr", liga_intr},
    {"sceKernelCpuResumeIntrWithSync", liga_intr},
    {"sceKernelIsCpuIntrSuspended", [](Psp& p) { p.ret(p.a(0) == 0); }},
    {"sceKernelIsCpuIntrEnable", [](Psp& p) { p.ret(p.intr); }},
    {"sceKernelMemcpy", copiar},
    {"sceKernelMemset", [](Psp& p) {
        const uint32_t n = p.a(2);
        if (uint8_t* d = n ? p.ptr(p.a(0), n) : nullptr) std::memset(d, (int)p.a(1), n), p.mudou(p.a(0), n), p.gastar(n / 4);
        p.ret(p.a(0));
    }},
    {"sceKernelGetGPI", [](Psp& p) { p.ret(0); }},
};
const Funcao kDmac[] = {
    {"sceDmacMemcpy", [](Psp& p) {
        if (!p.a(2)) return p.ret(ErrTamanhoG);
        if (!p.valido(p.a(0)) || !p.valido(p.a(1))) return p.ret(ErrPonteiro);
        copiar(p);
        p.ret(0);
        if (p.a(2) >= 272) p.esperar_ate(EspOcupada, 0, p.t + p.a(2) * 2, false);
    }},
    {"sceDmacTryMemcpy", [](Psp& p) {
        if (!p.a(2)) return p.ret(ErrTamanhoG);
        if (!p.valido(p.a(0)) || !p.valido(p.a(1))) return p.ret(ErrPonteiro);
        copiar(p);
        p.ret(0);
    }},
};

// ------------------------------------------------------------------ sorteio e resumos
void mt_iniciar(Psp& p, uint32_t e, uint32_t s) {
    p.w32(e, 0);
    for (uint32_t i = 0; i < 624; i++) p.w32(e + 4 + 4 * i, s), s = 0x6C078965 * (s ^ (s >> 30)) + i + 1;
}
uint32_t mt_proximo(Psp& p, uint32_t e) {
    uint32_t i = p.r32(e);
    const auto x = [&](uint32_t k) { return p.r32(e + 4 + 4 * (k % 624)); };
    if (i >= 624) i = 0;
    const uint32_t y0 = (x(i) & 0x80000000) | (x(i + 1) & 0x7FFFFFFF);
    uint32_t y = x(i + 397) ^ (y0 >> 1) ^ (y0 & 1 ? 0x9908B0DF : 0);
    p.w32(e + 4 + 4 * i, y);
    p.w32(e, (i + 1) % 624);
    y ^= y >> 11, y ^= (y << 7) & 0x9D2C5680, y ^= (y << 15) & 0xEFC60000;
    return y ^ (y >> 18);
}
struct Resumo {  // MD5 e SHA-1 pelo mesmo esqueleto
    bool sha;
    uint32_t h[5];
    uint64_t n = 0;
    uint8_t b[64];
    explicit Resumo(bool s) : sha(s), h{0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0}, b{} {}
    static uint32_t rol(uint32_t v, int k) { return v << k | v >> (32 - k); }
    void bloco(const uint8_t* m) {
        uint32_t A = h[0], B = h[1], C = h[2], D = h[3], E = h[4];
        if (sha) {
            uint32_t w[80];
            for (int i = 0; i < 16; i++) std::memcpy(&w[i], m + 4 * i, 4), w[i] = __builtin_bswap32(w[i]);
            for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
            static const uint32_t k[4] = {0x5A827999, 0x6ED9EBA1, 0x8F1BBCDC, 0xCA62C1D6};
            for (int i = 0; i < 80; i++) {
                const int q = i / 20;
                const uint32_t f = q == 0 ? (B & C) | (~B & D) : q == 2 ? (B & C) | (B & D) | (C & D) : B ^ C ^ D;
                const uint32_t x = rol(A, 5) + f + E + k[q] + w[i];
                E = D, D = C, C = rol(B, 30), B = A, A = x;
            }
        } else {
            static const int s[16] = {7, 12, 17, 22, 5, 9, 14, 20, 4, 11, 16, 23, 6, 10, 15, 21};
            for (int i = 0; i < 64; i++) {
                const int q = i / 16, g = q == 0 ? i : q == 1 ? (5 * i + 1) & 15 : q == 2 ? (3 * i + 5) & 15 : (7 * i) & 15;
                const uint32_t f = q == 0 ? (B & C) | (~B & D) : q == 1 ? (D & B) | (~D & C) : q == 2 ? B ^ C ^ D : C ^ (B | ~D);
                uint32_t w;
                std::memcpy(&w, m + 4 * g, 4);
                const uint32_t k = (uint32_t)(int64_t)std::floor(std::fabs(std::sin((double)(i + 1))) * 4294967296.0);
                const uint32_t x = A + f + k + w;
                A = D, D = C, C = B, B += rol(x, s[4 * q + (i & 3)]);
            }
        }
        h[0] += A, h[1] += B, h[2] += C, h[3] += D, h[4] += E;
    }
    void mais(const uint8_t* d, size_t k) {
        while (k) {
            const size_t o = n % 64, q = std::min(k, 64 - o);
            std::memcpy(b + o, d, q);
            n += q, d += q, k -= q;
            if (n % 64 == 0) bloco(b);
        }
    }
    void fim(uint8_t* d) {
        const uint64_t bits = n * 8;
        const uint8_t um = 0x80, zero = 0;
        mais(&um, 1);
        while (n % 64 != 56) mais(&zero, 1);
        uint8_t t[8];
        for (int i = 0; i < 8; i++) t[i] = (uint8_t)(bits >> 8 * (sha ? 7 - i : i));
        mais(t, 8);
        for (int i = 0; i < (sha ? 5 : 4); i++) {
            const uint32_t v = sha ? __builtin_bswap32(h[i]) : h[i];
            std::memcpy(d + 4 * i, &v, 4);
        }
    }
};
// Contexto na memória do jogo: h[4 ou 5], resto, sobra de 64 bytes. O jogo só guarda e devolve.
void resumo_todo(Psp& p, bool sha) {
    const uint32_t n = p.a(1);
    const uint8_t* d = p.ptr(p.a(0), std::max(n, 1u));
    uint8_t* s = p.ptr(p.a(2), sha ? 20 : 16);
    if (!d || !s) return p.ret(~0u);
    Resumo r(sha);
    r.mais(d, n);
    r.fim(s);
    p.ret(0);
}
void resumo_abre(Psp& p, uint32_t e, Resumo& r) {
    uint32_t k = e;
    for (int i = 0; i < (r.sha ? 5 : 4); i++, k += 4) r.h[i] = p.r32(k);
    r.n = p.ler<uint64_t>(k + 8);
    for (int i = 0; i < 64; i++) r.b[i] = p.r8(k + 16 + (uint32_t)i);
}
void resumo_guarda(Psp& p, uint32_t e, const Resumo& r) {
    uint32_t k = e;
    for (int i = 0; i < (r.sha ? 5 : 4); i++, k += 4) p.w32(k, r.h[i]);
    p.w32(k, 0), p.w16(k + 4, 0), p.w16(k + 6, 0);
    p.w64(k + 8, r.n);
    for (int i = 0; i < 64; i++) p.w8(k + 16 + (uint32_t)i, r.b[i]);
}
template <bool sha> void bloco_ini(Psp& p) { resumo_guarda(p, p.a(0), Resumo(sha)), p.ret(0); }
template <bool sha> void bloco_mais(Psp& p) {
    Resumo r(sha);
    resumo_abre(p, p.a(0), r);
    if (const uint8_t* d = p.a(2) ? p.ptr(p.a(1), p.a(2)) : nullptr) r.mais(d, p.a(2));
    resumo_guarda(p, p.a(0), r);
    p.ret(0);
}
template <bool sha> void bloco_fim(Psp& p) {
    Resumo r(sha);
    resumo_abre(p, p.a(0), r);
    if (uint8_t* s = p.ptr(p.a(1), sha ? 20 : 16)) r.fim(s);
    p.ret(0);
}
void nada(Psp& p) { p.ret(0); }
uint64_t relogio_us(Psp& p) { return p.hora_base + p.us(); }  // desde 1970

void cache_faixa(Psp& p) {
    const uint32_t a = p.a(0), n = p.a(1);
    if (n > 0x7FFFFFFF) return p.ret(ErrTamanhoG);
    if (n && !p.valido(a)) return p.ret(ErrPonteiro);
    p.gastar(n / 64 + 100);
    p.ret(0);
}
const Funcao kUtils[] = {
    {"sceKernelDcacheWritebackAll", nada},
    {"sceKernelDcacheWritebackInvalidateAll", nada},
    {"sceKernelDcacheWritebackRange", cache_faixa},
    {"sceKernelDcacheWritebackInvalidateRange", cache_faixa},
    {"sceKernelDcacheInvalidateRange", [](Psp& p) {
        if (p.a(1) > 0x7FFFFFFF) return p.ret(ErrTamanhoG);
        if (p.a(1) && ((p.a(0) | p.a(1)) & 63)) return p.ret(0x8002044C);
        if (p.a(1) && !p.valido(p.a(0))) return p.ret(ErrPonteiro);
        p.ret(0);
    }},
    {"sceKernelDcacheProbe", nada},
    {"sceKernelDcacheReadTag", nada},
    {"sceKernelIcacheInvalidateAll", [](Psp& p) { p.c.exec->esquecer_tudo(), p.ret(0); }},
    {"sceKernelIcacheInvalidateRange", [](Psp& p) { p.mudou(p.a(0), p.a(1)), p.ret(0); }},
    {"sceKernelIcacheProbe", nada},
    {"sceKernelIcacheReadTag", nada},
    {"sceKernelLibcClock", [](Psp& p) { p.ret((uint32_t)p.us()); }},
    {"sceKernelLibcTime", [](Psp& p) {
        const uint32_t s = (uint32_t)(relogio_us(p) / 1000000);
        if (p.valido4(p.a(0))) p.w32(p.a(0), s);
        else if (p.a(0)) return p.ret(0);
        p.ret(s);
    }},
    {"sceKernelLibcGettimeofday", [](Psp& p) {
        const uint64_t u = relogio_us(p);
        if (p.valido4(p.a(0), 8)) p.w32(p.a(0), (uint32_t)(u / 1000000)), p.w32(p.a(0) + 4, (uint32_t)(u % 1000000));
        p.ret(0);
    }},
    {"sceKernelSetGPO", nada},
    {"sceKernelGetGPI", nada},
    {"sceKernelUtilsMt19937Init", [](Psp& p) { mt_iniciar(p, p.a(0), p.a(1)), p.ret(0); }},
    {"sceKernelUtilsMt19937UInt", [](Psp& p) { p.ret(mt_proximo(p, p.a(0))); }},
    {"sceKernelUtilsMd5Digest", [](Psp& p) { resumo_todo(p, false); }},
    {"sceKernelUtilsMd5BlockInit", bloco_ini<false>},
    {"sceKernelUtilsMd5BlockUpdate", bloco_mais<false>},
    {"sceKernelUtilsMd5BlockResult", bloco_fim<false>},
    {"sceKernelUtilsSha1Digest", [](Psp& p) { resumo_todo(p, true); }},
    {"sceKernelUtilsSha1BlockInit", bloco_ini<true>},
    {"sceKernelUtilsSha1BlockUpdate", bloco_mais<true>},
    {"sceKernelUtilsSha1BlockResult", bloco_fim<true>},
};
const Funcao kSmt[] = {{"sceMt19937Init", [](Psp& p) { mt_iniciar(p, p.a(0), p.a(1)), p.ret(0); }},
                       {"sceMt19937UInt", [](Psp& p) { p.ret(mt_proximo(p, p.a(0))); }}};

// ------------------------------------------------------------------ relógio
constexpr uint64_t kSeg = 1000000, kDia = 86400ull * kSeg;
constexpr uint64_t k1970 = 62135596800ull * kSeg, k1601 = 50491123200ull * kSeg;
struct Data { int ano, mes, dia, h, m, s; uint32_t us; };
int64_t dias_civis(int64_t a, int m, int d) {  // desde 0001-01-01
    a -= m <= 2;
    const int64_t era = (a >= 0 ? a : a - 399) / 400;
    const int64_t y = a - era * 400, n = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097 + y * 365 + y / 4 - y / 100 + n - 306;
}
Data data_do_tick(uint64_t t) {
    Data r{};
    int64_t z = (int64_t)(t / kDia) + 306;
    uint64_t q = t % kDia;
    const int64_t era = z / 146097, doe = z - era * 146097;
    const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    r.dia = (int)(doy - (153 * mp + 2) / 5 + 1);
    r.mes = (int)(mp < 10 ? mp + 3 : mp - 9);
    r.ano = (int)(yoe + era * 400 + (r.mes <= 2));
    r.us = (uint32_t)(q % kSeg), q /= kSeg;
    r.s = (int)(q % 60), r.m = (int)(q / 60 % 60), r.h = (int)(q / 3600);
    return r;
}
uint64_t tick_da_data(const Data& d) {
    // O dia e as horas podem passar do limite; o PSP só soma.
    return (uint64_t)(dias_civis(d.ano, d.mes, 1) + d.dia - 1) * kDia + (uint64_t)((int64_t)d.h * 3600 + d.m * 60 + d.s) * kSeg + d.us;
}
Data ler_data(Psp& p, uint32_t e) { return {p.r16(e), p.r16(e + 2), p.r16(e + 4), p.r16(e + 6), p.r16(e + 8), p.r16(e + 10), p.r32(e + 12)}; }
void esc_data(Psp& p, uint32_t e, const Data& d) {
    const int v[6] = {d.ano, d.mes, d.dia, d.h, d.m, d.s};
    for (uint32_t i = 0; i < 6; i++) p.w16(e + 2 * i, (uint16_t)v[i]);
    p.w32(e + 12, d.us);
}
bool bissexto(int a) { return a % 4 == 0 && (a % 100 != 0 || a % 400 == 0); }
int dias_no_mes(int a, int m) {
    static const int d[13] = {0, 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return m < 1 || m > 12 ? 31 : d[m] + (m == 2 && bissexto(a));
}
uint64_t tick_agora(Psp& p) { return k1970 + relogio_us(p); }
int data_ruim(const Data& d) {
    if (d.ano < 1 || d.ano > 9999) return -1;
    if (d.mes < 1 || d.mes > 12) return -2;
    if (d.dia < 1 || d.dia > dias_no_mes(d.ano, d.mes)) return -3;
    if (d.h < 0 || d.h > 23) return -4;
    if (d.m < 0 || d.m > 59) return -5;
    if (d.s < 0 || d.s > 59) return -6;
    return d.us >= kSeg ? -7 : 0;
}
template <int64_t mult, bool largo> void soma_tick(Psp& p) {
    if (!p.valido(p.a(0), 8) || !p.valido(p.a(1), 8)) return p.ret(~0u);
    const int64_t n = largo ? (int64_t)p.a64(2) : (int64_t)p.s(2);
    p.w64(p.a(0), p.ler<uint64_t>(p.a(1)) + (uint64_t)n * (uint64_t)mult);
    p.ret(0);
}
void soma_meses(Psp& p, int64_t n) {
    Data d = data_do_tick(p.ler<uint64_t>(p.a(1)));
    const int64_t m = (int64_t)d.ano * 12 + d.mes - 1 + n;
    if (m < 12 || m >= 120000) return p.ret(0);
    d.ano = (int)(m / 12), d.mes = (int)(m % 12) + 1;
    d.dia = std::min(d.dia, dias_no_mes(d.ano, d.mes));
    p.w64(p.a(0), tick_da_data(d));
    p.ret(0);
}
void texto_data(Psp& p, bool r3339, int fuso) {
    static const char* sem[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char* mes[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    const uint32_t s = p.a(0), e = p.a(1);
    if (!p.valido(s, 32)) return p.ret(~0u);
    const uint64_t t = (e ? p.ler<uint64_t>(e) : tick_agora(p)) + (uint64_t)((int64_t)fuso * 60 * (int64_t)kSeg);
    const Data d = data_do_tick(t);
    char b[64], z[16];
    if (fuso) std::snprintf(z, sizeof z, r3339 ? "%c%02d:%02d" : "%c%02d%02d", fuso < 0 ? '-' : '+', std::abs(fuso) / 60, std::abs(fuso) % 60);
    else std::snprintf(z, sizeof z, "%s", r3339 ? "Z" : "+0000");
    if (r3339) std::snprintf(b, sizeof b, "%04d-%02d-%02dT%02d:%02d:%02d.%02u%s", d.ano, d.mes, d.dia, d.h, d.m, d.s, d.us / 10000, z);
    else std::snprintf(b, sizeof b, "%s, %02d %s %04d %02d:%02d:%02d %s", sem[(t / kDia + 1) % 7], d.dia, mes[d.mes - 1], d.ano, d.h, d.m, d.s, z);
    p.w_txt(s, b, (uint32_t)std::strlen(b) + 1);
    p.ret(0);
}
const Funcao kRtc[] = {
    {"sceRtcGetTickResolution", [](Psp& p) { p.ret(1000000); }},
    {"sceRtcGetCurrentTick", [](Psp& p) { p.w64(p.a(0), tick_agora(p)), p.gastar(300), p.ret(0); }},
    {"sceRtcGetAccumulativeTime", [](Psp& p) { p.ret64(p.us()); }},
    {"sceRtcGetAccumlativeTime", [](Psp& p) { p.ret64(p.us()); }},
    {"sceRtcGetLastAdjustedTime", [](Psp& p) { p.w64(p.a(0), k1970), p.ret(0); }},
    {"sceRtcGetLastReincarnatedTime", [](Psp& p) { p.w64(p.a(0), k1970), p.ret(0); }},
    {"sceRtcGetCurrentClock", [](Psp& p) { esc_data(p, p.a(0), data_do_tick(tick_agora(p) + (uint64_t)((int64_t)p.s(1) * 60 * (int64_t)kSeg))), p.gastar(1500), p.ret(0); }},
    {"sceRtcGetCurrentClockLocalTime", [](Psp& p) { esc_data(p, p.a(0), data_do_tick(tick_agora(p))), p.gastar(1500), p.ret(0); }},
    {"sceRtcGetCurrentNetworkTick", [](Psp& p) { p.w64(p.a(0), tick_agora(p)), p.ret(0); }},
    {"sceRtcConvertLocalTimeToUTC", [](Psp& p) { p.w64(p.a(1), p.ler<uint64_t>(p.a(0))), p.ret(0); }},
    {"sceRtcConvertUtcToLocalTime", [](Psp& p) { p.w64(p.a(1), p.ler<uint64_t>(p.a(0))), p.ret(0); }},
    {"sceRtcGetTick", [](Psp& p) {
        const Data d = ler_data(p, p.a(0));
        if (!p.valido(p.a(0), 16) || !p.valido(p.a(1), 8)) return p.ret(ErrPonteiro);
        if (data_ruim(d)) return p.ret(ErrValor);
        p.w64(p.a(1), tick_da_data(d)), p.ret(0);
    }},
    {"sceRtcSetTick", [](Psp& p) { esc_data(p, p.a(0), data_do_tick(p.ler<uint64_t>(p.a(1)))), p.ret(0); }},
    {"sceRtcCompareTick", [](Psp& p) {
        const uint64_t a = p.ler<uint64_t>(p.a(0)), b = p.ler<uint64_t>(p.a(1));
        p.ret(a > b ? 1 : a < b ? ~0u : 0);
    }},
    {"sceRtcTickAddTicks", soma_tick<1, true>},
    {"sceRtcTickAddMicroseconds", soma_tick<1, true>},
    {"sceRtcTickAddSeconds", soma_tick<(int64_t)kSeg, true>},
    {"sceRtcTickAddMinutes", soma_tick<60ll * (int64_t)kSeg, true>},
    {"sceRtcTickAddHours", soma_tick<3600ll * (int64_t)kSeg, false>},
    {"sceRtcTickAddDays", soma_tick<(int64_t)kDia, false>},
    {"sceRtcTickAddWeeks", soma_tick<7ll * (int64_t)kDia, false>},
    {"sceRtcTickAddMonths", [](Psp& p) { soma_meses(p, p.s(2)); }},
    {"sceRtcTickAddYears", [](Psp& p) { soma_meses(p, (int64_t)p.s(2) * 12); }},
    {"sceRtcIsLeapYear", [](Psp& p) { p.ret(bissexto(p.s(0))); }},
    {"sceRtcGetDaysInMonth", [](Psp& p) {
        if (p.s(0) < 1 || p.s(1) < 1 || p.s(1) > 12) return p.ret(ErrArgG);
        p.ret((uint32_t)dias_no_mes(p.s(0), p.s(1)));
    }},
    {"sceRtcGetDayOfWeek", [](Psp& p) {
        int64_t a = p.a(0);
        uint32_t m = p.a(1);
        const uint32_t d = p.a(2);
        static const uint8_t k[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
        // O firmware usa a congruência de Sakamoto mesmo com mês e dia fora do limite.
        a = (int32_t)a;
        if (m > 12) m = (m - 1) % 12 + 1;
        if (m == 0) m = 12, a -= 1;
        const int64_t y = m < 3 ? a - 1 : a;
        int64_t r = (y + y / 4 - y / 100 + y / 400 + k[m - 1] + d) % 7;
        p.ret((uint32_t)(r < 0 ? r + 7 : r));
    }},
    {"sceRtcCheckValid", [](Psp& p) { p.ret(p.valido(p.a(0), 16) ? (uint32_t)data_ruim(ler_data(p, p.a(0))) : ~0u); }},
    {"sceRtcSetTime_t", [](Psp& p) { esc_data(p, p.a(0), data_do_tick(k1970 + (uint64_t)p.a(1) * kSeg)), p.ret(0); }},
    {"sceRtcSetTime64_t", [](Psp& p) { esc_data(p, p.a(0), data_do_tick(k1970 + p.a64(2) * kSeg)), p.ret(0); }},
    {"sceRtcGetTime_t", [](Psp& p) { p.w32(p.a(1), (uint32_t)((int64_t)(tick_da_data(ler_data(p, p.a(0))) - k1970) / (int64_t)kSeg)), p.ret(0); }},
    {"sceRtcGetTime64_t", [](Psp& p) { p.w64(p.a(1), (uint64_t)((int64_t)(tick_da_data(ler_data(p, p.a(0))) - k1970) / (int64_t)kSeg)), p.ret(0); }},
    {"sceRtcSetWin32FileTime", [](Psp& p) { esc_data(p, p.a(0), data_do_tick(k1601 + p.a64(2) / 10)), p.ret(0); }},
    {"sceRtcGetWin32FileTime", [](Psp& p) {
        const Data d = ler_data(p, p.a(0));
        if (!p.valido(p.a(1), 8)) return p.ret(ErrValor);
        if (data_ruim(d)) return p.w64(p.a(1), 0), p.ret(ErrValor);
        p.w64(p.a(1), (tick_da_data(d) - k1601) * 10), p.ret(0);
    }},
    {"sceRtcSetDosTime", [](Psp& p) {
        const uint32_t v = p.a(1);
        esc_data(p, p.a(0), {(int)(1980 + (v >> 25)), (int)(v >> 21 & 15), (int)(v >> 16 & 31), (int)(v >> 11 & 31), (int)(v >> 5 & 63), (int)(v & 31) * 2, 0});
        p.ret(0);
    }},
    {"sceRtcGetDosTime", [](Psp& p) {
        const Data d = ler_data(p, p.a(0));
        if (d.ano < 1980) return p.w32(p.a(1), 0), p.ret(~0u);
        if (d.ano >= 2108) return p.w32(p.a(1), 0xFF9FBF7D), p.ret(~0u);
        p.w32(p.a(1), (uint32_t)(d.ano - 1980) << 25 | (uint32_t)d.mes << 21 | (uint32_t)d.dia << 16 | (uint32_t)d.h << 11 | (uint32_t)d.m << 5 | (uint32_t)d.s / 2);
        p.ret(0);
    }},
    {"sceRtcFormatRFC2822", [](Psp& p) { texto_data(p, false, p.s(2)); }},
    {"sceRtcFormatRFC2822LocalTime", [](Psp& p) { texto_data(p, false, 0); }},
    {"sceRtcFormatRFC3339", [](Psp& p) { texto_data(p, true, p.s(2)); }},
    {"sceRtcFormatRFC3339LocalTime", [](Psp& p) { texto_data(p, true, 0); }},
};

// ------------------------------------------------------------------ energia
constexpr uint32_t kEnergia = 0x1080 | 100;  // na tomada, bateria cheia
template <uint32_t v> void fixo(Psp& p) { p.ret(v); }
void clock(Psp& p, uint32_t cpu, uint32_t bus) {
    p.mhz = std::clamp<uint32_t>(cpu, 19, 333), p.mhz_bus = std::clamp<uint32_t>(bus, 37, 166);
}
void mudar_clock(Psp& p) {      // pll, cpu, bus
    const int pll = p.s(0), cpu = p.s(1), bus = p.s(2);
    if (pll < 19 || pll < cpu || pll > 333) return p.ret(ErrValor);
    if (cpu < 1 || cpu > 333 || bus < 1 || bus > 167) return p.ret(ErrValor);
    clock(p, (uint32_t)cpu, (uint32_t)bus);
    p.ret(0);
    p.esperar_ate(EspOcupada, 0, p.t + 222 * 150, false);
}
const Funcao kPower[] = {
    {"scePowerRegisterCallback", [](Psp& p) {
        int k = p.s(0);
        if (k < -1 || k >= 16) return p.ret(p.versao_sdk ? ErrId + 2 : ErrId + 2);
        if (!p.pega<Callback>(p.s(1), ObjCallback)) return p.ret(ErrId);
        if (k == -1)
            for (k = 0; k < 16 && p.cb_energia[k];) k++;
        else if (p.cb_energia[k]) return p.ret(ErrJa);
        if (k == 16) return p.ret(ErrSemMem);
        p.cb_energia[k] = p.s(1);
        p.ret(p.s(0) == -1 ? (uint32_t)k : 0);
        p.notificar(p.s(1), kEnergia);
    }},
    {"scePowerUnregisterCallback", [](Psp& p) {
        const int k = p.s(0);
        if (k < 0 || k >= 16) return p.ret(ErrId + 2);
        if (!p.cb_energia[k]) return p.ret(ErrId);
        p.cb_energia[k] = 0;
        p.ret(0);
    }},
    {"scePowerUnregitserCallback", [](Psp& p) { p.cb_energia[p.a(0) & 15] = 0, p.ret(0); }},
    {"scePowerIsPowerOnline", fixo<1>},
    {"scePowerIsBatteryExist", fixo<1>},
    {"scePowerIsBatteryCharging", fixo<0>},
    {"scePowerGetBatteryChargingStatus", fixo<0>},
    {"scePowerIsLowBattery", fixo<0>},
    {"scePowerGetBatteryLifePercent", fixo<100>},
    {"scePowerGetBatteryLifeTime", fixo<0>},
    {"scePowerGetBatteryTemp", fixo<28>},
    {"scePowerGetBatteryElec", fixo<0>},
    {"scePowerGetBatteryVolt", fixo<4135>},
    {"scePowerSetCpuClockFrequency", [](Psp& p) {
        if (p.a(0) < 1 || p.a(0) > 333) return p.ret(ErrValor);
        clock(p, p.a(0), p.mhz_bus), p.ret(0);
    }},
    {"scePowerSetBusClockFrequency", [](Psp& p) {
        if (p.a(0) < 1 || p.a(0) > 111) return p.ret(ErrValor);
        clock(p, p.mhz, p.a(0)), p.ret(0);
    }},
    {"scePowerSetClockFrequency", mudar_clock},
    {"scePower_469989AD", mudar_clock, 0, 0x469989AD},      // o nome dela nos sistemas 6.30 em diante (D-565)
    {"scePowerGetCpuClockFrequency", [](Psp& p) { p.ret(p.mhz); }},
    {"scePowerGetCpuClockFrequencyInt", [](Psp& p) { p.ret(p.mhz); }},
    {"scePowerGetCpuClockFrequencyFloat", [](Psp& p) { p.retf((float)p.mhz); }},
    {"scePowerGetBusClockFrequency", [](Psp& p) { p.ret(p.mhz_bus); }},
    {"scePowerGetBusClockFrequencyInt", [](Psp& p) { p.ret(p.mhz_bus); }},
    {"scePowerGetBusClockFrequencyFloat", [](Psp& p) { p.retf((float)p.mhz_bus); }},
    {"scePowerGetPllClockFrequencyInt", [](Psp& p) { p.ret(p.mhz_bus * 2); }},
    {"scePowerGetPllClockFrequencyFloat", [](Psp& p) { p.retf((float)p.mhz_bus * 2); }},
    {"scePowerTick", nada},
    {"scePowerGetIdleTimer", nada},
    {"scePowerIdleTimerEnable", nada},
    {"scePowerIdleTimerDisable", nada},
    {"scePowerRequestSuspend", nada},
    {"scePowerRequestStandby", nada},
    {"scePowerRequestColdReset", nada},
    {"scePowerIsRequest", nada},
    {"scePowerIsSuspendRequired", nada},
    {"scePowerCancelRequest", nada},
    {"scePowerGetLowBatteryCapacity", nada},
    {"scePowerGetResumeCount", nada},
    {"scePowerLock", [](Psp& p) { p.ret(p.a(0) ? (uint32_t)ErrModoG : 0); }},
    {"scePowerUnlock", [](Psp& p) { p.ret(p.a(0) ? (uint32_t)ErrModoG : 0); }},
    {"scePower_driver_0442D852", nada, 0, 0x0442D852},
};
void volatil_trava(Psp& p, bool tenta) {
    if (p.a(0)) return p.ret(ErrModoG);
    if (!tenta && (!p.despacho || !p.intr)) return p.ret(ErrNaoPodeEsperar);
    if (!tenta && p.em_intr) return p.ret(ErrContexto);
    const auto entrega = [&] {
        if (p.valido4(p.a(1))) p.w32(p.a(1), 0x08400000);
        if (p.valido4(p.a(2))) p.w32(p.a(2), 0x00400000);
    };
    if (p.volatil_preso) {
        if (tenta) return p.ret(0x802B0200);
        p.esperar(EspModulo, 0, 0, false, 0xE1E3, p.a(1), p.a(2));
        return;
    }
    p.volatil_preso = 1;
    entrega();
    p.gastar_us(20);
    p.ret(0);
}
void volatil_solta(Psp& p) {
    if (p.a(0)) return p.ret(ErrModoG);
    if (!p.volatil_preso) return p.ret(0x80020001);
    p.volatil_preso = 0;
    p.ret(0);
    Thread* m = nullptr;
    for (auto& [id, o] : p.objetos)
        if (o->tipo == ObjThread) {
            auto* th = static_cast<Thread*>(o.get());
            if ((th->estado & Esperando) && th->esp.tipo == EspModulo && th->esp.w[0] == 0xE1E3 && (!m || th->prio < m->prio)) m = th;
        }
    if (!m) return;
    p.volatil_preso = 1;
    if (p.valido4(m->esp.w[1])) p.w32(m->esp.w[1], 0x08400000);
    if (p.valido4(m->esp.w[2])) p.w32(m->esp.w[2], 0x00400000);
    p.acordar(*m, 0);
}
const Funcao kSusp[] = {
    {"sceKernelPowerLock", [](Psp& p) { p.ret(p.a(0) ? (uint32_t)ErrModoG : 0); }},
    {"sceKernelPowerUnlock", [](Psp& p) { p.ret(p.a(0) ? (uint32_t)ErrModoG : 0); }},
    {"sceKernelPowerTick", nada},
    {"sceKernelVolatileMemLock", [](Psp& p) { volatil_trava(p, false); }},
    {"sceKernelVolatileMemTryLock", [](Psp& p) { volatil_trava(p, true); }},
    {"sceKernelVolatileMemUnlock", volatil_solta},
    {"scePowerVolatileMemLock", [](Psp& p) { volatil_trava(p, false); }},
    {"scePowerVolatileMemTryLock", [](Psp& p) { volatil_trava(p, true); }},
    {"scePowerVolatileMemUnlock", volatil_solta},
};

// ------------------------------------------------------------------ UMD
constexpr uint32_t kUmdPronto = 0x32;  // presente, inicializado e pronto
// Quem esperava por este estado acorda.
void mudou_umd(Psp& p) {
    std::vector<int> ids;
    for (auto& [id, o] : p.objetos)
        if (o->tipo == ObjThread)
            if (auto* th = static_cast<Thread*>(o.get()); (th->estado & Esperando) && th->esp.tipo == EspUmd && (th->esp.w[0] & p.estado_umd())) ids.push_back(id);
    for (int id : ids) p.acordar(*p.thread(id), 0);
}
void espera_umd(Psp& p, bool cb, uint32_t us) {
    if (!(p.a(0) & 0x3B)) return p.ret(ErrInvalido);
    if (!p.despacho || !p.intr) return p.ret(ErrNaoPodeEsperar);
    if (p.em_intr) return p.ret(ErrContexto);
    p.ret(0);
    if (p.a(0) & p.estado_umd()) {
        if (cb && p.eu()) p.rodar_callbacks(*p.eu(), true);
        return;
    }
    if (us) p.esperar_ate(EspUmd, 0, p.t + (uint64_t)std::max(us, 240u) * 222, cb);
    else p.esperar(EspUmd, 0, 0, cb);
    if (Thread* th = p.thread(p.ultima_espera_)) (th->molduras.empty() ? th->esp : th->molduras.back().esp).w[0] = p.a(0);
}
const Funcao kUmd[] = {
    {"sceUmdCheckMedium", fixo<1>},
    {"sceUmdActivate", [](Psp& p) {
        if (p.a(0) < 1 || p.a(0) > 2 || p.txt(p.a(1), 16) != "disc0:" || (p.a(1) >> 31)) return p.ret(ErrInvalido);
        p.umd_ativo = 1;
        p.ret(0);
        if (p.cb_umd) p.notificar(p.cb_umd, kUmdPronto);
        mudou_umd(p);
    }},
    {"sceUmdDeactivate", [](Psp& p) {
        if (p.a(0) > 18 || p.txt(p.a(1), 16) != "disc0:" || (p.a(1) >> 31)) return p.ret(ErrInvalido);
        p.umd_ativo = 0;
        p.ret(0);
        if (p.cb_umd) p.notificar(p.cb_umd, 0x12);
        mudou_umd(p);
    }},
    {"sceUmdGetDriveStat", [](Psp& p) { p.ret(p.estado_umd()); }},
    {"sceUmdGetErrorStat", nada},
    {"sceUmdGetDiscInfo", [](Psp& p) {
        if (!p.valido4(p.a(0), 8) || p.r32(p.a(0)) != 8) return p.ret(ErrInvalido);
        p.w32(p.a(0) + 4, 0x10), p.ret(0);
    }},
    {"sceUmdRegisterUMDCallBack", [](Psp& p) {
        if (!p.pega<Callback>(p.s(0), ObjCallback)) return p.ret(ErrInvalido);
        p.cb_umd = p.s(0), p.ret(0);
    }},
    {"sceUmdUnRegisterUMDCallBack", [](Psp& p) {
        if (p.s(0) != p.cb_umd || !p.cb_umd) return p.ret(ErrInvalido);
        p.cb_umd = 0, p.ret(0);
    }},
    {"sceUmdWaitDriveStat", [](Psp& p) { espera_umd(p, false, 0); }},
    {"sceUmdWaitDriveStatWithTimer", [](Psp& p) { espera_umd(p, false, p.a(1)); }},
    {"sceUmdWaitDriveStatCB", [](Psp& p) { espera_umd(p, true, p.a(1)); }},
    {"sceUmdCancelWaitDriveStat", [](Psp& p) { p.ret(0), p.acordar_tipo(EspUmd, 0, ErrCancelada); }},
    {"sceUmdReplaceProhibit", nada},
    {"sceUmdReplacePermit", nada},
    {"sceUmdUseUMDInMsgRequest", nada},
};

// ------------------------------------------------------------------ ajustes do sistema e aparelhos que não existem
const Funcao kImpose[] = {
    {"sceImposeGetBatteryIconStatus", [](Psp& p) { p.w32(p.a(0), 0), p.w32(p.a(1), 3), p.ret(0); }},
    {"sceImposeSetLanguageMode", nada},
    {"sceImposeGetLanguageMode", [](Psp& p) { p.w32(p.a(0), 1), p.w32(p.a(1), 1), p.ret(0); }},
    {"sceImposeSetHomePopup", nada},
    {"sceImposeGetHomePopup", fixo<1>},
    {"sceImposeSetUMDPopup", nada},
    {"sceImposeGetUMDPopup", nada},
    {"sceImposeGetBacklightOffTime", nada},
    {"sceImposeSetBacklightOffTime", nada},
    {"sceImposeHomeButton", nada},
};
const Funcao kHprm[] = {
    {"sceHprmPeekCurrentKey", [](Psp& p) { p.w32(p.a(0), 0), p.ret(0); }},
    {"sceHprmPeekLatch", nada},
    {"sceHprmReadLatch", nada},
    {"sceHprmIsHeadphoneExist", nada},
    {"sceHprmIsRemoteExist", nada},
    {"sceHprmIsMicrophoneExist", nada},
    {"sceHprmRegisterCallback", nada},
    {"sceHprmUnregisterCallback", nada},
};
const Funcao kStdio[] = {
    {"sceKernelStdin", fixo<0>},
    {"sceKernelStdout", fixo<1>},
    {"sceKernelStderr", fixo<2>},
    {"sceKernelRegisterStdoutPipe", nada},
    {"sceKernelRegisterStderrPipe", nada},
};
const Funcao kPsid[] = {{"sceOpenPSIDGetOpenPSID", [](Psp& p) {
                             for (uint32_t i = 0; i < 16; i++) p.w8(p.a(0) + i, (uint8_t)(0x10 + i));
                             p.ret(0);
                         }}};
const Funcao kWlan[] = {{"sceWlanDevIsPowerOn", nada}, {"sceWlanGetSwitchState", nada}, {"sceWlanGetEtherAddr", [](Psp& p) {
                             for (uint32_t i = 0; i < 6; i++) p.w8(p.a(0) + i, (uint8_t)i);
                             p.ret(0);
                         }}};
// A rede responde que está desligada.
const Funcao kRede[] = {
    {"sceNetInit", nada}, {"sceNetTerm", nada}, {"sceNetInetInit", nada}, {"sceNetInetTerm", nada}, {"sceNetApctlInit", nada}, {"sceNetApctlTerm", nada},
    {"sceNetResolverInit", nada}, {"sceNetResolverTerm", nada}, {"sceNetAdhocInit", nada}, {"sceNetAdhocTerm", nada},
    {"sceNetAdhocctlInit", nada}, {"sceNetAdhocctlTerm", nada}, {"sceNetApctlConnect", fixo<0x80410A05>}, {"sceNetApctlDisconnect", nada},
    {"sceNetApctlGetState", [](Psp& p) { p.w32(p.a(0), 0), p.ret(0); }},
    {"sceNetAdhocctlGetState", [](Psp& p) { p.w32(p.a(0), 0), p.ret(0); }},
    {"sceNetAdhocctlConnect", fixo<0x80410B04>}, {"sceNetAdhocctlCreate", fixo<0x80410B04>}, {"sceNetAdhocctlScan", fixo<0x80410B04>},
    {"sceNetAdhocctlAddHandler", nada}, {"sceNetAdhocctlDelHandler", nada}, {"sceNetApctlAddHandler", nada}, {"sceNetApctlDelHandler", nada},
    {"sceNetGetLocalEtherAddr", [](Psp& p) {
        for (uint32_t i = 0; i < 6; i++) p.w8(p.a(0) + i, (uint8_t)i);
        p.ret(0);
    }},
    {"sceNetInetSocket", fixo<0xFFFFFFFF>}, {"sceNetInetGetErrno", fixo<1>},
};

// ------------------------------------------------------------------ controle
void le_controle(Psp& p, bool espia, bool negativo) {
    const uint32_t e = p.a(0), n = p.a(1);
    if (n > 64) return p.ret(ErrTamanhoG);
    if ((!p.valido4(e) || (e >> 31)) && n) return p.ret(ErrPonteiro);
    const auto entrega = [&](uint32_t i, const Psp::AmostraCtrl& s) {
        p.w32(e + 16 * i, s.us), p.w32(e + 16 * i + 4, negativo ? ~s.botoes : s.botoes), p.w32(e + 16 * i + 8, s.eixos);
        p.w32(e + 16 * i + 12, 0);
    };
    if (espia) {
        for (uint32_t i = 0; i < n; i++) entrega(i, p.ctrl[(p.ctrl_w + 63 - i) & 63]);
        p.gastar(330);
        return p.ret(n);
    }
    if (!p.despacho || !p.intr) return p.ret(ErrNaoPodeEsperar);
    if (p.em_intr) return p.ret(ErrContexto);
    const uint32_t tem = std::min(p.ctrl_w - p.ctrl_r, 63u);
    if (!tem) return p.esperar(EspCtrl, 0, 0, false, e, n, negativo);
    const uint32_t k = std::min(tem, n);
    p.ctrl_r = p.ctrl_w - tem;
    for (uint32_t i = 0; i < k; i++) entrega(i, p.ctrl[p.ctrl_r++ & 63]);
    p.ret(k);
}
void trinco(Psp& p, bool zera) {
    const uint32_t e = p.a(0);
    if (p.valido4(e, 16)) p.w32(e, p.ctrl_fez), p.w32(e + 4, p.ctrl_quebrou), p.w32(e + 8, p.ctrl_apertou), p.w32(e + 12, ~p.ctrl_apertou);
    p.ret(p.ctrl_conta);
    if (zera) p.ctrl_fez = p.ctrl_quebrou = p.ctrl_apertou = p.ctrl_conta = 0;
}
const Funcao kCtrl[] = {
    {"sceCtrlSetSamplingCycle", [](Psp& p) {
        const uint32_t v = p.a(0);
        if ((v > 0 && v < 5555) || v > 20000) return p.ret(ErrValor);
        p.ret(p.ctrl_ciclo), p.ctrl_ciclo = v;
    }},
    {"sceCtrlGetSamplingCycle", [](Psp& p) { p.w32(p.a(0), p.ctrl_ciclo), p.ret(0); }},
    {"sceCtrlSetSamplingMode", [](Psp& p) {
        if (p.a(0) > 1) return p.ret(ErrModoG);
        p.ret(p.ctrl_modo), p.ctrl_modo = p.a(0);
    }},
    {"sceCtrlGetSamplingMode", [](Psp& p) { p.w32(p.a(0), p.ctrl_modo), p.ret(0); }},
    {"sceCtrlPeekBufferPositive", [](Psp& p) { le_controle(p, true, false); }},
    {"sceCtrlPeekBufferNegative", [](Psp& p) { le_controle(p, true, true); }},
    {"sceCtrlReadBufferPositive", [](Psp& p) { le_controle(p, false, false); }},
    {"sceCtrlReadBufferNegative", [](Psp& p) { le_controle(p, false, true); }},
    {"sceCtrlPeekLatch", [](Psp& p) { trinco(p, false); }},
    {"sceCtrlReadLatch", [](Psp& p) { trinco(p, true); }},
    {"sceCtrlSetIdleCancelThreshold", [](Psp& p) {
        if (p.s(0) < -1 || p.s(0) > 128 || p.s(1) < -1 || p.s(1) > 128) return p.ret(ErrValor);
        p.ctrl_ocioso[0] = p.s(0), p.ctrl_ocioso[1] = p.s(1), p.ret(0);
    }},
    {"sceCtrlGetIdleCancelThreshold", [](Psp& p) {
        if (p.valido4(p.a(0))) p.w32(p.a(0), (uint32_t)p.ctrl_ocioso[0]);
        if (p.valido4(p.a(1))) p.w32(p.a(1), (uint32_t)p.ctrl_ocioso[1]);
        p.ret(0);
    }},
};

// ------------------------------------------------------------------ tela
void espera_vblank(Psp& p, bool comeco, bool cb) {
    const bool pode = p.despacho && p.intr && !p.em_intr;
    if (!pode && (comeco || !p.no_vblank)) return p.ret(!p.despacho || !p.intr ? ErrNaoPodeEsperar : ErrContexto);
    if (!comeco && p.no_vblank) {       // já está nele: não espera, nem dentro de uma interrupção
        p.ret(1);
        if (Thread* th = p.eu(); th && !p.em_intr) th->ult_vblank = p.vcount;
        if (cb && pode && p.eu()) p.rodar_callbacks(*p.eu(), true);
        return;
    }
    p.ret(0);
    p.esperar(EspVblank, 0, 0, cb, 0, p.vcount);
}
void espera_varios(Psp& p, bool cb) {
    if (p.s(0) <= 0) return p.ret(ErrValor);
    if (!p.despacho || !p.intr) return p.ret(ErrNaoPodeEsperar);
    if (p.em_intr) return p.ret(ErrContexto);
    p.ret(0);
    // Conta desde a última volta de uma espera de vblank desta thread, e não desde a chamada (D-569): um jogo de 30 quadros que
    // gastou um inteiro com o desenho espera só mais um.
    const uint32_t alvo = p.eu()->ult_vblank + p.a(0);
    p.esperar(EspMultiVblank, 0, 0, cb, (int32_t)(alvo - p.vcount) > 0 ? alvo : p.vcount + 1);
}
uint32_t linha(const Psp& p) { return (uint32_t)((p.t - p.t_quadro) * 286 / 3703700); }
uint32_t hcount(const Psp& p) { return (uint32_t)std::min<uint64_t>((p.t - p.t_vblank()) * 286 / 3703700, 285); }   // a partir do começo do vblank
const Funcao kDisplay[] = {
    {"sceDisplaySetMode", [](Psp& p) {
        if (p.a(0)) return p.ret(ErrModoG);
        if (p.a(1) != 480 || p.a(2) != 272) return p.ret(ErrTamanhoG);
        p.modo[0] = p.a(0), p.modo[1] = p.a(1), p.modo[2] = p.a(2);
        p.ret(0);
        p.esperar(EspVblank, 0, 0, false, 0, p.vcount);
    }},
    {"sceDisplayGetMode", [](Psp& p) {
        for (int i = 0; i < 3; i++)
            if (p.valido4(p.a(i))) p.w32(p.a(i), p.modo[i]);
        p.ret(0);
    }},
    {"sceDisplaySetFrameBuf", [](Psp& p) {
        const uint32_t e = p.a(0), l = p.a(1), f = p.a(2), s = p.a(3);
        if (s > 1) return p.ret(ErrModoG);
        if (e && !p.valido(e)) return p.ret(ErrPonteiro);
        if (e & 15) return p.ret(ErrPonteiro);
        if ((l & 63) && l) return p.ret(ErrTamanhoG);
        if (f > 3) return p.ret(ErrFormato);
        if (!l && e) return p.ret(ErrTamanhoG);
        // A troca na hora só muda o endereço: o formato e a largura têm de ser os do último pedido (D-565).
        if (s == 0 && (f != p.tela_prox.formato || l != p.tela_prox.largura)) return p.ret(ErrModoG);
        if (p.ge->ot && ((e ^ p.tela_prox.end) & 0x1FFFF0)) p.ge->ot->pulo.virou();
        p.tela_prox = {e, l, f};
        if (s) p.tela_mudou = 1, p.tela.largura = l, p.tela.formato = f;
        else p.tela = p.tela_prox, p.tela_mudou = 0;
        p.ret(0);
    }},
    {"sceDisplayGetFrameBuf", [](Psp& p) {
        const Psp::Tela& k = p.a(3) == 0 ? p.tela : p.tela_mudou ? p.tela_prox : p.tela;
        if (p.valido4(p.a(0))) p.w32(p.a(0), k.end);
        if (p.valido4(p.a(1))) p.w32(p.a(1), k.largura);
        if (p.valido4(p.a(2))) p.w32(p.a(2), k.formato);
        p.ret(0);
    }},
    {"sceDisplayWaitVblank", [](Psp& p) { espera_vblank(p, false, false); }},
    {"sceDisplayWaitVblankCB", [](Psp& p) { espera_vblank(p, false, true); }},
    {"sceDisplayWaitVblankStart", [](Psp& p) { espera_vblank(p, true, false); }},
    {"sceDisplayWaitVblankStartCB", [](Psp& p) { espera_vblank(p, true, true); }},
    {"sceDisplayWaitVblankStartMulti", [](Psp& p) { espera_varios(p, false); }},
    {"sceDisplayWaitVblankStartMultiCB", [](Psp& p) { espera_varios(p, true); }},
    {"sceDisplayGetVcount", [](Psp& p) { p.gastar(150), p.ret(p.vcount); }},
    {"sceDisplayGetCurrentHcount", [](Psp& p) { p.gastar(275), p.ret(hcount(p)); }},
    {"sceDisplayGetAccumulatedHcount", [](Psp& p) { p.gastar(235), p.ret((uint32_t)(p.hcount_base + hcount(p)) & 0x7FFFFFFF); }},
    {"sceDisplayAdjustAccumulatedHcount", [](Psp& p) {
        if (p.s(0) < 0) return p.ret(ErrValor);
        p.hcount_base = (uint64_t)p.a(0) - hcount(p), p.ret(0);
    }},
    {"sceDisplayGetFramePerSec", [](Psp& p) { p.retf(59.9400599f); }},
    {"sceDisplayIsForeground", [](Psp& p) { p.ret(p.tela.end != 0); }},
    {"sceDisplayIsVblank", [](Psp& p) { p.ret(p.no_vblank); }},
    {"sceDisplayIsVsync", [](Psp& p) { p.ret(p.no_vblank && p.t - p.t_vblank() >= 131535 && p.t - p.t_vblank() < 161283); }},
    {"sceDisplayGetVblankRest", [](Psp& p) {
        p.ret(p.no_vblank ? (uint32_t)std::max(286 - (int)linha(p), 1) : ~0u);     // linhas que faltam
    }},
    {"sceDisplaySetHoldMode", nada}, {"sceDisplaySetResumeMode", nada}, {"sceDisplayGetResumeMode", nada},
    {"sceDisplayGetBrightness", nada}, {"sceDisplaySetBrightness", nada},
};

}  // namespace

void Psp::amostrar_controle() {
    const uint32_t eixos = ctrl_modo ? (lx & 0xFF) | (ly & 0xFF) << 8 : 0x8080;
    const uint32_t b = botoes;
    ctrl[ctrl_w & 63] = {(uint32_t)us(), b, eixos, 0, 0};
    ctrl_w++;
    ctrl_fez |= b & ~ctrl_ant, ctrl_quebrou |= ctrl_ant & ~b, ctrl_apertou |= b, ctrl_ant = b;
    ctrl_conta++;
    Thread* m = nullptr;
    for (auto& [id, o] : objetos)
        if (o->tipo == ObjThread)
            if (auto* th = static_cast<Thread*>(o.get()); (th->estado & Esperando) && th->esp.tipo == EspCtrl && (!m || th->prio < m->prio)) m = th;
    if (!m) return;
    const AmostraCtrl s = ctrl[(ctrl_w - 1) & 63];
    ctrl_r = ctrl_w;
    const uint32_t e = m->esp.w[0];
    if (m->esp.w[1]) w32(e, s.us), w32(e + 4, m->esp.w[2] ? ~s.botoes : s.botoes), w32(e + 8, s.eixos), w32(e + 12, 0);
    acordar(*m, 1);
}

void registrar_sistema_geral(Psp& p) {
    PSP_FUNCS(p, "InterruptManager", kIntr);
    PSP_FUNCS(p, "Kernel_Library", kBib);
    PSP_FUNCS(p, "sceDmac", kDmac);
    PSP_FUNCS(p, "UtilsForUser", kUtils);
    PSP_FUNCS(p, "sceMt19937", kSmt);
    PSP_FUNCS(p, "sceRtc", kRtc);
    PSP_FUNCS(p, "scePower", kPower);
    PSP_FUNCS(p, "sceSuspendForUser", kSusp);
    PSP_FUNCS(p, "sceUmdUser", kUmd);
    PSP_FUNCS(p, "sceImpose", kImpose);
    PSP_FUNCS(p, "sceHprm", kHprm);
    PSP_FUNCS(p, "StdioForUser", kStdio);
    PSP_FUNCS(p, "sceOpenPSID", kPsid);
    PSP_FUNCS(p, "sceWlanDrv", kWlan);
    PSP_FUNCS(p, "sceNet", kRede);
    PSP_FUNCS(p, "sceCtrl", kCtrl);
    PSP_FUNCS(p, "sceDisplay", kDisplay);
}

}  // namespace rhemu::psp
