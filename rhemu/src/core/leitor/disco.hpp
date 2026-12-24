// RH-Emu — leitura de imagens de disco (S3b, D-66): setores de 2048 bytes de dados a partir de
//   * .iso (2048 bytes por setor) e .iso/.img/.bin "crus" (2352 bytes, modo 1 ou modo 2 forma 1);
//   * .cue (a primeira faixa de dados do primeiro arquivo);
//   * .gdi (Dreamcast: a faixa de dados da área de alta densidade, LBA 45000);
//   * .chd (CD ou DVD) e .cso, abertos por imagem.hpp (D-120), que também podem vir dentro de um .cue.
// E o sistema de arquivos ISO 9660 (diretórios, nomes sem ";1", busca sem diferenciar maiúsculas).
// Só leitura: nada no disco do dono é mudado. .cdi e .pbp ainda não (decisoes.md, D-66).
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "imagem.hpp"

namespace rhemu::leitor {

class Disco {
public:
    Disco() = default;
    Disco(const Disco&) = delete;
    Disco& operator=(const Disco&) = delete;

    // Abre a imagem (pela extensão e pelo conteúdo). false = erro (texto em `erro`).
    bool abrir(const std::string& caminho, std::string& erro);
    // Imagem já na memória (testes). `tam_setor` 2048 ou 2352.
    bool abrir_memoria(std::vector<uint8_t> dados, uint32_t tam_setor, uint32_t base_lba = 0);

    // Lê os 2048 bytes de dados do setor `lba` (LBA absoluto do disco). false = fora da imagem.
    bool ler_setor(uint32_t lba, uint8_t* destino);
    bool ler(uint32_t lba, uint32_t bytes, std::vector<uint8_t>& saida);

    const std::string& formato() const { return formato_; }
    uint32_t base_lba() const { return base_; }   // LBA do primeiro setor da faixa aberta (GD-ROM: 45000)
    uint32_t setores() const { return setores_; }

    // ISO 9660 a partir do descritor primário (setor base + 16).
    struct Arquivo {
        std::string caminho;   // "PSP_GAME/SYSDIR/EBOOT.BIN" (sem ";1")
        uint32_t lba = 0, tamanho = 0;
        bool pasta = false;
    };
    bool iso(std::string& erro);
    bool tem_iso() const { return iso_ok_; }
    const std::string& id_sistema() const { return id_sistema_; }
    const std::string& id_volume() const { return id_volume_; }
    // Procura sem diferenciar maiúsculas; aceita '\\' e '/' e ignora ";1" e a barra do começo.
    bool achar(const std::string& caminho, Arquivo& a);
    // Todos os arquivos (até `max`), na ordem do disco; o primeiro da raiz vem primeiro.
    bool listar(std::vector<Arquivo>& todos, size_t max = 20000);
    // Lê até `max` bytes do arquivo.
    bool ler_arquivo(const Arquivo& a, std::vector<uint8_t>& saida, size_t max = 64u << 20);

private:
    bool ler_dir(uint32_t lba, uint32_t tam, const std::string& prefixo, std::vector<Arquivo>& saida, size_t max, int nivel);
    bool abrir_arquivo(const std::string& caminho, uint32_t tam_setor, uint32_t base, std::string& erro);

    std::unique_ptr<Imagem> f_;
    std::vector<uint8_t> mem_;
    bool em_memoria_ = false;
    uint32_t tam_setor_ = 2048, passo_ = 2048, base_ = 0, setores_ = 0;   // passo: de um setor ao seguinte
    uint64_t deslocamento_ = 0;   // bytes antes do primeiro setor no arquivo
    std::string formato_;
    bool iso_ok_ = false;
    uint32_t raiz_lba_ = 0, raiz_tam_ = 0;
    std::string id_sistema_, id_volume_;
    std::vector<uint8_t> setor_;
};

// Sem diferenciar maiúsculas (ASCII).
std::string maiusculas(std::string s);
std::string aparar(std::string s);

}  // namespace rhemu::leitor
