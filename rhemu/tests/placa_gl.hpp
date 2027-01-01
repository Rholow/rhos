// RH-Emu — a "placa de vídeo" dos testes (S5, D-99): roda o ubershader.comp num OpenGL 4.5 sem tela (na nuvem, o llvmpipe do
// Mesa). No Switch quem faz isso é o deko3d (src/core/g3d/gpu.cpp).
#pragma once
#define GL_GLEXT_PROTOTYPES
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/gl.h>
#include <GL/glext.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>

#include "../src/core/g3d/computo.hpp"
#include "../src/core/g3d/lote.hpp"
#include "../src/core/ps2/gs_gpu.hpp"

namespace placa_gl {
using namespace rhemu::g3d;

using FuncTexto = const GLubyte*(APIENTRYP)(GLenum);
using FuncErro = GLenum(APIENTRYP)();
using FuncFim = void(APIENTRYP)();
#define FUNCOES(X) \
    X(PFNGLCREATESHADERPROC, glCreateShader) X(PFNGLSHADERSOURCEPROC, glShaderSource) X(PFNGLCOMPILESHADERPROC, glCompileShader) \
    X(PFNGLGETSHADERIVPROC, glGetShaderiv) X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog) X(PFNGLCREATEPROGRAMPROC, glCreateProgram) \
    X(PFNGLATTACHSHADERPROC, glAttachShader) X(PFNGLLINKPROGRAMPROC, glLinkProgram) X(PFNGLGETPROGRAMIVPROC, glGetProgramiv) \
    X(PFNGLUSEPROGRAMPROC, glUseProgram) X(PFNGLGENBUFFERSPROC, glGenBuffers) X(PFNGLBINDBUFFERPROC, glBindBuffer) \
    X(PFNGLBUFFERDATAPROC, glBufferData) X(PFNGLBUFFERSUBDATAPROC, glBufferSubData) X(PFNGLGETBUFFERSUBDATAPROC, glGetBufferSubData) \
    X(PFNGLBINDBUFFERBASEPROC, glBindBufferBase) X(PFNGLBINDBUFFERRANGEPROC, glBindBufferRange) X(PFNGLDISPATCHCOMPUTEPROC, glDispatchCompute) X(PFNGLMEMORYBARRIERPROC, glMemoryBarrier) \
    X(FuncTexto, glGetString) X(FuncErro, glGetError) X(FuncFim, glFinish) \
    X(PFNGLDELETEBUFFERSPROC, glDeleteBuffers) X(PFNGLDELETEPROGRAMPROC, glDeleteProgram)
namespace gl {
#define X(t, n) inline t n = nullptr;
FUNCOES(X)
#undef X
inline bool achar() {
#define X(t, n) if (!(n = reinterpret_cast<t>(eglGetProcAddress(#n)))) return false;
    FUNCOES(X)
#undef X
    return true;
}
}  // namespace gl

// Cada thread precisa do contexto dela. A segunda thread de vídeo (D-401) ganha um que divide os buffers e os programas com o
// primeiro; quem manda um trabalho espera por ele (glFinish) antes de outra thread pegar o buffer.
inline EGLDisplay tela_egl = nullptr;
inline EGLContext contexto_egl = EGL_NO_CONTEXT;
constexpr EGLint kAtributos[] = {EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 5, EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
struct ContextoDaThread {
    EGLContext c = EGL_NO_CONTEXT;
    ~ContextoDaThread() {
        if (c == EGL_NO_CONTEXT) return;
        eglMakeCurrent(tela_egl, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroyContext(tela_egl, c), eglReleaseThread();
    }
};
inline void aqui() {
    if (contexto_egl == EGL_NO_CONTEXT || eglGetCurrentContext() != EGL_NO_CONTEXT) return;
    thread_local ContextoDaThread t;
    eglBindAPI(EGL_OPENGL_API);
    t.c = eglCreateContext(tela_egl, EGL_NO_CONFIG_KHR, contexto_egl, kAtributos);
    if (t.c == EGL_NO_CONTEXT || !eglMakeCurrent(tela_egl, EGL_NO_SURFACE, EGL_NO_SURFACE, t.c)) std::printf("sem contexto de OpenGL nesta thread\n");
}

inline bool contexto() {
    const auto pd = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
    if (!pd) return false;
    EGLDisplay d = pd(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    if (!d || !eglInitialize(d, nullptr, nullptr) || !eglBindAPI(EGL_OPENGL_API)) return false;
    EGLContext c = eglCreateContext(d, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, kAtributos);
    tela_egl = d, contexto_egl = c;
    return c && eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, c) && gl::achar();
}

inline GLuint compilar(const std::string& fonte) {
    aqui();
    const GLuint s = gl::glCreateShader(GL_COMPUTE_SHADER);
    const char* t = fonte.c_str();
    gl::glShaderSource(s, 1, &t, nullptr), gl::glCompileShader(s);
    GLint ok = 0;
    gl::glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[4000] = {};
        gl::glGetShaderInfoLog(s, sizeof log, nullptr, log);
        std::printf("shader: %s\n", log);
        return 0;
    }
    const GLuint p = gl::glCreateProgram();
    gl::glAttachShader(p, s), gl::glLinkProgram(p);
    gl::glGetProgramiv(p, GL_LINK_STATUS, &ok);
    return ok ? p : 0;
}

class Gl final : public Aparelho {
public:
    bool abrir(const std::string& fonte) {
        if (!(prog_ = compilar(fonte))) return false;
        gl::glGenBuffers(kNumBlocos, b_);
        for (int k = 0; k < kNumBlocos; k++) {
            m_[k].resize(kPalavras[k]);
            gl::glBindBuffer(GL_SHADER_STORAGE_BUFFER, b_[k]);
            gl::glBufferData(GL_SHADER_STORAGE_BUFFER, (GLsizeiptr)kPalavras[k] * 4, nullptr, GL_DYNAMIC_COPY);
        }
        return true;
    }
    const char* nome() const override { return "OpenGL"; }
    uint32_t* bloco(Bloco b) override { return m_[b].data(); }
    bool enviar(uint32_t grupos, const uint32_t (&usadas)[kNumBlocos]) override {
        aqui();
        for (int k = 0; k < kNumBlocos; k++) {
            gl::glBindBufferBase(GL_SHADER_STORAGE_BUFFER, (GLuint)k, b_[k]);
            gl::glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, (GLsizeiptr)usadas[k] * 4, m_[k].data());
        }
        gl::glUseProgram(prog_);
        gl::glDispatchCompute(grupos, 1, 1);
        gl::glMemoryBarrier(GL_ALL_BARRIER_BITS), gl::glFinish();
        return gl::glGetError() == GL_NO_ERROR;
    }
    bool esperar(const uint32_t (&usadas)[kNumBlocos]) override {
        if (falhar && !--falhar) return false;
        aqui();
        for (int k : {BlCor, BlFundo}) {
            gl::glBindBuffer(GL_SHADER_STORAGE_BUFFER, b_[k]);
            gl::glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, (GLsizeiptr)usadas[k] * 4, m_[k].data());
        }
        envios++;
        return gl::glGetError() == GL_NO_ERROR;
    }
    int envios = 0;
    static inline int falhar = 0;   // D-400: a N-ésima espera daqui em diante falha, com o lote no caminho
    ~Gl() override {
        aqui();
        gl::glDeleteBuffers(kNumBlocos, b_), gl::glDeleteProgram(prog_);
    }

private:
    std::vector<uint32_t> m_[kNumBlocos];
    GLuint b_[kNumBlocos] = {}, prog_ = 0;
};

// O GS do PS2 (src/core/ps2/gs.comp).
class GlGs final : public rhemu::ps2::PlacaGs {
public:
    bool abrir(const std::string& fonte) {
        using namespace rhemu::ps2;
        if (!(prog_ = compilar(fonte))) return false;
        gl::glGenBuffers(kBlocosGs, b_);
        for (int k = 0; k < kBlocosGs; k++) {
            if (k != BgVram) m_[k].resize(kPalavrasGs[k]);
            gl::glBindBuffer(GL_SHADER_STORAGE_BUFFER, b_[k]);
            const std::vector<uint32_t> zero(kPalavrasGs[k]);
            gl::glBufferData(GL_SHADER_STORAGE_BUFFER, (GLsizeiptr)kPalavrasGs[k] * 4, zero.data(), GL_DYNAMIC_COPY);
        }
        return true;
    }
    ~GlGs() override { aqui(), gl::glDeleteBuffers(rhemu::ps2::kBlocosGs, b_), gl::glDeleteProgram(prog_); }
    const char* nome() const override { return "OpenGL"; }
    uint32_t* bloco(int, rhemu::ps2::BlocoGs b) override { return m_[b].data(); }   // aqui a cópia sai na hora: uma fatia só
    bool enviar(int, uint32_t copias, uint32_t inicio, uint32_t grupos, const uint32_t (&usadas)[rhemu::ps2::kBlocosGs]) override {
        using namespace rhemu::ps2;
        aqui();
        gl::glUseProgram(prog_);
        for (int k = 0; k < kBlocosGs; k++) {
            gl::glBindBufferBase(GL_SHADER_STORAGE_BUFFER, (GLuint)k, b_[k]);
            if (usadas[k]) gl::glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, (GLsizeiptr)usadas[k] * 4, m_[k].data());
        }
        if (copias) gl::glDispatchCompute(copias, 1, 1), gl::glMemoryBarrier(GL_ALL_BARRIER_BITS);
        gl::glBindBufferRange(GL_SHADER_STORAGE_BUFFER, BgLista, b_[BgLista], (GLintptr)inicio * 32, (GLsizeiptr)grupos * 32);
        gl::glDispatchCompute(grupos, 1, 1), gl::glMemoryBarrier(GL_ALL_BARRIER_BITS), gl::glFinish();
        const GLenum e = gl::glGetError();
        if (e) std::printf("enviar: erro %x (%u páginas, %u grupos)\n", e, copias, grupos);
        return e == GL_NO_ERROR;
    }
    bool esperar(int) override { return !(falhar && !--falhar); }
    static inline int falhar = 0;   // Prompt O: como no Gl e no GlComputo
    bool trazer(uint8_t* para, uint32_t ini, uint32_t n) override {
        aqui();
        gl::glBindBuffer(GL_SHADER_STORAGE_BUFFER, b_[0]);
        gl::glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, ini, n, para);
        const GLenum e = gl::glGetError();
        if (e) std::printf("trazer: erro %x\n", e);
        return e == GL_NO_ERROR;
    }

private:
    std::vector<uint32_t> m_[rhemu::ps2::kBlocosGs];
    GLuint b_[rhemu::ps2::kBlocosGs] = {}, prog_ = 0;
};

inline std::string ler_fonte(const char* arquivo) {
    std::ifstream f(arquivo);
    return std::string((std::istreambuf_iterator<char>(f)), {});
}

// A placa dos chips com sombreador próprio (computo.hpp). A linha //@CONTA dá lugar ao <nome>_conta.inc, como no CMake.
class GlComputo final : public Computo {
public:
    explicit GlComputo(const DescricaoComputo& d) : d_(d) {}
    ~GlComputo() override { aqui(), gl::glDeleteBuffers(d_.blocos, b_), gl::glDeleteProgram(prog_); }
    bool abrir(const std::string& pasta) {
        const std::string base = pasta + "/" + d_.sombreador;
        std::string fonte = ler_fonte((base + ".comp").c_str());
        const size_t onde = fonte.find("//@CONTA");
        if (onde != std::string::npos) fonte.replace(onde, 8, ler_fonte((base + "_conta.inc").c_str()));
        if (!(prog_ = compilar(fonte))) return false;
        gl::glGenBuffers(d_.blocos, b_);
        for (int k = 0; k < d_.blocos; k++) {
            m_[k].resize(d_.palavras[k]);
            gl::glBindBuffer(GL_SHADER_STORAGE_BUFFER, b_[k]);
            gl::glBufferData(GL_SHADER_STORAGE_BUFFER, (GLsizeiptr)d_.palavras[k] * 4, m_[k].data(), GL_DYNAMIC_COPY);
        }
        return true;
    }
    const char* nome() const override { return "OpenGL"; }
    uint32_t* bloco(int, int b) override { return m_[b].data(); }   // aqui a cópia sai na hora: uma fatia só
    bool enviar(int, uint32_t grupos, const uint32_t* usadas) override {
        aqui();
        gl::glUseProgram(prog_);
        for (int k = 0; k < d_.blocos; k++) {
            gl::glBindBufferBase(GL_SHADER_STORAGE_BUFFER, (GLuint)k, b_[k]);
            if (usadas[k]) gl::glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, (GLsizeiptr)usadas[k] * 4, m_[k].data());
        }
        gl::glDispatchCompute(grupos, 1, 1), gl::glMemoryBarrier(GL_ALL_BARRIER_BITS), gl::glFinish();
        return gl::glGetError() == GL_NO_ERROR;
    }
    bool esperar(int, const uint32_t* voltam) override {
        if (falhar && !--falhar) return false;
        aqui();
        for (int k = 0; k < d_.blocos; k++) {
            if (!voltam[k]) continue;
            gl::glBindBuffer(GL_SHADER_STORAGE_BUFFER, b_[k]);
            gl::glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, (GLsizeiptr)voltam[k] * 4, m_[k].data());
        }
        return gl::glGetError() == GL_NO_ERROR;
    }

private:
public:
    static inline int falhar = 0;   // D-400: a N-ésima espera daqui em diante falha, com o quadro no caminho

private:
    DescricaoComputo d_;
    std::vector<uint32_t> m_[kMaxBlocosComputo];
    GLuint b_[kMaxBlocosComputo] = {}, prog_ = 0;
};
inline std::string pasta_dos_sombreadores = "src/core";
inline std::unique_ptr<Computo> computo_gl(const DescricaoComputo& d) {
    auto p = std::make_unique<GlComputo>(d);
    return p->abrir(pasta_dos_sombreadores) ? std::move(p) : nullptr;
}

}  // namespace placa_gl
