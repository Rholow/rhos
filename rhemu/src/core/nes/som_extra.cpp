#include "som_extra.hpp"

#include <vector>

#include "ymfm_opl.h"
#include "serial.hpp"

namespace rhemu::nes {

struct SomExtra::Opll final : ymfm::ymfm_interface {
    ymfm::ds1001 ym{*this};
    Opll() { ym.reset(); }
};

SomExtra::SomExtra() = default;
SomExtra::~SomExtra() = default;

namespace {
const uint8_t kComp[32] = {10, 254, 20, 2,  40, 4,  80, 6,  160, 8,  60, 10, 14, 12, 26, 14,
                           12, 16,  24, 18, 48, 20, 96, 22, 192, 24, 72, 26, 16, 28, 32, 30};
const uint8_t kDever5[4][8] = {{0, 1, 0, 0, 0, 0, 0, 0}, {0, 1, 1, 0, 0, 0, 0, 0}, {0, 1, 1, 1, 1, 0, 0, 0}, {1, 0, 0, 1, 1, 1, 1, 1}};
// Níveis do 5B: 3 dB por passo.
const uint8_t kNivel5b[16] = {0, 1, 1, 2, 3, 5, 7, 11, 15, 22, 31, 44, 63, 89, 126, 178};
constexpr uint32_t kQuartoDeQuadro = 7457;  // o MMC5 tem o próprio contador, de 240 Hz
}  // namespace

void SomExtra::ligar(Chip c) {
    chip_ = c;
    p_ = Estado{};
    opll_.reset();
    if (c == Chip::Vrc7) opll_ = std::make_unique<Opll>();
}

void SomExtra::escrever(uint32_t end, uint8_t v) {
    switch (chip_) {
        case Chip::Vrc6: {
            const uint32_t r = end & 0xF003;
            if (r == 0x9003) {
                p_.para = v & 1;
                p_.desvio = (v & 4) ? 8 : (v & 2) ? 4 : 0;
                break;
            }
            if (r < 0x9000 || r > 0xB002 || (r & 3) == 3) break;
            const int i = (int)((r >> 12) - 9);
            Onda& o = p_.o[i];
            if ((r & 3) == 0) {
                if (i == 2) o.vol = v & 0x3F;
                else o.vol = v & 15, o.dever = (v >> 4) & 7, o.fixo = v & 0x80;
            } else if ((r & 3) == 1) {
                o.periodo = (uint16_t)((o.periodo & 0xF00) | v);
            } else {
                o.periodo = (uint16_t)((o.periodo & 0xFF) | ((v & 15) << 8));
                o.ligado = v & 0x80;
                if (!o.ligado) o.passo = o.ac = 0;
            }
            break;
        }
        case Chip::Vrc7:
            if (p_.mudo) break;
            if ((end & 0xF030) == 0x9010) opll_->ym.write_address(v);
            else if ((end & 0xF030) == 0x9030) opll_->ym.write_data(v);
            break;
        case Chip::Mmc5: {
            if (end == 0x5010) p_.le_pcm = v & 1;
            else if (end == 0x5011) { if (!p_.le_pcm && v) p_.pcm = v; }
            else if (end == 0x5015) {
                for (int i = 0; i < 2; i++) {
                    p_.o[i].ligado = (v >> i) & 1;
                    if (!p_.o[i].ligado) p_.o[i].comp = 0;
                }
            } else if (end < 0x5008) {
                Onda& o = p_.o[(end >> 2) & 1];
                switch (end & 3) {
                    case 0: o.dever = v >> 6; o.laco = v & 0x20; o.constante = v & 0x10; o.vol = v & 15; break;
                    case 2: o.periodo = (uint16_t)((o.periodo & 0x700) | v); break;
                    case 3:
                        o.periodo = (uint16_t)((o.periodo & 0xFF) | ((v & 7) << 8));
                        if (o.ligado) o.comp = kComp[v >> 3];
                        o.passo = 0;
                        o.inicio = true;
                        break;
                    default: break;
                }
            }
            break;
        }
        case Chip::N163:
            switch (end & 0xF800) {
                case 0x4800:
                    ram_n163[p_.pos] = v;
                    if (p_.incrementa) p_.pos = (p_.pos + 1) & 0x7F;
                    break;
                case 0xE000: p_.para = v & 0x40; break;
                case 0xF800: p_.pos = v & 0x7F; p_.incrementa = v & 0x80; break;
                default: break;
            }
            break;
        case Chip::S5b:
            if ((end & 0xE000) == 0xC000) p_.reg = v;
            else if ((end & 0xE000) == 0xE000 && p_.reg < 16) p_.r5b[p_.reg] = v;
            break;
        default: break;
    }
}

uint8_t SomExtra::ler(uint32_t end) {
    if (chip_ == Chip::Mmc5 && end == 0x5015) return (uint8_t)((p_.o[0].comp ? 1 : 0) | (p_.o[1].comp ? 2 : 0));
    if (chip_ == Chip::N163 && (end & 0xF800) == 0x4800) {
        const uint8_t v = ram_n163[p_.pos];
        if (p_.incrementa) p_.pos = (p_.pos + 1) & 0x7F;
        return v;
    }
    return 0;
}

float SomExtra::vrc6() {
    if (!p_.para) {
        for (int i = 0; i < 3; i++) {
            Onda& o = p_.o[i];
            if (!o.ligado || --o.timer > 0) continue;
            o.timer = (o.periodo >> p_.desvio) + 1;
            if (i < 2) {
                o.passo = (o.passo + 1) & 15;
            } else {
                o.passo = (uint8_t)((o.passo + 1) % 14);
                if (o.passo == 0) o.ac = 0;
                else if (!(o.passo & 1)) o.ac = (uint8_t)(o.ac + o.vol);
            }
        }
    }
    int s = 0;
    for (int i = 0; i < 2; i++) {
        const Onda& o = p_.o[i];
        if (o.ligado && (o.fixo || o.passo <= o.dever)) s += o.vol;
    }
    if (p_.o[2].ligado) s += p_.o[2].ac >> 3;
    return (float)s * (75.0f / 5000.0f);
}

float SomExtra::mmc5() {
    if (++p_.quadro >= kQuartoDeQuadro) {
        p_.quadro = 0;
        for (int i = 0; i < 2; i++) {
            Onda& o = p_.o[i];
            if (!o.laco && o.comp) o.comp--;
            if (o.inicio) o.inicio = false, o.env = 15, o.env_div = o.vol;
            else if (o.env_div) o.env_div--;
            else {
                o.env_div = o.vol;
                if (o.env) o.env--;
                else if (o.laco) o.env = 15;
            }
        }
    }
    p_.par = !p_.par;
    int s = p_.pcm;
    for (int i = 0; i < 2; i++) {
        Onda& o = p_.o[i];
        if (p_.par) {
            if (o.timer == 0) o.timer = o.periodo, o.passo = (o.passo + 1) & 7;
            else o.timer--;
        }
        if (o.comp && kDever5[o.dever][o.passo]) s += o.constante ? o.vol : o.env;
    }
    return -(float)s * (43.0f / 5000.0f);  // a fase é invertida
}

float SomExtra::n163() {
    if (!p_.para && ++p_.conta15 == 15) {
        p_.conta15 = 0;
        const int n = (ram_n163[0x7F] >> 4) & 7;
        uint8_t* c = ram_n163 + 0x40 + p_.canal * 8;
        const uint32_t freq = (uint32_t)((c[4] & 3) << 16 | c[2] << 8 | c[0]);
        const uint32_t tam = 256u - (c[4] & 0xFC);
        uint32_t fase = (uint32_t)(c[5] << 16 | c[3] << 8 | c[1]);
        fase = (fase + freq) % (tam << 16);
        const uint8_t pos = (uint8_t)((fase >> 16) + c[6]);
        const int a = (pos & 1) ? ram_n163[pos >> 1] >> 4 : ram_n163[pos >> 1] & 15;
        p_.saida_n[p_.canal] = (int16_t)((a - 8) * (c[7] & 15));
        c[5] = (uint8_t)(fase >> 16), c[3] = (uint8_t)(fase >> 8), c[1] = (uint8_t)fase;
        int s = 0;
        for (int i = 7; i >= 7 - n; i--) s += p_.saida_n[i];
        p_.valor = (float)(s / (n + 1)) * (20.0f / 5000.0f);
        if (p_.canal == 0 || --p_.canal < 7 - n) p_.canal = 7;
    }
    return p_.para ? 0.0f : p_.valor;
}

float SomExtra::s5b() {
    p_.par = !p_.par;
    if (p_.par) {
        int s = 0;
        for (int i = 0; i < 3; i++) {
            if (--p_.t5b[i] <= 0) {
                p_.t5b[i] = (int16_t)(p_.r5b[i * 2] | (p_.r5b[i * 2 + 1] & 15) << 8);
                p_.p5b[i] = (p_.p5b[i] + 1) & 15;
            }
            if (!((p_.r5b[7] >> i) & 1) && p_.p5b[i] < 8) s += kNivel5b[p_.r5b[8 + i] & 15];
        }
        p_.valor = (float)s * (15.0f / 5000.0f);
    }
    return p_.valor;
}

float SomExtra::vrc7() {
    if (++p_.quadro == 36) {  // 3,58 MHz / 72
        p_.quadro = 0;
        ymfm::ds1001::output_data o;
        opll_->ym.generate(&o);
        p_.valor = (float)(o.data[0] + o.data[1]) * (1.0f / 11000.0f);
    }
    return p_.mudo ? 0.0f : p_.valor;
}

float SomExtra::passo() {
    switch (chip_) {
        case Chip::Vrc6: return vrc6();
        case Chip::Vrc7: return vrc7();
        case Chip::Mmc5: return mmc5();
        case Chip::N163: return n163();
        case Chip::S5b: return s5b();
        default: return 0;
    }
}

void SomExtra::estado(Serial& s) {
    if (chip_ == Chip::Nenhum) return;
    s.campo(p_);
    if (chip_ != Chip::Vrc7) return;
    std::vector<uint8_t> v;
    ymfm::ymfm_saved_state grava(v, true);
    opll_->ym.save_restore(grava);  // também dá o tamanho, na leitura
    s.vetor(v);
    if (!s.salvando() && s.ok()) {
        ymfm::ymfm_saved_state le(v, false);
        opll_->ym.save_restore(le);
        opll_->ym.invalidate_caches();
    }
}

}  // namespace rhemu::nes
