// RH-Emu — gráficos 3D comuns a todos os consoles (S5, D-89). Cada console traduz o chip de vídeo dele para isto: um
// alvo, um estado fixo (o mesmo bloco que o ubershader lê, sem compilar nada durante o jogo) e triângulos já em
// coordenadas de tela. Dois desenhistas: por software (referência, roda em qualquer lugar) e pela GPU com deko3d.
#pragma once
#include <cstdint>
#include <memory>

namespace rhemu::g3d {

enum Comparar : int32_t { Nunca, Sempre, Igual, Diferente, Menor, MenorIgual, Maior, MaiorIgual };
enum FuncTex : int32_t { Modula, Decalque, Mistura, Troca, Soma };
enum FatorMistura : int32_t {
    OutraCor, UmMenosOutraCor, AlfaFonte, UmMenosAlfaFonte, AlfaDestino, UmMenosAlfaDestino,
    DobroAlfaFonte, DobroUmMenosAlfaFonte, DobroAlfaDestino, DobroUmMenosAlfaDestino, Fixo,
};
enum EqMistura : int32_t { Somar, Subtrair, SubtrairInverso, Minimo, Maximo, Diferenca };
enum OpEstencil : int32_t { Manter, Zerar, Trocar, Inverter, Aumentar, Diminuir };
enum Formato : int32_t { F565, F5551, F4444, F8888 };
enum Borda : int32_t { Repete, Prende, Espelha };
enum class Prim : uint8_t { Triangulos, Linhas, Pontos };

// Só escalares de 4 bytes: a disposição é a mesma no bloco std140 do shader. Cores em RGBA (R nos 8 bits de baixo).
struct Estado {
    int32_t textura = 0, func = Modula, usa_alfa = 0, dobra = 0;
    int32_t min_linear = 0, mag_linear = 0, borda_s = Repete, borda_t = Repete;
    int32_t tex_larg = 1, tex_alt = 1, cor_ambiente = 0, plano = 0;       // plano = sombreamento chapado (cor do último vértice)
    int32_t testa_alfa = Sempre, ref_alfa = 0, masc_alfa = 255, neblina = 0;
    int32_t testa_cor = Sempre, ref_cor = 0, masc_cor = 0, cor_neblina = 0;
    int32_t testa_z = Sempre, grava_z = 0, z_min = 0, z_max = 65535;
    int32_t estencil = 0, est_func = Sempre, est_ref = 0, est_masc = 255;
    int32_t est_falha = Manter, est_zfalha = Manter, est_passa = Manter, logica = -1;
    int32_t mistura = 0, eq = Somar, fator_s = AlfaFonte, fator_d = UmMenosAlfaFonte;
    int32_t fixo_s = 0, fixo_d = 0, protege = 0, pontilha = 0;             // protege: bits que não são gravados
    int32_t pont[4] = {};                                                  // 16 valores de 4 bits com sinal
    int32_t tes_x0 = 0, tes_y0 = 0, tes_x1 = 0, tes_y1 = 0;                // tesoura, com as pontas incluídas
    int32_t limpar = 0, limpa_cor = 0, limpa_alfa = 0, limpa_z = 0;        // modo de limpeza: só grava a cor do vértice
    int32_t formato = F8888, alfa_estencil = 0, sobra1 = 0, sobra2 = 0;    // alfa_estencil: o alfa do alvo é o estêncil (PSP)
};
static_assert(sizeof(Estado) == 56 * 4);

// x e y em pixels do alvo, z de 0 a 65535, w do recorte (1 em 2D) para a correção de perspectiva, u e v em texels.
struct Vertice {
    float x, y, z, w;
    float u, v, neblina, sobra;    // neblina: 0 = só neblina, 1 = nenhuma
    uint32_t cor, cor2;
};

struct Textura {
    const uint32_t* px = nullptr;  // RGBA8888
    uint32_t larg = 0, alt = 0;    // potências de 2
    uint32_t id = 0, versao = 0;   // muda a versão quando o conteúdo muda
};

// Onde desenhar: memória do console, no formato dele.
struct Alvo {
    uint8_t* cor = nullptr;
    uint16_t* z = nullptr;
    uint32_t passo = 0, passo_z = 0;   // em pixels
    uint32_t linhas = 0, linhas_z = 0; // quantas cabem na memória
    int32_t formato = F8888;
    bool operator==(const Alvo&) const = default;
};

class Desenhista {
public:
    virtual ~Desenhista() = default;
    virtual const char* nome() const = 0;
    virtual void alvo(const Alvo& a) = 0;
    virtual void desenhar(const Estado& e, const Textura& t, Prim p, const Vertice* v, uint32_t n) = 0;
    // Termina o que falta e deixa o resultado na memória do console.
    virtual void terminar() = 0;
    // Manda o que falta sem esperar por ele (a placa); a memória do console só fica pronta em terminar() (D-400).
    virtual void fechar() { terminar(); }
    // O resultado pode ficar para depois?
    virtual bool adia() const { return false; }
    // O console escreveu na memória do alvo por fora.
    virtual void memoria_mudou() {}
    uint64_t pixels = 0, triangulos = 0;   // para o painel
};

std::unique_ptr<Desenhista> criar_software();
// Nulo se não houver GPU utilizável (nos PCs do CI, sempre nulo).
std::unique_ptr<Desenhista> criar_gpu();

// Conversões de cor entre o alvo e RGBA8888.
inline uint32_t abrir565(uint32_t c) {
    const uint32_t r = c & 31, g = c >> 5 & 63, b = c >> 11 & 31;
    return (r << 3 | r >> 2) | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2) << 16;
}
inline uint32_t abrir5551(uint32_t c) {
    const uint32_t r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31;
    return (r << 3 | r >> 2) | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2) << 16 | (c >> 15 & 1 ? 0xFF000000u : 0);
}
inline uint32_t abrir4444(uint32_t c) {
    c = (c & 15) | (c & 0xF0) << 4 | (c & 0xF00) << 8 | (c & 0xF000) << 12;
    return c | c << 4;
}
inline uint16_t fechar565(uint32_t c) { return (uint16_t)((c >> 3 & 31) | (c >> 10 & 63) << 5 | (c >> 19 & 31) << 11); }
inline uint16_t fechar5551(uint32_t c) { return (uint16_t)((c >> 3 & 31) | (c >> 11 & 31) << 5 | (c >> 19 & 31) << 10 | (c >> 31) << 15); }
inline uint16_t fechar4444(uint32_t c) { return (uint16_t)((c >> 4 & 15) | (c >> 12 & 15) << 4 | (c >> 20 & 15) << 8 | (c >> 28) << 12); }

}  // namespace rhemu::g3d
