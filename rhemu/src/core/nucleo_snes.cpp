// RH-Emu — núcleo de SNES (Fase S1): LakeSnes, só interpretador (sem o tradutor).
//
// O LakeSnes (MIT, third_party/lakesnes, ORIGEM.md) emula CPU 65816, SPC700/DSP, PPU e DMA por
// interpretação. Aqui ele vira um rhemu::Core: imagem 512×480 XRGB8888 (a PPU já entrega o quadro
// dobrado, o que cobre o modo hires e o entrelaçado), som estéreo de 16 bits a 48 kHz (o LakeSnes
// reamostra a saída do DSP para o número de amostras pedido por quadro), SRAM com bateria, estados.
// O tradutor 65816 entra na S2 e troca este núcleo sem mudar a interface (decisoes.md, D-35).
#include <cmath>
#include <cstring>

#include "rhemu/core.hpp"
#include "rhemu/medidor.hpp"
#include "rhemu/util.hpp"

extern "C" {
#include "snes.h"
}

namespace rhemu {

namespace {

class NucleoSnes final : public Core {
 public:
  NucleoSnes() : snes_(snes_init()), tela_(Largura * Altura) {}
  ~NucleoSnes() override {
    if (snes_) snes_free(snes_);
  }

  InfoNucleo info() const override { return {"snes", "LakeSnes 048a0d7", "sfc|smc"}; }

  bool carregar_jogo(const std::string& caminho, std::string& erro) override {
    std::vector<uint8_t> rom;
    if (!ler_arquivo(caminho, rom, erro)) return false;
    if (rom.size() < 0x8000 || rom.size() > 0x800000) {
      erro = "o arquivo não parece um jogo de SNES (" + std::to_string(rom.size()) + " bytes)";
      return false;
    }
    if (!snes_loadRom(snes_, rom.data(), static_cast<int>(rom.size()))) {
      erro = "o LakeSnes não reconheceu o cabeçalho do cartucho";
      return false;
    }
    carregado_ = true;
    acumulado_ = 0;
    std::memset(tela_.data(), 0, tela_.size() * 4);
    return true;
  }
  void descarregar_jogo() override { carregado_ = false; }

  InfoAV av() const override {
    InfoAV a;
    a.fps = pal() ? 50.0069789 : 60.0988118;
    a.taxa_audio = TaxaAudio;
    a.largura = a.largura_max = Largura;
    a.altura = a.altura_max = Altura;
    a.proporcao = 4.0f / 3.0f;
    return a;
  }

  void definir_entrada(const Entrada& e) override {
    // A ordem dos bits do LakeSnes é a mesma do enum Botao (B, Y, Select, Start, direções, A, X, L, R).
    for (int j = 0; j < 2; j++) {
      uint32_t b = e.jogador[j].botoes;
      // Direções opostas juntas travam alguns jogos: o direcional digital do Switch não deixa, mas o
      // analógico convertido pode.
      if ((b & (1u << BotaoCima)) && (b & (1u << BotaoBaixo))) b &= ~(1u << BotaoBaixo);
      if ((b & (1u << BotaoEsquerda)) && (b & (1u << BotaoDireita))) b &= ~(1u << BotaoDireita);
      Input* in = j == 0 ? snes_->input1 : snes_->input2;
      in->currentState = static_cast<uint16_t>(b & 0x0FFF);
    }
  }

  void rodar_quadro(Saida& s) override {
    if (!carregado_) return;
    {
      Medidor::Trecho t(medidor_, parte_cpu_);
      snes_runFrame(snes_);
    }
    {
      Medidor::Trecho t(medidor_, parte_video_);
      snes_setPixels(snes_, reinterpret_cast<uint8_t*>(tela_.data()));
      Quadro q;
      q.pixels = tela_.data();
      q.largura = Largura;
      q.altura = Altura;
      q.passo = Largura * 4;
      q.formato = FormatoPixel::XRGB8888;
      s.video(q);
    }
    {
      Medidor::Trecho t(medidor_, parte_audio_);
      // Amostras deste quadro a 48 kHz, com a fração acumulada (60,0988 Hz -> 798 ou 799).
      acumulado_ += TaxaAudio / av().fps;
      int n = static_cast<int>(acumulado_);
      acumulado_ -= n;
      if (n > MaxAmostras) n = MaxAmostras;
      snes_setSamples(snes_, som_, n);
      s.audio(som_, static_cast<size_t>(n));
    }
  }

  void reiniciar() override {
    if (carregado_) snes_reset(snes_, false);
  }

  bool salvar_estado(std::vector<uint8_t>& d) override {
    if (!carregado_) return false;
    int n = snes_saveState(snes_, nullptr);
    if (n <= 0) return false;
    d.resize(static_cast<size_t>(n));
    snes_saveState(snes_, d.data());
    return true;
  }
  bool carregar_estado(std::span<const uint8_t> d) override {
    if (!carregado_) return false;
    // O LakeSnes não muda os bytes, mas a assinatura não é const.
    std::vector<uint8_t> copia(d.begin(), d.end());
    return snes_loadState(snes_, copia.data(), static_cast<int>(copia.size()));
  }

  std::span<uint8_t> memoria_save() override {
    if (!carregado_ || !snes_->cart->hasBattery || !snes_->cart->ram) return {};
    return {snes_->cart->ram, snes_->cart->ramSize};
  }

  void ligar_medidor(Medidor* m) override {
    medidor_ = m;
    if (m) {
      m->definir_partes({"cpu", "video", "audio"});
      parte_cpu_ = m->indice("cpu");
      parte_video_ = m->indice("video");
      parte_audio_ = m->indice("audio");
    }
  }

 private:
  static constexpr unsigned Largura = 512, Altura = 480;
  static constexpr double TaxaAudio = 48000.0;
  static constexpr int MaxAmostras = 1024;

  bool pal() const { return carregado_ && snes_->palTiming; }

  Snes* snes_;
  std::vector<uint32_t> tela_;
  int16_t som_[2 * MaxAmostras] = {};
  double acumulado_ = 0;
  bool carregado_ = false;
  Medidor* medidor_ = nullptr;
  int parte_cpu_ = -1, parte_video_ = -1, parte_audio_ = -1;
};

}  // namespace

std::unique_ptr<Core> criar_nucleo_snes() { return std::make_unique<NucleoSnes>(); }

}  // namespace rhemu
