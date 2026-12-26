// RH-Emu — os bytes de uma imagem de disco, seja qual for a embalagem (D-120 e D-381): arquivo comum, .cso (versões 1 e 2), .zso,
// .chd (libchdr, BSD-3), .pbp do PS1 e .cdi, soltos ou dentro de um .zip ou .7z. A embalagem é reconhecida pelo conteúdo. Quem lê setores (leitor::Disco e ps1::Disco) não percebe.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace rhemu::leitor {

class Imagem {
public:
    // Só um .chd de CD, um .pbp e um .cdi dizem as faixas; os LBAs seguem a conta do .cue.
    struct Faixa {
        int numero = 1;
        bool audio = false;
        bool trocar = false;     // as amostras têm os bytes trocados (.chd)
        uint32_t tam_setor = 2352;
        uint32_t passo = 0;      // bytes de um setor ao seguinte, quando não é o da imagem (.cdi)
        int32_t inicio = 0, musica = 0, fim = 0;   // índice 0, índice 1 e o primeiro setor depois da faixa
        int32_t no_arquivo = 0;  // LBA do primeiro setor que existe na imagem
        uint64_t desloc = 0;     // e a posição dele
    };
    virtual ~Imagem() = default;
    static std::unique_ptr<Imagem> abrir(const std::string& caminho, std::string& erro);
    // Um FILE do .cue: `tipo` é a palavra depois do nome (BINARY, WAVE...). Música que não dá para ler vira silêncio, com aviso.
    static std::unique_ptr<Imagem> abrir_faixa(const std::string& caminho, const std::string& tipo, std::string& erro);
    static int discos(const std::string& caminho);   // quantos discos há num .pbp ("jogo.pbp|2" abre o segundo); 1 nos outros
    virtual size_t ler(uint64_t pos, void* d, size_t n) = 0;   // devolve quantos bytes leu

    uint64_t tam = 0;
    std::string tipo;            // "", "CSO", "ZSO", "CHD", "PBP" ou "CDI"
    std::vector<Faixa> faixas;
    uint32_t passo = 0;          // com faixas: bytes de um setor ao seguinte
    bool trocar = false;         // amostras com os bytes trocados (FILE ... MOTOROLA)
    bool gd = false;             // GD-ROM (Dreamcast): a área de alta densidade começa no LBA 45000
};

}  // namespace rhemu::leitor
