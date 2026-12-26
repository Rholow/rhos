// RH-Emu — disco do Dreamcast (D-129): GD-ROM em .gdi, .chd ou .cue do Redump (com as duas áreas), e CD comum em .cdi, .cue, .chd
// ou .iso. Escrito aqui. Os setores vão por FAD, como o console conta: LBA + 150.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "../leitor/imagem.hpp"

namespace rhemu::dc {

constexpr uint32_t kFadAlta = 45150;

class Disco {
public:
    struct Faixa {
        int numero = 1;
        bool audio = false, trocar = false;   // trocar: no .chd as amostras têm os bytes ao contrário
        uint32_t tam_setor = 2352, passo = 2352, inicio = 0, fim = 0;   // FAD; fim = o primeiro fora
        uint32_t no_arquivo = 0;              // FAD do primeiro setor que existe
        uint64_t desloc = 0;
        std::shared_ptr<leitor::Imagem> imagem;
    };
    bool abrir(const std::string& caminho, std::string& erro);
    bool aberto() const { return !faixas_.empty(); }
    bool gd() const { return gd_; }
    uint32_t tipo() const { return gd_ ? 0x80 : faixas_.size() > 1 ? 0x20 : 0x10; }   // GD-ROM, CD-XA ou CD
    const std::vector<Faixa>& faixas() const { return faixas_; }
    const Faixa* faixa(uint32_t fad) const;
    const Faixa* numero(int n) const { return n >= 1 && n <= (int)faixas_.size() ? &faixas_[(size_t)n - 1] : nullptr; }
    uint32_t base() const { return base_; }     // FAD da faixa de onde o jogo começa
    uint32_t fim(bool alta) const;              // onde a área acaba
    bool dados(uint32_t fad, uint8_t* d);       // 2048 bytes
    bool bruto(uint32_t fad, uint8_t* d);       // o setor inteiro, de 2352 bytes
    bool audio(uint32_t fad, int16_t* d);       // 588 amostras estéreo; silêncio fora das faixas de som
    // O índice de uma área: 99 faixas, primeira, última e fim, na ordem dos bytes do chip.
    void indice(bool alta, uint8_t* d) const;   // 408 bytes
    bool arquivo(const std::string& nome, std::vector<uint8_t>& d);   // da pasta principal

private:
    bool cue(const std::string& caminho, std::string& erro);
    bool gdi(const std::string& caminho, std::string& erro);
    size_t cru(const Faixa& f, uint32_t fad, uint32_t de, void* d, uint32_t n);
    std::vector<Faixa> faixas_;
    bool gd_ = false;
    uint32_t base_ = 150;
};

}  // namespace rhemu::dc
