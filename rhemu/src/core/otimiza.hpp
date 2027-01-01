// RH-Emu — as otimizações que o dono pode ligar (Prompt O, D-475): o que é igual em todos os núcleos. Cada núcleo usa só as que
// tem como fazer; quais são, em que console e o que cada modo de velocidade liga está em otimizacoes.hpp. De fábrica, aqui, tudo
// desligado: um núcleo sem ajuste nenhum (os testes) roda no modo Exato.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>

namespace rhemu {

// Pulo de quadros (D-476). A CPU, os chips e o som do console andam igual: só deixa de ser pintada uma unidade de desenho (um
// quadro nos 2D; o que vai para um dos buffers da tela nos 3D). Quem desenha pergunta proximo() no começo de cada unidade.
class PuloQuadros {
public:
    static constexpr int kSeguidos = 3;
    bool definir(const std::string& v) {
        auto_ = v == "auto";
        fixo_ = auto_ ? 0 : std::min(std::max(std::atoi(v.c_str()), 0), kSeguidos);
        if (!ligado()) seguidos_ = 0, pula_ = false;
        return true;
    }
    bool ligado() const { return auto_ || fixo_; }
    void atrasado(bool sim) { atrasado_ = sim; }
    bool proximo() {
        pula_ = auto_ ? atrasado_ && seguidos_ < kSeguidos : seguidos_ < fixo_ && comecou_;
        comecou_ = true;   // o primeiro de todos sai sempre: sem ele não há o que repetir
        seguidos_ = pula_ ? seguidos_ + 1 : 0;
        pula_ ? pulados++ : pintados++;
        return pula_;
    }
    void pinta_este() { pula_ = false, comecou_ = true, seguidos_ = 0, pintados++; }
    bool pula() const { return pula_; }
    std::string texto() const { return ligado() ? "; quadros pulados: " + std::to_string(pulados) + " de " + std::to_string(pulados + pintados) : std::string(); }
    uint64_t pulados = 0, pintados = 0;

private:
    bool auto_ = false, atrasado_ = false, pula_ = false, comecou_ = false;
    int fixo_ = 0, seguidos_ = 0;
};

// O pulo nos consoles que pintam na memória de vídeo e depois escolhem o que a tela mostra (PSP, PS2, N64, PS1): a unidade é o que
// vai para um dos buffers da tela, do primeiro desenho nele até o primeiro no outro. O que é pintado fora da tela (reflexos,
// sombras, telas dentro da tela) sai sempre. Um jogo de um buffer só nunca troca de alvo, e por isso não pula: nele cada quadro
// pode estar sendo pintado por cima do anterior. Quando o jogo pinta tudo numa tela de trabalho e só copia para a visível (muitos do
// PS2 e alguns do PSP), a unidade vai de uma troca da tela visível (virou) até a outra, e a de trabalho entra no pulo se ela é
// pintada de novo a cada unidade: uma imagem feita uma vez só nunca se perde. Se a tela mostra um lugar em que ninguém pinta direto
// (uma janela no meio de dois buffers, por exemplo), não há como saber de que quadro ela é: nada é pulado. A primeira imagem depois de uma parada também sai sempre: um jogo que pinta uma
// tela e fica nela não teria outra para mostrar.
class PuloTrocas : public PuloQuadros {
public:
    static constexpr uint32_t kFora = ~0u;
    // A tela conhecida para a qual f(endereço) é verdade; kFora = nenhuma.
    template <class F> uint32_t achar(F f) const {
        for (const Tela& t : t_) if (t.tem && f(t.e)) return t.e;
        return kFora;
    }
    // Só para o PS2 e o PSP: o jogo mandou mostrar outra tela (chamado na hora da escrita, não no quadro seguinte).
    void virou() { if (ligado()) virou_ = true; }
    bool na_virada() const { return virou_; }
    // Vai pintar numa tela de trabalho (do tamanho da visível, mas fora dela).
    bool grande(uint32_t e) {
        if (!ligado()) return true;
        parado_ = 0;
        if (virou_) unidade_nova();
        Fora* x = &fora_[0];
        for (Fora& f : fora_) {
            if (f.e == e) { x = &f; break; }
            if (f.unidade < x->unidade) x = &f;
        }
        if (x->e != e) *x = {e, unidade_, 0};
        if (x->unidade != unidade_) x->seguidas = x->unidade + 1 == unidade_ ? std::min(x->seguidas + 1, 9) : 0, x->unidade = unidade_;
        if (x->seguidas < 3) return true;
        com_fora_ = kParado;
        return !pula_unidade_ || cego_;
    }
    // A tela passou a mostrar o buffer que começa em `e`. (Vale também sem o pulo: os efeitos de buffer perguntam o que é tela.)
    void mostra(uint32_t e) {
        for (Tela& t : t_) if (t.tem && t.e == e) return;
        t_[vez_++ % kTelas] = {e, true, true, 0, 0, 0};
        ultimo_ = kNenhum, tela_ = -1;
    }
    // Vai pintar no alvo `e`: verdadeiro = pinte.
    bool pinta(uint32_t e) {
        if (!ligado()) return true;
        parado_ = 0;
        if (com_fora_) {
            if (virou_) unidade_nova();
            ultimo_ = kNenhum;
            for (int k = 0; k < kTelas; k++) {
                Tela& t = t_[k];
                if (!t.tem || t.e != e) continue;
                t.vista = quadro_;
                if (cego_) return t.valida = true;
                if (t.unidade != unidade_) t.unidade = unidade_, t.valida = !pula_unidade_, t.partes = 0, tela_ = k;
                return t.valida;
            }
            return true;
        }
        if (e == ultimo_) return sai_;
        ultimo_ = e, sai_ = true;
        for (int k = 0; k < kTelas; k++) {
            if (!t_[k].tem || t_[k].e != e) continue;
            t_[k].vista = quadro_;
            if (k != tela_) {
                if (cego_) pinta_este(), t_[k].valida = true;
                else if (tela_ >= 0 && desde_ <= kSeguido) t_[k].valida = !proximo();
                else pinta_este(), t_[k].valida = true;
                tela_ = k, desde_ = 0, t_[k].partes = 0;
            }
            sai_ = t_[k].valida;
            break;
        }
        return sai_;
    }
    // O jogo escreveu a imagem ali por outro caminho (um vídeo, uma cópia), `parte` de cada 4096 da tela: com metade dela, a imagem vale.
    static constexpr uint32_t kInteira = 4096;
    void escreveu(uint32_t e, uint32_t parte = kInteira) {
        if (!ligado()) return;
        for (Tela& t : t_)
            if (t.tem && t.e == e && (t.partes += parte) >= kInteira / 2) t.valida = true, t.vista = quadro_, ultimo_ = kNenhum;
    }
    // Uma vez por quadro do console: o buffer que a tela mostra foi pintado? Se não, repete-se a imagem de antes.
    bool vale(uint32_t e) {
        if (!ligado()) return true;
        desde_++, quadro_++;
        if (cego_) cego_--;
        if (com_fora_) com_fora_--;
        if (++parado_ > kParado) tudo_vale();   // o jogo parou de pintar pela GPU: o que está lá é a imagem
        for (const Tela& t : t_) {
            if (!t.tem || t.e != e) continue;
            if (!parado_ || quadro_ - t.vista <= kParado) return t.valida;
            cego_ = kParado;   // mostra e não pinta aqui
            return true;
        }
        return true;
    }
    void tudo_vale() { for (Tela& t : t_) t.valida = true; parado_ = 0, ultimo_ = kNenhum, tela_ = -1, pula_unidade_ = false; }
    void esquecer() {
        for (Tela& t : t_) t = {};
        for (Fora& f : fora_) f = {};
        ultimo_ = kNenhum, tela_ = -1, parado_ = desde_ = com_fora_ = cego_ = 0, unidade_ = 1, quadro_ = 2 * kParado, pula_unidade_ = virou_ = false;
    }

private:
    static constexpr int kTelas = 4, kParado = 12, kSeguido = 6;
    static constexpr uint32_t kNenhum = ~0u - 1;
    struct Tela { uint32_t e = 0; bool tem = false, valida = true; uint32_t partes = 0, unidade = 0, vista = 0; } t_[kTelas];
    struct Fora { uint32_t e = ~0u, unidade = 0; int seguidas = 0; } fora_[4];
    void unidade_nova() {
        virou_ = false, unidade_++;
        if (!com_fora_) pula_unidade_ = false;
        else if (desde_ > kSeguido) pinta_este(), pula_unidade_ = false;
        else pula_unidade_ = proximo();
        desde_ = 0;
    }
    uint32_t unidade_ = 1, quadro_ = 2 * kParado;
    int cego_ = 0;       // por quantos quadros ainda não se pula nada
    int com_fora_ = 0;   // por quantos quadros ainda vale a conta com a tela de trabalho
    bool virou_ = false, pula_unidade_ = false;
    uint32_t ultimo_ = kNenhum, vez_ = 0;
    int tela_ = -1, parado_ = 0, desde_ = 0;
    bool sai_ = true;
};

// Velocidade da CPU emulada (D-477), como o "EE Cycle Rate" do PCSX2 e o "CountPerOp" do Mupen64Plus: quanto tempo do console passa
// a cada ciclo da CPU, em oitavos. Mais leve = cada instrução "demora" mais, e o aparelho executa menos delas por quadro.
struct VelocidadeCpu {
    uint32_t oitavos = 8, pedido = 8;
    void definir(const std::string& v) { pedido = v == "leve" ? 11 : v == "muito_leve" ? 16 : v == "rapida" ? 6 : 8; }
    // A troca entra num ponto em que o núcleo acabou de acertar as contas do tempo; devolve se algo mudou.
    bool valer() {
        const bool m = oitavos != pedido;
        oitavos = pedido;
        return m;
    }
    bool normal() const { return oitavos == 8; }
    uint64_t tempo(uint64_t ciclos) const { return normal() ? ciclos : ciclos * oitavos / 8; }
    uint64_t ciclos(uint64_t tempo) const { return normal() ? tempo : (tempo * 8 + oitavos - 1) / oitavos; }   // os que passam deste tempo, por cima
    uint64_t ciclos_ate(uint64_t tempo) const { return normal() ? tempo : tempo * 8 / oitavos; }               // por baixo
};

struct Otimiza {
    PuloTrocas pulo;
    VelocidadeCpu cpu;
    bool efeitos = false, leituras = false, texturas = false, repetidos = false, disco = false;
    int resolucao = 2;   // em metades: 1 = 0,5x; 2 = 1x; 4 = 2x
    static constexpr uint32_t kQuadrosTextura = 8;   // textura preguiçosa: de quantos em quantos quadros ela é conferida

    // Verdadeiro = a chave é uma destas.
    bool definir(const std::string& k, const std::string& v) {
        const bool sim = v == "1" || v == "sim";
        if (k == "pular_quadros") pulo.definir(v);
        else if (k == "cpu_console") cpu.definir(v);
        else if (k == "pular_efeitos") efeitos = sim;
        else if (k == "pular_leituras") leituras = sim;
        else if (k == "textura_preguicosa") texturas = sim;
        else if (k == "pular_repetidos") repetidos = sim;
        else if (k == "disco_rapido") disco = sim;
        else if (k == "resolucao") resolucao = v == "0.5" ? 1 : v == "2" ? 4 : 2;
        else return false;
        return true;
    }
};

}  // namespace rhemu
