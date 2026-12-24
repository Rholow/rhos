// RH-Emu — camada de vídeo comum: uma placa que só roda um sombreador de cálculo sobre blocos de memória (D-124). É para os
// chips cuja conta não cabe no ubershader (hoje o RDP do N64). No Switch é o deko3d; nos testes, o OpenGL.
#pragma once
#include <cstdint>
#include <memory>

namespace rhemu::g3d {

constexpr int kMaxBlocosComputo = 12, kMaxFatiasComputo = 3;
struct DescricaoComputo {
    const char* sombreador;              // caminho em src/core, sem o .comp
    const unsigned char* codigo;         // compilado pelo UAM (só no Switch)
    unsigned tam_codigo;
    int fatias, blocos;
    uint32_t palavras[kMaxBlocosComputo];   // de cada bloco
    uint32_t voltam;                     // blocos que o sombreador grava e o processador lê de volta (um bit cada)
    uint32_t fixos;                      // blocos que são um só para todas as fatias e não mudam depois do primeiro envio
};

class Computo {
public:
    virtual ~Computo() = default;
    virtual const char* nome() const = 0;
    virtual uint32_t* bloco(int fatia, int b) = 0;                  // para o processador preencher e, depois de `esperar`, ler
    // Roda `grupos` grupos sem esperar. usadas: quantas palavras do começo de cada bloco o processador preencheu.
    virtual bool enviar(int fatia, uint32_t grupos, const uint32_t* usadas) = 0;
    virtual bool esperar(int fatia, const uint32_t* voltam) = 0;    // voltam: quantas palavras de cada bloco ler de volta
};
std::unique_ptr<Computo> abrir_computo(const DescricaoComputo& d);   // nulo = sem placa
extern std::unique_ptr<Computo> (*fabrica_computo_de_teste)(const DescricaoComputo& d);

}  // namespace rhemu::g3d
