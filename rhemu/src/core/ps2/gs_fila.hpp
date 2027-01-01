// RH-Emu — PS2: o desenho do GS noutra thread (Prompt PS2, D-443), no molde do RDP do N64 (D-423). Quem monta as primitivas (a VU1 e o
// GIF) só anota o que desenhar; a thread de vídeo pinta, pelo processador ou pela placa. Quem lê a memória do GS espera só pelas
// páginas de 8 KB que ainda têm desenho pendente. As paletas o jogo manda e o GS relê logo em seguida: para não esperar por elas, as
// imagens que chegam também vão para uma cópia da memória (a sombra), que vale nas páginas onde nada foi desenhado.
// No Switch as duas threads ficam no núcleo 1, e a do desenho tem prioridade menor: a VU1 passa na frente e o EE é solto antes.
#pragma once
#include <array>
#include <atomic>
#include <vector>

#include "../g3d/fila_video.hpp"
#include "gs.hpp"

namespace rhemu::ps2 {

class NaFila final : public Desenhista {
public:
    NaFila(std::unique_ptr<Desenhista> d, bool duas);
    ~NaFila() override { terminar(); }
    const char* nome() const override { return m_[0].d->nome(); }
    void primitiva(const EstadoGs& e, const VerticeGs* v, int tipo) override;
    uint32_t paleta(const uint32_t* cores) override;
    void imagem(ImagemGs& i, const uint8_t* d, uint32_t bytes, uint32_t ini, uint32_t n) override;
    uint8_t* para_cpu(bool vai_escrever, uint32_t ini, uint32_t n) override;
    const uint8_t* sem_esperar(uint32_t ini, uint32_t n) override;
    void fim_do_quadro() override;
    bool falhou() const override { return falhou_.load(std::memory_order_acquire); }
    bool pela_placa() const override { return placa_; }
    bool copia_desenhando() const override { return true; }
    std::string texto() const override { return fila_.texto() + (m_[1].d ? "; metade das linhas em mais uma (núcleo 2)" : ""); }
    void soltar(bool sim) override { terminar(), fila_.soltar(sim), fila2_.soltar(sim); }
    void terminar() { publicar(), esperar(senha_); }

private:
    static constexpr uint32_t kPartes = 8, kParte = 1u << 18, kPorLeva = 64;   // palavras de 32 bits: 8 MB
    enum Cmd : uint32_t { Estado = 1, Prim, Paleta, Imagem, Quadro };
    uint32_t* reservar(Cmd c, uint32_t n);
    void publicar();
    void esperar(uint32_t senha) { fila_.esperar(senha); if (m_[1].d) fila2_.esperar(senha); }
    // Quem pinta, e onde ele está na lista de comandos. Só a thread dele mexe nisto.
    struct Metade {
        std::unique_ptr<Desenhista> d;
        EstadoGs est{};
        uint32_t pal = 0;
    };
    void executar(Metade& m, const uint32_t* p, const uint32_t* fim);
    void marcar(uint32_t psm, uint32_t bp, uint32_t bw, uint32_t y0, uint32_t y1, uint32_t largura);
    void marcar(uint32_t ini, uint32_t n, bool sombra);

    Metade m_[2];                           // a segunda só existe pelo processador (D-446)
    const bool placa_;
    std::vector<uint32_t> arena_ = std::vector<uint32_t>((size_t)kPartes * kParte);
    std::vector<uint8_t> sombra_ = std::vector<uint8_t>(kVram + 80);
    std::array<uint32_t, 512> pag_{};       // a senha da última leva que mexe em cada página
    std::array<bool, 512> vale_{};          // a sombra é igual ao que a memória vai ser?
    uint32_t lida_ = 0, lida_n_ = 0;        // D-480: o que o jogo lê sem esperar: a sombra é acertada quando alguém esperar pela placa
    uint32_t parte_ = 0, onde_ = 0, ini_ = 0, na_leva_ = 0, senha_ = 0;
    uint32_t senha_parte_[kPartes] = {};
    uint64_t fp_ = 0;                       // o modo de ponto flutuante da leva: a VU1 desenha de dentro do programa dela
    EstadoGs est_{};
    bool tem_est_ = false;
    int my0_ = 1 << 20, my1_ = -1;          // as linhas já marcadas para este estado, nesta leva
    std::atomic<bool> falhou_{false};
    g3d::FilaVideo fila_, fila2_;           // por último: somem primeiro
};

}  // namespace rhemu::ps2
