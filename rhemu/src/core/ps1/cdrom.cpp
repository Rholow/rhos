#include "cdrom.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace rhemu::ps1 {

namespace {
constexpr int32_t kCpu = 33868800;
enum { ErroValor = 0x10, ErroContagem = 0x20, ErroComando = 0x40, ErroAinda = 0x80, ErroBusca = 0x04 };
enum Modo : uint8_t { ModoCdda = 1, ModoPausa = 2, ModoRelata = 4, ModoFiltro = 8, ModoInteiro = 0x20, ModoXa = 0x40, ModoRapido = 0x80 };
bool bcd_ok(uint8_t v) { return (v & 15) < 10 && (v >> 4) < 10; }
}  // namespace

void Cdrom::reiniciar() {
    std::memset(static_cast<void*>(&e), 0, sizeof e);
    e.motor = disco.tem();
    e.aberto = !disco.tem();
    e.vol[0] = e.vol[3] = e.vol_novo[0] = e.vol_novo[3] = 0x80;
    e.modo = ModoInteiro;
    xa_zerar();
}

// A tampa (D-387). Aberta, o disco para e o que estava em curso acaba no erro 8; o jogo vê o bit 4 do estado até perguntar por ele com a
// tampa já fechada, como no console.
void Cdrom::abrir_tampa() {
    const bool ocupado = e.lendo || e.tocando || e.buscando || e.busca != SemBusca || e.segunda;
    disco.fechar();
    parar_busca();
    e.lendo = e.tocando = e.segunda = e.motor = e.cab_valido = false;
    e.atraso_cab = 0;
    e.adiada[1].tipo = e.adiada[2].tipo = 0;
    e.aberto = true;
    if (ocupado) falha(8);
}
void Cdrom::fechar_tampa() {
    e.motor = disco.tem();
    e.lba = e.pedido = 0, e.pedido_novo = false;
}

// ---------------------------------------------------------------- tempo

uint32_t Cdrom::passo_max() const {
    uint32_t p = ~0u;
    auto em = [&](int32_t c) { p = std::min(p, (uint32_t)std::max(1, c)); };
    if (e.conta_adiada > 0) em(e.conta_adiada);
    if (e.cmd_andando) em(e.conta_cmd);
    if (e.segunda) em(e.conta2);
    if (e.lendo || e.buscando || e.espera_busca || e.atraso_cab) em(periodo() - e.conta_setor);
    if (e.tocando) em(e.conta_rel);
    return p;
}

uint64_t Cdrom::proximo() const {
    const uint32_t p = passo_max();
    return p == ~0u ? ~0ull : e.t + p;
}

void Cdrom::andar(uint64_t t) {
    while (e.t < t) {
        const uint32_t c = (uint32_t)std::min<uint64_t>({t - e.t, passo_max(), 451584});
        e.t += c;
        passo(c);
    }
}

void Cdrom::passo(uint32_t ciclos) {
    const int32_t c = (int32_t)ciclos;
    if (e.conta_adiada > 0) e.conta_adiada = std::max(0, e.conta_adiada - c);
    soltar_adiadas();
    e.conta_setor += c;
    if (e.conta_setor >= periodo()) {
        e.conta_setor -= periodo();
        if (e.conta_setor >= periodo()) e.conta_setor = 0;  // a velocidade mudou no meio
        setor();
    }
    if (e.cmd_andando && !e.irq && !e.adiada[0].tipo && !e.adiada[1].tipo && !e.adiada[2].tipo) {
        e.conta_cmd -= c;
        if (e.conta_cmd <= 0) {
            e.conta_cmd = 0;
            e.cmd_andando = false;
            executar();
        }
    }
    if (e.segunda) {
        e.conta2 -= c;
        if (e.conta2 <= 0) {
            e.segunda = false;
            segunda_resposta();
        }
    }
    if (e.tocando) {
        e.conta_rel -= c;
        if (e.conta_rel <= 0) relatorio();
    }
}

// Com o modo de relatório, a faixa que toca avisa a posição: setores 0, 20, 40 e 60 o tempo do disco; 10, 30, 50 e
// 70 o tempo da faixa.
void Cdrom::relatorio() {
    e.conta_rel += kCpu / 75;
    const int32_t pico = std::min(e.pico, 0x7FFF);
    e.pico = 0;
    uint8_t q[10];
    disco.sub_q(e.lba, q);
    if (!(e.modo & ModoRelata) || (q[9] & 15)) return;
    const bool rel = q[9] & 16;
    const uint8_t* m = rel ? q + 3 : q + 7;
    responder(1, {status(), q[1], q[2], m[0], m[1] | (rel ? 0x80 : 0), m[2], pico & 255, pico >> 8 | (rel ? 0x80 : 0)});
}

// ---------------------------------------------------------------- respostas e interrupção

uint8_t Cdrom::status() const {
    return (uint8_t)(e.erro | e.motor << 1 | e.erro_busca << 2 | e.erro_id << 3 | e.aberto << 4 |
                     (e.lendo && !e.tocando) << 5 | (e.buscando && !e.espera_busca) << 6 | e.tocando << 7);
}

void Cdrom::linha_irq() { irq_.linha(IrqCd, (e.irq & e.irq_liga & 7) != 0); }

void Cdrom::entregar(const Resposta& r) {
    std::memset(e.resp, 0, sizeof e.resp);
    std::memcpy(e.resp, r.d, r.n);
    e.resp_lidos = 0;
    e.resp_n = r.n;
    e.irq = r.tipo;
    linha_irq();
}

void Cdrom::responder(const Resposta& r) {
    if (e.irq) {
        Resposta& a = e.adiada[r.tipo == 1 ? 2 : r.tipo == 2 ? 1 : 0];
        if (r.tipo != 1 || !a.tipo) a = r;
        return;
    }
    entregar(r);
}

void Cdrom::responder(uint8_t tipo, std::initializer_list<int> d) {
    Resposta r{};
    r.tipo = tipo;
    for (int v : d) r.d[r.n++] = (uint8_t)v;
    responder(r);
}

void Cdrom::soltar_adiadas() {
    if (e.irq || e.conta_adiada > 0) return;
    for (Resposta& a : e.adiada)
        if (a.tipo) {
            const Resposta r = a;
            a.tipo = 0;
            entregar(r);
            return;
        }
}

void Cdrom::ok() {
    e.erro = e.erro_busca = false;
    responder(3, {status()});
}

void Cdrom::falha(uint8_t cod) {
    e.erro = true;
    responder(5, {status(), cod});
}

// ---------------------------------------------------------------- unidade

uint32_t Cdrom::distancia() const {
    const double a = e.lba, b = e.pedido;
    const double r = std::abs(std::sqrt(std::max(0.0, b + 150.0)) - std::sqrt(std::max(0.0, a + 150.0)));
    const double t = 0.5 * (3.0 + r * 0.20 + std::sqrt(r) * 2.5 + std::abs(a - b) / 60000.0);
    return (uint32_t)std::clamp(t, 1.0, 150.0) << (e.modo >> 7);
}

void Cdrom::parar_busca() {
    e.em_espera = false;
    e.buscando = e.espera_busca = 0;
    e.busca = SemBusca;
    e.primeiro = false;
    e.depois = DepoisNada;
    e.tentativas = 0;
}

void Cdrom::comecar_busca(Busca b, Depois d) {
    e.lendo = e.tocando = false;
    e.busca = b;
    e.primeiro = d != DepoisNada;
    e.depois = d;
    e.tentativas = 0;
    e.buscando = distancia();
    e.espera_busca = std::max<uint32_t>(e.espera_busca, 3u << (e.modo >> 7));
    e.pedido_novo = false;
}

void Cdrom::sub_q() {
    uint8_t q[10];
    disco.sub_q(e.lba + (e.lendo && !e.buscando && !e.espera_busca ? 2 : 0), q);
    if (e.lendo && e.tocando && (e.modo & ModoPausa) && !e.buscando && !e.espera_busca && e.q[1] && e.q[1] != q[1]) {
        e.lendo = e.tocando = false;
        e.adiada[2].tipo = 0;
        responder(4, {status()});
        return;
    }
    std::memcpy(e.q, q, 10);
}

void Cdrom::fim_da_busca() {
    if (e.busca == BuscaL) {
        e.lba = e.pedido;
        sub_q();
    }
    if (e.busca == SemBusca) return;
    const int32_t alvo = e.pedido;
    const bool fora = alvo < -150 || alvo > disco.fim() + 6750;
    const Disco::Faixa* f = fora ? nullptr : disco.faixa_em(alvo);
    const bool dados = !fora && (!f || !f->audio);
    if (e.busca == BuscaP ? !fora : dados) {
        if (e.busca == BuscaL && dados) {
            e.atraso_cab = e.depois == DepoisNada ? (uint8_t)((e.conta_setor >> 4 ^ alvo) & 3) : 0;
            disco.ler(std::max(e.lba - e.atraso_cab, -150), e.setor);
            e.cab_valido = true;
        }
        if (e.depois == DepoisToca) {
            e.lba = e.pedido;
            sub_q();
        }
        e.tocando = false;
        if (e.depois == DepoisLe) e.lendo = true;
        if (e.depois == DepoisToca) {
            e.lendo = e.tocando = true;
            e.direcao = 0;
        }
        if (e.depois == DepoisNada) responder(2, {status()});
        e.depois = DepoisNada;
        e.busca = SemBusca;
        return;
    }
    if (++e.tentativas > (fora ? 1 : 300)) {
        e.erro_busca = true;
        e.lendo = e.tocando = false;
        e.buscando = e.espera_busca = 0;
        responder(5, {status(), fora ? ErroValor : ErroBusca});
        e.depois = DepoisNada;
        e.busca = SemBusca;
        e.em_espera = false;
        return;
    }
    e.buscando = 1u << (e.modo >> 7);
}

void Cdrom::setor() {
    if (!disco.tem()) return;
    if (e.buscando || e.lendo) e.motor = true;
    if (e.espera_busca) {
        e.espera_busca--;
        return;
    }
    if (e.buscando || e.lendo) sub_q();
    if (e.buscando) {
        e.cab_valido = false;
        e.atraso_cab = 0;
        if (--e.buscando) {
            const int32_t d = e.pedido - e.lba - 25, r = (int32_t)e.buscando;  // chega um pouco antes
            if (d > 0) e.lba += std::min((d + r - 1) / r, d);
            else if (d < 0) e.lba += std::max((d - r + 1) / r, d);
            return;
        }
        fim_da_busca();
        return;
    }
    if (e.lendo) {
        ler_setor();
    } else if (e.atraso_cab) {
        e.atraso_cab--;
        disco.ler(std::max(e.lba - e.atraso_cab, -150), e.setor);
    }
}

void Cdrom::ler_setor() {
    if (e.tocando && e.lba >= disco.fim()) {
        e.lendo = e.tocando = false;
        e.adiada[2].tipo = 0;
        responder(4, {status()});
        return;
    }
    e.atraso_cab = 0;
    const Disco::Faixa* f = disco.faixa_em(e.lba);
    const bool audio = f && f->audio;
    disco.ler(e.lba++, e.setor);
    e.primeiro = false;
    e.lidos++;
    e.cab_valido = !e.tocando;
    if (e.tocando) {
        if (audio) {
            for (int k = 0; k < 588; k++) {
                const uint8_t* p = &e.setor[k * 4];
                const int16_t l = (int16_t)(p[0] | p[1] << 8), r = (int16_t)(p[2] | p[3] << 8);
                e.pico = std::max({e.pico, std::abs((int32_t)l), std::abs((int32_t)r)});
                e.cdda.por(l, r);
            }
        }
        if (e.direcao > 0 && f) e.lba = std::min(f->fim, e.lba + 10);
        if (e.direcao < 0 && f) e.lba = std::max(f->musica, e.lba - 10);
        return;
    }
    if (e.setor[15] == 2) {
        const bool xa = (e.setor[18] & 0x44) == 0x44;
        if (xa && (e.modo & ModoFiltro) && (e.setor[16] != e.filtro_arq || e.setor[17] != e.filtro_canal)) return;
        if (xa && (e.modo & ModoXa)) return xa_setor();
        if (xa && (e.modo & ModoFiltro)) return;
    }
    // O que sobrou do setor anterior se perde.
    e.carregado = e.pede_dados;
    e.dados_p = 0;
    e.dados_n = e.modo & ModoInteiro ? 2340 : 2048;
    std::memcpy(e.dados, e.setor + (e.modo & ModoInteiro ? 12 : 24), e.dados_n);
    responder(1, {status()});
}

// ---------------------------------------------------------------- registradores

uint8_t Cdrom::dado() {
    const uint8_t v = e.dados_p < e.dados_n ? e.dados[e.dados_p++] : 0;
    if (e.dados_p >= e.dados_n) e.pede_dados = e.carregado = false;
    return v;
}

uint32_t Cdrom::dma_ler() {
    uint32_t v = 0;
    for (int k = 0; k < 4; k++) v |= (uint32_t)dado() << (8 * k);
    return v;
}

uint8_t Cdrom::ler(uint32_t reg, uint64_t t) {
    andar(t);
    switch (reg & 3) {
        case 0:
            return (uint8_t)(e.indice | (e.xa.n != 0) << 2 | e.param.vazia() << 3 | !e.param.cheia() << 4 |
                             ((e.resp_lidos & 15) != (e.resp_n & 15)) << 5 | pode_dma() << 6 | e.cmd_andando << 7);
        case 1: {
            const uint8_t v = e.resp[e.resp_lidos++ & 15];
            if (e.resp_lidos >= e.resp_n) soltar_adiadas();
            return v;
        }
        case 2: return dado();
        default: return (uint8_t)(0xE0 | (e.indice & 1 ? e.irq : e.irq_liga));
    }
}

void Cdrom::escrever(uint32_t reg, uint8_t v, uint64_t t) {
    andar(t);
    switch ((reg & 3) << 2 | (reg & 3 ? e.indice : 0)) {
        case 0: e.indice = v & 3; break;
        case 4:
            if (!e.cmd_andando) {
                e.cmd_andando = true;
                e.conta_cmd = 40000;
            }
            e.cmd = v;
            e.erro = false;
            break;
        case 7: e.vol_novo[3] = v; break;
        case 8: e.param.por(v); break;
        case 9:
            e.irq_liga = v & 31;
            linha_irq();
            break;
        case 10: e.vol_novo[0] = v; break;
        case 11: e.vol_novo[2] = v; break;
        case 12: e.pede_dados = e.carregado = v >> 7; break;
        case 13: {
            const uint8_t antes = e.irq;
            e.irq &= (uint8_t)~(v & 7);
            if (v & 0x40) e.param.limpar();
            linha_irq();
            if (antes && !e.irq && (e.adiada[0].tipo || e.adiada[1].tipo || e.adiada[2].tipo)) e.conta_adiada = 20000;
            soltar_adiadas();
            break;
        }
        case 14: e.vol_novo[1] = v; break;
        case 15:
            e.mudo_xa = v & 1;
            if (v & 0x20) std::memcpy(e.vol, e.vol_novo, 4);
            break;
        default: break;
    }
}

// ---------------------------------------------------------------- comandos

void Cdrom::ler_n() {
    ok();
    if (!e.pedido_novo && ((!e.tocando && e.lendo) || e.depois == DepoisLe)) return;
    if (!e.pedido_novo && !e.buscando && (!e.em_espera || e.lendo)) {
        e.pedido = e.lba;
        if (!e.lendo && e.lidos && e.lba >= 2) e.pedido = e.lba - 2;
    }
    xa_zerar();
    e.lidos = 0;
    comecar_busca(BuscaL, DepoisLe);
    if (!e.motor) e.espera_busca = std::max<uint32_t>(e.espera_busca, 165u << (e.modo >> 7));
}

void Cdrom::teste() {
    if (e.param.vazia()) return falha(ErroContagem);
    const uint8_t s = e.param.tirar();
    auto texto = [&](const char* t) {
        Resposta r{};
        r.tipo = 3;
        while (*t && r.n < 16) r.d[r.n++] = (uint8_t)*t++;
        e.erro = e.erro_busca = false;
        responder(r);
    };
    if (s == 0x04) return ok();
    if (s == 0x05) return responder(3, {0, 0});
    if (!e.param.vazia()) return falha(ErroContagem);
    switch (s) {
        case 0x00: e.motor = true; return ok();
        case 0x20: return responder(3, {0x95, 0x05, 0x16, 0xC1});
        case 0x21: return responder(3, {(e.aberto ? 2 : 0) | (e.motor ? 0 : 1)});
        case 0x22: return texto(regiao_bios == 'I' ? "for Japan" : regiao_bios == 'E' ? "for Europe" : "for U/C");
        case 0x23: return texto("CXD2545Q");
        case 0x24: return texto("CXD2510Q");
        case 0x25: return texto("CXD1815Q");
        default: return falha(ErroValor);
    }
}

void Cdrom::executar() {
    const uint8_t c = e.cmd;
    auto depois = [&](int32_t conta) {
        e.cmd2 = c;
        e.conta2 = conta;
        e.segunda = true;
    };
    const uint16_t np = e.param.n;
    // Comandos sem parâmetro recusam parâmetro.
    const bool sem = c == 0x01 || c == 0x0A || c == 0x10 || c == 0x13 || c == 0x15 || c == 0x16 || c == 0x1A || c == 0x1C;
    const bool um = c == 0x0E || c == 0x12 || c == 0x14;
    if ((sem && np) || (um && np != 1) || (c == 0x02 && np != 3) || (c == 0x03 && np > 1)) {
        falha(ErroContagem);
        e.param.limpar();
        return;
    }
    if (!disco.tem() && (c == 0x03 || c == 0x06 || c == 0x15 || c == 0x16 || c == 0x1B)) {   // sem disco, não há o que ler nem procurar
        falha(ErroAinda);
        e.param.limpar();
        return;
    }
    switch (c) {
        case 0x01:
            ok();
            e.aberto = !disco.tem();
            break;
        case 0x02: {
            uint8_t p[3];
            for (uint8_t& x : p) x = e.param.tirar();
            const int m = de_bcd(p[0]), s = de_bcd(p[1]), q = de_bcd(p[2]);
            if (!bcd_ok(p[0]) || !bcd_ok(p[1]) || !bcd_ok(p[2]) || s > 59 || q > 74) {
                falha(ErroValor);
                break;
            }
            ok();
            const int32_t alvo = (m * 60 + s) * 75 + q - 150;
            const bool indo = (e.buscando && e.depois == DepoisLe) || (e.lendo && !e.tocando && e.primeiro);
            if (indo && alvo == e.pedido) break;
            e.pedido = alvo;
            e.pedido_novo = true;
            break;
        }
        case 0x03: {
            const uint8_t n = np ? e.param.tirar() : 0;
            const int32_t rel = 60 * (kCpu / 75 >> (e.modo >> 7));
            if (n) {
                const Disco::Faixa* f = disco.faixa(de_bcd(n));
                if (!f) {
                    falha(ErroValor);
                    break;
                }
                e.pedido = f->musica;
            }
            if (n || e.pedido_novo) {
                e.conta_rel = rel;
                comecar_busca(BuscaP, DepoisToca);
                ok();
                break;
            }
            const bool lia = e.lendo;
            if (!lia) ok();
            if (!e.lendo || !e.tocando) e.primeiro = true;
            e.lendo = e.tocando = true;
            e.direcao = 0;
            e.conta_rel = rel;
            if (lia) ok();
            break;
        }
        case 0x04: case 0x05:
            if (!e.tocando) {
                falha(ErroAinda);
                break;
            }
            e.direcao = c == 0x04 ? 1 : -1;
            ok();
            break;
        case 0x06: case 0x1B: ler_n(); break;
        case 0x07:
            if (e.motor) {
                falha(ErroContagem);
                break;
            }
            e.em_espera = true;
            depois(80000000);
            ok();
            break;
        case 0x08:
            parar_busca();
            e.adiada[2].tipo = 0;
            e.lendo = false;
            depois(e.motor ? kCpu * 2 / 5 : 50000);
            ok();
            break;
        case 0x09: {
            if (e.buscando || (e.lendo && e.primeiro)) {
                falha(ErroAinda);
                break;
            }
            const bool ativo = e.lendo || e.tocando, tocava = e.tocando;
            ok();
            e.em_espera = false;
            e.adiada[2].tipo = 0;
            e.lendo = e.tocando = false;
            int32_t conta = (int32_t)((int64_t)kCpu * (e.modo & ModoRapido ? 35 : 70) / 1000);
            if (ativo) {
                double p = 7.25 * std::sqrt(1.0 + std::max(0, e.lba) * 1.41e-5) - 2.0;
                if (!tocava) p += 1.5 * (std::clamp<uint32_t>(e.lidos, 1, 3) - 1.0);
                conta = (int32_t)(p * periodo());
            }
            depois(conta);
            break;
        }
        case 0x0A:
            if (e.segunda && e.cmd2 == 0x0A) break;
            depois(!e.motor ? 80000000 : e.modo & ModoRapido ? 20000000 : 4000000);
            ok();
            e.modo = ModoInteiro;
            xa_zerar();
            parar_busca();
            e.lba = e.pedido = 0;
            e.pedido_novo = false;
            e.cab_valido = true;
            e.adiada[1].tipo = e.adiada[2].tipo = 0;
            e.motor = disco.tem();
            e.aberto = !disco.tem();
            e.lendo = e.tocando = false;
            break;
        case 0x0B: e.mudo = true, ok(); break;
        case 0x0C: e.mudo = false, ok(); break;
        case 0x0D:
            e.filtro_arq = e.param.tirar();
            e.filtro_canal = e.param.tirar();
            e.xa_ativo = false;
            ok();
            break;
        case 0x0E: {
            const uint8_t m = e.param.tirar();
            if ((m ^ e.modo) & ModoRapido) e.espera_busca = 80;
            e.modo = m;
            ok();
            break;
        }
        case 0x0F: responder(3, {status(), e.modo, 0, e.filtro_arq, e.filtro_canal}); break;
        case 0x10:
            if (e.buscando || !e.cab_valido) {
                falha(ErroAinda);
                break;
            }
            responder(3, {e.setor[12], e.setor[13], e.setor[14], e.setor[15], e.setor[16], e.setor[17], e.setor[18], e.setor[19]});
            break;
        case 0x11:
            if (!disco.tem() || e.erro_busca) {
                falha(ErroAinda);
                break;
            }
            responder(3, {e.q[1], e.q[2], e.q[3], e.q[4], e.q[5], e.q[7], e.q[8], e.q[9]});
            break;
        case 0x12:
            e.sessao = e.param.tirar();
            if (!e.sessao) {
                falha(ErroValor);
                break;
            }
            depois(e.sessao == 1 ? 88000000 : 135000000);
            ok();
            break;
        case 0x13:
            if (!disco.tem()) {
                falha(ErroAinda);
                break;
            }
            responder(3, {status(), bcd(disco.faixas().front().numero), bcd(disco.faixas().back().numero)});
            break;
        case 0x14: {
            const uint8_t n = e.param.tirar();
            const Disco::Faixa* f = bcd_ok(n) && n ? disco.faixa(de_bcd(n)) : nullptr;
            if (!disco.tem() || !bcd_ok(n) || (n && !f)) {
                falha(ErroValor);
                break;
            }
            const int32_t a = (n ? f->musica : disco.fim()) + 150;
            responder(3, {status(), bcd(a / 4500), bcd(a / 75 % 60)});
            break;
        }
        case 0x15: case 0x16:
            ok();
            e.em_espera = true;
            comecar_busca(c == 0x15 ? BuscaL : BuscaP, DepoisNada);
            break;
        case 0x19: teste(); break;
        case 0x1A:
            depois(50000);
            ok();
            break;
        case 0x1C:
            ok();
            e.modo = ModoInteiro;
            xa_zerar();
            parar_busca();
            e.lendo = e.tocando = false;
            e.aberto = true;
            break;
        case 0x1E:
            depois(33000000);
            ok();
            break;
        default: falha(ErroComando); break;
    }
    e.param.limpar();
}

void Cdrom::segunda_resposta() {
    switch (e.cmd2) {
        case 0x07: e.motor = true; break;
        case 0x08:
            e.motor = e.tocando = e.cab_valido = false;
            e.lba = 0;
            break;
        case 0x12:
            if (e.sessao > 1) {
                e.erro_busca = true;
                return responder(5, {status(), ErroContagem});
            }
            break;
        case 0x1A:
            e.erro_id = true;
            if (!disco.tem()) return responder(5, {0x08, 0x40, 0, 0, 0, 0, 0, 0});
            if (!disco.tem_dados()) return responder(5, {0x0A, 0x90, 0, 0, 0, 0, 0, 0});
            // Aceita disco de qualquer região: responde com a letra que a BIOS do dono espera.
            e.erro_id = false;
            return responder(2, {status(), 0, 0x20, 0, 'S', 'C', 'E', regiao_bios});
        default: break;
    }
    responder(2, {status()});
}

// ---------------------------------------------------------------- som

void Cdrom::amostra(int32_t& l, int32_t& r) {
    l = r = 0;
    auto misturar = [&](int32_t a, int32_t b, int32_t ganho) {
        const int32_t x = (a * e.vol[0] >> 7) + (b * e.vol[2] >> 7), y = (a * e.vol[1] >> 7) + (b * e.vol[3] >> 7);
        l += std::clamp((x * ganho) >> 15, -31900, 31900);
        r += std::clamp((y * ganho) >> 15, -31900, 31900);
    };
    if (e.cdda.n) {
        const int16_t* p = e.cdda.d[e.cdda.ini];
        if (e.tocando && !e.mudo) misturar(p[0], p[1], 30294);
        e.cdda.ini = (e.cdda.ini + 1) % (588 * 4);
        e.cdda.n--;
    }
    if (e.xa.n) {
        const int16_t* p = e.xa.d[e.xa.ini];
        misturar(p[0], p[1], 32768);
        e.xa.ini = (e.xa.ini + 1) % 16384;
        e.xa.n--;
    }
    l = std::clamp(l, -32768, 32767);
    r = std::clamp(r, -32768, 32767);
}

void Cdrom::xa_zerar() {
    e.xa_ativo = false;
    e.xa.ini = e.xa.n = 0;
    std::memset(e.xa_ant, 0, sizeof e.xa_ant);
    std::memset(e.anel, 0, sizeof e.anel);
    e.anel_p = 0;
    e.anel_fase = 6;
}

// 37,8 kHz para 44,1 kHz: a cada 6 amostras saem 7, pelos filtros em zigue-zague da placa do CD.
void Cdrom::xa_amostra(int16_t l, int16_t r) {
    static const int16_t z[29][7] = {
        {0, 0, 0, 0, -1, 2, -5}, {0, 0, 0, -1, 3, -8, 17}, {0, 0, -1, 3, -8, 16, -35}, {0, -2, 3, -8, 17, -35, 70},
        {0, 0, -2, 6, -16, 43, -23}, {-2, 3, -5, 5, 10, 26, -68}, {10, -19, 31, -27, 107, -235, 347},
        {-34, 60, -74, 166, -365, 635, -839}, {65, -75, 179, -424, 848, -1352, 2062}, {-84, 162, -402, 882, -1571, 2810, -4681},
        {52, -227, 689, -1471, 3021, -5882, 15367}, {9, 306, -926, 2488, -6016, 21472, 21472},
        {-266, -67, 1272, -4532, 26516, 15367, -5882}, {1024, -615, -1446, 29883, 9036, -4681, 2810},
        {-2680, 3229, 31033, 3229, -2680, 2062, -1352}, {9036, 29883, -1446, -615, 1024, -839, 635},
        {26516, -4532, 1272, -67, -266, 347, -235}, {-6016, 2488, -926, 306, 9, -68, 26}, {3021, -1471, 689, -227, 52, -23, 43},
        {-1571, 882, -402, 162, -84, 70, -35}, {848, -424, 179, -75, 65, -35, 16}, {-365, 166, -74, 60, -34, 17, -8},
        {107, -27, 31, -19, 10, -5, 2}, {10, 5, -5, 3, -1, 0, 0}, {-16, 6, -2, 0, 0, 0, 0}, {17, -8, 3, -2, 1, 0, 0},
        {-8, 3, -1, 0, 0, 0, 0}, {3, -1, 0, 0, 0, 0, 0}, {-1, 0, 0, 0, 0, 0, 0}};
    e.anel[0][e.anel_p & 31] = l;
    e.anel[1][e.anel_p & 31] = r;
    e.anel_p++;
    if (--e.anel_fase) return;
    e.anel_fase = 6;
    for (int t = 0; t < 7; t++) {
        int32_t s[2] = {};
        for (int c = 0; c < 2; c++)
            for (uint32_t k = 0; k < 29; k++) s[c] += e.anel[c][(e.anel_p - 1 - k) & 31] * z[k][t] >> 15;
        if (!e.xa.por(std::clamp(s[0], -32768, 32767), std::clamp(s[1], -32768, 32767))) return;
    }
}

void Cdrom::xa_setor() {
    static const int32_t pos[4] = {0, 60, 115, 98}, neg[4] = {0, 0, -52, -55};
    const uint8_t* s = e.setor;
    if (!e.xa_ativo) {
        if (s[17] == 0xFF && (!(e.modo & ModoFiltro) || e.filtro_canal != 0xFF)) return;
        e.xa_arq = s[16], e.xa_canal = s[17];
        e.xa_ativo = true;
    } else if (e.xa_arq != s[16] || e.xa_canal != s[17]) {
        return;
    }
    if (s[18] & 0x80) e.xa_ativo = false;
    const bool est = s[19] & 1, meia = s[19] >> 2 & 1, oito = s[19] >> 4 & 1;
    const int unid = oito ? 4 : 8;
    const bool calado = e.mudo || e.mudo_xa;
    for (int b = 0; b < 18; b++) {
        const uint8_t* g = s + 24 + b * 128;
        int16_t sai[8][28];
        for (int u = 0; u < unid; u++) {
            const uint8_t cab = g[4 + u];
            const int desl = (cab & 15) > 12 ? 9 : cab & 15, f = cab >> 4 & 3;
            int32_t* a = est ? &e.xa_ant[(u & 1) * 2] : e.xa_ant;
            for (int w = 0; w < 28; w++) {
                const uint8_t* p = g + 16 + w * 4;
                const int32_t v = oito ? (int16_t)(p[u] << 8) >> desl : (int16_t)((p[u >> 1] >> (u & 1 ? 4 : 0) & 15) << 12) >> desl;
                const int32_t x = std::clamp(v + (a[0] * pos[f] + a[1] * neg[f] + 32) / 64, -32768, 32767);
                a[1] = a[0];
                a[0] = x;
                sai[u][w] = (int16_t)x;
            }
        }
        for (int u = 0; u < unid; u += est ? 2 : 1)
            for (int w = 0; w < 28; w++)
                for (int k = 0; k < (meia ? 2 : 1); k++) {
                    const int16_t l = calado ? (int16_t)0 : sai[u][w], r = calado ? (int16_t)0 : est ? sai[u + 1][w] : l;
                    xa_amostra(l, r);
                }
    }
}

}  // namespace rhemu::ps1
