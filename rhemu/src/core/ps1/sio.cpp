#include "sio.hpp"

#include <algorithm>
#include <cstring>

namespace rhemu::ps1 {

void Sio::reiniciar() {
    std::memset(static_cast<void*>(&e), 0, sizeof e);
    e.tx_livre = true;
    for (Pad& p : e.pad) {
        p.analogico = com_analogico && !digital;
        p.estado = 0x5A;
        std::memset(p.vibra, 0xFF, sizeof p.vibra);
    }
    e.cartao.marca = 0x08;
    std::memset(motor, 0, sizeof motor);
}

// Cartão formatado e vazio: cabeçalho, 15 blocos livres e a lista de setores ruins.
void Sio::formatar() {
    std::memset(mem, 0xFF, sizeof mem);
    for (int q = 0; q < 64; q++) {
        uint8_t* p = mem + q * 128;
        if (q >= 36 && q != 63) continue;
        std::memset(p, 0, 128);
        if (q == 0 || q == 63) p[0] = 'M', p[1] = 'C', p[127] = 0x0E;
        else if (q <= 15) p[0] = 0xA0, p[8] = p[9] = 0xFF, p[127] = 0xA0;
        else p[0] = p[1] = p[2] = p[3] = p[8] = p[9] = 0xFF;
    }
}

void Sio::conferir_irq() {
    const bool tx = (e.ctl & 0x400) && e.tx_livre, rx = (e.ctl & 0x800) && e.rx_n >= 1u << (e.ctl >> 8 & 3);
    if (tx || rx || ((e.ctl & 0x1000) && e.ack)) e.irq = true;
    irq_.linha(IrqSio, e.irq);
}

void Sio::comecar(uint64_t t) {
    if (e.fim || !e.tx_espera || !(e.ctl & 1)) return;
    e.tx_espera = false;
    static const uint8_t fator[4] = {1, 1, 16, 64};
    const uint32_t bits = 5 + (e.modo >> 2 & 3) + (e.modo >> 4 & 1);
    e.fim = t + std::max<uint32_t>(1, (uint32_t)e.baud * fator[e.modo & 3]) * bits;
    e.chegando = 0xFF;
    e.ack_atraso = 0;
    if (e.ctl & 2) {
        const int n = e.ctl >> 13 & 1;
        uint32_t a = 0, b = 0;
        const bool cartao_livre = n || !e.cartao.ativo;
        if (cartao_livre) e.chegando &= pad(n, e.tx, a);
        if (!n && !e.pad[0].ativo) e.chegando &= cartao(e.tx, b);
        e.ack_atraso = std::max(a, b);
    }
    e.tx_livre = true;
}

uint64_t Sio::proximo() const {
    uint64_t p = ~0ull;
    for (uint64_t x : {e.fim, e.ack_em, e.ack_fim})
        if (x) p = std::min(p, x);
    return p;
}

void Sio::andar(uint64_t t) {
    for (;;) {
        const uint64_t p = proximo();
        if (p > t) break;
        e.t = p;
        if (e.ack_fim == p) e.ack_fim = 0, e.ack = false;
        if (e.fim == p) {
            e.fim = 0;
            if (e.ctl & 6) {
                if (e.rx_n == 8) std::memmove(e.rx, e.rx + 1, 7), e.rx_n = 7;
                e.rx[e.rx_n++] = e.chegando;
                e.ctl &= (uint16_t)~4;
            }
            if (e.ack_atraso) e.ack_em = p + e.ack_atraso;
            comecar(p);
        }
        if (e.ack_em == p) {
            e.ack_em = 0;
            e.ack = true;
            e.ack_fim = p + 68;
        }
        conferir_irq();
    }
    e.t = std::max(e.t, t);
}

void Sio::soltar() {
    for (Pad& p : e.pad) p.ativo = false, p.passo = 0, p.n = 0;
    e.cartao.ativo = false;
}

uint32_t Sio::ler(uint32_t reg, uint64_t t) {
    andar(t);
    switch (reg & 0x1E) {
        case 0x00: {
            const uint8_t v = e.rx_n ? e.rx[0] : 0xFF;
            if (e.rx_n) std::memmove(e.rx, e.rx + 1, 7), e.rx_n--;
            return v;
        }
        case 0x04: return e.tx_livre | (e.rx_n > 0) << 1 | (!e.fim && !e.tx_espera) << 2 | e.ack << 7 | e.irq << 9;
        case 0x08: return e.modo;
        case 0x0A: return e.ctl;
        case 0x0E: return e.baud;
        case 0x14: return 5;  // porta serial (sem cabo): livre
        case 0x18: case 0x1A: case 0x1C: case 0x1E: return e.sio1[(reg & 6) >> 1];
        default: return 0;
    }
}

void Sio::escrever(uint32_t reg, uint16_t v, uint64_t t) {
    andar(t);
    switch (reg & 0x1E) {
        case 0x00:
            e.tx = (uint8_t)v;
            e.tx_espera = true;
            e.tx_livre = false;
            comecar(t);
            break;
        case 0x08: e.modo = v & 0x13F; break;
        case 0x0A: {
            const uint16_t antes = e.ctl;
            e.ctl = v & 0x3F2F;
            if (v & 0x50) e.irq = false, irq_.baixar(IrqSio);
            if (v & 0x40) {
                e.ctl = e.modo = e.baud = 0;
                e.rx_n = 0;
                e.tx_espera = e.ack = false;
                e.tx_livre = true;
                e.fim = e.ack_em = e.ack_fim = 0;
            }
            if (!(e.ctl & 2) || ((antes ^ e.ctl) & 0x2000)) soltar();
            comecar(t);
            break;
        }
        case 0x0E: e.baud = v; break;
        case 0x18: case 0x1A: case 0x1C: case 0x1E: e.sio1[(reg & 6) >> 1] = v; break;
        default: break;
    }
    conferir_irq();
}

// ---------------------------------------------------------------- DualShock

uint8_t Sio::pad(int n, uint8_t v, uint32_t& ack) {
    Pad& p = e.pad[n];
    if (!p.ativo) {
        if (v != 0x01) return 0xFF;
        p.ativo = true;
        p.passo = 1;
        ack = 338;
        return 0xFF;
    }
    if (p.passo == 1) {
        p.cmd = v;
        const bool sempre = v == 0x42 || (v == 0x43 && !digital);
        if (!sempre && !(p.config && v >= 0x40 && v <= 0x4F)) {
            p.ativo = false;
            return 0xFF;
        }
        const uint8_t id = p.config ? 0xF3 : p.analogico ? 0x73 : 0x41;
        std::memset(p.resp, 0, sizeof p.resp);
        p.resp[0] = p.estado;
        p.n = 7;
        if (v == 0x42 || (v == 0x43 && !p.config)) {
            uint16_t b = controle[n].botoes;
            if (!p.analogico && !p.config) b &= (uint16_t)~6;  // L3 e R3 só existem no analógico
            p.resp[1] = (uint8_t)~b;
            p.resp[2] = (uint8_t)(~b >> 8);
            std::memcpy(p.resp + 3, controle[n].eixo, 4);
            if (!p.analogico && !p.config) p.n = 3;
        } else if (v == 0x45) {
            static const uint8_t r[6] = {1, 2, 0, 2, 1, 0};
            std::memcpy(p.resp + 1, r, 6);
            p.resp[3] = p.analogico;
        } else if (v == 0x47) {
            p.resp[3] = 2, p.resp[5] = 1;
        } else if (v == 0x48) {
            p.resp[5] = 1;
        } else if (v == 0x4D) {
            std::memcpy(p.resp + 1, p.vibra, 6);
        }
        p.passo = 2;
        ack = 338;
        return id;
    }
    const int k = p.passo - 2;  // 0 = 0x5A; 1.. = dados
    const uint8_t r = p.resp[k];
    if (k == 1) {
        if (p.cmd == 0x43 && v <= 1) p.config = v, p.estado = 0x5A;
        if (p.cmd == 0x44 && v <= 1) p.analogico = v;
        if (p.cmd == 0x46 && v <= 1) {
            static const uint8_t a[2][4] = {{1, 2, 0, 10}, {1, 1, 1, 20}};
            std::memcpy(p.resp + 3, a[v], 4);
        }
        if (p.cmd == 0x4C) p.resp[4] = v == 0 ? 4 : v == 1 ? 7 : 0;
    }
    if (k == 2 && p.cmd == 0x44) p.preso = (v & 3) == 3;
    if (k >= 1 && p.cmd == 0x4D) p.vibra[k - 1] = v;
    // Prompt 4 (D-504): os motores. Depois do 0x4D, cada byte vai para o motor que o jogo escolheu (0 = o pequeno, pelo bit 0;
    // 1 = o grande, de 0 a 255), como no DuckStation. Sem o 0x4D (jogo antigo), o pequeno e o grande juntos quando o byte 1 é
    // 0x4X e o 2 tem o bit 0.
    if (k >= 1 && k <= 6 && p.cmd == 0x42) {
        bool configurado = false;
        for (const uint8_t x : p.vibra) configurado |= x != 0xFF;
        if (configurado) {
            if (p.vibra[k - 1] == 0) motor[n][0] = v & 1;
            else if (p.vibra[k - 1] == 1) motor[n][1] = v;
        } else if (k == 1) {
            byte1_[n] = v;   // guarda o byte 1 até chegar o 2
        } else if (k == 2) {
            const bool liga = (byte1_[n] & 0xC0) == 0x40 && (v & 1);
            motor[n][0] = liga, motor[n][1] = liga ? 255 : 0;
        }
    }
    p.passo++;
    if (k + 1 >= p.n) {
        p.ativo = false;
        p.passo = 0;
    } else {
        ack = 338;
    }
    return r;
}

// ---------------------------------------------------------------- cartão de memória

uint8_t Sio::cartao(uint8_t v, uint32_t& ack) {
    Cartao& c = e.cartao;
    if (!c.ativo) {
        if (v != 0x81) return 0xFF;
        c.ativo = true;
        c.passo = 1;
        ack = 406;
        return 0xFF;
    }
    auto acabou = [&](uint8_t r) {
        c.ativo = false;
        return r;
    };
    const uint16_t p = c.passo++;
    ack = 406;
    if (p == 1) {
        const uint8_t m = c.marca;
        c.marca &= (uint8_t)~4;
        c.cmd = v;
        if (v != 'R' && v != 'W') ack = 0, c.ativo = false;
        return m;
    }
    if (p == 2) return 0x5A;
    if (p == 3) return 0x5D;
    if (p == 4) {
        c.setor = (uint16_t)(v << 8);
        return 0;
    }
    if (p == 5) {
        c.setor |= v;
        c.soma = (uint8_t)(c.setor >> 8 ^ c.setor);
        if (c.cmd == 'W') {
            c.resposta = 'G';
            if (c.setor >= 1024) c.marca |= 4, c.resposta = 0xFF;
        } else if (c.setor >= 1024) {
            c.setor = 0xFFFF;
        }
        return 0;
    }
    if (c.cmd == 'R') {
        if (p == 6) return 0x5C;
        if (p == 7) {
            ack = 406 + 31000;  // procurando o setor
            return 0x5D;
        }
        if (p == 8) return (uint8_t)(c.setor >> 8);
        if (p == 9) {
            if (c.setor == 0xFFFF) ack = 0, c.ativo = false;
            return (uint8_t)c.setor;
        }
        if (p < 138) {
            const uint8_t d = mem[c.setor * 128 + p - 10];
            c.soma ^= d;
            return d;
        }
        if (p == 138) return c.soma;
        ack = 0;
        return acabou('G');
    }
    if (p < 134) {
        if (c.setor < 1024) mem[c.setor * 128 + p - 6] = v;
        c.soma ^= v;
        return 0;
    }
    if (p == 134) {
        if (c.soma != v) c.marca |= 4, c.resposta = 'N';
        return 0;
    }
    if (p == 135) return 0x5C;
    if (p == 136) return 0x5D;
    c.marca &= (uint8_t)~8;
    ack = 0;
    return acabou(c.resposta);
}

}  // namespace rhemu::ps1
