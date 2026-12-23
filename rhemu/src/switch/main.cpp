// RH-Emu — front-end do Switch (Fase S1): rhemu.nro, feito com devkitA64 + libnx.
//
//   vídeo   : OpenGL ES 2 pelo switch-mesa (EGL na janela padrão, 1280×720, vsync)
//   som     : audren (48 kHz, estéreo, fila de buffers de 512 amostras)
//   controle: HID (pad padrão: modo portátil ou o primeiro controle)
//   log     : nxlink (quando aberto pelo nxlink) e sdmc:/switch/rhemu/log.txt
//   pastas  : sdmc:/switch/rhemu/{bios,cache} criadas vazias, além de jogos/snes, saves e estados
// Aberto pelo Álbum (applet), avisa e pede para abrir por um título ou pelo forwarder.
// A lógica do app (lista, jogo, pausa, FPS) é a mesma do PC: src/app/app.cpp.
#include <arpa/inet.h>  // struct in_addr do __nxlink_host
#include <switch.h>

#include <EGL/egl.h>
#include <GLES2/gl2.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../app/app.hpp"
#include "../app/registro.hpp"
#include "rhemu/libretro_core.hpp"
#include "sysclk.hpp"

#ifndef RHEMU_VERSAO
#define RHEMU_VERSAO "0.2.0"
#endif

using namespace rhemu;
using namespace rhemu::app;

namespace {

const char* const Raiz = "sdmc:/switch/rhemu";

// ======================================================================= vídeo (EGL + GLES2)
class VideoGL {
 public:
  bool iniciar() {
    disp_ = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!disp_ || !eglInitialize(disp_, nullptr, nullptr)) return falha("eglInitialize");
    if (!eglBindAPI(EGL_OPENGL_ES_API)) return falha("eglBindAPI");
    const EGLint atrib[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
                            EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
    EGLConfig cfg;
    EGLint n = 0;
    if (!eglChooseConfig(disp_, atrib, &cfg, 1, &n) || n == 0) return falha("eglChooseConfig");
    surf_ = eglCreateWindowSurface(disp_, cfg, nwindowGetDefault(), nullptr);
    if (!surf_) return falha("eglCreateWindowSurface");
    const EGLint ctx_atrib[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    ctx_ = eglCreateContext(disp_, cfg, EGL_NO_CONTEXT, ctx_atrib);
    if (!ctx_) return falha("eglCreateContext");
    eglMakeCurrent(disp_, surf_, surf_, ctx_);
    eglSwapInterval(disp_, 1);
    EGLint l = 0, a = 0;
    eglQuerySurface(disp_, surf_, EGL_WIDTH, &l);
    eglQuerySurface(disp_, surf_, EGL_HEIGHT, &a);
    largura_ = l;
    altura_ = a;
    RLOG("Vídeo: OpenGL ES 2 (%s, %s), janela %dx%d", reinterpret_cast<const char*>(glGetString(GL_RENDERER)),
         reinterpret_cast<const char*>(glGetString(GL_VERSION)), l, a);

    static const char* vs =
        "attribute vec2 a_pos; attribute vec2 a_tex; varying vec2 v_tex;\n"
        "void main() { v_tex = a_tex; gl_Position = vec4(a_pos, 0.0, 1.0); }\n";
    // As texturas guardam XRGB/ARGB de 32 bits em little-endian (bytes B, G, R, A): troca na leitura.
    static const char* fs =
        "precision mediump float; varying vec2 v_tex; uniform sampler2D u_tex; uniform float u_alfa;\n"
        "void main() { vec4 c = texture2D(u_tex, v_tex);\n"
        "  gl_FragColor = vec4(c.b, c.g, c.r, u_alfa > 0.5 ? c.a : 1.0); }\n";
    prog_ = programa(vs, fs);
    if (!prog_) return false;
    a_pos_ = glGetAttribLocation(prog_, "a_pos");
    a_tex_ = glGetAttribLocation(prog_, "a_tex");
    u_alfa_ = glGetUniformLocation(prog_, "u_alfa");
    glUseProgram(prog_);
    glUniform1i(glGetUniformLocation(prog_, "u_tex"), 0);
    glGenTextures(1, &tex_jogo_);
    glGenTextures(1, &tex_tela_);
    return true;
  }

  void encerrar() {
    if (!disp_) return;
    if (tex_jogo_) glDeleteTextures(1, &tex_jogo_);
    if (tex_tela_) glDeleteTextures(1, &tex_tela_);
    if (prog_) glDeleteProgram(prog_);
    eglMakeCurrent(disp_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (ctx_) eglDestroyContext(disp_, ctx_);
    if (surf_) eglDestroySurface(disp_, surf_);
    eglTerminate(disp_);
    disp_ = nullptr;
  }

  void subir_jogo(const Quadro& q) {
    // Só XRGB8888 (o núcleo de SNES); os outros formatos entram com os próximos núcleos.
    if (q.formato != FormatoPixel::XRGB8888) return;
    glBindTexture(GL_TEXTURE_2D, tex_jogo_);
    if (q.largura != jogo_l_ || q.altura != jogo_a_) {
      jogo_l_ = q.largura;
      jogo_a_ = q.altura;
      parametros(GL_LINEAR);
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, jogo_l_, jogo_a_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
      RLOG("Vídeo: imagem do jogo %ux%u", jogo_l_, jogo_a_);
    }
    const uint8_t* px = static_cast<const uint8_t*>(q.pixels);
    if (q.passo == static_cast<size_t>(q.largura) * 4) {
      glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, q.largura, q.altura, GL_RGBA, GL_UNSIGNED_BYTE, px);
    } else {  // GLES2 não tem GL_UNPACK_ROW_LENGTH: compacta as linhas
      compacto_.resize(static_cast<size_t>(q.largura) * q.altura * 4);
      for (unsigned y = 0; y < q.altura; y++)
        std::memcpy(&compacto_[static_cast<size_t>(y) * q.largura * 4], px + y * q.passo, q.largura * 4);
      glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, q.largura, q.altura, GL_RGBA, GL_UNSIGNED_BYTE, compacto_.data());
    }
    tem_jogo_ = true;
  }

  void apresentar(bool com_jogo, const Tela& tela, bool tela_mudou) {
    glViewport(0, 0, largura_, altura_);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog_);
    if (com_jogo && tem_jogo_) {
      // 4:3 com a altura toda (512×480 do SNES -> 960×720 em 1280×720).
      float a = 1.0f, l = (altura_ * 4.0f / 3.0f) / largura_;
      if (l > 1.0f) {
        a = 1.0f / l;
        l = 1.0f;
      }
      glDisable(GL_BLEND);
      glUniform1f(u_alfa_, 0.0f);
      glBindTexture(GL_TEXTURE_2D, tex_jogo_);
      quad(-l, -a, l, a);
    }
    glBindTexture(GL_TEXTURE_2D, tex_tela_);
    if (tela_mudou || tela.largura() != tela_l_) {
      if (tela.largura() != tela_l_ || tela.altura() != tela_a_) {
        tela_l_ = tela.largura();
        tela_a_ = tela.altura();
        parametros(GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, tela_l_, tela_a_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
      }
      glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, tela_l_, tela_a_, GL_RGBA, GL_UNSIGNED_BYTE, tela.pixels());
    }
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUniform1f(u_alfa_, 1.0f);
    quad(-1, -1, 1, 1);
    eglSwapBuffers(disp_, surf_);
  }

 private:
  EGLDisplay disp_ = nullptr;
  EGLSurface surf_ = nullptr;
  EGLContext ctx_ = nullptr;
  int largura_ = 1280, altura_ = 720;
  GLuint prog_ = 0, tex_jogo_ = 0, tex_tela_ = 0;
  GLint a_pos_ = -1, a_tex_ = -1, u_alfa_ = -1;
  unsigned jogo_l_ = 0, jogo_a_ = 0, tela_l_ = 0, tela_a_ = 0;
  bool tem_jogo_ = false;
  std::vector<uint8_t> compacto_;

  bool falha(const char* o_que) {
    RLOG("ERRO no vídeo: %s (0x%x)", o_que, eglGetError());
    return false;
  }
  static void parametros(GLint filtro) {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filtro);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filtro);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  }
  void quad(float x0, float y0, float x1, float y1) {
    // Textura com a linha 0 em cima.
    const GLfloat pos[] = {x0, y0, x1, y0, x0, y1, x1, y1};
    const GLfloat tex[] = {0, 1, 1, 1, 0, 0, 1, 0};
    glVertexAttribPointer(a_pos_, 2, GL_FLOAT, GL_FALSE, 0, pos);
    glVertexAttribPointer(a_tex_, 2, GL_FLOAT, GL_FALSE, 0, tex);
    glEnableVertexAttribArray(a_pos_);
    glEnableVertexAttribArray(a_tex_);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  }
  static GLuint shader(GLenum tipo, const char* fonte) {
    GLuint s = glCreateShader(tipo);
    glShaderSource(s, 1, &fonte, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
      char log[512];
      glGetShaderInfoLog(s, sizeof log, nullptr, log);
      RLOG("ERRO no shader: %s", log);
      glDeleteShader(s);
      return 0;
    }
    return s;
  }
  static GLuint programa(const char* vs, const char* fs) {
    GLuint v = shader(GL_VERTEX_SHADER, vs), f = shader(GL_FRAGMENT_SHADER, fs);
    if (!v || !f) return 0;
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
      RLOG("ERRO ao ligar os shaders");
      glDeleteProgram(p);
      return 0;
    }
    return p;
  }
};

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

  void enviar(const int16_t* a, size_t n) {
    if (!ok_) return;
    pendente_.insert(pendente_.end(), a, a + n * 2);
    size_t usado = 0;
    while (pendente_.size() - usado >= AmostrasPorBuffer * 2) {
      int livre = -1;
      for (int i = 0; i < NumBuffers; i++)
        if (wb_[i].state == AudioDriverWaveBufState_Free || wb_[i].state == AudioDriverWaveBufState_Done) {
          livre = i;
          break;
        }
      if (livre < 0) {  // fila cheia: o som está adiantado, descarta o resto
        usado = pendente_.size();
        break;
      }
      int16_t* dst = mem_ + livre * AmostrasPorBuffer * 2;
      std::memcpy(dst, &pendente_[usado], AmostrasPorBuffer * 2 * sizeof(int16_t));
      armDCacheFlush(dst, AmostrasPorBuffer * 2 * sizeof(int16_t));
      audrvVoiceAddWaveBuf(&drv_, 0, &wb_[livre]);
      usado += AmostrasPorBuffer * 2;
    }
    pendente_.erase(pendente_.begin(), pendente_.begin() + usado);
    int na_fila = fila();
    if (na_fila == 0 && tinha_fila_) faltas_++;
    tinha_fila_ = na_fila > 0;
    if (!audrvVoiceIsPlaying(&drv_, 0)) audrvVoiceStart(&drv_, 0);
    audrvUpdate(&drv_);
  }

  double ocupacao() const { return ok_ ? static_cast<double>(fila()) / NumBuffers : 0.5; }
  unsigned faltas() const { return faltas_; }

 private:
  AudioDriver drv_{};
  AudioDriverWaveBuf wb_[NumBuffers]{};
  int16_t* mem_ = nullptr;
  size_t tam_ = 0;
  bool ok_ = false, drv_ok_ = false, ren_ = false, tinha_fila_ = false;
  unsigned faltas_ = 0;
  std::vector<int16_t> pendente_;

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
  VideoGL video;
  AudioAudren som;
  PadState pad{};

  bool continuar() override { return appletMainLoop(); }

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
  uint32_t cruz() override {
    const u64 k = padGetButtons(&pad);
    const auto t = [k](u64 b, uint32_t tecla) { return k & b ? tecla : 0u; };
    return t(HidNpadButton_Up, TCima) | t(HidNpadButton_Down, TBaixo) | t(HidNpadButton_Left, TEsquerda) | t(HidNpadButton_Right, TDireita);
  }

  void video_jogo(const Quadro& q) override { video.subir_jogo(q); }
  void apresentar(bool com_jogo, const Tela& tela, bool tela_mudou) override {
    video.apresentar(com_jogo, tela, tela_mudou);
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
  std::string clocks(const std::map<std::string, uint32_t>& mhz) override { return sysclk.pedir(mhz); }
  bool psm_ok = false;
  SysClk sysclk;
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
  definir_registro([](int nivel, const std::string& t) { RLOG("[núcleo] %s", t.c_str()); });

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
  // Energia (S3b): o Pré-converter e o Otimizar olham o dock e o carregador. Sem o psm, só o dock conta.
  p.psm_ok = R_SUCCEEDED(psmInitialize());
  if (!p.psm_ok) RLOG("Aviso: psm (bateria e carregador) não abriu; o Pré-converter só vê o dock");
  padConfigureInput(1, HidNpadStyleSet_NpadStandard);
  padInitializeDefault(&p.pad);
  int rc = 1;
  if (p.video.iniciar()) {
    p.som.iniciar();  // sem som o app segue (o log diz por quê)
    rc = rodar_app(p, cfg);
    p.som.encerrar();
  } else {
    RLOG("ERRO: o vídeo não abriu; saindo.");
  }
  p.sysclk.fechar();
  p.video.encerrar();
  if (p.psm_ok) psmExit();
  registro().fechar();
  if (nxlink) socketExit();
  return rc;
}
