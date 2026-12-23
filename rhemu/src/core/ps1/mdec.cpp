#include "mdec.hpp"

#include <algorithm>
#include <cstring>

namespace rhemu::ps1 {

namespace {
const uint8_t kZag[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
                          41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
                          30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
// Corta para n bits com sinal; limita a n bits com sinal.
template <int N> int32_t cortar(int32_t v) { return (int32_t)((uint32_t)v << (32 - N)) >> (32 - N); }
template <int N> int32_t limitar(int32_t v) { return std::clamp(v, -(1 << (N - 1)), (1 << (N - 1)) - 1); }

template <int VOLTA> void idct(const int16_t* escala, const int16_t* o, int16_t* d) {
    for (int x = 0; x < 8; x++) {
        int32_t s[8] = {};
        for (int z = 0; z < 8; z++) {
            const int32_t m = escala[x + z * 8] >> (VOLTA == 0 ? 3 : 4);
            for (int y = 0; y < 8; y++) s[y] += (VOLTA == 0 ? o[y + z * 8] >> 3 : o[y + z * 8]) * m >> 7;
        }
        for (int y = 0; y < 8; y++) {
            const int32_t v = cortar<17>(s[y]);
            d[x + y * 8] = (int16_t)(VOLTA == 0 ? cortar<13>(v >> 4) : limitar<8>((cortar<10>(v >> 7) + 1) >> 1));
        }
    }
}
}  // namespace

void Mdec::zerar() {
    e.ent.limpar(), e.lote.limpar(), e.sai.limpar(), e.esp.limpar(), e.bloco.limpar();
    e.modo = Parado;
    e.fase = Comeco;
    e.pos = e.palavra = 0;
    e.bloco_dec = e.bloco_visto = e.pre_bloco = 4;
    e.pre_comecou = e.pre_pronto = false;
    e.restante = e.resta_dec = 0;
    e.nada = false;
    e.nada_valor = 0;
    e.bit15 = e.com_sinal = e.pede_entrada = e.pede_saida = false;
    e.prof = 0;
}

void Mdec::reiniciar() {
    std::memset(static_cast<void*>(&e), 0, sizeof e);
    zerar();
    bloqueado_ = true;
}

void Mdec::andar(uint64_t t) {
    while (e.t < t) {
        const uint32_t c = passo();
        if (!c) {
            bloqueado_ = true;
            e.t = t;
            return;
        }
        bloqueado_ = false;
        e.t += c;
    }
}

uint32_t Mdec::ler(uint32_t end, uint64_t t) {
    andar(t);
    if (end & 4) {
        uint32_t v = e.nada ? e.nada_valor : (e.restante / 2 - 1) & 0xFFFF;
        v |= (uint32_t)e.bloco_visto << 16 | (uint32_t)e.bit15 << 23 | (uint32_t)e.com_sinal << 24 | (uint32_t)e.prof << 25;
        v |= (uint32_t)pode_ler() << 27 | (uint32_t)pode_escrever() << 28 | (uint32_t)(e.modo != Parado) << 29;
        v |= (uint32_t)(e.ent.cheia() || !e.lote.vazia()) << 30 | (uint32_t)e.sai.vazia() << 31;
        return v;
    }
    encher();
    const bool tinha = !e.sai.vazia();
    const uint32_t v = e.sai.tirar();
    if (tinha && e.prof >= 2) e.palavra = (e.palavra + 1) % (e.prof == 3 ? 128 : 192);
    encher();
    if (e.sai.vazia()) entrada();
    bloqueado_ = false;
    return v;
}

void Mdec::escrever(uint32_t end, uint32_t v, uint64_t t) {
    andar(t);
    bloqueado_ = false;
    if (end & 4) {
        if (v >> 31) {
            zerar();
            return;
        }
        e.pede_saida = v >> 29 & 1;
        e.pede_entrada = v >> 30 & 1;
        return;
    }
    if (!e.lote.vazia() || e.ent.n > 62) return;
    e.ent.por((uint16_t)v);
    e.ent.por((uint16_t)(v >> 16));
    if (e.modo == Decodificar && e.restante) e.restante -= 2;
    entrada();
}

void Mdec::entrada() {
    while (e.modo != Decodificar && e.modo != Esvaziar && e.ent.n >= 2) {
        if (e.modo == Parado && (!e.sai.vazia() || !e.esp.vazia())) break;
        uint32_t v = e.ent.tirar();
        v |= (uint32_t)e.ent.tirar() << 16;
        if (e.modo == Parado) {
            e.nada = false;
            switch (v >> 29) {
                case 1:
                    e.modo = Decodificar;
                    e.palavra = 0;
                    e.fase = Comeco;
                    e.bloco_dec = e.pre_bloco = 4;
                    e.pre_comecou = e.pre_pronto = false;
                    e.restante = ((v & 0xFFFF) ? (v & 0xFFFF) : 0x10000u) * 2;
                    e.resta_dec = e.restante;
                    e.restante -= std::min<uint32_t>(e.restante, e.ent.n);
                    break;
                case 2:
                    e.modo = Quantizacao;
                    e.restante = (v & 1 ? 128 : 64) / 2;
                    break;
                case 3:
                    e.modo = Escala;
                    e.restante = 64;
                    break;
                default:
                    e.nada = true;
                    e.nada_valor = (uint16_t)v;
                    break;
            }
            e.pos = 0;
            e.bit15 = v >> 25 & 1;
            e.com_sinal = v >> 26 & 1;
            e.prof = v >> 27 & 3;
            if (e.modo != Parado) e.sai.limpar(), e.esp.limpar();
        } else if (e.modo == Quantizacao) {
            uint8_t* q = e.pos < 64 ? e.luma : e.croma;
            for (int k = 0; k < 4; k++) q[e.pos++ & 63] = (uint8_t)(v >> (8 * k));
            e.restante -= 2;
            if (!e.restante) e.modo = Parado;
        } else {
            e.escala[e.pos++ & 63] = (int16_t)v;
            e.escala[e.pos++ & 63] = (int16_t)(v >> 16);
            e.restante -= 2;
            if (!e.restante) e.modo = Parado;
        }
    }
}

bool Mdec::palavra(uint16_t& v) {
    if (!e.resta_dec) return false;
    if (e.lote.vazia() && (e.ent.cheia() || (!e.restante && !e.ent.vazia()))) {
        uint32_t n = std::min<uint32_t>(e.resta_dec, e.ent.n);
        while (n--) e.lote.por(e.ent.tirar());
    }
    if (e.lote.vazia()) return false;
    v = e.lote.tirar();
    e.resta_dec--;
    return true;
}

// Lê códigos (comprimento de zeros + coeficiente) até fechar um bloco de 8x8.
void Mdec::buscar() {
    if (e.modo != Decodificar || e.pre_pronto) return;
    auto quant = [](int32_t v, int32_t f, bool dc) {
        int32_t c = dc ? v * f * 2 : v * f >> 2;
        if (c && !(c & 1)) c += c < 0 ? 1 : -1;
        return std::clamp(c, -2047, 2047) * 8;
    };
    const uint8_t* tab = e.pre_bloco >= 4 && e.prof >= 2 ? e.croma : e.luma;
    uint16_t c;
    while (palavra(c)) {
        const int32_t n = cortar<10>(c);
        int32_t v;
        if (!e.pre_comecou) {
            if (c == 0xFE00) continue;
            std::memset(e.coef, 0, sizeof e.coef);
            e.pre_ind = 0;
            e.pre_q = (uint8_t)(c >> 10);
            e.pre_comecou = true;
            v = tab[0] ? quant(n, tab[0], true) : 0;
        } else {
            const uint32_t i = e.pre_ind + (c >> 10) + 1u;
            if (i >= 64) {
                e.pre_pronto = true;
                e.pre_comecou = false;
                return;
            }
            e.pre_ind = (uint8_t)i;
            v = quant(n, tab[i] * e.pre_q, false);
        }
        if (!e.pre_q) v = n * 32;
        e.coef[e.pre_q ? kZag[e.pre_ind] : e.pre_ind] = (int16_t)(limitar<12>(v >> 3) * 8);
        if (e.pre_ind == 63) {
            e.pre_pronto = true;
            e.pre_comecou = false;
            return;
        }
    }
}

void Mdec::encher() {
    while (!e.sai.cheia() && !e.esp.vazia()) e.sai.por(e.esp.tirar());
}

bool Mdec::esvaziar_bloco() {
    static const uint8_t n[4] = {8, 16, 48, 32};
    while (!e.bloco.vazia()) {
        if (e.esp.n >= n[e.prof]) return false;
        e.esp.por(e.bloco.tirar());
        encher();
    }
    return true;
}

uint32_t Mdec::passo() {
    entrada();
    if (e.modo == Esvaziar) {
        if (!e.sai.vazia() || !e.esp.vazia()) return 0;
        e.modo = Parado;
        entrada();
    }
    if (e.modo != Decodificar) return 0;
    const uint32_t meio = e.prof == 3 ? 16 : 24;
    const bool cor = e.prof >= 2;
    for (;;) {
        switch (e.fase) {
            case Comeco:
                e.bloco_dec = 4;
                e.fase = Entrada;
                [[fallthrough]];
            case Entrada: {
                buscar();
                if (!(e.pre_pronto || !e.resta_dec) || e.esp.n > meio + 1) return 0;
                e.bloco_visto = e.bloco_dec;
                if (!e.pre_pronto) {
                    e.fase = Fim;
                    break;
                }
                std::memcpy(atual(), e.coef, sizeof e.coef);
                e.pre_pronto = false;
                e.pre_bloco = cor ? (uint8_t)((e.pre_bloco + 1) % 6) : 4;
                e.fase = cor && e.bloco_dec == 4 ? EsperaCor : Conta;
                buscar();
                break;
            }
            case EsperaCor:
                if (e.esp.n > meio / 2 + 1) return 0;
                e.fase = Conta;
                [[fallthrough]];
            case Conta:
                e.fase = Transformar;
                return 448;
            case Transformar: {
                int16_t a[64];
                int16_t* b = atual();
                idct<0>(e.escala, b, a);
                idct<1>(e.escala, a, b);
                if (cor && e.bloco_dec >= 4) {
                    e.bloco_dec = e.bloco_dec == 4 ? 5 : 0;
                    e.fase = Entrada;
                    break;
                }
                e.fase = Saida;
                const uint32_t bx = cor ? (e.bloco_dec & 1) * 8u : 0, by = cor ? (e.bloco_dec >> 1) * 8u : 0;
                converter(bx, by);
                por_bloco(bx, by);
                [[fallthrough]];
            }
            case Saida:
                if (!esvaziar_bloco()) return 0;
                if (cor && e.bloco_dec < 3) {
                    e.bloco_dec++;
                    e.fase = Entrada;
                    break;
                }
                if (!e.resta_dec && !e.pre_pronto) {
                    e.fase = Fim;
                    break;
                }
                e.fase = Comeco;
                return 128;
            case Fim:
                if (e.esp.n > meio + 1) return 0;
                e.bloco_visto = 4;
                e.modo = Esvaziar;
                e.fase = Comeco;
                return 128;
        }
    }
}

void Mdec::converter(uint32_t bx, uint32_t by) {
    const int32_t soma = e.com_sinal ? 0 : 128;
    const int16_t* l = atual();
    if (e.prof < 2) {
        for (int k = 0; k < 64; k++) e.pontos[k] = (uint8_t)(limitar<8>(cortar<10>(l[k])) + soma);
        return;
    }
    const bool c24 = e.prof == 2;
    auto comp = [&](int32_t v) {
        const int32_t c = c24 ? (cortar<10>(v >> 9) + 1) >> 1 : cortar<9>(v >> 10);
        return (uint32_t)(uint8_t)(limitar<8>(c) + soma);
    };
    for (uint32_t y = 0; y < 8; y++)
        for (uint32_t x = 0; x < 8; x++) {
            const int32_t Y = l[x + y * 8] * 1024;
            const uint32_t k = ((x + bx) >> 1) + ((y + by) >> 1) * 8;
            const int32_t cr = e.b[4][k], cb = e.b[5][k];
            e.pontos[(x + bx) + (y + by) * 16] = comp(Y + 1436 * cr) |
                                                 comp(Y + ((-352 * cb) & ~127) + ((-732 * cr) & ~31)) << 8 |
                                                 comp(Y + 1816 * cb) << 16;
        }
}

void Mdec::por_bloco(uint32_t bx, uint32_t by) {
    const uint32_t* p = e.pontos;
    auto cor = [&](uint32_t k) { return p[(by + k / 8) * 16 + bx + k % 8]; };
    if (e.prof == 0) {
        auto n4 = [&](uint32_t v) -> uint32_t {
            return e.com_sinal ? (uint32_t)limitar<4>(((int8_t)v + 8) >> 4) & 15 : std::min(15u, (v + 8) >> 4);
        };
        for (int k = 0; k < 64; k += 8) {
            uint32_t w = 0;
            for (int i = 0; i < 8; i++) w |= n4(p[k + i]) << (4 * i);
            e.bloco.por(w);
        }
    } else if (e.prof == 1) {
        for (int k = 0; k < 64; k += 4) e.bloco.por(p[k] | p[k + 1] << 8 | p[k + 2] << 16 | p[k + 3] << 24);
    } else if (e.prof == 3) {
        auto n5 = [&](uint32_t v) -> uint32_t {
            return e.com_sinal ? (uint32_t)limitar<5>(((int8_t)v + 4) >> 3) & 31 : std::min(31u, (v + 4) >> 3);
        };
        auto junta = [&](uint32_t c) {
            return n5(c & 255) | n5(c >> 8 & 255) << 5 | n5(c >> 16 & 255) << 10 | (uint32_t)e.bit15 << 15;
        };
        for (uint32_t k = 0; k < 64; k += 2) e.bloco.por(junta(cor(k)) | junta(cor(k + 1)) << 16);
    } else {
        for (uint32_t k = 0; k < 64; k += 4) {
            const uint32_t a = cor(k), b = cor(k + 1), c = cor(k + 2), d = cor(k + 3);
            e.bloco.por(a | b << 24);
            e.bloco.por(b >> 8 | c << 16);
            e.bloco.por(c >> 16 | d << 8);
        }
    }
    esvaziar_bloco();
}

// O DMA de saída põe os blocos de 8x8 do macrobloco no lugar deles na tira de 16 pontos.
uint32_t Mdec::endereco_dma(uint32_t end) const {
    if (e.prof < 2) return end;
    const uint32_t l = e.prof == 3 ? 4 : 6, b = l * 8, p = e.palavra;
    const uint32_t n = p / b, i = p % b;
    const uint32_t d = (n / 2) * b * 2 + (i / l) * l * 2 + (n % 2) * l + i % l;
    return end + (d - p) * 4;
}

}  // namespace rhemu::ps1
