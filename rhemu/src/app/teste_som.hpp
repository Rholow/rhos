// RH-Emu — "Teste de som" (Prompt S, D-541), no menu da lista: 5 s de um seno de 1 kHz pelo caminho inteiro do som, sem
// núcleo, e 5 s de um programa nosso no núcleo do NES. Sai um texto com os números e um .wav com o que foi mandado ao
// aparelho (som nosso). Diz se o ruído nasce no caminho do som, no núcleo ou depois deles (a tela, a caixa, o cabo).
#pragma once
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "medir_som.hpp"
#include "ritmo.hpp"
#include "rom_som.hpp"
#include "som.hpp"

namespace rhemu::app {

class TesteSom {
 public:
  static constexpr int kQuadros = 300;          // de cada parte: 5 s
  static constexpr int kAmplitude = 8000;       // 1 kHz a toda altura incomoda
  static constexpr double kTaxaSeno = 32040, kFpsSeno = 60.0988;   // como o SNES: o caso em que o reamostrador mais trabalha

  struct Parte {
    std::string nome, erro;
    double taxa = 0, omin = 0, omax = 0, amin = 1, amax = 1;
    unsigned faltas = 0, emendas = 0;
    int lentos = 0;                             // quadros da tela que passaram de 20 ms
    double fundo = 0, pior = 0, tom = 0;        // só no seno: ruído em dB do fundo de escala (mediana e pior janela), Hz
    int salto = 0;                              // maior diferença entre duas amostras seguidas
  };

  // `arquivo`: onde o programa do NES fica no cartão enquanto o teste roda.
  TesteSom(Plataforma& p, bool pelo_som, const std::string& arquivo) : p_(p), saida_(p) {
    ritmo_.pelo_som(pelo_som);
    saida_.pular_video = true;
    saida_.copia = &mandado_;
    partes_[0].nome = "Seno de 1 kHz, sem núcleo", partes_[1].nome = "Programa do NES";
    partes_[0].taxa = kTaxaSeno;
    const auto rom = rom_som_nes();
    nes_ = abrir_nucleo("nes", Pastas(), partes_[1].erro);
    if (nes_ && !(gravar_atomico(arquivo, rom, partes_[1].erro) && nes_->carregar_jogo(arquivo, partes_[1].erro))) nes_.reset();
    if (nes_) partes_[1].taxa = nes_->av().taxa_audio, partes_[1].erro.clear();
    p_.gravar_som(48000 * 12);
    comecar_parte();
  }

  // Um quadro da tela. false = acabou.
  bool passo(double agora) {
    const double dt = antes_ > 0 ? agora - antes_ : 1 / Ritmo::kTela;
    antes_ = agora;
    if (parte_ >= 2) {   // o que ainda está na fila termina de tocar
      saida_.silencio();
      return ++cauda_ < 20;
    }
    if (dt > 0.02) partes_[parte_].lentos++;
    const double fps = parte_ == 0 ? kFpsSeno : nes_->av().fps;
    const int n = ritmo_.quadros(fps, 1, saida_.quadro(dt, andou_, ritmo_.divida(fps), ritmo_.pode()));
    for (int i = 0; i < n; i++, quadro_++) {
      if (parte_ == 1) nes_->rodar_quadro(saida_);
      else seno();
    }
    andou_ = Ritmo::andou(fps, n);
    if (quadro_ >= kQuadros) {
      terminar_parte();
      parte_ = parte_ == 0 && nes_ ? 1 : 2;
      if (parte_ == 1) comecar_parte();
      else saida_.parar();
    }
    return true;
  }

  // Depois do fim: os números que saem do que foi gravado.
  void medir() {
    wav_ = p_.som_gravado();
    aparelho_ = !wav_.empty();
    if (!aparelho_) wav_ = mandado_;
    const size_t n = wav_.size() / 2;
    size_t de = 0;
    while (de < n && !wav_[de * 2] && !wav_[de * 2 + 1]) de++;
    // O seno vai do começo do som até perto dos 5 s; as pontas (a subida e a troca) ficam de fora.
    const size_t meio = std::min(n, de + 48000 * 4 + 24000);
    std::vector<double> f;
    constexpr size_t kJanela = 4096;
    for (size_t i = de + 24000; i + kJanela <= meio; i += kJanela * 3) {
      const medir::Seno s = medir::seno(&wav_[i * 2], kJanela, 2, 1000);
      f.push_back(-(s.sinal_ruido + 20 * std::log10(32767.0 / std::max(1.0, s.amplitude))));
      partes_[0].tom = s.freq;
    }
    std::sort(f.begin(), f.end());
    if (!f.empty()) partes_[0].fundo = f[f.size() / 2], partes_[0].pior = f.back();
    partes_[0].salto = medir::maior_salto(wav_, de, meio);
    if (nes_) partes_[1].salto = medir::maior_salto(wav_, std::min(n, de + 48000 * 5 + 12000));
  }

  bool limpo() const {
    const Parte &a = partes_[0], &b = partes_[1];
    return a.fundo < -90 && !a.faltas && !a.emendas && !b.faltas && !b.emendas && b.erro.empty();
  }
  std::string relatorio(const std::string& cabecalho) const {
    std::string t = cabecalho + "Ritmo: " + (ritmo_.pelo_som() ? "som" : "tela") + "\n\n";
    char l[400];
    for (const Parte& x : partes_) {
      if (!x.erro.empty()) {
        t += x.nome + ": não rodou (" + x.erro + ")\n";
        continue;
      }
      std::snprintf(l, sizeof l, "%s (%.1f Hz)\n  fila de %.0f%% a %.0f%%, %u falta(s), %u emenda(s), ajuste de taxa de %.4f a %.4f, %d quadro(s) da tela acima de 20 ms\n",
                    x.nome.c_str(), x.taxa, x.omin * 100, x.omax * 100, x.faltas, x.emendas, x.amin, x.amax, x.lentos);
      t += l;
      if (&x == &partes_[0]) {
        std::snprintf(l, sizeof l, "  ruído a %.1f dB do fundo de escala (pior trecho %.1f; bom é abaixo de -90), tom de %.1f Hz, maior salto %d (o do seno: até %d)\n",
                      x.fundo, x.pior, x.tom, x.salto, static_cast<int>(kAmplitude * 2 * medir::kPi * 1010 / 48000 + 1));
        t += l;
      } else {
        t += "  maior salto " + std::to_string(x.salto) + "\n";
      }
    }
    t += std::string("\n") + (limpo() ? "Resultado: o caminho do som está limpo." : "Resultado: o caminho do som NÃO está limpo (veja os números acima).") +
         "\nteste-som.wav: " + (aparelho_ ? "o que foi mandado ao aparelho" : "o que o app mandou") + ", 48 kHz.\n";
    return t;
  }
  // O .wav inteiro (estéreo, 16 bits, 48 kHz).
  std::vector<uint8_t> wav() const {
    std::vector<uint8_t> v;
    const uint32_t dados = static_cast<uint32_t>(wav_.size() * 2);
    const auto n4 = [&](uint32_t x) { for (int i = 0; i < 4; i++) v.push_back(static_cast<uint8_t>(x >> (8 * i))); };
    const auto texto = [&](const char* s) { v.insert(v.end(), s, s + 4); };
    v.reserve(44 + dados);
    texto("RIFF"), n4(36 + dados), texto("WAVE"), texto("fmt "), n4(16), n4(1 | 2 << 16), n4(48000), n4(48000 * 4), n4(4 | 16 << 16), texto("data"), n4(dados);
    for (const int16_t a : wav_) v.push_back(static_cast<uint8_t>(a)), v.push_back(static_cast<uint8_t>(a >> 8));
    return v;
  }
  const Parte& parte(int i) const { return partes_[i]; }
  int atual() const { return parte_; }
  double andamento() const { return std::min(1.0, (parte_ * kQuadros + (parte_ < 2 ? quadro_ : 0)) / (2.0 * kQuadros)); }
  // Parou no meio (B ou sem o foco): o som desce até zero.
  void parar() {
    if (parte_ < 2) saida_.parar();
    p_.som_gravado();
  }

 private:
  void comecar_parte() {
    const double taxa = partes_[parte_].taxa, fps = parte_ == 0 ? kFpsSeno : nes_->av().fps;
    if (parte_) saida_.parar();
    saida_.configurar(taxa, Ritmo::base(fps));
    ritmo_.recomecar();
    const FilaSom::Medida m = p_.medida_audio(true);
    faltas0_ = m.faltas, emendas0_ = m.emendas, quadro_ = 0, andou_ = 1;
  }
  void terminar_parte() {
    Parte& x = partes_[parte_];
    const FilaSom::Medida m = p_.medida_audio(true);
    x.faltas = m.faltas - faltas0_, x.emendas = m.emendas - emendas0_, x.omin = m.min, x.omax = m.max;
    std::tie(x.amin, x.amax) = saida_.ajuste_usado();
  }
  void seno() {
    resto_ += kTaxaSeno / kFpsSeno;
    const int n = static_cast<int>(resto_);
    resto_ -= n;
    b_.resize(static_cast<size_t>(n) * 2);
    for (size_t i = 0; i < b_.size(); i += 2, pos_++)
      b_[i] = b_[i + 1] = static_cast<int16_t>(std::lrint(kAmplitude * std::sin(2 * medir::kPi * 1000 * pos_ / kTaxaSeno)));
    saida_.audio(b_.data(), b_.size() / 2);
  }

  Plataforma& p_;
  SaidaApp saida_;
  Ritmo ritmo_;
  std::unique_ptr<Core> nes_;
  Parte partes_[2];
  int parte_ = 0, quadro_ = 0, cauda_ = 0;
  unsigned faltas0_ = 0, emendas0_ = 0;
  double antes_ = 0, andou_ = 1, resto_ = 0, pos_ = 0;
  std::vector<int16_t> b_, mandado_, wav_;
  bool aparelho_ = false;
};

}  // namespace rhemu::app
