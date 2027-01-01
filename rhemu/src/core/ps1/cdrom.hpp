// RH-Emu — CD-ROM do PlayStation (S4b, D-84): comandos, respostas, busca, leitura, faixas de áudio e XA-ADPCM. As
// regras e os tempos vêm do ares (ISC, third_party/ares/ORIGEM.md); aqui o tempo anda de evento em evento.
#pragma once
#include <cstdint>
#include <initializer_list>

#include "disco.hpp"
#include "irq.hpp"
#include "mdec.hpp"  // Fila
#include "spu.hpp"   // SomDoCd

namespace rhemu::ps1 {

class Cdrom final : public SomDoCd {
public:
    enum Busca : uint8_t { SemBusca, BuscaL, BuscaP };
    enum Depois : uint8_t { DepoisNada, DepoisLe, DepoisToca };
    struct Resposta {
        uint8_t tipo;  // 0 = nenhuma; 1..5 = INT
        uint8_t n, d[16];
    };
    template <unsigned N> struct Som {  // amostras prontas a 44,1 kHz
        int16_t d[N][2];
        uint32_t ini, n;
        bool por(int32_t l, int32_t r) {
            if (n >= N) return false;
            int16_t* p = d[(ini + n++) % N];
            p[0] = (int16_t)l, p[1] = (int16_t)r;
            return true;
        }
    };
    struct Estado {
        uint64_t t;
        // unidade
        int32_t lba, pedido;
        bool pedido_novo;
        uint8_t setor[2352], q[10];
        uint8_t modo;
        bool cab_valido, em_espera, primeiro;
        uint8_t atraso_cab;
        uint32_t lidos, buscando, espera_busca;
        uint16_t tentativas;
        Busca busca;
        Depois depois;
        // status
        bool erro, motor, erro_busca, erro_id, aberto, lendo, tocando;
        int8_t direcao;             // −1 volta, 1 avança
        // comandos
        int32_t conta_cmd;
        bool cmd_andando;
        uint8_t cmd;
        bool segunda;
        uint8_t cmd2, sessao;
        int32_t conta2;
        Fila<uint8_t, 16> param;
        uint8_t resp[16];
        uint32_t resp_lidos, resp_n;
        Resposta adiada[3];         // 0 = confirmação/fim/erro, 1 = completo, 2 = setor pronto
        int32_t conta_adiada;
        uint8_t irq, irq_liga;      // INT atual (0 = nenhuma)
        // dados
        uint8_t dados[2340];
        uint16_t dados_n, dados_p;
        bool pede_dados, carregado;
        uint8_t indice;
        int32_t conta_setor, conta_rel;
        // som
        bool mudo, mudo_xa;
        uint8_t vol[4], vol_novo[4];
        int32_t pico;
        uint8_t filtro_arq, filtro_canal, xa_arq, xa_canal;
        bool xa_ativo;
        int32_t xa_ant[4];
        int16_t anel[2][32];
        uint32_t anel_p, anel_fase;
        Som<588 * 4> cdda;
        Som<16384> xa;
    } e{};
    Disco disco;
    char regiao_bios = 'A';
    bool rapido = false;

    explicit Cdrom(Irq& i) : irq_(i) {}
    void reiniciar();
    void andar(uint64_t t);
    uint64_t proximo() const;      // próximo evento (interrupção, setor)
    uint8_t ler(uint32_t reg, uint64_t t);
    void escrever(uint32_t reg, uint8_t v, uint64_t t);
    bool pode_dma() const { return e.pede_dados && e.carregado && e.dados_p < e.dados_n; }
    uint32_t dma_ler();
    void amostra(int32_t& l, int32_t& r) override;
    void abrir_tampa();            // tira o disco
    void fechar_tampa();           // com o que estiver em `disco`

private:
    // D-479: com a leitura rápida, o setor de dados chega em um quarto do tempo, e só depois de o jogo ter visto o anterior. Música e
    // vídeo (faixas de áudio e XA) ficam na velocidade do disco: é o som que marca o tempo deles.
    int32_t periodo() const {
        const int32_t p = 451584 >> (e.modo >> 7);
        return rapido && !(e.modo & 0x41) && !e.tocando && !e.irq && !e.adiada[2].tipo ? p / 4 : p;
    }
    uint32_t passo_max() const;
    void passo(uint32_t c);
    void relatorio();
    uint8_t status() const;
    void responder(uint8_t tipo, std::initializer_list<int> d);
    void responder(const Resposta& r);
    void entregar(const Resposta& r);
    void soltar_adiadas();
    void linha_irq();
    void ok();
    void falha(uint8_t cod);
    void executar();
    void segunda_resposta();
    void teste();
    void ler_n();
    void comecar_busca(Busca b, Depois d);
    void setor();
    void sub_q();
    void fim_da_busca();
    void ler_setor();
    void parar_busca();
    uint32_t distancia() const;
    uint8_t dado();
    void xa_zerar();
    void xa_setor();
    void xa_amostra(int16_t l, int16_t r);
    Irq& irq_;
};

}  // namespace rhemu::ps1
