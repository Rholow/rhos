// RH-Emu — imagem de CD do PlayStation (S4b, D-84): faixas de dados e de áudio em setores crus de 2.352 bytes, a
// partir de .cue (um ou vários .bin, e .wav nas de música), .chd, .cso, .zso, .pbp, .cdi, .iso (2.048 bytes, com o cabeçalho refeito) e .img/.bin crus. Só leitura.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "../leitor/imagem.hpp"

namespace rhemu::ps1 {

class Disco {
public:
    struct Faixa {
        uint8_t numero = 1;
        bool audio = false;
        int32_t inicio = 0;    // índice 0 (pausa antes da faixa, se houver)
        int32_t musica = 0;    // índice 1
        int32_t fim = 0;       // primeiro setor depois da faixa
        int32_t no_arquivo = 0;  // LBA do primeiro setor da faixa que existe no arquivo
        int arquivo = -1;
        uint64_t desloc = 0;   // posição desse setor no arquivo
        uint32_t tam_setor = 2352, passo = 0;  // passo: de um setor ao seguinte (0 = tam_setor)
        bool troca = false;      // amostras com os bytes trocados (.chd)
    };
    bool abrir(const std::string& caminho, std::string& erro);
    void fechar();
    bool tem() const { return !faixas_.empty(); }
    // Setor inteiro (2.352 bytes). Fora do disco ou na pausa sem dados: zeros.
    void ler(int32_t lba, uint8_t* d);
    // Subcanal Q: controle, faixa, índice, tempo na faixa e tempo no disco, em BCD (10 bytes).
    void sub_q(int32_t lba, uint8_t* q) const;
    const Faixa* faixa_em(int32_t lba) const;
    const Faixa* faixa(int numero) const;
    const std::vector<Faixa>& faixas() const { return faixas_; }
    int32_t fim() const { return faixas_.empty() ? 0 : faixas_.back().fim; }
    bool tem_dados() const;
    // 'A' (EUA), 'E' (Europa), 'I' (Japão) pelo setor de licença; 0 = sem licença.
    char regiao();

private:
    int abrir_arquivo(const std::string& c, std::string& erro);
    bool cue(const std::string& c, std::string& erro);
    std::vector<std::unique_ptr<leitor::Imagem>> arqs_;
    std::vector<Faixa> faixas_;
};

inline uint8_t bcd(int v) { return (uint8_t)((v / 10 % 10) << 4 | v % 10); }
inline int de_bcd(uint8_t v) { return (v >> 4) * 10 + (v & 15); }

}  // namespace rhemu::ps1
