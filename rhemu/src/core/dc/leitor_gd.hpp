// RH-Emu — o leitor de GD-ROM pelos registradores (0x5F7080): comandos ATA e os pacotes "SPI" da Sega, com os dados pela porta ou
// pela DMA do barramento G1. É como os jogos de Windows CE leem o disco: eles não usam a BIOS. Escrito aqui, pelo manual do leitor
// (GD-ROM Protocol SPI Specifications); as respostas que o manual não cobre foram conferidas com o Flycast (D-384).
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>

#include "disco.hpp"

namespace rhemu::dc {

class LeitorGd {
public:
    static constexpr uint64_t kNunca = ~0ull;
    enum : uint8_t { Ocupado = 0x80, Pronto = 0x40, Falha = 0x20, Achou = 0x10, Dados = 0x08, Erro = 0x01 };
    enum Fase : uint8_t { Livre, Pacote, Pensando, ParaOJogo, DoJogo, Dma };
    // A música é a mesma da BIOS: quem toca é o console.
    struct Musica { uint32_t &toca, &fad, &ini, &fim, &voltas, &pos; uint8_t& girando; };
    struct Estado {
        uint64_t t, dma_t;                  // quando o comando fica pronto e quando a DMA pedida acaba
        uint8_t estado, erro, motivo, opcoes, conta, unidade, irq, comando;
        uint8_t fase, np, modo_de, sentido, asc, ascq, dma, aberta;
        uint16_t bytes;
        uint8_t pacote[12], modo[32];
        uint32_t fad, resta, tam, no_setor;   // a leitura: setor, quantos faltam, bytes de cada um e o que já saiu do atual
        uint32_t pos, n;
        uint8_t buf[65536];
    } e;

    LeitorGd(Disco& d, Musica m) : d_(d), m_(m) { ligar(); }

    void ligar() {
        std::memset(&e, 0, sizeof e);
        e.t = e.dma_t = kNunca, e.estado = Pronto | Achou, e.erro = 1, e.tam = 2048;
        static constexpr uint8_t kModo[32] = {0, 0, 0, 0, 0, 0xB4, 0x19, 0, 0, 8, 'S', 'E', ' ', ' ', ' ', ' ', ' ', ' ', 'R', 'e', 'v', ' ', '6', '.', '4', '3', '9', '9', '0', '4', '0', '8'};
        std::memcpy(e.modo, kModo, 32);
    }
    bool irq() const { return e.irq; }
    uint64_t proximo() const { return std::min(e.t, e.dma_t); }
    // Como o console conta: 1 parado num setor, 2 disco parado, 3 tocando, 6 tampa aberta, 7 sem disco.
    uint32_t unidade() const {
        if (e.aberta) return 6;
        if (!d_.aberto()) return 7;
        return m_.toca == 1 ? 3 : m_.toca == 2 || m_.girando ? 1 : 2;
    }
    // O disco mudou: o próximo comando avisa o jogo ("unit attention").
    void trocou() { parar(), e.sentido = 6, e.asc = 0x28, e.ascq = 0; }
    // A tampa (D-387). O comando que estava em curso acaba em erro.
    void abrir_tampa() {
        const bool andava = e.fase != Livre;
        parar(), e.aberta = 1;
        m_.toca = 0, m_.girando = 0;
        if (andava) falhou(2, 0x3A);
    }
    void fechar_tampa() { e.aberta = 0, e.fad = 0, trocou(); }
    // Para a BIOS livre: o primeiro comando depois da troca avisa, uma vez só.
    bool avisar_troca() { const bool s = e.sentido == 6; if (s) e.sentido = e.asc = e.ascq = 0; return s; }

    uint32_t ler(uint32_t o) {
        switch (o) {
            case 0x18: return e.estado;
            case 0x80: {
                if (e.fase != ParaOJogo) return 0;
                const uint32_t v = e.buf[e.pos] | e.buf[e.pos + 1] << 8;
                e.pos += 2;
                if (e.pos >= e.n) fim_da_porta();
                return v;
            }
            case 0x84: return e.erro;
            case 0x88: return e.motivo;
            case 0x8C: return unidade() | (d_.aberto() && !e.aberta ? d_.tipo() : 0);
            case 0x90: return e.bytes & 0xFF;
            case 0x94: return e.bytes >> 8;
            case 0x98: return e.unidade;
            case 0x9C: e.irq = 0; return e.estado;
        }
        return 0;
    }
    void esc(uint32_t o, uint32_t v, uint64_t agora) {
        switch (o) {
            case 0x80:
                if (e.fase == Pacote) {
                    e.pacote[e.np] = (uint8_t)v, e.pacote[e.np + 1] = (uint8_t)(v >> 8), e.np += 2;
                    if (e.np >= 12) { e.estado = (uint8_t)((e.estado & ~Dados) | Ocupado), e.fase = Pensando, e.t = agora + demora(); }
                } else if (e.fase == DoJogo) {
                    e.buf[e.pos] = (uint8_t)v, e.buf[e.pos + 1] = (uint8_t)(v >> 8), e.pos += 2;
                    if (e.pos >= e.n) std::memcpy(e.modo + e.modo_de, e.buf, e.n), acabou();
                }
                return;
            case 0x84: e.opcoes = (uint8_t)v; return;
            case 0x88: e.conta = (uint8_t)v; return;
            case 0x90: e.bytes = (uint16_t)((e.bytes & 0xFF00) | (v & 0xFF)); return;
            case 0x94: e.bytes = (uint16_t)((e.bytes & 0xFF) | (v & 0xFF) << 8); return;
            case 0x98: e.unidade = (uint8_t)v; return;
            case 0x9C: comando((uint8_t)v); return;
        }
    }
    // Chegou a hora marcada em `t`.
    void andar(uint64_t agora, uint64_t custo_dma) {
        e.t = kNunca;
        if (e.fase != Pensando) return;
        pacote();
        if (e.dma && e.fase == Dma) e.dma_t = agora + custo_dma;
    }
    // A DMA do G1: `n` bytes para o jogo. Devolve quantos vieram.
    template <class Grava> uint32_t dma(uint32_t n, Grava&& grava) {
        if (e.fase != Dma) return 0;
        uint32_t foi = 0;
        uint8_t s[2352];
        while (foi < n && e.resta) {
            const uint32_t k = std::min(n - foi, e.tam - e.no_setor);
            if (!setor(e.fad, s)) { falhou(3, 0x11); break; }
            grava(foi, s + e.no_setor, k);
            foi += k, e.no_setor += k;
            if (e.no_setor == e.tam) e.no_setor = 0, e.fad++, e.resta--;
        }
        if (e.fase == Dma && !e.resta) acabou();
        return foi;
    }
    // O jogo ligou ou desligou a DMA: ela espera o leitor ter os dados.
    void pedir_dma(bool liga, uint64_t agora, uint64_t custo) { e.dma = liga, e.dma_t = liga && e.fase == Dma ? agora + custo : kNunca; }
    static uint64_t custo(uint32_t n) { return 500 + (uint64_t)n * setor() / 2048; }
    static uint32_t setor() { return rapido ? kSetor / 4 : kSetor; }
    static inline bool rapido = false;   // D-479: leitura de disco rápida

    // ---- o que a BIOS livre também usa
    uint32_t subcodigo(uint32_t formato, uint32_t fad_lido, uint8_t s[100]) const {
        std::memset(s, 0, 100);
        const uint32_t fad = m_.toca ? m_.fad : fad_lido, n = formato == 0 ? 100 : formato == 2 ? 24 : 14;
        const Disco::Faixa* f = d_.faixa(fad);
        const uint32_t no = f && fad >= f->inicio ? fad - f->inicio : 0;
        s[1] = (uint8_t)(m_.toca == 1 ? 0x11 : m_.toca == 2 ? 0x12 : m_.toca == 3 ? 0x13 : 0x15), s[3] = (uint8_t)n;
        const uint8_t q[10] = {(uint8_t)(f && !f->audio ? 0x41 : 0x01), (uint8_t)(f ? f->numero : 0xAA), 1, (uint8_t)(no >> 16), (uint8_t)(no >> 8), (uint8_t)no, 0, (uint8_t)(fad >> 16), (uint8_t)(fad >> 8), (uint8_t)fad};
        if (n == 14) std::memcpy(s + 4, q, 10);
        else if (n == 24) s[4] = 2, std::memset(s + 9, '0', 13);   // o código de barras do disco: não tem
        else for (uint32_t k = 0; k < 80; k++) if (q[k >> 3] >> (7 - (k & 7)) & 1) s[4 + k] = 0x40;
        return n;
    }
    // Sessão 0: quantas há e onde o disco acaba. As outras: a primeira faixa e onde ela começa.
    void sessao(uint32_t qual, uint8_t s[6]) const {
        uint32_t fad = 150, n = 1;
        if (d_.aberto()) {
            const uint32_t um = d_.faixas().front().inicio;
            if (!qual) n = d_.gd() || d_.base() != um ? 2 : 1, fad = d_.fim(d_.gd());
            else if (qual == 1 && !d_.gd()) fad = um;
            else { const Disco::Faixa* f = d_.faixa(qual == 1 ? um : d_.base()); fad = f ? f->inicio : um, n = f ? (uint32_t)f->numero : 1; }
        }
        s[0] = (uint8_t)unidade(), s[1] = 0, s[2] = (uint8_t)n, s[3] = (uint8_t)(fad >> 16), s[4] = (uint8_t)(fad >> 8), s[5] = (uint8_t)fad;
    }

private:
    static constexpr uint64_t kResposta = 20000, kSetor = 40000;   // 100 µs, e a leitura uns 5 vezes mais rápida que a do console, como na BIOS livre
    static uint32_t fad_de(const uint8_t* p, bool msf) { return msf ? (p[0] * 60u + p[1]) * 75 + p[2] : (uint32_t)(p[0] << 16 | p[1] << 8 | p[2]); }

    uint64_t demora() const {
        const uint8_t* p = e.pacote;
        if (p[0] != 0x30 && p[0] != 0x31) return kResposta;
        const uint32_t n = p[0] == 0x30 ? (uint32_t)(p[8] << 16 | p[9] << 8 | p[10]) : (uint32_t)(p[6] << 8 | p[7]);
        return kResposta * 3 + (e.opcoes & 1 ? 1 : std::min(n, 27u)) * setor();   // na DMA, o resto do tempo é da transferência
    }
    void parar() { e.fase = Livre, e.t = e.dma_t = kNunca, e.dma = 0, e.resta = e.n = e.pos = e.no_setor = 0; }
    void avisar() { e.irq = 1; }
    void acabou() {   // o estado final do comando
        e.fase = Livre, e.n = e.pos = 0, e.motivo = 3;
        e.estado = (uint8_t)((e.estado & ~(Ocupado | Dados)) | Pronto);
        avisar();
    }
    void falhou(uint8_t sentido, uint8_t asc) {
        e.sentido = sentido, e.asc = asc, e.ascq = 0, e.resta = 0, e.erro = (uint8_t)(sentido << 4);
        e.estado |= Erro;
        acabou();
    }
    void entregar(const void* d, uint32_t n) {   // para o jogo buscar pela porta
        if (d) std::memcpy(e.buf, d, n);
        if (!n) return acabou();
        e.n = (n + 1) & ~1u, e.pos = 0, e.bytes = (uint16_t)n, e.motivo = 2, e.fase = ParaOJogo;
        e.estado = (uint8_t)((e.estado & ~Ocupado) | Dados);
        avisar();
    }
    void fim_da_porta() {
        if (!e.resta) return acabou();
        mais_setores();
    }
    bool setor(uint32_t fad, uint8_t* s) {
        if (e.tam == 2048) return d_.dados(fad, s);
        uint8_t c[2352];
        if (!d_.bruto(fad, c)) return false;
        std::memcpy(s, c + (2352 - e.tam), e.tam);   // 2340: sem os 12 bytes de sincronia
        return true;
    }
    void mais_setores() {
        const uint32_t n = std::min(e.resta, (uint32_t)(sizeof e.buf - 1) / e.tam);
        for (uint32_t k = 0; k < n; k++) if (!setor(e.fad + k, e.buf + k * e.tam)) return falhou(3, 0x11);
        e.fad += n, e.resta -= n;
        entregar(nullptr, n * e.tam);
    }

    void comando(uint8_t c) {
        if ((e.estado & Ocupado) && c != 0x08) return;   // só o recomeço passa por cima
        parar();
        e.comando = c, e.irq = 0;
        e.erro &= (uint8_t)~4;
        e.estado = (uint8_t)((e.estado & ~(Erro | Dados)) | (e.sentido == 0 || e.sentido == 0xB || e.sentido == 6 ? 0 : Erro));
        switch (c) {
            case 0x00: e.erro = (uint8_t)(e.sentido << 4 | 4), e.estado |= Erro; return avisar();
            case 0x08:   // recomeço: a assinatura do leitor nos registradores, sem interrupção
                e.sentido = e.asc = e.ascq = 0, e.estado = 0, e.erro = 1, e.conta = 1, e.bytes = 0xEB14, e.unidade = 0;
                m_.toca = 0;
                return;
            case 0x90: e.erro = 1, e.sentido = 0, e.estado &= (uint8_t)~Erro; return avisar();
            case 0xA0: e.fase = Pacote, e.np = 0, e.motivo = 1, e.estado = (uint8_t)((e.estado & ~Ocupado) | Dados); return;   // o jogo manda os 12 bytes
            case 0xA1: {
                uint8_t r[80] = {0x20, 0x20, 0x20};
                std::memcpy(r + 16, "SE              CD-ROM DRIVE    6.43", 36);
                return entregar(r, 80);
            }
            case 0xEC: e.unidade = 0xA0, e.conta = 1, e.bytes = 0xEB14, e.erro = 4, e.estado = Pronto | Erro; return avisar();   // é um leitor de pacotes, não um disco rígido
            case 0xEF: e.estado = (uint8_t)((e.estado & ~(Achou | Falha | Dados)) | Pronto); return avisar();
        }
        e.erro = 5 << 4 | 4, e.estado |= Erro;
        avisar();
    }
    bool sem_disco() {
        if (d_.aberto() && !e.aberta) return false;
        falhou(2, 0x3A);
        return true;
    }
    void pacote() {
        const uint8_t* p = e.pacote;
        const uint8_t s = e.sentido;
        e.estado = (uint8_t)((e.estado & ~Erro) | (s == 0 || s == 0xB ? 0 : Erro));
        const auto parte = [&](const uint8_t* d, uint32_t tudo) {   // o pedaço que o jogo pediu: de p[2], p[4] bytes
            const uint32_t de = std::min<uint32_t>(p[2], tudo);
            entregar(d + de, std::min<uint32_t>(p[4], tudo - de));
        };
        switch (p[0]) {
            case 0x00: if (!sem_disco()) acabou(); return;
            case 0x10: {   // como está
                const uint32_t fad = m_.toca ? m_.fad : e.fad ? e.fad - 1 : 150;
                const Disco::Faixa* f = d_.faixa(fad);
                const uint8_t r[10] = {(uint8_t)unidade(), (uint8_t)((d_.aberto() ? d_.tipo() : 0) | (m_.voltas & 15)), (uint8_t)(f && !f->audio ? 0x41 : 0x01), (uint8_t)(f ? f->numero : 1), 1, (uint8_t)(fad >> 16), (uint8_t)(fad >> 8), (uint8_t)fad, 0, 0};
                return parte(r, 10);
            }
            case 0x11: return parte(e.modo, 32);
            case 0x12: {
                e.modo_de = std::min<uint8_t>(p[2], 10);
                e.n = std::min<uint32_t>(p[4], 10u - e.modo_de) & ~1u, e.pos = 0;
                if (!e.n) return acabou();
                e.bytes = (uint16_t)e.n, e.motivo = 0, e.fase = DoJogo;
                e.estado = (uint8_t)((e.estado & ~Ocupado) | Dados);
                return avisar();
            }
            case 0x13: {
                const uint8_t r[10] = {0xF0, 0, e.sentido, 0, 0, 0, 0, 0, e.asc, e.ascq};
                e.sentido = e.asc = e.ascq = 0, e.erro = 0, e.estado &= (uint8_t)~Erro;
                return entregar(r, std::min<uint32_t>(p[4], 10));
            }
            case 0x14: {
                if (sem_disco()) return;
                uint8_t t[408];
                d_.indice(p[1] & 1, t);
                return entregar(t, std::min<uint32_t>(p[3] << 8 | p[4], 408));
            }
            case 0x15: { if (sem_disco()) return; uint8_t r[6]; sessao(p[2], r); return entregar(r, std::min<uint32_t>(p[4], 6)); }
            case 0x20: {   // tocar
                if (sem_disco()) return;
                const uint32_t tipo = p[1] & 7;
                if (tipo == 7) { if (m_.toca == 2) m_.toca = m_.fad < m_.fim ? 1 : 3; return acabou(); }
                if (tipo != 1 && tipo != 2) return falhou(5, 0x24);
                m_.ini = m_.fad = fad_de(p + 2, tipo == 2), m_.fim = fad_de(p + 8, tipo == 2);
                if (!m_.fim) m_.fim = d_.fim(d_.gd());
                m_.voltas = p[6] & 15, m_.pos = 0, m_.toca = 1, m_.girando = 1;
                e.estado |= Achou;
                return acabou();
            }
            case 0x21: {   // ir para um setor, voltar ao começo ou só pausar
                if (sem_disco()) return;
                const uint32_t tipo = p[1] & 7;
                if (tipo == 1 || tipo == 2) m_.fad = m_.ini = fad_de(p + 2, tipo == 2), m_.pos = 0, m_.toca = 2;
                else if (tipo == 3) m_.toca = 0, m_.girando = 0, m_.fad = 150;
                else if (tipo == 4) { if (m_.toca == 1) m_.toca = 2; }
                else return falhou(5, 0x24);
                e.estado |= Achou;
                return acabou();
            }
            case 0x16: case 0x22: case 0x70: return acabou();
            case 0x30: case 0x31: {
                if (sem_disco()) return;
                m_.toca = 0, m_.girando = 1;
                const uint32_t tipo = p[1] >> 1 & 7, partes = p[1] >> 4;   // partes: tudo, dados, subcabeçalho e cabeçalho
                e.tam = (partes & 1) || tipo == 1 ? 2352 : partes == 0xE ? 2340 : 2048;
                e.fad = fad_de(p + 2, p[1] & 1), e.no_setor = 0;
                e.resta = p[0] == 0x30 ? (uint32_t)(p[8] << 16 | p[9] << 8 | p[10]) : (uint32_t)(p[6] << 8 | p[7]);
                if (!e.resta) return acabou();
                if (!(e.opcoes & 1)) return mais_setores();
                e.fase = Dma, e.estado = (uint8_t)((e.estado & ~Ocupado) | Dados), e.motivo = 2;   // os dados esperam a DMA
                return;
            }
            case 0x40: {
                if (sem_disco()) return;
                uint8_t r[100];
                const uint32_t n = subcodigo(p[1] & 15, e.fad ? e.fad - 1 : 150, r);
                return entregar(r, std::min<uint32_t>(n, p[3] << 8 | p[4]));
            }
            case 0x71: {   // a conferência do disco, que só a BIOS do console faz: aqui todo disco passa
                std::memset(e.buf, 0, 1024);
                m_.girando = 1;
                return entregar(nullptr, 1024);
            }
        }
        falhou(5, 0x20);
    }

    Disco& d_;
    Musica m_;
};

}  // namespace rhemu::dc
