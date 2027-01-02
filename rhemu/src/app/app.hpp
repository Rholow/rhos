// RH-Emu — o app (lista de jogos, jogo, menu de pausa, FPS, saves e estados), igual em todas as
// plataformas. Cada plataforma (Switch: libnx + OpenGL + audren + HID; PC: SDL3 + Vulkan na P1;
// testes: uma plataforma falsa) só implementa a interface Plataforma.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../rede/http.hpp"
#include "rhemu/core.hpp"
#include "fila_som.hpp"
#include "tela.hpp"

namespace rhemu::app {

// Teclas do controle do Switch (o PC mapeia as dele para estas).
enum Tecla : uint32_t {
  TA = 1u << 0, TB = 1u << 1, TX = 1u << 2, TY = 1u << 3,
  TL = 1u << 4, TR = 1u << 5, TZL = 1u << 6, TZR = 1u << 7,
  TMais = 1u << 8, TMenos = 1u << 9,
  TCima = 1u << 10, TBaixo = 1u << 11, TEsquerda = 1u << 12, TDireita = 1u << 13,
  TL3 = 1u << 14, TR3 = 1u << 15,
};

// Teclas do Switch -> botões do console (posição igual: A à direita, B embaixo, X em cima, Y à esquerda).
uint32_t teclas_para_botoes(uint32_t teclas);

// S3b: energia do aparelho (Pré-converter e Otimizar, por padrão, só no dock ou carregando).
struct Energia {
  bool pc = false;           // PC: sempre na tomada
  bool dock = false;         // Switch no dock (modo TV)
  bool carregando = false;   // carregador ligado
  int bateria = -1;          // % (-1 = desconhecida)
};
std::string texto_energia(const Energia& e);

// S7: como a imagem do jogo vai para a tela.
enum class Filtro : uint8_t {
  Nitido,    // pixel nítido: cada pixel do jogo inteiro, com a borda suavizada em um pixel da tela
  Suave,     // bilinear
  Fsr,       // FSR 1 da AMD: EASU (amplia) e RCAS (nitidez)
  // Prompt U1 (D-200): os de src/video/tv.glsl, todos num passo só.
  Vizinho,   // sem filtro: o vizinho mais próximo
  Linhas,    // linhas de TV
  Tubo,      // TV de tubo: curvatura, máscara de fósforo, linhas e brilho
  TuboLeve,  // TV de tubo sem a curvatura, com menos máscara
  Lcd,       // tela de portátil: a grade do LCD (GB, GBC, GBA e DS)
};
// O filtro que precisa do deko3d (o OpenGL ES de reserva não tem): hoje só o FSR 1 (D-202).
inline bool filtro_so_deko(Filtro f) { return f == Filtro::Fsr; }
struct OpcoesVideo {
  Filtro filtro = Filtro::Nitido;
  int nitidez = 1;               // do FSR: 0 suave, 1 média, 2 alta
  int intensidade = 1;           // dos filtros de TV e do portátil: 0 fraca, 1 média, 2 forte
  float proporcao = 4.0f / 3.0f;  // largura ÷ altura da imagem na tela; 0 = tela cheia
  bool operator==(const OpcoesVideo&) const = default;
};

class Plataforma {
 public:
  virtual ~Plataforma() = default;
  // false = o sistema pediu para fechar (HOME -> fechar, desligar). Daí o app fecha o jogo pelo caminho normal (save,
  // onde parou, conquistas, clock) sem desenhar mais nada (v0.4, D-230).
  virtual bool continuar() = 0;
  // v0.4, Prompt 1 (D-232): false = o app está sem o foco (HOME aberto, outro applet por cima). Padrão: sempre com foco.
  virtual bool em_foco() { return true; }
  // true uma vez, quando o console volta do sono (o jogo ficou parado sem aviso).
  virtual bool voltou_do_sono() { return false; }
  // Sem o foco o app não desenha nem roda o jogo: espera aqui um pouco por volta do laço (o Switch dorme 20 ms).
  virtual void esperar_foco() {}
  // Teclas seguradas agora (jogador 1, controle em modo portátil ou o primeiro controle).
  virtual uint32_t teclas() = 0;
  // S5: analógicos de agora, depois de teclas(): [esquerdo, direito][x, y], de -32768 a 32767, y para baixo.
  virtual void analogicos(int16_t (&eixos)[2][2]) { eixos[0][0] = eixos[0][1] = eixos[1][0] = eixos[1][1] = 0; }
  // Dedo na tela, em frações dela (0 a 1). false = ninguém tocando, ou aparelho sem tela de toque.
  virtual bool toque(float& x, float& y) { (void)x, (void)y; return false; }
  // Só o direcional de verdade (TCima, TBaixo, TEsquerda, TDireita), sem o analógico.
  virtual uint32_t cruz() { return teclas(); }
  // Prompt 4 (D-500 e D-501): o segundo jogador. controles() = quantos estão ligados agora (1 ou 2; um terceiro nunca conta);
  // o jogador 1 é sempre o de teclas(), analogicos() e cruz(). Estas três valem depois de teclas(), no mesmo quadro.
  virtual unsigned controles() { return 1; }
  virtual uint32_t teclas_de(unsigned jogador) { return jogador ? 0 : teclas(); }
  virtual void analogicos_de(unsigned jogador, int16_t (&eixos)[2][2]) {
    if (!jogador) return analogicos(eixos);
    eixos[0][0] = eixos[0][1] = eixos[1][0] = eixos[1][1] = 0;
  }
  virtual uint32_t cruz_de(unsigned jogador) { return jogador ? teclas_de(jogador) : cruz(); }
  // O applet de controles do sistema ("Trocar controles"), com no máximo 2 jogadores. false = este aparelho não tem.
  virtual bool trocar_controles() { return false; }
  // Um texto curto dos controles ligados, para a tela e o log ("Jogador 1: Pro Controller; Jogador 2: Joy-Con esquerdo").
  virtual std::string nome_controles() { return "Jogador 1: este aparelho"; }
  // Prompt 4 (D-503): a vibração do jogador agora, de 0 a 1 (motor grande e pequeno). 0 e 0 = parar.
  virtual void vibrar(unsigned jogador, float forte, float fraco) { (void)jogador, (void)forte, (void)fraco; }
  // Imagem do jogo deste quadro ("q.pixels" só vale durante a chamada).
  virtual void video_jogo(const Quadro& q) = 0;
  // Prompt U1: os botões que o jogo recebe neste quadro (os testes conferem a troca de botões).
  virtual void entrada_jogo(const Entrada&) {}
  // S7: filtro, nitidez e proporção; vale para os próximos quadros. Nada é compilado aqui: os sombreadores já vêm prontos.
  virtual void definir_video(const OpcoesVideo&) {}
  // Prompt U1: false = o vídeo de agora não tem este filtro (o OpenGL de reserva não tem o FSR 1) e ele vira Nítido.
  virtual bool tem_filtro(Filtro) { return true; }
  // Desenha o quadro e troca (espera o vsync). com_jogo: a última imagem do jogo ao fundo;
  // a "tela" vai por cima com transparência; tela_mudou = false deixa de subir a tela de novo.
  virtual void apresentar(bool com_jogo, const Tela& tela, bool tela_mudou) = 0;
  // Som estéreo de 16 bits a 48 kHz.
  virtual void audio(const int16_t* amostras, size_t quadros) = 0;
  virtual double ocupacao_audio() = 0;   // 0..1 da fila de som
  virtual unsigned faltas_audio() = 0;   // vezes que a fila de som esvaziou (acumulado)
  // Prompt S (D-540): a fila de som desde a última leitura com zerar (ocupação mínima e máxima) e as faltas e emendas
  // acumuladas. Padrão: só o que as duas de cima dizem.
  virtual FilaSom::Medida medida_audio(bool zerar) {
    (void)zerar;
    FilaSom::Medida m;
    m.min = m.max = ocupacao_audio(), m.faltas = faltas_audio();
    return m;
  }
  // "Teste de som": guarda uma cópia do que for mandado ao aparelho (até tantas amostras) e a devolve. Vazio = não guarda.
  virtual void gravar_som(size_t) {}
  virtual std::vector<int16_t> som_gravado() { return {}; }
  virtual std::string modo() = 0;        // "portátil", "TV" ou "PC"
  // true quando o app não tem a memória toda (Switch aberto pelo Álbum = applet).
  virtual bool modo_applet() = 0;
  virtual std::string memoria() = 0;     // texto para o log, ex.: "3,2 GB"
  // v0.4, Prompt 1 (D-234): bytes que o app ainda pode pedir agora (no Switch, o que sobra do heap); 0 = não sei (não recusa).
  virtual uint64_t memoria_livre() { return 0; }
  // D-377: bytes livres no cartão em que está a pasta (0 = não sei).
  virtual uint64_t espaco_livre(const std::string& pasta);
  // Prompt V (D-456): o tamanho da tela agora, em pixels (portátil 1280×720, TV 1920×1080). A tela do app é desenhada
  // nele, sem ampliar; o app pergunta a cada quadro (o Switch entra e sai do dock com o app aberto).
  virtual void tamanho_tela(unsigned& l, unsigned& a) { l = 1280, a = 720; }
  // Testes: onde anotar os textos de cada tela (nulo = não anota).
  virtual std::vector<Tela::Escrito>* diario() { return nullptr; }
  // Energia agora (o app pergunta uma vez por segundo). Padrão: PC na tomada.
  virtual Energia energia() {
    Energia e;
    e.pc = true;
    return e;
  }
  // S6 (D-106): clocks em MHz que o jogo pede ("cpu", "gpu", "mem"); vazio = devolve os de antes. Só é chamada com
  // overclock=1. Devolve o texto para o log. Padrão: não há o que mudar.
  virtual std::string clocks(const std::map<std::string, uint32_t>&) { return {}; }
  // Prompt 9B (D-178): true = o Horizon OC ou o sys-clk respondeu ao último pedido de clocks.
  virtual bool clocks_servico() { return false; }
  // Sem os dois: o modo de impulso do sistema (CPU a 1785 MHz e GPU a 76,8 MHz); false = volta ao normal. Texto para o log.
  virtual std::string impulso_cpu(bool) { return {}; }
  // Clock real da CPU agora, em MHz (0 = não sei).
  virtual uint32_t cpu_mhz() { return 0; }
  // S7: internet, um objeto por thread (nulo = este aparelho não tem). `agente` vai em todos os pedidos.
  virtual std::unique_ptr<rede::Http> criar_http(const std::string& agente) { return rede::criar_http(agente); }
  virtual std::string sistema() { return "PC"; }   // para o agente: "Nintendo Switch 19.0.1"
  // v0.4 (D-236): data e hora locais, "AAAA-MM-DD HH:MM", para o medidas.txt e o teste-velocidade.txt.
  virtual std::string data_hora();
  // S7: teclado na tela. false = a pessoa desistiu ou não há teclado. `senha` esconde o que é digitado; `texto` entra como o
  // começo. Prompt R (D-645): `subtexto` vai embaixo do título, `guia` aparece com a caixa vazia e `maximo` é o tamanho máximo
  // (0 = o do sistema). No Switch, título e subtexto só aparecem com o máximo de 1 a 32 (o teclado de uma linha); a guia, sempre.
  virtual bool teclado(const std::string& titulo, bool senha, std::string& texto, const std::string& subtexto = "", const std::string& guia = "",
                       int maximo = 0) {
    (void)titulo, (void)senha, (void)texto, (void)subtexto, (void)guia, (void)maximo;
    return false;
  }
  // Prompt R (D-651): o endereço IPv4 deste aparelho na rede local ("192.168.0.10"); "" = sem rede (sem Wi-Fi).
  virtual std::string ip_local() { return {}; }
};

struct ConfigApp {
  std::string raiz = ".";       // sdmc:/switch/rhemu no Switch
  std::string jogo_inicial;     // abre direto este jogo (argumento do nxlink)
  double segundos = 0;          // > 0: sai do app depois deste tempo de jogo (rhemu.ini ou --segundos)
  double segundos_medida = 180;  // "Medir 3 minutos" do menu de pausa: só FPS, sem comparação (S6)
  double segundos_teste = 600;  // duração do "Teste de 10 minutos" do menu de pausa (os testes encurtam)
  long quadros = 0;             // > 0: sai depois deste número de quadros de jogo (testes no PC)
  bool comparar = false;        // NES: modo de comparação tradutor x interpretador (S2, D-50)
  std::string cpu;              // NES: "tradutor", "ir" ou "interpretador" (vazio = padrão do núcleo)
  bool cache = true;            // cache de tradução em <raiz>/cache, sem limite de tamanho (D-377)
  std::string video = "auto";    // S7: vídeo do app no Switch: "auto" e "deko3d" (D-112) ou "opengl"
  std::string video3d = "auto";  // S5: consoles 3D: "auto" (placa de vídeo, se der) ou "processador" (D-99)
  bool video_thread = true;      // D-406: o vídeo do Saturn, do Dreamcast, do DS, do PSP e do N64 num núcleo do Switch só dele
  std::map<std::string, std::string> otimiza;   // Prompt O: modo_velocidade, pular_quadros... do rhemu.ini, só o que não é o de fábrica
  bool so_dock_ou_carregando = false;  // S3b: Pré-converter e Otimizar só no dock ou carregando (D-184: padrão 0)
  // S6 e Prompt 9B (D-178): no jogo, pede a CPU a 1785 MHz ao Horizon OC ou ao sys-clk (o PS2, os clocks do perfil dele);
  // sem os dois, o modo de impulso do sistema nos consoles 2D sem o FSR.
  bool overclock = true;
  // Prompt S (D-538): "som" = num tranco, o jogo roda um quadro a mais (se couber) para a música não atrasar; "tela" = sempre
  // um quadro do console por quadro da tela.
  std::string ritmo = "som";
  double voltar_max_ms = 6;  // S7: voltar no tempo se desliga se salvar o estado passar disto (os testes mudam)
  int quadros_velocidade = 600;  // v0.4 (D-237): quadros de cada programa no "Teste de velocidade" (os testes encurtam)
  std::string versao = "0.1.0";
  // Prompt V (D-461): capas dos jogos, o visual e a letra (rhemu.ini).
  bool capas = true;                 // baixar as capas sozinho (com internet)
  std::string tipo_capa = "caixa";   // caixa (Named_Boxarts), titulo (Named_Titles) ou jogo (Named_Snaps)
  bool fundo_animado = true;         // a onda suave atrás da lista (e, Prompt L, as passagens da lista e o esmaecer do fundo)
  std::string fundo_jogo = "cena";   // Prompt L (D-593): o fundo da lista: cena (Named_Snaps), titulo (Named_Titles) ou console
  std::string tamanho_letra = "normal";   // normal ou grande
  bool fonte_lisa = true;            // só os testes desligam: a fonte 8x8 de reserva, como se a Inter não abrisse
  // Prompt 4 (D-511): a vibração de fábrica (o ajuste do jogo e do console vencem), o Joy-Con sozinho de lado, e as trapaças e os
  // patches (0 = nunca aplica nenhum, mesmo os ligados).
  std::string vibracao = "normal";   // desligada, fraca, normal ou forte
  std::string joycon_lado = "girar"; // girar (os botões pela posição no Joy-Con deitado) ou como_vem (como o sistema manda)
  bool trapacas = true;
  bool patches = true;
  // Prompt U (D-605): --nuvem abre direto na tela da nuvem (o QR do Google, ou a página Nuvem com a conta já ligada) e, ao
  // entrar ou apertar B, o app fecha; "voltar" diz para quem (--voltar rhsetup | rhlauncher; vazio = o RH Launcher).
  bool so_nuvem = false;
  std::string voltar;
  // Prompt R (D-653): --conquistas abre direto na página "Entrar no RetroAchievements" (ou na página Conquistas, com a conta já
  // ligada) e, ao entrar ou apertar B, fecha e volta para quem chamou (o mesmo --voltar do --nuvem).
  bool so_conquistas = false;
  // Prompt R (D-650): "Digitar pelo celular": quanto tempo o servidor fica aberto e, só nos testes, aceitar o 127.0.0.1 (o
  // cliente de teste é da própria máquina; no console só a rede local: 10.x, 172.16-31.x e 192.168.x).
  double celular_segundos = 300;
  bool celular_127 = false;
  // Só os testes: no lugar do núcleo do console, este (o sistema continua o do arquivo). Vazio = o de sempre.
  std::function<std::unique_ptr<Core>(const std::string& sistema, std::string& erro)> nucleo_falso;
};

// Sistema do arquivo: pela extensão e pela pasta; disco solto, pelo conteúdo. Vazio = não é jogo.
std::string sistema_do_arquivo(const std::string& caminho);

// Cria as pastas do RH-Emu (bios/ e cache/ vazias, jogos/<sistema>, saves, estados). Devolve false se
// não conseguiu criar alguma.
bool preparar_pastas(const std::string& raiz);

// O config/rhemu.ini, que vai dentro do app.
const char* ini_de_fabrica();
// Lê <raiz>/rhemu.ini (comparar, cpu, segundos, cache, video3d, video_thread, video, so_dock_ou_carregando, overclock) para dentro de "cfg". Se o arquivo não existir, cria
// com os valores padrão e comentários. Devolve as linhas para o log (o que leu, criou ou ignorou).
// Os argumentos da linha de comando vêm depois e ganham do .ini.
std::vector<std::string> ler_ini(const std::string& raiz, ConfigApp& cfg);

// Os argumentos do .nro (argv[1] em diante), depois do rhemu.ini: [jogo] [--segundos N] [--comparar] [--cpu ...] e, do Prompt U
// (D-605), [--nuvem] [--voltar rhsetup|rhlauncher] e, do Prompt R (D-653), [--conquistas]. Devolve as linhas para o log.
std::vector<std::string> ler_argumentos(const std::vector<std::string>& args, ConfigApp& cfg);

// Prompt U (D-606): para onde o hbloader vai quando o RH-Emu aberto com --nuvem fecha. `sd` é a raiz do cartão ("sdmc:" no
// Switch). rhsetup = o RH Setup no passo da nuvem (com --voltou-da-nuvem), se o .nro dele estiver no cartão; senão, e para
// rhlauncher ou vazio, o RH Launcher (sdmc:/hbmenu.nro, o que o hbloader abriria sozinho).
struct Volta {
  std::string nro, argv;
};
Volta volta_da_nuvem(const std::string& voltar, const std::string& sd);
// Prompt R (D-653): o mesmo para o --conquistas; o RH Setup volta com --voltou-das-conquistas.
Volta volta_das_conquistas(const std::string& voltar, const std::string& sd);

// Roda o app até sair. Devolve 0 (normal) ou 1 (erro ao abrir o jogo inicial).
int rodar_app(Plataforma& p, const ConfigApp& cfg);

}  // namespace rhemu::app
