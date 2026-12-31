// RH-Emu — a rede de segurança da imagem do PS2 (D-438) e do PSP (D-568). O jogo nunca pode ficar só com a tela preta sem o dono ver nada:
//   1. a placa deu 5 s seguidos de tela preta com o jogo desenhando: o desenho passa para o processador;
//   2. a imagem apareceu no processador: a placa é provada de novo. Se nela a imagem também aparece e muda, era só o jogo
//      (uma carga demorada), e ele segue na placa. Se não, o jogo fica no processador, e o app grava isso no ajuste dele;
//   3. o processador também deu 5 s de preto: aparece o desenho mais novo do jogo no lugar do que ele mandou para a tela.
// Aqui só há a conta, sem relógio nem placa: quem usa diz quanto tempo passou. Ver nucleo_ps2.cpp e nucleo_psp.cpp.
#pragma once
#include <algorithm>
#include <cstdint>

namespace rhemu {

class RedeImagem {
public:
    enum Acao { Nada, Processador, Placa, Gravar, Desenho, Avisar };
    static constexpr double kPreta = 5, kProva = 3, kVolta = 5, kAviso = 8;
    static constexpr int kFirme = 30, kProvas = 2, kDiferentes = 8;   // quadros com imagem para confiar nela; provas da placa; imagens que a absolvem

    void recomecar() { *this = {}; }
    bool mostrar_desenho() const { return desenho_; }
    bool provando() const { return fase_ == Provando; }   // só aí a soma da imagem faz falta
    // Depois de cada quadro. preta: a tela que o jogo mandou; desenhou: ele desenhou; soma: a da imagem, só enquanto provando().
    Acao quadro(bool preta, bool desenhou, uint64_t soma, bool placa, double s) {
        fase_s_ += s;
        if (preta) {
            preta_s_ += s, pretos_++, com_desenho_ += desenhou, firme_ = 0;
        } else {
            preta_s_ = 0, pretos_ = com_desenho_ = 0, viu_ = true;
            if (++firme_ >= kFirme) desenho_ = false;
        }
        // Um jogo a 15 quadros por segundo só desenha num de cada quatro apagamentos da tela.
        const bool presa = preta_s_ >= kPreta && com_desenho_ * 6 >= pretos_ && com_desenho_ >= 10;
        switch (fase_) {
            case Provando:
                // O que o processador deixou continua nos dois ou três quadros do jogo e se alterna na tela: só mais imagens
                // diferentes do que isso provam que a placa desenha.
                prova_q_++;
                if (!preta && std::find(vistas_, vistas_ + mexeu_, soma) == vistas_ + mexeu_) vistas_[mexeu_++] = soma;
                if (mexeu_ == kDiferentes) return ir(Normal, Nada);
                if (fase_s_ >= kProva && prova_q_ > 2 * kFirme) return ir(Conferindo, Processador);
                return Nada;
            case Conferindo:
                if (firme_ >= kFirme) return ir(Normal, Gravar);
                if (fase_s_ >= kVolta) return ir(Trocado, Nada);
                return Nada;
            case Trocado:
                if (firme_ >= kFirme) {
                    if (provas_ >= kProvas) return ir(Normal, Gravar);
                    provas_++;
                    return ir(Provando, Placa);
                }
                break;
            case Normal:
                if (presa && placa) return ir(Trocado, Processador);
        }
        if (presa && !placa && !desenho_) return desenho_ = true, Desenho;
        if (!viu_ && !avisou_ && preta_s_ >= kAviso && com_desenho_ < 10) return avisou_ = true, Avisar;
        return Nada;
    }

private:
    enum Fase { Normal, Trocado, Provando, Conferindo };
    Acao ir(Fase f, Acao a) {
        fase_ = f, fase_s_ = preta_s_ = 0, pretos_ = com_desenho_ = firme_ = prova_q_ = mexeu_ = 0;
        return a;
    }
    Fase fase_ = Normal;
    uint64_t vistas_[kDiferentes] = {};
    double preta_s_ = 0, fase_s_ = 0;
    int pretos_ = 0, com_desenho_ = 0, firme_ = 0, prova_q_ = 0, mexeu_ = 0, provas_ = 0;
    bool viu_ = false, avisou_ = false, desenho_ = false;
};
}  // namespace rhemu
