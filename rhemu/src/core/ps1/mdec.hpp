// RH-Emu — MDEC do PlayStation (S4b, D-84): o descompressor dos vídeos. A conta (IDCT, cores) e as filas vêm do ares
// (ISC, third_party/ares/ORIGEM.md); aqui ele só anda quando alguém olha ou quando um bloco fica pronto.
#pragma once
#include <cstdint>

namespace rhemu::ps1 {

template <class T, unsigned N> struct Fila {
    T d[N];
    uint16_t ini, n;
    bool vazia() const { return n == 0; }
    bool cheia() const { return n == N; }
    void por(T v) {
        if (n < N) d[(ini + n++) % N] = v;
    }
    T tirar() {
        if (!n) return T{};
        const T v = d[ini];
        ini = (uint16_t)((ini + 1) % N);
        n--;
        return v;
    }
    void limpar() { ini = n = 0; }
};

class Mdec {
public:
    enum Modo : uint8_t { Parado, Decodificar, Quantizacao, Escala, Esvaziar };
    enum Fase : uint8_t { Comeco, Entrada, EsperaCor, Conta, Transformar, Saida, Fim };
    struct Estado {
        uint64_t t;
        Fila<uint16_t, 64> ent, lote;
        Fila<uint32_t, 32> sai;
        Fila<uint32_t, 48> esp;     // esperando lugar na fila de saída
        Fila<uint32_t, 48> bloco;   // o bloco que acabou de ser convertido
        uint32_t restante, resta_dec;
        bool nada;                  // último comando desconhecido
        uint16_t nada_valor;
        uint8_t bloco_visto, bloco_dec;
        bool bit15, com_sinal, pede_saida, pede_entrada;
        uint8_t prof;
        Modo modo;
        Fase fase;
        uint32_t pos, palavra;
        // bloco que está chegando
        int16_t coef[64];
        uint8_t pre_bloco, pre_ind, pre_q;
        bool pre_comecou, pre_pronto;
        uint8_t luma[64], croma[64];
        int16_t escala[64];
        int16_t b[6][64];           // Y0..Y3, Cr, Cb
        uint32_t pontos[256];
    } e{};

    void reiniciar();
    void andar(uint64_t t);
    uint64_t proximo() const { return bloqueado_ ? ~0ull : e.t + 1; }  // o próximo passo da conta
    uint32_t ler(uint32_t end, uint64_t t);
    void escrever(uint32_t end, uint32_t v, uint64_t t);
    bool pode_ler() const { return e.pede_saida && (e.modo == Esvaziar ? e.sai.n > 1 : e.sai.n >= 26); }
    bool pode_escrever() const { return e.pede_entrada && !e.ent.cheia() && e.lote.vazia() && e.restante; }
    uint32_t endereco_dma(uint32_t end) const;
    void estado_mudou() { bloqueado_ = false; }

private:
    uint32_t passo();  // 0 = nada a fazer até alguém mexer
    void entrada();
    void buscar();
    bool palavra(uint16_t& v);
    void encher();
    bool esvaziar_bloco();
    int16_t* atual() { return e.prof < 2 ? e.b[0] : e.b[e.bloco_dec]; }
    void converter(uint32_t bx, uint32_t by);
    void por_bloco(uint32_t bx, uint32_t by);
    void zerar();
    bool bloqueado_ = true;
};

}  // namespace rhemu::ps1
