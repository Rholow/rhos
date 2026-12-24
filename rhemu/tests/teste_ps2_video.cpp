// RH-Emu — os vídeos do PS2 no console inteiro (D-118): um disco nosso com um programa do EE (dados/ps2-video.c) que toca
// dois vídeos livres pela IPU, como os jogos. Confere a soma de cada quadro com a mesma conta feita aqui (o mesmo
// tocador, com a IPU sozinha), a imagem que o CSC pôs na tela e que nada muda no interpretador e com a thread.
// Uso: teste_ps2_video <pasta temporária>
#include <filesystem>

#include "../src/core/ps2/ipu.hpp"
#include "consoles.hpp"
#include "dados/ipu-video.hpp"
#include "dados/ps2-video.hpp"
#include "disco_ps2.hpp"

using namespace consoles;
namespace fs = std::filesystem;
namespace {
typedef uint8_t u8;
typedef uint32_t u32;
typedef int16_t s16;
constexpr int TL = 96, TA = 64;
rhemu::ps2::Ipu ipu;
const uint8_t* de = nullptr;
size_t resta = 0;
uint8_t* destino = nullptr;
uint32_t falta = 0;
void dar() { const uint32_t n = ipu.receber(de, (uint32_t)resta / 16); de += n * 16, resta -= n * 16; }
void andar() {
    for (int k = 0; (ipu.ocupada() || falta) && k < 100000; k++) {
        dar(), ipu.rodar();
        const uint32_t n = ipu.entregar(destino, falta);
        destino += n * 16, falta -= n;
    }
}
void ipu_cmd(u32 v) { ipu.comando(v); }
u32 ipu_resp() { andar(); return ipu.ler(0); }
void ipu_ctrl(u32 v) { ipu.controle(v); }
u32 ipu_bp() { return ipu.ler(0x20); }
u32 ipu_fim() { return ipu.ler(0x10); }
void ipu_pegar(void* d, u32 n) { destino = static_cast<uint8_t*>(d), falta = n / 16; }
void ipu_chegou() { andar(); }
#include "dados/ipu-tocador.h"
constexpr uint8_t kMatriz[128] = {8,  16, 16, 19, 16, 19, 22, 22, 22, 22, 22, 22, 26, 24, 26, 27, 27, 27, 26, 26, 26, 26, 27, 27, 27, 29, 29, 29, 34, 34, 34, 29,
                                  29, 29, 27, 27, 29, 29, 32, 32, 34, 34, 37, 38, 37, 35, 35, 34, 35, 38, 38, 40, 40, 40, 48, 48, 46, 46, 56, 56, 58, 69, 69, 83,
                                  16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16,
                                  16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16, 16};
Quadro ultimo;
std::string tocar(const char* nome, const uint32_t* v, size_t n) {
    ipu.reiniciar(), de = kMatriz, resta = 128;
    ipu_cmd(5u << 28), ipu_resp(), ipu_cmd(5u << 28 | 1u << 27), ipu_resp();
    ipu_cmd(0), ipu_resp();
    de = reinterpret_cast<const uint8_t*>(v), resta = n;
    t_iniciar();
    std::string s;
    const auto soma = [&](int q) {
        uint32_t h = 2166136261u;
        const u8* b = tq[q].y;
        for (size_t k = 0; k < sizeof tq[0]; k++) h = (h ^ b[k]) * 16777619u;
        char l[40];
        std::snprintf(l, sizeof l, "%s %08x\n", nome, h);
        s += l;
    };
    for (int c = -1, q; (q = t_quadro(&c)) != -2;) if (q >= 0) soma(q);
    soma(t.depois), ultimo = tq[t.depois];
    return s;
}
struct Fim final : rhemu::Saida {
    std::vector<uint32_t> tela;
    unsigned l = 0, a = 0;
    void video(const rhemu::Quadro& q) override {
        l = q.largura, a = q.altura, tela.resize((size_t)l * a);
        for (unsigned y = 0; y < a; y++) std::memcpy(&tela[(size_t)y * l], static_cast<const uint8_t*>(q.pixels) + y * q.passo, l * 4);
    }
    void audio(const int16_t*, size_t) override {}
};
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const std::string raiz = argv[1], iso = raiz + "/jogos/video.iso";
    fs::remove_all(raiz), fs::create_directories(raiz + "/jogos");
    std::string erro;
    CONFERE(rhemu::gravar_atomico(iso, disco_ps2::montar_iso(kPs2Video, std::size(kPs2Video)), erro), "%s", erro.c_str());
    std::string certo = tocar("campos", kVideoCampos, sizeof kVideoCampos);
    certo += tocar("mpeg1", kVideoMpeg1, sizeof kVideoMpeg1) + "fim\n";
    std::vector<uint32_t> primeira;
    for (const Opcoes& op : {Opcoes{{"vu_thread", "0"}}, Opcoes{{"vu_thread", "0"}, {"comparar", "1"}}, Opcoes{{"vu_thread", "1"}, {"cache", raiz + "/cache"}}}) {
        rhemu::Pastas p;
        p.bios = raiz + "/bios", p.saves = raiz + "/saves", p.dados = raiz + "/dados";
        auto n = rhemu::abrir_nucleo("ps2", p, erro);
        n->definir_opcao("video3d", "processador"), n->definir_opcao("teste", "1");
        for (const auto& [k, v] : op) n->definir_opcao(k, v);
        if (!n->carregar_jogo(iso, erro)) { CONFERE(false, "não abriu: %s", erro.c_str()); break; }
        Fim f;
        std::string t;
        int q = 0;
        for (; q < 240 && n->parada().empty() && t.find("fim\n") == std::string::npos; q++) n->rodar_quadro(f), t = n->status();
        for (int k = 0; k < 3; k++) n->rodar_quadro(f);
        CONFERE(n->parada().empty(), "parou: %s", n->parada().c_str());
        CONFERE(t == certo, "o programa escreveu:\n%s\nera para ser:\n%s", t.c_str(), certo.c_str());
        // O último quadro na tela, pela conta de cores da IPU.
        int errados = 0;
        CONFERE(f.l == 640 && f.a == 448, "tela de %u×%u", f.l, f.a);
        for (int y = 0; y < TA && f.l == 640; y++) for (int x = 0; x < TL; x++) {
            const int l = 0x95 * std::max(0, ultimo.y[y * TL + x] - 16) >> 6, i = (y >> 1) * TL / 2 + (x >> 1), u = ultimo.c[0][i] - 128, v = ultimo.c[1][i] - 128;
            const auto c = [](int k) { return (uint32_t)std::clamp((k + 1) >> 1, 0, 255); };
            const uint32_t r = c(l + (0xCC * v >> 6)) << 16 | c(l + (-0x68 * v >> 6) + (-0x32 * u >> 6)) << 8 | c(l + (0x102 * u >> 6));
            errados += (f.tela[(size_t)(192 + y) * 640 + 272 + (size_t)x] & 0xFFFFFF) != r;
        }
        CONFERE(!errados, "%d pontos da tela diferentes", errados);
        if (primeira.empty()) primeira = f.tela;
        CONFERE(primeira == f.tela, "a tela mudou com outro jeito de rodar");
        std::printf("dois vídeos em %d quadros do console: iguais\n", q);
    }
    // ---- estado salvo no meio dos vídeos: a cada quadro do console, salva, religa e carrega
    {
        rhemu::Pastas p;
        p.bios = raiz + "/bios", p.saves = raiz + "/saves", p.dados = raiz + "/dados";
        auto n = rhemu::abrir_nucleo("ps2", p, erro);
        n->definir_opcao("video3d", "processador"), n->definir_opcao("teste", "1"), n->definir_opcao("vu_thread", "0");
        CONFERE(n->carregar_jogo(iso, erro), "%s", erro.c_str());
        Fim f;
        std::string t;
        std::vector<uint8_t> s;
        for (int q = 0; q < 60 && t.find("fim\n") == std::string::npos; q++) {
            n->rodar_quadro(f), t += n->status();
            CONFERE(n->salvar_estado(s), "não salvou no quadro %d", q);
            n->reiniciar();
            CONFERE(n->carregar_estado(s), "não carregou no quadro %d", q);
        }
        for (int k = 0; k < 3; k++) n->rodar_quadro(f);
        CONFERE(t == certo && f.tela == primeira, "com estados no meio do vídeo saiu diferente:\n%s", t.c_str());
        std::printf("vídeo com estado salvo e carregado a cada quadro: igual\n");
    }
    fs::remove_all(raiz);
    std::printf(falhas ? "%d falha(s)\n" : "teste_ps2_video: tudo certo\n", falhas);
    return falhas != 0;
}
