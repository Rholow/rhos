// RH-Emu — IPU do PS2 (D-118). Ver ipu.hpp. Os códigos são os das tabelas B.1 a B.15 da ISO/IEC 13818-2, escritos como lá.
#include "ipu.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace rhemu::ps2 {
namespace {
struct Cod { int16_t valor; const char* bits; };

constexpr Cod kIncremento[] = {
    {1, "1"}, {2, "011"}, {3, "010"}, {4, "0011"}, {5, "0010"}, {6, "00011"}, {7, "00010"}, {8, "0000111"}, {9, "0000110"},
    {10, "00001011"}, {11, "00001010"}, {12, "00001001"}, {13, "00001000"}, {14, "00000111"}, {15, "00000110"},
    {16, "0000010111"}, {17, "0000010110"}, {18, "0000010101"}, {19, "0000010100"}, {20, "0000010011"}, {21, "0000010010"},
    {22, "00000100011"}, {23, "00000100010"}, {24, "00000100001"}, {25, "00000100000"}, {26, "00000011111"}, {27, "00000011110"},
    {28, "00000011101"}, {29, "00000011100"}, {30, "00000011011"}, {31, "00000011010"}, {32, "00000011001"}, {33, "00000011000"},
    {0x22, "00000001111"}, {0x23, "00000001000"}};   // enchimento (MPEG-1) e "mais 33"

// Bits do tipo: 1 intra, 2 padrão (tem blocos), 4 para trás, 8 para a frente, 16 troca o quantizador.
constexpr Cod kTipoI[] = {{1, "1"}, {17, "01"}};
constexpr Cod kTipoP[] = {{10, "1"}, {2, "01"}, {8, "001"}, {1, "00011"}, {26, "00010"}, {18, "00001"}, {17, "000001"}};
constexpr Cod kTipoB[] = {{12, "10"}, {14, "11"}, {4, "010"}, {6, "011"}, {8, "0010"}, {10, "0011"}, {1, "00011"},
                          {30, "00010"}, {26, "000011"}, {22, "000010"}, {17, "000001"}};

constexpr Cod kPadrao[] = {
    {60, "111"}, {4, "1101"}, {8, "1100"}, {16, "1011"}, {32, "1010"}, {12, "10011"}, {48, "10010"}, {20, "10001"}, {40, "10000"},
    {28, "01111"}, {44, "01110"}, {52, "01101"}, {56, "01100"}, {1, "01011"}, {61, "01010"}, {2, "01001"}, {62, "01000"},
    {24, "001111"}, {36, "001110"}, {3, "001101"}, {63, "001100"}, {5, "0010111"}, {9, "0010110"}, {17, "0010101"}, {33, "0010100"},
    {6, "0010011"}, {10, "0010010"}, {18, "0010001"}, {34, "0010000"}, {7, "00011111"}, {11, "00011110"}, {19, "00011101"},
    {35, "00011100"}, {13, "00011011"}, {49, "00011010"}, {21, "00011001"}, {41, "00011000"}, {14, "00010111"}, {50, "00010110"},
    {22, "00010101"}, {42, "00010100"}, {15, "00010011"}, {51, "00010010"}, {23, "00010001"}, {43, "00010000"}, {25, "00001111"},
    {37, "00001110"}, {26, "00001101"}, {38, "00001100"}, {29, "00001011"}, {45, "00001010"}, {53, "00001001"}, {57, "00001000"},
    {30, "00000111"}, {46, "00000110"}, {54, "00000101"}, {58, "00000100"}, {31, "000000111"}, {47, "000000110"}, {55, "000000101"},
    {59, "000000100"}, {27, "000000011"}, {39, "000000010"}, {0, "000000001"}};

constexpr Cod kMovimento[] = {   // sem o bit do sinal
    {0, "1"}, {1, "01"}, {2, "001"}, {3, "0001"}, {4, "000011"}, {5, "0000101"}, {6, "0000100"}, {7, "0000011"}, {8, "000001011"},
    {9, "000001010"}, {10, "000001001"}, {11, "0000010001"}, {12, "0000010000"}, {13, "0000001111"}, {14, "0000001110"},
    {15, "0000001101"}, {16, "0000001100"}};

constexpr Cod kDcLuma[] = {{0, "100"}, {1, "00"}, {2, "01"}, {3, "101"}, {4, "110"}, {5, "1110"}, {6, "11110"}, {7, "111110"},
                           {8, "1111110"}, {9, "11111110"}, {10, "111111110"}, {11, "111111111"}};
constexpr Cod kDcCor[] = {{0, "00"}, {1, "01"}, {2, "10"}, {3, "110"}, {4, "1110"}, {5, "11110"}, {6, "111110"}, {7, "1111110"},
                          {8, "11111110"}, {9, "111111110"}, {10, "1111111110"}, {11, "1111111111"}};

// Coeficientes: zeros antes e valor. O bit do sinal vem depois.
struct Coef { uint8_t zeros, nivel; const char* bits; };
constexpr Coef kIguais[] = {   // os mesmos nas tabelas B.14 e B.15
    {3, 3, "000000011100"}, {4, 3, "000000010010"}, {6, 2, "000000011110"}, {7, 2, "000000010101"}, {8, 2, "000000010001"},
    {17, 1, "000000011111"}, {18, 1, "000000011010"}, {19, 1, "000000011001"}, {20, 1, "000000010111"}, {21, 1, "000000010110"},
    {1, 6, "0000000010110"}, {1, 7, "0000000010101"}, {2, 5, "0000000010100"}, {3, 4, "0000000010011"}, {5, 3, "0000000010010"},
    {9, 2, "0000000010001"}, {10, 2, "0000000010000"}, {22, 1, "0000000011111"}, {23, 1, "0000000011110"}, {24, 1, "0000000011101"},
    {25, 1, "0000000011100"}, {26, 1, "0000000011011"},
    {0, 16, "00000000011111"}, {0, 17, "00000000011110"}, {0, 18, "00000000011101"}, {0, 19, "00000000011100"}, {0, 20, "00000000011011"},
    {0, 21, "00000000011010"}, {0, 22, "00000000011001"}, {0, 23, "00000000011000"}, {0, 24, "00000000010111"}, {0, 25, "00000000010110"},
    {0, 26, "00000000010101"}, {0, 27, "00000000010100"}, {0, 28, "00000000010011"}, {0, 29, "00000000010010"}, {0, 30, "00000000010001"},
    {0, 31, "00000000010000"},
    {0, 32, "000000000011000"}, {0, 33, "000000000010111"}, {0, 34, "000000000010110"}, {0, 35, "000000000010101"}, {0, 36, "000000000010100"},
    {0, 37, "000000000010011"}, {0, 38, "000000000010010"}, {0, 39, "000000000010001"}, {0, 40, "000000000010000"}, {1, 8, "000000000011111"},
    {1, 9, "000000000011110"}, {1, 10, "000000000011101"}, {1, 11, "000000000011100"}, {1, 12, "000000000011011"}, {1, 13, "000000000011010"},
    {1, 14, "000000000011001"},
    {1, 15, "0000000000010011"}, {1, 16, "0000000000010010"}, {1, 17, "0000000000010001"}, {1, 18, "0000000000010000"}, {6, 3, "0000000000010100"},
    {11, 2, "0000000000011010"}, {12, 2, "0000000000011001"}, {13, 2, "0000000000011000"}, {14, 2, "0000000000010111"}, {15, 2, "0000000000010110"},
    {16, 2, "0000000000010101"}, {27, 1, "0000000000011111"}, {28, 1, "0000000000011110"}, {29, 1, "0000000000011101"}, {30, 1, "0000000000011100"},
    {31, 1, "0000000000011011"}};
constexpr uint8_t kFim = 64, kEscapa = 65;
constexpr Coef kB14[] = {
    {kFim, 0, "10"}, {kEscapa, 0, "000001"}, {0, 1, "11"}, {1, 1, "011"}, {0, 2, "0100"}, {2, 1, "0101"}, {0, 3, "00101"}, {3, 1, "00111"},
    {4, 1, "00110"}, {1, 2, "000110"}, {5, 1, "000111"}, {6, 1, "000101"}, {7, 1, "000100"}, {0, 4, "0000110"}, {2, 2, "0000100"},
    {8, 1, "0000111"}, {9, 1, "0000101"}, {0, 5, "00100110"}, {0, 6, "00100001"}, {1, 3, "00100101"}, {3, 2, "00100100"}, {10, 1, "00100111"},
    {11, 1, "00100011"}, {12, 1, "00100010"}, {13, 1, "00100000"}, {0, 7, "0000001010"}, {1, 4, "0000001100"}, {2, 3, "0000001011"},
    {4, 2, "0000001111"}, {5, 2, "0000001001"}, {14, 1, "0000001110"}, {15, 1, "0000001101"}, {16, 1, "0000001000"}, {0, 8, "000000011101"},
    {0, 9, "000000011000"}, {0, 10, "000000010011"}, {0, 11, "000000010000"}, {1, 5, "000000011011"}, {2, 4, "000000010100"},
    {0, 12, "0000000011010"}, {0, 13, "0000000011001"}, {0, 14, "0000000011000"}, {0, 15, "0000000010111"}};
constexpr Coef kB15[] = {
    {kFim, 0, "0110"}, {kEscapa, 0, "000001"}, {0, 1, "10"}, {1, 1, "010"}, {0, 2, "110"}, {2, 1, "00101"}, {0, 3, "0111"}, {3, 1, "00111"},
    {4, 1, "000110"}, {1, 2, "00110"}, {5, 1, "000111"}, {6, 1, "0000110"}, {7, 1, "0000100"}, {0, 4, "11100"}, {2, 2, "0000111"},
    {8, 1, "0000101"}, {9, 1, "1111000"}, {0, 5, "11101"}, {0, 6, "000101"}, {1, 3, "1111001"}, {3, 2, "00100110"}, {10, 1, "1111010"},
    {11, 1, "00100001"}, {12, 1, "00100101"}, {13, 1, "00100100"}, {0, 7, "000100"}, {1, 4, "00100111"}, {2, 3, "11111100"},
    {4, 2, "11111101"}, {5, 2, "000000100"}, {14, 1, "000000101"}, {15, 1, "000000111"}, {16, 1, "0000001101"}, {0, 8, "1111011"},
    {0, 9, "1111100"}, {0, 10, "00100011"}, {0, 11, "00100010"}, {1, 5, "00100000"}, {2, 4, "0000001100"}, {0, 12, "11111010"},
    {0, 13, "11111011"}, {0, 14, "11111110"}, {0, 15, "11111111"}};

constexpr uint8_t kZigue[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
                                35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
constexpr uint8_t kOutra[64] = {0,  8,  16, 24, 1,  9,  2,  10, 17, 25, 32, 40, 48, 56, 57, 49, 41, 33, 26, 18, 3,  11, 4,  12, 19, 27, 34, 42, 50, 58, 35, 43,
                                51, 59, 20, 28, 5,  13, 6,  14, 21, 29, 36, 44, 52, 60, 37, 45, 53, 61, 22, 30, 7,  15, 23, 31, 38, 46, 54, 62, 39, 47, 55, 63};
constexpr uint8_t kNaoLinear[32] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 14, 16, 18, 20, 22, 24, 28, 32, 36, 40, 44, 48, 52, 56, 64, 72, 80, 88, 96, 104, 112};

struct Achado { int16_t valor = 0; uint8_t bits = 0; };   // bits = 0: não existe
template <size_t B>
struct Tabela {
    std::array<Achado, size_t(1) << B> t{};
    template <size_t N>
    explicit Tabela(const Cod (&c)[N]) {
        for (const Cod& x : c) por(x.bits, x.valor);
    }
    Tabela() = default;
    void por(const char* b, int16_t v) {
        const size_t n = std::strlen(b);
        uint32_t k = 0;
        for (size_t i = 0; i < n; i++) k = k << 1 | (uint32_t)(b[i] - '0');
        for (uint32_t j = 0; j < 1u << (B - n); j++) t[(k << (B - n)) + j] = {v, (uint8_t)n};
    }
};
// Coeficientes em dois passos: os códigos com mais de 9 bits começam todos por seis zeros.
struct Coefs {
    struct E { uint8_t zeros = 0, nivel = 0, bits = 0; };
    std::array<E, 512> curtos{};
    std::array<E, 1024> longos{};
    template <size_t N>
    explicit Coefs(const Coef (&c)[N]) {
        for (const Coef& x : c) por(x);
        for (const Coef& x : kIguais) por(x);
    }
    void por(const Coef& x) {
        const size_t n = std::strlen(x.bits);
        uint32_t k = 0;
        for (size_t i = 0; i < n; i++) k = k << 1 | (uint32_t)(x.bits[i] - '0');
        const E e{x.zeros, x.nivel, (uint8_t)n};
        for (uint32_t j = 0; j < 1u << (16 - n); j++) {
            const uint32_t c16 = (k << (16 - n)) + j;
            if (c16 < 1024) longos[c16] = e;
            else curtos[c16 >> 7] = e;
        }
    }
    const E& achar(uint32_t c16) const { return c16 < 1024 ? longos[c16] : curtos[c16 >> 7]; }
};
const Tabela<11> tInc(kIncremento), tMov(kMovimento);
const Tabela<6> tTipo[3] = {Tabela<6>(kTipoI), Tabela<6>(kTipoP), Tabela<6>(kTipoB)};
const Tabela<9> tPadrao(kPadrao);
const Tabela<10> tDc[2] = {Tabela<10>(kDcLuma), Tabela<10>(kDcCor)};
const Coefs tCoef[2] = {Coefs(kB14), Coefs(kB15)};

int32_t prender(int32_t v, int32_t a, int32_t b) { return v < a ? a : v > b ? b : v; }

// Transformada inversa 8×8 em inteiros: linhas com 11 bits de sobra, colunas com arredondamento. Cosseno × 2048 × √2.
void idct1(const int32_t* e, int32_t* s, int passo_e, int passo_s, int32_t meio, int desce) {
    constexpr int32_t c1 = 2841, c2 = 2676, c3 = 2408, c5 = 1609, c6 = 1108, c7 = 565;
    const int32_t x0 = e[0], x1 = e[passo_e], x2 = e[2 * passo_e], x3 = e[3 * passo_e], x4 = e[4 * passo_e], x5 = e[5 * passo_e], x6 = e[6 * passo_e], x7 = e[7 * passo_e];
    const int64_t p0 = (int64_t)(x0 + x4) * 2048, p1 = (int64_t)(x0 - x4) * 2048;
    const int64_t p2 = (int64_t)x2 * c2 + (int64_t)x6 * c6, p3 = (int64_t)x2 * c6 - (int64_t)x6 * c2;
    const int64_t a0 = p0 + p2, a3 = p0 - p2, a1 = p1 + p3, a2 = p1 - p3;
    const int64_t b0 = (int64_t)x1 * c1 + (int64_t)x3 * c3 + (int64_t)x5 * c5 + (int64_t)x7 * c7;
    const int64_t b1 = (int64_t)x1 * c3 - (int64_t)x3 * c7 - (int64_t)x5 * c1 - (int64_t)x7 * c5;
    const int64_t b2 = (int64_t)x1 * c5 - (int64_t)x3 * c1 + (int64_t)x5 * c7 + (int64_t)x7 * c3;
    const int64_t b3 = (int64_t)x1 * c7 - (int64_t)x3 * c5 + (int64_t)x5 * c3 - (int64_t)x7 * c1;
    s[0] = (int32_t)((a0 + b0 + meio) >> desce), s[7 * passo_s] = (int32_t)((a0 - b0 + meio) >> desce);
    s[passo_s] = (int32_t)((a1 + b1 + meio) >> desce), s[6 * passo_s] = (int32_t)((a1 - b1 + meio) >> desce);
    s[2 * passo_s] = (int32_t)((a2 + b2 + meio) >> desce), s[5 * passo_s] = (int32_t)((a2 - b2 + meio) >> desce);
    s[3 * passo_s] = (int32_t)((a3 + b3 + meio) >> desce), s[4 * passo_s] = (int32_t)((a3 - b3 + meio) >> desce);
}
}  // namespace

// ---------------------------------------------------------------- filas e bits
void Ipu::reiniciar() {
    tem_ = pos_ = na_fila_ = lido_ = 0;
    saida_.clear();
    cmd_ = ctrl_ = dado_ = resta_ = cbp_ = 0, qs_ = 1;
    ocupada_ = pulou_ = comecou_ = feito_ = secou_ = false;
    std::memset(q_, 16, sizeof q_), std::memset(vq_, 0, sizeof vq_), th_[0] = th_[1] = 0;
    zerar_dc();
}
uint32_t Ipu::receber(const uint8_t* d, uint32_t qwc) {
    const uint32_t n = std::min(qwc, kFila - na_fila_);
    std::memcpy(fila_[na_fila_], d, (size_t)n * 16);
    na_fila_ += n, passos += n;
    return n;
}
uint32_t Ipu::entregar(uint8_t* d, uint32_t qwc) {
    const uint32_t n = std::min<uint32_t>(qwc, (uint32_t)(saida_.size() - lido_) / 16);
    if (!n) return 0;
    std::memcpy(d, saida_.data() + lido_, (size_t)n * 16);
    lido_ += n * 16, passos += n;
    if (lido_ == saida_.size()) saida_.clear(), lido_ = 0;
    return n;
}
void Ipu::sair(const void* d, uint32_t n) { const uint8_t* b = static_cast<const uint8_t*>(d); saida_.insert(saida_.end(), b, b + n); }
bool Ipu::ter(uint32_t bits) {
    while (pos_ + bits > tem_ * 8) {
        if (!na_fila_ && mais) mais();
        if (!na_fila_ || tem_ + 16 > kDentro) return secou_ = true, false;
        std::memcpy(dentro_ + tem_, fila_[0], 16);
        std::memmove(fila_[0], fila_[1], (size_t)(--na_fila_) * 16);
        tem_ += 16;
    }
    return true;
}
uint32_t Ipu::ver(uint32_t n) {
    if (secou_ || !ter(n)) return 0;
    uint64_t v = 0;
    const uint8_t* b = dentro_ + (pos_ >> 3);
    for (int k = 0; k < 5; k++) v = v << 8 | b[k];
    return (uint32_t)(v >> (40 - (pos_ & 7) - n)) & (n == 32 ? ~0u : (1u << n) - 1);
}
void Ipu::firmar() {
    const uint32_t b = std::min(tem_, pos_ >> 7 << 4);
    if (!b) return;
    std::memmove(dentro_, dentro_ + b, tem_ - b);
    tem_ -= b, pos_ -= b * 8;
}

// ---------------------------------------------------------------- registradores
uint32_t Ipu::ler(uint32_t r) {
    switch (r) {
        case 0x00: return dado_;
        case 0x04: return ocupada_ ? 1u << 31 : 0;
        case 0x10: return (ctrl_ & 0x07F3C000) | na_fila_ | std::min<uint32_t>(8, (uint32_t)(saida_.size() - lido_) / 16) << 4 | cbp_ << 8 | (ocupada_ ? 1u << 31 : 0);
        case 0x20: return (pos_ & 127) | na_fila_ << 8 | (tem_ - std::min(tem_, pos_ >> 7 << 4)) / 16 << 16;
        case 0x30: case 0x34: {
            // Os próximos 32 bits, sem puxar nada da fila (o jogo conta o que há nela).
            uint32_t v = 0;
            bool ha = true;
            for (uint32_t k = 0; k < 32; k++) {
                const uint32_t p = pos_ + k;
                uint32_t b = 0;
                if (p < tem_ * 8) b = dentro_[p >> 3] >> (7 - (p & 7)) & 1;
                else if (const uint32_t q = p - tem_ * 8; q < na_fila_ * 128) b = fila_[q >> 7][q >> 3 & 15] >> (7 - (q & 7)) & 1;
                else ha = false;
                v = v << 1 | b;
            }
            return r == 0x30 ? v : ha && !ocupada_ ? 0 : 1u << 31;
        }
        default: return 0;
    }
}
void Ipu::controle(uint32_t v) {
    if (v >> 30 & 1) {   // para tudo e esvazia; matrizes e cores ficam
        tem_ = pos_ = na_fila_ = lido_ = 0;
        saida_.clear();
        ctrl_ = dado_ = cbp_ = 0, ocupada_ = false;
        passos++;
        return;
    }
    ctrl_ = (ctrl_ & 0xC000) | (v & 0x07F30000);
}
void Ipu::comando(uint32_t v) {
    if (ocupada_) return;
    cmd_ = v, ocupada_ = true, pulou_ = comecou_ = feito_ = false;
    ctrl_ &= ~0xC000u;
    const uint32_t c = v >> 28;
    qs_ = v >> 16 & 31;
    resta_ = v & 0x7FF;
    if (c == 0) {
        tem_ = na_fila_ = 0, pos_ = v & 127;
        acabar();
    } else if (c == 9) {
        th_[0] = v & 0x1FF, th_[1] = v >> 16 & 0x1FF;
        acabar();
    } else if (c > 9) {
        ocupada_ = false;
    }
}
void Ipu::acabar() {
    firmar();
    ocupada_ = false, passos++;
    if (interrupcao) interrupcao();
}
void Ipu::rodar() {
    while (ocupada_) {
        if (saida_.size() - lido_ > 8 * 16) return;   // a saída não cabe na fila: espera o DMA
        if (feito_) { acabar(); return; }
        if (lido_) saida_.erase(saida_.begin(), saida_.begin() + lido_), lido_ = 0;
        // Um passo é um macrobloco ou um código: se faltar dado, volta ao começo dele.
        const uint32_t pos = pos_, qs = qs_, resta = resta_, ctrl = ctrl_, cbp = cbp_;
        const int32_t dc[3] = {dc_[0], dc_[1], dc_[2]};
        const size_t tinha = saida_.size();
        const bool pulou = pulou_, comecou = comecou_;
        secou_ = false;
        const bool ok = passo();
        if (!ok || secou_) {
            if (tem_ + 16 > kDentro) { ctrl_ |= 0x4000, dado_ = 0, acabar(); return; }   // nenhum macrobloco é tão grande: erro
            pos_ = pos, qs_ = qs, resta_ = resta, ctrl_ = ctrl, cbp_ = cbp, pulou_ = pulou, comecou_ = comecou, feito_ = false;
            std::copy(dc, dc + 3, dc_);
            saida_.resize(tinha), secou_ = false;
            return;
        }
        firmar(), passos++;
    }
}

// ---------------------------------------------------------------- comandos
bool Ipu::passo() {
    const uint32_t c = cmd_ >> 28;
    if (!pulou_ && c <= 5) {   // FB: bits a pular antes
        const uint32_t n = cmd_ & 63;
        if (!ter(n)) return false;
        andar(n), pulou_ = true;
    }
    switch (c) {
        case 1: return idec();
        case 2: return bdec();
        case 3: return vdec();
        case 4: dado_ = ver(32), feito_ = true; return !secou_;
        case 5: return matriz();
        case 6:
            if (!ter(256)) return false;
            for (uint16_t& x : vq_) { const uint32_t b = pegar(16); x = (uint16_t)(b >> 8 | b << 8); }
            feito_ = true;
            return true;
        default: return csc(c == 8);
    }
}
bool Ipu::matriz() {
    if (!ter(512)) return false;
    for (const uint8_t k : kZigue) q_[cmd_ >> 27 & 1][k] = (uint8_t)pegar(8);
    feito_ = true;
    return true;
}
uint32_t Ipu::incremento() {   // valor | bits << 16; 0 = erro
    const Achado a = tInc.t[ver(11)];
    if (!a.bits || (a.valor == 0x22 && !(ctrl_ >> 23 & 1))) return 0;
    andar(a.bits);
    return (uint32_t)a.valor | (uint32_t)a.bits << 16;
}
uint32_t Ipu::tipo_mb(uint32_t pct) {
    if (pct == 4) return andar(1), 1 | 1u << 16;   // quadro só de DC (MPEG-1)
    const Achado a = tTipo[pct == 2 ? 1 : pct == 3 ? 2 : 0].t[ver(6)];
    if (!a.bits) return 0;
    andar(a.bits);
    return (uint32_t)a.valor | (uint32_t)a.bits << 16;
}
bool Ipu::vdec() {
    uint32_t v = 0;
    switch (cmd_ >> 26 & 3) {
        case 0: v = incremento(); break;
        case 1: v = tipo_mb(ctrl_ >> 24 & 7); break;
        case 2: {
            const Achado a = tMov.t[ver(11)];
            if (!a.bits) break;
            andar(a.bits);
            const int32_t x = a.valor && pegar(1) ? -a.valor : a.valor;
            v = (uint32_t)(x & 0xFFFF) | (uint32_t)(a.bits + (a.valor != 0)) << 16;
            break;
        }
        default: {
            const uint32_t b = ver(2);
            v = b < 2 ? 1u << 16 : b == 2 ? 1 | 2u << 16 : 0xFFFF | 2u << 16;
            andar(b < 2 ? 1 : 2);
        }
    }
    if (!v) ctrl_ |= 0x4000;
    if (!secou_) ver(32);   // o jogo lê os próximos 32 bits logo depois
    dado_ = v, feito_ = true;
    return !secou_;
}
uint32_t Ipu::escala(uint32_t c) const { return ctrl_ >> 22 & 1 ? kNaoLinear[c & 31] : (c & 31) * 2; }

// Um bloco 8×8. "saida" recebe 0 a 255 (intra) ou a diferença com sinal.
bool Ipu::bloco(int k, bool intra, int16_t* saida, uint32_t passo_l) {
    int32_t c[64] = {};
    const bool mpeg1 = ctrl_ >> 23 & 1, tabela1 = intra && !mpeg1 && (ctrl_ >> 21 & 1);
    const uint8_t* varre = !mpeg1 && (ctrl_ >> 20 & 1) ? kOutra : kZigue;
    const uint8_t* q = q_[!intra];
    const int32_t qs = (int32_t)(mpeg1 ? (qs_ & 31) * 2 : escala(qs_));
    uint32_t n = 0;
    int32_t soma = 0;
    bool so_dc = true;
    if (intra) {
        const int comp = k < 4 ? 0 : k - 3;
        const Achado a = tDc[comp != 0].t[ver(10)];
        if (!a.bits) return secou_ ? false : (ctrl_ |= 0x4000, true);
        andar(a.bits);
        if (a.valor) {
            const int32_t v = (int32_t)pegar((uint32_t)a.valor), meio = 1 << (a.valor - 1);
            dc_[comp] += v >= meio ? v : v - (1 << a.valor) + 1;
        }
        c[0] = prender(dc_[comp] * (8 >> (ctrl_ >> 16 & 3)), -2048, 2047), soma = c[0], n = 1;
    }
    const Coefs& t = tCoef[tabela1];
    bool primeiro = !intra;
    while (true) {
        const uint32_t b = ver(17);
        if (secou_) return false;
        uint32_t zeros;
        int32_t nivel;
        if (primeiro && b >> 16) {   // no primeiro coeficiente, "1" é o valor 1
            zeros = 0, nivel = b >> 15 & 1 ? -1 : 1, andar(2);
        } else {
            const Coefs::E& e = t.achar(b >> 1);
            if (!e.bits) return ctrl_ |= 0x4000, true;
            if (e.zeros == kFim) { andar(e.bits); break; }
            if (e.zeros == kEscapa) {
                andar(6);
                zeros = pegar(6);
                if (mpeg1) {
                    nivel = (int8_t)pegar(8);
                    if (nivel == 0) nivel = (int32_t)pegar(8);
                    else if (nivel == -128) nivel = (int32_t)pegar(8) - 256;
                } else {
                    nivel = (int32_t)pegar(12);
                    if (nivel & 0x800) nivel -= 4096;
                }
            } else {
                zeros = e.zeros, nivel = e.nivel;
                andar(e.bits);
                if (pegar(1)) nivel = -nivel;
            }
        }
        primeiro = false;
        n += zeros;
        if (n > 63) return secou_ ? false : (ctrl_ |= 0x4000, true);
        const uint32_t p = varre[n++];
        int32_t v = intra ? nivel * q[p] * qs / 16 : (2 * nivel + (nivel > 0) - (nivel < 0)) * q[p] * qs / 32;
        if (mpeg1 && !(v & 1)) v -= (v > 0) - (v < 0);
        v = prender(v, -2048, 2047);
        c[p] = v, soma += v;
        if (p) so_dc = false;
    }
    if (secou_) return false;
    if (!mpeg1 && !(soma & 1)) c[63] ^= 1, so_dc = so_dc && !c[63];
    const int32_t mn = intra ? 0 : -256, mx = 255;
    if (so_dc) {
        const int16_t v = (int16_t)prender((c[0] + 4) >> 3, mn, mx);
        for (uint32_t y = 0; y < 8; y++) for (uint32_t x = 0; x < 8; x++) saida[y * passo_l + x] = v;
        return true;
    }
    int32_t m[64], r[64];
    for (int y = 0; y < 8; y++) idct1(c + 8 * y, m + 8 * y, 1, 1, 128, 8);
    for (int x = 0; x < 8; x++) idct1(m + x, r + x, 8, 8, 1 << 16, 17);
    for (uint32_t y = 0; y < 8; y++) for (uint32_t x = 0; x < 8; x++) saida[y * passo_l + x] = (int16_t)prender(r[8 * y + x], mn, mx);
    return true;
}
// Oito zeros seguidos só aparecem antes de um código de início: a IPU vai até ele, no byte certo, e avisa.
bool Ipu::fim_de_fatia() {
    const uint32_t b = ver(8);
    if (secou_) return false;
    if (!b) {
        pos_ = (pos_ + 7) & ~7u;
        uint32_t c;
        while (!(c = ver(24))) {
            if (secou_) return false;
            andar(8);
        }
        ctrl_ |= c == 1 ? 0x8000 : 0x4000;
    }
    ver(32);
    return !secou_;
}
bool Ipu::bdec() {
    const bool intra = cmd_ >> 27 & 1, linhas = cmd_ >> 25 & 1;
    if (cmd_ >> 26 & 1) zerar_dc();
    cbp_ = 63;
    if (!intra) {
        const Achado a = tPadrao.t[ver(9)];
        if (secou_) return false;
        if (!a.bits) ctrl_ |= 0x4000, cbp_ = 0;
        else andar(a.bits), cbp_ = (uint32_t)a.valor;
    }
    int16_t mb[384] = {};
    for (int k = 0; k < 6; k++) {
        if (!(cbp_ >> (5 - k) & 1)) continue;
        int16_t* s = k > 3 ? mb + 256 + 64 * (k - 4) : linhas ? mb + 8 * (k & 1) + (k >> 1) * 16 : mb + 8 * (k & 1) + (k >> 1) * 128;
        if (!bloco(k, intra, s, k > 3 ? 8 : linhas ? 32 : 16)) return false;
        if (ctrl_ & 0x4000) break;
    }
    if (!fim_de_fatia()) return false;
    sair(mb, sizeof mb);
    macroblocos++, feito_ = true;
    return true;
}
bool Ipu::idec() {
    if (!comecou_) zerar_dc(), comecou_ = true;
    const uint32_t tipo = tipo_mb(1);
    if (secou_) return false;
    const auto erro = [&] { ctrl_ |= 0x4000, feito_ = true; return fim_de_fatia(); };
    if (!tipo) return erro();
    const bool linhas = (cmd_ >> 24 & 1) && pegar(1);
    if (tipo & 16) qs_ = pegar(5);
    int16_t mb[384];
    for (int k = 0; k < 6; k++) {
        int16_t* s = k > 3 ? mb + 256 + 64 * (k - 4) : linhas ? mb + 8 * (k & 1) + (k >> 1) * 16 : mb + 8 * (k & 1) + (k >> 1) * 128;
        if (!bloco(k, true, s, k > 3 ? 8 : linhas ? 32 : 16)) return false;
        if (ctrl_ & 0x4000) return erro();
    }
    uint8_t b[384];
    for (int k = 0; k < 384; k++) b[k] = (uint8_t)mb[k];
    uint32_t rgb[256];
    cores(b, b + 256, b + 320, rgb);
    if (cmd_ >> 25 & 1) for (uint32_t& x : rgb) x ^= 0x808080;   // SGN
    sair_cores(rgb, cmd_ >> 27 & 1, cmd_ >> 26 & 1);
    macroblocos++;
    // O próximo macrobloco, ou o fim da fatia.
    uint32_t soma = 0;
    while (true) {
        const uint32_t v = incremento();
        if (secou_) return false;
        if (!v) {
            feito_ = true;
            if (!fim_de_fatia()) return false;
            if (!(ctrl_ & 0x8000)) ctrl_ |= 0x4000;
            return true;
        }
        if ((v & 0xFFFF) == 0x23) { soma += 33; continue; }
        if ((v & 0xFFFF) == 0x22) continue;
        soma += v & 0xFFFF;
        break;
    }
    if (soma > 1) zerar_dc();
    return true;
}
bool Ipu::csc(bool pacote) {   // CSC: YCbCr de 8 bits -> RGB; PACK: RGB32 -> RGB16 ou índice de 4 bits
    if (!resta_) return feito_ = true;
    const uint32_t n = pacote ? 1024 : 384;
    if (!ter(n * 8)) return false;
    uint8_t b[1024];
    if (pos_ & 7) for (uint32_t k = 0; k < n; k++) b[k] = (uint8_t)pegar(8);
    else std::memcpy(b, dentro_ + (pos_ >> 3), n), andar(n * 8);
    uint32_t rgb[256];
    if (!pacote) cores(b, b + 256, b + 320, rgb), sair_cores(rgb, cmd_ >> 27 & 1, cmd_ >> 26 & 1);
    else {
        std::memcpy(rgb, b, sizeof rgb);
        if (cmd_ >> 27 & 1) sair_cores(rgb, true, cmd_ >> 26 & 1);
        else {
            uint8_t s[128] = {};
            for (uint32_t k = 0; k < 256; k++) {
                const int32_t r = rgb[k] >> 3 & 31, g = rgb[k] >> 11 & 31, a = rgb[k] >> 19 & 31;
                int32_t melhor = 1 << 30, qual = 0;
                for (int i = 0; i < 16; i++) {
                    const int32_t dr = r - (vq_[i] & 31), dg = g - (vq_[i] >> 5 & 31), db = a - (vq_[i] >> 10 & 31), d = dr * dr + dg * dg + db * db;
                    if (d < melhor) melhor = d, qual = i;
                }
                s[k / 2] |= (uint8_t)(qual << (k & 1 ? 4 : 0));
            }
            sair(s, sizeof s);
        }
    }
    macroblocos++;
    if (!--resta_) feito_ = true;
    return true;
}

// ---------------------------------------------------------------- cores
void Ipu::cores(const uint8_t* y, const uint8_t* cb, const uint8_t* cr, uint32_t* rgb) const {
    for (int l = 0; l < 16; l++) for (int c = 0; c < 16; c++) {
        const int i = (l >> 1) * 8 + (c >> 1);
        const int32_t luz = 0x95 * std::max(0, y[l * 16 + c] - 16) >> 6, u = cb[i] - 128, v = cr[i] - 128;
        const uint32_t r = (uint32_t)prender((luz + (0xCC * v >> 6) + 1) >> 1, 0, 255);
        const uint32_t g = (uint32_t)prender((luz + (-0x68 * v >> 6) + (-0x32 * u >> 6) + 1) >> 1, 0, 255);
        const uint32_t b = (uint32_t)prender((luz + (0x102 * u >> 6) + 1) >> 1, 0, 255);
        // SETTH: abaixo do primeiro limite, preto transparente; abaixo do segundo, meio transparente.
        rgb[l * 16 + c] = r < th_[0] && g < th_[0] && b < th_[0] ? 0 : r | g << 8 | b << 16 | (r < th_[1] && g < th_[1] && b < th_[1] ? 0x40000000u : 0x80000000u);
    }
}
void Ipu::sair_cores(const uint32_t* rgb, bool em16, bool pontilhar) {
    if (!em16) { sair(rgb, 1024); return; }
    static constexpr int8_t d[4][4] = {{-4, 0, -3, 1}, {2, -2, 3, -1}, {-3, 1, -4, 0}, {3, -1, 2, -2}};
    uint16_t s[256];
    for (int k = 0; k < 256; k++) {
        const int32_t x = pontilhar ? d[k >> 4 & 3][k & 3] : 0;
        const auto c = [&](int b) { return (uint32_t)prender((int32_t)(rgb[k] >> b & 255) + x, 0, 255) >> 3; };
        s[k] = (uint16_t)(c(0) | c(8) << 5 | c(16) << 10 | (rgb[k] >> 24 == 0x40 ? 0x8000 : 0));
    }
    sair(s, sizeof s);
}
void Ipu::estado(const std::function<void(void*, size_t)>& f) {
    f(dentro_, sizeof dentro_), f(&tem_, 4), f(&pos_, 4), f(fila_, sizeof fila_), f(&na_fila_, 4);
    uint32_t n = (uint32_t)saida_.size();
    f(&n, 4);
    n = std::min(n, 0x10000u), saida_.resize(n);
    if (n) f(saida_.data(), n);
    f(&lido_, 4), f(&cmd_, 4), f(&ctrl_, 4), f(&dado_, 4), f(&ocupada_, 1), f(&pulou_, 1), f(&comecou_, 1), f(&feito_, 1);
    f(&resta_, 4), f(&qs_, 4), f(&cbp_, 4), f(dc_, sizeof dc_), f(q_, sizeof q_), f(vq_, sizeof vq_), f(th_, sizeof th_);
    f(&macroblocos, 8);
    tem_ = std::min(tem_, kDentro), pos_ = std::min(pos_, tem_ * 8 + 127), na_fila_ = std::min(na_fila_, kFila), lido_ = std::min(lido_, n);
}
}  // namespace rhemu::ps2
