// RH-Emu — vídeo do Dreamcast (D-130): o PowerVR2. Quem recebe os comandos (TA), a montagem do quadro em triângulos e listas por
// bloco de 32 × 32, e os desenhistas (processador e placa), que dividem uma conta só (pvr_conta.inc).
// Os registradores seguem o MAME (sega/powervr2.cpp, BSD-3) e a documentação pública; o resto foi escrito aqui.
#pragma once
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

namespace rhemu::dc {

constexpr uint32_t kVram = 0x800000;

// A VRAM fica na ordem de 64 bits, a das texturas. O quadro de vídeo é endereçado em 32 bits: os dois bancos se alternam.
struct Vram {
    std::vector<uint8_t> m = std::vector<uint8_t>(kVram);
    uint8_t suja[kVram >> 12] = {};   // páginas de 4 KB escritas desde o último envio para a placa
    static uint32_t de32(uint32_t a) { return (a & 0x3FFFFC) << 1 | (a >> 20 & 4) | (a & 3); }
    uint32_t ler32(uint32_t a) const { uint32_t v; std::memcpy(&v, &m[de32(a) & ~3u], 4); return v; }
    void esc(uint32_t a, const void* p, uint32_t n) { std::memcpy(&m[a], p, n), suja[a >> 12] = 1; }   // dentro de uma página
    void sujar_tudo() { std::memset(suja, 1, sizeof suja); }
};

// Registradores, por deslocamento em 0x005F8000.
enum RegPvr : uint32_t {
    RId = 0x000, RRevisao = 0x004, RReset = 0x008, RDesenhar = 0x014, RParam = 0x020, RRegiao = 0x02C, RSpanSort = 0x030, RBorda = 0x040, RFbLer = 0x044, RFbEsc = 0x048,
    RFbPasso = 0x04C, RFbSof1 = 0x050, RFbSof2 = 0x054, RFbTam = 0x05C, REscSof1 = 0x060, REscSof2 = 0x064, RCorteX = 0x068, RCorteY = 0x06C, RSombra = 0x074, RCull = 0x078,
    RFpuCfg = 0x07C, RMeio = 0x080, RPerp = 0x084, RFundoZ = 0x088, RFundoT = 0x08C, RFeed = 0x098, RNevoaTab = 0x0B0, RNevoaVert = 0x0B4, RNevoaDens = 0x0B8, RLimMax = 0x0BC,
    RLimMin = 0x0C0, RGatilho = 0x0C4, RIntH = 0x0C8, RIntV = 0x0CC, RSpgCtrl = 0x0D0, RSpgH = 0x0D4, RSpgCarga = 0x0D8, RSpgV = 0x0DC, RSpgLarg = 0x0E0, RTexCtl = 0x0E4,
    RVoCtrl = 0x0E8, RVoX = 0x0EC, RVoY = 0x0F0, REscala = 0x0F4, RPalCtl = 0x108, RSpgEstado = 0x10C, RPtRef = 0x11C, RTaOl = 0x124, RTaIsp = 0x128, RTaOlLim = 0x12C, RTaIspLim = 0x130,
    RTaProxOpb = 0x134, RTaItp = 0x138, RTaCorte = 0x13C, RTaAloc = 0x140, RTaInicio = 0x144, RYuvBase = 0x148, RYuvCtl = 0x14C, RYuvCont = 0x150, RTaCont = 0x160, RTaOpbIni = 0x164,
    RNevoa = 0x200, RPaleta = 0x1000,
};

// Uma lista guardada como chegou ao TA, em blocos de 32 bytes; é desmontada quando o jogo manda desenhar.
struct ListaTa {
    uint32_t base = ~0u;              // TA_ISP_BASE
    std::vector<uint32_t> d;
    std::vector<uint32_t> passadas;   // onde cada continuação (TA_LIST_CONT) começa
};
int palavras_do_parametro(uint32_t pcw);                  // 8 ou 16
int tipo_do_vertice(uint32_t pcw);                        // do último parâmetro de polígono
inline int palavras_do_vertice(int tipo) { return tipo == 5 || tipo == 6 || tipo >= 11 ? 16 : 8; }

// O quadro pronto para a conta.
struct Quadro {
    std::vector<int32_t> q, tri, ver, pol, item, x;
    int larg = 640, alt = 480;
    // D-482: a resolução interna, em metades (1 = 0,5x; 2 = a do console; 4 = 2x). larg e alt acima já saem nela.
    int meios = 2;
    int de_ca(int v) const { return v * meios / 2; }   // de uma coluna (ou linha) do console para a da imagem
    void montar(const ListaTa& l, const uint32_t* reg, const Vram& v);

private:
    struct Ver { float x, y, z, u, v, u1, v1; uint32_t cor, ofs, cor1, ofs1; };
    struct Entrada { uint32_t bloco; int32_t tri, caixa; };
    struct Corte { int x0, y0, x1, y1; bool fora; };
    void passada(const uint32_t* d, const uint32_t* fim, const uint32_t* reg);
    void por(Ver a, Ver b, Ver c, int lista, int cull, const Corte& k);   // triangulo() na resolução interna
    void triangulo(const Ver& a, const Ver& b, const Ver& c, int lista, int cull, const Corte& k, int nivel = 0);
    void recortar(const Ver& a, const Ver& b, const Ver& c, int lista, const Corte& k);
    int por_vertice(const Ver& v);
    int poligono(uint32_t pcw, uint32_t isp, uint32_t tsp, uint32_t tcw, uint32_t tsp1, uint32_t tcw1);
    void fechar_volume(int lista, int modo);
    void fundo(const uint32_t* reg, const Vram& v);
    std::vector<Entrada> ent_[5];
    std::vector<int32_t> ult_;        // por bloco: o último item do volume aberto
    std::vector<uint32_t> tocados_, conta_;
    int bx_ = 20, by_ = 15, pol_ = 0;
    float cull_ = 0;
};

class DesenhistaPvr {
public:
    virtual ~DesenhistaPvr() = default;
    virtual const char* nome() const = 0;
    virtual bool pela_placa() const { return false; }
    virtual bool falhou() const { return false; }
    virtual void desenhar(const Quadro& q, Vram& v) = 0;   // começa; a VRAM pode mudar depois
    virtual const uint32_t* pronto() = 0;                  // larg × alt, ARGB
};
std::unique_ptr<DesenhistaPvr> pvr_software();
std::unique_ptr<DesenhistaPvr> pvr_placa();   // nulo = sem placa que sirva
int conferir_pvr(DesenhistaPvr& a, DesenhistaPvr& b, uint32_t semente);   // cenas sorteadas; quantos pixels diferentes

}  // namespace rhemu::dc
