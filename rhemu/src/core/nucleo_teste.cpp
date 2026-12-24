// RH-Emu — núcleo "teste": um console de mentira, determinístico, escrito direto contra rhemu::Core.
// Serve para testar o front-end headless, o hash dos quadros, os estados e o medidor sem jogo e sem
// BIOS (nada de terceiros). O "jogo" é qualquer arquivo: os bytes dele viram a semente da imagem.
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "rhemu/core.hpp"
#include "rhemu/libretro_core.hpp"
#include "rhemu/medidor.hpp"
#include "rhemu/util.hpp"

namespace rhemu {

namespace {

class NucleoTeste final : public Core {
 public:
  InfoNucleo info() const override { return {"teste", "1", "*"}; }

  bool carregar_jogo(const std::string& caminho, std::string& erro) override {
    std::vector<uint8_t> d;
    if (!ler_arquivo(caminho, d, erro)) return false;
    semente_ = static_cast<uint32_t>(xxh3(d.data(), d.size()));
    reiniciar();
    return true;
  }
  void descarregar_jogo() override {}
  InfoAV av() const override {
    InfoAV a;
    a.fps = 60.0;
    a.taxa_audio = 48000.0;
    a.largura = a.largura_max = Largura;
    a.altura = a.altura_max = Altura;
    a.proporcao = 4.0f / 3.0f;
    return a;
  }
  void definir_entrada(const Entrada& e) override { entrada_ = e; }

  void rodar_quadro(Saida& s) override {
    {
      Medidor::Trecho t(medidor_, parte_cpu_);
      // "CPU": um gerador congruente que anda conforme os botões apertados.
      for (int i = 0; i < 20000; i++) cpu_ = cpu_ * 1664525u + 1013904223u + entrada_.jogador[0].botoes;
      if (entrada_.jogador[0].botoes & (1u << BotaoA)) sram_[quadro_ % sram_.size()]++;
    }
    {
      Medidor::Trecho t(medidor_, parte_video_);
      for (unsigned y = 0; y < Altura; y++)
        for (unsigned x = 0; x < Largura; x++)
          tela_[y * Largura + x] = (x + quadro_) ^ (y * 3) ^ semente_ ^ (cpu_ >> 8 & 0xFF) ^ (opcao_ << 16);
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
      int16_t som[2 * 800];
      for (int i = 0; i < 800; i++) {
        double v = std::sin(fase_) * 8000.0;
        fase_ += 2.0 * 3.14159265358979323846 * 440.0 / 48000.0;
        if (fase_ > 2.0 * 3.14159265358979323846) fase_ -= 2.0 * 3.14159265358979323846;
        som[2 * i] = som[2 * i + 1] = static_cast<int16_t>(std::lrint(v));
      }
      s.audio(som, 800);
    }
    quadro_++;
  }

  void reiniciar() override {
    quadro_ = 0;
    cpu_ = semente_;
    fase_ = 0;
    std::memset(sram_.data(), 0, sram_.size());
  }

  bool salvar_estado(std::vector<uint8_t>& d) override {
    d.resize(sizeof quadro_ + sizeof cpu_ + sizeof fase_ + sram_.size());
    uint8_t* p = d.data();
    std::memcpy(p, &quadro_, sizeof quadro_);
    p += sizeof quadro_;
    std::memcpy(p, &cpu_, sizeof cpu_);
    p += sizeof cpu_;
    std::memcpy(p, &fase_, sizeof fase_);
    p += sizeof fase_;
    std::memcpy(p, sram_.data(), sram_.size());
    return true;
  }
  bool carregar_estado(std::span<const uint8_t> d) override {
    if (d.size() != sizeof quadro_ + sizeof cpu_ + sizeof fase_ + sram_.size()) return false;
    const uint8_t* p = d.data();
    std::memcpy(&quadro_, p, sizeof quadro_);
    p += sizeof quadro_;
    std::memcpy(&cpu_, p, sizeof cpu_);
    p += sizeof cpu_;
    std::memcpy(&fase_, p, sizeof fase_);
    p += sizeof fase_;
    std::memcpy(sram_.data(), p, sram_.size());
    return true;
  }
  std::span<uint8_t> memoria_save() override { return sram_; }
  void definir_opcao(const std::string& k, const std::string& v) override {
    if (k == "teste_cor") opcao_ = std::strtoul(v.c_str(), nullptr, 10) & 0xFF;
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
  static constexpr unsigned Largura = 320, Altura = 240;
  std::vector<uint32_t> tela_ = std::vector<uint32_t>(Largura * Altura);
  std::vector<uint8_t> sram_ = std::vector<uint8_t>(2048);
  Entrada entrada_;
  uint64_t quadro_ = 0;
  uint32_t cpu_ = 0, semente_ = 0, opcao_ = 0;
  double fase_ = 0;
  Medidor* medidor_ = nullptr;
  int parte_cpu_ = -1, parte_video_ = -1, parte_audio_ = -1;
};

}  // namespace

std::unique_ptr<Core> criar_nucleo_snes();  // nucleo_snes.cpp
std::unique_ptr<Core> criar_nucleo_nes();   // nucleo_nes.cpp
std::unique_ptr<Core> criar_nucleo_gb(const std::string& id);  // nucleo_gb.cpp ("gb" ou "gbc")
std::unique_ptr<Core> criar_nucleo_md();    // nucleo_md.cpp
std::unique_ptr<Core> criar_nucleo_sms(const std::string& id);  // nucleo_sms.cpp ("sms" ou "gg")
std::unique_ptr<Core> criar_nucleo_gba(const std::string& pasta_bios);  // nucleo_gba.cpp
std::unique_ptr<Core> criar_nucleo_ps1(const std::string& pasta_bios);  // nucleo_ps1.cpp
std::unique_ptr<Core> criar_nucleo_n64();   // nucleo_n64.cpp
std::unique_ptr<Core> criar_nucleo_nds(const std::string& pasta_bios);  // nucleo_nds.cpp
std::unique_ptr<Core> criar_nucleo_dc(const std::string& pasta_bios);   // nucleo_dc.cpp
std::unique_ptr<Core> criar_nucleo_sat(const std::string& pasta_bios);  // nucleo_sat.cpp
std::unique_ptr<Core> criar_nucleo_psp(const std::string& pasta_dados);  // nucleo_psp.cpp
std::unique_ptr<Core> criar_nucleo_ps2(const Pastas& pastas);  // nucleo_ps2.cpp

std::unique_ptr<Core> abrir_nucleo(const std::string& nome, const Pastas& pastas, std::string& erro) {
  if (nome == "teste") return std::make_unique<NucleoTeste>();
  if (nome == "snes" || nome == "lakesnes") return criar_nucleo_snes();
  if (nome == "nes") return criar_nucleo_nes();
  if (nome == "gb" || nome == "gbc") return criar_nucleo_gb(nome);
  if (nome == "md") return criar_nucleo_md();
  if (nome == "sms" || nome == "gg") return criar_nucleo_sms(nome);
  if (nome == "gba") return criar_nucleo_gba(pastas.bios);
  if (nome == "ps1") return criar_nucleo_ps1(pastas.bios);
  if (nome == "n64") return criar_nucleo_n64();
  if (nome == "nds") return criar_nucleo_nds(pastas.bios);
  if (nome == "dc") return criar_nucleo_dc(pastas.bios);
  if (nome == "saturn") return criar_nucleo_sat(pastas.bios);
  if (nome == "ps2") return criar_nucleo_ps2(pastas);
  if (nome == "psp") return criar_nucleo_psp(pastas.dados);
  auto n = NucleoLibretro::abrir(nome, pastas, erro);
  return n;
}

}  // namespace rhemu
