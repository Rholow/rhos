// RH-Emu — interface comum de todos os núcleos (rhemu::Core).
//
// Um núcleo é um console emulado. O app (Switch ou PC) e o front-end headless de testes só falam
// com esta interface. Há dois tipos de núcleo atrás dela:
//   * núcleos próprios do RH-Emu (tradutor universal), escritos direto contra rhemu::Core;
//   * núcleos libretro já existentes, pelo adaptador rhemu::NucleoLibretro (libretro_core.hpp).
// Por que a interface é própria e não a API libretro: docs/decisoes.md, D-26.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace rhemu {

class Medidor;

// Formato dos pixels de um quadro (os três que a libretro também usa).
enum class FormatoPixel : uint8_t { XRGB1555, XRGB8888, RGB565 };

inline unsigned bytes_por_pixel(FormatoPixel f) { return f == FormatoPixel::XRGB8888 ? 4u : 2u; }

// Um quadro de vídeo entregue pelo núcleo. "pixels" só vale durante a chamada de Saida::video.
struct Quadro {
  const void* pixels = nullptr;  // nullptr = o núcleo repetiu o quadro anterior
  unsigned largura = 0;
  unsigned altura = 0;
  size_t passo = 0;  // bytes por linha
  FormatoPixel formato = FormatoPixel::XRGB8888;
};

// Para onde o núcleo manda imagem e som de cada quadro.
class Saida {
 public:
  virtual ~Saida() = default;
  virtual void video(const Quadro& q) = 0;
  // Som estéreo intercalado (esquerdo, direito), 16 bits; "quadros" = pares de amostras.
  virtual void audio(const int16_t* amostras, size_t quadros) = 0;
};

// Botões no padrão de controle do RH-Emu (mesma ordem do "joypad" da libretro).
enum Botao : uint32_t {
  BotaoB = 0, BotaoY, BotaoSelect, BotaoStart, BotaoCima, BotaoBaixo, BotaoEsquerda, BotaoDireita,
  BotaoA, BotaoX, BotaoL, BotaoR, BotaoL2, BotaoR2, BotaoL3, BotaoR3,
  TotalBotoes
};

constexpr unsigned MaxJogadores = 4;

struct EntradaJogador {
  uint32_t botoes = 0;            // bit (1u << Botao)
  int16_t analogico[2][2] = {};   // [esquerdo/direito][x/y], -32768..32767
  int16_t toque[2] = {-1, -1};    // dedo na imagem do jogo: x e y de 0 a 32767 (a imagem inteira); -1 = sem dedo
};

struct Entrada {
  EntradaJogador jogador[MaxJogadores];
};

struct InfoNucleo {
  std::string nome;        // ex.: "LRPS2", "teste"
  std::string versao;
  std::string extensoes;   // "iso|chd|cso" (separadas por |)
};

struct InfoAV {
  double fps = 60.0;
  double taxa_audio = 48000.0;
  unsigned largura = 0, altura = 0;          // tamanho base
  unsigned largura_max = 0, altura_max = 0;
  float proporcao = 0.0f;                    // 0 = largura/altura
};

// Pastas que o núcleo pode usar. "bios" é a pasta da BIOS do dono (nunca vai para o GitHub).
namespace jit { struct ParteCodigo; }  // src/core/jit/descoberta.hpp

struct Pastas {
  std::string bios = "bios";
  std::string saves = "saves";
  std::string dados = "dados";  // arquivos do próprio núcleo (cartão de memória, sombreadores...)
};

// S7 (D-116): um pedaço da memória do console, no endereço em que o RetroAchievements o espera (rc_consoleinfo.c do rcheevos).
struct TrechoMemoria {
  uint32_t inicio = 0, tamanho = 0;
  const uint8_t* p = nullptr;                    // o byte `o` do trecho é p[o ^ troca]
  uint32_t troca = 0;                            // 1 no Mega Drive: o site conta os bytes de cada palavra trocados
  std::function<uint8_t(uint32_t)> ler = {};     // no lugar de `p`, para memória que muda de banco
};

class Core {
 public:
  virtual ~Core() = default;

  virtual InfoNucleo info() const = 0;

  // Carrega o jogo; em caso de falha devolve false e explica em "erro".
  virtual bool carregar_jogo(const std::string& caminho, std::string& erro) = 0;
  virtual void descarregar_jogo() = 0;
  virtual InfoAV av() const = 0;

  // Entrada que vale para o próximo rodar_quadro.
  virtual void definir_entrada(const Entrada& e) = 0;

  // Prompt 4 (D-500): quantos controles o console lê (1 ou 2; o RH-Emu não passa de 2). O app só preenche jogador[0..portas()-1].
  static constexpr unsigned kMaxPortas = 2;
  virtual unsigned portas() const { return 1; }

  // Prompt 4 (D-503): a força da vibração de agora, de 0 a 1, por jogador: `forte` é o motor grande (grave), `fraco` o pequeno
  // (agudo). Quem não vibra deixa os dois em 0.
  virtual void vibracao(unsigned jogador, float& forte, float& fraco) { (void)jogador, forte = fraco = 0; }

  // Prompt 4 (D-506): a ROM, para as trapaças que mudam o que o console lê dela (Game Genie). rom_do_endereco dá os lugares da
  // ROM que aquele endereço do console pode ler (mais de um quando o cartucho troca de banco); vazio = este endereço não é ROM.
  // Depois de mexer na ROM, o app chama rom_mudou: quem traduz o código joga fora o que já traduziu.
  virtual std::span<uint8_t> memoria_rom() { return {}; }
  virtual std::vector<uint32_t> rom_do_endereco(uint32_t endereco) { (void)endereco; return {}; }
  virtual void rom_mudou() {}

  // Roda um quadro do console; o núcleo chama s.video uma vez e s.audio quantas vezes precisar.
  virtual void rodar_quadro(Saida& s) = 0;

  virtual void reiniciar() = 0;

  // Estados (save states): bytes opacos do núcleo. O arquivo em disco é do rhemu::Estados.
  virtual bool salvar_estado(std::vector<uint8_t>& dados) = 0;
  virtual bool carregar_estado(std::span<const uint8_t> dados) = 0;

  // D-387: os discos do jogo (leitor::pacote::discos), na ordem; `atual` é o que carregar_jogo abriu. trocar_disco abre a tampa, põe o
  // disco `n` e fecha dali a kQuadrosTampa quadros; com `ja`, ele entra na hora (é o que carregar um estado faz).
  static constexpr int kQuadrosTampa = 120;
  void definir_discos(std::vector<std::string> v, size_t atual) { discos_ = std::move(v), disco_atual_ = atual; }
  size_t discos() const { return discos_.size(); }
  size_t disco_atual() const { return disco_atual_; }
  std::string caminho_do_disco() const { return disco_atual_ < discos_.size() ? discos_[disco_atual_] : std::string(); }
  bool trocar_disco(size_t n, std::string& erro, bool ja = false) {
    if (n >= discos_.size()) return erro = "este jogo não tem o disco " + std::to_string(n + 1), false;
    if (!por_disco(discos_[n], erro, ja)) return false;
    disco_atual_ = n;
    return true;
  }

  // Save do cartucho (SRAM), se o console tiver. Vazio = não tem.
  virtual std::span<uint8_t> memoria_save() { return {}; }

  // A memória que as conquistas olham. Vale até o próximo estado carregado; vazio = não tem.
  virtual std::vector<TrechoMemoria> memoria_conquistas() { return {}; }

  // Opções do núcleo (camadas de ajustes: fábrica -> sistema -> jogo -> linha de comando).
  // Valem a partir do próximo quadro. Chave desconhecida é ignorada.
  virtual void definir_opcao(const std::string& chave, const std::string& valor) {}

  // D-476: o quadro anterior passou do tempo? O app diz antes de cada rodar_quadro; é por isto que o pulo de quadros automático se
  // guia (o núcleo não olha o relógio: o mesmo aviso dá sempre o mesmo quadro).
  virtual void quadro_atrasado(bool) {}

  // Trapaças: limpa e aplica um código.
  virtual void limpar_trapacas() {}
  virtual void definir_trapaca(unsigned indice, bool ligada, const std::string& codigo) {}

  // Medidor por quadro: o núcleo declara as partes que mede (ex.: EE, VU1, GS, audio) e soma o
  // tempo de cada uma a cada quadro. nullptr desliga.
  virtual void ligar_medidor(Medidor* m) {}

  // S6: clocks (MHz) que o perfil deste jogo pede ao Horizon OC ou ao sys-clk, por "cpu", "gpu" e "mem"; 0 ou ausente = não mexe. O app só
  // usa isto com overclock=1 no rhemu.ini.
  virtual std::map<std::string, uint32_t> clocks() const { return {}; }

  // Uma linha de situação para o log periódico (núcleos do tradutor: motor, blocos, comparação).
  // S7 (D-114): Pré-converter. Com a opção "preconverter" ligada, carregar_jogo deixa o console como ao ligar, sem abrir o
  // cache, e isto entrega cada CPU com tradutor: o mapa, por onde começar e o arquivo do cache. Vazio = não há.
  virtual void partes_de_codigo(std::vector<jit::ParteCodigo>&) {}
  virtual std::string status() const { return {}; }
  // Se o núcleo parou sozinho (ex.: o modo de comparação achou uma diferença), o relatório; senão, vazio.
  virtual std::string parada() const { return {}; }
  // D-683: por que ele parou. Saiu = o jogo pediu; Parou = o console não tem como seguir; Diferenca = a do modo de comparação.
  enum class TipoParada { Diferenca, Saiu, Parou };
  virtual TipoParada tipo_parada() const { return TipoParada::Diferenca; }
  // A primeira linha do relatório. `so_o_tipo`: sem o motivo do núcleo, para caber no alto da tela.
  std::string titulo_parada(long quadro, bool so_o_tipo = false) const {
    const std::string q = " no quadro " + std::to_string(quadro);
    if (tipo_parada() == TipoParada::Diferenca) return "DIFERENÇA ENTRE TRADUTOR E INTERPRETADOR" + q;
    std::string m = parada();
    m = m.substr(0, m.find('\n'));
    if (tipo_parada() == TipoParada::Parou || m.empty()) return "O núcleo parou" + q + (so_o_tipo ? "" : ": " + m);
    m[0] = static_cast<char>(m[0] >= 'a' && m[0] <= 'z' ? m[0] - 32 : m[0]);   // "o jogo pediu para sair (código 3)"
    return m + q;
  }

  // D-438: o núcleo desistiu da placa neste jogo, porque só o processador dá imagem. true uma vez só: o app grava no ajuste do jogo.
  virtual bool ficou_no_processador() { return false; }

 protected:
  virtual bool por_disco(const std::string& caminho, std::string& erro, bool ja) { return erro = "este console não troca de disco", false; }

 private:
  std::vector<std::string> discos_;
  size_t disco_atual_ = 0;
};

// Abre um núcleo pelo nome ("teste") ou pelo caminho de uma biblioteca libretro (.dll/.so).
// Devolve nullptr e explica em "erro" quando não dá.
std::unique_ptr<Core> abrir_nucleo(const std::string& nome_ou_caminho, const Pastas& pastas,
                                   std::string& erro);

}  // namespace rhemu
