// RH-Emu — front-end do Switch (Fase S1): rhemu.nro, feito com devkitA64 + libnx.
//
//   vídeo   : deko3d (video_deko.cpp), 1280×720 ou 1920×1080 na TV, vsync; o OpenGL ES fica de reserva (video_gl.cpp)
//   som     : audren (48 kHz, estéreo, fila de buffers de 512 amostras)
//   controle: HID (pad padrão: modo portátil ou o primeiro controle)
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
#include "../app/fila_som.hpp"
#include "../app/registro.hpp"
#include "rhemu/libretro_core.hpp"
#include "rhemu/util.hpp"
#include "sysclk.hpp"
#include "video.hpp"

#ifndef RHEMU_VERSAO
#define RHEMU_VERSAO "0.3.0"
#endif

using namespace rhemu;
using namespace rhemu::app;

extern "C" char* fake_heap_start;   // do libnx: o heap do malloc
extern "C" char* fake_heap_end;

namespace {

const char* const Raiz = "sdmc:/switch/rhemu";

// ======================================================================= som (audren)
class AudioAudren {
 public:
  static constexpr int NumBuffers = 10;
  static constexpr int AmostrasPorBuffer = 512;  // 10,7 ms a 48 kHz

  bool iniciar() {
    static const AudioRendererConfig cfg = {
        .output_rate = AudioRendererOutputRate_48kHz,
        .num_voices = 4,
        .num_effects = 0,
        .num_sinks = 1,
        .num_mix_objs = 1,
        .num_mix_buffers = 2,
    };
    Result rc = audrenInitialize(&cfg);
    if (R_FAILED(rc)) return falha("audrenInitialize", rc);
    ren_ = true;
    rc = audrvCreate(&drv_, &cfg, 2);
    if (R_FAILED(rc)) return falha("audrvCreate", rc);
    drv_ok_ = true;
    tam_ = (NumBuffers * AmostrasPorBuffer * 2 * sizeof(int16_t) + (AUDREN_MEMPOOL_ALIGNMENT - 1)) &
           ~static_cast<size_t>(AUDREN_MEMPOOL_ALIGNMENT - 1);
    mem_ = static_cast<int16_t*>(aligned_alloc(AUDREN_MEMPOOL_ALIGNMENT, tam_));
    if (!mem_) return falha("memória do som", 0);
    std::memset(mem_, 0, tam_);
    armDCacheFlush(mem_, tam_);
    int pool = audrvMemPoolAdd(&drv_, mem_, tam_);
    audrvMemPoolAttach(&drv_, pool);
    static const u8 canais[] = {0, 1};
    audrvDeviceSinkAdd(&drv_, AUDREN_DEFAULT_DEVICE_NAME, 2, canais);
    rc = audrvUpdate(&drv_);
    if (R_FAILED(rc)) return falha("audrvUpdate", rc);
    rc = audrenStartAudioRenderer();
    if (R_FAILED(rc)) return falha("audrenStartAudioRenderer", rc);
    audrvVoiceInit(&drv_, 0, 2, PcmFormat_Int16, 48000);
    audrvVoiceSetDestinationMix(&drv_, 0, AUDREN_FINAL_MIX_ID);
    audrvVoiceSetMixFactor(&drv_, 0, 1.0f, 0, 0);
    audrvVoiceSetMixFactor(&drv_, 0, 0.0f, 0, 1);
    audrvVoiceSetMixFactor(&drv_, 0, 0.0f, 1, 0);
    audrvVoiceSetMixFactor(&drv_, 0, 1.0f, 1, 1);
    audrvVoiceStart(&drv_, 0);
    for (int i = 0; i < NumBuffers; i++) {
      wb_[i] = {};
      wb_[i].data_raw = mem_;
      wb_[i].size = tam_;
      wb_[i].start_sample_offset = i * AmostrasPorBuffer;
      wb_[i].end_sample_offset = (i + 1) * AmostrasPorBuffer;
    }
    ok_ = true;
    RLOG("Som: audren 48 kHz, %d buffers de %d amostras", NumBuffers, AmostrasPorBuffer);
    return true;
  }

  void encerrar() {
    if (drv_ok_) {
      audrvVoiceStop(&drv_, 0);
      audrvClose(&drv_);
    }
    if (ren_) audrenExit();
    std::free(mem_);
    mem_ = nullptr;
    ok_ = drv_ok_ = ren_ = false;
  }

  // D-179: a fila (src/app/fila_som.hpp) tira só o excesso quando enche e desce até zero quando o jogo atrasa.
  void enviar(const int16_t* a, size_t n) {
    if (!ok_) return;
    fila_som_.entrar(a, n);
    fila_som_.descarregar(
        [this] {
          for (int i = 0; i < NumBuffers; i++)
            if (wb_[i].state == AudioDriverWaveBufState_Free || wb_[i].state == AudioDriverWaveBufState_Done) return i;
          return -1;
        },
        [this](int i, const int16_t* dados) {
          int16_t* dst = mem_ + i * AmostrasPorBuffer * 2;
          std::memcpy(dst, dados, AmostrasPorBuffer * 2 * sizeof(int16_t));
          armDCacheFlush(dst, AmostrasPorBuffer * 2 * sizeof(int16_t));
          audrvVoiceAddWaveBuf(&drv_, 0, &wb_[i]);
        },
        [this] { return fila(); });
    int na_fila = fila();
    if (na_fila == 0 && tinha_fila_ && !fila_som_.em_silencio()) faltas_++;  // a seca sem a descida
    tinha_fila_ = na_fila > 0;
    if (!audrvVoiceIsPlaying(&drv_, 0)) audrvVoiceStart(&drv_, 0);
    audrvUpdate(&drv_);
  }

  double ocupacao() const { return ok_ ? fila_som_.ocupacao(fila()) : 0.5; }
  // Faltas: a fila esvaziou ou o som desceu até zero porque o jogo atrasou.
  unsigned faltas() const { return faltas_ + fila_som_.silencios(); }

 private:
  AudioDriver drv_{};
  AudioDriverWaveBuf wb_[NumBuffers]{};
  int16_t* mem_ = nullptr;
  size_t tam_ = 0;
  bool ok_ = false, drv_ok_ = false, ren_ = false, tinha_fila_ = false;
  unsigned faltas_ = 0;
  FilaSom fila_som_{AmostrasPorBuffer, NumBuffers};

  int fila() const {
    int n = 0;
    for (const auto& w : wb_)
      if (w.state == AudioDriverWaveBufState_Queued || w.state == AudioDriverWaveBufState_Playing ||
          w.state == AudioDriverWaveBufState_Waiting)
        n++;
    return n;
  }
  bool falha(const char* o_que, Result rc) {
    RLOG("ERRO no som: %s (0x%x); o app segue sem som", o_que, rc);
    return false;
  }
};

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

  uint32_t teclas() override {
    padUpdate(&pad);
    u64 k = padGetButtons(&pad);
    uint32_t t = 0;
    auto m = [&](u64 hid, uint32_t tecla) {
      if (k & hid) t |= tecla;
    };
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

  void analogicos(int16_t (&e)[2][2]) override {
    for (int k = 0; k < 2; k++) {
      const HidAnalogStickState s = padGetStickPos(&pad, (unsigned)k);
      e[k][0] = (int16_t)std::clamp<s32>(s.x, -32767, 32767);
      e[k][1] = (int16_t)std::clamp<s32>(-s.y, -32767, 32767);  // no libnx o y cresce para cima
    }
  }
  bool toque(float& x, float& y) override {
    HidTouchScreenState t{};
    if (!hidGetTouchScreenStates(&t, 1) || t.count < 1) return false;
    x = (float)t.touches[0].x / 1280.0f, y = (float)t.touches[0].y / 720.0f;
    return true;
  }
  uint32_t cruz() override {
    const u64 k = padGetButtons(&pad);
    const auto t = [k](u64 b, uint32_t tecla) { return k & b ? tecla : 0u; };
    return t(HidNpadButton_Up, TCima) | t(HidNpadButton_Down, TBaixo) | t(HidNpadButton_Left, TEsquerda) | t(HidNpadButton_Right, TDireita);
  }

  void video_jogo(const Quadro& q) override { video->subir_jogo(q); }
  void definir_video(const OpcoesVideo& o) override { video->definir(opcoes_video_ = o); }
  bool tem_filtro(Filtro f) override { return !video || video->tem_filtro(f); }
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
  std::unique_ptr<rede::Http> criar_http(const std::string& agente) override {
    if (!rede_ok_) {
      const Result rc = socketInitializeDefault();
      rede_ok_ = R_SUCCEEDED(rc) || rc == MAKERESULT(Module_Libnx, LibnxError_AlreadyInitialized);
      rede_nossa_ = R_SUCCEEDED(rc);
      if (!rede_ok_) RLOG("Aviso: a rede do sistema não abriu (0x%x)", rc);
    }
    return rede_ok_ ? rede::criar_http(agente) : nullptr;
  }
  void fechar_rede() { if (rede_nossa_) socketExit(); }
  std::string sistema() override {
    const u32 v = hosversionGet();
    char b[48];
    std::snprintf(b, sizeof b, "Nintendo Switch %u.%u.%u", HOSVER_MAJOR(v), HOSVER_MINOR(v), HOSVER_MICRO(v));
    return b;
  }
  bool teclado(const std::string& titulo, bool senha, std::string& texto) override {
    SwkbdConfig k;
    if (R_FAILED(swkbdCreate(&k, 0))) return false;
    if (senha) swkbdConfigMakePresetPassword(&k);
    else swkbdConfigMakePresetDefault(&k);
    swkbdConfigSetHeaderText(&k, titulo.c_str());
    if (!texto.empty()) swkbdConfigSetInitialText(&k, texto.c_str());
    char b[256] = {};
    const bool ok = R_SUCCEEDED(swkbdShow(&k, b, sizeof b));
    swkbdClose(&k);
    if (ok) texto = b;
    std::memset(b, 0, sizeof b);
    return ok;
  }

 private:
  static constexpr int kQuadrosDeProva = 30;
  bool rede_ok_ = false, rede_nossa_ = false;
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
  RLOG(ok ? "Clock devolvido antes de fechar." : "O serviço do clock não respondeu em 500 ms: reinicie o console se a CPU ficar alta.");
}
// D-371: uma exceção do C++ que ninguém pegou (falta de memória, por exemplo) também deixa o motivo no log.
[[noreturn]] void sem_volta() {
  std::string o = "sem exceção";
  if (const std::exception_ptr e = std::current_exception()) {
    try { std::rethrow_exception(e); } catch (const std::bad_alloc&) { o = "a memória acabou"; } catch (const std::exception& x) { o = x.what(); } catch (...) { o = "exceção desconhecida"; }
  }
  RLOG_JA("ERRO: o app parou (%s)", o.c_str());
  devolver_clock();
  registro().descarregar();
  std::abort();
}
}  // namespace

// D-182: se o app travar (uma exceção da CPU), o log vai para o cartão antes de o sistema fechar o app.
// A pilha própria (64 KB) está em excecao_pilha.c.
extern "C" {
void __libnx_exception_handler(ThreadExceptionDump* ctx) {
  static bool dentro = false;
  if (!dentro) {
    dentro = true;
    RLOG("ERRO: o app travou (exceção 0x%x, pc 0x%llx, endereço 0x%llx)", ctx->error_desc,
         static_cast<unsigned long long>(ctx->pc.x), static_cast<unsigned long long>(ctx->far.x));
    devolver_clock();
    registro().descarregar();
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
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    if (a == "--segundos" && i + 1 < argc)
      cfg.segundos = std::atof(argv[++i]);
    else if (a == "--comparar")
      cfg.comparar = true;
    else if (a == "--cpu" && i + 1 < argc)
      cfg.cpu = argv[++i];
    else if (!a.empty() && a[0] != '-')
      cfg.jogo_inicial = a;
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
  padConfigureInput(1, HidNpadStyleSet_NpadStandard);
  hidInitializeTouchScreen();   // a tela de baixo do Nintendo DS
  padInitializeDefault(&p.pad);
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
  RLOG("Saindo (rc %d).", rc);
  registro().fechar();
  p.fechar_rede();
  if (nxlink) socketExit();
  appletUnlockExit();   // D-230: só depois de tudo gravado
  return rc;
}
