// RH-Emu — os bytes de uma imagem de disco, seja qual for a embalagem (D-120): arquivo comum, .cso (blocos com deflate) ou
// .chd (libchdr, BSD-3). A embalagem é reconhecida pelo conteúdo. Quem lê setores (leitor::Disco e ps1::Disco) não percebe.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace rhemu::leitor {

class Imagem {
public:
    // Só um .chd de CD diz as faixas; os LBAs seguem a conta do .cue.
    struct Faixa {
        int numero = 1;
        bool audio = false;      // no .chd, as amostras têm os bytes trocados
        uint32_t tam_setor = 2352;
        int32_t inicio = 0, musica = 0, fim = 0;   // índice 0, índice 1 e o primeiro setor depois da faixa
        int32_t no_arquivo = 0;  // LBA do primeiro setor que existe na imagem
        uint64_t desloc = 0;     // e a posição dele
    };
    virtual ~Imagem() = default;
    static std::unique_ptr<Imagem> abrir(const std::string& caminho, std::string& erro);
    virtual size_t ler(uint64_t pos, void* d, size_t n) = 0;   // devolve quantos bytes leu

    uint64_t tam = 0;
    std::string tipo;            // "", "CSO" ou "CHD"
    std::vector<Faixa> faixas;
    uint32_t passo = 0;          // com faixas: bytes de um setor ao seguinte
    bool gd = false;             // GD-ROM (Dreamcast): a área de alta densidade começa no LBA 45000
};

}  // namespace rhemu::leitor
