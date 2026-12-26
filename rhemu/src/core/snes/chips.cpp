// RH-Emu — chips especiais do SNES sem CPU própria e a escolha do chip pelo cabeçalho do cartucho (D-393).
// S-DD1, SPC7110, OBC1, S-RTC e o relógio da Epson: reescritos a partir do ares (ares/sfc/coprocessor, ISC,
// third_party/ares/ORIGEM.md). O mapa de cada placa: boards.bml do bsnes. DSP-1/2/4 e ST-0010: bsnes_ponte.cpp.
#include "chips.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <ctime>

namespace rhemu::snes_chips {
namespace {

constexpr uint64_t kSegundo = 21477272;  // ciclos mestres

bool banco_io(uint32_t e) { return !(e & 0x400000); }  // 00-3f e 80-bf

template <class T>
void guardar(StateHandler* sh, T& e) { sh_handleByteArray(sh, reinterpret_cast<uint8_t*>(&e), sizeof e); }

// Espelho de um chip de memória cujo tamanho não é potência de 2 (Bus::mirror do ares).
uint32_t espelho(uint32_t a, uint32_t tam) {
    if (!tam) return 0;
    uint32_t base = 0, m = 1u << 31;
    while (a >= tam) {
        while (!(a & m)) m >>= 1;
        a -= m;
        if (tam > m) tam -= m, base += m;
        m >>= 1;
    }
    return base + a;
}

std::tm agora() {
    const std::time_t t = std::time(nullptr);
    std::tm r{};
#ifdef _WIN32
    localtime_s(&r, &t);
#else
    localtime_r(&t, &r);
#endif
    return r;
}

// ---- DSP-1, DSP-2, DSP-4, ST-0010: a porta de dados e a de estado num pedaço do mapa
class PortaNec final : public Chip {
public:
    PortaNec(Snes* s, Nec q) : Chip(s), q_(q) {
        const uint32_t tam = s->cart->romSize;
        if (q == Nec::St010) b0_ = 0x68, b1_ = 0x6F, a0_ = 0, a1_ = 0x7FFF, bit_ = 0;
        else if (s->cart->type != 1) b0_ = 0x00, b1_ = 0x1F, a0_ = 0x6000, a1_ = 0x7FFF, bit_ = 12;
        else if (tam > 0x100000) b0_ = 0x60, b1_ = 0x6F, a0_ = 0, a1_ = 0x7FFF, bit_ = 14;
        else b0_ = q == Nec::Dsp2 ? 0x20 : 0x30, b1_ = 0x3F, a0_ = 0x8000, a1_ = 0xFFFF, bit_ = 14;
    }
    const char* nome() const override {
        return q_ == Nec::Dsp1 ? "DSP-1" : q_ == Nec::Dsp2 ? "DSP-2" : q_ == Nec::Dsp4 ? "DSP-4" : "ST-0010";
    }
    void ligar() override { nec_ligar(q_); }
    int ler(uint32_t e) override { return meu(e) ? nec_ler(q_, porta(e)) : -1; }
    bool esc(uint32_t e, uint8_t v) override { return meu(e) && (nec_esc(q_, porta(e), v), true); }
    bool pagina(uint32_t e, const uint8_t*& p) const override { return p = nullptr, meu(e); }
    void estado(StateHandler* sh) override { nec_estado(q_, sh); }

private:
    bool meu(uint32_t e) const {
        const uint32_t b = e >> 16 & 0x7F, a = e & 0xFFFF;
        return b >= b0_ && b <= b1_ && a >= a0_ && a <= a1_;
    }
    uint32_t porta(uint32_t e) const { return q_ == Nec::St010 ? e & 0xFFF : e >> bit_ & 1; }
    Nec q_;
    uint32_t b0_, b1_, a0_, a1_, bit_;
};

// ---- OBC1 (Metal Combat): monta a tabela de sprites na RAM do cartucho
class Obc1 final : public Chip {
public:
    using Chip::Chip;
    const char* nome() const override { return "OBC1"; }
    void ligar() override {
        e_.base = ram(0x1FF5) & 1 ? 0x1800 : 0x1C00;
        e_.indice = ram(0x1FF6) & 0x7F;
        e_.desloca = (uint16_t)((ram(0x1FF6) & 3) << 1);
    }
    int ler(uint32_t e) override {
        if (!meu(e)) return -1;
        const uint32_t a = e & 0x1FFF;
        if (a >= 0x1FF0 && a < 0x1FF4) return ram(e_.base + (e_.indice << 2) + (a & 3));
        if (a == 0x1FF4) return ram(e_.base + (e_.indice >> 2) + 0x200);
        return ram(a);
    }
    bool esc(uint32_t e, uint8_t v) override {
        if (!meu(e)) return false;
        const uint32_t a = e & 0x1FFF;
        if (a >= 0x1FF0 && a < 0x1FF4) {
            ram(e_.base + (e_.indice << 2) + (a & 3)) = v;
        } else if (a == 0x1FF4) {
            uint8_t& t = ram(e_.base + (e_.indice >> 2) + 0x200);
            t = (uint8_t)((t & ~(3 << e_.desloca)) | (v & 3) << e_.desloca);
        } else {
            if (a == 0x1FF5) e_.base = v & 1 ? 0x1800 : 0x1C00;
            if (a == 0x1FF6) e_.indice = v & 0x7F, e_.desloca = (uint16_t)((v & 3) << 1);
            ram(a) = v;
        }
        return true;
    }
    bool pagina(uint32_t e, const uint8_t*& p) const override { return p = nullptr, meu(e); }
    void estado(StateHandler* sh) override { guardar(sh, e_); }

private:
    static bool meu(uint32_t e) {
        const uint32_t a = e & 0xFFFF;
        if (banco_io(e)) return a >= 0x6000 && a < 0x8000;
        return (e >> 16 & 0x7E) == 0x70 && (a & 0x6000) == 0x6000;
    }
    uint8_t& ram(uint32_t a) { return snes_->cart->ram[a & 0x1FFF]; }
    struct { uint16_t indice, base, desloca; } e_{};
};

// ---- S-RTC (Daikaijuu Monogatari II): relógio da Sharp em $2800/$2801
constexpr int kDias[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
int dias_do_mes(int mes, int ano) {
    const bool bissexto = (ano % 4 == 0 && ano % 100 != 0) || ano % 400 == 0;
    return kDias[(mes + 11) % 12] + (mes == 2 && bissexto);
}
int dia_da_semana(int a, int m, int d) {  // 0 = domingo (Sakamoto)
    static constexpr int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    m = std::clamp(m, 1, 12);
    a -= m < 3;
    return (a + a / 4 - a / 100 + a / 400 + t[m - 1] + d) % 7;
}
struct Calendario {
    uint64_t proximo;  // ciclo do próximo segundo
    int32_t seg, min, hora, dia, mes, ano, semana;
    void acertar() {
        const std::tm t = agora();
        seg = std::min(t.tm_sec, 59), min = t.tm_min, hora = t.tm_hour, dia = t.tm_mday, mes = t.tm_mon + 1;
        ano = t.tm_year + 1900, semana = t.tm_wday;
        proximo = kSegundo;
    }
    void segundo(bool com_data = true) {
        if (++seg < 60) return;
        seg = 0;
        if (++min < 60) return;
        min = 0;
        if (++hora < 24) return;
        hora = 0;
        if (!com_data) return;
        semana = (semana + 1) % 7;
        if (++dia <= dias_do_mes(mes, ano)) return;
        dia = 1;
        if (++mes <= 12) return;
        mes = 1, ano++;
    }
};

class SRtc final : public Chip {
public:
    using Chip::Chip;
    const char* nome() const override { return "S-RTC"; }
    void ligar() override { e_.modo = Ler, e_.i = -1, e_.c.acertar(); }
    void andar(uint64_t ate) override {
        for (; e_.c.proximo <= ate; e_.c.proximo += kSegundo) e_.c.segundo();
    }
    int ler(uint32_t e) override {
        if (!meu(e)) return -1;
        if (e & 1) return aberto();
        andar(snes_->cycles);
        if (e_.modo != Ler) return 0;
        if (e_.i < 0) return e_.i++, 15;
        if (e_.i > 12) return e_.i = -1, 15;
        const Calendario& c = e_.c;
        const int a = c.ano - 1000;
        const int v[13] = {c.seg % 10, c.seg / 10, c.min % 10, c.min / 10, c.hora % 10, c.hora / 10, c.dia % 10, c.dia / 10,
                           c.mes, a % 10, a / 10 % 10, a / 100, c.semana};
        return v[e_.i++] & 15;
    }
    bool esc(uint32_t e, uint8_t v) override {
        if (!meu(e)) return false;
        if (!(e & 1)) return true;
        andar(snes_->cycles);
        v &= 15;
        if (v == 0xD) return e_.modo = Ler, e_.i = -1, true;
        if (v == 0xE) return e_.modo = Comando, true;
        if (v == 0xF) return true;
        Calendario& c = e_.c;
        if (e_.modo == Comando) {
            e_.modo = v == 0 ? Escrever : Pronto;
            e_.i = v == 0 ? 0 : -1;
            if (v == 4) c.seg = c.min = c.hora = c.dia = c.mes = c.semana = 0, c.ano = 1000;
        } else if (e_.modo == Escrever && e_.i >= 0 && e_.i < 12) {
            const auto baixo = [&](int32_t& r) { r = r / 10 * 10 + v; };
            const auto alto = [&](int32_t& r) { r = v * 10 + r % 10; };
            int32_t a = c.ano - 1000;
            switch (e_.i++) {
                case 0: baixo(c.seg); break;
                case 1: alto(c.seg); break;
                case 2: baixo(c.min); break;
                case 3: alto(c.min); break;
                case 4: baixo(c.hora); break;
                case 5: alto(c.hora); break;
                case 6: baixo(c.dia); break;
                case 7: alto(c.dia); break;
                case 8: c.mes = v; break;
                case 9: baixo(a); break;
                case 10: a = a / 100 * 100 + v * 10 + a % 10; break;
                case 11: a = v * 100 + a % 100; break;
            }
            c.ano = a + 1000;
            if (e_.i == 12) c.semana = dia_da_semana(c.ano, c.mes, c.dia);
        }
        return true;
    }
    void estado(StateHandler* sh) override { guardar(sh, e_); }

private:
    enum Modo : int32_t { Pronto, Comando, Ler, Escrever };
    static bool meu(uint32_t e) { return banco_io(e) && (e & 0xFFFE) == 0x2800; }
    struct { Calendario c; Modo modo; int32_t i; } e_{};
};

// ---- S-DD1 (Star Ocean, Street Fighter Alpha 2): bancos de 1 MB e gráficos descomprimidos durante a DMA
constexpr struct { uint8_t codigo, mps, lps; } kEvolucao[33] = {
    {0, 25, 25}, {0, 2, 1},   {0, 3, 1},   {0, 4, 2},   {0, 5, 3},   {1, 6, 4},   {1, 7, 5},   {1, 8, 6},   {1, 9, 7},
    {2, 10, 8},  {2, 11, 9},  {2, 12, 10}, {2, 13, 11}, {3, 14, 12}, {3, 15, 13}, {3, 16, 14}, {3, 17, 15}, {4, 18, 16},
    {4, 19, 17}, {5, 20, 18}, {5, 21, 19}, {6, 22, 20}, {6, 23, 21}, {7, 24, 22}, {7, 24, 23}, {0, 26, 1},  {1, 27, 2},
    {2, 28, 4},  {3, 29, 8},  {4, 30, 12}, {5, 31, 16}, {6, 32, 18}, {7, 24, 22}};

class Sdd1 final : public Chip {
public:
    using Chip::Chip;
    const char* nome() const override { return "S-DD1"; }
    void ligar() override {
        std::memset(static_cast<void*>(&e_), 0, sizeof e_);
        for (unsigned i = 0; i < 4; i++) e_.banco[i] = (uint8_t)i;
        mapa_mudou = true;
    }
    bool pagina(uint32_t e, const uint8_t*& p) const override {
        p = nullptr;
        if ((banco_io(e) && (e & 0x8000)) || e >= 0xC00000) p = rom() + endereco(e);
        return true;
    }
    int ler(uint32_t e) override {
        const uint32_t a = e & 0xFFFF, b = e >> 16 & 0x7F;
        if (banco_io(e)) {
            if (a >= 0x8000) return rom()[endereco(e)];
            if (a >= 0x6000) return ram((b & 0x3F) << 13 | (a & 0x1FFF));
            if ((a & 0xFFF0) == 0x4800) {
                const uint32_t r = a & 15;
                if (r < 2) return e_.r[r];
                if (r >= 4 && r < 8) return e_.banco[r & 3];
                return rom()[a & mascara_rom()];
            }
            return aberto();
        }
        if (e >= 0xC00000) {
            if (const uint8_t liga = e_.r[0] & e_.r[1])
                for (unsigned n = 0; n < 8; n++) {
                    if (!(liga >> n & 1) || e != e_.dma[n].end) continue;
                    if (!e_.pronto) comecar(e), e_.pronto = true;
                    const uint8_t v = descomprimir();
                    if (!--e_.dma[n].tam) e_.pronto = false, e_.r[1] &= (uint8_t)~(1 << n);
                    return v;
                }
            return rom()[endereco(e)];
        }
        if (b >= 0x70 && b < 0x74) return ram((b & 3) << 15 | (a & 0x7FFF));
        return aberto();
    }
    bool esc(uint32_t e, uint8_t v) override {
        const uint32_t a = e & 0xFFFF, b = e >> 16 & 0x7F;
        if (banco_io(e)) {
            if (a >= 0x6000 && a < 0x8000) esc_ram((b & 0x3F) << 13 | (a & 0x1FFF), v);
            if ((a & 0xFFF0) == 0x4800) {
                const uint32_t r = a & 15;
                if (r < 2) e_.r[r] = v;
                if (r >= 4 && r < 8) e_.banco[r & 3] = v & 0x8F, mapa_mudou = true;
            }
        } else if (b >= 0x70 && b < 0x74 && e < 0xC00000) {
            esc_ram((b & 3) << 15 | (a & 0x7FFF), v);
        }
        return true;
    }
    void reg_dma(uint32_t a, uint8_t v) override {
        auto& d = e_.dma[a >> 4 & 7];
        const auto byte = [&](uint32_t r, unsigned i) { return (r & ~(0xFFu << (i * 8))) | (uint32_t)v << (i * 8); };
        const unsigned r = a & 15;
        if (r >= 2 && r <= 4) d.end = byte(d.end, r - 2);
        if (r == 5 || r == 6) d.tam = (uint16_t)byte(d.tam, r - 5);
    }
    void estado(StateHandler* sh) override {
        guardar(sh, e_);
        if (!sh->saving) mapa_mudou = true;
    }

private:
    struct Canal { uint32_t end; uint16_t tam; };
    struct {
        Canal dma[8];
        uint32_t pos, bits;                             // entrada comprimida
        uint16_t anteriores[8];
        uint8_t r[2], banco[4];
        bool pronto;
        uint8_t mps[8], lps[8];                         // corridas dos 8 geradores
        uint8_t ctx_estado[32], ctx_mps[32];
        uint8_t planos, tipo_ctx, num_bit, plano, r0, r1, r2;
    } e_{};

    uint32_t endereco(uint32_t e) const {
        if (e >= 0xC00000) return ((uint32_t)(e_.banco[e >> 20 & 3] & 15) << 20 | (e & 0xFFFFF)) & mascara_rom();
        uint32_t b = e >> 16 & 0x3F;
        if ((b & 0x20) && (e_.banco[e & 0x800000 ? 3 : 1] & 0x80)) b &= 0x1F;
        return (b << 15 | (e & 0x7FFF)) & mascara_rom();
    }
    uint8_t ram(uint32_t a) const { return snes_->cart->ramSize ? snes_->cart->ram[a & (snes_->cart->ramSize - 1)] : aberto(); }
    void esc_ram(uint32_t a, uint8_t v) { if (snes_->cart->ramSize) snes_->cart->ram[a & (snes_->cart->ramSize - 1)] = v; }

    uint8_t entrada(uint32_t a) const { return rom()[endereco(0xC00000 | (a & 0x3FFFFF))]; }
    void comecar(uint32_t e) {
        e_.pos = e, e_.bits = 4;
        std::memset(e_.mps, 0, sizeof e_.mps), std::memset(e_.lps, 0, sizeof e_.lps);
        std::memset(e_.ctx_estado, 0, sizeof e_.ctx_estado), std::memset(e_.ctx_mps, 0, sizeof e_.ctx_mps);
        std::memset(e_.anteriores, 0, sizeof e_.anteriores);
        e_.planos = entrada(e) & 0xC0, e_.tipo_ctx = entrada(e) & 0x30, e_.num_bit = 0;
        e_.plano = e_.planos == 0x00 ? 1 : e_.planos == 0x40 ? 7 : 3;
        e_.r0 = 1;
    }
    uint8_t palavra(unsigned n) {  // código de Golomb
        uint8_t c = (uint8_t)(entrada(e_.pos) << e_.bits);
        e_.bits++;
        if (c & 0x80) {
            c |= (uint8_t)(entrada(e_.pos + 1) >> (9 - e_.bits));
            e_.bits += n;
        }
        if (e_.bits & 8) e_.pos++, e_.bits &= 7;
        return c;
    }
    uint8_t gerador(unsigned n, bool& fim) {
        if (!e_.mps[n] && !e_.lps[n]) {
            const uint8_t c = palavra(n);
            if (c & 0x80) {
                // a corrida são os n bits seguintes, invertidos (a tabela runCount do ares)
                uint8_t x = 0;
                for (unsigned i = 0; i < n; i++) x |= (uint8_t)((~(c >> (6 - i)) & 1) << i);
                e_.lps[n] = 1, e_.mps[n] = x;
            } else {
                e_.mps[n] = (uint8_t)(1 << n);
            }
        }
        uint8_t b = 0;
        if (e_.mps[n]) e_.mps[n]--;
        else b = 1, e_.lps[n] = 0;
        fim = !e_.mps[n] && !e_.lps[n];
        return b;
    }
    uint8_t bit() {
        switch (e_.planos) {
            case 0x00: e_.plano ^= 1; break;
            case 0x40:
                e_.plano ^= 1;
                if (!(e_.num_bit & 0x7F)) e_.plano = (e_.plano + 2) & 7;
                break;
            case 0x80:
                e_.plano ^= 1;
                if (!(e_.num_bit & 0x7F)) e_.plano ^= 2;
                break;
            default: e_.plano = e_.num_bit & 7; break;
        }
        uint16_t& h = e_.anteriores[e_.plano];
        unsigned c = (e_.plano & 1u) << 4;
        switch (e_.tipo_ctx) {
            case 0x00: c |= (h & 0x01C0) >> 5 | (h & 1); break;
            case 0x10: c |= (h & 0x0180) >> 5 | (h & 1); break;
            case 0x20: c |= (h & 0x00C0) >> 5 | (h & 1); break;
            default: c |= (h & 0x0180) >> 5 | (h & 3); break;
        }
        const uint8_t est = e_.ctx_estado[c], mps = e_.ctx_mps[c];
        bool fim = false;
        const uint8_t b = gerador(kEvolucao[est].codigo, fim);
        if (fim) {
            if (b && !(est & 0xFE)) e_.ctx_mps[c] ^= 1;
            e_.ctx_estado[c] = b ? kEvolucao[est].lps : kEvolucao[est].mps;
        }
        const uint8_t v = b ^ mps;
        h = (uint16_t)(h << 1 | v);
        e_.num_bit++;
        return v;
    }
    uint8_t descomprimir() {
        if (e_.planos == 0xC0) {
            e_.r1 = 0;
            for (unsigned m = 1; m < 256; m <<= 1) if (bit()) e_.r1 |= (uint8_t)m;
            return e_.r1;
        }
        if (!e_.r0) return e_.r0 = 0xFF, e_.r2;
        e_.r1 = e_.r2 = 0;
        for (unsigned m = 0x80; m; m >>= 1) {
            if (bit()) e_.r1 |= (uint8_t)m;
            if (bit()) e_.r2 |= (uint8_t)m;
        }
        e_.r0 = 0;
        return e_.r1;
    }
};

// ---- relógio da Epson, RTC-4513 (Tengai Makyou Zero), em $4840-$4842
class Epson {
public:
    void ligar() { std::memset(static_cast<void*>(&e), 0, sizeof e), e.c.acertar(), e.c.ano %= 100, e.r13 = 2, e.r15 = 4; }
    void andar(uint64_t ate) {
        for (; e.c.proximo <= ate; e.c.proximo += kSegundo) {
            if (e.r15 & 3) continue;                       // parado
            if (e.r13 & 1) { e.guardado = true; continue; }  // segurado: o segundo entra ao soltar
            e.mudou = true;
            e.c.segundo(e.r13 & 2);
            const unsigned per = e.r14 >> 2 & 3;
            if (per <= 1 || (per == 2 && !e.c.seg) || (per == 3 && !e.c.seg && !e.c.min)) e.irq = true;
        }
    }
    uint8_t ler(uint32_t a, uint64_t t) {
        if (a == 0) return e.sel;
        if (a == 2) return t >= e.pronto ? 0x80 : 0;
        if (e.sel != 1 || t < e.pronto) return 0;
        if (e.modo == 3) return e.mdr;
        if (e.modo != 2) return 0;
        e.pronto = t + kEspera;
        return reg(e.i++ & 15);
    }
    void esc(uint32_t a, uint8_t v, uint64_t t) {
        v &= 15;
        if (a == 0) {
            e.sel = v & 3;
            if (e.sel != 1) e.modo = e.i = 0, e.mudou = false, e.r15 &= 6;
            e.pronto = t;
            return;
        }
        if (a != 1 || e.sel != 1 || t < e.pronto) return;
        if (e.modo == 0) {
            if (v != 3 && v != 12) return;
            e.modo = 1;
        } else if (e.modo == 1) {
            e.modo = e.mdr == 3 ? 3 : 2, e.i = v;
        } else if (e.modo == 3) {
            esc_reg(e.i++ & 15, v);
        } else {
            return;
        }
        e.mdr = v, e.pronto = t + kEspera;
    }

    struct {
        Calendario c;
        uint64_t pronto;
        uint8_t sel, modo, i, mdr;    // modo: 0 comando, 1 endereço, 2 leitura, 3 escrita
        uint8_t r13, r14, r15;
        bool mudou, irq, guardado;
    } e{};

private:
    static constexpr uint32_t kEspera = 82;  // 8 ciclos de 2,1 MHz
    uint8_t reg(unsigned n) {
        const Calendario& c = e.c;
        const int m = e.mudou << 3;
        const bool h24 = e.r15 & 4;
        const int h = h24 ? c.hora : (c.hora % 12 ? c.hora % 12 : 12);
        switch (n) {
            case 0: return (uint8_t)(c.seg % 10);
            case 1: return (uint8_t)(c.seg / 10);
            case 2: return (uint8_t)(c.min % 10);
            case 3: return (uint8_t)(c.min / 10 | m);
            case 4: return (uint8_t)(h % 10);
            case 5: return (uint8_t)(h / 10 | (!h24 && c.hora >= 12) << 2 | m);
            case 6: return (uint8_t)(c.dia % 10);
            case 7: return (uint8_t)(c.dia / 10 | m);
            case 8: return (uint8_t)(c.mes % 10);
            case 9: return (uint8_t)(c.mes / 10 | m);
            case 10: return (uint8_t)(c.ano % 10);
            case 11: return (uint8_t)(c.ano / 10 % 10);
            case 12: return (uint8_t)(c.semana | m);
            case 13: {
                const uint8_t v = (uint8_t)((e.r13 & 3) | (e.irq && !(e.r14 & 1)) << 2);
                e.irq = false;
                return v;
            }
            case 14: return e.r14;
            default: return e.r15;
        }
    }
    void esc_reg(unsigned n, uint8_t v) {
        Calendario& c = e.c;
        const auto baixo = [&](int32_t& r) { r = r / 10 * 10 + v; };
        const auto alto = [&](int32_t& r, int m) { r = (v & m) * 10 + r % 10; };
        switch (n) {
            case 0: baixo(c.seg); break;
            case 1: alto(c.seg, 7); break;
            case 2: baixo(c.min); break;
            case 3: alto(c.min, 7); break;
            case 4: case 5: {
                const bool h24 = e.r15 & 4, tarde = c.hora >= 12;
                int32_t h = h24 ? c.hora : (c.hora % 12 ? c.hora % 12 : 12);
                if (n == 4) baixo(h);
                else alto(h, h24 ? 3 : 1);
                c.hora = h24 ? h : h % 12 + ((n == 5 ? (v & 4) != 0 : tarde) ? 12 : 0);
                break;
            }
            case 6: baixo(c.dia); break;
            case 7: alto(c.dia, 3); break;
            case 8: baixo(c.mes); break;
            case 9: alto(c.mes, 1); break;
            case 10: baixo(c.ano); break;
            case 11: alto(c.ano, 15); break;
            case 12: c.semana = v & 7; break;
            case 13:
                if ((e.r13 & 1) && !(v & 1) && e.guardado) e.guardado = false, c.segundo(e.r13 & 2);
                if (v & 8) {  // arredonda
                    if (c.seg >= 30) c.seg = 59, c.segundo(e.r13 & 2);
                    c.seg = 0;
                }
                e.r13 = v & 3;
                break;
            case 14: e.r14 = v; break;
            default:
                e.r15 = v;
                if (v & 1) c.seg = 0;
        }
    }
};

// ---- SPC7110 (Tengai Makyou Zero, Momotarou Dentetsu Happy, Super Power League 4)
constexpr struct { uint8_t prob, prox[2]; } kModelo[53] = {
    {0x5a, {1, 1}},   {0x25, {2, 6}},   {0x11, {3, 8}},   {0x08, {4, 10}},  {0x03, {5, 12}},  {0x01, {5, 15}},
    {0x5a, {7, 7}},   {0x3f, {8, 19}},  {0x2c, {9, 21}},  {0x20, {10, 22}}, {0x17, {11, 23}}, {0x11, {12, 25}},
    {0x0c, {13, 26}}, {0x09, {14, 28}}, {0x07, {15, 29}}, {0x05, {16, 31}}, {0x04, {17, 32}}, {0x03, {18, 34}},
    {0x02, {5, 35}},  {0x5a, {20, 20}}, {0x48, {21, 39}}, {0x3a, {22, 40}}, {0x2e, {23, 42}}, {0x26, {24, 44}},
    {0x1f, {25, 45}}, {0x19, {26, 46}}, {0x15, {27, 25}}, {0x11, {28, 26}}, {0x0e, {29, 26}}, {0x0b, {30, 27}},
    {0x09, {31, 28}}, {0x08, {32, 29}}, {0x07, {33, 30}}, {0x05, {34, 31}}, {0x04, {35, 33}}, {0x04, {36, 33}},
    {0x03, {37, 34}}, {0x02, {38, 35}}, {0x02, {5, 36}},  {0x58, {40, 39}}, {0x4d, {41, 47}}, {0x43, {42, 48}},
    {0x3b, {43, 49}}, {0x34, {44, 50}}, {0x2e, {45, 51}}, {0x29, {46, 44}}, {0x25, {24, 45}}, {0x56, {48, 47}},
    {0x4f, {49, 47}}, {0x47, {50, 48}}, {0x41, {51, 49}}, {0x3c, {52, 50}}, {0x37, {43, 51}}};

class Spc7110 final : public Chip {
public:
    Spc7110(Snes* s, uint32_t arquivo, bool rtc) : Chip(s), tem_rtc_(rtc) {
        // 1 MB de programa e o resto de dados; a tradução de 7 MB do Tengai Makyou Zero tem mais 1 MB em 40-4f.
        const uint32_t tam = arquivo & ~0x7FFFu;
        extra_ = tam >= 0x700000 ? 0x600000 : 0;
        dados_ = std::max(std::min(tam, 0x600000u), 0x200000u) - 0x100000;
    }
    const char* nome() const override { return tem_rtc_ ? "SPC7110 com relógio" : "SPC7110"; }
    void ligar() override {
        std::memset(static_cast<void*>(&e_), 0, sizeof e_);
        e_.r[0x32] = 1, e_.r[0x33] = 2;
        rtc_.ligar();
        mapa_mudou = true;
    }
    void andar(uint64_t ate) override {
        if (tem_rtc_) rtc_.andar(ate);
    }
    bool pagina(uint32_t e, const uint8_t*& p) const override {
        const uint32_t a = e & 0xFFFF;
        p = nullptr;
        if ((banco_io(e) && a >= 0x8000) || e >= 0xC00000) p = rom_em(e & 0x3FFFFF);
        else if (extra_ && e >= 0x400000 && e < 0x500000) p = rom() + extra_ + (e & 0xFFFFF);
        return true;
    }
    int ler(uint32_t e) override {
        const uint32_t a = e & 0xFFFF, b = e >> 16;
        if (banco_io(e)) {
            if (a >= 0x4800 && a < 0x4840) return ler_reg(a & 0x3F);
            if (tem_rtc_ && a >= 0x4840 && a < 0x4843) return andar(snes_->cycles), rtc_.ler(a & 3, snes_->cycles);
            if (a >= 0x6000 && a < 0x8000) return e_.r[0x30] & 0x80 && tam_ram() ? snes_->cart->ram[end_ram(e)] : 0;
            if (a < 0x8000) return aberto();
        }
        if (b == 0x50) return ler_reg(0);
        if (b == 0x58) return ler_reg(8);
        const uint8_t* p;
        pagina(e, p);
        return p ? *p : e < 0xC00000 && !banco_io(e) ? aberto() : 0;
    }
    bool esc(uint32_t e, uint8_t v) override {
        const uint32_t a = e & 0xFFFF;
        if (!banco_io(e)) return true;
        if (a >= 0x4800 && a < 0x4840) esc_reg(a & 0x3F, v);
        else if (tem_rtc_ && a >= 0x4840 && a < 0x4843) andar(snes_->cycles), rtc_.esc(a & 3, v, snes_->cycles);
        else if (a >= 0x6000 && a < 0x8000 && (e_.r[0x30] & 0x80) && tam_ram()) snes_->cart->ram[end_ram(e)] = v;
        return true;
    }
    void estado(StateHandler* sh) override {
        guardar(sh, e_);
        guardar(sh, rtc_.e);
        if (!sh->saving) mapa_mudou = true;
    }

private:
    const bool tem_rtc_;
    uint32_t dados_, extra_;
    Epson rtc_;
    struct {
        uint8_t r[0x40];                     // $4800-$483F
        uint32_t inicio, passo_bloco;
        uint8_t modo, bloco[32];
        // descompressor aritmético
        struct { uint8_t pred, troca; } ctx[5][15];
        uint32_t bpp, pos, bits, faixa, entrada, saida, resultado;
        uint64_t pontos, cores;
    } e_{};

    uint32_t tam_ram() const { return snes_->cart->ramSize; }
    uint32_t end_ram(uint32_t e) const { return ((e >> 16 & 0x3F) << 13 | (e & 0x1FFF)) & (tam_ram() - 1); }

    const uint8_t* dado(uint32_t a) const {  // nulo = fora da ROM de dados
        const unsigned t = e_.r[0x34] & 3;
        a &= 0xFFFFFF;
        if (t != 3 && (a & 0x400000)) return nullptr;
        return rom() + 0x100000 + espelho(a & ((0x100000u << t) - 1), dados_);
    }
    uint8_t dado8(uint32_t a) const {
        const uint8_t* p = dado(a);
        return p ? *p : 0;
    }
    const uint8_t* rom_em(uint32_t e) const {
        const unsigned q = e >> 20;
        e &= 0xFFFFF;
        if (q == 0 || (q == 1 && (e_.r[0x34] & 4))) return rom() + e;
        return dado(e | (uint32_t)(e_.r[0x30 + q] & 7) << 20);
    }

    uint32_t reg24(unsigned n) const { return e_.r[n] | e_.r[n + 1] << 8 | e_.r[n + 2] << 16; }
    uint32_t reg16(unsigned n) const { return e_.r[n] | (uint32_t)e_.r[n + 1] << 8; }
    void por(unsigned n, uint32_t v, unsigned bytes) {
        for (unsigned i = 0; i < bytes; i++) e_.r[n + i] = (uint8_t)(v >> (i * 8));
    }

    // porta de dados
    uint32_t ajuste() const { return e_.r[0x18] & 8 ? (uint32_t)(int16_t)reg16(0x14) : reg16(0x14); }
    void ler_porta() { e_.r[0x10] = dado8(reg24(0x11) + (e_.r[0x18] & 2 ? ajuste() : 0)); }
    void somar_ajuste() { por(0x11, (reg24(0x11) + ajuste()) & 0x7FFFFF, 3), ler_porta(); }
    void avancar_porta() {
        uint32_t p = e_.r[0x18] & 1 ? reg16(0x16) : 1;
        if (e_.r[0x18] & 4) p = (uint32_t)(int16_t)p;
        if (e_.r[0x18] & 16) por(0x14, ajuste() + p, 2);
        else por(0x11, (reg24(0x11) + p) & 0x7FFFFF, 3);
        ler_porta();
    }

    uint8_t ler_reg(unsigned n) {
        switch (n) {
            case 0x00: por(0x09, reg16(0x09) - 1, 2); return ler_bloco();
            case 0x08: return 0;
            case 0x10: {
                const uint8_t v = e_.r[0x10];
                avancar_porta();
                return v;
            }
            case 0x1A:
                if (e_.r[0x18] >> 5 == 3) somar_ajuste();
                return 0;
            case 0x0D: case 0x0E: case 0x0F: case 0x19: case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F: return aberto();
        }
        return n >= 0x35 ? aberto() : e_.r[n];
    }
    void esc_reg(unsigned n, uint8_t v) {
        switch (n) {
            case 0x03: e_.r[n] = v & 0x7F; break;
            case 0x04: {
                e_.r[n] = v;
                const uint32_t t = reg24(1) + ((uint32_t)v << 2);
                e_.modo = dado8(t) & 3;
                e_.inicio = (dado8(t + 1) << 16 | dado8(t + 2) << 8 | dado8(t + 3)) & 0x7FFFFF;
                break;
            }
            case 0x06: e_.r[n] = v, comecar(); break;
            case 0x00: case 0x08: case 0x0C: break;
            case 0x0B: e_.r[n] = v & 3; break;
            case 0x13: e_.r[n] = v & 0x7F, ler_porta(); break;
            case 0x14:
                e_.r[n] = v;
                if (e_.r[0x18] >> 5 == 1) somar_ajuste();
                break;
            case 0x15:
                e_.r[n] = v;
                if (e_.r[0x18] & 2) ler_porta();
                if (e_.r[0x18] >> 5 == 2) somar_ajuste();
                break;
            case 0x18: e_.r[n] = v & 0x7F, ler_porta(); break;
            case 0x25: e_.r[n] = v, multiplicar(); break;
            case 0x27: e_.r[n] = v, dividir(); break;
            case 0x2E: e_.r[n] = v & 1; break;
            case 0x30: e_.r[n] = v & 0x87; break;
            case 0x31: case 0x32: case 0x33: case 0x34: e_.r[n] = v & 7, mapa_mudou = true; break;
            default:
                if ((n < 0x0D) || (n >= 0x11 && n < 0x18) || (n >= 0x20 && n < 0x28)) e_.r[n] = v;
        }
    }

    void multiplicar() {
        const uint32_t a = reg16(0x24), b = reg16(0x20);
        por(0x28, e_.r[0x2E] & 1 ? (uint32_t)((int16_t)a * (int16_t)b) : a * b, 4);
        e_.r[0x2F] = 1;
    }
    void dividir() {
        const uint32_t a = reg16(0x20) | reg16(0x22) << 16, d = reg16(0x26);
        uint32_t q = 0, r = a;
        if (d && !(e_.r[0x2E] & 1)) q = a / d, r = a % d;
        else if (d) q = (uint32_t)((int64_t)(int32_t)a / (int16_t)d), r = (uint32_t)((int64_t)(int32_t)a % (int16_t)d);
        por(0x28, q, 4), por(0x2C, r, 2);
        e_.r[0x2F] &= 0x7F;
    }

    // descompressão: um bloco de 8x8 por vez
    uint8_t byte() { return dado8(e_.pos++); }
    void comecar() {
        e_.r[0x0C] &= 0x7F;
        if (e_.modo == 3) return;
        std::memset(e_.ctx, 0, sizeof e_.ctx);
        e_.bpp = 1u << e_.modo, e_.pos = e_.inicio, e_.bits = 8, e_.faixa = 256;
        e_.entrada = byte() << 8;
        e_.entrada |= byte();
        e_.saida = 0, e_.pontos = 0, e_.cores = 0xFEDCBA9876543210ull;
        decodificar();
        for (uint32_t n = e_.r[0x0B] & 2 ? reg16(0x05) : 0; n; n--) decodificar();
        e_.r[0x0C] |= 0x80, e_.passo_bloco = 0;
    }
    uint8_t ler_bloco() {
        if (!(e_.r[0x0C] & 0x80)) return 0;
        if (!e_.passo_bloco) {
            for (unsigned l = 0; l < 8; l++) {
                const uint32_t v = e_.resultado;
                if (e_.bpp == 1) {
                    e_.bloco[l] = (uint8_t)v;
                } else {
                    e_.bloco[l * 2] = (uint8_t)v, e_.bloco[l * 2 + 1] = (uint8_t)(v >> 8);
                    if (e_.bpp == 4) e_.bloco[l * 2 + 16] = (uint8_t)(v >> 16), e_.bloco[l * 2 + 17] = (uint8_t)(v >> 24);
                }
                for (uint32_t n = e_.r[0x0B] & 1 ? e_.r[0x07] : 1; n; n--) decodificar();
            }
        }
        const uint8_t v = e_.bloco[e_.passo_bloco++];
        e_.passo_bloco &= 8 * e_.bpp - 1;
        return v;
    }
    static uint32_t separar(uint64_t d, unsigned bits) {  // bits ímpares embaixo, pares em cima
        d &= (1ull << bits) - 1;
        d = 0x5555555555555555ull & (d << bits | d >> 1);
        d = 0x3333333333333333ull & (d | d >> 1);
        d = 0x0f0f0f0f0f0f0f0full & (d | d >> 2);
        d = 0x00ff00ff00ff00ffull & (d | d >> 4);
        d = 0x0000ffff0000ffffull & (d | d >> 8);
        return (uint32_t)(d | d >> 16);
    }
    static uint64_t para_frente(uint64_t l, uint32_t v) {
        uint64_t m = ~15ull;
        for (unsigned n = 0; n < 64; n += 4, m <<= 4)
            if ((l >> n & 15) == v) return (l & m) + (l << 4 & ~m) + v;
        return l;
    }
    void decodificar() {
        const uint32_t bpp = e_.bpp;
        for (uint32_t x = 0; x < 8; x++) {
            uint64_t mapa = e_.cores;
            uint32_t dif = 0;
            if (bpp > 1) {
                const uint32_t a = (uint32_t)(bpp == 2 ? e_.pontos >> 2 & 3 : e_.pontos & 15);
                const uint32_t b = (uint32_t)(bpp == 2 ? e_.pontos >> 14 & 3 : e_.pontos >> 28 & 15);
                const uint32_t c = (uint32_t)(bpp == 2 ? e_.pontos >> 16 & 3 : e_.pontos >> 32 & 15);
                if (a != b || b != c) dif = b == c ? 1 : c == a ? 2 : a == b ? 3 : 4;
                e_.cores = para_frente(e_.cores, a);
                mapa = para_frente(para_frente(para_frente(mapa, c), b), a);
            }
            for (uint32_t pl = 0; pl < bpp; pl++) {
                const uint32_t bit = bpp > 1 ? 1u << pl : 1u << (x & 3), hist = (bit - 1) & e_.saida;
                uint32_t grupo = 0;
                if (bpp == 1) grupo = x >= 4;
                if (bpp == 2 || (pl >= 2 && hist <= 1)) grupo = dif;
                auto& c = e_.ctx[grupo][bit + hist - 1];
                const auto& m = kModelo[c.pred];
                const uint32_t lim = (e_.faixa - m.prob) & 0xFF;
                const bool s = e_.entrada >= lim << 8;
                e_.saida = (e_.saida << 1 | (uint32_t)(s ^ c.troca)) & 0xFF;
                if (!s) e_.faixa = lim;
                else e_.faixa -= lim, e_.entrada -= lim << 8;
                while (e_.faixa <= 0x7F) {
                    c.pred = m.prox[s];
                    e_.faixa <<= 1, e_.entrada = e_.entrada << 1 & 0xFFFF;
                    if (!--e_.bits) e_.bits = 8, e_.entrada += byte();
                }
                if (s && m.prob > 0x55) c.troca ^= 1;
            }
            uint32_t i = e_.saida & ((1u << bpp) - 1);
            if (bpp == 1) i ^= (uint32_t)(e_.pontos >> 15 & 1);
            e_.pontos = e_.pontos << bpp | (mapa >> 4 * i & 15);
        }
        if (bpp == 1) e_.resultado = (uint32_t)e_.pontos;
        else if (bpp == 2) e_.resultado = separar(e_.pontos, 16);
        else e_.resultado = separar(separar(e_.pontos, 32), 32);
    }
};

void ajustar_ram(Cart* c, uint32_t tam, bool bateria) {
    c->hasBattery = bateria;
    if (c->ram && c->ramSize == tam) return;
    std::free(c->ram);
    c->ram = static_cast<uint8_t*>(std::calloc(1, tam));
    c->ramSize = tam;
}

}  // namespace

std::unique_ptr<Chip> criar(Snes* s, uint32_t arquivo, std::string& falta) {
    Cart* c = s->cart;
    falta.clear();
    if (c->type == 0 || c->type > 3) return nullptr;  // o CX4 é do próprio LakeSnes
    const uint32_t onde = c->type == 1 ? 0x7FC0 : c->type == 2 ? 0xFFC0 : 0x40FFC0;
    if (onde + 0x40 > c->romSize) return nullptr;
    const uint8_t* h = c->rom + onde;
    const unsigned tipo = h[0x16] >> 4, partes = h[0x16] & 15, sub = h[-1];
    if (partes < 3) return nullptr;  // só ROM, RAM e bateria
    const bool bateria = partes == 2 || partes == 5 || partes == 6 || partes == 9 || partes == 10;
    const std::string titulo(reinterpret_cast<const char*>(h), 21);
    const auto e_o = [&](const char* t) { return titulo.rfind(t, 0) == 0; };
    if (bateria && c->ramSize) c->hasBattery = true;

    switch (tipo) {
        case 0x0:
            if (e_o("DUNGEON MASTER")) return std::make_unique<PortaNec>(s, Nec::Dsp2);
            if (e_o("TOP GEAR 3000") || e_o("PLANETS CHAMP TG3000")) return std::make_unique<PortaNec>(s, Nec::Dsp4);
            if (e_o("SD\xB6\xDE\xDD\xC0\xDE\xD1GX")) return falta = "DSP-3", nullptr;
            return std::make_unique<PortaNec>(s, Nec::Dsp1);
        case 0x1: {
            // O tamanho da RAM vem no cabeçalho estendido; o Star Fox não tem e usa 32 KB.
            uint32_t tam = 0x8000;
            if (h[0x1A] == 0x33 && (h[-3] & 15)) tam = 0x400u << std::min(h[-3] & 15, 7);
            ajustar_ram(c, tam, bateria);
            return criar_superfx(s);
        }
        case 0x2: ajustar_ram(c, 0x2000, true); return std::make_unique<Obc1>(s);
        case 0x3: return criar_sa1(s);
        case 0x4: return std::make_unique<Sdd1>(s);
        case 0x5: return std::make_unique<SRtc>(s);
        case 0xE: return falta = "Super Game Boy", nullptr;
        case 0xF:
            if (sub == 0 && (partes == 5 || partes == 9) && c->romSize >= 0x200000) return std::make_unique<Spc7110>(s, arquivo, partes == 9);
            if (sub == 1 && e_o("2DAN MORITA SHOUGI")) return falta = "ST-0011", nullptr;
            if (sub == 1) return std::make_unique<PortaNec>(s, Nec::St010);
            if (sub == 2) return falta = "ST-0018", nullptr;
            break;
    }
    falta = "desconhecido (tipo " + std::to_string(h[0x16]) + ", " + std::to_string(sub) + ")";
    return nullptr;
}

}  // namespace rhemu::snes_chips
