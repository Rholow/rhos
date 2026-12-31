// RH-Emu — PSP: arquivos (IoFileMgrForUser), S5, D-87. O Memory Stick é uma pasta de verdade no cartão (sem diferenciar
// maiúsculas, como o FAT do PSP), o UMD é a imagem do jogo e "host0:" só existe nos testes.
#pragma once
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "psp.hpp"

namespace rhemu::psp {

enum class Disp : uint8_t { Nenhum, Ms, Host, Flash, Umd, UmdCru, Tty, Emulador };

struct ArqAberto {
    int fd = 0;
    Disp disp = Disp::Nenhum;
    std::string caminho, real;   // no PSP e no disco do aparelho
    uint32_t flags = 0;
    uint64_t pos = 0;
    FILE* f = nullptr;
    uint32_t lba = 0;            // UMD
    uint64_t tam = 0;
    // Operação em segundo plano.
    uint8_t op = 0;              // 0 nada, 1 na fila, 2 pronta (resultado não recolhido)
    uint8_t tipo = 0;            // o que fazer na hora marcada
    uint32_t oa = 0, on = 0;
    int64_t oseek = 0;
    int whence = 0;
    int64_t res = 0;
    bool fechar = false;
    int cb = 0;
    uint32_t cb_arg = 0;
};
struct PastaAberta {
    struct Item { std::string nome; uint32_t tam; bool pasta; uint32_t lba; int64_t hora; };
    std::vector<Item> itens;
    size_t k = 0;
    int fd = 0;
};

struct Io {
    std::string pasta_host, cwd = "ms0:/";
    leitor::Disco disco;
    bool tem_disco = false;
    std::vector<std::unique_ptr<ArqAberto>> abertos;
    std::vector<std::unique_ptr<PastaAberta>> pastas;
    int cb_ms = 0;

    ~Io();
    void reiniciar(Psp& p);
    void evento(Psp& p, int fd);
    bool colher(Psp& p, int fd, uint32_t pr, uint32_t& r);
    void arq(Psp& p, Arq& a);
    ArqAberto* achar(int fd);
    int livre() const;
    // Separa o dispositivo e devolve o caminho absoluto; erro diferente de 0 = não serve.
    uint32_t separar(Psp& p, const std::string& c, Disp& d, std::string& rel);
    std::string real(Psp& p, Disp d, const std::string& rel, bool criar);
    uint32_t abrir(Psp& p, const std::string& c, uint32_t flags, std::unique_ptr<ArqAberto>& saida);
    int64_t ler(Psp& p, ArqAberto& f, uint32_t e, uint32_t n);
    int64_t escrever(Psp& p, ArqAberto& f, uint32_t e, uint32_t n);
    int64_t mover(ArqAberto& f, int64_t o, int w);
    uint32_t ler_tudo(Psp& p, const std::string& c, std::vector<uint8_t>& d);
    bool ler_aberto(Psp& p, int fd, std::vector<uint8_t>& d);
    bool ler_umd(uint32_t lba, uint64_t pos, uint8_t* d, uint32_t n);
};

}  // namespace rhemu::psp
