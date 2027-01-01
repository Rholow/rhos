// RH-Emu — RDP do Nintendo 64 (Prompt 5 da v0.3, D-124): lê a lista de comandos, cuida da TMEM e monta as linhas de cada
// forma; quem pinta é um DesenhistaRdp. A conta de um ponto está em rdp_conta.inc e é a mesma no processador
// (rdp_software.cpp, a referência) e na placa (rdp.comp). Escrito aqui; a matemática segue o parallel-rdp (MIT).
#pragma once
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

namespace rhemu::n64 {

constexpr uint32_t kRam = 8u << 20;
constexpr int kEstadoRdp = 48, kFormaRdp = 20, kLinhaRdp = 16;   // palavras de cada bloco (nomes em rdp_conta.inc)
enum FbRdp { FbI4, FbI8, FbRgba16, FbIa16, FbRgba32 };

struct AlvoRdp {
    uint32_t cor = 0, prof = 0, larg = 1;
    int32_t fb = FbRgba16;
    bool operator==(const AlvoRdp&) const = default;
    uint32_t bytes(uint32_t n) const { return fb == FbRgba32 ? n * 4 : fb >= FbRgba16 ? n * 2 : n; }
};
struct MemoriaRdp {
    uint8_t* ram = nullptr;      // 8 MB na ordem do console
    uint8_t* oculto = nullptr;   // os dois bits a mais de cada 16 (um byte por palavra)
};
struct PedidoRdp {
    const int32_t *estado, *forma, *linhas;   // linhas: y0 a y1, mais uma
    const uint16_t* tmem;
    uint32_t versao_estado, versao_tmem;      // mudam quando o conteúdo muda
    AlvoRdp alvo;
    int y0, y1, x0, x1;
    bool usa_z, usa_tmem;
    int corte0, corte1;                       // primeira e última linha do corte (scissor)
};

class DesenhistaRdp {
public:
    virtual ~DesenhistaRdp() = default;
    virtual const char* nome() const = 0;
    virtual void desenhar(const PedidoRdp& p) = 0;
    // Alguém vai ler (ou escrever) este pedaço da memória: o que estiver pendente ali tem de estar pronto.
    virtual void antes(uint32_t ini, uint32_t n, bool escreve) {}
    virtual void enviar() {}                 // acabou uma leva: pode começar, sem esperar
    virtual void terminar() {}               // tudo de volta na memória
    virtual void acabar() { terminar(); }    // a interrupção do fim da lista vai sair: quem pinta noutra thread não espera
    virtual bool falhou() const { return false; }
    virtual bool pela_placa() const { return false; }
    uint64_t pixels = 0;
};
// Um pixel da memória do console para o formato da conta (RGBA de 8 bits; a cobertura nos 3 bits de cima do alfa) e de volta.
inline int abrir_cor_rdp(const uint8_t* m, const uint8_t* h, int fb) {
    if (fb == FbRgba16) return (int)((uint32_t)(m[0] & 0xF8) << 24 | (uint32_t)((m[0] << 5 | m[1] >> 3) & 0xF8) << 16 | (uint32_t)(m[1] << 2 & 0xF8) << 8 | (uint32_t)(m[1] & 1) << 7 | (uint32_t)(h[0] & 3) << 5);
    if (fb == FbRgba32) return (int)((uint32_t)m[0] << 24 | (uint32_t)m[1] << 16 | (uint32_t)m[2] << 8 | m[3]);
    return (int)(m[0] * 0x01010100u | (fb == FbIa16 ? m[1] : 0u));
}
inline void fechar_cor_rdp(uint8_t* m, uint8_t* h, int fb, uint32_t v, bool impar) {
    const uint8_t R = (uint8_t)(v >> 24), G = (uint8_t)(v >> 16), B = (uint8_t)(v >> 8), A = (uint8_t)v;
    const auto dois = [](uint8_t b) { return (uint8_t)((b & 1) * 3); };
    switch (fb) {
        case FbRgba16: m[0] = (uint8_t)((R & 0xF8) | G >> 5), m[1] = (uint8_t)((G & 0x18) << 3 | (B & 0xF8) >> 2 | A >> 7), h[0] = A >> 5 & 3; break;
        case FbRgba32: m[0] = R, m[1] = G, m[2] = B, m[3] = A, h[0] = dois(G), h[1] = dois(A); break;
        case FbIa16: m[0] = R, m[1] = A, h[0] = dois(A); break;
        case FbI8: m[0] = R; if (impar) h[0] = dois(R); break;
        default: m[0] = 0; if (impar) h[0] = 0; break;
    }
}
const uint8_t* divisor_rdp();            // 32768 bytes
extern const int kInversoW[64];
std::unique_ptr<DesenhistaRdp> rdp_software(MemoriaRdp m);
std::unique_ptr<DesenhistaRdp> rdp_gpu(MemoriaRdp m);   // nulo = sem placa
// Desenha formas ao acaso nos dois (cada um com a sua memória) e conta as palavras diferentes.
int conferir_rdp(DesenhistaRdp& a, MemoriaRdp ma, DesenhistaRdp& b, MemoriaRdp mb, uint32_t semente, uint32_t desenhos);

class Rdp {
public:
    struct Ladrilho { int32_t p[4]; };       // as quatro palavras de E_LADRILHO
    struct Estado {
        uint32_t ini, fim, atual, status, relogio;
        uint32_t modo[2], comb[2], prim, env, neb, mist, preenche, lod, convert[2], centro, escala, prim_z;
        uint32_t tex_end, tex_larg, tex_tam, corte[2];
        AlvoRdp alvo;
        Ladrilho lad[8];
        uint32_t seq;
        uint32_t resto[64], nresto;          // comando que ainda não chegou inteiro
        uint16_t tmem[2048];
    } e;

    struct Ligacao {
        void* dono = nullptr;
        void (*pronto)(void*, uint32_t ciclos) = nullptr;   // SyncFull: a interrupção sai daqui a tantos ciclos do RCP
        const uint8_t* dmem = nullptr;
        bool (*pintar)(void*, const AlvoRdp&) = nullptr;    // Prompt O: falso = a forma não é pintada (o tempo dela conta igual)
    } lig;

    void reiniciar();
    void memoria(MemoriaRdp m) { m_ = m; }
    void desenhista(DesenhistaRdp* d) { d_ = d; }
    uint32_t ler(uint32_t r) const;
    void escrever(uint32_t r, uint32_t v);
    void comando(const uint32_t* w);         // um comando inteiro
    static int palavras(uint32_t w0);        // tamanho de um comando
    void estado_mudou() { sujo_ = true, versao_tmem_++; }
    uint64_t formas = 0;

private:
    void lista();
    void triangulo(const uint32_t* w);
    void retangulo(const uint32_t* w, bool textura, bool vira);
    void carregar(const uint32_t* w, int modo);
    void forma(int32_t* f, const int32_t (&t)[9], const int32_t (&a)[4][8], uint32_t marcas);
    void montar_estado();

    MemoriaRdp m_;
    DesenhistaRdp* d_ = nullptr;
    int32_t est_[kEstadoRdp] = {};
    std::vector<int32_t> linhas_ = std::vector<int32_t>(1026 * kLinhaRdp);
    uint32_t versao_ = 0, versao_tmem_ = 0, custo_ = 0;
    bool sujo_ = true;
};

}  // namespace rhemu::n64
