// RH-Emu — S7: o vídeo de reserva do app no Switch: OpenGL ES 2 pelo switch-mesa (EGL na janela padrão, 1280×720, vsync). Foi o
// único até a S1; o normal agora é o deko3d (video_deko.cpp).
#include <switch.h>

#include <EGL/egl.h>
#include <GLES2/gl2.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include "../app/registro.hpp"
#include "../video/plano.hpp"
#include "../video/tv_gles.hpp"
#include "video.hpp"

// Prompt U1: o src/video/tv.glsl, posto aqui pelo build (cmake/embutir.cmake), o mesmo texto do jogo.frag do deko3d.
extern const unsigned char kTvGlsl[];
extern const unsigned kTvGlslTam;

namespace rhemu {
namespace {
using namespace app;

class VideoGL final : public Video {
 public:
  ~VideoGL() override { encerrar(); }
  bool iniciar() override {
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
    // As texturas guardam XRGB/ARGB de 32 bits em little-endian (bytes B, G, R, A): troca na leitura. O filtro nítido é o
    // mesmo do jogo.frag; estes dois textos só são compilados aqui, ao abrir o app.
    static const char* fs =
        "precision highp float; varying vec2 v_tex; uniform sampler2D u_tex; uniform float u_alfa; uniform float u_nitido;\n"
        "uniform vec2 u_fonte; uniform vec2 u_escala;\n"
        "void main() { vec2 p = v_tex * u_fonte;\n"
        "  if (u_nitido > 0.5) { vec2 b = floor(p + 0.5); p = b + clamp((p - b) * u_escala, -0.5, 0.5); }\n"
        "  vec4 c = texture2D(u_tex, p / u_fonte);\n"
        "  gl_FragColor = vec4(c.b, c.g, c.r, u_alfa > 0.5 ? c.a : 1.0); }\n";
    prog_ = programa(vs, fs);
    if (!prog_) return false;
    // Prompt U1 (D-202): os filtros (sem filtro, linhas de TV, TV de tubo, tubo leve, portátil) pelo mesmo tv.glsl. Se não
    // compilar, fica o programa acima, com o Nítido.
    const std::string ftv = video::fonte_gles_filtros(std::string(reinterpret_cast<const char*>(kTvGlsl), kTvGlslTam));
    prog_tv_ = programa(video::kVertGles, ftv.c_str());
    if (prog_tv_) {
      tv_pos_ = glGetAttribLocation(prog_tv_, "a_pos");
      tv_tex_ = glGetAttribLocation(prog_tv_, "a_tex");
      tv_fonte_ = glGetUniformLocation(prog_tv_, "u_fonte");
      tv_escala_ = glGetUniformLocation(prog_tv_, "u_escala");
      tv_extra_ = glGetUniformLocation(prog_tv_, "u_extra");
      glUseProgram(prog_tv_);
      glUniform1i(glGetUniformLocation(prog_tv_, "u_tex"), 0);
      RLOG("Vídeo: filtros do OpenGL prontos (todos menos o FSR 1)");
    } else {
      RLOG("Vídeo: os filtros do OpenGL não compilaram; a imagem do jogo fica no Nítido");
    }
    a_pos_ = glGetAttribLocation(prog_, "a_pos");
    a_tex_ = glGetAttribLocation(prog_, "a_tex");
    u_alfa_ = glGetUniformLocation(prog_, "u_alfa");
    u_nitido_ = glGetUniformLocation(prog_, "u_nitido");
    u_fonte_ = glGetUniformLocation(prog_, "u_fonte");
    u_escala_ = glGetUniformLocation(prog_, "u_escala");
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
    if (prog_tv_) glDeleteProgram(prog_tv_);
    eglMakeCurrent(disp_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (ctx_) eglDestroyContext(disp_, ctx_);
    if (surf_) eglDestroySurface(disp_, surf_);
    eglTerminate(disp_);
    disp_ = nullptr;
  }

  void subir_jogo(const Quadro& q) override {
    if (!q.pixels || q.formato != FormatoPixel::XRGB8888) return;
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

  void apresentar(bool com_jogo, const Tela& tela, bool tela_mudou) override {
    glViewport(0, 0, largura_, altura_);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog_);
    if (com_jogo && tem_jogo_) {
      // O FSR não existe aqui: vira Nítido (D-202), e sem o programa dos filtros, tudo vira Nítido.
      app::OpcoesVideo o = opcoes_;
      if (filtro_so_deko(o.filtro) || (!prog_tv_ && o.filtro != Filtro::Suave)) o.filtro = Filtro::Nitido;
      const video::Plano p = video::planejar(jogo_l_, jogo_a_, largura_, altura_, o);
      const float l = (float)p.destino.l / largura_, a = (float)p.destino.a / altura_;
      glDisable(GL_BLEND);
      glBindTexture(GL_TEXTURE_2D, tex_jogo_);
      if (prog_tv_) {
        glUseProgram(prog_tv_);
        glUniform2f(tv_fonte_, (float)jogo_l_, (float)jogo_a_);
        glUniform2f(tv_escala_, (float)p.destino.l / jogo_l_, (float)p.destino.a / jogo_a_);
        glUniform4f(tv_extra_, p.jogo.extra[0], p.jogo.extra[1], p.jogo.extra[2], p.jogo.extra[3]);
        quad(-l, -a, l, a, tv_pos_, tv_tex_);
        glUseProgram(prog_);
      } else {
        glUniform1f(u_alfa_, 0.0f);
        glUniform1f(u_nitido_, p.jogo.extra[0] > 0.5f ? 1.0f : 0.0f);
        glUniform2f(u_fonte_, (float)jogo_l_, (float)jogo_a_);
        glUniform2f(u_escala_, std::max(1.0f, (float)p.destino.l / jogo_l_), std::max(1.0f, (float)p.destino.a / jogo_a_));
        quad(-l, -a, l, a);
      }
    }
    glBindTexture(GL_TEXTURE_2D, tex_tela_);
    if (tela_mudou || tela.largura() != tela_l_ || tela.altura() != tela_a_) {
      int y0 = 0, y1 = (int)tela.altura();
      if (tela.largura() != tela_l_ || tela.altura() != tela_a_) {
        tela_l_ = tela.largura();
        tela_a_ = tela.altura();
        parametros(tela_l_ == (unsigned)largura_ ? GL_NEAREST : GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, tela_l_, tela_a_, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
      } else if (tela.faixa_y1() > tela.faixa_y0()) {   // D-456: só as linhas que mudaram
        y0 = tela.faixa_y0(), y1 = tela.faixa_y1();
      } else {
        y1 = 0;
      }
      if (y1 > y0) glTexSubImage2D(GL_TEXTURE_2D, 0, 0, y0, tela_l_, y1 - y0, GL_RGBA, GL_UNSIGNED_BYTE, tela.pixels() + (size_t)y0 * tela_l_);
    }
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUniform1f(u_alfa_, 1.0f);
    glUniform1f(u_nitido_, 0.0f);
    glUniform2f(u_fonte_, (float)tela_l_, (float)tela_a_);
    quad(-1, -1, 1, 1);
    eglSwapBuffers(disp_, surf_);
  }

 private:
  EGLDisplay disp_ = nullptr;
  EGLSurface surf_ = nullptr;
  EGLContext ctx_ = nullptr;
  int largura_ = 1280, altura_ = 720;
  GLuint prog_ = 0, prog_tv_ = 0, tex_jogo_ = 0, tex_tela_ = 0;
  GLint tv_pos_ = -1, tv_tex_ = -1, tv_fonte_ = -1, tv_escala_ = -1, tv_extra_ = -1;
  GLint a_pos_ = -1, a_tex_ = -1, u_alfa_ = -1, u_nitido_ = -1, u_fonte_ = -1, u_escala_ = -1;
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
  bool tem_filtro(app::Filtro f) const override { return !filtro_so_deko(f) && (prog_tv_ || f == Filtro::Nitido || f == Filtro::Suave); }
  void quad(float x0, float y0, float x1, float y1) { quad(x0, y0, x1, y1, a_pos_, a_tex_); }
  void quad(float x0, float y0, float x1, float y1, GLint a_pos, GLint a_tex) {
    // Textura com a linha 0 em cima.
    const GLfloat pos[] = {x0, y0, x1, y0, x0, y1, x1, y1};
    const GLfloat tex[] = {0, 1, 1, 1, 0, 0, 1, 0};
    glVertexAttribPointer(a_pos, 2, GL_FLOAT, GL_FALSE, 0, pos);
    glVertexAttribPointer(a_tex, 2, GL_FLOAT, GL_FALSE, 0, tex);
    glEnableVertexAttribArray(a_pos);
    glEnableVertexAttribArray(a_tex);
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

}  // namespace

std::unique_ptr<Video> video_gl() { return std::make_unique<VideoGL>(); }

}  // namespace rhemu
