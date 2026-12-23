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

#include "../src/core/g3d/lote.hpp"

namespace placa_gl {
using namespace rhemu::g3d;

using FuncTexto = const GLubyte*(APIENTRYP)(GLenum);
using FuncErro = GLenum(APIENTRYP)();
#define FUNCOES(X) \
    X(PFNGLCREATESHADERPROC, glCreateShader) X(PFNGLSHADERSOURCEPROC, glShaderSource) X(PFNGLCOMPILESHADERPROC, glCompileShader) \
    X(PFNGLGETSHADERIVPROC, glGetShaderiv) X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog) X(PFNGLCREATEPROGRAMPROC, glCreateProgram) \
    X(PFNGLATTACHSHADERPROC, glAttachShader) X(PFNGLLINKPROGRAMPROC, glLinkProgram) X(PFNGLGETPROGRAMIVPROC, glGetProgramiv) \
    X(PFNGLUSEPROGRAMPROC, glUseProgram) X(PFNGLGENBUFFERSPROC, glGenBuffers) X(PFNGLBINDBUFFERPROC, glBindBuffer) \
    X(PFNGLBUFFERDATAPROC, glBufferData) X(PFNGLBUFFERSUBDATAPROC, glBufferSubData) X(PFNGLGETBUFFERSUBDATAPROC, glGetBufferSubData) \
    X(PFNGLBINDBUFFERBASEPROC, glBindBufferBase) X(PFNGLDISPATCHCOMPUTEPROC, glDispatchCompute) X(PFNGLMEMORYBARRIERPROC, glMemoryBarrier) \
    X(FuncTexto, glGetString) X(FuncErro, glGetError) \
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

inline bool contexto() {
    const auto pd = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
    if (!pd) return false;
    EGLDisplay d = pd(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    if (!d || !eglInitialize(d, nullptr, nullptr) || !eglBindAPI(EGL_OPENGL_API)) return false;
    const EGLint a[] = {EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 5, EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
    EGLContext c = eglCreateContext(d, EGL_NO_CONFIG_KHR, EGL_NO_CONTEXT, a);
    return c && eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, c) && gl::achar();
}

class Gl final : public Aparelho {
public:
    bool abrir(const std::string& fonte) {
        const GLuint s = gl::glCreateShader(GL_COMPUTE_SHADER);
        const char* t = fonte.c_str();
        gl::glShaderSource(s, 1, &t, nullptr), gl::glCompileShader(s);
        GLint ok = 0;
        gl::glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[4000] = {};
            gl::glGetShaderInfoLog(s, sizeof log, nullptr, log);
            std::printf("shader: %s\n", log);
            return false;
        }
        prog_ = gl::glCreateProgram();
        gl::glAttachShader(prog_, s), gl::glLinkProgram(prog_);
        gl::glGetProgramiv(prog_, GL_LINK_STATUS, &ok);
        gl::glGenBuffers(kNumBlocos, b_);
        for (int k = 0; k < kNumBlocos; k++) {
            m_[k].resize(kPalavras[k]);
            gl::glBindBuffer(GL_SHADER_STORAGE_BUFFER, b_[k]);
            gl::glBufferData(GL_SHADER_STORAGE_BUFFER, (GLsizeiptr)kPalavras[k] * 4, nullptr, GL_DYNAMIC_COPY);
        }
        return ok != 0;
    }
    const char* nome() const override { return "OpenGL"; }
    uint32_t* bloco(Bloco b) override { return m_[b].data(); }
    bool rodar(uint32_t grupos, const uint32_t (&usadas)[kNumBlocos]) override {
        for (int k = 0; k < kNumBlocos; k++) {
            gl::glBindBufferBase(GL_SHADER_STORAGE_BUFFER, (GLuint)k, b_[k]);
            gl::glBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, (GLsizeiptr)usadas[k] * 4, m_[k].data());
        }
        gl::glUseProgram(prog_);
        gl::glDispatchCompute(grupos, 1, 1);
        gl::glMemoryBarrier(GL_ALL_BARRIER_BITS);
        for (int k : {BlCor, BlFundo}) {
            gl::glBindBuffer(GL_SHADER_STORAGE_BUFFER, b_[k]);
            gl::glGetBufferSubData(GL_SHADER_STORAGE_BUFFER, 0, (GLsizeiptr)usadas[k] * 4, m_[k].data());
        }
        envios++;
        return gl::glGetError() == GL_NO_ERROR;
    }
    int envios = 0;
    ~Gl() override {
        gl::glDeleteBuffers(kNumBlocos, b_), gl::glDeleteProgram(prog_);
    }

private:
    std::vector<uint32_t> m_[kNumBlocos];
    GLuint b_[kNumBlocos] = {}, prog_ = 0;
};

inline std::string ler_fonte(const char* arquivo) {
    std::ifstream f(arquivo);
    return std::string((std::istreambuf_iterator<char>(f)), {});
}

}  // namespace placa_gl
