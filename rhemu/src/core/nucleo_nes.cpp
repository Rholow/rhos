// RH-Emu — núcleo de NES (Fase S2): o primeiro console no tradutor universal (src/core/jit).
//
// Opções:
//   cpu      = tradutor | ir | interpretador   (padrão: tradutor — gerador ARM64 no Switch)
//   comparar = 0 | 1   modo de comparação (D-50): tradutor e interpretador lado a lado, para na
//                      primeira diferença de registrador ou memória e o relatório sai em parada().
//   cache    = pasta   cache em disco do tradutor (S3): <pasta>/<nes-xxh3 da ROM>/2a03.rhc; vazio = sem cache
//   cache_mb = N       limite do cache por jogo, em MB (0 = sem cache; de fábrica, sem limite)
//   thread   = 0 | 1   thread de tradução no 3º núcleo (padrão 1)
// As três valem para o próximo carregar_jogo.
#include <cstdlib>
#include <cstring>

#include "nes/nes.hpp"
#include "otimiza.hpp"
#include "rhemu/remendos.hpp"
#include "rhemu/core.hpp"
#include "rhemu/medidor.hpp"
#include "rhemu/util.hpp"

namespace rhemu {

namespace {

class NucleoNes final : public Core {
 public:
  InfoNucleo info() const override { return {"nes", "rhemu S2", "nes"}; }

  bool carregar_jogo(const std::string& caminho, std::string& erro) override {
    std::vector<uint8_t> rom;
    if (!remendos::ler_rom(caminho, rom, erro)) return false;
    if (!nes_.carregar(rom, erro)) return false;
    carregado_ = true;
    acumulado_ = 0;
    return true;
  }
  void descarregar_jogo() override { carregado_ = false; }

  InfoAV av() const override {
    InfoAV a;
    a.fps = 60.0988;  // 1.789773 MHz / 29780,67 ciclos
    a.taxa_audio = 48000.0;
    a.largura = a.largura_max = 256;
    a.altura = a.altura_max = 240;
    a.proporcao = 4.0f / 3.0f;
    return a;
  }

  unsigned portas() const override { return 2; }   // Prompt 4 (D-500)
  void definir_entrada(const Entrada& e) override {
    for (int j = 0; j < 2; j++) {
      const uint32_t b = e.jogador[j].botoes;
      auto t = [&](Botao x) { return (b >> x) & 1u; };
      uint8_t c = 0;
      if (t(BotaoA) | t(BotaoX)) c |= nes::NesA;
      if (t(BotaoB) | t(BotaoY)) c |= nes::NesB;
      if (t(BotaoSelect)) c |= nes::NesSelect;
      if (t(BotaoStart)) c |= nes::NesStart;
      if (t(BotaoCima)) c |= nes::NesCima;
      else if (t(BotaoBaixo)) c |= nes::NesBaixo;
      if (t(BotaoEsquerda)) c |= nes::NesEsquerda;
      else if (t(BotaoDireita)) c |= nes::NesDireita;
      nes_.controle[j] = c;
    }
  }

  void rodar_quadro(Saida& s) override {
    if (!carregado_) return;
    {
      Medidor::Trecho t(medidor_, parte_cpu_);
      nes_.sem_imagem(ot_.pulo.proximo());
      nes_.quadro();
    }
    {
      Medidor::Trecho t(medidor_, parte_video_);
      Quadro q;
      q.pixels = ot_.pulo.pula() ? nullptr : nes_.imagem();
      q.largura = 256;
      q.altura = 240;
      q.passo = 256 * 4;
      q.formato = FormatoPixel::XRGB8888;
      s.video(q);
    }
    {
      Medidor::Trecho t(medidor_, parte_audio_);
      auto& a = nes_.amostras();
      if (!a.empty()) s.audio(a.data(), a.size() / 2);
    }
  }

  void reiniciar() override { nes_.reiniciar(); }

  bool salvar_estado(std::vector<uint8_t>& d) override { return nes_.salvar_estado(d); }
  bool carregar_estado(std::span<const uint8_t> d) override { return nes_.carregar_estado(d.data(), d.size()); }

  // Prompt 4 (D-506): Game Genie. Primeiro onde o endereço aponta agora; depois o mesmo lugar nos outros bancos de 8 KB.
  std::span<uint8_t> memoria_rom() override { return carregado_ ? std::span<uint8_t>(nes_.prg()) : std::span<uint8_t>(); }
  std::vector<uint32_t> rom_do_endereco(uint32_t a) override {
    std::vector<uint32_t> v;
    if (!carregado_ || a < 0x8000 || a > 0xFFFF) return v;
    const int64_t agora = nes_.prg_de(a);
    if (agora < 0) return v;
    v.push_back(static_cast<uint32_t>(agora));
    for (uint32_t o = a & 0x1FFF; o < nes_.prg().size(); o += 0x2000)
      if (o != static_cast<uint32_t>(agora)) v.push_back(o);
    return v;
  }
  void rom_mudou() override { nes_.codigo_mudou(); }

  std::vector<TrechoMemoria> memoria_conquistas() override {
    if (!carregado_) return {};
    std::vector<TrechoMemoria> v;
    for (uint32_t e = 0; e < 0x2000; e += 0x800) v.push_back({e, 0x800, nes_.ram()});
    const auto& c = nes_.prg_ram();
    if (!c.empty()) v.push_back({0x6000, static_cast<uint32_t>(std::min<size_t>(c.size(), 0x2000)), c.data()});
    v.push_back({0x8000, 0x8000, nullptr, 0, [this](uint32_t o) { return nes_.ler_rom(0x8000 + o); }});
    return v;
  }
  std::span<uint8_t> memoria_save() override {
    auto* v = carregado_ ? nes_.sram() : nullptr;
    if (!v) return {};
    return {v->data(), v->size()};
  }

  void definir_opcao(const std::string& k, const std::string& v) override {
    if (k == "cpu") {
      nes::ModoCpu m;
      if (nes::modo_de_texto(v, m) && m != nes_.modo()) nes_.configurar(m, nes_.comparando());
    } else if (k == "cache") {
      pasta_cache_ = v;
      nes_.definir_cache(pasta_cache_, limite_);
    } else if (k == "cache_mb") {
      limite_ = (uint64_t)std::strtoull(v.c_str(), nullptr, 10) << 20;
      nes_.definir_cache(pasta_cache_, limite_);
    } else if (k == "thread") {
      nes_.definir_thread(!(v == "0" || v == "nao" || v == "não" || v == "false"));
    } else if (k == "comparar") {
      const bool c = v == "1" || v == "sim" || v == "true";
      if (c != nes_.comparando()) nes_.configurar(nes_.modo(), c);
    } else {
      ot_.definir(k, v);
    }
  }

  void quadro_atrasado(bool sim) override { ot_.pulo.atrasado(sim); }

  void ligar_medidor(Medidor* m) override {
    medidor_ = m;
    if (m) {
      m->definir_partes({"cpu", "video", "audio"});
      parte_cpu_ = m->indice("cpu");
      parte_video_ = m->indice("video");
      parte_audio_ = m->indice("audio");
    }
  }

  std::string status() const override { return carregado_ ? nes_.status() : std::string(); }
  std::string parada() const override { return nes_.parado() ? nes_.relatorio() : std::string(); }

 private:
  nes::Console nes_;
  Otimiza ot_;
  std::string pasta_cache_;
  uint64_t limite_ = 1ull << 40;
  bool carregado_ = false;
  double acumulado_ = 0;
  Medidor* medidor_ = nullptr;
  int parte_cpu_ = -1, parte_video_ = -1, parte_audio_ = -1;
};

}  // namespace

std::unique_ptr<Core> criar_nucleo_nes() { return std::make_unique<NucleoNes>(); }

}  // namespace rhemu
