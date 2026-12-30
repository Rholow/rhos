// RH-Emu — o PS2 inteiro com um disco nosso (S6): monta uma ISO com um programa do EE e um módulo de som do IOP
// (dados/ps2-disco.c e ps2-som.c), abre pelo mesmo núcleo do app e confere a imagem ponto a ponto, a frequência do som,
// o controle, a leitura do disco e que nada muda entre o tradutor, o interpretador, a thread da VU1 e a placa de vídeo.
// Uso: teste_ps2_disco <pasta temporária> [gs.comp: também na placa de vídeo] [--ver arquivo.ppm]
#include <chrono>
#include <cmath>
#include <filesystem>

#include "consoles.hpp"
#include "dados/ps2-camadas.hpp"
#include "dados/ps2-carga.hpp"
#include "disco_ps2.hpp"
#ifdef RHEMU_TEM_EGL
#include "placa_gl.hpp"
#endif

using namespace consoles;
namespace fs = std::filesystem;

namespace {
double tom(const std::vector<int16_t>& s, size_t ini, size_t n, int canal, double hz) {
    if (s.size() < 2 * (ini + n)) return 0;
    const double w = 2 * 3.14159265358979 * hz / 48000, c = 2 * std::cos(w);
    double a = 0, b = 0, e = 1e-9;
    for (size_t k = 0; k < n; k++) {
        const double x = s[2 * (ini + k) + (size_t)canal], t = x + c * a - b;
        b = a, a = t, e += x * x;
    }
    return 2 * (a * a + b * b - c * a * b) / (e * (double)n);
}
struct Fim final : rhemu::Saida {
    std::vector<uint32_t> tela;
    unsigned l = 0, a = 0;
    std::vector<int16_t> som;
    uint64_t soma = 1469598103934665603ull;   // de todas as telas
    void video(const rhemu::Quadro& q) override {
        l = q.largura, a = q.altura, tela.resize((size_t)l * a);
        for (unsigned y = 0; y < a; y++) std::memcpy(&tela[(size_t)y * l], static_cast<const uint8_t*>(q.pixels) + y * q.passo, l * 4);
        for (const uint32_t p : tela) soma = (soma ^ p) * 1099511628211ull;
    }
    void audio(const int16_t* p, size_t n) override { som.insert(som.end(), p, p + 2 * n); }
};
std::string iso, raiz;
struct Volta { Fim f; std::string texto, status, parada; };
Volta rodar(const Opcoes& op, int quadros) {
    rhemu::Pastas p;
    p.bios = raiz + "/bios", p.saves = raiz + "/saves", p.dados = raiz + "/dados";
    std::string erro;
    Volta v;
    auto n = rhemu::abrir_nucleo("ps2", p, erro);
    for (const auto& [k, x] : op) n->definir_opcao(k, x);
    if (!n->carregar_jogo(iso, erro)) { CONFERE(false, "não abriu: %s", erro.c_str()); return v; }
    for (int q = 0; q < quadros && n->parada().empty(); q++) {
        rhemu::Entrada e;
        if (q >= 40 && q < 50) e.jogador[0].botoes = 1u << rhemu::BotaoB;
        n->definir_entrada(e), n->rodar_quadro(v.f);
    }
    v.parada = n->parada(), v.status = n->status();
    n->definir_opcao("teste", "1"), v.texto = n->status();
    return v;
}
std::unique_ptr<rhemu::Core> novo(const Opcoes& op) {
    rhemu::Pastas p;
    p.bios = raiz + "/bios", p.saves = raiz + "/saves", p.dados = raiz + "/dados";
    std::string erro;
    auto n = rhemu::abrir_nucleo("ps2", p, erro);
    for (const auto& [k, x] : op) n->definir_opcao(k, x);
    CONFERE(n->carregar_jogo(iso, erro), "não abriu: %s", erro.c_str());
    return n;
}
void andar(rhemu::Core& n, Fim& f, int de, int ate) {
    for (int q = de; q < ate && n.parada().empty(); q++) {
        rhemu::Entrada e;
        if (q >= 40 && q < 50) e.jogador[0].botoes = 1u << rhemu::BotaoB;
        n.definir_entrada(e), n.rodar_quadro(f);
    }
}
// Estado salvo no meio do jogo (D-119): dali para a frente, tela e som têm de sair iguais no mesmo console, noutro recém-aberto
// e no que tem a thread da VU1. Um estado estragado é recusado e o jogo segue como estava.
void estados(const char* nome, const Opcoes& op, const Opcoes& outra) {
    constexpr int kDe = 45, kAte = 72;
    auto n = novo(op);
    Fim antes, certo, mesmo, noutro;
    andar(*n, antes, 0, kDe);
    std::vector<uint8_t> s, s2;
    const auto t0 = std::chrono::steady_clock::now();
    CONFERE(n->salvar_estado(s), "%s: não salvou", nome);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    andar(*n, certo, kDe, kAte);
    CONFERE(n->carregar_estado(s), "%s: não carregou", nome);
    CONFERE(n->salvar_estado(s2) && s2 == s, "%s: salvar, carregar e salvar deu outro estado (%zu e %zu bytes)", nome, s.size(), s2.size());
    andar(*n, mesmo, kDe, kAte);
    CONFERE(mesmo.soma == certo.soma && mesmo.som == certo.som && mesmo.tela == certo.tela, "%s: no mesmo console saiu diferente (tela %d, som %d)", nome, mesmo.soma == certo.soma, mesmo.som == certo.som);
    auto m = novo(outra);
    andar(*m, antes, 0, 7);
    CONFERE(m->carregar_estado(s), "%s: não carregou noutro console", nome);
    andar(*m, noutro, kDe, kAte);
    CONFERE(noutro.soma == certo.soma && noutro.som == certo.som, "%s: noutro console saiu diferente (tela %d, som %d)", nome, noutro.soma == certo.soma, noutro.som == certo.som);
    // Cortado, com lixo no fim e com a forma trocada.
    CONFERE(m->carregar_estado(s), "%s", nome);
    Fim depois;
    for (int k = 0; k < 4; k++) {
        std::vector<uint8_t> r = s;
        if (k == 0) r.resize(r.size() / 2);
        else if (k == 1) r.push_back(0);
        else if (k == 2) r[22] ^= 1;
        else r.resize(6);
        CONFERE(!m->carregar_estado(r), "%s: aceitou um estado estragado (%d)", nome, k);
    }
    andar(*m, depois, kDe, kAte);
    CONFERE(depois.soma == certo.soma && depois.som == certo.som, "%s: o estado recusado mexeu no jogo", nome);
    std::printf("estado (%s): %.1f MB, salvo em %.1f ms, igual ao carregar\n", nome, (double)s.size() / 1048576, ms);
}
uint32_t px(const Fim& f, unsigned x, unsigned y) { return x < f.l && y < f.a ? f.tela[y * f.l + x] & 0xFFFFFF : ~0u; }
int longe(uint32_t a, uint32_t b) { int m = 0; for (int s = 0; s < 24; s += 8) m = std::max(m, std::abs((int)(a >> s & 255) - (int)(b >> s & 255))); return m; }
// Um módulo do IOP que se chama "padman" por dentro e, se rodar, não acaba nunca: como o de verdade, sem o chip que ele espera.
std::vector<uint8_t> falso_padman() {
    std::vector<uint8_t> d(1024);
    const auto w = [&](size_t o, uint32_t v) { std::memcpy(&d[o], &v, 4); };
    w(0, 0x464C457F), w(4, 0x00010101), w(16, 0x0008FF80), w(20, 1), w(24, 0), w(28, 52), w(36, 0x20924001), w(40, 32u << 16 | 52), w(44, 2 | 40u << 16);
    w(52, 0x70000080), w(56, 128), w(68, 64), w(72, 64), w(76, 4), w(80, 4);
    w(84, 1), w(88, 256), w(100, 64), w(104, 64), w(108, 7), w(112, 16);
    w(128, ~0u), std::memcpy(&d[128 + 26], "padman", 7);
    w(256, 0x1000FFFF);   // b .
    return d;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    std::string ver, comp;
    for (int k = 2; k < argc; k++) if (std::string(argv[k]) == "--ver" && k + 1 < argc) ver = argv[++k]; else comp = argv[k];
    raiz = argv[1], iso = raiz + "/jogos/disco.iso";
    fs::remove_all(raiz), fs::create_directories(raiz + "/jogos"), fs::create_directories(raiz + "/bios");
    std::string erro;
    CONFERE(rhemu::gravar_atomico(iso, disco_ps2::montar_iso(), erro), "%s", erro.c_str());
    const int kQuadros = 90;
    const Volta a = rodar({{"video3d", "processador"}, {"vu_thread", "0"}}, kQuadros);
    std::printf("%s%s\n", a.texto.c_str(), a.status.c_str());
    if (!ver.empty()) {
        FILE* f = std::fopen(ver.c_str(), "wb");
        std::fprintf(f, "P6\n%u %u\n255\n", a.f.l, a.f.a);
        for (const uint32_t p : a.f.tela) std::fputc((int)(p >> 16 & 255), f), std::fputc((int)(p >> 8 & 255), f), std::fputc((int)(p & 255), f);
        std::fclose(f);
    }
    CONFERE(a.parada.empty(), "parou: %s", a.parada.c_str());
    CONFERE(a.texto == "programa\nsom.irx certo\nquadros\ncontrole 4000\ncontrole 0000\n", "o programa escreveu:\n%s", a.texto.c_str());
    // ---- imagem
    CONFERE(a.f.l == 640 && a.f.a == 448, "tela de %u×%u", a.f.l, a.f.a);
    CONFERE(px(a.f, 600, 20) == 0x102040, "fundo %06X", (unsigned)px(a.f, 600, 20));
    // Branco com metade da força sobre o fundo: (255 - c) * 64 / 128 + c, para baixo.
    CONFERE(px(a.f, 40, 40) == 0x878F9F, "quadrado transparente %06X", (unsigned)px(a.f, 40, 40));
    // Textura: um ponto por texel, com a cor da tabela.
    int certos = 0;
    for (int i = 0; i < 64; i++) {
        const int y = 9;
        const uint32_t v = (uint32_t)((i >> 3 ^ y >> 3) & 1 ? i << 2 : 255 - (y << 2)), c = v << 16 | (255 - v) << 8 | v >> 1;
        certos += longe(px(a.f, (unsigned)i + 128, 368 + (unsigned)y), c) <= 1;
    }
    CONFERE(certos == 64, "textura: %d de 64 pontos certos", certos);
    // O cubo: ocupa o meio da tela com pelo menos duas faces, e gira.
    size_t cheios = 0;
    std::map<uint32_t, int> faces;
    for (unsigned y = 100; y < 360; y++) for (unsigned x = 230; x < 640; x++) if (const uint32_t p = px(a.f, x, y); p != 0x102040) cheios++, faces[(p >> 7 & 1) | (p >> 14 & 2) | (p >> 21 & 4)]++;
    CONFERE(cheios > 20000 && cheios < 90000, "o cubo ocupa %zu pontos", cheios);
    CONFERE(px(a.f, 320, 224) != 0x102040, "o cubo não está no meio da tela");
    CONFERE(faces.size() >= 2, "o cubo só tem %zu cor(es)", faces.size());
    // ---- som: 60 quadros depois do começo, já firme
    const size_t ini = 48000 / 2, n = 48000 / 2;
    CONFERE(std::abs((double)a.f.som.size() / 2 - kQuadros * 48000 / 59.94) < 900, "som: %zu amostras", a.f.som.size() / 2);
    const double e0 = tom(a.f.som, ini, n, 0, 48000.0 / 28), d0 = tom(a.f.som, ini, n, 1, 48000.0 / 56);
    CONFERE(e0 > 0.95 && d0 > 0.95, "tons: esquerda %.3f, direita %.3f", e0, d0);
    CONFERE(tom(a.f.som, ini, n, 0, 48000.0 / 56) < 0.01 && tom(a.f.som, ini, n, 1, 48000.0 / 28) < 0.02, "um lado vazou no outro");
    int16_t pico = 0;
    for (size_t k = 2 * ini; k < a.f.som.size(); k++) pico = std::max(pico, a.f.som[k]);
    CONFERE(pico > 500, "som baixo demais: %d", pico);
    std::printf("imagem e som: certos (tons %.3f e %.3f, pico %d)\n", e0, d0, pico);

    // ---- os mesmos quadros e o mesmo som por outros caminhos
    const auto igual = [&](const char* nome, const Volta& b) {
        const bool q = b.f.soma == a.f.soma, s = b.f.som == a.f.som, t = b.texto == a.texto;
        CONFERE(q && s && t && b.parada.empty(), "%s: tela %d, som %d, texto %d %s", nome, q, s, t, b.parada.c_str());
        std::printf("%s: %s\n", nome, q && s && t ? "igual" : "DIFERENTE");
    };
    igual("EE comparado com o interpretador a cada fatia", rodar({{"video3d", "processador"}, {"vu_thread", "0"}, {"comparar", "1"}}, kQuadros));
    const Opcoes fio = {{"video3d", "processador"}, {"vu_thread", "1"}, {"cache", raiz + "/cache"}, {"thread", "1"}};
    const Volta f1 = rodar(fio, kQuadros), f2 = rodar(fio, kQuadros), f3 = rodar(fio, kQuadros);
    // Com a thread, o fim de cada DMA da VU1 tem outra hora marcada: a animação pode andar um quadro fora, mas é sempre a mesma.
    CONFERE(f1.f.soma == f2.f.soma && f2.f.soma == f3.f.soma && f1.f.som == f2.f.som && f2.f.som == f3.f.som, "a thread da VU1 mudou o resultado de uma vez para outra");
    igual("VU1 e GS na thread deles, com o cache em disco", f1);
    std::printf("%s", f3.status.c_str());
    const Opcoes so = {{"video3d", "processador"}, {"vu_thread", "0"}}, com = {{"video3d", "processador"}, {"vu_thread", "1"}};
    estados("sem a thread", so, so), estados("com a thread", com, com);
#ifdef RHEMU_TEM_EGL
    if (!comp.empty()) {
        static std::string fonte;
        fonte = placa_gl::ler_fonte(comp.c_str());
        if (!placa_gl::contexto()) std::printf("sem OpenGL 4.5: a parte da placa foi pulada\n");
        else {
            rhemu::ps2::fabrica_gs_de_teste = []() -> std::unique_ptr<rhemu::ps2::Desenhista> {
                auto g = std::make_unique<placa_gl::GlGs>();
                return g->abrir(fonte) ? rhemu::ps2::desenhista_por_lote(std::move(g)) : nullptr;
            };
            estados("GS na placa", {{"vu_thread", "1"}}, {{"vu_thread", "1"}});
            const Volta g = rodar({{"vu_thread", "0"}}, kQuadros);
            CONFERE(g.status.find("GS: OpenGL") != std::string::npos, "não usou a placa");
            size_t dif = 0;
            for (size_t k = 0; k < a.f.tela.size() && k < g.f.tela.size(); k++) dif += longe(a.f.tela[k], g.f.tela[k]) > 1;
            CONFERE(g.f.tela.size() == a.f.tela.size() && dif < 30 && g.f.som == a.f.som, "placa de vídeo: %zu pontos diferentes", dif);
            std::printf("GS na placa de vídeo: %zu pontos diferentes\n", dif);
        }
    }
#endif
    // ---- a partida de um jogo comercial (D-435 e D-436): cada linha era um ponto onde o jogo girava para sempre com a tela preta
    {
        CONFERE(rhemu::gravar_atomico(iso, disco_ps2::montar_iso(kPs2Carga, std::size(kPs2Carga), falso_padman(), kPs2Sio2, std::size(kPs2Sio2)), erro), "%s", erro.c_str());
        const char* const certo = "carga\nIOP reiniciado\nversao 3000....\nabriu 1\nleu 100\ndado 464c457f\ntamanho 400\nfechou 0\nachou 10400\nachou 10400\nachou 10400\nmultitap 0\n"
                                  "DMA na fila\nmodulo da memoria certo\nSIO2 790f41\npronto 2\npausa certa\nninguem desligou\nlinha certa\ntela ligada\n";
        for (const char* fio : {"0", "1"}) {
            const Volta c = rodar({{"video3d", "processador"}, {"vu_thread", fio}}, 150);
            CONFERE(c.texto == certo, "partida: o programa escreveu:\n%s", c.texto.c_str());
            CONFERE(c.parada.empty() && c.f.l == 640 && c.f.a == 224 && px(c.f, 300, 100) == 0x204080, "partida: tela %u×%u, %06X\n%s", c.f.l, c.f.a, (unsigned)px(c.f, 300, 100), c.status.c_str());
        }
        std::printf("partida de um jogo comercial: certa, até a tela ligada\n");
    }
    // ---- as camadas de tela cheia, do jeito dos jogos (D-373): a tela aparece, igual com e sem a thread, e na placa
    CONFERE(rhemu::gravar_atomico(iso, disco_ps2::montar_iso(kPs2Camadas, std::size(kPs2Camadas)), erro), "%s", erro.c_str());
    const auto t0 = std::chrono::steady_clock::now();
    const Volta c = rodar({{"video3d", "processador"}, {"vu_thread", "0"}}, 24);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 24;
    std::map<uint32_t, int> cores;
    for (const uint32_t p : c.f.tela) cores[p]++;
    CONFERE(c.parada.empty() && c.f.l == 640 && c.f.a == 448 && cores.size() > 5000, "camadas: %u×%u, %zu cores %s", c.f.l, c.f.a, cores.size(), c.parada.c_str());
    CONFERE(c.status.find("Tela: ligada") != std::string::npos, "camadas: %s", c.status.c_str());
    std::printf("camadas: %zu cores na tela, %.1f ms por quadro pelo processador\n", cores.size(), ms);
    CONFERE(rodar({{"video3d", "processador"}, {"vu_thread", "1"}}, 24).f.tela == c.f.tela, "camadas: a thread mudou a tela");
#ifdef RHEMU_TEM_EGL
    if (rhemu::ps2::fabrica_gs_de_teste) {
        const Volta g = rodar({{"vu_thread", "0"}}, 24);
        size_t dif = 0;
        for (size_t k = 0; k < c.f.tela.size() && k < g.f.tela.size(); k++) dif += longe(c.f.tela[k], g.f.tela[k]) > 4;
        CONFERE(g.status.find("GS: OpenGL") != std::string::npos && g.f.tela.size() == c.f.tela.size() && dif < 300, "camadas na placa: %zu pontos diferentes", dif);
        std::printf("camadas na placa: %zu pontos diferentes\n", dif);
    }
#endif
    fs::remove_all(raiz);
    std::printf(falhas ? "%d falha(s)\n" : "teste_ps2_disco: tudo certo\n", falhas);
    return falhas != 0;
}
