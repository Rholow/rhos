// RH-Emu — S7 (D-112 e D-113): o vídeo do app. As contas (src/video/plano.cpp) e os mesmos sombreadores que o UAM compila para o
// Switch, rodando num OpenGL sem tela (na nuvem, o llvmpipe). Uso: teste_video <pasta com os sombreadores já juntados>
#include "placa_gl.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../src/video/plano.hpp"
#include "../src/video/tv_gles.hpp"

#include <chrono>
#include <map>
#include <tuple>

using namespace rhemu;
using namespace rhemu::video;
namespace g = placa_gl::gl;

static int falhas = 0;
#define CONFERE(c) do { if (!(c)) std::printf("FALHOU %s:%d: %s\n", __FILE__, __LINE__, #c), falhas++; } while (0)

using FTex = void(APIENTRYP)(GLsizei, GLuint*);
using FBind = void(APIENTRYP)(GLenum, GLuint);
using FImg = void(APIENTRYP)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*);
using FPar = void(APIENTRYP)(GLenum, GLenum, GLint);
using FView = void(APIENTRYP)(GLint, GLint, GLsizei, GLsizei);
using FEnum = void(APIENTRYP)(GLenum);
using FCor = void(APIENTRYP)(GLfloat, GLfloat, GLfloat, GLfloat);
using FBits = void(APIENTRYP)(GLbitfield);
using FDraw = void(APIENTRYP)(GLenum, GLint, GLsizei);
using FLer = void(APIENTRYP)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void*);
using FMix = void(APIENTRYP)(GLenum, GLenum);
using FFim = void(APIENTRYP)();
#define MAIS(X) \
    X(FTex, glGenTextures) X(FBind, glBindTexture) X(FImg, glTexImage2D) X(FPar, glTexParameteri) X(FView, glViewport) X(FEnum, glEnable) X(FEnum, glDisable) \
    X(FCor, glClearColor) X(FBits, glClear) X(FDraw, glDrawArrays) X(FLer, glReadPixels) X(FMix, glBlendFunc) X(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers) \
    X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer) X(PFNGLFRAMEBUFFERTEXTURE2DPROC, glFramebufferTexture2D) X(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays) \
    X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray) X(PFNGLGETATTRIBLOCATIONPROC, glGetAttribLocation) X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation) \
    X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer) X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray) \
    X(PFNGLUNIFORM1IPROC, glUniform1i) X(PFNGLUNIFORM2FPROC, glUniform2f) X(PFNGLUNIFORM4FPROC, glUniform4f) X(FFim, glFinish)
#define X(t, n) static t p_##n = nullptr;
MAIS(X)
#undef X

struct Imagem {
    int l = 0, a = 0;
    std::vector<uint8_t> px;   // 4 bytes por ponto
    Imagem(int l_, int a_) : l(l_), a(a_), px((size_t)l_ * a_ * 4) {}
    uint8_t* em(int x, int y) { return &px[((size_t)y * l + x) * 4]; }
    const uint8_t* em(int x, int y) const { return &px[((size_t)y * l + x) * 4]; }
};

// O mesmo caminho do video_deko.cpp: textura, bloco de dados, passos e mistura.
class Placa {
public:
    bool abrir(const std::string& pasta) {
#define X(t, n) if (!(p_##n = reinterpret_cast<t>(eglGetProcAddress(#n)))) return false;
        MAIS(X)
#undef X
        const char* nomes[4] = {"jogo", "easu", "rcas", "tela"};
        for (int k = 0; k < 4; k++) if (!(prog_[k] = programa(pasta + "/video_quadro.vert", pasta + "/video_" + nomes[k] + ".frag"))) return false;
        GLuint va = 0;
        p_glGenVertexArrays(1, &va), p_glBindVertexArray(va);
        g::glGenBuffers(1, &dados_), p_glGenFramebuffers(1, &fb_);
        return true;
    }
    static GLuint textura(int l, int a, const uint8_t* px) {
        GLuint t = 0;
        p_glGenTextures(1, &t), p_glBindTexture(GL_TEXTURE_2D, t);
        p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, l, a, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
        for (GLenum f : {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER}) p_glTexParameteri(GL_TEXTURE_2D, f, GL_LINEAR);
        for (GLenum f : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) p_glTexParameteri(GL_TEXTURE_2D, f, GL_CLAMP_TO_EDGE);
        return t;
    }
    void alvo(GLuint t) {
        p_glBindFramebuffer(GL_FRAMEBUFFER, fb_);
        p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0);
    }
    void passo(int qual, GLuint tex, const Dados& d, const Retangulo& r, bool misturar) {
        p_glViewport(r.x, r.y, r.l, r.a);
        misturar ? p_glEnable(GL_BLEND) : p_glDisable(GL_BLEND);
        p_glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        g::glBindBuffer(GL_UNIFORM_BUFFER, dados_), g::glBufferData(GL_UNIFORM_BUFFER, sizeof d, &d, GL_DYNAMIC_DRAW);
        g::glBindBufferBase(GL_UNIFORM_BUFFER, 0, dados_);
        p_glBindTexture(GL_TEXTURE_2D, tex);
        g::glUseProgram(prog_[qual]);
        p_glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    // Prompt U1: o programa dos filtros do OpenGL ES 2 de reserva (video_gl.cpp), com o mesmo tv.glsl.
    bool abrir_gles(const std::string& tv) {
        const std::string f = fonte_gles_filtros(tv);
        gles_ = programa_texto("#version 100\n" + std::string(kVertGles), "#version 100\n" + f);
        if (!gles_) return false;
        const float v[] = {-1, -1, 0, 0, 1, -1, 1, 0, -1, 1, 0, 1, 1, 1, 1, 1};   // v = 0 embaixo: a linha 0 da imagem no y 0 do GL
        g::glGenBuffers(1, &vb_), g::glBindBuffer(GL_ARRAY_BUFFER, vb_), g::glBufferData(GL_ARRAY_BUFFER, sizeof v, v, GL_STATIC_DRAW);
        return true;
    }
    Imagem quadro_gles(const Imagem& jogo, int l, int a, const app::OpcoesVideo& o) {
        const GLuint fim = textura(l, a, nullptr), tj = textura(jogo.l, jogo.a, jogo.px.data());
        const Plano p = planejar((unsigned)jogo.l, (unsigned)jogo.a, l, a, o);
        alvo(fim);
        p_glClearColor(0, 0, 0, 1), p_glClear(GL_COLOR_BUFFER_BIT);
        p_glViewport(p.destino.x, p.destino.y, p.destino.l, p.destino.a);
        p_glDisable(GL_BLEND);
        g::glUseProgram(gles_);
        p_glBindTexture(GL_TEXTURE_2D, tj);
        p_glUniform1i(p_glGetUniformLocation(gles_, "u_tex"), 0);
        p_glUniform2f(p_glGetUniformLocation(gles_, "u_fonte"), (float)jogo.l, (float)jogo.a);
        p_glUniform2f(p_glGetUniformLocation(gles_, "u_escala"), (float)p.destino.l / jogo.l, (float)p.destino.a / jogo.a);
        p_glUniform4f(p_glGetUniformLocation(gles_, "u_extra"), p.jogo.extra[0], p.jogo.extra[1], p.jogo.extra[2], p.jogo.extra[3]);
        g::glBindBuffer(GL_ARRAY_BUFFER, vb_);
        for (const auto& [nome, d] : {std::pair{"a_pos", 0}, std::pair{"a_tex", 2}}) {
            const GLint k = p_glGetAttribLocation(gles_, nome);
            p_glVertexAttribPointer((GLuint)k, 2, GL_FLOAT, GL_FALSE, 16, reinterpret_cast<const void*>((size_t)d * 4));
            p_glEnableVertexAttribArray((GLuint)k);
        }
        p_glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        Imagem s(l, a);
        p_glReadPixels(0, 0, l, a, GL_RGBA, GL_UNSIGNED_BYTE, s.px.data());
        CONFERE(g::glGetError() == GL_NO_ERROR);
        return s;
    }
    // Prompt U1 (D-204): ms por quadro de cada filtro (só a imagem do jogo, `n` vezes seguidas, esperando a placa no fim).
    double medir(const Imagem& jogo, int l, int a, const app::OpcoesVideo& o, int n) {
        const GLuint fim = textura(l, a, nullptr), tj = textura(jogo.l, jogo.a, jogo.px.data());
        const Plano p = planejar((unsigned)jogo.l, (unsigned)jogo.a, l, a, o);
        const GLuint meio = p.fsr ? textura(l, a, nullptr) : 0, meio2 = p.fsr ? textura(l, a, nullptr) : 0;
        const auto um = [&] {
            if (p.fsr) alvo(meio), passo(1, tj, p.easu, p.meio, false);
            if (p.fsr && p.esticar) alvo(meio2), passo(2, meio, p.rcas, p.meio, false);
            alvo(fim);
            p.fsr && p.esticar ? passo(0, meio2, p.fim, p.destino, false) : p.fsr ? passo(2, meio, p.rcas, p.destino, false) : passo(0, tj, p.jogo, p.destino, false);
        };
        um(), p_glFinish();
        const auto t0 = std::chrono::steady_clock::now();
        for (int k = 0; k < n; k++) um();
        p_glFinish();
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / n;
    }
    // jogo e tela em B, G, R, A (como na memória do app); devolve R, G, B, A.
    Imagem quadro(const Imagem* jogo, const Imagem* tela, int l, int a, const app::OpcoesVideo& o) {
        const GLuint fim = textura(l, a, nullptr);
        Plano p;
        GLuint tj = 0, meio = 0, meio2 = 0;
        if (jogo) {
            p = planejar((unsigned)jogo->l, (unsigned)jogo->a, l, a, o);
            tj = textura(jogo->l, jogo->a, jogo->px.data());
            if (p.fsr) meio = textura(l, a, nullptr), alvo(meio), passo(1, tj, p.easu, p.meio, false);
            if (p.fsr && p.esticar) meio2 = textura(l, a, nullptr), alvo(meio2), passo(2, meio, p.rcas, p.meio, false);
        }
        alvo(fim);
        p_glClearColor(0, 0, 0, 1), p_glClear(GL_COLOR_BUFFER_BIT);
        if (jogo) p.fsr && p.esticar ? passo(0, meio2, p.fim, p.destino, false) : p.fsr ? passo(2, meio, p.rcas, p.destino, false) : passo(0, tj, p.jogo, p.destino, false);
        if (tela) passo(3, textura(tela->l, tela->a, tela->px.data()), dados_da_tela((unsigned)tela->l, (unsigned)tela->a, l, a), {0, 0, l, a}, true);
        Imagem s(l, a);
        p_glReadPixels(0, 0, l, a, GL_RGBA, GL_UNSIGNED_BYTE, s.px.data());
        CONFERE(g::glGetError() == GL_NO_ERROR);
        return s;
    }

private:
    GLuint prog_[4] = {}, dados_ = 0, fb_ = 0, gles_ = 0, vb_ = 0;
    static GLuint programa(const std::string& v, const std::string& f) {
        return programa_texto(placa_gl::ler_fonte(v.c_str()), placa_gl::ler_fonte(f.c_str()), v, f);
    }
    static GLuint programa_texto(const std::string& fv, const std::string& ff, const std::string& v = "vert", const std::string& f = "frag") {
        const GLuint p = g::glCreateProgram();
        for (const auto& [arq, fonte, tipo] : {std::tuple{v, fv, (GLenum)GL_VERTEX_SHADER}, std::tuple{f, ff, (GLenum)GL_FRAGMENT_SHADER}}) {
            const char* t = fonte.c_str();
            const GLuint s = g::glCreateShader(tipo);
            g::glShaderSource(s, 1, &t, nullptr), g::glCompileShader(s);
            GLint ok = 0;
            g::glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
            char log[2000] = {};
            if (!ok) return g::glGetShaderInfoLog(s, sizeof log, nullptr, log), std::printf("%s: %s\n", arq.c_str(), log), 0;
            g::glAttachShader(p, s);
        }
        GLint ok = 0;
        g::glLinkProgram(p), g::glGetProgramiv(p, GL_LINK_STATUS, &ok);
        return ok ? p : 0;
    }
};

// Uma cena com curvas, linhas inclinadas e cores, calculada em qualquer tamanho (média de 16 amostras por ponto). BGRX.
static Imagem cena(int l, int a) {
    Imagem i(l, a);
    for (int y = 0; y < a; y++)
        for (int x = 0; x < l; x++) {
            double s[3] = {};
            for (int k = 0; k < 16; k++) {
                const double u = (x + (k % 4 + 0.5) / 4) / l * 4, v = (y + (k / 4 + 0.5) / 4) / a * 3;
                double c[3] = {0.15 + 0.1 * v, 0.25, 0.55 - 0.1 * u};
                if (std::hypot(u - 1.2, v - 1.1) < 0.7) c[0] = 0.9, c[1] = 0.75, c[2] = 0.1;
                if (std::hypot(u - 1.2, v - 1.1) < 0.35) c[0] = 0.1, c[1] = 0.1, c[2] = 0.1;
                if (std::fabs(v - 0.55 * u - 0.2) < 0.05) c[0] = c[1] = c[2] = 0.95;
                if (std::fabs(v + 1.3 * u - 4.6) < 0.08) c[0] = 0.8, c[1] = 0.1, c[2] = 0.2;
                for (int n = 0; n < 3; n++) s[n] += c[n] / 16;
            }
            uint8_t* p = i.em(x, y);
            for (int n = 0; n < 3; n++) p[2 - n] = (uint8_t)std::lround(std::clamp(s[n], 0.0, 1.0) * 255);
            p[3] = 255;
        }
    return i;
}
static double psnr(const Imagem& rgba, const Imagem& bgra, int x0) {
    double e = 0;
    for (int y = 0; y < bgra.a; y++)
        for (int x = 0; x < bgra.l; x++)
            for (int n = 0; n < 3; n++) {
                const double d = rgba.em(x + x0, y)[n] - bgra.em(x, y)[2 - n];
                e += d * d;
            }
    return 10 * std::log10(255.0 * 255.0 / (e / (bgra.l * (double)bgra.a * 3)));
}

static void contas() {
    const auto igual = [](Retangulo r, int x, int y, int l, int a) { return r.x == x && r.y == y && r.l == l && r.a == a; };
    CONFERE(igual(encaixar(1280, 720, 4.0f / 3), 160, 0, 960, 720));
    CONFERE(igual(encaixar(1920, 1080, 4.0f / 3), 240, 0, 1440, 1080));
    CONFERE(igual(encaixar(1280, 720, 0), 0, 0, 1280, 720));
    CONFERE(igual(encaixar(1280, 720, 480.0f / 272), 5, 0, 1271, 720) || igual(encaixar(1280, 720, 480.0f / 272), 4, 0, 1271, 720));
    CONFERE(igual(encaixar(1280, 720, 2.0f), 0, 40, 1280, 640));
    app::OpcoesVideo o;
    o.filtro = app::Filtro::Fsr;
    CONFERE(planejar(256, 224, 1280, 720, o).fsr && !planejar(1024, 1024, 1280, 720, o).fsr);
    // Mais nitidez = fator maior no RCAS.
    float n[3];
    for (int k = 0; k < 3; k++) { o.nitidez = k; const Plano pl = planejar(256, 224, 1280, 720, o); std::memcpy(&n[k], &pl.rcas.con[0][0], 4); }
    CONFERE(n[0] < n[1] && n[1] < n[2] && n[2] == 1.0f);

    // Imagem dobrada (SNES) e cópia com folga entre as linhas.
    std::vector<uint32_t> px(10 * 6, 0xAAAAAAAA);
    for (int y = 0; y < 6; y++) for (int x = 0; x < 8; x++) px[y * 10 + x] = (uint32_t)(y / 2 * 100 + x / 2);
    const Quadro q{px.data(), 8, 6, 40, FormatoPixel::XRGB8888};
    CONFERE(dobrada(q));
    std::vector<uint32_t> s(12), t(48);
    copiar(q, reinterpret_cast<uint8_t*>(s.data()), true), copiar(q, reinterpret_cast<uint8_t*>(t.data()), false);
    CONFERE(s[0] == 0 && s[3] == 3 && s[4] == 100 && s[11] == 203 && t[8] == 0 && t[17] == 100 && t[47] == 203);
    px[5 * 10 + 7]++;
    CONFERE(!dobrada(q));
}

int main(int argc, char** argv) {
    contas();
    if (argc < 2 || !placa_gl::contexto()) return std::printf("sem OpenGL 4.5: sombreadores pulados; contas: %d falhas\n", falhas), falhas ? 1 : 77;
    Placa p;
    if (!p.abrir(argv[1])) return std::printf("FALHOU: sombreadores não abriram\n"), 1;
    app::OpcoesVideo o;
    o.proporcao = 4.0f / 3;

    // Nítido em escala inteira = pixel inteiro, com a linha 0 em cima e as cores na ordem certa; faixas pretas dos lados.
    Imagem j(320, 240);
    for (int y = 0; y < 240; y++) for (int x = 0; x < 320; x++) { uint8_t* c = j.em(x, y); c[0] = (uint8_t)(x * 7), c[1] = (uint8_t)(y * 5), c[2] = (uint8_t)((x ^ y) * 3), c[3] = 0; }
    o.filtro = app::Filtro::Nitido;
    Imagem r = p.quadro(&j, nullptr, 1280, 720, o);
    int dif = 0;
    for (int y = 0; y < 720; y++)
        for (int x = 0; x < 1280; x++) {
            const uint8_t* s = r.em(x, y);
            if (x < 160 || x >= 1120) { dif += s[0] || s[1] || s[2]; continue; }
            const uint8_t* c = j.em((x - 160) / 3, y / 3);
            for (int n = 0; n < 3; n++) dif += std::abs(s[n] - c[2 - n]) > 1;
        }
    CONFERE(dif == 0);
    // Nítido em escala quebrada: longe da borda, a cor do pixel é exata.
    r = p.quadro(&j, nullptr, 1920, 1080, o);
    dif = 0;
    for (int y = 10; y < 1080; y += 7) for (int x = 240; x < 1680; x += 5) {
        const double u = (x - 240 + 0.5) / 4.5, v = (y + 0.5) / 4.5;
        if (std::fabs(u - std::round(u)) < 0.23 || std::fabs(v - std::round(v)) < 0.23) continue;
        for (int n = 0; n < 3; n++) dif += std::abs(r.em(x, y)[n] - j.em((int)u, (int)v)[2 - n]) > 1;
    }
    CONFERE(dif == 0);

    // FSR 1: mais perto da imagem de verdade que o suave, nas duas telas; e cor lisa continua lisa.
    for (const auto& [tl, ta] : {std::pair{1280, 720}, std::pair{1920, 1080}}) {
        const Retangulo d = encaixar(tl, ta, o.proporcao);
        const Imagem certo = cena(d.l, d.a), pequena = cena(d.l / 3, d.a / 3);
        o.filtro = app::Filtro::Suave;
        const double suave = psnr(p.quadro(&pequena, nullptr, tl, ta, o), certo, d.x);
        o.filtro = app::Filtro::Fsr;
        double f[3];
        for (o.nitidez = 0; o.nitidez < 3; o.nitidez++) f[o.nitidez] = psnr(p.quadro(&pequena, nullptr, tl, ta, o), certo, d.x);
        std::printf("%dx%d: suave %.2f dB; FSR 1 %.2f, %.2f e %.2f dB\n", tl, ta, suave, f[0], f[1], f[2]);
        CONFERE(f[1] > suave + 1.0);
        CONFERE(f[0] != f[2]);
    }
    o.nitidez = 1;
    Imagem lisa(256, 224);
    for (size_t k = 0; k < lisa.px.size(); k += 4) lisa.px[k] = 40, lisa.px[k + 1] = 90, lisa.px[k + 2] = 200, lisa.px[k + 3] = 255;
    r = p.quadro(&lisa, nullptr, 1280, 720, o);
    dif = 0;
    for (int y = 0; y < 720; y++) for (int x = 160; x < 1120; x++) { const uint8_t* s = r.em(x, y); dif += std::abs(s[0] - 200) > 1 || std::abs(s[1] - 90) > 1 || std::abs(s[2] - 40) > 1; }
    CONFERE(dif == 0);

    // Prompt U1 (D-200 a D-204): os filtros novos. Uma imagem de 256×224 com cores e linhas finas.
    {
        Imagem jg(256, 224);
        for (int y = 0; y < 224; y++)
            for (int x = 0; x < 256; x++) {
                uint8_t* c = jg.em(x, y);
                c[0] = (uint8_t)(x), c[1] = (uint8_t)(y + 16), c[2] = (uint8_t)((x / 8 + y / 8) % 2 ? 230 : 60), c[3] = 255;
                if (x % 16 == 0 || y % 16 == 0) c[0] = c[1] = c[2] = 250;
            }
        struct F { app::Filtro f; const char* nome; };
        const F fs[] = {{app::Filtro::Vizinho, "sem"}, {app::Filtro::Nitido, "nitido"}, {app::Filtro::Suave, "suave"}, {app::Filtro::Fsr, "fsr"},
                        {app::Filtro::Linhas, "linhas"}, {app::Filtro::Tubo, "tubo"}, {app::Filtro::TuboLeve, "tubo_leve"}, {app::Filtro::Lcd, "lcd"}};
        const auto hash = [](const Imagem& i) {
            uint64_t h = 1469598103934665603ull;
            for (uint8_t b : i.px) h = (h ^ b) * 1099511628211ull;
            return h;
        };
        const auto luz = [](const Imagem& i, int x, int y) { const uint8_t* c = i.em(x, y); return c[0] + c[1] + c[2]; };
        app::OpcoesVideo v;
        v.proporcao = 4.0f / 3;
        std::map<uint64_t, const char*> vistos;
        std::string hashes;
        for (const F& f : fs) {
            v.filtro = f.f;
            const Imagem a = p.quadro(&jg, nullptr, 1280, 720, v), b = p.quadro(&jg, nullptr, 1280, 720, v);
            const uint64_t h = hash(a);
            CONFERE(h == hash(b));                        // o mesmo quadro dá a mesma imagem
            CONFERE(!vistos.count(h));                    // e cada filtro dá uma imagem diferente
            vistos[h] = f.nome;
            char t[64];
            std::snprintf(t, sizeof t, "%s=%016llx ", f.nome, (unsigned long long)h);
            hashes += t;
            int fora = 0;   // nada fora do lugar da imagem (as faixas dos lados pretas)
            for (int y = 0; y < 720; y += 3) fora += luz(a, 100, y) + luz(a, 1200, y);
            CONFERE(fora == 0);
        }
        if (const char* fotos = std::getenv("RHEMU_FOTOS_FILTROS")) {   // para olhar: um .ppm por filtro, numa cena com curvas
            const Imagem c = cena(256, 224);
            for (const F& f : fs) {
                v.filtro = f.f;
                const Imagem a = p.quadro(&c, nullptr, 1280, 720, v);
                if (FILE* q = std::fopen((std::string(fotos) + "/" + f.nome + ".ppm").c_str(), "wb")) {
                    std::fprintf(q, "P6 1280 720 255\n");
                    for (int y = 719; y >= 0; y--) for (int x = 0; x < 1280; x++) std::fwrite(a.em(x, y), 1, 3, q);
                    std::fclose(q);
                }
            }
        }
        std::printf("hash de cada filtro em 1280x720 (%s): %s\n", reinterpret_cast<const char*>(g::glGetString(GL_RENDERER)), hashes.c_str());
        // Sem filtro em escala inteira (256×224 em 768×672 dentro de 960×720? não: 720/224 não é inteiro) — confere o centro de
        // cada pixel do jogo: a cor exata.
        v.filtro = app::Filtro::Vizinho;
        Imagem r = p.quadro(&jg, nullptr, 1280, 720, v);
        int dif = 0;
        for (int y = 1; y < 720; y += 7) for (int x = 161; x < 1119; x += 5) {
            const int jx = (int)((x - 160 + 0.5) * 256 / 960), jy = (int)((y + 0.5) * 224 / 720);
            for (int n = 0; n < 3; n++) dif += std::abs(r.em(x, y)[n] - jg.em(jx, jy)[2 - n]) > 1;
        }
        CONFERE(dif == 0);
        // Linhas de TV: no meio de cada linha do jogo, claro; entre duas linhas, mais escuro. Mais forte = mais escuro entre elas.
        Imagem lisa2(256, 224);
        for (size_t k = 0; k < lisa2.px.size(); k += 4) lisa2.px[k] = lisa2.px[k + 1] = lisa2.px[k + 2] = 150, lisa2.px[k + 3] = 255;
        int entre[3] = {};
        for (int n = 0; n < 3; n++) {
            v.filtro = app::Filtro::Linhas, v.intensidade = n;
            r = p.quadro(&lisa2, nullptr, 1280, 720, v);
            int meio = 0;
            entre[n] = 9999;
            for (int y = 100; y < 130; y++) meio = std::max(meio, luz(r, 640, y)), entre[n] = std::min(entre[n], luz(r, 640, y));
            CONFERE(meio > 3 * 150 && entre[n] < 3 * 150);
        }
        CONFERE(entre[0] > entre[1] && entre[1] > entre[2]);
        // TV de tubo: os cantos ficam pretos (a tela curva) e a máscara deixa colunas de cores diferentes; a leve não tem cantos.
        v.intensidade = 1, v.filtro = app::Filtro::Tubo;
        r = p.quadro(&lisa2, nullptr, 1280, 720, v);
        CONFERE(luz(r, 162, 1) == 0 && luz(r, 1117, 718) == 0 && luz(r, 640, 360) > 0);
        CONFERE(r.em(640, 360)[0] != r.em(641, 360)[0] || r.em(640, 360)[1] != r.em(641, 360)[1]);
        v.filtro = app::Filtro::TuboLeve;
        r = p.quadro(&lisa2, nullptr, 1280, 720, v);
        CONFERE(luz(r, 162, 2) > 0 && luz(r, 1117, 717) > 0);
        // Tela de portátil: 160×144 (Game Boy) a 5×: a grade entre os pixels é mais escura que o meio deles.
        Imagem gb(160, 144);
        for (size_t k = 0; k < gb.px.size(); k += 4) gb.px[k] = 40, gb.px[k + 1] = 200, gb.px[k + 2] = 120, gb.px[k + 3] = 255;
        v.filtro = app::Filtro::Lcd, v.proporcao = 160.0f / 144;
        r = p.quadro(&gb, nullptr, 1280, 720, v);
        const Retangulo dg = encaixar(1280, 720, v.proporcao);
        const int cx = dg.x + 5 * 50 + 2, cy = 5 * 50 + 2;   // o meio de um pixel do jogo e a borda dele
        CONFERE(luz(r, cx, cy) > luz(r, cx + 2, cy) && luz(r, cx, cy) > luz(r, cx, cy + 2));
        // O OpenGL ES 2 de reserva (video_gl.cpp) com o mesmo tv.glsl: a mesma imagem que o jogo.frag, filtro por filtro.
        if (argc > 2 && p.abrir_gles(placa_gl::ler_fonte((std::string(argv[2]) + "/tv.glsl").c_str()))) {
            v.proporcao = 4.0f / 3, v.intensidade = 1;
            for (const F& f : fs) {
                if (app::filtro_so_deko(f.f)) continue;
                v.filtro = f.f;
                const Imagem a = p.quadro(&jg, nullptr, 1280, 720, v), b = p.quadro_gles(jg, 1280, 720, v);
                long longe = 0;
                for (size_t k = 0; k < a.px.size(); k++) longe += (k & 3) != 3 && std::abs(a.px[k] - b.px[k]) > 2;
                std::printf("OpenGL ES 2, %s: %ld de %zu valores diferentes\n", f.nome, longe, a.px.size() / 4 * 3);
                CONFERE(longe < (long)(a.px.size() / 1000));
            }
        } else {
            std::printf("FALHOU: o tv.glsl não compilou como GLSL ES 1.00 (o OpenGL de reserva)\n");
            falhas++;
        }
        // D-204: o tempo de cada filtro nesta placa (o llvmpipe da nuvem: só para comparar entre eles), com a imagem na tela cheia.
        v.proporcao = 0, v.intensidade = 1;
        std::printf("| Filtro | 1280x720 (ms) | 1920x1080 (ms) |\n");
        for (const F& f : fs) {
            v.filtro = f.f;
            const double a = p.medir(jg, 1280, 720, v, 8), b = p.medir(jg, 1920, 1080, v, 8);
            std::printf("| %s | %.2f | %.2f |\n", f.nome, a, b);
        }
    }

    // Menu por cima: transparente deixa o jogo, meio alfa mistura, opaco cobre; em 1080p a borda não escurece.
    Imagem t(1280, 720);
    for (int y = 100; y < 200; y++) for (int x = 200; x < 400; x++) { uint8_t* c = t.em(x, y); c[0] = c[1] = c[2] = 255, c[3] = x < 300 ? 255 : 128; }
    r = p.quadro(&lisa, &t, 1280, 720, o);
    CONFERE(std::abs(r.em(500, 400)[0] - 200) <= 1 && r.em(250, 150)[2] == 255 && std::abs(r.em(350, 150)[2] - (40 * 127 + 255 * 128) / 255) <= 2);
    CONFERE(r.em(199, 150)[2] < 45 && r.em(200, 150)[2] == 255);
    r = p.quadro(&lisa, &t, 1920, 1080, o);
    int menor = 255;
    for (int x = 290; x < 320; x++) menor = std::min(menor, (int)r.em(x, 225)[2]);
    CONFERE(menor >= 39 && r.em(301, 225)[2] == 255);

    std::printf("vídeo: %s\n", falhas ? "FALHOU" : "ok");
    return falhas ? 1 : 0;
}
