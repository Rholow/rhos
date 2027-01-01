// RH-Emu — SIO2 do PlayStation 2 (D-436).
#include "sio2.hpp"

#include <algorithm>
#include <cstring>

namespace rhemu::ps2 {
void Sio2::reiniciar() {
    const auto c = std::move(controle);
    *this = {};
    controle = c;
    volta_[0] = 0x1D100, volta_[1] = 0xF;
}
uint32_t Sio2::ler(uint32_t r) {
    if (r < 0x40) return fila_[r >> 2];
    if (r < 0x60) return porta_[(r - 0x40) >> 2];
    switch (r & ~3u) {
        case 0x64: return le_ < sai_.size() ? sai_[le_++] : 0xFF;
        case 0x68: return ctrl_;
        case 0x6C: case 0x70: case 0x74: return volta_[(r - 0x6C) >> 2];
        case 0x78: case 0x7C: return livre_[(r - 0x78) >> 2];
        case 0x80: return pede_;
        default: return 0;
    }
}
bool Sio2::escrever(uint32_t r, uint32_t v) {
    if (r < 0x40) { fila_[r >> 2] = v; return false; }
    if (r < 0x60) { porta_[(r - 0x40) >> 2] = v; return false; }
    switch (r & ~3u) {
        case 0x60: entra_.push_back((uint8_t)v); return false;
        case 0x68:
            ctrl_ = v & ~1u;
            if (!(v & 1) && (v & 0xC)) entra_.clear(), sai_.clear(), bloco_ = le_ = 0, feito_ = false;   // esvazia as duas filas
            if (!(v & 1)) return false;
            transferir();
            pede_ |= 1;
            return true;
        case 0x78: case 0x7C: livre_[(r - 0x78) >> 2] = v; return false;
        case 0x80: pede_ &= ~v; return false;
        default: return false;
    }
}
void Sio2::receber(const uint8_t* p, uint32_t bloco, uint32_t n) { bloco_ = bloco, entra_.insert(entra_.end(), p, p + n); }
bool Sio2::entregar(uint8_t* p, uint32_t n) {
    if (!feito_) return false;
    for (uint32_t k = 0; k < n; k++) p[k] = le_ < sai_.size() ? sai_[le_++] : 0;
    return true;
}
// A fila diz a porta e o tamanho de cada pedido; pelo DMA cada um começa num bloco novo, e a resposta também.
void Sio2::transferir() {
    volta_[0] = 0, sai_.clear(), le_ = 0, feito_ = true;
    uint32_t de = 0, portas = 0;
    for (const uint32_t c : fila_) {
        const uint32_t n = c >> 8 & 0x1FF;
        if (!n) break;
        std::vector<uint8_t> e(n);
        for (uint32_t k = 0; k < n && de + k < entra_.size(); k++) e[k] = entra_[de + k];
        std::vector<uint8_t> s = dispositivo((int)(c & 1), e.data(), n);
        s.resize(std::max(n, std::min(c >> 18 & 0x1FF, 0x100u)), 0xFF);
        if (bloco_) s.resize((s.size() + bloco_ - 1) / bloco_ * bloco_, 0);
        sai_.insert(sai_.end(), s.begin(), s.end());
        de += bloco_ ? (n + bloco_ - 1) / bloco_ * bloco_ : n;
        if (e[0] == 0x01 || e[0] == 0x21) {
            portas++;
            if (e[0] == 0x21) volta_[0] |= 0x1D000;                                        // sem multitap
            else volta_[0] |= controle && controle((int)(c & 1)).ligado ? 0x1000 : c & 1 ? 0x2D000 : 0x1D000;
        } else {
            volta_[0] |= 0x1D000, portas = std::max(portas, 1u);                             // cartão e infravermelho: ninguém
        }
    }
    volta_[0] |= portas > 1 ? 0x200 : 0x100;
    entra_.clear();
}
std::vector<uint8_t> Sio2::dispositivo(int porta, const uint8_t* e, uint32_t n) {
    std::vector<uint8_t> s(n, 0xFF);
    if (e[0] != 0x01 || !controle) return s;
    const Lido l = controle(porta);
    if (!l.ligado) return s;
    for (uint32_t k = 1; k < n; k++) s[k] = pad(porta, k, e[k], l);
    return s;
}
uint8_t Sio2::pad(int porta, uint32_t k, uint8_t c, const Lido& l) {
    Pad& p = pad_[porta];
    if (k == 1) { p.cmd = c; return p.config ? 0xF3 : p.modo; }
    if (k == 2) return 0x5A;
    const bool conf = p.config;
    switch (p.cmd) {
        case 0x40: return k == 5 ? 2 : k == 8 ? 0x5A : 0;
        case 0x41: return p.modo == 0x41 ? 0 : k < 5 ? 0xFF : k == 5 ? 3 : k == 8 ? 0x5A : 0;
        case 0x42:
            // Prompt 4 (D-504): os bytes 3 e 4 do pedido são os motores, pelo que o 0x4D escolheu (0 = o pequeno, 1 = o grande).
            if (k == 3 || k == 4) {
                if (p.motor[k - 3] == 0) motor[porta][0] = c & 1;
                else if (p.motor[k - 3] == 1) motor[porta][1] = c;
            }
            return k < 5 ? l.d[k - 3] : p.modo == 0x41 && !conf ? 0xFF : k < 21 ? l.d[k - 3] : 0;
        case 0x43: {
            const uint8_t v = conf || k > 20 ? 0 : k < 5 || p.modo != 0x41 ? l.d[k - 3] : 0xFF;
            if (k == 3) p.config = c != 0;
            return v;
        }
        case 0x44:
            if (k == 3) p.luz = c != 0, p.modo = c ? 0x73 : 0x41;
            return 0;
        case 0x45: { const uint8_t v[6] = {3, 2, (uint8_t)p.luz, 2, 1, 0}; return k < 9 ? v[k - 3] : 0; }
        case 0x46: {
            if (k == 3) p.etapa = c != 0;
            const uint8_t v[2][6] = {{0, 0, 1, 2, 0, 0x0A}, {0, 0, 1, 1, 1, 0x14}};
            return k < 9 ? v[p.etapa][k - 3] : 0;
        }
        case 0x47: return k == 5 ? 2 : k == 7 ? 1 : 0;
        case 0x4C: if (k == 3) p.etapa = c != 0; return k == 6 ? p.etapa ? 7 : 4 : 0;
        case 0x4D: if (k > 4) return 0xFF; std::swap(c, p.motor[k - 3]); return c;
        case 0x4F:
            if (k == 3) p.resposta = c;
            else if (k == 4) p.resposta |= (uint32_t)c << 8;
            else if (k == 5) p.resposta |= (uint32_t)c << 16, p.modo = p.resposta == 0x3FFFF ? 0x79 : p.resposta == 0x3F ? 0x73 : 0x41, p.luz = p.modo != 0x41;
            return k == 8 ? 0x5A : 0;
        default: return 0;
    }
}
void Sio2::estado(Arq& a) { a.vs(ctrl_, fila_, porta_, volta_, livre_, pede_, entra_, sai_, bloco_, le_, feito_, pad_); }
}  // namespace rhemu::ps2
