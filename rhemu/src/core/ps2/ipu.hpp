// RH-Emu — IPU do PS2 (D-118): o decodificador de MPEG-1 e MPEG-2 dos vídeos dos jogos (.pss). Nosso, pela norma ISO/IEC
// 13818-2 (códigos, quantização, varreduras) e pelos comandos e registradores publicados no ps2sdk.
//
// O jogo lê os cabeçalhos e os vetores de movimento (VDEC e FDEC) e faz a compensação; a IPU decodifica os blocos (IDEC e
// BDEC) e troca de YCbCr para RGB (CSC). Um comando pega dados da fila de entrada (8 blocos de 16 bytes) e, se faltarem,
// volta ao começo do macrobloco e espera: o jogo pode parar o DMA a qualquer hora e contar os bits que sobraram.
#pragma once
#include <cstdint>
#include <functional>
#include <vector>

namespace rhemu::ps2 {

class Ipu {
public:
    std::function<void()> interrupcao;       // fim de comando (INTC 8)
    std::function<void()> mais;              // a entrada secou no meio de um comando: quem usa pode mandar mais
    void reiniciar();
    uint32_t receber(const uint8_t* d, uint32_t qwc);    // quantos blocos couberam
    uint32_t entregar(uint8_t* d, uint32_t qwc);         // quantos blocos havia
    uint32_t ler(uint32_t r);                            // deslocamento a partir de 0x10002000, 32 bits
    void comando(uint32_t v);
    void controle(uint32_t v);
    void rodar();                                        // anda o comando até acabar, secar ou encher a saída
    bool ocupada() const { return ocupada_; }
    bool so_registrador() const { return (cmd_ >> 28) == 3 || (cmd_ >> 28) == 4; }   // VDEC e FDEC: não tocam na memória
    uint64_t passos = 0, macroblocos = 0;
    void estado(const std::function<void(void*, size_t)>& f);

private:
    static constexpr uint32_t kFila = 8;
    static constexpr uint32_t kDentro = 0x4000;
    // ---- bits
    bool ter(uint32_t bits);
    uint32_t ver(uint32_t n);                // próximos n bits (1 a 32), sem andar
    void andar(uint32_t n) { pos_ += n; }
    uint32_t pegar(uint32_t n) { const uint32_t v = ver(n); andar(n); return v; }
    void firmar();                           // esquece os blocos já usados
    void acabar();
    // ---- comandos
    bool passo();                            // falso = faltou dado
    bool vdec();
    bool idec();
    bool bdec();
    bool csc(bool pacote);
    bool matriz();
    bool fim_de_fatia();
    uint32_t incremento();
    uint32_t tipo_mb(uint32_t pct);
    bool bloco(int k, bool intra, int16_t* saida, uint32_t passo);
    void cores(const uint8_t* y, const uint8_t* cb, const uint8_t* cr, uint32_t* rgb) const;
    void sair_cores(const uint32_t* rgb, bool em16, bool pontilhar);
    void sair(const void* d, uint32_t n);
    uint32_t escala(uint32_t cod) const;
    void zerar_dc() { dc_[0] = dc_[1] = dc_[2] = 128 << (ctrl_ >> 16 & 3); }

    uint8_t dentro_[kDentro + 16] = {};      // blocos que o decodificador já puxou
    uint32_t tem_ = 0, pos_ = 0;             // bytes e bit de agora
    uint8_t fila_[kFila][16] = {};
    uint32_t na_fila_ = 0;
    std::vector<uint8_t> saida_;
    uint32_t lido_ = 0;                      // quanto da saída já foi
    bool secou_ = false;

    uint32_t cmd_ = 0, ctrl_ = 0, dado_ = 0;
    bool ocupada_ = false, pulou_ = false, comecou_ = false, feito_ = false;
    uint32_t resta_ = 0, qs_ = 1, cbp_ = 0;
    int32_t dc_[3] = {128, 128, 128};
    uint8_t q_[2][64] = {};
    uint16_t vq_[16] = {};
    uint32_t th_[2] = {};
};
}  // namespace rhemu::ps2
