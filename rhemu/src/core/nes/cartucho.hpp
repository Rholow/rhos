// RH-Emu — cartucho do NES: iNES e NES 2.0. Os mappers 0, 1, 2, 3, 4 e 7 (S2) ficam em cartucho.cpp; os outros, em
// mappers.cpp (D-386). Um mapper que não está em nenhum dos dois abre mesmo assim, como NROM, com aviso.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "som_extra.hpp"

namespace rhemu::nes {

class Serial;

enum class Espelho : uint8_t { Horizontal, Vertical, Tela0, Tela1, Quatro };

// Os registradores dos mappers novos: um bloco só, sem ponteiro, gravado inteiro no estado salvo.
struct EstadoMapper {
    uint8_t r[32] = {};
    uint8_t v = 0, sel = 0, modo = 0, ram = 0, tela = 0;  // último valor, seletor, modo, proteção da RAM, espelho
    uint8_t trava[2] = {1, 1};                            // MMC2/MMC4/165: último bloco $FD (0) ou $FE (1) lido
    uint16_t end = 0x8000;                                // último endereço escrito
    // Contador de IRQ por ciclo da CPU
    uint8_t irq_on = 0, irq_ack = 0, irq_modo = 0, atraso = 0, recarrega = 0;
    uint16_t cont = 0, recarga = 0;
    int16_t pre = 0;
    uint32_t longo = 0;
    // MMC5
    uint8_t em_quadro = 0, pendente = 0, linha = 0, ultimo_chr_b = 0, alto16 = 0;
    uint16_t chr5[12] = {};
    // EEPROM I2C da Bandai (24C01 e 24C02)
    uint8_t e_modo = 0, e_prox = 0, e_chip = 0, e_end = 0, e_dado = 0, e_bits = 0, e_saida = 0, e_scl = 0, e_sda = 0;
};

class Cartucho {
public:
    bool carregar(const std::vector<uint8_t>& arquivo, std::string& erro);
    void reiniciar();
    void botao_reset() { resets_++; }              // alguns multicarts trocam de jogo no Reset
    void escrever(uint32_t end, uint8_t v);        // $4020–$FFFF, fora do que está ligado direto no mapa
    bool ler(uint32_t end, uint8_t aberto, uint8_t& v);  // idem; false = barramento aberto
    void linha();                                  // relógio de linha (A12 no ponto 260: IRQ do MMC3)
    void comeco_linha(int y, bool render);         // MMC5 (contador de linhas) e 163
    void estado(Serial& s);
    static bool mapper_conhecido(int m);

    int mapper = 0, submapper = 0;
    bool bateria = false;
    std::vector<uint8_t> prg, chr, prg_ram, vram;
    std::vector<uint8_t> chr2;    // CHR-RAM além da CHR-ROM (TQROM e parecidos) e, no MMC5, a ExRAM
    bool chr_e_ram = false;
    bool irq = false;

    // Janelas da CPU: $6000 e as 4 de 8 KB de $8000 em diante; nulo = lida e escrita por ler() e escrever().
    uint8_t* prg_jan[5] = {};
    bool prg_esc[5] = {};
    uint8_t protegida = 0;       // $6000: um bit por 2 KB que não se escreve (N163)
    bool pagina_ff = false;      // 234: a leitura de $FF00–$FFFF passa por ler()
    // Janelas da PPU: CHR em 8 de 1 KB e as 4 telas.
    uint8_t* chr_jan[8] = {};
    bool chr_esc[8] = {};
    uint8_t* tela_jan[4] = {};
    bool tela_esc[4] = {};
    uint8_t* prg_janela(int i) { return prg_jan[i + 1]; }

    // O que a PPU precisa avisar ou perguntar.
    bool tem_trava = false;      // MMC2, MMC4 e 165: a leitura dos blocos $FD e $FE troca a CHR
    bool e_mmc5 = false, e_96 = false;
    void padrao_lido(uint32_t end);
    void tela_lida(uint32_t v);                            // 96: o banco vem do endereço da tela
    void mmc5_linha(bool sprite16);
    void mmc5_bloco(int coluna, int y, uint32_t v, uint32_t base_fy, uint8_t& pal, uint8_t& lo, uint8_t& hi);
    uint8_t* const* chr_dados();                           // as janelas que o $2007 vê

    // Contadores por ciclo da CPU.
    bool conta_ciclos() const { return conta_ciclos_; }
    void avancar_ate(uint32_t ciclo);
    void sincronizar(uint32_t ciclo) { ciclo_ = ciclo; }
    uint32_t ate_irq(uint32_t maximo) const;  // ciclos até a próxima mudança da IRQ (no máximo `maximo`)

    SomExtra som;

private:
    friend struct TesteCartucho;
    void atualizar();
    void atualizar_novo();
    void escrever_novo(uint32_t end, uint8_t v);
    void ligar_novo();     // tamanhos de RAM e chips do mapper (uma vez, ao carregar)
    void iniciar_novo();   // registradores ao ligar
    void atualizar_mmc3();
    void escrever_mmc3(uint32_t end, uint8_t v);
    uint32_t prg_mmc3(int jan, uint32_t p);
    void chr_mmc3(int jan, uint32_t p);
    void atualizar_mmc5();
    void escrever_mmc5(uint32_t end, uint8_t v);
    void escrever_vrc24(uint32_t end, uint8_t v);
    void escrever_n163(uint32_t end, uint8_t v);
    void escrever_fcg(uint32_t end, uint8_t v);
    void eeprom(uint8_t scl, uint8_t sda);
    void linha_rambo();
    int passo(EstadoMapper& e) const;   // um ciclo da CPU: 1 = liga a IRQ, 2 = desliga, 0 = nada
    void vrc_irq(uint8_t controle);

    // Janelas em unidades de banco; negativo conta do fim, e o que passa do tamanho dá a volta.
    void p8(int jan, int n);
    void p16(int jan, int n) { p8(jan * 2, volta(n, bancos(prg, 0x4000)) * 2), p8(jan * 2 + 1, volta(n, bancos(prg, 0x4000)) * 2 + 1); }
    void p32(int n);
    void c1(int jan, int n);
    void c1_ram(int jan, int n);        // da CHR-RAM extra
    void c2(int jan, int n) { for (int i = 0; i < 2; i++) c1(jan * 2 + i, n * 2 + i); }
    void c4(int jan, int n) { for (int i = 0; i < 4; i++) c1(jan * 4 + i, n * 4 + i); }
    void c8(int n) { for (int i = 0; i < 8; i++) c1(i, n * 8 + i); }
    void sem_chr();
    void sram(bool le, bool escreve, int banco = 0);
    void telas(int a, int b, int c, int d);
    void espelhar(Espelho e);
    void espelhar(bool horizontal) { espelhar(horizontal ? Espelho::Horizontal : Espelho::Vertical); }
    void espelhar4(int v);              // 0 vertical, 1 horizontal, 2 tela 0, 3 tela 1
    static int bancos(const std::vector<uint8_t>& m, size_t tam) { return m.size() < tam ? 1 : (int)(m.size() / tam); }
    static int volta(int n, int total) { return ((n % total) + total) % total; }

    Espelho espelho_cabecalho_ = Espelho::Horizontal;
    bool novo_ = false, conta_ciclos_ = false, mmc3_ = false;
    bool uma_tela_ = false;             // bit das 4 telas sem o vertical: no mapper 30, uma tela só
    uint8_t resets_ = 0;
    uint32_t ciclo_ = 0;
    // registradores dos mappers da S2 (e o MMC3 e o MMC1 dos parecidos)
    uint8_t r_[8] = {};
    uint8_t shift_ = 0, cont_ = 0, controle_ = 0x0C, chr0_ = 0, chr1_ = 0, prg_reg_ = 0;
    uint8_t seletor_ = 0, latch_ = 0, contador_ = 0, espelho_reg_ = 0;
    bool recarga_ = false, irq_ligado_ = false;
    EstadoMapper e_;
    // MMC5
    uint8_t* chr_fundo_[8] = {};
    std::vector<uint8_t> tela_vazia_, tela_cheia_;
    std::vector<uint8_t> vazio_;        // CHR desligada (93, 185): 1 KB com o byte baixo do endereço
};

}  // namespace rhemu::nes
