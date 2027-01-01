// license:BSD-3-Clause
// copyright-holders:David Haywood, Angelo Salese, R. Belmont, Mariusz Wojcieszek
// RH-Emu — o bloco do CD do Saturn em alto nível (D-134): os comandos, os filtros, os 200 setores de memória e o sistema de arquivos.
// O protocolo vem do MAME (sega/saturn_cd_hle.cpp, BSD-3); os tempos, os buffers e a leitura do disco foram escritos aqui.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "../ps1/disco.hpp"

namespace rhemu::sat {

class BlocoCd {
public:
    static constexpr int kBlocos = 200, kFiltros = 24;
    enum Hirq : uint16_t { Cmok = 1, Drdy = 2, Csct = 4, Bful = 8, Pend = 0x10, Dchg = 0x20, Esel = 0x40, Ehst = 0x80, Ecpy = 0x100, Efls = 0x200, Scdq = 0x400, Mped = 0x800, Mpcm = 0x1000, Mpst = 0x2000 };
    enum Situacao : uint8_t { Ocupado = 0, Pausa = 1, Parado = 2, Tocando = 3, Procurando = 4, Varrendo = 5, Aberto = 6, SemDisco = 7, Erro = 9 };
    struct Filtro { uint32_t fad, n; uint8_t modo, fid, chan, smm, cim, smv, civ, sim, nao, zero[3]; };   // zero: sem ele, o enchimento levava lixo da pilha para o estado salvo
    struct Bloco { uint32_t fad; uint16_t tam; uint8_t fid, chan, sub, cod, usado; uint8_t d[2352]; };
    struct Particao { uint8_t b[kBlocos]; uint32_t n; };
    struct Arquivo { uint32_t fad, tam; uint8_t unidade, espaco, fid, atrib; };
    struct Estado {
        uint64_t t_setor, t_cmd, t_period, t_busca;
        uint16_t hirq, mascara, cr[4], resp[4];
        uint8_t escritos, pendente, le_resp, situacao, depois, cdrom, repete, max_repete, velocidade, ligado, ultimo_buffer, autenticado;
        uint32_t fad, ini, fim, destino;            // toca de ini até fim (exclusivo)
        uint32_t cheio;                             // parou porque a memória encheu
        uint32_t entra, sai;                        // tamanho do setor
        uint32_t tam_calc;
        // transferência
        uint32_t tr_tipo, tr_pos, tr_n, tr_part, tr_ini, tr_qtd, tr_palavras;
        uint32_t arq_n, arq_prim, lendo_arq;
        uint32_t livres;
        uint8_t disp;                               // filtro ligado ao leitor
        Filtro f[kFiltros];
        Particao p[kFiltros];
        // som do disco: amostras prontas de até dois setores
        uint32_t cdda_n, cdda_pos;
        int16_t cdda[4 * 1176];
        uint8_t buf[408 + 254 * 12];
    } e{};
    std::array<Bloco, kBlocos> bloco{};
    std::vector<Arquivo> dir;
    ps1::Disco disco;
    uint32_t hz = 28636360;
    bool rapido = false;                             // D-479: leitura de disco rápida
    void* dono = nullptr;
    void (*mudou)(void*) = nullptr;                  // HIRQ e máscara: a linha de interrupção

    void reiniciar(uint64_t t);
    uint32_t ler(uint32_t o, uint64_t t);            // registrador de 16 bits
    void esc(uint32_t o, uint16_t v, uint64_t t);
    uint16_t ler_dado();
    void esc_dado(uint16_t v);
    bool linha() const { return e.hirq & e.mascara; }
    uint64_t evento() const { return std::min(std::min(e.t_setor, e.t_cmd), std::min(e.t_period, e.t_busca)); }
    void andar(uint64_t t);
    void som(int16_t* s);                            // uma amostra do CD de áudio
    bool dados(uint32_t fad, uint8_t* d);            // 2048 bytes
    void abrir_tampa();                              // tira o disco
    void fechar_tampa(uint64_t t);                   // com o que estiver em `disco`
    void refazer_dir() { ler_dir(dir_fad_, dir_tam_); }
    uint32_t dir_fad_ = 0, dir_tam_ = 0;

private:
    void comando(uint64_t t);
    void aviso(uint16_t h) { e.hirq |= h; mudou(dono); }
    void padrao(uint8_t extra = 0);
    void responder(uint16_t a, uint16_t b, uint16_t c, uint16_t d) { e.resp[0] = a, e.resp[1] = b, e.resp[2] = c, e.resp[3] = d; }
    uint16_t topo(uint8_t extra = 0) const;
    void rejeitar() { responder(0xFF00, 0xFFFF, 0xFFFF, 0xFFFF); aviso(Cmok); }
    void esperar();
    void setor(uint64_t t);
    void parar(uint8_t s) { e.situacao = s; }
    void buscar(uint64_t t, uint32_t fad, uint8_t depois);
    uint64_t passo() const;
    bool guardar(uint32_t fad, const uint8_t* cru);
    int livre();
    void soltar(int p, uint32_t ini, uint32_t n);
    bool faixa(int p, uint32_t& ini, uint32_t& n) const;
    void ler_dir(uint32_t fad, uint32_t tam);
    void tocar(uint64_t t);
    void fim_transferencia();
    uint32_t fad_da_faixa(int n) const;
    void filtro_novo(int k) { e.f[k] = {0, 0, 0, 0, 0, 0, 0, 0, 0, (uint8_t)k, 0xFF, {}}; }
};

}  // namespace rhemu::sat
