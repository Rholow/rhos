// RH-Emu — cache de tradução em disco (decisões D-6 e D-7).
//
// Um arquivo por jogo e por CPU: cache/<id-do-jogo>/<cpu>.rhc. Guarda a IR otimizada de cada bloco,
// com a chave: endereço + xxh3 dos bytes originais + versão do tradutor (IR + tradutor de entrada).
// O arquivo só cresce (um registro por bloco); um registro cortado no fim é ignorado; quando metade
// dos registros fica velha, o arquivo é reescrito. O cache é pessoal: nunca vai para a nuvem.
#pragma once
#include <cstdint>
#include <cstdio>
#include <functional>
#include <vector>
#include <mutex>
#include <string>
#include <unordered_map>

#include "ir.h"

namespace rh::tr {

class CacheTraducao {
public:
    // `versao_tradutor` = versão do tradutor de entrada; a da IR (kVersaoIR) entra junto.
    CacheTraducao(std::string arquivo, uint32_t versao_tradutor);
    ~CacheTraducao();

    // Lê o arquivo (se existir e for da mesma versão). Devolve quantos blocos carregou.
    size_t abrir();
    // Procura um bloco do endereço `pc` cujo código atual bate: `hash_de(bytes)` devolve o xxh3 dos
    // `bytes` bytes do console a partir de `pc` (cada candidato pode cobrir um tamanho diferente).
    bool procurar(uint32_t pc, const std::function<uint64_t(uint32_t bytes)>& hash_de, Bloco& saida) const;
    // Todos os blocos ainda no nível rápido (para o modo "Otimizar jogos").
    std::vector<Bloco> blocos_rapidos() const;
    // Grava (acrescenta) um bloco. Seguro entre threads.
    bool gravar(const Bloco& b);
    // Reescreve o arquivo só com os registros atuais (troca atômica).
    bool compactar();

    size_t blocos() const;
    size_t blocos_otimizados() const;
    const std::string& arquivo() const { return arquivo_; }

private:
    bool abrir_para_acrescentar();
    void guardar_na_memoria(Bloco b);  // com o mutex já pego

    std::string arquivo_;
    uint32_t versao_;
    mutable std::mutex mu_;
    std::unordered_map<uint32_t, std::vector<Bloco>> por_pc_;  // vários blocos por endereço (bancos)
    size_t total_ = 0;
    size_t registros_no_arquivo_ = 0;
    std::FILE* f_ = nullptr;
};

}  // namespace rh::tr
