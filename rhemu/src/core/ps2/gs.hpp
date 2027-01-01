// RH-Emu — Graphics Synthesizer do PS2 (S6, D-104): GIF, registradores, transferências e a montagem das primitivas.
// O desenho em si é de um Desenhista: o de software (gs_software.cpp, a referência exata) ou o da placa de vídeo
// (gs_gpu.cpp + gs.comp, um sombreador só). Os dois fazem as mesmas contas inteiras sobre a mesma memória de 4 MB.
#pragma once
#include <cstdint>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../arq.hpp"
#include "../otimiza.hpp"

namespace rhemu::ps2 {

constexpr uint32_t kVram = 4u << 20;

// O estado que uma primitiva usa, já em palavras: é o mesmo bloco que vai para o sombreador.
struct EstadoGs {
    uint32_t fbp, fbw, fpsm, fbmsk;             // base em blocos (256 bytes), largura em 64 pixels
    uint32_t zbp, zpsm, zmsk, prim;             // prim: bits do PRIM (IIP 3, TME 4, FGE 5, ABE 6, AA1 7, FST 8)
    uint32_t test_lo, alpha_lo, fix, pabe;      // TEST e ALPHA como no registrador; FIX
    uint32_t fba, colclamp, dthe, fogcol;
    uint32_t tex0_lo, tex0_hi, tex1_lo, tex1_k; // TEX0; TEX1 (bits baixos) e K
    uint32_t clamp_lo, clamp_hi, texa_lo, texa_hi;
    uint32_t mip[4];                            // MIPTBP1 e MIPTBP2
    uint32_t dimx_lo, dimx_hi, paleta, livre;   // paleta: índice da tabela de cores já pronta
    int32_t sx0, sx1, sy0, sy1;                 // SCISSOR
    bool operator==(const EstadoGs& o) const { return !std::memcmp(this, &o, sizeof *this); }
};
struct VerticeGs {
    int32_t x, y;           // 12.4, já sem o XYOFFSET
    uint32_t z;
    uint32_t rgba;
    float s, t, q;
    uint32_t uv;            // U 10.4 | V 10.4 << 16
    uint32_t fog;
};
static_assert(sizeof(EstadoGs) == 144 && sizeof(VerticeGs) == 36);

enum FormatoGs : uint32_t {
    PSMCT32 = 0, PSMCT24 = 1, PSMCT16 = 2, PSMCT16S = 10, PSMT8 = 19, PSMT4 = 20, PSMT8H = 27, PSMT4HL = 36, PSMT4HH = 44,
    PSMZ32 = 48, PSMZ24 = 49, PSMZ16 = 50, PSMZ16S = 58,
};
// Endereço de um pixel em meios bytes. `bp` em blocos de 256 bytes, `bw` em 64 pixels.
uint32_t endereco_gs(uint32_t psm, uint32_t bp, uint32_t bw, uint32_t x, uint32_t y);
uint32_t bits_gs(uint32_t psm);
// Uma linha de um desenho na memória: endereco_gs(psm, bp, bw, x, y) == (base + x_[x]) & máscara, em meios bytes.
struct FormaGs {   // um formato: a soma que cada x e cada y dão ao endereço (montadas uma vez, em gs.cpp)
    uint32_t x[2][2048], y[128];
    uint32_t alt = 0, meia = 0;   // log2 das linhas de uma página; 1 = páginas de 128 pontos, com metade da largura
};
extern const FormaGs* const formas_gs;
extern const uint8_t forma_gs[64];
struct LinhaGs {
    const uint32_t* x_ = nullptr;
    uint32_t base = 0;
    void por(uint32_t psm, uint32_t bp, uint32_t bw, uint32_t y) {
        const FormaGs& f = formas_gs[forma_gs[psm & 63]];
        x_ = f.x[f.meia & (y >> 1 ^ y >> 2)];
        base = (bp << 9) + ((y >> f.alt) * (bw >> f.meia) << 14) + f.y[y & ((1u << f.alt) - 1)];
    }
    uint32_t em(uint32_t x) const { return (base + x_[x & 2047]) & (2 * kVram - 1); }
};
inline uint32_t abrir16_gs(uint32_t v) { return (v & 0x1F) << 3 | (v & 0x3E0) << 6 | (v & 0x7C00) << 9 | (v & 0x8000) << 16; }

// Primitiva pronta para desenhar, a mesma para os dois desenhistas: cada um só passa pelos pixels dela.
struct PrimGs {
    int32_t tipo = 0, estado = 0;               // 0 ponto, 1 linha, 3 triângulo, 6 retângulo
    int32_t x0 = 0, y0 = 0, x1 = -1, y1 = -1;   // com as pontas, já dentro da tesoura
    int32_t a[3] = {}, b[3] = {}, c[3] = {};    // dentro: a*x + b*y + c >= 0. Linha: a[0] = eixo
    float r[3] = {}, g[3] = {}, bl[3] = {}, al[3] = {}, fog[3] = {}, s[3] = {}, t[3] = {}, q[3] = {};  // valor no canto, d/dx, d/dy
    uint32_t z = 0;
    float dz[3] = {};
    float ini = 0, inc = 0;                     // linha
    int32_t sobra[1] = {};
};
static_assert(sizeof(PrimGs) % 4 == 0);
bool preparar_gs(const EstadoGs& e, const VerticeGs* v, int tipo, PrimGs& p);

struct ImagemGs {   // uma imagem que o jogo está mandando para a memória do GS, e onde ela está
    uint32_t bp = 0, bw = 0, psm = 0, x0 = 0, y0 = 0, l = 0, a = 0, tx = 0, ty = 0, resto = 0, bits = 0;
};
void escrever_imagem(uint8_t* m, ImagemGs& i, const uint8_t* d, uint32_t bytes);
// Pedaço da memória que as linhas y0..y1 de um desenho tocam, em bytes.
void faixa_gs(uint32_t psm, uint32_t bp, uint32_t bw, uint32_t y0, uint32_t y1, uint32_t largura, uint32_t& ini, uint32_t& n);

class Desenhista {
public:
    virtual ~Desenhista() = default;
    virtual const char* nome() const = 0;
    virtual void primitiva(const EstadoGs& e, const VerticeGs* v, int tipo) = 0;
    virtual uint32_t paleta(const uint32_t* cores) = 0;                            // guarda 256 cores e devolve o índice
    // A memória do GS para o processador, com o que já foi desenhado naquele pedaço (em bytes; pode passar do fim e voltar).
    virtual uint8_t* para_cpu(bool vai_escrever, uint32_t ini, uint32_t n) = 0;
    // D-480: a mesma memória sem esperar por desenho nenhum: o que houver lá, do quadro anterior.
    virtual const uint8_t* sem_esperar(uint32_t ini, uint32_t n) { return para_cpu(false, ini, n); }
    virtual void imagem(ImagemGs& i, const uint8_t* d, uint32_t bytes, uint32_t ini, uint32_t n) { escrever_imagem(para_cpu(true, ini, n), i, d, bytes); }
    virtual void fim_do_quadro() {}
    virtual bool falhou() const { return false; }      // a placa parou de responder: quem usa troca de desenhista
    virtual bool pela_placa() const { return false; }
    virtual bool copia_desenhando() const { return pela_placa(); }  // copiar dentro da memória do GS sai mais barato desenhando
    virtual std::string texto() const { return {}; }   // para o Status: em que thread ele está
    // D-446: outro desenhista na mesma memória. Os dois recebem os mesmos comandos, cada um na sua thread, e cada um pinta as faixas de
    // linhas dele. Nulo: este não se divide. so_metade(), só para medir: pinta as faixas da primeira metade, sem a outra.
    virtual std::unique_ptr<Desenhista> metade() { return nullptr; }
    virtual void so_metade() {}
    virtual void soltar(bool) {}                       // só para medir: nada é pintado
    uint64_t pixels = 0, envios = 0, esperas = 0;
};
std::unique_ptr<Desenhista> desenhista_software(bool rapido = true);   // sem `rapido`, pixel por pixel: a referência dos testes
std::unique_ptr<Desenhista> desenhista_na_fila(std::unique_ptr<Desenhista> d, bool duas = true);   // o mesmo, noutra thread (gs_fila.hpp)
std::unique_ptr<Desenhista> desenhista_gpu();   // nulo sem placa que sirva

struct TelaGs {
    uint32_t largura = 640, altura = 448;
    std::vector<uint32_t> pixels;
    bool ligada = false;
    bool preta() const { for (const uint32_t p : pixels) if (p & 0xFCFCFC) return false; return true; }   // para no primeiro ponto aceso
};

class Gs {
public:
    Gs();
    std::function<void()> interrupcao;                      // INTC 0
    std::function<uint32_t()> linha;                        // a linha da tela de agora, para o HSINT
    void trocar_desenhista(std::unique_ptr<Desenhista> d);  // leva a memória junto
    void reiniciar();
    uint32_t gif(int caminho, const uint8_t* d, uint32_t qwc, bool um_pacote = false);  // quantos blocos de 16 bytes usou
    bool no_meio(int caminho) const { return via_[caminho].laco > 0 || !via_[caminho].fim; }
    void soltar(int caminho) { via_[caminho] = {}; }
    uint32_t ler_priv(uint32_t a);
    void esc_priv(uint32_t a, uint32_t v);
    void crt(uint32_t entrelaca, uint32_t modo, uint32_t quadro) { entrelaca_ = entrelaca, modo_ = modo, por_quadro_ = quadro, priv_[2] = (entrelaca & 1) | (quadro & 1) << 1; }   // o SetGsCrt da BIOS também acerta o SMODE2
    uint32_t modo() const { return modo_; }
    void vsync(bool campo);                                 // começo do apagamento vertical
    void descarregar(uint8_t* d, uint32_t qwc);             // memória do GS -> EE (VIF1 ao contrário)
    void tela(TelaGs& t);
    bool tela_do_desenho(TelaGs& t);   // o desenho grande mais novo que não está preto, em vez da tela que o jogo mandou (D-438)
    std::string descrever() const;   // os registradores da tela, para o log: diz se o jogo já ligou a imagem
    uint8_t* vram(bool escrever = false) { return des_->para_cpu(escrever, 0, kVram); }
    Desenhista& desenhista() { return *des_; }
    // Prompt O: as opções do dono. Só se mexe nelas com a thread da VU1 parada (juntar).
    Otimiza* ot = nullptr;
    bool troca_a_tela(uint32_t a, uint32_t v) const;   // esta escrita muda o lugar que a tela mostra?
    void trocou_a_tela() { if (ot) ot->pulo.virou(), sujo_ = true, alvo_visto_ = ~0u; }
    bool pulou_tela();      // uma vez por quadro: a imagem que a tela mostraria não foi pintada (D-476)
    bool tela_igual();      // uma vez por quadro: nada mudou nela desde a última vez (D-483)
    void estado(Arq& a);
    uint64_t primitivas = 0, copias = 0;   // copias: imagens mandadas ou copiadas na memória do GS

private:
    struct Via { uint32_t laco = 0, regs = 0, n = 0, i = 0, modo = 0; uint64_t desc = 0; bool fim = true; uint32_t dado[4] = {}, tem = 0; };
    void reg(uint32_t r, uint64_t v);
    void empacotado(uint32_t r, const uint32_t* w);
    void vertice(uint32_t x, uint32_t y, uint32_t z, uint32_t fog, bool desenha);
    void montar();
    void carregar_paleta(uint64_t tex0);
    void imagem(const uint8_t* d, uint32_t bytes);
    void copiar();
    const EstadoGs& estado_atual();

    std::unique_ptr<Desenhista> des_;
    Via via_[4];
    uint64_t r_[0x80] = {};
    uint64_t priv_[32] = {};
    uint64_t siglblid_ = 0;
    uint32_t csr_ = 0, imr_ = 0xFF00, linha_limpa_ = 0;
    uint32_t modo_ = 2, entrelaca_ = 1, por_quadro_ = 0;
    struct Alvo { uint32_t bp = 0, bw = 0, psm = 0; int l = 0, a = 0; uint64_t vez = 0; };
    Alvo alvos_[8];       // os últimos lugares onde o jogo desenhou
    uint64_t vez_ = 0;
    uint32_t rgbaq_ = 0;
    float s_ = 0, t_ = 0, q_ = 1;
    VerticeGs fila_[3] = {};
    int nv_ = 0;
    EstadoGs est_{};
    bool sujo_ = true;
    uint32_t cbp_[2] = {~0u, ~0u}, paleta_idx_ = 0;
    uint16_t clut_[512] = {};
    uint32_t cores_[256] = {};
    bool paleta_suja_ = true;
    // transferência
    uint32_t tx_ = 0, ty_ = 0, resto_bits_ = 0, resto_ = 0;
    int trans_ = 3;
    // Prompt O
    bool fica_de_fora(const EstadoGs& e);
    bool toca_a_tela(uint32_t psm, uint32_t bp, uint32_t bw, uint32_t y0, uint32_t y1, uint32_t larg) const;
    void chegou_imagem(uint32_t bp, uint32_t l, uint32_t a);
    uint32_t alvo_visto_ = ~0u;
    bool de_fora_ = false, toca_ = false, mexeu_ = true;
    uint64_t tela_antes_[10] = {};
};
}  // namespace rhemu::ps2
