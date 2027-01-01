// Derivado do ares/md/vdp (ISC; ver vdp_md.hpp e third_party/ares/ORIGEM.md).
#include "vdp_md.hpp"

#include <algorithm>
#include <cstring>

namespace rhemu::sega {

namespace {

// Tempo de cada vaga (4 pixels de memória, 2 pontos do contador H) e as vagas livres para a CPU/DMA, na mesma ordem
// do mainH40/mainH32 do ares. Com o relógio externo (H40), as 17 vagas do sincronismo são mais longas.
struct Tempos {
    uint16_t ini[2][212];     // ciclo mestre em que a vaga n (1..) termina
    int n[2];
    uint8_t hc[2][kCiclosLinhaMd];
    uint16_t livre[2][2][212];  // [h40][apagada][k]
    int nlivre[2][2];
    uint16_t ev[2][4];        // ciclos dos eventos: fim do hblank, conta V, começo do hblank, fim da linha

    Tempos() {
        for (int h = 0; h < 2; h++) {
            const int total = h ? 210 : 171, bl = h ? 20 : 16;
            n[h] = total;
            static const uint8_t edclk[17] = {5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 4, 4};
            int pos = 0, c = 0, conta = 0;
            for (int k = 1; k <= total; k++) {
                int d;
                if (h && conta >= 0xE6 && conta <= 0xF6) {
                    d = 0;
                    for (int q = 0; q < 4; q++) d += edclk[pos], pos = (pos + 1) % 17;
                } else {
                    d = h ? 16 : 20;
                }
                for (int x = c; x < c + d && x < (int)kCiclosLinhaMd; x++) hc[h][x] = (uint8_t)conta;
                c += d;
                conta++;
                if (h && conta == 0xB6) conta = 0xE4;
                if (!h && conta == 0x94) conta = 0xE9;
                ini[h][k] = (uint16_t)c;
                if (conta == 0x05) ev[h][0] = (uint16_t)c;
                if (conta == (h ? 0xA5 : 0x85)) ev[h][1] = (uint16_t)c;
                if (conta == (h ? 0xB3 : 0x93)) ev[h][2] = (uint16_t)c;
            }
            for (int x = c; x < (int)kCiclosLinhaMd; x++) hc[h][x] = 0xFF;
            ev[h][3] = kCiclosLinhaMd;
            bool at[212] = {}, refresco[212] = {};
            for (int b = 0; b < bl; b++) {
                bool* onde = (b & 3) == 3 ? refresco : at;   // em dois passos: ver a P-22
                onde[8 * b + 2] = true;
            }
            const int f = 8 * bl;
            at[f + 1] = at[f + 2] = true;
            if (h) at[f + 2 + 4 + 19 + 1] = true;
            else at[f + 2 + 4 + 13 + 1] = at[f + 2 + 4 + 13 + 1 + 9 + 1] = true;
            refresco[total - 6] = true;
            for (int ap = 0; ap < 2; ap++) {
                int m = 0;
                for (int k = 1; k <= total; k++)
                    if (ap ? !refresco[k] : at[k]) livre[h][ap][m++] = ini[h][k];
                nlivre[h][ap] = m;
            }
        }
    }
};
const Tempos& tempos() {
    static const Tempos t;
    return t;
}

inline uint32_t virar(uint32_t d) {  // espelha os 8 pixels de 4 bits
    d = (d >> 4 & 0x0F0F0F0F) | (d & 0x0F0F0F0F) << 4;
    d = (d >> 8 & 0x00FF00FF) | (d & 0x00FF00FF) << 8;
    return d >> 16 | d << 16;
}

}  // namespace

void VdpMd::reiniciar(bool pal) {
    e_ = Estado{};
    e_.pal = pal;
    e_.dma_espera = 1;
    e_.topo = 0x1FF;
    e_.h40 = e_.linha_h40 = 0;
    for (uint32_t i = 0; i < 64; i++) cor(i);
    std::memset(tela_, 0, sizeof tela_);
    std::memset(larg_linha_, 0, sizeof larg_linha_);
    quadro_pronto = false;
    desenhado_ = 1000;
    preparar_linha();
    marcar_prox();
}

void VdpMd::salvar(void* p) const { std::memcpy(p, &e_, sizeof e_); }
void VdpMd::carregar(const void* p) {
    std::memcpy(&e_, p, sizeof e_);
    for (uint32_t i = 0; i < 64; i++) cor(i);
    quadro_pronto = false;
    std::memset(spr_, 0, sizeof spr_);
    desenhado_ = 1000;  // o estado é salvo entre quadros, fora da parte visível
    saida_ = nullptr;
}

// ------------------------------------------------------------------ tempo

void VdpMd::marcar_prox() { e_.prox = e_.linha_ini + tempos().ev[e_.linha_h40][e_.fase]; }

uint32_t VdpMd::hc() const {
    const uint64_t d = e_.agora - e_.linha_ini;
    return tempos().hc[e_.linha_h40][d < kCiclosLinhaMd ? d : kCiclosLinhaMd - 1];
}

void VdpMd::andar(uint64_t t) {
    for (;;) {
        const uint64_t ate = std::min(t, e_.prox);
        if (e_.pendente && e_.agora < ate) trabalhos(ate);
        if (e_.prox > t) break;
        e_.agora = std::max(e_.agora, e_.prox);
        evento();
    }
    if (t > e_.agora) e_.agora = t;
}

bool VdpMd::evento_com_irq() const {
    if (e_.fase == 1) return (e_.reg[0] & 0x10) && !e_.vblank && e_.h_conta == 0;
    if (e_.fase == 3) return (e_.reg[1] & 0x20) && e_.v_virou && e_.vblank;
    return false;
}

void VdpMd::evento() {
    switch (e_.fase) {
        case 0: e_.hblank = 0; break;
        case 1:
            desenhar_ate(largura_linha());
            if (saida_) larg_linha_[atual_][(saida_ - tela_[atual_]) / kLargura] = (uint16_t)largura_linha();
            subir_v();
            break;
        case 2: e_.hblank = 1; break;
        default:  // começo da linha seguinte
            e_.linha_ini += kCiclosLinhaMd;
            e_.int_z80 = 0;
            if (e_.v_virou) {
                e_.v_virou = 0;
                if (e_.vblank) {
                    e_.int_z80 = 1;
                    e_.v_pend = 1;
                    fim_de_quadro();
                }
            }
            preparar_linha();
            break;
    }
    e_.fase = (e_.fase + 1) & 3;
    marcar_prox();
}

void VdpMd::conferir_vblank() {
    auto por = [&](bool l) {
        if (e_.vblank != l) e_.v_virou ^= 1;
        if (e_.vblank && !l) e_.topo = e_.v;
        e_.vblank = l;
    };
    if (e_.v == ((e_.reg[1] & 8) ? 0xF0 : 0xE0)) por(true);
    if (e_.v == 0x1FF) por(false);
}

void VdpMd::subir_v() {
    if (e_.vblank) {
        e_.h_conta = e_.reg[10];
    } else if (e_.h_conta-- == 0) {
        e_.h_conta = e_.reg[10];
        e_.h_pend = 1;
    }
    e_.v = (e_.v + 1) & 0x1FF;
    if (!(e_.reg[1] & 8)) {
        if (e_.v == 0x0EB && !e_.pal) e_.v = 0x1E5;
        if (e_.v == 0x103 && e_.pal) e_.v = 0x1CA;
    } else {
        // 240 linhas no NTSC: o contador passa por todas as 512 linhas, como no aparelho.
        if (e_.v == 0x10B && e_.pal) e_.v = 0x1D2;
    }
    conferir_vblank();
}

void VdpMd::fim_de_quadro() {
    const int linhas = e_.v30 ? 240 : 224;
    const bool dobro = e_.entrelaca;
    // O modo entrelaçado guarda os dois campos na mesma tela.
    int lmax = 256;
    for (int y = 0; y < linhas * (dobro ? 2 : 1); y++) lmax = std::max(lmax, (int)larg_linha_[atual_][y]);
    if (lmax == 320)
        for (int y = 0; y < linhas * (dobro ? 2 : 1); y++)
            if (larg_linha_[atual_][y] == 256) {  // linhas de 256 num quadro de 320: esticadas
                uint32_t* p = tela_[atual_] + y * kLargura;
                for (int x = 319; x >= 0; x--) p[x] = p[x * 4 / 5];
                larg_linha_[atual_][y] = 320;
            }
    larg_pronta_ = lmax;
    alt_pronta_ = linhas * (dobro ? 2 : 1);
    e_.campo ^= 1;
    e_.v30 = (e_.reg[1] & 8) != 0;
    e_.entrelaca = im2();
    if (dobro && e_.entrelaca) std::memcpy(tela_[1 - atual_], tela_[atual_], sizeof tela_[0]);
    std::memcpy(larg_linha_[1 - atual_], larg_linha_[atual_], sizeof larg_linha_[0]);
    atual_ = 1 - atual_;
    quadro_pronto = true;
}

void VdpMd::aceitar_irq(int nivel) {
    if (nivel == 4) {
        // Aceitar a do H pode cancelar a do V se as duas coincidem (Fatal Rewind), como no ares.
        if (e_.v_pend && (e_.reg[1] & 0x20)) e_.v_pend = 0;
        else e_.h_pend = 0;
    }
    if (nivel == 6 && (e_.reg[1] & 0x20)) e_.v_pend = 0;
}

// Fim da próxima vaga livre depois de `t`.
uint64_t VdpMd::proxima_vaga(uint64_t t) const {
    const Tempos& T = tempos();
    const int h = e_.linha_h40, ap = !(ligada() && !e_.vblank);
    uint64_t ini = e_.linha_ini;
    while (t >= ini + kCiclosLinhaMd) ini += kCiclosLinhaMd;
    const uint16_t *a = T.livre[h][ap], *b = a + T.nlivre[h][ap];
    const uint16_t* p = std::upper_bound(a, b, (uint16_t)(t - ini));
    return p == b ? ini + kCiclosLinhaMd + a[0] : ini + *p;
}

// Preenchimento e cópia: o 68000 segue rodando enquanto o VDP usa as vagas livres.
void VdpMd::trabalhos(uint64_t t) {
    const int modo = e_.reg[23] >> 6;
    if (!e_.pendente || e_.dma_espera || modo < 2) return;
    while (e_.pendente) {
        const uint64_t v = proxima_vaga(modo == 3 ? proxima_vaga(e_.agora) : e_.agora);
        if (v > t) return;
        e_.agora = v;
        if (modo == 2) {
            switch (e_.alvo & 15) {
                case 1: esc_vram8((e_.endereco ^ 1) & 0xFFFF, (uint8_t)(e_.dma_dado >> 8)); break;
                case 3: esc_cram(e_.endereco >> 1 & 63, e_.fifo_dado); break;
                case 5:
                    if ((e_.endereco >> 1 & 63) < 40) e_.vsram[e_.endereco >> 1 & 63] = e_.fifo_dado & 0x7FF;
                    break;
                default: break;
            }
        } else {
            esc_vram8((e_.endereco ^ 1) & 0xFFFF, e_.vram[(e_.dma_fonte ^ 1) & 0xFFFF]);
        }
        e_.dma_fonte = (e_.dma_fonte & ~0xFFFFu) | ((e_.dma_fonte + 1) & 0xFFFF);
        e_.endereco = (e_.endereco + e_.reg[15]) & 0x1FFFF;
        if (--e_.dma_tam == 0) e_.pendente = 0, e_.dma_espera = 1;
    }
    e_.reg[19] = (uint8_t)e_.dma_tam, e_.reg[20] = (uint8_t)(e_.dma_tam >> 8);
}

// ------------------------------------------------------------------ portas

uint16_t VdpMd::ler(uint32_t end, uint64_t& t) {
    andar(t);
    switch (end & 0x1C) {
        case 0x00: return ler_dado(t);
        case 0x04: return status(t);
        case 0x08: case 0x0C: {
            if (e_.reg[0] & 2) return e_.hv;
            uint32_t v = e_.v;
            if (e_.reg[12] & 2) {
                if (e_.reg[12] & 4) v <<= 1;
                v = (v & ~1u) | (v >> 8 & 1);
            }
            return (uint16_t)((v & 0xFF) << 8 | hc());
        }
        default: return 0xFFFF;
    }
}

void VdpMd::escrever(uint32_t end, uint16_t v, uint64_t& t) {
    andar(t);
    switch (end & 0x1C) {
        case 0x00: dado(v, t); break;
        case 0x04: controle(v, t); break;
        default: break;
    }
}

uint16_t VdpMd::status(uint64_t t) {
    e_.meio = 0;
    uint16_t s = 0x3400;
    s |= e_.pal;
    s |= (uint16_t)((e_.pendente ? 1 : 0) << 1);
    s |= (uint16_t)(e_.hblank << 2);
    s |= (uint16_t)((e_.vblank || !ligada()) << 3);
    s |= (uint16_t)(((e_.reg[12] & 2) && e_.campo) << 4);
    s |= (uint16_t)(e_.colisao << 5 | e_.estouro << 6 | e_.v_pend << 7);
    int cheias = 0;
    for (uint64_t f : e_.fifo) cheias += f > t;
    s |= (uint16_t)((cheias == 4) << 8 | (cheias == 0) << 9);
    e_.colisao = e_.estouro = 0;
    return s;
}

uint16_t VdpMd::ler_dado(uint64_t& t) {
    e_.meio = 0;
    // A leitura espera a FIFO esvaziar.
    const uint64_t fim = *std::max_element(e_.fifo, e_.fifo + 4);
    if (fim > t) andar(t = fim);
    const uint32_t end = e_.endereco;
    uint16_t v = e_.fifo_dado;
    switch (e_.alvo & 15) {
        case 0: v = (uint16_t)(e_.vram[end & 0xFFFE] << 8 | e_.vram[(end & 0xFFFE) | 1]); break;
        case 4: {
            const uint32_t i = end >> 1 & 63;
            v = (uint16_t)((v & 0xF800) | e_.vsram[i < 40 ? i : 0]);
            break;
        }
        case 8: v = (uint16_t)((v & ~0x0EEE) | e_.cram[end >> 1 & 63]); break;
        case 12: v = (uint16_t)((v & 0xFF00) | e_.vram[(end ^ 1) & 0xFFFF]); break;
        default: break;
    }
    e_.endereco = (end + e_.reg[15]) & 0x1FFFF;
    return v;
}

void VdpMd::esc_alvo(uint16_t v) {
    const uint32_t end = e_.endereco;
    e_.fifo_dado = v;
    switch (e_.alvo & 15) {
        case 1:
            if (end & 1) v = (uint16_t)(v << 8 | v >> 8);
            if (e_.reg[1] & 0x80) {  // 128 KB: só o byte de baixo entra, em endereços embaralhados
                const uint32_t w = end >> 1, off = (w >> 1 & 0x7E00) | (w & 0x01FE) | (w >> 9 & 1);
                esc_vram8((off << 1 | (~w & 1)) & 0xFFFF, (uint8_t)v);
                break;
            }
            e_.vram[end & 0xFFFE] = (uint8_t)(v >> 8);
            e_.vram[(end & 0xFFFE) | 1] = (uint8_t)v;
            sat_mudou(end & 0xFFFE);
            break;
        case 3: esc_cram(end >> 1 & 63, v); break;
        case 5:
            if ((end >> 1 & 63) < 40 && e_.vsram[end >> 1 & 63] != (v & 0x7FF)) {
                pre_mudanca();
                e_.vsram[end >> 1 & 63] = v & 0x7FF;
            }
            break;
        default: break;
    }
}

void VdpMd::dado(uint16_t v, uint64_t& t) {
    e_.meio = 0;
    // FIFO de 4: cada escrita termina na vaga livre dela (duas vagas na VRAM); com as 4 ocupadas, a CPU espera.
    uint64_t* velha = std::min_element(e_.fifo, e_.fifo + 4);
    if (*velha > t) andar(t = *velha);
    uint64_t fim = std::max(t, *std::max_element(e_.fifo, e_.fifo + 4));
    fim = proxima_vaga(fim);
    if ((e_.alvo & 14) == 0 && !(e_.reg[1] & 0x80)) fim = proxima_vaga(fim);
    *velha = fim;
    esc_alvo(v);
    e_.endereco = (e_.endereco + e_.reg[15]) & 0x1FFFF;
    if (e_.pendente && (e_.reg[23] >> 6) == 2 && e_.dma_espera) {  // o dado do preenchimento
        e_.dma_dado = v;
        e_.dma_espera = 0;
    }
}

void VdpMd::controle(uint16_t v, uint64_t& t) {
    if (e_.meio) {
        e_.meio = 0;
        e_.endereco = (e_.endereco & 0x3FFF) | (uint32_t)(v & 7) << 14;
        e_.alvo = (uint8_t)((e_.alvo & 3) | (v >> 2 & 0xC));
        if ((v & 0x80) && (e_.reg[1] & 0x10)) {
            e_.pendente = 1;
            e_.dma_tam = (uint16_t)(e_.reg[19] | e_.reg[20] << 8);
            e_.dma_fonte = (uint32_t)(e_.reg[21] | e_.reg[22] << 8 | (e_.reg[23] & 0x3F) << 16);
            const int modo = e_.reg[23] >> 6;
            e_.dma_espera = modo == 2;
            if (modo < 2) dma_carga(t);
        }
        return;
    }
    e_.alvo = (uint8_t)((e_.alvo & 12) | v >> 14);
    if ((v & 0xC000) != 0x8000) {
        e_.endereco = (e_.endereco & 0x1C000) | (v & 0x3FFF);
        e_.meio = 1;
        return;
    }
    registrador(v >> 8 & 31, (uint8_t)v);
}

void VdpMd::registrador(uint32_t r, uint8_t v) {
    if (r > 23 || (!(e_.reg[1] & 4) && r > 10)) return;
    if (r == 0 && (v & 2) && !(e_.reg[0] & 2)) {
        uint64_t t = e_.agora;
        e_.hv = ler(8, t);
    }
    const uint8_t antes = e_.reg[r];
    if (antes == v) return;
    if (r <= 5 || r == 7 || r == 11 || r == 12 || r == 13 || (r >= 16 && r <= 18)) pre_mudanca();
    e_.reg[r] = v;
    if (r == 1 && ((antes ^ v) & 8)) conferir_vblank();
}

// DMA da memória do 68000: a CPU fica parada; cada palavra entra na sua vaga.
void VdpMd::dma_carga(uint64_t& t) {
    uint32_t fonte = e_.dma_fonte;
    const uint32_t alto = (e_.reg[23] & 0x40) ? 0x800000 : 0;
    uint32_t n = e_.dma_tam ? e_.dma_tam : 0x10000;
    const bool vram = (e_.alvo & 14) == 0 && !(e_.reg[1] & 0x80);
    andar(std::max(e_.agora, *std::max_element(e_.fifo, e_.fifo + 4)));
    e_.pendente = 0;  // o "ocupado" não é visto pela CPU parada; e andar() não deve chamar trabalhos()
    andar(proxima_vaga(e_.agora));
    while (n--) {
        const uint16_t d = ler_barramento(usuario, (alto | fonte << 1) & 0xFFFFFF);
        uint64_t v = proxima_vaga(e_.agora);
        if (vram) v = proxima_vaga(v);
        andar(v);
        esc_alvo(d);
        fonte = (fonte & ~0xFFFFu) | ((fonte + 1) & 0xFFFF);
        e_.endereco = (e_.endereco + e_.reg[15]) & 0x1FFFF;
    }
    e_.dma_fonte = fonte;
    e_.dma_tam = 0;
    e_.reg[19] = e_.reg[20] = 0;
    e_.reg[21] = (uint8_t)fonte, e_.reg[22] = (uint8_t)(fonte >> 8);
    e_.dma_espera = 1;
    t = std::max(t, e_.agora);
}

// ------------------------------------------------------------------ memórias

void VdpMd::esc_vram8(uint32_t end, uint8_t v) {
    e_.vram[end] = v;
    sat_mudou(end & 0xFFFE);
}

// A tabela de sprites tem uma cópia interna de Y, tamanho e elo (os outros campos são lidos da VRAM na hora). Quando
// o endereço da tabela muda, o aparelho não relê nada; aqui também não.
void VdpMd::sat_mudou(uint32_t end) {
    const uint32_t h40 = e_.reg[12] & 1;
    const uint32_t base = (uint32_t)(e_.reg[5] & (h40 ? 0x7E : 0x7F)) << 9;
    const uint32_t o = end - base;
    if (o >= (h40 ? 640u : 512u) || (o & 4)) return;
    Sprite& s = e_.sat[o >> 3];
    const uint8_t* p = e_.vram + (end & 0xFFFE);
    if (o & 2) s.larg = p[0] >> 2 & 3, s.alt = p[0] & 3, s.elo = p[1] & 0x7F;
    else s.y = (uint16_t)((p[0] & 3) << 8 | p[1]);
}

void VdpMd::esc_cram(uint32_t i, uint16_t v) {
    v &= 0x0EEE;
    if (e_.cram[i] == v) return;
    pre_mudanca();
    e_.cram[i] = v;
    cor(i);
}

void VdpMd::cor(uint32_t i) {
    // Níveis de cada canal medidos no aparelho (sombra, normal, realce), da tabela do ares.
    static const uint8_t nivel[3][8] = {{0, 29, 52, 70, 87, 101, 116, 130},
                                        {0, 52, 87, 116, 144, 172, 206, 255},
                                        {130, 144, 158, 172, 187, 206, 228, 255}};
    const uint32_t c = e_.cram[i];
    for (int m = 0; m < 3; m++)
        rgb_[m][i] = (uint32_t)nivel[m][c >> 1 & 7] << 16 | (uint32_t)nivel[m][c >> 5 & 7] << 8 | nivel[m][c >> 9 & 7];
}

// ------------------------------------------------------------------ imagem

void VdpMd::preparar_linha() {
    e_.linha_h40 = e_.reg[12] & 1;
    saida_ = nullptr;
    desenhado_ = 1000;
    if (e_.v >= (e_.v30 ? 240 : 224)) return;
    int y = e_.v;
    if (e_.entrelaca) y = y * 2 + e_.campo;
    saida_ = tela_[atual_] + y * kLargura;
    desenhado_ = 0;
    sprites();
    if (sem_imagem) saida_ = nullptr, desenhado_ = 1000;   // os sprites acima ainda dizem a colisão e o estouro
}

void VdpMd::pre_mudanca() {
    if (desenhado_ >= largura_linha()) return;
    desenhar_ate(std::clamp((int)hc() * 2 - 12, 0, largura_linha()));
}

// Dois blocos de 8 pixels a partir da entrada da tabela de nomes.
inline void VdpMd::blocos(uint8_t* p, uint32_t ent, uint32_t y) const {
    const bool dobro = im2();
    uint32_t linha = y & (dobro ? 15 : 7);
    if (ent & 0x1000) linha ^= dobro ? 15 : 7;
    const uint32_t end = (((ent & 0x7FF) << (dobro ? 6 : 5)) + linha * 4) & 0xFFFF;
    const uint8_t* v = e_.vram + end;
    uint32_t d = (uint32_t)v[0] << 24 | (uint32_t)v[1] << 16 | (uint32_t)v[2] << 8 | v[3];
    const uint8_t prio = (ent >> 9) & 0x40, pal = (ent >> 9) & 0x30;
    if (!d) {
        std::memset(p, prio, 8);
        return;
    }
    if (ent & 0x800) d = virar(d);
    for (int k = 0; k < 8; k++, d <<= 4) {
        const uint8_t c = (uint8_t)(d >> 28);
        p[k] = c ? (uint8_t)(prio | pal | c) : prio;
    }
}

// qual: 0 = A, 1 = B. `buf` tem 32 pixels de folga antes do pixel 0.
void VdpMd::camada(int qual, uint8_t* buf, int x0, int x1) {
    const bool dobro = im2();
    const uint32_t base = qual ? (uint32_t)(e_.reg[4] & 7) << 13 : (uint32_t)(e_.reg[2] & 0x38) << 10;
    static const uint8_t masc[4] = {0, 7, 0xF8, 0xFF};
    const uint32_t hsc = (((uint32_t)(e_.reg[13] & 0x3F) << 10) + ((e_.v & masc[e_.reg[11] & 3]) << 2) + (qual ? 2 : 0)) & 0xFFFE;
    const uint32_t hs = (uint32_t)(e_.vram[hsc] << 8 | e_.vram[hsc | 1]) & 0x3FF;
    uint32_t lm = 32u * (1 + (e_.reg[16] & 3)) - 1, am = 32u * (1 + (e_.reg[16] >> 4 & 3)) - 1;
    if ((e_.reg[16] >> 4 & 3) == 2) am = 127 & ~64u;
    if ((e_.reg[16] & 3) == 2) lm = 31, am = 0;
    const int fino = hs & 15;
    const bool por_coluna = e_.reg[11] & 4;
    uint32_t yb = e_.v;
    if (dobro) yb = yb << 1 | e_.campo;
    for (int b = (x0 - fino) >> 4; b * 16 + fino < x1; b++) {
        uint32_t vs;
        if (!por_coluna) vs = e_.vsram[qual];
        else if (b < 0) vs = e_.linha_h40 ? e_.vsram[38] & e_.vsram[39] : 0;  // defeito conhecido do aparelho
        else vs = e_.vsram[(b * 2 + qual) % 40];
        const uint32_t y = yb + vs;
        const uint32_t ty = (y >> (dobro ? 4 : 3)) & am;
        const uint32_t tx = (uint32_t)(b * 16 - (int)(hs & ~15u)) >> 3;
        uint8_t* p = buf + b * 16 + fino;
        for (uint32_t k = 0; k < 2; k++) {
            const uint32_t a = (base + ((ty * (lm + 1) + ((tx + k) & lm)) * 2 & 0x1FFF)) & 0xFFFE;
            blocos(p + 8 * k, (uint32_t)(e_.vram[a] << 8 | e_.vram[a | 1]), y);
        }
    }
}

void VdpMd::janela(uint8_t* buf, int x0, int x1) {
    const bool dobro = im2();
    const uint32_t base = (uint32_t)(e_.reg[3] & (e_.linha_h40 ? 0x3C : 0x3E)) << 10;
    const uint32_t largura = e_.linha_h40 ? 64 : 32;
    uint32_t y = e_.v;
    if (dobro) y = y << 1 | e_.campo;
    const uint32_t ty = (y >> (dobro ? 4 : 3)) & 31;
    for (int x = x0 & ~7; x < x1; x += 8) {
        const uint32_t a = (base + ((ty * largura + ((uint32_t)x >> 3)) * 2 & 0x1FFF)) & 0xFFFE;
        blocos(buf + x, (uint32_t)(e_.vram[a] << 8 | e_.vram[a | 1]), y);
    }
}

void VdpMd::sprites() {
    const bool dobro = im2();
    const int larg = largura_linha();
    std::memset(spr_, 0, sizeof spr_);
    if (!ligada()) return;
    const uint32_t max_lista = e_.linha_h40 ? 80 : 64, max_linha = e_.linha_h40 ? 20 : 16;
    const int max_celulas = e_.linha_h40 ? 40 : 32;
    const uint32_t base = (uint32_t)(e_.reg[5] & (e_.linha_h40 ? 0x7E : 0x7F)) << 9;
    uint32_t y = e_.v + 128u;
    if (dobro) y = y << 1 | e_.campo;
    const uint32_t my = dobro ? 1023 : 511;

    uint8_t vis[20];
    uint32_t n = 0, elo = 0;
    for (uint32_t k = 0; k < max_lista; k++) {
        const Sprite& s = e_.sat[elo];
        const uint32_t sy = s.y & my, alt = (uint32_t)(s.alt + 1) << (dobro ? 4 : 3);
        if (y >= sy && y < sy + alt) {
            if (n == max_linha) {
                e_.estouro = 1;
                break;
            }
            vis[n++] = (uint8_t)elo;
        }
        elo = s.elo;
        if (!elo || elo >= max_lista) break;
    }

    int celulas = 0;
    bool mascara = false, cheio = false;
    for (uint32_t k = 0; k < n && !cheio; k++) {
        const Sprite& s = e_.sat[vis[k]];
        const uint8_t* p = e_.vram + ((base + vis[k] * 8u + 4) & 0xFFFF);
        const uint32_t d2 = (uint32_t)(p[0] << 8 | p[1]);
        const uint32_t x = (uint32_t)(p[2] << 8 | p[3]) & 0x1FF;
        if (e_.mascara_ant && x == 0) mascara = true;
        const uint32_t alt = (uint32_t)(s.alt + 1) << (dobro ? 4 : 3), nl = s.larg + 1u;
        uint32_t ly = y - (s.y & my);
        if (d2 & 0x1000) ly = alt - 1 - ly;
        ly &= dobro ? 63 : 31;
        const uint32_t bloco = dobro ? 64 : 32;
        const uint32_t end = ((d2 & 0x7FF) * bloco) + (ly >> (dobro ? 4 : 3)) * bloco + (ly & (dobro ? 15 : 7)) * 4;
        const uint8_t attr = (uint8_t)((d2 >> 9 & 0x40) | (d2 >> 9 & 0x30));
        for (uint32_t c = 0; c < nl; c++) {
            if (celulas++ >= max_celulas) {
                e_.estouro = 1;
                cheio = true;
                break;
            }
            if (mascara) continue;
            const uint32_t col = d2 & 0x800 ? nl - 1 - c : c;
            const uint8_t* v = e_.vram + ((end + col * (s.alt + 1u) * bloco) & 0xFFFC);
            uint32_t d = (uint32_t)v[0] << 24 | (uint32_t)v[1] << 16 | (uint32_t)v[2] << 8 | v[3];
            if (!d) continue;
            if (d2 & 0x800) d = virar(d);
            for (uint32_t i = 0; i < 8; i++, d <<= 4) {
                const uint32_t px = (x + c * 8 + i - 128) & 511;
                const uint8_t cc = (uint8_t)(d >> 28);
                if (!cc) continue;
                if (spr_[px] & 15) {
                    if ((int)px < larg) e_.colisao = 1;
                } else {
                    spr_[px] = attr | cc;
                }
            }
        }
        if (x && !cheio) e_.mascara_ant = 1;
    }
    if (celulas < max_celulas) e_.mascara_ant = 0;
}

void VdpMd::desenhar_ate(int x1) {
    const int x0 = desenhado_;
    if (!saida_ || x1 <= x0) return;
    desenhado_ = x1;
    const uint32_t fundo = e_.reg[7] & 63;
    if (!ligada()) {
        std::fill(saida_ + x0, saida_ + x1, rgb_[1][fundo]);
        return;
    }
    uint8_t ba[32 + 320 + 32], bb[32 + 320 + 32];
    uint8_t *a = ba + 32, *b = bb + 32;
    // Janela no lugar da camada A.
    int j0 = 0, j1 = 0;
    const int hoff = std::min((e_.reg[17] & 31) * 16, largura_linha());
    const int voff = (e_.reg[18] & 31) * 8;
    if ((e_.v < voff) != ((e_.reg[18] & 0x80) != 0)) j1 = largura_linha();
    else if (e_.reg[17] & 0x80) j0 = hoff, j1 = largura_linha();
    else j1 = hoff;
    if (j0 > x0 || j1 < x1) camada(0, a, x0, x1);
    if (std::max(j0, x0) < std::min(j1, x1)) janela(a, std::max(j0, x0), std::min(j1, x1));
    camada(1, b, x0, x1);

    const uint8_t* s = spr_;
    uint32_t* o = saida_;
    if (!(e_.reg[12] & 8)) {
        const uint32_t* pal = rgb_[1];
        for (int x = x0; x < x1; x++) {
            const uint32_t pa = a[x], pb = b[x], ps = s[x];
            uint32_t c = fundo;
            if (pb & 15) c = pb;
            if ((pa & 15) && !((pb & 0x40) && (pb & 15) && !(pa & 0x40))) c = pa;
            if ((ps & 15) && ((ps & 0x40) || !((c & 0x40) && (c & 15)))) c = ps;
            o[x] = pal[c & 63];
        }
    } else {  // sombra e realce
        for (int x = x0; x < x1; x++) {
            const uint32_t pa = a[x], pb = b[x], ps = s[x];
            uint32_t c = fundo;
            if (pb & 15) c = pb;
            if ((pa & 15) && !((pb & 0x40) && (pb & 15) && !(pa & 0x40))) c = pa;
            uint32_t modo = (pa | pb) >> 6 & 1;
            if ((ps & 15) && ((ps & 0x40) || !((c & 0x40) && (c & 15)))) {
                const uint32_t cs = ps & 63;
                if (cs == 0x3E) modo++;
                else if (cs == 0x3F) modo = 0;
                else {
                    if (cs == 0x0E || cs == 0x1E || cs == 0x2E) modo = 1;
                    else modo |= ps >> 6 & 1;
                    c = ps;
                }
            }
            o[x] = rgb_[modo][c & 63];
        }
    }
    if ((e_.reg[0] & 0x20) && x0 < 8) std::fill(o + x0, o + std::min(x1, 8), rgb_[1][fundo]);
}

}  // namespace rhemu::sega
