// RH-Emu — PSP: o processador gráfico GE (S5, D-87 e D-89). As listas de comandos rodam aqui; vértices, luzes, curvas e
// texturas viram triângulos da camada comum (core/g3d), que desenha por software ou pela GPU.
#pragma once
#include <memory>
#include <unordered_map>
#include <vector>

#include "../otimiza.hpp"
#include "ge_fila.hpp"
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

constexpr uint8_t kSincroniza = 2;   // Lista::sinal: o último foi o 8, e o FINISH seguinte não termina a lista
constexpr uint8_t kEsperaFim = 2;    // Ge::espera_evento: a interrupção marcada é a do fim da lista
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
    int no_fim = -1;            // a lista cujo callback de fim está rodando
    uint8_t espera_evento = 0;  // parado até a interrupção marcada
    int enfileirar(bool cabeca);
    void rodar();
    void comecar(Lista& q);
    void terminou(int id);
    uint32_t estado(int id) const;
    uint32_t estado_geral() const;
    // O endereço da parada pode vir pelo espelho sem cache.
    static bool parou_em(const Lista& q) { return ((q.pc ^ q.stall) & 0x0FFFFFFF) == 0; }
    void acordar_esperas();
    void contexto(uint32_t e, bool salvar);

    // Registradores.
    uint32_t cmd[256] = {};
    float osso[96] = {}, mundo[12] = {}, camera[12] = {}, proj[16] = {}, mtex[12] = {};
    uint8_t n_osso = 0, n_mundo = 0, n_camera = 0, n_proj = 0, n_mtex = 0;
    uint32_t vaddr = 0, iaddr = 0;
    uint8_t fora_da_tela = 0, prim_ant = 0;
    uint8_t clut[1024] = {};

    // Quem pinta, na segunda thread de vídeo (D-403). Com desenho pendente, as páginas da memória de vídeo ficam trancadas para a
    // CPU, e quem for ler ou escrever nela pelas funções do sistema passa por Psp::ptr: os dois esperam em vram_pronta().
    DesenhoNaFila d;
    void usar(std::unique_ptr<g3d::Desenhista> novo) { vram_pronta(), d.usar(std::move(novo)), sujo = true; }
    void vram_pronta();
    bool pinta_em(uint32_t o, uint32_t n) const;   // há desenho pendente nestes bytes da memória de vídeo?
    void fim_do_quadro();
    // Prompt O: as opções do dono. O núcleo diz qual endereço da memória de vídeo está na tela (ot->pulo.mostra).
    Otimiza* ot = nullptr;
    // Para o log e a rede de segurança da imagem (D-568): só contas, fora do estado salvo.
    uint64_t listas = 0, primitivas = 0;
    struct { uint32_t end = 0, passo = 0, formato = 0; } ultimo;   // onde foi o último desenho do tamanho da tela
    std::string situacao() const;
    void video_thread(bool sim) { vram_pronta(), d.fila.ligar(sim); }
    void video_desenho(bool sim) { vram_pronta(), d.fila.soltar(!sim), tercos_antes = d.tercos(); }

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
        uint32_t conferida = 0, calma = 0;   // D-481: em que quadro foi conferida, e quantas vezes seguidas estava igual
    };
    Psp& p;
    bool sujo = true;
    g3d::Estado e;
    g3d::Alvo alvo;
    g3d::Textura tex;
    std::unordered_map<uint64_t, Guardada> cache;
    uint32_t epoca = 1, prox_tex = 1;
    uint64_t clut_resumo = 0;
    std::vector<g3d::Vertice> saida;
    std::vector<VertRec> verts;
    float tex_escala[2] = {1, 1}, uv_ant[2] = {};
    uint64_t custo = 0;
    uint32_t quadros = 0;
    // D-476 e D-478: o desenho que fica de fora gasta o tempo que os outros gastaram, na média por vértice.
    uint64_t vertices_pintados = 0, custo_pintado = 0;
    bool fica_de_fora() const;
    uint64_t custo_medio(uint64_t n) const;
    // O tempo do GE conta os pixels pintados, que a outra thread ainda está contando: cada trecho de lista guarda o que falta.
    struct Trecho { uint64_t t, fixo, tercos; };
    static constexpr uint32_t kTrechos = 256;
    Trecho trechos[kTrechos];
    uint32_t n_trechos = 0;
    uint64_t tercos_antes = 0;
    void fechar_trecho(uint64_t fixo);
    void acertar_tempo();
    // Onde há desenho pendente na memória de vídeo.
    struct Faixa { uint32_t ini, fim; };
    std::vector<Faixa> pintando;
    uint32_t idade = 0;
    bool faixa_nova = true;
    void prender_vram();
    const uint8_t* ler_mem(uint32_t e, uint32_t n);   // o que o GE lê: só espera se for um lugar que está sendo pintado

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
    uint32_t end_rel(const Lista& q, uint32_t v) const { return ((cmd[0x10] & 0x0F0000) << 8 | (v & 0xFFFFFF)) + q.base; }
};

}  // namespace rhemu::psp
