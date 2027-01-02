// RH-Emu — as buscas na memória do kernel do PS2 que um jogo faz antes de ligar o SIF (Prompt P1, D-625 em diante), com programas nossos
// (dados/ps2-kernel.c, uma variante por programa) num disco montado na hora: a tabela de chamadas do sistema achada pelo endereço das
// funções do jogo (o caso do Budokai 3), o detector de laço sem saída, o ps2-preso.txt e a saída de segurança.
// Uso: teste_ps2_kernel <pasta temporária> [número da variante] [--ver: escreve o log e o ps2-preso.txt de cada uma]
#include <filesystem>

#include "consoles.hpp"
#include "dados/ps2-kernel.hpp"
#include "disco_ps2.hpp"
#include "rhemu/util.hpp"

using namespace consoles;
namespace fs = std::filesystem;

namespace {
struct Fim final : rhemu::Saida {
    std::vector<uint32_t> tela;
    unsigned l = 0, a = 0;
    void video(const rhemu::Quadro& q) override {
        if (!q.pixels) return;
        l = q.largura, a = q.altura, tela.resize((size_t)l * a);
        for (unsigned y = 0; y < a; y++) std::memcpy(&tela[(size_t)y * l], static_cast<const uint8_t*>(q.pixels) + y * q.passo, l * 4);
    }
    void audio(const int16_t*, size_t) override {}
    bool ligada() const { return l == 640 && a == 448 && (tela[200 * 640 + 300] & 0xFFFFFF) == 0x204080; }
};
std::string raiz, anotado;
struct Volta { std::string texto, log, preso, parada; bool ligada = false; int quadro = -1; };

Volta rodar(const uint32_t* prog, size_t n, const Opcoes& op, int limite) {
    Volta v;
    std::string erro;
    const std::string iso = raiz + "/jogos/disco.iso", preso = raiz + "/ps2-preso.txt";
    fs::remove(preso), fs::remove(raiz + "/comparacao-ps2-preso.txt");
    CONFERE(rhemu::gravar_atomico(iso, disco_ps2::montar_iso(prog, n), erro), "%s", erro.c_str());
    rhemu::Pastas p;
    p.bios = raiz + "/bios", p.saves = raiz + "/saves", p.dados = raiz + "/dados";
    auto c = rhemu::abrir_nucleo("ps2", p, erro);
    anotado.clear();
    rhemu::ao_anotar([](const char* l) { anotado += l, anotado += '\n'; });
    for (const auto& [k, x] : op) c->definir_opcao(k, x);
    c->definir_opcao("rede_imagem", "1");
    if (!c->carregar_jogo(iso, erro)) { CONFERE(false, "não abriu: %s", erro.c_str()); return v; }
    Fim f;
    for (int q = 0, mais = 70; q < limite && mais && c->parada().empty(); q++) {
        c->rodar_quadro(f);
        if (f.ligada() && v.quadro < 0) v.quadro = q;
        if (v.quadro >= 0) mais--;   // mais um segundo, para as linhas que saem de segundo em segundo
    }
    // Um estado de antes da D-626, com a memória do kernel vazia, ganha a tabela; e o de um jogo que passou pela saída de segurança volta com
    // a página reservada ainda protegida.
    if (v.quadro >= 0) {
        uint8_t* ram = const_cast<uint8_t*>(c->memoria_conquistas()[0].p);
        uint32_t par, isca;
        std::memcpy(&isca, ram + 0x78000, 4);
        std::vector<uint8_t> antigo(ram + 0x2F0, ram + 0x300), d;
        std::memset(ram + 0x2F0, 0, 16), std::memset(ram + 0x11F80, 0, 0x400);
        CONFERE(c->salvar_estado(d) && c->carregar_estado(d), "o estado não voltou");
        std::memcpy(&par, ram + 0x2F0, 4);
        CONFERE(par && !std::memcmp(antigo.data(), ram + 0x2F0, 16), "a tabela das chamadas não voltou: %08x", par);
        std::memcpy(&par, ram + 0x11F80 + 4 * 0x7F, 4);
        CONFERE(par == 0x800137F0, "a entrada da chamada 7F: %08x", par);
        for (int q = 0; q < 3; q++) c->rodar_quadro(f);
        CONFERE(c->parada().empty() && f.ligada(), "o console parou depois do estado: %s", c->parada().c_str());
        CONFERE((isca == 0x14C) == (anotado.find("saída de segurança") != std::string::npos), "página reservada: %08x", isca);
    }
    rhemu::ao_anotar(nullptr);
    v.ligada = f.ligada(), v.parada = c->parada(), v.log = anotado;
    c->definir_opcao("teste", "1"), v.texto = c->status();
    std::vector<uint8_t> d;
    if (fs::exists(preso) && rhemu::ler_arquivo(preso, d, erro)) v.preso.assign(d.begin(), d.end());
    CONFERE(fs::exists(preso) == fs::exists(raiz + "/comparacao-ps2-preso.txt"), "a cópia para o RH Transfer");
    CONFERE(v.preso.size() <= 64u << 10, "ps2-preso.txt com %zu bytes", v.preso.size());
    return v;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const bool ver = std::string(argv[argc - 1]) == "--ver";
    const int so = argc > 2 && std::isdigit((unsigned char)*argv[2]) ? std::atoi(argv[2]) : -1;
    raiz = argv[1];
    fs::remove_all(raiz), fs::create_directories(raiz + "/jogos"), fs::create_directories(raiz + "/bios");

    struct Caso { const char* nome; const uint32_t* prog; size_t n; const char* texto; bool preso; };
    const Caso casos[] = {
        {"controle, sem busca", kPs2Kernel0, std::size(kPs2Kernel0), "tela ligada\n", false},
        {"a tabela pelas funções do jogo (Budokai 3)", kPs2Kernel1, std::size(kPs2Kernel1), "tabela certa\nremendo certo\ntela ligada\n", false},
        {"a tabela pela FindAddress do kernel", kPs2Kernel2, std::size(kPs2Kernel2), "tabela certa\nchamadas certas\noriginal certa\nnova certa\ncopia certa\nleituras certas\nrelógios certos\ntela ligada\n", false},
        {"código do kernel, palavras exatas", kPs2Kernel3, std::size(kPs2Kernel3), "passou da busca\nchamada certa\ntela ligada\n", true},
        {"código do kernel, valor e máscara", kPs2Kernel4, std::size(kPs2Kernel4), "passou da busca\nchamada certa\ntela ligada\n", true},
        {"código do kernel, padrão embaralhado", kPs2Kernel5, std::size(kPs2Kernel5), "passou da busca\nchamada certa\ntela ligada\n", true},
        {"uma espera comum de 8 s", kPs2Kernel6, std::size(kPs2Kernel6), "o alarme tocou\ntela ligada\n", false},
        {"a FindAddress do kernel com valores que não estão lá", kPs2Kernel7, std::size(kPs2Kernel7), "passou da busca\nchamada certa\ntela ligada\n", true},
    };
    for (const Caso& c : casos)
        if (so < 0 || &c == casos + so) for (const Opcoes& op : {Opcoes{{"video3d", "processador"}, {"vu_thread", "0"}}, Opcoes{{"video3d", "processador"}, {"vu_thread", "1"}, {"cache", raiz + "/cache"}, {"thread", "1"}}}) {
            const Volta v = rodar(c.prog, c.n, op, 900);
            if (ver) std::printf("======== %s\n%s---- texto\n%s---- ps2-preso.txt (%zu bytes)\n%s\n", c.nome, v.log.c_str(), v.texto.c_str(), v.preso.size(), v.preso.c_str());
            CONFERE(v.parada.empty() && v.ligada, "%s: a tela não ligou (%s)\n%s", c.nome, v.parada.c_str(), v.log.c_str());
            CONFERE(v.texto == c.texto, "%s: o programa escreveu:\n%s", c.nome, v.texto.c_str());
            CONFERE(!v.preso.empty() == c.preso, "%s: ps2-preso.txt com %zu bytes\n%s", c.nome, v.preso.size(), v.log.c_str());
            CONFERE((v.log.find("laço sem saída") != std::string::npos) == c.preso, "%s: log:\n%s", c.nome, v.log.c_str());
            std::printf("%s: tela ligada no quadro %d\n", c.nome, v.quadro);
        }
    fs::remove_all(raiz);
    std::printf(falhas ? "%d falha(s)\n" : "teste_ps2_kernel: tudo certo\n", falhas);
    return falhas != 0;
}
