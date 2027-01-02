// RH-Emu — as chamadas do sistema que o jogo do PS2 troca, a volta delas, os tratadores que não voltam, as chamadas 0 e 1 e a mensagem de quando
// o jogo para (Prompt P2, D-675 em diante), com programas nossos (dados/ps2-remendo.c, uma variante por programa) num disco montado na hora.
// Uso: teste_ps2_remendo <pasta temporária> [número da variante] [--ver: escreve o log e o ps2-preso.txt de cada uma]
#include <filesystem>

#include "consoles.hpp"
#include "dados/ps2-remendo.hpp"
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
struct Caso {
    const char* nome;
    const uint32_t* prog;
    size_t n;
    const char* texto;                  // o que o programa escreve
    std::vector<const char*> log;       // o que o log.txt tem de dizer
    std::vector<const char*> preso;     // o que o ps2-preso.txt tem de dizer (vazio = não pode existir)
    const char* parada = "";            // a parada que se espera, e o começo do título dela
    const char* titulo = "";
};
std::string raiz, anotado;

void rodar(const Caso& c, const Opcoes& op, bool no_meio, bool ver) {
    std::string erro;
    const std::string iso = raiz + "/jogos/disco.iso", arq = raiz + "/ps2-preso.txt";
    fs::remove(arq), fs::remove(raiz + "/comparacao-ps2-preso.txt");
    CONFERE(rhemu::gravar_atomico(iso, disco_ps2::montar_iso(c.prog, c.n), erro), "%s", erro.c_str());
    rhemu::Pastas p;
    p.bios = raiz + "/bios", p.saves = raiz + "/saves", p.dados = raiz + "/dados";
    auto n = rhemu::abrir_nucleo("ps2", p, erro);
    anotado.clear();
    rhemu::ao_anotar([](const char* l) { anotado += l, anotado += '\n'; });
    for (const auto& [k, x] : op) n->definir_opcao(k, x);
    n->definir_opcao("rede_imagem", "1");
    if (!n->carregar_jogo(iso, erro)) { CONFERE(false, "não abriu: %s", erro.c_str()); return; }
    Fim f;
    std::vector<uint8_t> d;
    int ligou = -1, q = 0;
    for (int mais = 70; q < 900 && mais && n->parada().empty(); q++) {
        n->rodar_quadro(f);
        // Um estado salvo e carregado no meio da função ou do tratador que não volta: a partida segue do mesmo ponto.
        if (no_meio && q % 25 == 7 && n->parada().empty()) CONFERE(n->salvar_estado(d) && n->carregar_estado(d), "%s: o estado do quadro %d não voltou", c.nome, q);
        if (f.ligada() && ligou < 0) ligou = q;
        if (ligou >= 0) mais--;
    }
    const std::string parada = n->parada();
    if (*c.parada) {
        CONFERE(parada.rfind(c.parada, 0) == 0, "%s: a parada: %s", c.nome, parada.c_str());
        CONFERE(n->titulo_parada(q).rfind(c.titulo, 0) == 0, "%s: o título: %s", c.nome, n->titulo_parada(q).c_str());
    } else {
        CONFERE(parada.empty() && ligou >= 0, "%s: a tela não ligou (%s)\n%s", c.nome, parada.c_str(), anotado.c_str());
        CONFERE(n->salvar_estado(d) && n->carregar_estado(d), "%s: o estado do fim não voltou", c.nome);
        for (int k = 0; k < 3; k++) n->rodar_quadro(f);
        CONFERE(n->parada().empty() && f.ligada(), "%s: o console parou depois do estado: %s", c.nome, n->parada().c_str());
    }
    rhemu::ao_anotar(nullptr);
    n->definir_opcao("teste", "1");
    const std::string texto = n->status();
    std::string preso;
    if (fs::exists(arq) && rhemu::ler_arquivo(arq, d, erro)) preso.assign(d.begin(), d.end());
    if (ver) std::printf("======== %s\n%s---- texto\n%s---- ps2-preso.txt (%zu bytes)\n%s\n", c.nome, anotado.c_str(), texto.c_str(), preso.size(), preso.c_str());
    CONFERE(texto == c.texto, "%s: o programa escreveu:\n%s", c.nome, texto.c_str());
    for (const char* t : c.log) CONFERE(anotado.find(t) != std::string::npos, "%s: falta no log: %s\n%s", c.nome, t, anotado.c_str());
    CONFERE(anotado.find("sem fim") == std::string::npos, "%s: o jogo foi fechado por um tratador\n%s", c.nome, anotado.c_str());
    CONFERE(c.preso.empty() == preso.empty(), "%s: ps2-preso.txt com %zu bytes", c.nome, preso.size());
    for (const char* t : c.preso) CONFERE(preso.find(t) != std::string::npos, "%s: falta no ps2-preso.txt: %s\n%s", c.nome, t, preso.c_str());
    CONFERE(fs::exists(arq) == fs::exists(raiz + "/comparacao-ps2-preso.txt"), "a cópia para o RH Transfer");
    CONFERE(preso.size() <= 64u << 10, "ps2-preso.txt com %zu bytes", preso.size());
    std::printf("%s: %s no quadro %d\n", c.nome, *c.parada ? "parou" : "tela ligada", *c.parada ? q : ligou);
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const bool ver = std::string(argv[argc - 1]) == "--ver";
    const int so = argc > 2 && std::isdigit((unsigned char)*argv[2]) ? std::atoi(argv[2]) : -1;
    raiz = argv[1];
    fs::remove_all(raiz), fs::create_directories(raiz + "/jogos"), fs::create_directories(raiz + "/bios");
#define P(k) kPs2Remendo##k, std::size(kPs2Remendo##k)
    const Caso casos[] = {
        {"o remendo da TLB (Budokai 3)", P(0), "endereços certos\no que não tem certo\nTLB certa\ntela ligada\n",
         {"PS2: Copy (5A) para 80075000, de ", "PS2: GetEntryAddress (5B) de 55: 80075140", "PS2: GetEntryAddress (5B) de 3: 80075190", "PS2: GetEntryAddress (5B) de 40: 00000000"}, {}},
        {"uma syscall no meio de uma função", P(1),
         "empacotada certa\nno meio certa\numa dentro da outra certa\nno alarme certa\nlista fechada certa\noriginal certa\nantes do kernel certa\ndevolvida certa\ntela ligada\n",
         {"PS2: a chamada 50 vai para a função do jogo em ", "PS2: a chamada 2f vai para a função do jogo em "}, {}},
        {"o tratador que espera a DMA e o relógio", P(2), "espera certa\ntela ligada\n", {}, {}},
        {"o tratador que nunca volta", P(3), "tratador tirado\ntela ligada\n",
         {"PS2: o tratador de INTC 11, relógio 2 em ", "o resto do console continua andando", "foi interrompido (vez 1 de 3)", "foi interrompido (vez 3 de 3)"},
         {"O tratador de INTC 11, relógio 2", "A função, desde o começo"}},
        {"as chamadas 1 e 0", P(4), "uma parte certa\ntudo certo\na zero certa\ntela ligada\n",
         {"PS2: chamada 1 (ResetEE a0 4) de ", "PS2: chamada 1 (ResetEE a0 7f) de ", "PS2: chamada 0 (a0 5) de ", "o jogo chamou o nosso trecho da chamada 1, que pegou na tabela"}, {}},
        {"Exit(3)", P(5), "vai sair\n", {}, {"o jogo pediu para sair (código 3)"}, "o jogo pediu para sair (código 3)", "O jogo pediu para sair (código 3) no quadro 1"},
        {"a função do jogo que nunca volta", P(6), "voltou com zero\nvoltou com zero\nvoltou com zero\ntrês vezes\ntirada\ntela ligada\n",
         {"PS2: a função do jogo para a chamada 50 em ", "foi interrompida (vez 3 de 3)", "falta: EE: syscall 80 (PC "}, {"A função do jogo para a chamada 50"}},
        {"o alarme que nunca volta e o tratador preso num chip", P(7), "passou do alarme\ntratador tirado\ntela ligada\n",
         {"PS2: o tratador de alarme ", "lendo 1000f230", "foi interrompido (vez 3 de 3)"}, {"O tratador de INTC 11, relógio 2", "1000f230"}},
        {"uma instrução que para o console", P(8), "vai parar\n", {}, {"== O jogo parou no quadro 1\nEE: parou em "}, "EE: parou em ", "O núcleo parou no quadro 1: EE: parou em "},
    };
    {   // os outros consoles, no modo de comparação, continuam com o título de sempre
        std::string erro;
        auto nes = rhemu::abrir_nucleo("nes", {}, erro);
        CONFERE(nes && nes->titulo_parada(7) == "DIFERENÇA ENTRE TRADUTOR E INTERPRETADOR no quadro 7", "o título da comparação");
    }
    for (const Caso& c : casos)
        if (so < 0 || &c == casos + so) {
            const bool preso = &c == casos + 3 || &c == casos + 6;
            rodar(c, {{"video3d", "processador"}, {"vu_thread", "0"}}, false, ver);
            rodar(c, {{"video3d", "processador"}, {"vu_thread", "1"}, {"cache", raiz + "/cache"}, {"thread", "1"}}, preso, ver);
        }
    fs::remove_all(raiz);
    std::printf(falhas ? "%d falha(s)\n" : "teste_ps2_remendo: tudo certo\n", falhas);
    return falhas != 0;
}
