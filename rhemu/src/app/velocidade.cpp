// RH-Emu — "Teste de velocidade" (v0.4, Prompt 1, item 7b; D-237). Os programas são os nossos, de tests/dados (código
// escrito para o RH-Emu, montado pelos mesmos ajudantes dos testes); nada de jogo, BIOS de fábrica ou programa de terceiros.
// O PS1 precisa de uma BIOS: usa a que o dono já pôs em switch/rhemu/bios; sem ela, o PS1 fica de fora (o log e o arquivo
// dizem por quê).
#include "velocidade.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "../../tests/dados/gba-cartucho.hpp"
#include "../../tests/dados/nds.hpp"
#include "../../tests/dados/ps1-disco.hpp"
#include "../../tests/dados/ps2-jogo.hpp"
#include "../../tests/dados/snes-cargas.hpp"
#include "../../tests/dc_disco.hpp"
#include "../../tests/disco_ps2.hpp"
#include "../../tests/ps1_disco.hpp"
#include "../../tests/sat_disco.hpp"
#include "rhemu/util.hpp"

namespace fs = std::filesystem;

namespace rhemu::app {
namespace {
// O núcleo roda, a imagem e o som vão embora: só o tempo do núcleo conta.
struct SaidaNula final : Saida {
  void video(const Quadro&) override {}
  void audio(const int16_t*, size_t) override {}
};
double agora_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
std::string num(double v, int casas) {
  char b[32];
  std::snprintf(b, sizeof b, "%.*f", casas, v);
  return b;
}
void gravar_bytes(const std::string& c, const void* d, size_t n) {
  std::ofstream(c, std::ios::binary).write(static_cast<const char*>(d), static_cast<std::streamsize>(n));
}
}  // namespace

// As estimativas (Switch a 1785 MHz) são as do docs/desempenho.md, com os mesmos programas e as mesmas opções
// (tools/medir-desempenho.sh: video3d=processador, BIOS livre nos que têm, OpenBIOS no PS1).
std::vector<ProgramaTeste> programas_de_teste(const std::string& pasta) {
  std::error_code ec;
  fs::remove_all(fs::path(pasta), ec);
  fs::create_directories(fs::path(pasta), ec);
  std::vector<ProgramaTeste> v;
  const auto por = [&](std::string con, std::string nome, std::string arq, std::vector<std::pair<std::string, std::string>> op,
                       std::string v3d, double est) { v.push_back({std::move(con), std::move(nome), std::move(arq), std::move(op), std::move(v3d), est}); };
  const std::string nds = pasta + "/teste.nds";
  gravar_bytes(nds, kRomNds, sizeof kRomNds);
  const auto elf = dc_disco::elf();
  const std::string dc = pasta + "/teste.elf";
  gravar_bytes(dc, elf.data(), elf.size());
  const std::string sat = sat_disco::gravar_cue(pasta + "/saturn");
  fs::create_directories(fs::path(pasta + "/ps1"), ec);
  const std::string ps1 = ps1_disco::gravar(pasta + "/ps1", ps1_disco::exe_de(kPs1Disco, std::size(kPs1Disco), 0x80010000));
  const auto iso = disco_ps2::montar_iso();
  const std::string ps2 = pasta + "/ps2.iso";
  gravar_bytes(ps2, iso.data(), iso.size());
  const auto iso_jogo = disco_ps2::montar_iso(kPs2Jogo, std::size(kPs2Jogo));   // um quadro cheio como o de um jogo de luta (D-441)
  const std::string ps2_jogo = pasta + "/ps2-jogo.iso";
  gravar_bytes(ps2_jogo, iso_jogo.data(), iso_jogo.size());
  const std::string gba = pasta + "/cartucho.gba";
  gravar_bytes(gba, kGbaCartucho, sizeof kGbaCartucho);
  const std::string sa1 = pasta + "/sa1-carga.sfc", gsu = pasta + "/gsu-carga.sfc";
  const auto rom_sa1 = snes_cargas::carga_sa1(), rom_gsu = snes_cargas::carga_gsu();
  gravar_bytes(sa1, rom_sa1.data(), rom_sa1.size());
  gravar_bytes(gsu, rom_gsu.data(), rom_gsu.size());
  // Os 3D duas vezes: com o desenho no processador (o mesmo trabalho que o qemu contou) e na placa (como no jogo).
  for (const char* v3d : {"processador", "placa"}) {
    const bool p = std::string(v3d) == "processador";
    por("nds", "teste.nds", nds, {{"bios", "livre"}}, v3d, p ? kEstimativaNds : 0);
    por("dc", "teste.elf", dc, {{"bios", "livre"}}, v3d, p ? kEstimativaDc : 0);
    por("saturn", "teste.cue", sat, {{"bios", "livre"}}, v3d, p ? kEstimativaSat : 0);
  }
  por("ps1", "teste.cue", ps1, {}, "", kEstimativaPs1);
  por("ps2", "ps2.iso", ps2, {}, "processador", kEstimativaPs2);
  por("ps2", "ps2-jogo.iso", ps2_jogo, {}, "processador", kEstimativaPs2Jogo);
  por("ps2", "ps2-jogo.iso", ps2_jogo, {}, "placa", 0);
  por("gba", "cartucho.gba", gba, {}, "", kEstimativaGba);
  // Numa thread só, como na conta do qemu; no jogo, o vídeo do SNES fica na segunda (D-188).
  por("snes", "sa1-carga.sfc", sa1, {{"ppu_thread", "0"}}, "", kEstimativaSa1);
  por("snes", "gsu-carga.sfc", gsu, {{"ppu_thread", "0"}}, "", kEstimativaGsu);
  return v;
}

TesteVelocidade::TesteVelocidade(std::vector<ProgramaTeste> programas, Pastas pastas, int quadros)
    : programas_(std::move(programas)), pastas_(std::move(pastas)), quadros_(std::max(1, quadros)) {}
TesteVelocidade::~TesteVelocidade() = default;

void TesteVelocidade::cancelar() {
  if (cancelado_ || atual_ >= programas_.size()) return;
  cancelado_ = true;
  n_.reset();
  atual_ = programas_.size();
}

void TesteVelocidade::terminar_programa() {
  ResultadoTeste r;
  r.p = programas_[atual_];
  r.quadros = static_cast<int>(tempos_.size());
  if (r.quadros) {
    double soma = 0;
    for (const double t : tempos_) soma += t;
    r.media_ms = soma / r.quadros;
    std::vector<double> o = tempos_;
    std::sort(o.begin(), o.end());
    r.p99_ms = o[std::min(o.size() - 1, static_cast<size_t>(o.size() * 0.99))];
    r.placa_ms = static_cast<double>(espera_placa_ns() - placa0_) / 1e6 / r.quadros;
  }
  resultados_.push_back(std::move(r));
  n_.reset();
  tempos_.clear();
  atual_++;
}

bool TesteVelocidade::passo(double orcamento_ms) {
  if (atual_ >= programas_.size()) return false;
  if (!n_) {
    const ProgramaTeste& p = programas_[atual_];
    std::string erro;
    n_ = abrir_nucleo(p.console, pastas_, erro);
    if (n_) {
      for (const auto& [k, v] : p.opcoes) n_->definir_opcao(k, v);
      if (!p.video3d.empty()) n_->definir_opcao("video3d", p.video3d);
      if (!n_->carregar_jogo(p.arquivo, erro)) n_.reset();
    }
    if (!n_) {
      ResultadoTeste r;
      r.p = p;
      r.erro = erro.empty() ? "não abriu" : erro;
      resultados_.push_back(std::move(r));
      atual_++;
      return atual_ < programas_.size();
    }
    tempos_.clear();
    tempos_.reserve(static_cast<size_t>(quadros_));
    placa0_ = espera_placa_ns();
    return true;   // abrir conta à parte: o primeiro quadro começa no próximo passo
  }
  SaidaNula nula;
  const double fim = agora_ms() + orcamento_ms;
  while (static_cast<int>(tempos_.size()) < quadros_) {
    const double t0 = agora_ms();
    n_->rodar_quadro(nula);
    const double t1 = agora_ms();
    tempos_.push_back(t1 - t0);
    if (t1 >= fim || !n_->parada().empty()) break;
  }
  if (static_cast<int>(tempos_.size()) >= quadros_ || !n_->parada().empty()) terminar_programa();
  return atual_ < programas_.size();
}

std::string TesteVelocidade::obs(const ResultadoTeste& r) const {
  std::string o;
  if (r.quadros < quadros_) o = "parou antes dos " + std::to_string(quadros_) + " quadros";
  if (!r.p.estimativa_ms)
    o += std::string(o.empty() ? "" : "; ") + (r.p.video3d == "placa" ? "sem estimativa (o qemu não conta o desenho na placa)" : "sem estimativa ainda");
  if (r.p.console == "ps1") o += std::string(o.empty() ? "" : "; ") + "a estimativa é com a OpenBIOS; aqui, com a BIOS de bios/, se houver";
  return o;
}

std::string TesteVelocidade::relatorio(const std::string& cabecalho, uint32_t cpu_mhz) const {
  std::string t = cabecalho;
  t += "Cada programa roda " + std::to_string(quadros_) + " quadros sem esperar a tela; o tempo é só o do núcleo.\n";
  t += "Estimativa: docs/desempenho.md (instruções ARM64 contadas no qemu ÷ 1,9 bilhão por segundo, a 1785 MHz), levada ao clock real.\n";
  t += "Razão = real ÷ estimativa (1,0 = a estimativa acertou; acima de 1, o console é mais lento que a conta).\n";
  if (cancelado_) t += "CANCELADO com o B: só os programas abaixo foram medidos.\n";
  t += "\nconsole\tprograma\tdesenho 3D\tquadros\tms real (média)\tms real (p99)\tespera da placa (ms/quadro)\testimativa a 1785 MHz (ms)\t"
       "estimativa no clock real (ms)\trazão real/estimativa\tobs\n";
  for (const auto& r : resultados_) {
    t += r.p.console + "\t" + r.p.nome + "\t" + (r.p.video3d.empty() ? "-" : r.p.video3d) + "\t";
    if (!r.erro.empty()) {
      t += "0\t-\t-\t-\t" + (r.p.estimativa_ms ? num(r.p.estimativa_ms, 1) : "-") + "\t-\t-\tnão rodou: " + r.erro + "\n";
      continue;
    }
    const double est = no_clock(r.p.estimativa_ms, cpu_mhz);
    t += std::to_string(r.quadros) + "\t" + num(r.media_ms, 2) + "\t" + num(r.p99_ms, 2) + "\t" + num(r.placa_ms, 2) + "\t" +
         (r.p.estimativa_ms ? num(r.p.estimativa_ms, 1) + "\t" + num(est, 1) + "\t" + num(r.media_ms / est, 2) : "-\t-\t-") + "\t" +
         obs(r) + "\n";
  }
  return t;
}

}  // namespace rhemu::app
