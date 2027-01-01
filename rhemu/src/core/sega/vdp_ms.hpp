// RH-Emu — VDP do Master System e do Game Gear (S4b, D-82). Derivado do ares (ms/vdp, ISC, third_party/ares), com
// o mesmo comportamento, andando por eventos: um por linha (684 meios-pontos = 228 ciclos do Z80), com a linha
// desenhada em trechos quando um registrador, a paleta ou a VRAM muda no meio dela.
// O tempo é contado em ciclos do Z80.
#pragma once
#include <cstddef>
#include <cstdint>

namespace rhemu::sega {

class VdpMs {
public:
    static constexpr uint32_t kCiclosLinha = 228;
    static constexpr int kLargura = 256, kAltura = 240;

    // `revisao1` = 315-5124 (só 192 linhas e a máscara da tabela de nomes); `gg` = paleta de 12 bits do Game Gear.
    void reiniciar(bool gg, bool pal, bool revisao1);

    void andar(uint64_t t);
    uint64_t proximo_evento() const { return e_.linha_ini + kCiclosLinha; }
    bool evento_com_irq() const;  // o próximo começo de linha pode pedir interrupção
    bool irq() const { return (e_.quadro_pend && (e_.reg[1] & 0x20)) || (e_.linha_pend && (e_.reg[0] & 0x10)); }

    uint8_t ler_dado(uint64_t t);
    uint8_t ler_estado(uint64_t t);
    void escrever_dado(uint8_t v, uint64_t t);
    void escrever_controle(uint8_t v, uint64_t t);
    uint8_t contador_v(uint64_t t);
    uint8_t contador_h() const;
    void travar_h(uint64_t t);

    bool quadro_pronto = false, sem_imagem = false;   // sem_imagem: D-476
    int linhas() const;  // 192, 224 ou 240
    const uint32_t* tela() const { return tela_; }

    static constexpr size_t tamanho_estado() { return sizeof(Estado) + 0x4000; }
    void salvar(uint8_t* d) const;
    void carregar(const uint8_t* d);

private:
    struct Estado {
        uint64_t linha_ini;
        uint16_t v, h_trava, end;
        uint8_t reg[16];
        uint16_t cram[32];
        uint8_t codigo, segundo, leitura, trava_cram;
        uint8_t conta_linha, linha_pend, quadro_pend, colisao, excesso, excesso_ind;
        uint8_t rolagem_h, rolagem_v, gg, pal, rev1;
    };
    void nova_linha();
    void montar_sprites();
    void desenhar_ate(uint64_t t);
    void desenhar(int x0, int x1);
    void desenhar_modo4(int x0, int x1);
    void desenhar_tms(int x0, int x1);
    void registrador(uint32_t r, uint8_t v);
    void recalcular_cores();
    uint32_t cor(uint32_t k) const;
    int modo() const {
        return (e_.reg[1] >> 4 & 1) | (e_.reg[0] >> 1 & 1) << 1 | (e_.reg[1] >> 3 & 1) << 2 | (e_.reg[0] >> 2 & 1) << 3;
    }
    uint32_t total() const { return e_.pal ? 313 : 262; }

    Estado e_{};
    uint8_t vram_[0x4000] = {};
    // Não vai para o estado (salvo entre quadros, fora da parte visível):
    int desenhado_ = 256;
    uint8_t spr_[256] = {}, bate_[256] = {};
    uint32_t cores_[32] = {};
    uint32_t tela_[kLargura * kAltura] = {};
};

}  // namespace rhemu::sega
