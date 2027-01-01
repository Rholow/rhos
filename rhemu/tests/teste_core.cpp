// Testes do rhemu-core: interface rhemu::Core, adaptador libretro, estados, ajustes, trapaças,
// reamostrador, velocidade e medidor.
// Uso: teste_core <núcleo libretro de teste> <pasta temporária> <arquivo de jogo de teste>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "rhemu/ajustes.hpp"
#include "../src/app/ritmo.hpp"
#include "rhemu/audio.hpp"
#include "rhemu/core.hpp"
#include "rhemu/estados.hpp"
#include "rhemu/libretro_core.hpp"
#include "rhemu/medidor.hpp"
#include "rhemu/trapacas.hpp"
#include "rhemu/util.hpp"

using namespace rhemu;

static int falhas = 0;
#define CONFERE(c)                                                         \
  do {                                                                     \
    if (!(c)) {                                                            \
      std::fprintf(stderr, "FALHOU %s:%d: %s\n", __FILE__, __LINE__, #c);  \
      falhas++;                                                            \
    }                                                                      \
  } while (0)

static std::span<const uint8_t> bytes(const std::string& s) {
  return {reinterpret_cast<const uint8_t*>(s.data()), s.size()};
}

struct SaidaHash : Saida {
  HashQuadros h;
  size_t n_audio = 0;
  void video(const Quadro& q) override { h.somar(q); }
  void audio(const int16_t*, size_t n) override { n_audio += n; }
};

static uint64_t rodar(Core& c, int quadros, uint32_t botoes = 0) {
  SaidaHash s;
  Entrada e;
  e.jogador[0].botoes = botoes;
  c.definir_entrada(e);
  for (int i = 0; i < quadros; i++) c.rodar_quadro(s);
  return s.h.acumulado();
}

static void teste_padroes() {
  CONFERE(casa_padrao("EE*", "EE"));
  CONFERE(casa_padrao("EE*", "ee core"));
  CONFERE(!casa_padrao("EE*", "MTVU"));
  CONFERE(casa_padrao("*VU*", "MTVU"));
  CONFERE(casa_padrao("GS*", "GS-SW"));
  CONFERE(!casa_padrao("GS", "GS-SW"));
  CONFERE(casa_padrao("a*b*c", "aXXbYYc"));
  CONFERE(!casa_padrao("a*b*c", "aXXbYY"));
  auto r = regras_de_fabrica("LRPS2");
  auto p = partes_das_regras(r);
  CONFERE((p == std::vector<std::string>{"EE", "VU1", "GS", "audio"}));
  std::vector<RegraThread> rr;
  std::string erro;
  CONFERE(ler_regras("# comentário\nCPU = a*, b\nGPU = @principal\n", rr, erro));
  CONFERE(rr.size() == 3 && rr[2].padrao == "@principal");
  CONFERE(!ler_regras("sem igual\n", rr, erro));
}

static void teste_ajustes(const std::string& tmp) {
  std::string erro;
  std::string pasta = juntar(juntar(tmp, "config"), "ps2");
  CONFERE(criar_pastas(pasta));
  CONFERE(gravar_atomico(juntar(pasta, ".sistema.conf"), bytes("a = sistema\nb = \"sistema b\"\n# x = 1\n"), erro));
  CONFERE(gravar_atomico(juntar(pasta, "God of War.conf"), bytes("b = jogo\n"), erro));
  Ajustes aj;
  aj.definir(Ajustes::Fabrica, "a", "fabrica");
  aj.definir(Ajustes::Fabrica, "c", "fabrica");
  CONFERE(aj.carregar(tmp, "ps2", "God of War", erro));
  aj.definir(Ajustes::Linha, "d", "linha");
  std::string v;
  CONFERE(aj.obter("a", v) && v == "sistema" && aj.origem("a") == Ajustes::Sistema);
  CONFERE(aj.obter("b", v) && v == "jogo" && aj.origem("b") == Ajustes::Jogo);
  CONFERE(aj.obter("c", v) && v == "fabrica");
  CONFERE(aj.obter("d", v) && v == "linha");
  CONFERE(!aj.obter("z", v) && aj.origem("z") == -1);
  auto lr = ajustes_de_fabrica("LRPS2", true);
  CONFERE(lr["pcsx2_renderer"] == "Software (SW)" && lr["pcsx2_mtvu"] == "enabled");
}

static void teste_trapacas() {
  std::vector<Trapaca> t;
  std::string erro;
  CONFERE(ler_cht("cheats = 2\ncheat0_desc = \"Vidas\"\ncheat0_code = \"0100+0200\"\ncheat0_enable = true\n"
                  "cheat1_desc = \"Tempo\"\ncheat1_code = \"03\"\ncheat1_enable = false\n",
                  t, erro));
  CONFERE(t.size() == 2 && t[0].descricao == "Vidas" && t[0].codigo == "0100+0200" && t[0].ligada && !t[1].ligada);
  std::vector<Trapaca> t2;
  CONFERE(ler_cht(escrever_cht(t), t2, erro));
  CONFERE(t2.size() == 2 && t2[1].codigo == "03");
  CONFERE(!ler_cht("cheat0_desc = x\n", t2, erro));

  // Prompt 4 (D-505): os códigos de cada console, com exemplos das bases da Libretro e da documentação pública.
  std::vector<OpTrapaca> o;
  const auto um = [&](const char* s, const char* c) { return decodificar_trapaca(s, c, o, erro) && o.size() == 1; };
  CONFERE(um("nes", "GOSSIP") && o[0].tipo == OpTrapaca::Rom && o[0].endereco == 0xD1DD && o[0].valor == 0x14 && o[0].comparar < 0);
  CONFERE(um("nes", "0347:01") && o[0].tipo == OpTrapaca::Gravar && o[0].endereco == 0x347 && o[0].valor == 1 && o[0].largura == 1);
  CONFERE(um("gb", "00A-17B-C49") && o[0].tipo == OpTrapaca::Rom && o[0].endereco == 0x4A17 && o[0].valor == 0 && o[0].comparar == 0xC8);
  CONFERE(um("gb", "010238CD") && o[0].tipo == OpTrapaca::Gravar && o[0].endereco == 0xCD38 && o[0].valor == 2);
  CONFERE(um("snes", "7E1E6B14") && o[0].tipo == OpTrapaca::Gravar && o[0].endereco == 0x7E1E6B && o[0].valor == 0x14);
  CONFERE(um("md", "HADT-BEW6") && o[0].tipo == OpTrapaca::Rom && o[0].largura == 2 && o[0].grande);
  CONFERE(um("md", "FF0010:1234") && o[0].tipo == OpTrapaca::Gravar && o[0].largura == 2 && o[0].grande);
  CONFERE(um("ps1", "800B647C+0064") && o[0].endereco == 0x800B647C && o[0].valor == 0x64 && o[0].largura == 2 && !o[0].grande);
  CONFERE(decodificar_trapaca("n64", "D00556A9 0020;8026B14B 0003", o, erro) && o.size() == 2 && o[0].tipo == OpTrapaca::SeIgual &&
          o[1].tipo == OpTrapaca::Gravar && o[1].endereco == 0x8026B14B && o[1].valor == 3 && o[1].largura == 1 && o[1].grande);
  CONFERE(um("nds", "0216463C+0216A4C6") && o[0].endereco == 0x0216463C && o[0].valor == 0x0216A4C6 && o[0].largura == 4);
  CONFERE(um("psp", "_L 0x2014DAB4 0x00000000") && o[0].endereco == 0x0894DAB4 && o[0].largura == 4);
  CONFERE(decodificar_trapaca("saturn", "F6000924+C305+102B800A+0009", o, erro) && o.size() == 2 && o[0].tipo == OpTrapaca::Nada &&
          o[1].endereco == 0x02B800A && o[1].valor == 9 && o[1].largura == 2);
  CONFERE(um("ps2", "patch=1,EE,2032A9F0,extended,0000270F") && o[0].endereco == 0x032A9F0 && o[0].valor == 0x270F && o[0].largura == 4);
  CONFERE(!decodificar_trapaca("nds", "520A98E8+EE070F90", o, erro) && !erro.empty());   // tipo 5: "não aceito", com o motivo
  CONFERE(!decodificar_trapaca("ps1", "80000000", o, erro));
  // GBA: um código cifrado aqui (TEA com as sementes de fábrica) volta ao que era.
  {
    static const uint32_t k[4] = {0x09F4FBBD, 0x9681884A, 0x352027E9, 0xF3DEE5A7};
    uint32_t a = 0x12000100, b = 0x00000063, soma = 0;   // 16 bits: 0x63 em 0x02000100
    for (int i = 0; i < 32; i++) {
      soma += 0x9E3779B9;
      a += ((b << 4) + k[0]) ^ (b + soma) ^ ((b >> 5) + k[1]);
      b += ((a << 4) + k[2]) ^ (a + soma) ^ ((a >> 5) + k[3]);
    }
    char c[32];
    std::snprintf(c, sizeof c, "%08X+%08X", a, b);
    CONFERE(um("gba", c) && o[0].endereco == 0x02000100 && o[0].valor == 0x63 && o[0].largura == 2);
  }
  // O formato avançado da RetroArch (Dreamcast): vira "@" com o endereço das conquistas.
  CONFERE(ler_cht("cheat0_address = \"3049260\"\ncheat0_cheat_type = \"1\"\ncheat0_code = \"\"\ncheat0_desc = \"Tudo\"\ncheat0_handler = \"1\"\n"
                  "cheat0_memory_search_size = \"4\"\ncheat0_value = \"1\"\ncheat0_repeat_count = \"2\"\ncheat0_repeat_add_to_address = \"1\"\ncheats = \"1\"\n",
                  t, erro));
  CONFERE(t.size() == 1 && t[0].codigo == "@002E872C:0001+@002E872E:0001");
  CONFERE(decodificar_trapaca("dc", t[0].codigo, o, erro) && o.size() == 2 && o[0].ra && o[0].endereco == 0x2E872C && o[0].largura == 2);

  // O motor: o Mega Drive guarda a RAM na ordem do console e o site conta os bytes trocados (troca = 1).
  struct Md final : Core {
    uint8_t ram[0x10000] = {};
    InfoNucleo info() const override { return {}; }
    bool carregar_jogo(const std::string&, std::string&) override { return true; }
    void descarregar_jogo() override {}
    InfoAV av() const override { return {}; }
    void definir_entrada(const Entrada&) override {}
    void rodar_quadro(Saida&) override {}
    void reiniciar() override {}
    bool salvar_estado(std::vector<uint8_t>&) override { return false; }
    bool carregar_estado(std::span<const uint8_t>) override { return false; }
    std::vector<TrechoMemoria> memoria_conquistas() override { return {{0, sizeof ram, ram, 1}}; }
  };
  auto md = std::make_unique<Md>();
  MotorTrapacas m;
  m.comecar(md.get(), "md");
  CONFERE(m.ligar(0, "FF0010:1234", erro));
  CONFERE(!m.ligar(1, "HADT-BEW6", erro));   // sem ROM no núcleo: recusa, com o motivo
  m.quadro();
  CONFERE(md->ram[0x10] == 0x12 && md->ram[0x11] == 0x34);
  md->ram[0x20] = 7;
  CONFERE(m.ligar(2, "FF0020:07+FF0030:99", erro));   // sem condição: escreve sempre
  md->ram[0x10] = 0;
  m.desligar(0);
  m.quadro();
  CONFERE(md->ram[0x10] == 0 && md->ram[0x30] == 0x99);
}

// Escreve o arquivo como está (para simular um .tmp que ficou pela metade).
static bool gravar_com_tamanho(const std::string& c, const std::vector<uint8_t>& d) {
  FILE* f = std::fopen(c.c_str(), "wb");
  if (!f) return false;
  const bool ok = d.empty() || std::fwrite(d.data(), 1, d.size(), f) == d.size();
  return std::fclose(f) == 0 && ok;
}

static void teste_estados_arquivo(const std::string& tmp) {
  std::string erro, nucleo;
  std::vector<uint8_t> dados = {1, 2, 3, 4, 5}, saida;
  auto pac = empacotar_estado("LRPS2", dados);
  CONFERE(desempacotar_estado(pac, saida, nucleo, erro) && saida == dados && nucleo == "LRPS2");
  pac.back() ^= 1;
  CONFERE(!desempacotar_estado(pac, saida, nucleo, erro));  // corrompido
  pac.pop_back();
  CONFERE(!desempacotar_estado(pac, saida, nucleo, erro));  // cortado
  std::vector<uint8_t> cru = {9, 9, 9};
  CONFERE(desempacotar_estado(cru, saida, nucleo, erro) && saida == cru && nucleo.empty());  // estado antigo
  LocalJogo l{tmp, "ps2", "God of War"};
  CONFERE(caminho_estado(l, 1) == juntar(tmp, "estados/ps2/God of War.state"));
  CONFERE(caminho_estado(l, 3) == juntar(tmp, "estados/ps2/God of War.3.state"));
  CONFERE(caminho_estado(l, SlotAuto) == juntar(tmp, "estados/ps2/God of War.auto.state"));
  CONFERE(caminho_save(l) == juntar(tmp, "saves/ps2/God of War.srm"));
  std::string arq = juntar(tmp, "atomico/x.bin");
  CONFERE(gravar_atomico(arq, dados, erro));
  CONFERE(gravar_atomico(arq, cru, erro));  // troca por cima
  CONFERE(ler_arquivo_atomico(arq, saida, erro) && saida == cru);
  CONFERE(!existe(arq + ".tmp"));

  // v0.4, Prompt 1 (D-233): as duas trocas do Switch, interrompidas em cada ponto, como se o console desligasse ali.
  const auto e_a = empacotar_estado("N", std::vector<uint8_t>{1, 1, 1}), e_b = empacotar_estado("N", std::vector<uint8_t>{2, 2, 2, 2});
  const std::function<bool(std::span<const uint8_t>)> estado_ok = estado_inteiro;
  for (int ponto = 1; ponto <= 3; ponto++) {
    const std::string e = juntar(tmp, "atomico/e" + std::to_string(ponto) + ".state");
    CONFERE(gravar_atomico_duas_trocas(e, e_a, erro));
    CONFERE(existe(e) && !existe(e + ".tmp") && !existe(e + ".old"));
    CONFERE(gravar_atomico_duas_trocas(e, e_b, erro, ponto));
    CONFERE(ler_arquivo_atomico(e, saida, erro, estado_ok));
    // 1: o final ainda é o antigo; 2: o final virou .old e o .tmp inteiro é o novo; 3: o novo já é o final.
    CONFERE(saida == (ponto == 1 ? e_a : e_b));
    if (ponto == 2) {
      CONFERE(ler_arquivo_atomico(e, saida, erro) && saida == e_a);   // sem conferir, só o .old
      std::vector<uint8_t> cortado(e_b.begin(), e_b.end() - 1);
      CONFERE(gravar_com_tamanho(e + ".tmp", cortado));
      CONFERE(ler_arquivo_atomico(e, saida, erro, estado_ok) && saida == e_a);   // .tmp cortado: vale o .old
      auto estragado = e_b;
      estragado.back() ^= 0x55;
      CONFERE(gravar_com_tamanho(e + ".tmp", estragado));
      CONFERE(ler_arquivo_atomico(e, saida, erro, estado_ok) && saida == e_a);   // xxh3 não confere: vale o .old
      std::vector<uint8_t> cru = {7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7};
      CONFERE(gravar_com_tamanho(e + ".tmp", cru));
      CONFERE(ler_arquivo_atomico(e, saida, erro, estado_ok) && saida == e_a);   // sem RHES: vale o .old
    }
    // A gravação seguinte, inteira, deixa tudo limpo.
    CONFERE(gravar_atomico_duas_trocas(e, e_b, erro));
    CONFERE(ler_arquivo_atomico(e, saida, erro, estado_ok) && saida == e_b && !existe(e + ".tmp") && !existe(e + ".old"));
  }
  // Saves: o .tmp vale só com o tamanho que o núcleo espera.
  const std::vector<uint8_t> s_a(8192, 0xAA), s_b(8192, 0xBB);
  const auto tamanho_ok = [](std::span<const uint8_t> d) { return d.size() == 8192; };
  for (int ponto = 1; ponto <= 3; ponto++) {
    const std::string sv = juntar(tmp, "atomico/s" + std::to_string(ponto) + ".srm");
    CONFERE(gravar_atomico_duas_trocas(sv, s_a, erro) && gravar_atomico_duas_trocas(sv, s_b, erro, ponto));
    CONFERE(ler_arquivo_atomico(sv, saida, erro, tamanho_ok) && saida == (ponto == 1 ? s_a : s_b));
    if (ponto == 2) {
      CONFERE(gravar_com_tamanho(sv + ".tmp", std::vector<uint8_t>(4096, 0xBB)));
      CONFERE(ler_arquivo_atomico(sv, saida, erro, tamanho_ok) && saida == s_a);   // .tmp pela metade: vale o .old
    }
  }
  // Primeira gravação interrompida (sem final nem .old): .tmp inteiro vale; sem ele, não acha.
  const std::string novo = juntar(tmp, "atomico/novo.state");
  CONFERE(gravar_atomico_duas_trocas(novo, e_b, erro, 2));
  CONFERE(ler_arquivo_atomico(novo, saida, erro, estado_ok) && saida == e_b);
  CONFERE(gravar_com_tamanho(novo + ".tmp", std::vector<uint8_t>(e_b.begin(), e_b.begin() + 10)));
  CONFERE(!ler_arquivo_atomico(novo, saida, erro, estado_ok));
}

static void teste_reamostrador() {
  Reamostrador r;
  r.configurar(44100, 48000);
  std::vector<int16_t> entrada(44100 * 2), saida;
  for (int i = 0; i < 44100; i++) {
    int16_t v = static_cast<int16_t>(std::lrint(std::sin(2 * 3.14159265358979 * 1000 * i / 44100.0) * 16000));
    entrada[2 * i] = v;
    entrada[2 * i + 1] = static_cast<int16_t>(-v);
  }
  // Em pedaços de tamanhos diferentes, como chega de um núcleo.
  size_t pos = 0, pedaco = 1;
  while (pos < 44100) {
    size_t n = std::min<size_t>(pedaco, 44100 - pos);
    r.processar(&entrada[pos * 2], n, saida);
    pos += n;
    pedaco = pedaco * 3 % 997 + 1;
  }
  size_t quadros = saida.size() / 2;
  CONFERE(quadros > 48000 - 64 && quadros <= 48000);
  // Frequência pelos cruzamentos de zero (depois do atraso inicial) e amplitude preservada.
  int cruzamentos = 0, pico = 0;
  for (size_t i = 1000; i < quadros; i++) {
    if ((saida[2 * (i - 1)] < 0) != (saida[2 * i] < 0)) cruzamentos++;
    pico = std::max(pico, std::abs(static_cast<int>(saida[2 * i])));
    CONFERE(saida[2 * i] == -saida[2 * i + 1] || std::abs(saida[2 * i] + saida[2 * i + 1]) <= 1);
  }
  double freq = cruzamentos / 2.0 / ((quadros - 1000) / 48000.0);
  CONFERE(std::fabs(freq - 1000) < 5);
  CONFERE(pico > 15500 && pico < 16500);
  // A saída em float é a mesma, sem arredondar; e o estouro corta no limite em vez de dar a volta.
  CONFERE(Reamostrador::em_16(40000.0f) == 32767 && Reamostrador::em_16(-40000.0f) == -32768 && Reamostrador::em_16(-1.6f) == -2);

  // Prompt S (D-537): o ajuste da taxa. Fila na meta: nada muda. Cheia ou vazia: anda devagar, no máximo 0,5%.
  AjusteTaxa a;
  for (int i = 0; i < 600; i++) a.quadro(0, 1 / 60.0, 1);
  CONFERE(a.fino() == 1 && a.esticar() == 1 && !a.lento() && !a.atrasou());
  a.quadro(400, 1 / 60.0, 1);
  CONFERE(a.fino() >= 1 && a.fino() - 1 < 1e-5);   // um quadro só não mexe no tom
  for (int i = 0; i < 600; i++) a.quadro(3000, 1 / 60.0, 1);
  CONFERE(a.fino() > 1.004 && a.fino() <= 1.005 && a.esticar() == 1);
  // Um tranco só: atrasou, mas o tom fica. Jogo a 80%: o som se estica para perto de 0,8 e volta depois.
  a = AjusteTaxa();
  for (int i = 0; i < 60; i++) a.quadro(0, 1 / 60.0, 1);
  a.quadro(-900, 0.035, 1);
  CONFERE(a.atrasou() && !a.lento() && a.esticar() == 1);
  a.quadro(0, 1 / 60.0, 1);
  CONFERE(!a.atrasou());
  for (int i = 0; i < 200; i++) a.quadro(-300, 1 / 48.0, 1);
  CONFERE(a.lento() && a.esticar() > 0.77 && a.esticar() < 0.81);
  for (int i = 0; i < 400; i++) a.quadro(0, 1 / 60.0, 1);
  CONFERE(!a.lento() && a.esticar() > 0.999);
  // A fila que ainda está enchendo não é atraso.
  a.recomecar();
  a.quadro(-3000, 1 / 60.0, 1);
  CONFERE(!a.atrasou() && !a.lento());

  // Prompt S (D-538): os quadros do console por quadro da tela.
  {
    app::Ritmo r;
    int q = 0;
    for (int i = 0; i < 600; i++) q += r.quadros(50, 1, false);
    CONFERE(q == 500 && app::Ritmo::base(50) == 1);
    CONFERE(app::Ritmo::base(59.7275) > 1.004 && !app::Ritmo::diferente(59.7275) && app::Ritmo::diferente(50.007) && app::Ritmo::diferente(75.47));
    q = 0;
    for (int i = 0; i < 600; i++) q += r.quadros(59.7275, 1, false);
    CONFERE(q == 600);
    CONFERE(r.quadros(60, 1, true) == 1);   // ainda não sabe quanto um quadro leva
    r.custou(5);
    CONFERE(r.quadros(60, 1, true) == 2 && r.a_mais() == 1);
    r.custou(5), r.pelo_som(false);
    CONFERE(r.quadros(60, 1, true) == 1);
    r.recomecar(), r.pelo_som(true), r.custou(12);
    CONFERE(r.quadros(60, 1, true) == 1);   // dois não cabem
  }

  ControleVelocidade v;
  v.definir(1.5);
  int soma = 0;
  for (int i = 0; i < 10; i++) soma += v.rodadas();
  CONFERE(soma == 15);
  v.definir(1.0);
  CONFERE(v.rodadas() == 1);
  v.definir(0);
  CONFERE(v.maximo() && v.mudo() && v.rodadas() == ControleVelocidade::Teto);
  CONFERE(v.continuar(1, 4.0, 16.6));   // 8 ms <= 12,45 ms
  CONFERE(!v.continuar(2, 10.0, 16.6)); // 15 ms > 12,45 ms
  CONFERE(!v.continuar(8, 1.0, 16.6));
}

static void teste_nucleo(Core& c, const std::string& jogo, const std::string& tmp, bool sram_por_a) {
  std::string erro;
  CONFERE(c.carregar_jogo(jogo, erro));
  uint64_t h1 = rodar(c, 120);
  c.reiniciar();
  uint64_t h2 = rodar(c, 120);
  CONFERE(h1 == h2);  // determinístico

  // Estado: salva no quadro 60, roda até 120, volta ao 60 e roda de novo: mesmos quadros.
  c.reiniciar();
  rodar(c, 60);
  std::vector<uint8_t> est;
  CONFERE(c.salvar_estado(est) && !est.empty());
  uint64_t depois_a = rodar(c, 60);
  CONFERE(c.carregar_estado(est));
  uint64_t depois_b = rodar(c, 60);
  CONFERE(depois_a == depois_b);

  // Estado em arquivo (com cabeçalho) e save do cartucho.
  LocalJogo l{tmp, "teste", "jogo"};
  CONFERE(salvar_estado(c, l, 2, erro));
  uint64_t x1 = rodar(c, 30);
  CONFERE(carregar_estado(c, l, 2, erro));
  uint64_t x2 = rodar(c, 30);
  CONFERE(x1 == x2);
  CONFERE(!c.memoria_save().empty());
  if (sram_por_a) {
    SaveCartucho sv;
    CONFERE(sv.carregar(c, l, erro));
    rodar(c, 3, 1u << BotaoA);
    CONFERE(sv.gravar_se_mudou(c, l, erro));
    CONFERE(existe(caminho_save(l)));
  }

  // Opção muda a imagem.
  c.reiniciar();
  uint64_t sem = rodar(c, 10);
  c.definir_opcao("teste_cor", "7");
  c.reiniciar();
  uint64_t com = rodar(c, 10);
  CONFERE(sem != com);
  c.definir_opcao("teste_cor", "0");
}

static void teste_medidor_libretro(NucleoLibretro& n) {
  Medidor m;
  n.ligar_medidor(&m);
  // O núcleo de teste não se chama pcsx2: usa as regras de fábrica do PS2 de propósito.
  n.definir_regras(regras_de_fabrica("LRPS2"));
  CONFERE((m.partes() == std::vector<std::string>{"EE", "VU1", "GS", "audio", "outros", "frontend"}));
  SaidaHash s;
  for (int i = 0; i < 60; i++) {
    m.comecar_quadro();
    n.rodar_quadro(s);
    m.fechar_quadro(s.h.ultimo());
  }
  CONFERE(m.quadros() == 60);
  AmostradorThreads a;
  if (a.suportado()) {
    double ee = m.soma(m.indice("EE")), vu = m.soma(m.indice("VU1")), gs = m.soma(m.indice("GS"));
    std::fprintf(stderr, "medidor (60 quadros): EE %.1f ms, VU1 %.1f ms, GS %.1f ms, frontend %.1f ms\n", ee, vu, gs,
                 m.soma(m.parte_frontend()));
    CONFERE(ee > 0.5 && vu > 0.2 && gs > 0.3);
    // A carga do EE é o dobro da do VU1 no núcleo de teste.
    CONFERE(ee > vu);
    std::string t = n.tabela_threads();
    CONFERE(t.find("EE") != std::string::npos && t.find("MTVU") != std::string::npos);
  } else {
    std::fprintf(stderr, "medidor: sem tempo por thread neste sistema (só o relógio)\n");
  }
  std::string resumo = m.resumo();
  CONFERE(resumo.find("EE") != std::string::npos);
  n.ligar_medidor(nullptr);
}

int main(int argc, char** argv) {
  if (argc < 4) {
    std::fprintf(stderr, "uso: teste_core <núcleo libretro de teste> <pasta temporária> <jogo de teste>\n");
    return 2;
  }
  std::string lib = argv[1], tmp = argv[2], jogo = argv[3];
  std::error_code ec;
  std::filesystem::remove_all(tmp, ec);
  criar_pastas(tmp);

  teste_padroes();
  teste_ajustes(tmp);
  teste_trapacas();
  teste_estados_arquivo(tmp);
  teste_reamostrador();

  std::string erro;
  Pastas p{juntar(tmp, "bios"), juntar(tmp, "saves"), juntar(tmp, "dados")};
  {
    auto c = abrir_nucleo("teste", p, erro);
    CONFERE(c != nullptr);
    if (c) teste_nucleo(*c, jogo, juntar(tmp, "nativo"), true);
  }
  {
    auto n = NucleoLibretro::abrir(lib, p, erro);
    if (!n) std::fprintf(stderr, "erro: %s\n", erro.c_str());
    CONFERE(n != nullptr);
    if (n) {
      CONFERE(n->info().nome == "teste-libretro");
      CONFERE(n->opcoes_declaradas().count("teste_cor") == 1);
      CONFERE(n->valor_opcao("teste_cor") == "0");
      teste_nucleo(*n, jogo, juntar(tmp, "libretro"), true);
      teste_medidor_libretro(*n);
      CONFERE(NucleoLibretro::abrir(lib, p, erro) == nullptr);  // um por vez
    }
  }
  {
    auto n = NucleoLibretro::abrir(juntar(tmp, "nao-existe.so"), p, erro);
    CONFERE(n == nullptr && !erro.empty());
  }

  if (falhas) {
    std::fprintf(stderr, "%d falha(s)\n", falhas);
    return 1;
  }
  std::printf("teste_core: tudo certo\n");
  return 0;
}
