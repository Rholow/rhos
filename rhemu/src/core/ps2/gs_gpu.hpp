// RH-Emu — o GS na placa de vídeo, a parte que não depende da placa (S6, D-104): junta as primitivas em lotes, separa por
// quadrados de 16×8 pixels e manda para o sombreador gs.comp sem esperar por ele. A memória do GS existe duas vezes: na
// placa e aqui; cada página de 8 KB sabe em qual das duas está o valor de agora, e só o que o processador pede de volta
// (e a placa mudou) faz esperar. A placa fica atrás de `PlacaGs`: deko3d no Switch e OpenGL nos testes.
#pragma once
#include "gs.hpp"

namespace rhemu::ps2 {

enum BlocoGs { BgVram, BgEstados, BgPrims, BgLista, BgNos, BgPaletas, BgPaginas, kBlocosGs };
constexpr int kFatiasGs = 3;   // lotes em voo
constexpr uint32_t kMaxEstadosGs = 4096, kMaxPrimsGs = 16384, kMaxListaGs = 33280, kMaxNosGs = 1u << 17, kMaxPaletasGs = 256, kPaginasGs = 512;
// D-371: kMaxNosGs é também o teto de trabalho de um lote (131.072 quadrados de 128 pixels, ou 58 telas de 640×448): um
// lote maior podia passar do tempo que o sistema dá para a placa. Mudou aqui, muda a máscara em gs.comp.
constexpr uint32_t kPalavrasGs[kBlocosGs] = {kVram / 4, 36 * kMaxEstadosGs, 46 * kMaxPrimsGs, 8 * kMaxListaGs, 2 * kMaxNosGs, 256 * kMaxPaletasGs, 2048 * kPaginasGs};

class PlacaGs {
public:
    virtual ~PlacaGs() = default;
    virtual const char* nome() const = 0;
    virtual uint32_t* bloco(int fatia, BlocoGs b) = 0;             // para o processador preencher; não vale para BgVram
    // Roda `copias` grupos do começo da lista (páginas) e depois `grupos` a partir de `inicio`, sem esperar.
    virtual bool enviar(int fatia, uint32_t copias, uint32_t inicio, uint32_t grupos, const uint32_t (&usadas)[kBlocosGs]) = 0;
    virtual bool esperar(int fatia) = 0;                           // até o último envio dessa fatia acabar
    virtual bool trazer(uint8_t* para, uint32_t ini, uint32_t n) = 0;   // da memória da placa, com tudo já acabado
};

std::unique_ptr<Desenhista> desenhista_por_lote(std::unique_ptr<PlacaGs> p);
extern std::unique_ptr<Desenhista> (*fabrica_gs_de_teste)();       // fora do Switch não há placa: os testes põem uma aqui
// Desenha uma cena ao acaso nos dois e compara a memória toda: quantas palavras em mil saíram diferentes por mais de
// `folga` níveis em algum canal.
int conferir_gs(Desenhista& a, Desenhista& b, int folga, uint32_t semente, uint32_t desenhos);

}  // namespace rhemu::ps2
