// RH-Emu — de onde vêm os bytes de um jogo (D-381): um arquivo do cartão ou um arquivo dentro de um .zip ou .7z. O que está
// dentro tem um caminho comum, com o pacote no lugar da pasta: "jogos/snes/pacote.zip/jogo.sfc". ler_arquivo(), existe() e
// Imagem::abrir() entendem esse caminho; os núcleos não percebem.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace rhemu::leitor {

// Bytes em qualquer posição.
struct Fonte {
    uint64_t tam = 0;
    virtual ~Fonte() = default;
    virtual size_t ler(uint64_t pos, void* d, size_t n) = 0;   // devolve quantos bytes leu
};
std::unique_ptr<Fonte> abrir_fonte(const std::string& caminho, std::string& erro);

namespace pacote {

bool e_pacote(const std::string& caminho);                      // termina em .zip ou .7z
bool dentro(const std::string& caminho, std::string* pacote = nullptr, std::string* entrada = nullptr);
// O jogo que está no pacote: "x.zip" vira "x.zip/jogo.cue". O que não é pacote volta igual; sem jogo dentro, vazio e o motivo.
// Um .m3u (solto ou no pacote) vira o primeiro disco dele.
std::string jogo(const std::string& caminho, std::string* erro = nullptr);
// D-387: todos os discos do jogo, na ordem, prontos para o núcleo abrir: as linhas do .m3u, os discos de um .pbp ou os irmãos pelo
// nome ("Jogo (Disc 1).chd", "Jogo (Disc 2).chd"), soltos ou no mesmo pacote. `qual` diz qual deles é o arquivo aberto.
std::vector<std::string> discos(const std::string& caminho, size_t& qual, std::string* erro = nullptr);
std::vector<std::string> linhas_m3u(const std::string& caminho);   // os arquivos que o .m3u cita, com a pasta dele na frente
bool existe(const std::string& caminho);
bool ler_inteiro(const std::string& caminho, std::vector<uint8_t>& d, std::string& erro, uint64_t max = ~0ull);

// Um disco compactado precisa de leitura em qualquer ponto: ele é aberto uma vez para esta pasta do cartão e fica lá.
void pasta_dos_abertos(const std::string& pasta);
uint64_t apagar_abertos(uint64_t quanto, const std::string& menos = {});   // os mais antigos primeiro; devolve os bytes soltos
// Quem abre um disco grande vê o andamento (vale só na thread que chamou); devolver false cancela.
using Andamento = std::function<bool(const std::string& nome, uint64_t feito, uint64_t total)>;
void andamento(Andamento f);
// Enquanto existir, um disco compactado só mostra o começo (para reconhecer o console), sem gastar o cartão.
struct SoOlhar {
    SoOlhar();
    ~SoOlhar();
};

}  // namespace pacote
}  // namespace rhemu::leitor
