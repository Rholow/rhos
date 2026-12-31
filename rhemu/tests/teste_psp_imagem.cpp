// RH-Emu — PSP: a imagem pelas listas do GE e a rede de segurança dela (D-563 a D-568), com dois programas nossos (tests/dados/psp-imagem.c):
//   1. duas telas, sinal no meio da lista, fim por callback e semáforo e a função 0x469989AD do scePower: a imagem certa, com a thread de vídeo e sem;
//   2. uma placa que não desenha nada: 5 s de preto com listas chegando, e o desenho passa sozinho para o processador, com tudo no log;
//   3. nenhuma lista e a tela preta: o log diz a thread, a função do sistema e o endereço em que a CPU espera.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "../src/core/g3d/g3d.hpp"
#include "../src/core/g3d/lote.hpp"
#include "dados/psp-imagem.hpp"
#include "rhemu/core.hpp"
#include "rhemu/util.hpp"

using namespace rhemu;
namespace {
int falhas = 0;
#define CONFERE(c, ...) ((c) ? (void)0 : (std::printf("FALHOU %s:%d: ", __FILE__, __LINE__), std::printf(__VA_ARGS__), std::printf("\n"), (void)falhas++))
struct Fim final : Saida {
    std::vector<uint32_t> tela;
    uint64_t soma = 1469598103934665603ull;
    void video(const Quadro& q) override {
        tela.resize((size_t)q.largura * q.altura);
        for (unsigned y = 0; y < q.altura; y++) std::memcpy(&tela[(size_t)y * q.largura], static_cast<const uint8_t*>(q.pixels) + y * q.passo, q.largura * 4);
        for (const uint32_t p : tela) soma = (soma ^ p) * 1099511628211ull;
    }
    void audio(const int16_t*, size_t) override {}
    uint32_t px(unsigned x, unsigned y) const { return tela.size() == 480 * 272 ? tela[y * 480 + x] & 0xFFFFFF : ~0u; }
};
struct PlacaCega final : g3d::Desenhista {
    const char* nome() const override { return "placa cega"; }
    void alvo(const g3d::Alvo&) override {}
    void desenhar(const g3d::Estado&, const g3d::Textura&, g3d::Prim, const g3d::Vertice*, uint32_t) override {}
    void terminar() override {}
};
std::string anotado, pasta;
struct Volta { Fim f; bool gravou = false; std::string status; };
template <size_t N> Volta rodar(const uint32_t (&prog)[N], int quadros, std::vector<std::pair<std::string, std::string>> op) {
    Volta v;
    std::string erro;
    const std::string jogo = pasta + "/jogo.elf";
    CONFERE(gravar_atomico(jogo, std::vector<uint8_t>((const uint8_t*)prog, (const uint8_t*)prog + sizeof prog), erro), "%s", erro.c_str());
    Pastas p;
    p.dados = p.saves = pasta;
    auto n = abrir_nucleo("psp", p, erro);
    for (const auto& [k, x] : op) n->definir_opcao(k, x);
    anotado.clear();
    ao_anotar([](const char* l) { anotado += l, anotado += '\n'; });
    if (!n->carregar_jogo(jogo, erro)) CONFERE(false, "não abriu: %s", erro.c_str());
    else
        for (int q = 0; q < quadros && n->parada().empty(); q++) n->rodar_quadro(v.f), v.gravou |= n->ficou_no_processador();
    CONFERE(n->parada().empty(), "%s", n->parada().c_str());
    v.status = n->status();
    ao_anotar(nullptr);
    return v;
}
bool tem(const char* s) { return anotado.find(s) != std::string::npos; }
}  // namespace

int main(int argc, char** argv) {
    pasta = argc > 1 ? argv[1] : "tmp-psp-imagem";
    std::filesystem::remove_all(pasta);
    std::filesystem::create_directories(pasta);
    // ---- 1. a imagem, igual com e sem a thread de vídeo
    uint64_t soma[2];
    for (const char* t : {"0", "1"}) {
        const Volta v = rodar(kPspImagem, 90, {{"video3d", "processador"}, {"video_thread", t}, {"rede_imagem", "1"}});
        soma[*t - '0'] = v.f.soma;
        CONFERE(v.f.px(470, 20) == 0x204080, "thread de vídeo %s: fundo %06x (vermelho = algo não veio como no PSP)\n%s%s", t, (unsigned)v.f.px(470, 20), v.status.c_str(), anotado.c_str());
        CONFERE(tem("PSP 1 s: processador | mostrou 040") && tem("8888, passo 512: com imagem"), "log:\n%s", anotado.c_str());
        CONFERE(!tem("tela preta") && v.status.find("faltam") == std::string::npos, "não devia avisar nada:\n%s%s", anotado.c_str(), v.status.c_str());
    }
    CONFERE(soma[0] == soma[1], "a thread de vídeo muda a imagem");
    std::printf("listas do GE, sinal, callback de fim e scePower: imagem certa, com e sem a thread de vídeo\n");
    // ---- 2. a placa que não desenha
    g3d::fabrica_de_teste = []() -> std::unique_ptr<g3d::Desenhista> { return std::make_unique<PlacaCega>(); };
    for (const char* t : {"0", "1"}) {
        const Volta v = rodar(kPspImagem, 1100, {{"video_thread", t}, {"rede_imagem", "1"}});
        CONFERE(tem("PSP 1 s: placa") && tem("PSP 5 s: placa") && tem("TODA PRETA"), "log:\n%s", anotado.c_str());
        CONFERE(tem("o desenho passou para o processador") && tem("provando a placa de novo") && tem("este jogo fica nele"), "a troca não aconteceu:\n%s", anotado.c_str());
        CONFERE(v.gravou && v.f.px(470, 20) == 0x204080, "fim: gravou %d, fundo %06x", v.gravou, (unsigned)v.f.px(470, 20));
    }
    std::printf("placa que não desenha: passou sozinho para o processador, com a imagem\n");
    // ---- 3. a CPU parada, sem listas
    {
        rodar(kPspPara, 330, {{"video3d", "processador"}, {"rede_imagem", "1"}});
        CONFERE(tem("5 s de tela preta, sem nenhuma lista do GE") && tem("espera semáforo") && tem("\"lista pronta\"") && tem("sceKernelWaitSema, chamada de 088"), "log:\n%s", anotado.c_str());
        std::printf("CPU parada: %s\n", anotado.substr(anotado.find("PSP: thread"), 200).c_str());
    }
    g3d::fabrica_de_teste = nullptr;
    std::filesystem::remove_all(pasta);
    std::printf("teste_psp_imagem: %s\n", falhas ? "FALHOU" : "tudo certo");
    return falhas ? 1 : 0;
}
