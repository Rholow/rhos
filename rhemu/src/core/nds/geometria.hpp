// RH-Emu — motor geométrico do Nintendo DS (D-126): a fila de comandos, as matrizes, a luz, o recorte e a lista de polígonos
// que o desenhista recebe no VBlank. Escrito aqui, pela documentação pública (GBATEK).
#pragma once
#include <cstdint>
#include <cstring>
#include <vector>

namespace rhemu::nds {

struct Vertice {          // já na tela
    int16_t x, y;
    int32_t z, w;         // profundidade de 24 bits e W inteiro
    int16_t cor[3], st[2];   // cor de 9 bits; textura com 4 bits de fração
    int16_t sobra = 0;       // o enchimento, sempre zero: o estado salvo sai igual
};
struct Poligono {
    uint32_t atrib, tex, pal;
    uint16_t v[10];
    uint8_t n, translucido, de_frente, sombra;   // sombra: 1 = máscara, 2 = desenho
    uint16_t grupo;       // das máscaras de sombra
    uint8_t ymin, ymax;   // [ymin, ymax)
};
// Tudo o que vale para o quadro inteiro.
struct Quadro3d {
    std::vector<Vertice> vertices;
    std::vector<Poligono> poligonos;   // na ordem de desenho
    bool por_w = false;
    uint32_t controle = 0, cor_fundo = 0, prof_fundo = 0, cor_nevoa = 0, desl_nevoa = 0, alfa_ref = 0;
    uint16_t borda[8] = {}, toon[32] = {};
    uint8_t nevoa[32] = {};
};

class Geometria {
public:
    static constexpr uint32_t kMaxPol = 2048, kMaxVert = 6144;
    void reiniciar();
    void registrador(uint32_t o, uint32_t v, uint32_t masc);   // 4000060h e 4000330h–40003BFh, 4000610h
    void fila(uint32_t v);                                     // 4000400h
    void porta(uint32_t o, uint32_t v);                        // 4000440h–40005FFh
    uint32_t ler(uint32_t o) const;
    void esc_situacao(uint32_t v, uint32_t masc);
    bool cheia() const { return e.troca && espera_.size() >= 256; }
    bool cabe_dma() const { return !e.troca || espera_.size() < 128; }
    bool irq() const { const uint32_t m = e.situacao >> 30; return m == 1 ? cabe_dma() : m == 2 && (!e.troca || espera_.empty()); }
    // No VBlank: se há uma troca pedida, monta o quadro em `q` e devolve true.
    bool vblank(Quadro3d& q);
    void guardar(std::vector<uint8_t>& d) const;
    bool repor(const uint8_t*& p, const uint8_t* fim);
    static void guardar(std::vector<uint8_t>& d, const Quadro3d& q);
    static bool repor(const uint8_t*& p, const uint8_t* fim, Quadro3d& q);

private:
    struct Matriz { int32_t m[16]; };
    struct Vert4 { int64_t p[4]; int32_t cor[3], st[2], onde; };   // onde: já está na lista de vértices (-1 = não)
    struct Item { uint32_t cmd, v; };
    void comando(uint32_t c, uint32_t v);
    void executar(uint32_t c, const uint32_t* p);
    void vertice();
    void fechar_poligono(Vert4* v, const uint8_t* ordem, int n);
    void luz();
    void recalcular() const;
    static void mult(Matriz& c, const Matriz& m);
    void por_matriz(const Matriz& m, bool carrega, bool escala = false);

    struct Estado {
        Matriz proj, pos, vet, tex, pilha_proj, pilha_pos[32], pilha_vet[32], pilha_tex;
        uint32_t modo, ponteiro, ponteiro_proj, ponteiro_tex, situacao;
        uint32_t pacote, falta, comando, nparam, param[32];
        uint32_t atrib, atrib_novo, tex_param, pal, primitiva, visor, um_ponto, controle, param_troca;
        int32_t vx, vy, vz, normal[3], s, t, s0, t0, cor[3];
        int32_t dif[3], amb[3], esp[3], emi[3], luz_cor[4][3], luz_vet[4][3];
        uint32_t tabela_brilho;
        uint8_t brilho[128];
        int32_t resultado_pos[4], resultado_vet[3];
        uint32_t cor_fundo, prof_fundo, cor_nevoa, desl_nevoa, alfa_ref;
        uint16_t borda[8], toon[32];
        uint8_t nevoa[32];
        uint32_t troca, por_w, manual, nv, primitiva_par;
        Vert4 lista[4];
    } e;
    mutable Matriz clip_;
    mutable bool clip_velha_ = true;
    std::vector<Item> espera_;     // comandos depois de um SwapBuffers
    std::vector<Vertice> verts_;
    std::vector<Poligono> pols_;
};

}  // namespace rhemu::nds
