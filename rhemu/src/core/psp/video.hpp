// RH-Emu — PSP: vídeo dos jogos (sceMpeg, scePsmf e scePsmfPlayer), S9, D-121. O fluxo é MPEG-2 PS em pacotes de 2048 bytes com
// H.264 e ATRAC3+; o H.264 é do edge264 (BSD-3). O comportamento vem dos resultados do PSP de verdade no pspautotests.
#pragma once
#include "io.hpp"
#include "midia.hpp"

struct Edge264Decoder;

namespace rhemu::psp {

// Uma imagem decodificada, 4:2:0, com os planos juntos e sem sobras no fim das linhas.
struct Quadro {
    int l = 0, a = 0;
    int64_t pts = -1;
    uint32_t au = 0;            // de que unidade veio
    std::vector<uint8_t> d;     // Y, Cb, Cr
    const uint8_t* y() const { return d.data(); }
    const uint8_t* cb() const { return d.data() + l * a; }
    const uint8_t* cr() const { return cb() + (l / 2) * (a / 2); }
    void arq(Arq& x) { x.vs(l, a, pts, au, d); }
};

struct DecH264 {
    DecH264() = default;
    ~DecH264() { fechar(); }
    DecH264(const DecH264&) = delete;
    DecH264& operator=(const DecH264&) = delete;
    std::deque<Quadro> prontos;     // na ordem de exibição
    uint32_t aus = 0;               // unidades desde o começo ou desde a última limpeza
    void decodificar(const std::vector<uint8_t>& au, int64_t pts);
    void fim();                     // não vem mais nada: solta o que faltava mostrar
    void limpar();                  // esquece tudo, menos os parâmetros do fluxo
    void arq(Arq& a);

private:
    void abrir();
    void fechar();
    void nal(const uint8_t* p, size_t n, uint32_t au);
    void recolher(const std::vector<uint32_t>* pular);
    ::Edge264Decoder* d_ = nullptr;
    std::vector<uint8_t> sps_, pps_;
    // Para o estado salvo: as unidades desde a última imagem completa, decodificadas de novo ao carregar.
    struct Unidade { uint32_t n = 0; int64_t pts = -1; std::vector<uint8_t> d; void arq(Arq& a) { a.vs(n, pts, d); } };
    std::vector<Unidade> hist_;
    std::vector<uint32_t> saidas_;
    size_t hist_bytes_ = 0;
    std::map<uint32_t, int64_t> pts_;
};

// Um fluxo elementar tirado dos pacotes, ainda não lido pelo jogo.
struct Fluxo {
    struct Marca { uint64_t pos = 0; int64_t pts = -1, dts = -1; };
    struct Pacote { uint64_t n = 0, fim = 0; };   // número do pacote e onde o pedaço dele termina
    uint64_t base = 0;          // quanto já foi lido
    std::vector<uint8_t> d;
    std::deque<Marca> marcas;
    std::deque<Pacote> pacotes;
    size_t procurado = 0;       // até onde já se procurou o fim da unidade
    void por(const uint8_t* p, size_t n, uint64_t pacote, int64_t pts, int64_t dts);
    void andar(size_t n);
    void limpar() { base = 0, d.clear(), marcas.clear(), pacotes.clear(), procurado = 0; }
    // A próxima unidade inteira; `fim` = não vem mais nada, o resto vale como unidade.
    bool video(bool fim, std::vector<uint8_t>& au, int64_t& pts, int64_t& dts);
    bool unidade(size_t n, std::vector<uint8_t>& au, int64_t& pts, int64_t& dts);
    bool atrac(std::vector<uint8_t>& au, int64_t& pts, int64_t& dts);
    bool pedaco(size_t n, std::vector<uint8_t>& au, int64_t& pts, int64_t& dts);
    void arq(Arq& a) { a.vs(base, d, marcas, pacotes, procurado); }
};

// O cabeçalho PSMF (big endian).
struct CabPsmf {
    std::vector<uint8_t> d;
    struct Item { int tipo = 0, canal = 0; uint32_t ep = 0, n_ep = 0; uint8_t x = 0, y = 0; };   // x, y: tamanho / 16, ou canais e frequência
    struct Entrada { uint32_t indice = 0, foto = 0, pts = 0, pos = 0; };
    uint32_t b32(size_t o) const { return o + 4 <= d.size() ? (uint32_t)d[o] << 24 | d[o + 1] << 16 | d[o + 2] << 8 | d[o + 3] : 0; }
    bool bom() const { return d.size() >= 0x100 && !std::memcmp(d.data(), "PSMF", 4); }
    uint32_t inicio() const { return b32(8); }
    uint32_t tamanho() const { return b32(12); }
    uint32_t pts_ini() const { return b32(0x56); }
    uint32_t pts_fim() const { return b32(0x5C); }
    int fluxos() const { return d.size() > 0x82 ? std::min<int>(d[0x80] << 8 | d[0x81], (int)(d.size() - 0x82) / 16) : 0; }
    Item item(int k) const;
    int contar(int tipo) const;
    int procurar(int tipo, int canal, int ordem) const;   // canal ou ordem negativos = qualquer
    bool entrada(const Item& i, uint32_t k, Entrada& e) const;
    void arq(Arq& a) { a.v(d); }
};
enum { FlxVideo = 0, FlxAtrac = 1, FlxPcm = 2, FlxDados = 3, FlxSom = 15 };

struct Mpeg {
    uint32_t end = 0, anel = 0;     // cabeçalho do sceMpeg e o anel de pacotes, na memória do jogo
    int formato = 3, largura = 512;
    struct Reg { uint32_t id = 0; uint8_t tipo = 0, canal = 0, pular = 0; Fluxo f; void arq(Arq& a) { a.vs(id, tipo, canal, pular, f); } };
    std::vector<Reg> regs;
    uint32_t prox_reg = 0, total = 0;       // total: pacotes do arquivo inteiro, pelo cabeçalho
    uint64_t recebidos = 0, soltos = 0;     // pacotes
    uint8_t buffers = 0;                    // buffers de vídeo emprestados
    std::vector<uint8_t> au[3];             // a última unidade de vídeo de cada um
    int64_t au_pts[3] = {-1, -1, -1};
    DecH264 dec;
    DecAtrac som;
    Quadro ultimo;
    uint8_t tem = 0;                        // `ultimo` é o resultado da última chamada
    void receber(Psp& p, uint32_t e, uint32_t n);
    uint32_t presos();
    void limpar_fluxos();
    void arq(Arq& a);
};

struct Tocador {
    uint32_t end = 0, buf = 0, estado = 0;
    int prio = 0, repetir = 0, formato = 3;
    std::string caminho;
    uint32_t desloc = 0;            // o PSMF dentro do arquivo
    CabPsmf cab;
    uint32_t lidos = 0;             // bytes do fluxo já lidos
    int modo = 0, vel = 1, cod_v = -1, num_v = -1, cod_a = -1, num_a = -1, canal_v = 0, canal_a = 0;
    uint32_t tiques = 0, tiques_som = 0, esquenta = 0;
    uint8_t pronto = 0, passo = 0, no_fim = 0;
    int64_t pts = 0, pts_som = 0;
    Fluxo v, a;
    uint8_t v_fim = 0;
    DecH264 dec;
    DecAtrac som;
    Quadro ultimo;
    std::unique_ptr<struct ArqAberto> f;
    ~Tocador();
    void arq(Arq& x);
};

struct Video {
    std::map<uint32_t, std::unique_ptr<Mpeg>> mpeg;     // pelo endereço do cabeçalho
    std::map<uint32_t, CabPsmf> psmf;
    std::map<uint32_t, int32_t> psmf_atual;
    Tocador t;
    int csc_largura = 512, csc_formato = 3;
    void arq(Psp&, Arq&);
};

// Continuação do sceMpegRingbufferPut quando a função do jogo que lê o arquivo termina.
void mpeg_put_volta(Psp& p, const uint32_t* w, uint32_t r);

}  // namespace rhemu::psp
