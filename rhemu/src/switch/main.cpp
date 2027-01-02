// RH-Emu — front-end do Switch (Fase S1): rhemu.nro, feito com devkitA64 + libnx.
//
//   vídeo   : deko3d (video_deko.cpp), 1280×720 ou 1920×1080 na TV, vsync; o OpenGL ES fica de reserva (video_gl.cpp)
//   som     : audren (48 kHz, estéreo, fila de buffers de 512 amostras)
//   controle: HID, até 2 jogadores (Prompt 4, D-501): o 1 é o portátil ou o primeiro controle, o 2 é o segundo; vibração HD
//   log     : nxlink (quando aberto pelo nxlink) e sdmc:/switch/rhemu/log.txt
//   pastas  : sdmc:/switch/rhemu/{bios,cache} criadas vazias, além de jogos/snes, saves e estados
// Aberto pelo Álbum (applet), avisa e pede para abrir por um título ou pelo forwarder.
// A lógica do app (lista, jogo, pausa, FPS) é a mesma do PC: src/app/app.cpp.
#include <arpa/inet.h>  // struct in_addr do __nxlink_host
#include <switch.h>

#include <algorithm>
#include <cstdio>
#include <malloc.h>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "../app/app.hpp"
#include "../app/registro.hpp"
#include "../app/relatorio.hpp"
#include "rhemu/libretro_core.hpp"
#include "rhemu/util.hpp"
#include "som_audren.hpp"
#include "sysclk.hpp"
#include "video.hpp"

#ifndef RHEMU_VERSAO
#define RHEMU_VERSAO "0.4.4"
#endif

using namespace rhemu;
using namespace rhemu::app;

extern "C" char* fake_heap_start;   // do libnx: o heap do malloc
extern "C" char* fake_heap_end;
extern "C" char __start__[], __bss_end__[];   // do switch.ld: o rhemu.nro na memória (D-560)

namespace {

const char* const Raiz = "sdmc:/switch/rhemu";

// ======================================================================= plataforma
class PlataformaSwitch final : public Plataforma {
 public:
  std::unique_ptr<Video> video;
  AudioAudren som;
  PadState pad{};

  bool continuar() override { return appletMainLoop(); }
  // v0.4, Prompt 1 (D-232): com o NoSuspend o sistema não congela o app no HOME; quem para o jogo é ele (cuidar_foco).
  bool em_foco() override { return appletGetFocusState() == AppletFocusState_InFocus; }
  bool voltou_do_sono() override { return std::exchange(acordou, false); }
  // Data e hora locais do console (D-236): o newlib não conhece o fuso do Switch; o serviço de tempo sim.
  std::string data_hora() override {
    u64 t = 0;
    TimeCalendarTime c{};
    TimeCalendarAdditionalInfo info{};
    if (R_FAILED(timeGetCurrentTime(TimeType_LocalSystemClock, &t)) || R_FAILED(timeToCalendarTimeWithMyRule(t, &c, &info)))
      return Plataforma::data_hora();
    char b[32];
    std::snprintf(b, sizeof b, "%04u-%02u-%02u %02u:%02u", c.year, c.month, c.day, c.hour, c.minute);
    return b;
  }
  // Sem o foco: espera uma mensagem do sistema por até 50 ms, sem desenhar.
  void esperar_foco() override { eventWait(appletGetMessageEvent(), 50'000'000ull); }
  bool acordou = false;   // AppletMessage_Resume (pelo gancho do applet)

  // Prompt 4 (D-501 e D-502): o jogador 1 é o portátil ou o No1 (como antes); o 2 é o No2. Um Joy-Con sozinho, deitado, tem
  // os botões girados pela posição (joycon_lado=girar): ver teclas_hid.
  PadState pad2{};
  bool girar_joycon = true;
  enum Tipo { Inteiro, JoyEsq, JoyDir };
  static Tipo tipo(u32 estilo) {
    if (estilo & (HidNpadStyleTag_NpadFullKey | HidNpadStyleTag_NpadHandheld | HidNpadStyleTag_NpadJoyDual)) return Inteiro;
    return estilo & HidNpadStyleTag_NpadJoyLeft ? JoyEsq : estilo & HidNpadStyleTag_NpadJoyRight ? JoyDir : Inteiro;
  }
  uint32_t teclas_hid(u64 k, u32 estilo) const {
    uint32_t t = 0;
    auto m = [&](u64 hid, uint32_t tecla) {
      if (k & hid) t |= tecla;
    };
    const Tipo ti = girar_joycon ? tipo(estilo) : Inteiro;
    if (ti == JoyEsq) {   // deitado, o analógico à esquerda: ↓ é o A, ← o B, → o X e ↑ o Y; SL e SR, L e R; − é o Start, o analógico apertado, o Select
      m(HidNpadButton_Down, TA), m(HidNpadButton_Left, TB), m(HidNpadButton_Right, TX), m(HidNpadButton_Up, TY);
      m(HidNpadButton_LeftSL, TL), m(HidNpadButton_LeftSR, TR), m(HidNpadButton_Minus, TMais), m(HidNpadButton_StickL, TMenos);
      m(HidNpadButton_StickLUp, TCima), m(HidNpadButton_StickLDown, TBaixo), m(HidNpadButton_StickLLeft, TEsquerda), m(HidNpadButton_StickLRight, TDireita);
      return t;
    }
    if (ti == JoyDir) {   // deitado, o analógico à esquerda: X é o A, A o B, B o Y e Y o X; SL e SR, L e R; + é o Start, o analógico apertado, o Select
      m(HidNpadButton_X, TA), m(HidNpadButton_A, TB), m(HidNpadButton_B, TY), m(HidNpadButton_Y, TX);
      m(HidNpadButton_RightSL, TL), m(HidNpadButton_RightSR, TR), m(HidNpadButton_Plus, TMais), m(HidNpadButton_StickR, TMenos);
      m(HidNpadButton_StickRUp, TCima), m(HidNpadButton_StickRDown, TBaixo), m(HidNpadButton_StickRLeft, TEsquerda), m(HidNpadButton_StickRRight, TDireita);
      return t;
    }
    m(HidNpadButton_A, TA);
    m(HidNpadButton_B, TB);
    m(HidNpadButton_X, TX);
    m(HidNpadButton_Y, TY);
    m(HidNpadButton_L, TL);
    m(HidNpadButton_R, TR);
    m(HidNpadButton_ZL, TZL);
    m(HidNpadButton_ZR, TZR);
    m(HidNpadButton_Plus, TMais);
    m(HidNpadButton_Minus, TMenos);
    // Direcional e analógico esquerdo valem como direcional.
    m(HidNpadButton_Up | HidNpadButton_StickLUp, TCima);
    m(HidNpadButton_Down | HidNpadButton_StickLDown, TBaixo);
    m(HidNpadButton_Left | HidNpadButton_StickLLeft, TEsquerda);
    m(HidNpadButton_Right | HidNpadButton_StickLRight, TDireita);
    m(HidNpadButton_StickL, TL3);
    m(HidNpadButton_StickR, TR3);
    return t;
  }
  uint32_t cruz_hid(const PadState& pd) const {
    const u64 k = padGetButtons(&pd);
    // O Joy-Con deitado não tem direcional: o analógico dele vale também como o direcional (os quatro botões viraram A, B, X e Y).
    if (girar_joycon && tipo(padGetStyleSet(&pd)) != Inteiro) return teclas_hid(k, padGetStyleSet(&pd)) & (TCima | TBaixo | TEsquerda | TDireita);
    const auto t = [k](u64 b, uint32_t tecla) { return k & b ? tecla : 0u; };
    return t(HidNpadButton_Up, TCima) | t(HidNpadButton_Down, TBaixo) | t(HidNpadButton_Left, TEsquerda) | t(HidNpadButton_Right, TDireita);
  }
  void eixos_hid(const PadState& pd, int16_t (&e)[2][2]) const {
    for (int k = 0; k < 2; k++) {
      const HidAnalogStickState s = padGetStickPos(&pd, (unsigned)k);
      e[k][0] = (int16_t)std::clamp<s32>(s.x, -32767, 32767);
      e[k][1] = (int16_t)std::clamp<s32>(-s.y, -32767, 32767);  // no libnx o y cresce para cima
    }
    if (tipo(padGetStyleSet(&pd)) == JoyDir) std::swap(e[0], e[1]);   // o analógico do Joy-Con direito sozinho vale como o esquerdo
  }
  bool tem2() const { return padIsConnected(&pad2); }

  uint32_t teclas() override {
    padUpdate(&pad);
    padUpdate(&pad2);
    return teclas_hid(padGetButtons(&pad), padGetStyleSet(&pad));
  }
  unsigned controles() override { return tem2() ? 2 : 1; }
  uint32_t teclas_de(unsigned j) override { return j == 0 ? teclas_hid(padGetButtons(&pad), padGetStyleSet(&pad)) : j == 1 && tem2() ? teclas_hid(padGetButtons(&pad2), padGetStyleSet(&pad2)) : 0; }
  uint32_t cruz_de(unsigned j) override { return j == 0 ? cruz() : j == 1 && tem2() ? cruz_hid(pad2) : 0; }
  void analogicos_de(unsigned j, int16_t (&e)[2][2]) override {
    if (j == 1 && tem2()) return eixos_hid(pad2, e);
    if (j == 0) return analogicos(e);
    e[0][0] = e[0][1] = e[1][0] = e[1][1] = 0;
  }
  static const char* nome_estilo(u32 e) {
    if (e & HidNpadStyleTag_NpadHandheld) return "portátil";
    if (e & HidNpadStyleTag_NpadFullKey) return "Pro Controller";
    if (e & HidNpadStyleTag_NpadJoyDual) return "par de Joy-Con";
    if (e & HidNpadStyleTag_NpadJoyLeft) return "Joy-Con esquerdo deitado";
    if (e & HidNpadStyleTag_NpadJoyRight) return "Joy-Con direito deitado";
    return "nenhum";
  }
  std::string nome_controles() override {
    std::string t = std::string("Jogador 1: ") + nome_estilo(padGetStyleSet(&pad));
    if (tem2()) t += std::string("; Jogador 2: ") + nome_estilo(padGetStyleSet(&pad2));
    return t;
  }
  // O applet do sistema, com 1 a 2 jogadores: cada um pode pegar um Joy-Con deitado, o par ou o Pro Controller.
  bool trocar_controles() override {
    HidLaControllerSupportArg arg;
    hidLaCreateControllerSupportArg(&arg);
    arg.hdr.player_count_min = 1;
    arg.hdr.player_count_max = 2;
    arg.hdr.enable_take_over_connection = 1;
    arg.hdr.enable_left_justify = 1;
    arg.hdr.enable_permit_joy_dual = 1;
    arg.hdr.enable_single_mode = 0;
    HidLaControllerSupportResultInfo info{};
    const Result r = hidLaShowControllerSupport(&info, &arg);
    if (R_FAILED(r)) RLOG("Controles: o applet do sistema não abriu (0x%x).", r);
    padUpdate(&pad), padUpdate(&pad2);
    for (auto& v : vib_) v.estilo = 0;   // os aparelhos de vibração mudam com os controles
    RLOG("Controles: applet fechado, %d jogador(es); %s.", (int)info.player_count, nome_controles().c_str());
    return R_SUCCEEDED(r);
  }
  // Prompt 4 (D-503): vibração HD. O motor grande do console vai na faixa grave (160 Hz) e o pequeno na aguda (320 Hz), nos
  // dois lados do controle (um só no Joy-Con deitado).
  struct Vib {
    HidVibrationDeviceHandle h[2]{};
    int n = 0;
    u32 estilo = 0;
    HidNpadIdType id = HidNpadIdType_No1;
  } vib_[2];
  void vibrar(unsigned j, float forte, float fraco) override {
    if (j > 1) return;
    const HidNpadIdType id = j ? HidNpadIdType_No2 : padIsHandheld(&pad) ? HidNpadIdType_Handheld : HidNpadIdType_No1;
    const u32 estilo = hidGetNpadStyleSet(id);
    Vib& v = vib_[j];
    if (estilo != v.estilo || id != v.id) {
      v.estilo = estilo, v.id = id, v.n = 0;
      const u32 tags[] = {HidNpadStyleTag_NpadFullKey, HidNpadStyleTag_NpadHandheld, HidNpadStyleTag_NpadJoyDual, HidNpadStyleTag_NpadJoyLeft,
                          HidNpadStyleTag_NpadJoyRight};
      for (const u32 t : tags) {
        if (!(estilo & t)) continue;
        const int n = t == HidNpadStyleTag_NpadJoyLeft || t == HidNpadStyleTag_NpadJoyRight ? 1 : 2;
        if (R_SUCCEEDED(hidInitializeVibrationDevices(v.h, n, id, (HidNpadStyleTag)t))) v.n = n;
        break;
      }
    }
    if (!v.n) return;
    HidVibrationValue val[2];
    for (auto& x : val) x.amp_low = forte, x.freq_low = 160.0f, x.amp_high = fraco, x.freq_high = 320.0f;
    hidSendVibrationValues(v.h, val, v.n);
  }

  void analogicos(int16_t (&e)[2][2]) override { eixos_hid(pad, e); }
  bool toque(float& x, float& y) override {
    HidTouchScreenState t{};
    if (!hidGetTouchScreenStates(&t, 1) || t.count < 1) return false;
    x = (float)t.touches[0].x / 1280.0f, y = (float)t.touches[0].y / 720.0f;
    return true;
  }
  uint32_t cruz() override { return cruz_hid(pad); }

  void video_jogo(const Quadro& q) override { video->subir_jogo(q); }
  void definir_video(const OpcoesVideo& o) override { video->definir(opcoes_video_ = o); }
  bool tem_filtro(Filtro f) override { return !video || video->tem_filtro(f); }
  void tamanho_tela(unsigned& l, unsigned& a) override {
    if (video) video->tamanho(l, a);
  }
  void apresentar(bool com_jogo, const Tela& tela, bool tela_mudou) override {
    video->apresentar(com_jogo, tela, tela_mudou);
    if (video->parou()) return reabrir_video();
    if (quadros_ < kQuadrosDeProva && ++quadros_ == kQuadrosDeProva) provado();
  }
  // D-371: a placa falhou no meio: o deko3d abre de novo uma vez e, se falhar outra, o OpenGL. O jogo continua.
  void reabrir_video() {
    video.reset();
    if (!reaberto_) {
      reaberto_ = true;
      video = video_deko();
      if (video->iniciar()) {
        RLOG_JA("Vídeo: deko3d aberto de novo; o jogo continua.");
        return video->definir(opcoes_video_);
      }
    }
    RLOG_JA("Vídeo: passando para o OpenGL (sem o FSR).");
    video = video_gl();
    if (!video->iniciar()) RLOG_JA("ERRO: o OpenGL também não abriu.");
    video->definir(opcoes_video_);
  }
  // Escolhe e abre o vídeo (D-112): deko3d; OpenGL se o deko3d não abrir, se travou o app da última vez (o arquivo de prova
  // ficou para trás), com video=opengl no rhemu.ini ou com L e R apertados ao abrir.
  bool abrir_video(const ConfigApp& cfg) {
    prova_ = cfg.raiz + "/cache/video-deko3d.txt";
    padUpdate(&pad);
    const bool pedido = (padGetButtons(&pad) & (HidNpadButton_L | HidNpadButton_R)) == (HidNpadButton_L | HidNpadButton_R);
    std::vector<uint8_t> antes;
    std::string erro;
    const bool travou = existe(prova_) && ler_arquivo(prova_, antes, erro) && std::string(antes.begin(), antes.end()).rfind(cfg.versao + "\n", 0) == 0;
    if (cfg.video == "deko3d" || (cfg.video != "opengl" && !pedido && !travou)) {
      const std::string t = cfg.versao + "\nO vídeo em deko3d estava sendo aberto. Se este arquivo ficou aqui, ele travou e o RH-Emu passou para o\n"
                            "OpenGL. Apague este arquivo para tentar o deko3d de novo.\n";
      gravar_atomico(prova_, std::vector<uint8_t>(t.begin(), t.end()), erro);
      video = video_deko();
      if (video->iniciar()) return true;
      RLOG("Vídeo: o deko3d não abriu; usando o OpenGL (sem o FSR)");
      provado();
    } else {
      RLOG("Vídeo: OpenGL (%s)", cfg.video == "opengl" ? "video=opengl no rhemu.ini" : pedido ? "L e R apertados ao abrir" : "o deko3d travou da última vez; apague cache/video-deko3d.txt para tentar de novo");
      quadros_ = kQuadrosDeProva;   // não apaga o aviso
    }
    video = video_gl();
    return video->iniciar();
  }
  void fechar_video() {
    if (quadros_ < kQuadrosDeProva) provado();   // fechou normalmente antes da prova acabar
    video.reset();
  }
  void audio(const int16_t* a, size_t n) override { som.enviar(a, n); }
  double ocupacao_audio() override { return som.ocupacao(); }
  unsigned faltas_audio() override { return som.faltas(); }
  FilaSom::Medida medida_audio(bool zerar) override { return som.medida(zerar); }
  void gravar_som(size_t max) override { som.gravar(max); }
  std::vector<int16_t> som_gravado() override { return som.gravado(); }

  std::string modo() override {
    return appletGetOperationMode() == AppletOperationMode_Console ? "TV" : "portátil";
  }
  bool modo_applet() override {
    AppletType t = appletGetAppletType();
    return t != AppletType_Application && t != AppletType_SystemApplication;
  }
  Energia energia() override {
    Energia e;
    e.dock = appletGetOperationMode() == AppletOperationMode_Console;
    if (psm_ok) {
      PsmChargerType c = PsmChargerType_Unconnected;
      if (R_SUCCEEDED(psmGetChargerType(&c))) e.carregando = c != PsmChargerType_Unconnected;
      u32 pct = 0;
      if (R_SUCCEEDED(psmGetBatteryChargePercentage(&pct))) e.bateria = static_cast<int>(pct);
    }
    return e;
  }
  std::string clocks(const std::map<std::string, uint32_t>& mhz) override { return overclock.pedir(mhz); }
  // D-178: com o Horizon OC ou o sys-clk o app pede 1785 MHz por eles; sem os dois, o modo de impulso do sistema
  // (appletSetCpuBoostMode, 7.0.0+), que sobe a CPU para 1785 MHz e derruba a GPU para 76,8 MHz.
  bool clocks_servico() override { return overclock.ativo(); }
  std::string impulso_cpu(bool liga) override {
    if (liga == impulso_) return {};
    if (hosversionBefore(7, 0, 0)) return liga ? "CPU: o modo de impulso precisa do sistema 7.0.0 ou mais novo" : "";
    const Result rc = appletSetCpuBoostMode(liga ? ApmCpuBoostMode_FastLoad : ApmCpuBoostMode_Normal);
    char b[160];
    if (R_FAILED(rc)) {
      std::snprintf(b, sizeof b, "CPU: o modo de impulso do sistema não %s (0x%x)", liga ? "ligou" : "desligou", rc);
      return b;
    }
    impulso_ = liga;
    return liga ? "CPU: modo de impulso do sistema ligado (1785 MHz; a GPU cai para 76,8 MHz)"
                : "CPU: modo de impulso do sistema desligado (clock normal)";
  }
  uint32_t cpu_mhz() override {
    u32 hz = 0;
    if (hosversionAtLeast(8, 0, 0)) {
      if (!clkrst_tentado_) {
        clkrst_tentado_ = true;
        clkrst_ok_ = R_SUCCEEDED(clkrstInitialize()) &&
                     R_SUCCEEDED(clkrstOpenSession(&sessao_cpu_, PcvModuleId_CpuBus, 3));
      }
      if (clkrst_ok_ && R_FAILED(clkrstGetClockRate(&sessao_cpu_, &hz))) hz = 0;
    } else {
      if (!clkrst_tentado_) clkrst_tentado_ = true, clkrst_ok_ = R_SUCCEEDED(pcvInitialize());
      if (clkrst_ok_ && R_FAILED(pcvGetClockRate(PcvModule_CpuBus, &hz))) hz = 0;
    }
    return hz / 1000000;
  }
  void fechar_clocks() {
    impulso_cpu(false);
    if (clkrst_ok_) {
      if (hosversionAtLeast(8, 0, 0)) clkrstCloseSession(&sessao_cpu_), clkrstExit();
      else pcvExit();
    }
    clkrst_ok_ = false;
    overclock.fechar();
  }
  // S7: a rede do sistema abre uma vez só, quando a nuvem ou as conquistas pedem.
  std::unique_ptr<rede::Http> criar_http(const std::string& agente) override { return abrir_rede() ? rede::criar_http(agente) : nullptr; }
  bool abrir_rede() {
    if (!rede_ok_ && !rede_tentada_) {   // uma vez só: o IP do celular pergunta a cada segundo
      rede_tentada_ = true;
      const Result rc = socketInitializeDefault();
      rede_ok_ = R_SUCCEEDED(rc) || rc == MAKERESULT(Module_Libnx, LibnxError_AlreadyInitialized);
      rede_nossa_ = R_SUCCEEDED(rc);
      if (!rede_ok_) RLOG("Aviso: a rede do sistema não abriu (0x%x)", rc);
    }
    return rede_ok_;
  }
  void fechar_rede() { if (rede_nossa_) socketExit(); }
  std::string sistema() override {
    const u32 v = hosversionGet();
    char b[48];
    std::snprintf(b, sizeof b, "Nintendo Switch %u.%u.%u", HOSVER_MAJOR(v), HOSVER_MINOR(v), HOSVER_MICRO(v));
    return b;
  }
  // Prompt R (D-645): no swkbd o título (header) e o subtexto só aparecem no teclado de uma linha (SwkbdTextDrawType_Line),
  // que só vale com o máximo de 1 a 32 letras (swkbd.h da libnx); a guia aparece com a caixa vazia em qualquer modo. Com o
  // máximo acima de 32 (a senha do site vai até 128), fica o modo caixa, sem cortar, e a guia diz o que digitar.
  bool teclado(const std::string& titulo, bool senha, std::string& texto, const std::string& subtexto, const std::string& guia, int maximo) override {
    SwkbdConfig k;
    if (R_FAILED(swkbdCreate(&k, 0))) return false;
    if (senha) swkbdConfigMakePresetPassword(&k);
    else swkbdConfigMakePresetDefault(&k);
    if (maximo > 0) swkbdConfigSetStringLenMax(&k, static_cast<u32>(maximo));
    if (maximo > 0 && maximo <= 32) swkbdConfigSetTextDrawType(&k, SwkbdTextDrawType_Line);
    swkbdConfigSetHeaderText(&k, titulo.c_str());
    if (!subtexto.empty()) swkbdConfigSetSubText(&k, subtexto.c_str());
    if (!guia.empty()) swkbdConfigSetGuideText(&k, guia.c_str());
    if (!texto.empty()) swkbdConfigSetInitialText(&k, texto.c_str());
    char b[512] = {};
    const bool ok = R_SUCCEEDED(swkbdShow(&k, b, sizeof b));
    swkbdClose(&k);
    if (ok) texto = b;
    std::memset(b, 0, sizeof b);
    return ok;
  }
  // Prompt R (D-651): o endereço do console na rede local, pelo nifm (aberto na primeira vez). "" = sem Wi-Fi.
  std::string ip_local() override {
    if (!nifm_tentado_) nifm_tentado_ = true, nifm_ok_ = R_SUCCEEDED(nifmInitialize(NifmServiceType_User));
    if (!nifm_ok_) return {};
    NifmInternetConnectionType tipo;
    NifmInternetConnectionStatus estado;
    u32 sinal = 0, ip = 0;
    if (R_FAILED(nifmGetInternetConnectionStatus(&tipo, &sinal, &estado)) || R_FAILED(nifmGetCurrentIpAddress(&ip)) || !ip) return {};
    if (!abrir_rede()) return {};   // o servidor do celular usa os sockets da rede do sistema
    char b[20];
    std::snprintf(b, sizeof b, "%u.%u.%u.%u", ip & 0xFF, (ip >> 8) & 0xFF, (ip >> 16) & 0xFF, (ip >> 24) & 0xFF);   // vem na ordem da rede
    return b;
  }
  void fechar_nifm() { if (nifm_ok_) nifmExit(); nifm_ok_ = false; }

 private:
  static constexpr int kQuadrosDeProva = 30;
  bool rede_ok_ = false, rede_nossa_ = false, nifm_tentado_ = false, nifm_ok_ = false, rede_tentada_ = false;
  bool impulso_ = false, clkrst_tentado_ = false, clkrst_ok_ = false;
  ClkrstSession sessao_cpu_{};
  std::string prova_;
  bool reaberto_ = false;
  OpcoesVideo opcoes_video_;
  int quadros_ = 0;
  void provado() { quadros_ = kQuadrosDeProva, std::remove(prova_.c_str()); }

 public:
  bool psm_ok = false;
  ServicoClkLibnx servico_clk;
  Clocks overclock{servico_clk};
  // D-234: o que sobra do heap (o libnx pega a memória toda do processo no começo; o malloc reparte dali).
  uint64_t memoria_livre() override {
    const struct mallinfo m = mallinfo();
    const uint64_t heap = static_cast<uint64_t>(fake_heap_end - fake_heap_start);
    const uint64_t usado = static_cast<uint64_t>(m.arena) - static_cast<uint64_t>(m.fordblks);
    return heap > usado ? heap - usado : 0;
  }
  uint64_t espaco_livre(const std::string&) override {
    s64 n = 0;
    FsFileSystem* sd = fsdevGetDeviceFileSystem("sdmc");
    return sd && R_SUCCEEDED(fsFsGetFreeSpace(sd, "/", &n)) && n > 0 ? static_cast<uint64_t>(n) : 0;
  }
  std::string memoria() override {
    u64 total = 0, usada = 0;
    svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    svcGetInfo(&usada, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    char b[96];
    std::snprintf(b, sizeof b, "%llu MB (em uso %llu MB)", static_cast<unsigned long long>(total >> 20),
                  static_cast<unsigned long long>(usada >> 20));
    return b;
  }
};

}  // namespace

// v0.4, Prompt 1 (D-231): a thread de socorro do clock. O tratador de exceção não fala com o Horizon OC direto (se o
// serviço não responder, o app ficaria preso e o sistema não fecharia): acorda esta thread, criada na abertura, e espera
// no máximo 500 ms. Ela devolve só o que é nosso (Clocks::devolver_ja) e apaga a marca.
namespace {
UEvent g_socorro, g_socorro_feito;
Thread g_thread_socorro;
bool g_socorro_ok = false, g_socorro_sair = false;
Clocks* g_clocks = nullptr;

void socorro(void*) {
  if (R_FAILED(waitSingle(waiterForUEvent(&g_socorro), UINT64_MAX)) || g_socorro_sair) return;
  if (g_clocks) g_clocks->devolver_ja();
  ueventSignal(&g_socorro_feito);
}
void abrir_socorro(Clocks& c) {
  g_clocks = &c;
  ueventCreate(&g_socorro, false);
  ueventCreate(&g_socorro_feito, false);
  g_socorro_ok = R_SUCCEEDED(threadCreate(&g_thread_socorro, socorro, nullptr, nullptr, 0x4000, 0x2C, -2)) &&
                 R_SUCCEEDED(threadStart(&g_thread_socorro));
  if (!g_socorro_ok) RLOG("Aviso: a thread de socorro do clock não abriu; se o app travar, reinicie o console para a CPU voltar ao normal");
}
void fechar_socorro() {
  if (!g_socorro_ok) return;
  g_socorro_sair = true;
  ueventSignal(&g_socorro);
  threadWaitForExit(&g_thread_socorro);
  threadClose(&g_thread_socorro);
  g_socorro_ok = false;
  g_clocks = nullptr;
}

// D-230 e D-232: o gancho das mensagens do sistema (chamado dentro do appletMainLoop, na thread do app).
AppletHookCookie g_gancho;
void gancho(AppletHookType tipo, void* p) {
  if (tipo == AppletHookType_OnResume) static_cast<PlataformaSwitch*>(p)->acordou = true;
}
}  // namespace

// D-231: o clock volta antes de o sistema fechar o app, sem esperar mais de 500 ms.
namespace {
void devolver_clock() {
  if (!g_socorro_ok) return;
  ueventSignal(&g_socorro);
  const bool ok = R_SUCCEEDED(waitSingle(waiterForUEvent(&g_socorro_feito), 500'000'000ull));
  registro().escrever_no_fim("%s", ok ? "Clock devolvido antes de fechar." : "O serviço do clock não respondeu em 500 ms: reinicie o console se a CPU ficar alta.");
}
// D-371: uma exceção do C++ que ninguém pegou (falta de memória, por exemplo) também deixa o motivo no log.
[[noreturn]] void sem_volta() {
  std::string o = "sem exceção";
  if (const std::exception_ptr e = std::current_exception()) {
    try { std::rethrow_exception(e); } catch (const std::bad_alloc&) { o = "a memória acabou"; } catch (const std::exception& x) { o = x.what(); } catch (...) { o = "exceção desconhecida"; }
  }
  RLOG_JA("ERRO: o app parou (%s)", o.c_str());
  devolver_clock();
  std::abort();
}
}  // namespace

// D-182 e D-560: se o app travar (uma exceção da CPU), o log conta onde antes de o sistema fechar o app: PC, LR e a pilha,
// como deslocamento dentro do rhemu.nro (addr2line no rhemu.elf da mesma versão). Código traduzido aparece como endereço puro.
// A pilha própria do tratador (64 KB) está em excecao_pilha.c.
namespace {
void onde_no_nro(char (&b)[48], u64 a) {
  const u64 ini = reinterpret_cast<u64>(__start__), fim = reinterpret_cast<u64>(__bss_end__);
  if (a >= ini && a < fim) std::snprintf(b, sizeof b, "rhemu.nro + 0x%llx", static_cast<unsigned long long>(a - ini));
  else std::snprintf(b, sizeof b, "0x%llx", static_cast<unsigned long long>(a));
}
bool da_para_ler(u64 a) {
  MemoryInfo mi;
  u32 pi;
  return !(a & 7) && R_SUCCEEDED(svcQueryMemory(&mi, &pi, a)) && (mi.perm & Perm_R) && a + 16 <= mi.addr + mi.size;
}
void pilha_no_log(u64 fp) {
  char b[48];
  for (int k = 0; k < 10 && da_para_ler(fp); k++) {
    const u64* q = reinterpret_cast<const u64*>(fp);
    onde_no_nro(b, q[1]);
    registro().escrever_no_fim("  pilha %d: %s", k, b);
    if (q[0] <= fp) break;
    fp = q[0];
  }
}
const char* motivo_da_excecao(u32 d) {
  switch (d) {
    case ThreadExceptionDesc_InstructionAbort: return "pulou para um endereço sem código";
    case ThreadExceptionDesc_MisalignedPC: return "PC desalinhado";
    case ThreadExceptionDesc_MisalignedSP: return "SP desalinhado";
    case ThreadExceptionDesc_SError: return "erro da memória";
    case ThreadExceptionDesc_BadSVC: return "chamada do sistema que não existe";
    case ThreadExceptionDesc_Trap: return "instrução que não existe";
    case ThreadExceptionDesc_Other: return "acesso a um endereço que não existe";
    default: return "outra";
  }
}
}  // namespace
extern "C" {
// Um erro sem volta dentro da libnx acaba em svcBreak, que não passa pelo tratador de exceção: também deixa o lugar no log.
void diagAbortWithResult(Result res) {
  static bool dentro = false;
  if (!dentro) {
    dentro = true;
    char b[48];
    onde_no_nro(b, reinterpret_cast<u64>(__builtin_return_address(0)));
    registro().escrever_no_fim("ERRO: a libnx parou o app (resultado 0x%x, em %s)", res, b);
    pilha_no_log(reinterpret_cast<u64>(__builtin_frame_address(0)));
    devolver_clock();
  }
  svcBreak(BreakReason_Panic, reinterpret_cast<uintptr_t>(&res), sizeof(res));
  for (;;) svcSleepThread(1'000'000'000);
}
void __libnx_exception_handler(ThreadExceptionDump* ctx) {
  static bool dentro = false;
  if (!dentro) {
    dentro = true;
    Registro& r = registro();
    char pc[48], lr[48];
    onde_no_nro(pc, ctx->pc.x), onde_no_nro(lr, ctx->lr.x);
    r.escrever_no_fim("ERRO: o app travou (exceção 0x%x: %s; PC %s, LR %s, endereço 0x%llx)", ctx->error_desc, motivo_da_excecao(ctx->error_desc), pc, lr,
                      static_cast<unsigned long long>(ctx->far.x));
    pilha_no_log(ctx->fp.x);
    devolver_clock();
  }
  svcReturnFromException(0xF801);  // não tratada: o sistema fecha o app como antes
}
}

int main(int argc, char** argv) {
  // nxlink: só quando o app foi mandado pelo "nxlink -s"; aí a saída padrão vai para o PC.
  bool nxlink = false;
  if (__nxlink_host.s_addr != 0 && R_SUCCEEDED(socketInitializeDefault())) {
    nxlink = nxlinkStdio() >= 0;
  }

  bool pastas_ok = preparar_pastas(Raiz);
  registro().abrir(std::string(Raiz) + "/log.txt");
  RLOG("RH-Emu %s para Switch (libnx), nxlink %s", RHEMU_VERSAO, nxlink ? "ligado" : "desligado");
  if (!pastas_ok) RLOG("ERRO: não consegui criar as pastas em %s", Raiz);
  // D-560: por que o app fechou da última vez, e onde o rhemu.nro está desta (os endereços mudam a cada abertura).
  {
    for (const auto& l : relatorio::contar(std::string(Raiz) + "/log-anterior.txt", "sdmc:/atmosphere/crash_reports")) RLOG("%s", l.c_str());
    relatorio::Modulo m;
    m.ini = reinterpret_cast<uint64_t>(__start__), m.fim = reinterpret_cast<uint64_t>(__bss_end__);
    svcGetInfo(&m.programa, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0);
    u64 hora = 0;
    if (R_SUCCEEDED(timeGetCurrentTime(TimeType_LocalSystemClock, &hora))) m.hora = static_cast<int64_t>(hora);
    RLOG("%s", relatorio::linha_do_modulo(m).c_str());
  }
  definir_registro([](int nivel, const std::string& t) {
    if (nivel == kRegistroJa) RLOG_JA("[núcleo] %s", t.c_str());
    else RLOG("[núcleo] %s", t.c_str());
  });
  std::set_terminate(sem_volta);

  ConfigApp cfg;
  cfg.raiz = Raiz;
  cfg.versao = RHEMU_VERSAO;
  // Primeiro o sdmc:/switch/rhemu/rhemu.ini (criado com os padrões se não existir); depois, só como extra,
  // os argumentos (pelo nxlink): [jogo] [--segundos N] [--comparar] [--cpu tradutor|ir|interpretador].
  for (const auto& l : ler_ini(Raiz, cfg)) RLOG("%s", l.c_str());
  // Prompt U (D-605): --nuvem [--voltar rhsetup|rhlauncher], do RH Setup e do RH Launcher.
  {
    std::vector<std::string> args;
    for (int i = 1; i < argc; i++) args.emplace_back(argv[i] ? argv[i] : "");
    for (const auto& l : ler_argumentos(args, cfg)) RLOG("%s", l.c_str());
  }
  if (!cfg.jogo_inicial.empty() && cfg.jogo_inicial.find(':') == std::string::npos) {
    // Só o nome do arquivo: procura em jogos/<sistema> (pela extensão).
    std::string sis = sistema_do_arquivo(cfg.jogo_inicial);
    cfg.jogo_inicial = std::string(Raiz) + "/jogos/" + (sis.empty() ? "snes" : sis) + "/" + cfg.jogo_inicial;
  }

  PlataformaSwitch p;
  // D-230: com o appletLockExit, o HOME > Fechar vira um pedido de saída (continuar() = false) e o sistema espera o app
  // fechar o jogo pelo caminho normal; o appletUnlockExit vem no fim. D-232: no NoSuspend o app não congela no HOME (ele
  // mesmo para o jogo, grava o save e devolve o clock); o gancho avisa a volta do sono.
  if (const Result r = appletLockExit(); R_FAILED(r)) RLOG("Aviso: appletLockExit (0x%x): fechar pelo HOME não salva", r);
  if (appletGetAppletType() == AppletType_Application) {
    if (const Result r = appletSetFocusHandlingMode(AppletFocusHandlingMode_NoSuspend); R_FAILED(r))
      RLOG("Aviso: appletSetFocusHandlingMode (0x%x): sem o foco o sistema congela o app", r);
  }
  appletHook(&g_gancho, gancho, &p);
  // D-231: a CPU que ficou forçada de uma vez anterior (fechada à força) volta ao normal já na abertura.
  p.overclock.marcar_em(std::string(Raiz) + "/cache/clock-forcado.txt");
  if (const std::string t = p.overclock.desfazer_anterior(); !t.empty()) RLOG("%s", t.c_str());
  abrir_socorro(p.overclock);
  // Energia (S3b): o Pré-converter e o Otimizar olham o dock e o carregador. Sem o psm, só o dock conta.
  p.psm_ok = R_SUCCEEDED(psmInitialize());
  if (!p.psm_ok) RLOG("Aviso: psm (bateria e carregador) não abriu; o Pré-converter só vê o dock");
  // Prompt 4 (D-501): até 2 controles, nunca mais; o Joy-Con sozinho fica deitado.
  padConfigureInput(2, HidNpadStyleSet_NpadStandard);
  if (const Result r = hidSetNpadJoyHoldType(HidNpadJoyHoldType_Horizontal); R_FAILED(r)) RLOG("Aviso: hidSetNpadJoyHoldType (0x%x)", r);
  hidInitializeTouchScreen();   // a tela de baixo do Nintendo DS
  padInitializeDefault(&p.pad);
  padInitialize(&p.pad2, HidNpadIdType_No2);
  p.girar_joycon = cfg.joycon_lado != "como_vem";
  int rc = 1;
  if (p.abrir_video(cfg)) {
    p.som.iniciar();  // sem som o app segue (o log diz por quê)
    rc = rodar_app(p, cfg);
    p.som.encerrar();
  } else {
    RLOG("ERRO: o vídeo não abriu; saindo.");
  }
  p.fechar_clocks();  // devolve os clocks (e apaga a marca) e desliga o impulso ao sair
  fechar_socorro();
  p.fechar_video();
  if (p.psm_ok) psmExit();
  appletUnhook(&g_gancho);
  // Prompt U (D-606): aberto com --nuvem, o hbloader volta para quem chamou (o RH Setup no passo da nuvem, ou o RH Launcher).
  // Prompt R (D-653): o mesmo com --conquistas (o RH Setup volta com --voltou-das-conquistas).
  if (cfg.so_nuvem || cfg.so_conquistas) {
    const Volta v = cfg.so_nuvem ? volta_da_nuvem(cfg.voltar, "sdmc:") : volta_das_conquistas(cfg.voltar, "sdmc:");
    if (!envHasNextLoad()) RLOG("Aviso: sem o hbloader para voltar (envHasNextLoad); o sistema decide o que abre.");
    else if (const Result r = envSetNextLoad(v.nro.c_str(), v.argv.c_str()); R_FAILED(r)) RLOG("Aviso: envSetNextLoad (0x%x) para %s", r, v.nro.c_str());
    else RLOG("Volta para %s.", v.argv.c_str());
  }
  RLOG("Saindo (rc %d).", rc);
  registro().fechar();
  p.fechar_nifm();
  p.fechar_rede();
  if (nxlink) socketExit();
  appletUnlockExit();   // D-230: só depois de tudo gravado
  return rc;
}
