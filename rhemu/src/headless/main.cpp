// RH-Emu — front-end headless para testes: roda um jogo sem janela por um tempo fixo (padrão: 60
// segundos de jogo), grava o hash de cada quadro e, com --medidor, o tempo de cada parte do console
// por quadro (EE, VU1, GS e áudio no PS2).
//
// Uso: rhemu-headless --nucleo <teste | núcleo libretro .dll/.so> --jogo <arquivo> [opções]
// (rhemu-headless --ajuda mostra tudo). Resultado em <raiz>/logs/<data>-<jogo>/.
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "../core/leitor/leitor.hpp"
#include "../core/leitor/pacote.hpp"
#include "../core/otimizacoes.hpp"
#include "rhemu/ajustes.hpp"
#include "rhemu/core.hpp"
#include "rhemu/estados.hpp"
#include "rhemu/libretro_core.hpp"
#include "rhemu/medidor.hpp"
#include "rhemu/util.hpp"

#if defined(__SWITCH__)
#include <switch.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#endif
#if defined(__linux__) || defined(__APPLE__)
#include <sys/resource.h>
#endif
#if defined(__GLIBC__)
#include <malloc.h>
#endif

namespace {
// v0.4, Prompt 1 (D-234): memória que o processo já usou no pico, em MB (0 = não sei). No Linux, o ru_maxrss; no
// Switch, a usada agora (o pico não existe lá).
double memoria_pico_mb() {
#if defined(__linux__)
  rusage u{};
  return getrusage(RUSAGE_SELF, &u) == 0 ? u.ru_maxrss / 1024.0 : 0;
#elif defined(__APPLE__)
  rusage u{};
  return getrusage(RUSAGE_SELF, &u) == 0 ? u.ru_maxrss / 1048576.0 : 0;
#elif defined(__SWITCH__)
  u64 usada = 0;
  return R_SUCCEEDED(svcGetInfo(&usada, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0)) ? usada / 1048576.0 : 0;
#else
  return 0;
#endif
}
// O que o núcleo pediu e ainda segura (no Switch tudo sai do heap, tocado ou não): o malloc e a memória de código do
// tradutor (as páginas rwx sem arquivo). Só no Linux com glibc; 0 = não sei.
double memoria_alocada_mb() {
#if defined(__GLIBC__) && defined(__linux__)
  const struct mallinfo2 m = mallinfo2();
  double b = static_cast<double>(m.uordblks + m.hblkhd);
  std::ifstream maps("/proc/self/maps");
  std::string l;
  while (std::getline(maps, l)) {
    unsigned long long ini = 0, fim = 0;
    char perm[8] = {};
    if (std::sscanf(l.c_str(), "%llx-%llx %7s", &ini, &fim, perm) == 3 && std::string(perm) == "rwxp" &&
        l.find('/') == std::string::npos)
      b += static_cast<double>(fim - ini);
  }
  return b / 1048576.0;
#else
  return 0;
#endif
}
}  // namespace

using namespace rhemu;

namespace {

const char* Ajuda = R"(RH-Emu headless — roda um jogo sem janela e grava o hash dos quadros.

Uso:
  rhemu-headless --nucleo <teste | caminho do núcleo .dll/.so> --jogo <arquivo> [opções]

Opções:
  --raiz <pasta>          pasta base do RH-Emu (bios/, saves/, estados/, config/, logs/). Padrão: .
  --sistema <nome>        pasta do sistema em saves/, estados/ e config/ (padrão: pelo núcleo, ex. ps2)
  --segundos <s>          tempo de jogo emulado (quadros = s × FPS do núcleo). Padrão: 60
  --quadros <n>           número exato de quadros (no lugar de --segundos)
  --relogio               --segundos passa a contar tempo de relógio, não de jogo
  --medidor               grava o tempo de cada parte por quadro (medidor.csv)
  --regras <arquivo>      regras "PARTE = padrão, padrão" do nome das threads (ver medidor.hpp)
  --opcao chave=valor     opção do núcleo (repetível); vence config/ e a fábrica
  --modo <modo>           exato (padrão), equilibrado ou rapido: as otimizações desse modo neste console e neste jogo (--opcao vence)
  --atrasado              diz ao núcleo que todo quadro passou do tempo (para medir o pulo automático)
  --estado <arquivo>      carrega um estado antes do primeiro quadro (do RH-Emu ou do RetroArch)
  --salvar-estado <arq>   salva um estado depois do último quadro
  --medir-estado          no fim, salva 20 estados e diz o tamanho e quanto leva (o custo do voltar no tempo)
  --entrada <arquivo>     roteiro de botões: linhas "quadro duração BOTÃO+BOTÃO" (ex.: 600 10 START)
  --esperado <hash>       confere o hash final; sai com código 1 se for diferente
  --saida <pasta>         onde gravar (padrão: <raiz>/logs/<data>-<jogo>)
  --sem-bmp               não grava a imagem do último quadro
  --pular-sem-jogo        sem o arquivo do jogo, sai com 77 (o ctest conta como pulado)
  -v                      registro detalhado (inclui as mensagens de depuração do núcleo)

Botões do roteiro: A B X Y L R L2 R2 L3 R3 START SELECT CIMA BAIXO ESQUERDA DIREITA
(no PS2: B = ×, A = ○, Y = □, X = △).

Saída: hashes.txt, resumo.txt, registro.txt, ultimo-quadro.bmp, com --medidor o medidor.csv e, se o
modo de comparação do NES (--opcao comparar=1) achar uma diferença, comparacao.txt (código de saída 1).
Códigos de saída: 0 ok, 1 hash diferente do esperado, 2 erro.
)";

struct Args {
  std::string nucleo, jogo, raiz = ".", sistema, modo, regras, estado, salvar_estado, entrada, esperado, saida;
  double segundos = 60;
  long long quadros = -1;
  bool relogio = false, atrasado = false, medidor = false, bmp = true, verboso = false, ajuda = false, medir_estado = false, pular_sem_jogo = false;
  std::vector<std::pair<std::string, std::string>> opcoes;
};

bool ler_args(const std::vector<std::string>& a, Args& r, std::string& erro) {
  for (size_t i = 0; i < a.size(); i++) {
    const std::string& k = a[i];
    auto valor = [&](std::string& dest) {
      if (i + 1 >= a.size()) {
        erro = k + " precisa de um valor";
        return false;
      }
      dest = a[++i];
      return true;
    };
    std::string v;
    if (k == "--ajuda" || k == "-h" || k == "--help") r.ajuda = true;
    else if (k == "--nucleo") { if (!valor(r.nucleo)) return false; }
    else if (k == "--jogo") { if (!valor(r.jogo)) return false; }
    else if (k == "--raiz") { if (!valor(r.raiz)) return false; }
    else if (k == "--sistema") { if (!valor(r.sistema)) return false; }
    else if (k == "--regras") { if (!valor(r.regras)) return false; }
    else if (k == "--estado") { if (!valor(r.estado)) return false; }
    else if (k == "--salvar-estado") { if (!valor(r.salvar_estado)) return false; }
    else if (k == "--modo") { if (!valor(r.modo)) return false; }
    else if (k == "--atrasado") r.atrasado = true;
    else if (k == "--medir-estado") r.medir_estado = true;
    else if (k == "--pular-sem-jogo") r.pular_sem_jogo = true;
    else if (k == "--entrada") { if (!valor(r.entrada)) return false; }
    else if (k == "--esperado") { if (!valor(r.esperado)) return false; }
    else if (k == "--saida") { if (!valor(r.saida)) return false; }
    else if (k == "--segundos") { if (!valor(v)) return false; r.segundos = std::atof(v.c_str()); }
    else if (k == "--quadros") { if (!valor(v)) return false; r.quadros = std::atoll(v.c_str()); }
    else if (k == "--relogio") r.relogio = true;
    else if (k == "--medidor") r.medidor = true;
    else if (k == "--sem-bmp") r.bmp = false;
    else if (k == "-v") r.verboso = true;
    else if (k == "--opcao") {
      if (!valor(v)) return false;
      auto eq = v.find('=');
      if (eq == std::string::npos) {
        erro = "--opcao precisa de chave=valor";
        return false;
      }
      r.opcoes.push_back({v.substr(0, eq), v.substr(eq + 1)});
    } else {
      erro = "opção desconhecida: " + k + " (veja --ajuda)";
      return false;
    }
  }
  if (r.ajuda) return true;
  if (r.nucleo.empty() || r.jogo.empty()) {
    erro = "faltam --nucleo e --jogo (veja --ajuda)";
    return false;
  }
  if (r.segundos <= 0 && r.quadros < 0) {
    erro = "--segundos precisa ser maior que zero";
    return false;
  }
  return true;
}

// Roteiro de entrada: "quadro duração BOTÃO+BOTÃO".
struct Toque {
  long long quadro, duracao;
  uint32_t botoes;
};

bool ler_roteiro(const std::string& caminho, std::vector<Toque>& t, std::string& erro) {
  static const std::map<std::string, Botao> nomes = {
      {"A", BotaoA},         {"B", BotaoB},         {"X", BotaoX},          {"Y", BotaoY},
      {"L", BotaoL},         {"R", BotaoR},         {"L2", BotaoL2},        {"R2", BotaoR2},
      {"L3", BotaoL3},       {"R3", BotaoR3},       {"START", BotaoStart},  {"SELECT", BotaoSelect},
      {"CIMA", BotaoCima},   {"BAIXO", BotaoBaixo}, {"ESQUERDA", BotaoEsquerda}, {"DIREITA", BotaoDireita}};
  std::vector<uint8_t> d;
  if (!ler_arquivo(caminho, d, erro)) return false;
  std::istringstream in(std::string(d.begin(), d.end()));
  std::string linha;
  int num = 0;
  while (std::getline(in, linha)) {
    num++;
    if (auto c = linha.find('#'); c != std::string::npos) linha.resize(c);
    std::istringstream ls(linha);
    Toque x{};
    std::string bts;
    if (!(ls >> x.quadro)) continue;
    if (!(ls >> x.duracao >> bts)) {
      erro = caminho + ", linha " + std::to_string(num) + ": formato é 'quadro duração BOTÃO+BOTÃO'";
      return false;
    }
    std::istringstream bs(bts);
    std::string b;
    while (std::getline(bs, b, '+')) {
      for (auto& ch : b) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
      auto it = nomes.find(b);
      if (it == nomes.end()) {
        erro = caminho + ", linha " + std::to_string(num) + ": botão desconhecido " + b;
        return false;
      }
      x.botoes |= 1u << it->second;
    }
    t.push_back(x);
  }
  return true;
}

std::string sistema_do_nucleo(const std::string& nome_nucleo, const std::string& arquivo) {
  std::string n = nome_nucleo + " " + arquivo;
  for (auto& ch : n) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  struct {
    const char* chave;
    const char* sistema;
  } tabela[] = {{"pcsx2", "ps2"},       {"lrps2", "ps2"},     {"armsx2", "ps2"},   {"pcsx_rearmed", "ps1"},
                {"swanstation", "ps1"}, {"beetle psx", "ps1"}, {"ppsspp", "psp"},  {"mgba", "gba"},
                {"snes9x", "snes"},     {"fceumm", "nes"},     {"nestopia", "nes"}, {"genesis", "md"},
                {"mupen64", "n64"},   {"n64", "n64"},        {"nds", "nds"},
                {"melonds", "nds"},     {"desmume", "nds"},    {"flycast", "dc"},      {"saturn", "saturn"},  {"yabause", "saturn"}, {"teste", "teste"}};
  for (auto& t : tabela)
    if (n.find(t.chave) != std::string::npos) return t.sistema;
  std::string s = nome_nucleo;
  for (auto& ch : s) ch = std::isalnum(static_cast<unsigned char>(ch)) ? static_cast<char>(std::tolower(static_cast<unsigned char>(ch))) : '_';
  return s.empty() ? "outro" : s;
}

std::string agora_texto(bool para_pasta) {
  std::time_t t = std::time(nullptr);
  std::tm tm{};
#if defined(_WIN32)
  localtime_s(&tm, &t);
#else
  localtime_r(&t, &tm);
#endif
  char b[32];
  std::strftime(b, sizeof b, para_pasta ? "%Y%m%d-%H%M%S" : "%d/%m/%Y %H:%M:%S", &tm);
  return b;
}

std::string nome_seguro(std::string s) {
  for (auto& ch : s)
    if (std::strchr("<>:\"/\\|?*", ch) || static_cast<unsigned char>(ch) < 32) ch = '_';
  return s;
}

// Imagem do último quadro em BMP de 24 bits (para conferir de olho que o jogo desenhou).
bool gravar_bmp(const std::string& caminho, const std::vector<uint8_t>& px, unsigned w, unsigned h,
                size_t passo, FormatoPixel f) {
  if (!w || !h) return false;
  size_t linha = (static_cast<size_t>(w) * 3 + 3) & ~static_cast<size_t>(3);
  std::vector<uint8_t> b(54 + linha * h, 0);
  auto p32 = [&](size_t o, uint32_t v) {
    for (int i = 0; i < 4; i++) b[o + i] = static_cast<uint8_t>(v >> (8 * i));
  };
  b[0] = 'B';
  b[1] = 'M';
  p32(2, static_cast<uint32_t>(b.size()));
  p32(10, 54);
  p32(14, 40);
  p32(18, w);
  p32(22, h);
  b[26] = 1;
  b[28] = 24;
  p32(34, static_cast<uint32_t>(linha * h));
  for (unsigned y = 0; y < h; y++) {
    const uint8_t* src = px.data() + y * passo;
    uint8_t* dst = b.data() + 54 + (h - 1 - y) * linha;
    for (unsigned x = 0; x < w; x++) {
      uint8_t r, g, bl;
      if (f == FormatoPixel::XRGB8888) {
        uint32_t v;
        std::memcpy(&v, src + x * 4, 4);
        r = v >> 16 & 0xFF, g = v >> 8 & 0xFF, bl = v & 0xFF;
      } else {
        uint16_t v;
        std::memcpy(&v, src + x * 2, 2);
        if (f == FormatoPixel::RGB565) {
          r = static_cast<uint8_t>((v >> 11 & 31) * 255 / 31);
          g = static_cast<uint8_t>((v >> 5 & 63) * 255 / 63);
        } else {
          r = static_cast<uint8_t>((v >> 10 & 31) * 255 / 31);
          g = static_cast<uint8_t>((v >> 5 & 31) * 255 / 31);
        }
        bl = static_cast<uint8_t>((v & 31) * 255 / 31);
      }
      dst[x * 3] = bl;
      dst[x * 3 + 1] = g;
      dst[x * 3 + 2] = r;
    }
  }
  std::string erro;
  return gravar_atomico(caminho, b, erro);
}

class SaidaHeadless final : public Saida {
 public:
  HashQuadros hash;
  std::vector<uint64_t> por_quadro;
  uint64_t amostras_audio = 0, hash_audio = 0;
  std::vector<uint8_t> ultimo;
  unsigned w = 0, h = 0;
  size_t passo = 0;
  FormatoPixel formato = FormatoPixel::XRGB8888;
  bool guardar_ultimo = true;
  bool viu_video = false;

  void video(const Quadro& q) override {
    viu_video = true;
    uint64_t hq = hash.somar(q);
    por_quadro.push_back(hq);
    if (guardar_ultimo && q.pixels) {
      w = q.largura;
      h = q.altura;
      passo = q.passo;
      formato = q.formato;
      ultimo.assign(static_cast<const uint8_t*>(q.pixels), static_cast<const uint8_t*>(q.pixels) + q.passo * q.altura);
    }
  }
  void audio(const int16_t* a, size_t quadros) override {
    amostras_audio += quadros;
    uint64_t par[2] = {hash_audio, xxh3(a, quadros * 4)};
    hash_audio = xxh3(par, sizeof par);
  }
};

// Perfil interno do LRPS2 compilado com -DPROFILER=ON: a cada 60 quadros ele manda ao registro
// linhas "[profile]   <zona> <x> ms raw  <y> ms net ...". Somamos o "net" de cada zona (SPU2 mix =
// som, VU1, GS...), que separa o que roda dentro da thread do EE e o tempo por thread não separa.
struct PerfilNucleo {
  std::vector<std::pair<std::string, double>> zonas;  // na ordem em que aparecem
  int blocos = 0;

  void linha(const std::string& t) {
    auto p = t.find("[profile]");
    if (p == std::string::npos) return;
    std::string r = t.substr(p + 9);
    if (r.find(" frames in ") != std::string::npos) {
      blocos++;
      return;
    }
    auto raw = r.find(" ms raw");
    auto net = r.find(" ms net");
    if (raw == std::string::npos || net == std::string::npos) return;
    std::string antes = r.substr(0, raw);
    auto fim_nome = antes.find_last_of(' ');
    if (fim_nome == std::string::npos) return;
    std::string numero = r.substr(raw + 7, net - raw - 7);
    std::string nome = antes.substr(0, fim_nome);
    size_t a = nome.find_first_not_of(' '), b = nome.find_last_not_of(' ');
    if (a == std::string::npos) return;
    nome = nome.substr(a, b - a + 1);
    double v = std::atof(numero.c_str());
    for (auto& z : zonas)
      if (z.first == nome) {
        z.second += v;
        return;
      }
    zonas.push_back({nome, v});
  }

  std::string resumo() const {
    if (zonas.empty() || blocos == 0) return {};
    std::ostringstream o;
    char buf[160];
    o << "\n== Perfil interno do núcleo (LRPS2 com -DPROFILER=ON) ==\n";
    o << "Blocos de 60 quadros: " << blocos << ". Zonas aninhadas (VU1 e GS rodam dentro do EE): não somam.\n";
    o << "zona              total (ms)   ms/quadro\n";
    for (auto& [n, v] : zonas) {
      std::snprintf(buf, sizeof buf, "%-16s %11.1f %11.3f\n", n.c_str(), v, v / (blocos * 60.0));
      o << buf;
    }
    return o.str();
  }
};

int rodar(const std::vector<std::string>& lista) {
  Args a;
  std::string erro;
  if (!ler_args(lista, a, erro)) {
    std::fprintf(stderr, "erro: %s\n", erro.c_str());
    return 2;
  }
  if (a.ajuda) {
    std::fputs(Ajuda, stdout);
    return 0;
  }
  // D-239: nos testes, um programa de tests/externos que não foi baixado vale como pulado (77), não como erro.
  if (a.pular_sem_jogo && !existe(a.jogo)) {
    std::printf("pulado: falta %s (rode tests/baixar-externos.sh)\n", a.jogo.c_str());
    return 77;
  }

  std::vector<std::string> registro;
  PerfilNucleo perfil;
  definir_registro([&](int nivel, const std::string& t) {
    perfil.linha(t);
    static const char* n[] = {"depuração", "info", "aviso", "erro"};
    if (nivel < 1 && !a.verboso) return;
    std::string linha = std::string("[") + n[nivel < 0 ? 0 : nivel > 3 ? 3 : nivel] + "] " + t;
    registro.push_back(linha);
    if (nivel >= 2 || a.verboso) std::fprintf(stderr, "%s\n", linha.c_str());
  });

  Pastas pastas;
  pastas.bios = juntar(a.raiz, "bios");
  pastas.saves = juntar(a.raiz, "saves");
  pastas.dados = juntar(a.raiz, "dados");
  const double memoria_antes = memoria_pico_mb(), alocada_antes = memoria_alocada_mb();   // D-234: o headless sem núcleo
  auto core = abrir_nucleo(a.nucleo, pastas, erro);
  if (!core) {
    std::fprintf(stderr, "erro: %s\n", erro.c_str());
    return 2;
  }
  InfoNucleo info = core->info();
  std::string sistema = a.sistema.empty() ? sistema_do_nucleo(info.nome, nome_sem_extensao(a.nucleo)) : a.sistema;
  std::string jogo = nome_sem_extensao(a.jogo);

  // Ajustes em camadas: fábrica -> config/<sistema>/.sistema.conf -> config/<sistema>/<jogo>.conf -> --opcao.
  Ajustes ajustes;
  ajustes.mesclar(Ajustes::Fabrica, ajustes_de_fabrica(info.nome + " " + a.nucleo, true));
  if (!ajustes.carregar(a.raiz, sistema, jogo, erro)) {
    std::fprintf(stderr, "erro: %s\n", erro.c_str());
    return 2;
  }
  for (auto& [k, v] : a.opcoes) ajustes.definir(Ajustes::Linha, k, v);
  if (!a.modo.empty()) {   // Prompt O
    otimizacoes::Modo m;
    if (!otimizacoes::modo_de(a.modo, m)) {
      std::fprintf(stderr, "erro: --modo é exato, equilibrado ou rapido\n");
      return 2;
    }
    const auto d = otimizacoes::decidir(sistema, leitor::codigo_do_jogo(a.jogo, sistema), true, [&](const std::string& k) { return k == otimizacoes::kModo ? a.modo : std::string(); });
    for (const auto& v : d.valores) ajustes.definir(Ajustes::Fabrica, v.chave, v.valor);
    std::fprintf(stderr, "Otimizações: %s\n", d.texto().c_str());
  }
  ajustes.aplicar(*core);  // antes de carregar o jogo: opções "(Restart)" valem já na carga

  Medidor medidor;
  if (a.medidor) {
    core->ligar_medidor(&medidor);
    if (!a.regras.empty()) {
      auto* lr = dynamic_cast<NucleoLibretro*>(core.get());
      std::vector<uint8_t> d;
      std::vector<RegraThread> regras;
      if (!ler_arquivo(a.regras, d, erro) || !ler_regras(std::string(d.begin(), d.end()), regras, erro)) {
        std::fprintf(stderr, "erro: %s\n", erro.c_str());
        return 2;
      }
      if (lr) lr->definir_regras(regras);
    }
  }

  std::vector<Toque> roteiro;
  if (!a.entrada.empty() && !ler_roteiro(a.entrada, roteiro, erro)) {
    std::fprintf(stderr, "erro: %s\n", erro.c_str());
    return 2;
  }

  std::fprintf(stderr, "Núcleo: %s %s | jogo: %s | sistema: %s\n", info.nome.c_str(), info.versao.c_str(),
               a.jogo.c_str(), sistema.c_str());
  size_t qual = 0;
  const std::vector<std::string> discos = leitor::pacote::discos(a.jogo, qual, &erro);   // D-381 e D-387: dentro de um .zip ou .7z, e os discos do jogo
  core->definir_discos(discos, qual);
  if (discos.empty() || !core->carregar_jogo(discos[qual], erro)) {
    std::fprintf(stderr, "erro: %s\n", erro.c_str());
    for (auto& l : registro) std::fprintf(stderr, "  %s\n", l.c_str());
    return 2;
  }
  LocalJogo local{a.raiz, sistema, jogo};
  SaveCartucho save;
  save.carregar(*core, local, erro);
  if (!a.estado.empty() && !carregar_estado_arquivo(*core, a.estado, erro)) {
    std::fprintf(stderr, "erro ao carregar o estado: %s\n", erro.c_str());
    return 2;
  }

  InfoAV av = core->av();
  long long total = a.quadros >= 0 ? a.quadros : static_cast<long long>(a.segundos * av.fps + 0.5);
  if (a.relogio) total = -1;

  SaidaHeadless saida;
  saida.guardar_ultimo = a.bmp;
  auto inicio = std::chrono::steady_clock::now();
  long long q = 0;
  std::string parada;  // relatório do modo de comparação, se o núcleo parou
  auto prox_aviso = inicio + std::chrono::seconds(5);
  for (;; q++) {
    auto agora = std::chrono::steady_clock::now();
    double passados = std::chrono::duration<double>(agora - inicio).count();
    if (total >= 0 ? q >= total : passados >= a.segundos) break;
    if (agora >= prox_aviso) {
      std::fprintf(stderr, "  quadro %lld%s (%.0f quadros/s)\n", q,
                   total >= 0 ? (" de " + std::to_string(total)).c_str() : "", q / passados);
      prox_aviso = agora + std::chrono::seconds(5);
    }
    Entrada e;
    for (auto& t : roteiro)
      if (q >= t.quadro && q < t.quadro + t.duracao) e.jogador[0].botoes |= t.botoes;
    core->definir_entrada(e);
    core->quadro_atrasado(a.atrasado);
    if (a.medidor) medidor.comecar_quadro();
    size_t antes = saida.por_quadro.size();
    core->rodar_quadro(saida);
    if (saida.por_quadro.size() == antes) {
      // O núcleo não entregou imagem neste quadro: conta como quadro repetido.
      Quadro rep;
      saida.video(rep);
    }
    if (a.medidor) medidor.fechar_quadro(saida.por_quadro.back());
    if (auto* lr = dynamic_cast<NucleoLibretro*>(core.get()); lr && lr->pediu_para_fechar()) {
      registrar(2, "o núcleo pediu para fechar no quadro " + std::to_string(q));
      q++;
      break;
    }
    if (std::string pr = core->parada(); !pr.empty()) {
      // Modo de comparação (S2): o tradutor e o interpretador divergiram.
      registrar(3, core->titulo_parada(static_cast<long>(q)) + ": ver comparacao.txt");
      parada = core->titulo_parada(static_cast<long>(q)) + "\n" + pr;
      q++;
      break;
    }
  }
  double segundos = std::chrono::duration<double>(std::chrono::steady_clock::now() - inicio).count();
  const std::string status_final = core->status();
  save.gravar_se_mudou(*core, local, erro);
  if (!a.salvar_estado.empty() && !salvar_estado_arquivo(*core, a.salvar_estado, erro))
    registrar(3, "não salvei o estado: " + erro);
  // Prompt 9B (D-181): quanto custa uma foto do voltar no tempo neste jogo (20 estados salvos, a média e o pior).
  std::string medida_estado;
  if (a.medir_estado) {
    std::vector<uint8_t> d;
    double soma = 0, pior = 0;
    bool ok = true;
    for (int k = 0; k < 20 && ok; k++) {
      const auto t0 = std::chrono::steady_clock::now();
      ok = core->salvar_estado(d);
      const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
      soma += ms, pior = std::max(pior, ms);
    }
    char b[160];
    if (ok) std::snprintf(b, sizeof b, "Estado:   %zu KB; salvar leva %.3f ms (média de 20; pior %.3f ms)", d.size() >> 10, soma / 20, pior);
    else std::snprintf(b, sizeof b, "Estado:   este núcleo não salvou o estado");
    medida_estado = b;
  }

  // Pasta de saída.
  std::string pasta = a.saida.empty() ? juntar(juntar(a.raiz, "logs"), agora_texto(true) + "-" + nome_seguro(jogo)) : a.saida;
  if (!criar_pastas(pasta)) {
    std::fprintf(stderr, "erro: não consegui criar a pasta %s\n", pasta.c_str());
    return 2;
  }
  std::string final_hex = hex64(saida.hash.acumulado());
  {
    std::ostringstream h;
    h << "# RH-Emu headless — hash xxh3 de cada quadro (pixels visíveis + largura, altura e formato)\n";
    h << "# núcleo: " << info.nome << " " << info.versao << "\n# jogo: " << a.jogo << "\n";
    h << "# quadro hash\n";
    for (size_t i = 0; i < saida.por_quadro.size(); i++) h << i << " " << hex64(saida.por_quadro[i]) << "\n";
    h << "final " << final_hex << "\n";
    std::string s = h.str();
    gravar_atomico(juntar(pasta, "hashes.txt"), std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(s.data()), s.size()), erro);
  }
  bool hash_ok = a.esperado.empty() || a.esperado == final_hex;
  std::ostringstream r;
  r << "RH-Emu headless — " << agora_texto(false) << "\n\n";
  r << "Núcleo:   " << info.nome << " " << info.versao << " (" << a.nucleo << ")\n";
  r << "Jogo:     " << a.jogo << "\nSistema:  " << sistema << "\n";
  char buf[256];
  std::snprintf(buf, sizeof buf, "Quadros:  %lld (%.2f s de jogo a %.3f FPS)\n", q, q / av.fps, av.fps);
  r << buf;
  std::snprintf(buf, sizeof buf, "Relógio:  %.2f s -> %.1f quadros/s sem limite (%.0f%% da velocidade real)\n",
                segundos, q / segundos, 100.0 * (q / segundos) / av.fps);
  r << buf;
  r << "Imagem:   " << av.largura << "x" << av.altura << " (base)\n";
  r << "Som:      " << saida.amostras_audio << " amostras estéreo, hash " << hex64(saida.hash_audio) << "\n";
  r << "Hash final dos quadros: " << final_hex << "\n";
  if (const double pico = memoria_pico_mb(); pico > 0) {
    std::snprintf(buf, sizeof buf, "Memória:  pico %.0f MB (antes do núcleo %.0f MB; o núcleo e o jogo: %.0f MB)\n", pico, memoria_antes,
                  pico - memoria_antes);
    r << buf;
  }
  if (const double al = memoria_alocada_mb(); al > 0) {
    std::snprintf(buf, sizeof buf, "Memória:  alocada no fim %.0f MB (antes do núcleo %.0f MB; o núcleo e o jogo: %.0f MB)\n", al,
                  alocada_antes, al - alocada_antes);
    r << buf;
  }
  if (!medida_estado.empty()) r << medida_estado << "\n";
  if (!a.esperado.empty()) r << "Esperado: " << a.esperado << (hash_ok ? " (CONFERE)" : " (DIFERENTE)") << "\n";
  if (!status_final.empty()) r << "Status:   " << status_final << (status_final.back() == '\n' ? "" : "\n");
  if (!parada.empty()) {
    r << "PAROU: diferença entre o tradutor e o interpretador (comparacao.txt)\n";
    gravar_atomico(juntar(pasta, "comparacao.txt"),
                   std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(parada.data()), parada.size()), erro);
  }
  r << "\nOpções do núcleo (camada: 0 fábrica, 1 sistema, 2 jogo, 3 linha de comando):\n";
  for (auto& [k, v] : ajustes.final_()) r << "  " << k << " = " << v << "   [" << ajustes.origem(k) << "]\n";
  if (auto* lr = dynamic_cast<NucleoLibretro*>(core.get())) {
    r << "\nOpções que o núcleo declarou (valor em uso):\n";
    for (auto& [k, pad] : lr->opcoes_declaradas()) r << "  " << k << " = " << lr->valor_opcao(k) << "\n";
  }
  if (a.medidor) {
    std::string e2;
    if (auto* lr = dynamic_cast<NucleoLibretro*>(core.get())) medidor.anotar(lr->tabela_threads());
    medidor.gravar_csv(juntar(pasta, "medidor.csv"), e2);
    r << "\n== Medidor ==\n" << medidor.resumo();
  }
  r << perfil.resumo();
  std::string rs = r.str();
  gravar_atomico(juntar(pasta, "resumo.txt"), std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(rs.data()), rs.size()), erro);
  std::string reg;
  for (auto& l : registro) reg += l + "\n";
  gravar_atomico(juntar(pasta, "registro.txt"), std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(reg.data()), reg.size()), erro);
  if (a.bmp && !saida.ultimo.empty())
    gravar_bmp(juntar(pasta, "ultimo-quadro.bmp"), saida.ultimo, saida.w, saida.h, saida.passo, saida.formato);

  std::fputs(rs.c_str(), stdout);
  std::fprintf(stdout, "\nResultado em: %s\n", pasta.c_str());
  core.reset();
  return hash_ok && parada.empty() ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::string> lista;
#if defined(__SWITCH__)
  consoleInit(nullptr);
  // O hbmenu não passa argumentos: lê um por linha de sdmc:/switch/rhemu/headless.txt.
  std::ifstream f("sdmc:/switch/rhemu/headless.txt");
  std::string linha;
  while (std::getline(f, linha)) {
    while (!linha.empty() && (linha.back() == '\r' || linha.back() == ' ')) linha.pop_back();
    if (!linha.empty() && linha[0] != '#') lista.push_back(linha);
  }
  if (lista.empty()) lista = {"--nucleo", "teste", "--jogo", "sdmc:/switch/rhemu/rhemu.nro", "--raiz", "sdmc:/switch/rhemu", "--medidor"};
  int r = rodar(lista);
  std::printf("\nTerminou (código %d). Aperte + para sair.\n", r);
  padConfigureInput(1, HidNpadStyleSet_NpadStandard);
  PadState pad;
  padInitializeDefault(&pad);
  while (appletMainLoop()) {
    padUpdate(&pad);
    if (padGetButtonsDown(&pad) & HidNpadButton_Plus) break;
    consoleUpdate(nullptr);
  }
  consoleExit(nullptr);
  return r;
#elif defined(_WIN32)
  // Argumentos e console em UTF-8 (caminhos com acento, como "C:\\Jogos\\Ação").
  (void)argc;
  (void)argv;
  SetConsoleOutputCP(CP_UTF8);
  int n = 0;
  LPWSTR* w = CommandLineToArgvW(GetCommandLineW(), &n);
  for (int i = 1; w && i < n; i++) {
    int tam = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, nullptr, 0, nullptr, nullptr);
    std::string s(tam > 0 ? tam - 1 : 0, '\0');
    if (tam > 1) WideCharToMultiByte(CP_UTF8, 0, w[i], -1, s.data(), tam, nullptr, nullptr);
    lista.push_back(s);
  }
  if (w) LocalFree(w);
  return rodar(lista);
#else
  for (int i = 1; i < argc; i++) lista.push_back(argv[i]);
  return rodar(lista);
#endif
}
