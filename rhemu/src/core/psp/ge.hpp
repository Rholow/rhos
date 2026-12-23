// RH-Emu — PSP: o processador gráfico GE (S5, D-87 e D-89). As listas de comandos rodam aqui; vértices, luzes, curvas e
// texturas viram triângulos da camada comum (core/g3d), que desenha por software ou pela GPU.
#pragma once
#include <memory>
#include <unordered_map>
#include <vector>

#include "../g3d/g3d.hpp"
#include "psp.hpp"

namespace rhemu::psp {

enum EstadoLista : uint8_t { LstNada, LstFila, LstRodando, LstParada, LstPronta };
struct Lista {
    uint32_t ini = 0, pc = 0, stall = 0, base = 0, contexto = 0, pilha_jogo = 0, sinal_arg = 0;
    int cb = -1;
    uint8_t estado = LstNada, comecou = 0, sinal = 0, quebrada = 0, presa = 0, pausa_pedida = 0, no_tratador = 0;
    uint32_t np = 0;
    struct { uint32_t pc, base; } pilha[32] = {};
};
struct CallbackGe {
    uint32_t sinal = 0, sinal_arg = 0, fim = 0, fim_arg = 0;
    uint8_t usado = 0;
};

struct Ge {
    explicit Ge(Psp& p);
    void reiniciar();
    void evento(uint32_t p);
    void arq(Arq& a);

    // Listas.
    Lista l[64];
    CallbackGe cbs[16];
    std::vector<int> fila;      // a primeira é a atual
    uint32_t prox_id = 0, traducao = 0x400;
    uint64_t t_ge = 0;          // até quando o GE está ocupado
    uint8_t espera_evento = 0;  // parado até a interrupção marcada
    int enfileirar(bool cabeca);
    void rodar();
    void comecar(Lista& q);
    void terminou(int id);
    uint32_t estado(int id) const;
    uint32_t estado_geral() const;
    void acordar_esperas();
    void contexto(uint32_t e, bool salvar);

    // Registradores.
    uint32_t cmd[256] = {};
    float osso[96] = {}, mundo[12] = {}, camera[12] = {}, proj[16] = {}, mtex[12] = {};
    uint8_t n_osso = 0, n_mundo = 0, n_camera = 0, n_proj = 0, n_mtex = 0;
    uint32_t vaddr = 0, iaddr = 0;
    uint8_t fora_da_tela = 0, prim_ant = 0;
    uint8_t clut[1024] = {};

    std::unique_ptr<g3d::Desenhista> d;
    void usar(std::unique_ptr<g3d::Desenhista> novo) { d = std::move(novo), sujo = true; }

private:
    struct VertLido {
        float p[3], n[3], uv[2];
        uint32_t cor;
        float peso[8];
    };
    struct VertRec {
        float x, y, z, w, u, v, neb;
        uint32_t cor, cor2;
    };
    struct FormatoVert {
        uint32_t tam = 0, o_uv = 0, o_cor = 0, o_n = 0, o_p = 0, um = 0;
        uint8_t uv = 0, cor = 0, n = 0, p = 0, peso = 0, idx = 0, pesos = 1, morfo = 1;
        bool direto = false;
    };
    struct Guardada {
        std::vector<uint32_t> px;
        uint32_t larg = 0, alt = 0, versao = 0, id = 0;
        uint64_t resumo = 0;
        uint32_t epoca = 0, uso = 0;
    };
    Psp& p;
    bool sujo = true;
    g3d::Estado e;
    g3d::Textura tex;
    std::unordered_map<uint64_t, Guardada> cache;
    uint32_t epoca = 1, prox_tex = 1;
    uint64_t clut_resumo = 0;
    std::vector<g3d::Vertice> saida;
    std::vector<VertRec> verts;
    float tex_escala[2] = {1, 1}, uv_ant[2] = {};
    uint64_t custo = 0;

    bool executar(Lista& q, uint32_t op);
    void preparar();
    void preparar_textura();
    FormatoVert formato() const;
    void ler_vertice(const FormatoVert& f, const uint8_t* b, VertLido& v) const;
    static bool fora_dos_lados(std::initializer_list<const VertRec*> v);
    VertRec transformar(const FormatoVert& f, const VertLido& v) const;
    void iluminar(const float pos[3], const float n[3], uint32_t cor, uint32_t& c1, uint32_t& c2) const;
    bool ler_vertices(uint32_t n, std::vector<VertLido>& s, FormatoVert& f);
    void primitiva(uint32_t tipo, uint32_t n);
    void montar(uint32_t tipo, const FormatoVert& f);
    void tri(const VertRec& a, const VertRec& b, const VertRec& c, bool inverte, bool direto, bool culling = true);
    void emitir(const VertRec& a, bool direto);
    void mandar(g3d::Prim q);
    void curva(bool spline);
    void caixa(uint32_t n);
    void copiar_bloco();
    void carregar_clut();
    // O endereço da parada pode vir pelo espelho sem cache.
    static bool parou_em(const Lista& q) { return ((q.pc ^ q.stall) & 0x0FFFFFFF) == 0; }
    uint32_t end_rel(const Lista& q, uint32_t v) const { return ((cmd[0x10] & 0x0F0000) << 8 | (v & 0xFFFFFF)) + q.base; }
};

}  // namespace rhemu::psp
