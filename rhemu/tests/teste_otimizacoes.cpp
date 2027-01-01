// RH-Emu — as otimizações do Prompt O (D-475 a D-484), cada uma ligada e desligada, com os nossos programas de teste e programas livres:
//   teste_otimizacoes <pasta temporária> <tests/externos> [--quadros N] [console...]
//   1. o modo Exato, com todas as chaves mandadas no valor dele, dá os mesmos quadros e o mesmo som de quem não manda nada;
//   2. o pulo de quadros (1, 2, 3 e automático): o som é o mesmo, byte por byte; todo quadro pintado existe no Exato, perto da mesma
//      hora; nunca são pulados mais seguidos do que o pedido; desligado no meio do jogo, a imagem volta a ser a do Exato;
//   3. cada atalho e cada velocidade da CPU: o jogo segue, com som e com imagem; os que não podem mudar a imagem não mudam;
//   4. tudo ligado de uma vez, com o estado salvo e carregado no meio.
#include <ctime>

#include <map>

#ifdef RHEMU_COM_EGL
#include "placa_gl.hpp"
#endif
#include "../src/app/velocidade.hpp"
#include "../src/core/otimizacoes.hpp"
#include "consoles.hpp"
#include "dados/dc-telas.hpp"
#include "dados/ps1-telas.hpp"
#include "dc_disco.hpp"
#include "ps1_disco.hpp"
#include "n64_montador.hpp"

using namespace consoles;

#ifndef _WIN32
extern "C" time_t time(time_t* t) noexcept {   // ver teste_video_thread.cpp
    constexpr time_t agora = 1767225600;
    if (t) *t = agora;
    return agora;
}
#endif

namespace {
struct Programa {
    std::string console, arquivo;
    Opcoes op;
    bool troca = true;      // pinta telas inteiras: cada quadro não depende do que ficou do anterior, e o pulo tem de pular algum
    bool solto = false;     // a imagem depende de quadros de antes (pinta com pedaços deles): só se confere o som e que segue
};
// As cenas do DS e do Dreamcast só são pintadas com o gatilho apertado (ver teste_video_thread.cpp).
uint32_t botoes(const Programa& p, int quadro) {
    using namespace rhemu;
    static const int ds[8] = {BotaoA, BotaoB, BotaoSelect, BotaoStart, BotaoDireita, BotaoCima, BotaoL, BotaoR};
    static const int dc[8] = {BotaoB, BotaoA, BotaoY, BotaoX, BotaoStart, BotaoCima, BotaoEsquerda, BotaoR2};
    if (quadro < 10 || (p.console != "nds" && p.console != "dc")) return 0;
    const int* no = p.console == "nds" ? ds : dc;
    const int cena = quadro / 6 * 13 % 72;
    uint32_t b = quadro % 6 ? 1u << no[7] : 0;
    for (int k = 0; k < 7; k++) if (cena >> k & 1) b |= 1u << no[k];
    return b;
}

struct Conta final : rhemu::Saida {
    Captura c;
    std::vector<uint64_t> h;       // por quadro; 0 = repetido
    int seguidos = 0, maior = 0, pulados = 0;
    void video(const rhemu::Quadro& q) override {
        if (!q.pixels) { h.push_back(0), pulados++, maior = std::max(maior, ++seguidos); return; }
        seguidos = 0;
        c.video(q), h.push_back(c.hash());
    }
    void audio(const int16_t* s, size_t n) override { c.audio(s, n); }
};
struct Rodada {
    std::unique_ptr<rhemu::Core> n;
    Conta s;
    Programa prog;
    bool abrir(const Programa& p, const Opcoes& mais) {
        prog = p;
        std::string erro;
        n = rhemu::abrir_nucleo(p.console, {}, erro);
        if (!n) { CONFERE(false, "núcleo %s: %s", p.console.c_str(), erro.c_str()); return false; }
        for (const auto& [k, v] : p.op) n->definir_opcao(k, v);
        for (const auto& [k, v] : mais) n->definir_opcao(k, v);
        if (!n->carregar_jogo(p.arquivo, erro)) { CONFERE(false, "%s: %s", p.arquivo.c_str(), erro.c_str()); return false; }
        return true;
    }
    bool andar(int q, bool atrasado = true) {
        for (int k = 0; k < q; k++) {
            n->quadro_atrasado(atrasado);
            rhemu::Entrada e;
            e.jogador[0].botoes = botoes(prog, (int)s.h.size());
            n->definir_entrada(e);
            n->rodar_quadro(s);
            if (const std::string m = n->parada(); !m.empty()) { CONFERE(false, "parou no quadro %zu: %s", s.h.size(), m.c_str()); return false; }
        }
        return true;
    }
};
// Quantos quadros pintados não existem em `a` até `folga` quadros antes ou depois.
int fora(const std::vector<uint64_t>& a, const std::vector<uint64_t>& b, int folga) {
    int r = 0;
    for (int k = 0; k < (int)b.size(); k++) {
        if (!b[(size_t)k]) continue;
        bool achou = false;
        for (int d = -folga; d <= folga && !achou; d++) achou = k + d >= 0 && k + d < (int)a.size() && a[(size_t)(k + d)] == b[(size_t)k];
        r += !achou;
    }
    return r;
}
std::string curto(const std::string& a) { return a.substr(a.find_last_of("/\\") + 1); }

void conferir(const Programa& p, int q) {
    const std::string nome = p.console + " " + curto(p.arquivo);
    const char* c = nome.c_str();
    Rodada exato, chaves;
    if (!exato.abrir(p, {}) || !exato.andar(q)) return;
    CONFERE(!exato.s.pulados || p.console == "snes", "%s: o Exato repetiu %d quadros", c, exato.s.pulados);
    const Opcoes desligado = {{"pular_quadros", "0"}, {"cpu_console", "normal"}, {"pular_efeitos", "0"}, {"pular_leituras", "0"}, {"textura_preguicosa", "0"}, {"pular_repetidos", "0"}, {"disco_rapido", "0"}, {"resolucao", "1"}};
    if (!chaves.abrir(p, desligado) || !chaves.andar(q)) return;
    CONFERE(chaves.s.h == exato.s.h && chaves.s.c.hash_som == exato.s.c.hash_som, "%s: as chaves no valor do Exato mudaram o jogo", c);

    for (const char* v : {"1", "2", "3", "auto"}) {
        Rodada r;
        if (!r.abrir(p, {{"pular_quadros", v}}) || !r.andar(q)) return;
        const int f = fora(exato.s.h, r.s.h, 3), max = *v == 'a' ? 3 : *v - '0';
        std::printf("%s: pular %s: %d de %d repetidos (até %d seguidos), %d fora do lugar\n", c, v, r.s.pulados, q, r.s.maior, f);
        CONFERE(!f || p.solto, "%s: pular %s: %d quadros pintados que não existem no Exato", c, v, f);
        CONFERE(r.s.pulados || !p.troca, "%s: pular %s não pulou nada", c, v);
        CONFERE(r.s.c.hash_som == exato.s.c.hash_som && r.s.c.amostras == exato.s.c.amostras, "%s: pular %s mudou o som", c, v);
        CONFERE(r.s.maior <= max * 3, "%s: pular %s: %d repetidos seguidos", c, v, r.s.maior);   // um jogo a 20 quadros por segundo mostra cada um 3 vezes
        // Desligado, tudo volta.
        r.n->definir_opcao("pular_quadros", "0");
        if (!r.andar(10)) return;
        const size_t ini = r.s.h.size();
        if (!r.andar(10)) return;
        for (size_t k = ini; k < r.s.h.size(); k++) CONFERE(r.s.h[k] || p.console == "snes", "%s: desligado, o quadro %zu ainda é repetido", c, k);
    }
    {   // O automático sem atraso nenhum não pula nada.
        Rodada r;
        if (!r.abrir(p, {{"pular_quadros", "auto"}}) || !r.andar(q / 2, false)) return;
        CONFERE(std::equal(r.s.h.begin(), r.s.h.end(), exato.s.h.begin()), "%s: o automático sem atraso mudou a imagem", c);
    }
    const auto com_som = [&](const Rodada& r, const char* k, const char* v) {
        const uint64_t certo = exato.s.c.amostras * r.s.h.size() / exato.s.h.size();   // as duas rodadas podem ter tamanhos diferentes
        CONFERE(r.s.c.amostras > certo * 9 / 10, "%s: %s=%s: %llu amostras de som, e eram %llu", c, k, v, (unsigned long long)r.s.c.amostras, (unsigned long long)certo);
        CONFERE(!r.s.c.tela.empty(), "%s: %s=%s: nenhuma imagem", c, k, v);
    };
    for (const char* v : {"leve", "muito_leve", "rapida"}) {
        Rodada r;
        if (!r.abrir(p, {{"cpu_console", v}}) || !r.andar(q / 2)) return;
        com_som(r, "cpu_console", v);
        r.n->definir_opcao("cpu_console", "normal");
        if (!r.andar(6)) return;
    }
    // Os que nunca mudam a imagem destes programas.
    for (const auto& [k, v] : Opcoes{{"textura_preguicosa", "1"}, {"pular_repetidos", "1"}}) {
        if (p.console != "psp" && p.console != "ps2") break;
        Rodada r;
        if (!r.abrir(p, {{k, v}}) || !r.andar(q)) return;
        CONFERE(!fora(exato.s.h, r.s.h, 0), "%s: %s mudou %d quadros", c, k.c_str(), fora(exato.s.h, r.s.h, 0));
        CONFERE(r.s.c.hash_som == exato.s.c.hash_som, "%s: %s mudou o som", c, k.c_str());
        for (size_t i = 1; i < r.s.h.size(); i++)   // um repetido tem de ser igual ao de antes
            if (!r.s.h[i]) CONFERE(exato.s.h[i] == exato.s.h[i - 1], "%s: %s repetiu o quadro %zu, que era outro", c, k.c_str(), i);
        if (r.s.pulados) std::printf("%s: %s: %d quadros repetidos\n", c, k.c_str(), r.s.pulados);
    }
    for (const auto& [k, v] : Opcoes{{"pular_efeitos", "1"}, {"pular_leituras", "1"}, {"disco_rapido", "1"}, {"resolucao", "0.5"}, {"resolucao", "2"}}) {
        Rodada r;
        if (!r.abrir(p, {{k, v}}) || !r.andar(q / 2)) return;
        com_som(r, k.c_str(), v.c_str());
        r.n->definir_opcao(k, k == "resolucao" ? "1" : "0");
        if (!r.andar(6)) return;
    }
    {
        Rodada r;
        if (!r.abrir(p, {{"pular_quadros", "2"}, {"cpu_console", "leve"}, {"pular_efeitos", "1"}, {"pular_leituras", "1"}, {"textura_preguicosa", "1"}, {"pular_repetidos", "1"}, {"disco_rapido", "1"}, {"resolucao", "0.5"}}) || !r.andar(q / 3)) return;
        std::vector<uint8_t> e;
        CONFERE(r.n->salvar_estado(e), "%s: com tudo ligado, o estado não salvou", c);
        if (!r.andar(q / 3)) return;
        CONFERE(e.empty() || r.n->carregar_estado(e), "%s: com tudo ligado, o estado não carregou", c);
        if (!r.andar(q / 3)) return;
        com_som(r, "tudo", "ligado");
    }
}
#ifdef RHEMU_COM_EGL
// Com a placa de vídeo: cada atalho não tira o jogo da placa, e a placa que falha no meio (D-371, D-400) volta para o processador e
// segue, com ele ligado.
void na_placa(const Programa& p, int q) {
    const std::string nome = p.console + " " + curto(p.arquivo) + " na placa";
    const char* c = nome.c_str();
    int& falhar = p.console == "psp" ? placa_gl::Gl::falhar : p.console == "ps2" ? placa_gl::GlGs::falhar : placa_gl::GlComputo::falhar;
    const auto status = [](Rodada& r) { r.n->definir_opcao("teste", "0"); return r.n->status(); };   // espera a outra thread
    Rodada exato;
    if (!exato.abrir(p, {}) || !exato.andar(q)) return;
    if (const std::string s = status(exato); s.find("OpenGL") == std::string::npos) { CONFERE(false, "%s: não está na placa:\n%s", c, s.c_str()); return; }
    std::vector<Opcoes> casos = {{{"pular_quadros", "2"}}, {{"pular_quadros", "auto"}}, {{"cpu_console", "leve"}}, {{"pular_efeitos", "1"}}, {{"pular_leituras", "1"}}};
    if (p.console == "psp" || p.console == "ps2") casos.push_back({{"textura_preguicosa", "1"}, {"pular_repetidos", "1"}});
    if (p.console == "dc") casos.push_back({{"resolucao", "0.5"}}), casos.push_back({{"resolucao", "2"}});
    Opcoes tudo = {{"pular_quadros", "auto"}, {"cpu_console", "leve"}, {"pular_efeitos", "1"}, {"pular_leituras", "1"}, {"textura_preguicosa", "1"}, {"pular_repetidos", "1"}, {"disco_rapido", "1"}};
    casos.push_back(tudo);
    for (const Opcoes& o : casos) {
        std::string qual;
        for (const auto& [k, v] : o) qual += (qual.empty() ? "" : " ") + k + "=" + v;
        Rodada r;
        if (!r.abrir(p, o) || !r.andar(q)) return;
        const std::string s = status(r);
        CONFERE(s.find("OpenGL") != std::string::npos, "%s: %s tirou o jogo da placa:\n%s", c, qual.c_str(), s.c_str());
        CONFERE(!r.s.c.tela.empty(), "%s: %s: nenhuma imagem", c, qual.c_str());
        if (o.size() == 1 && o[0].first == "pular_quadros") {
            const int f = fora(exato.s.h, r.s.h, 3);
            CONFERE(!f || p.solto, "%s: %s: %d quadros pintados que não existem no Exato", c, qual.c_str(), f);
            CONFERE(r.s.c.hash_som == exato.s.c.hash_som, "%s: %s mudou o som", c, qual.c_str());
        }
        if (o[0].first == "textura_preguicosa") CONFERE(!fora(exato.s.h, r.s.h, 0), "%s: %s mudou a imagem", c, qual.c_str());
        falhar = 2;
        for (int k = 0; k < 20 && falhar; k++) if (!r.andar(4)) return;
        const bool falhou = !falhar;
        falhar = 0;
        if (!falhou && p.console == "n64" && !p.solto) continue;   // só retângulos cheios: o RDP não manda nada para a placa
        CONFERE(falhou, "%s: %s: a placa não chegou a falhar", c, qual.c_str());
        if (!r.andar(24)) return;   // um jogo a 15 ou 20 por segundo, com 3 pulados, fica até 16 quadros com a mesma imagem
        const std::string d = status(r);
        CONFERE(d.find("OpenGL") == std::string::npos || d.find("processador") != std::string::npos, "%s: %s: com a falha, não voltou para o processador:\n%s", c, qual.c_str(), d.c_str());
        // Uma imagem parada pode ser repetida para sempre com pular_repetidos: está certo.
        const bool parada = std::all_of(exato.s.h.end() - std::min(q / 2, 12), exato.s.h.end(), [&](uint64_t h) { return h == exato.s.h.back(); });
        CONFERE((parada && o.size() > 1) || std::any_of(r.s.h.end() - 24, r.s.h.end(), [](uint64_t h) { return h != 0; }), "%s: %s: depois da falha, nenhum quadro saiu", c, qual.c_str());
        std::printf("%s: %s: certo (%d repetidos)\n", c, qual.c_str(), r.s.pulados);
    }
}
#endif
// Os modos, as camadas e a lista por jogo (otimizacoes.hpp).
void perfis() {
    namespace o = rhemu::otimizacoes;
    const auto valor = [](const o::Decisao& d, const std::string& k) { for (const auto& v : d.valores) if (v.chave == k) return v.valor; return std::string("-"); };
    std::map<std::string, std::string> dono;
    const auto d = [&](const char* s, const char* codigo = "", bool tv = true, const o::ListaPorJogo* l = nullptr) {
        return o::decidir(s, codigo, tv, [&](const std::string& k) { return dono.count(k) ? dono[k] : std::string(); }, l);
    };
    for (const char* s : {"nes", "snes", "gb", "gbc", "gba", "md", "sms", "gg"}) {
        const auto x = d(s);
        CONFERE(x.modo == o::Exato && valor(x, "pular_quadros") == "0" && x.valores.size() == 1, "%s: de fábrica não está no Exato: %s", s, x.texto().c_str());
    }
    for (const char* s : {"ps1", "ps2", "psp", "n64", "nds", "dc", "saturn"}) {
        const auto x = d(s);
        CONFERE(x.modo == o::Equilibrado && valor(x, "pular_quadros") == "auto" && valor(x, "cpu_console") == "normal", "%s: de fábrica não está no Equilibrado: %s", s, x.texto().c_str());
        // Exato não liga nada que mude a imagem ou o tempo.
        dono = {{"modo_velocidade", "exato"}};
        for (const auto& v : d(s, "ULUS10041").valores)
            CONFERE(v.valor == (v.chave == "cpu_console" ? "normal" : v.chave == "resolucao" || v.chave == "video_thread" ? "1" : "0"), "%s: o Exato liga %s=%s", s, v.chave.c_str(), v.valor.c_str());
        dono.clear();
    }
    for (const auto& i : o::itens())   // todo valor de modo existe no console
        for (const char* s : {"nes", "ps1", "ps2", "psp", "n64", "nds", "dc", "saturn"})
            for (const auto m : {o::Exato, o::Equilibrado, o::Rapido})
                CONFERE(!o::tem(i, s) || o::tem(i, s, o::do_modo(s, i.chave, m)), "%s: %s=%s não existe", s, i.chave, o::do_modo(s, i.chave, m).c_str());
    dono = {{"modo_velocidade", "rapido"}};
    CONFERE(valor(d("psp"), "pular_efeitos") == "1" && valor(d("psp"), "cpu_console") == "leve" && valor(d("ps1"), "pular_efeitos") == "-", "o Rápido");
    dono["pular_efeitos"] = "0", dono["cpu_console"] = "modo";
    CONFERE(valor(d("psp"), "pular_efeitos") == "0" && valor(d("psp"), "cpu_console") == "leve", "um item mudado à parte");
    dono = {{"cpu_console", "rapida"}};
    CONFERE(valor(d("psp"), "cpu_console") == "rapida" && valor(d("saturn"), "cpu_console") == "normal", "a mais rápida só existe onde ajuda");
    dono = {{"resolucao", "2"}};
    CONFERE(valor(d("dc"), "resolucao") == "2" && valor(d("dc", "", false), "resolucao") == "1", "2x só na TV");
    // A lista: formato, erros, modos e a ordem.
    o::ListaPorJogo l;
    std::vector<std::string> erros;
    l.ler("; comentário\n[psp pular_quadros=2 pular_leituras=0]\nULUS-10041 ules00151 ; GTA\n[psp rapido cpu_console=muito_leve]\nULUS10041\n"
          "[dc pular_repetidos=1]\nT1234\n[marte pular_quadros=1]\nX1\n[ps2 rapido pular_efeitos=0]\nSLUS_203.12\n", &erros);
    CONFERE(l.jogos() == 3 && erros.size() == 4, "a lista: %zu jogos e %zu erros", l.jogos(), erros.size());
    dono.clear();
    CONFERE(valor(d("psp", "ULES00151", true, &l), "pular_quadros") == "2" && valor(d("psp", "ulus 10041", true, &l), "cpu_console") == "normal", "a lista no Equilibrado");
    dono = {{"modo_velocidade", "rapido"}};
    CONFERE(valor(d("psp", "ULUS10041", true, &l), "cpu_console") == "muito_leve" && valor(d("psp", "ULUS10041", true, &l), "pular_leituras") == "0", "a lista no Rápido");
    CONFERE(valor(d("ps2", "SLUS-20312", true, &l), "pular_efeitos") == "0", "o código com outro jeito de escrever");
    dono["pular_quadros"] = "0";
    CONFERE(valor(d("psp", "ULUS10041", true, &l), "pular_quadros") == "0", "o dono vence a lista");
    // A de fábrica: lê inteira, sem erro, e tem jogos dos dois consoles.
    std::vector<uint8_t> b;
    std::string erro;
    o::ListaPorJogo f;
    erros.clear();
    CONFERE(rhemu::ler_arquivo(RHEMU_FONTE "/config/otimizacoes-jogos.txt", b, erro), "%s", erro.c_str());
    f.ler(std::string(b.begin(), b.end()), &erros);
    CONFERE(erros.empty() && f.jogos() == o::lista_de_fabrica().jogos() && f.jogos() > 500, "a lista de fábrica: %zu jogos, %zu erros", f.jogos(), erros.size());
    CONFERE(f.fala_de("psp") && f.fala_de("ps2") && !f.fala_de("ps1"), "os consoles da lista");
    std::printf("lista de fábrica: %zu jogos\n", f.jogos());
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    const std::string tmp = argv[1], ext = argv[2];
    std::vector<std::string> so;
    std::string placa;
    int q = 120;
    for (int k = 3; k < argc; k++) {
        if (std::string(argv[k]) == "--quadros" && k + 1 < argc) q = std::atoi(argv[++k]);
        else if (std::string(argv[k]) == "--placa" && k + 1 < argc) placa = argv[++k];
        else so.push_back(argv[k]);
    }
    if (so == std::vector<std::string>{"perfis"}) return perfis(), fim("teste_otimizacoes");
    std::vector<Programa> ps;
    for (const auto& p : rhemu::app::programas_de_teste(tmp))
        if (p.video3d != "placa") {
            Opcoes o = p.opcoes;
            o.push_back({"video3d", "processador"});
            ps.push_back({p.console, p.arquivo, o, p.nome != "ps2.iso" && p.console != "ps1" && p.console != "dc"});   // o primeiro do PS2 mostra metade de cada buffer; os outros dois só têm uma tela
        }
    const auto dc = dc_disco::elf(kProgramaDcTelas, sizeof kProgramaDcTelas);
    std::ofstream(tmp + "/duas-telas.elf", std::ios::binary).write(reinterpret_cast<const char*>(dc.data()), (std::streamsize)dc.size());
    ps.push_back({"dc", tmp + "/duas-telas.elf", {{"bios", "livre"}, {"video3d", "processador"}}});
    std::filesystem::create_directories(tmp + "/ps1-telas");
    ps.push_back({"ps1", ps1_disco::gravar(tmp + "/ps1-telas", ps1_disco::exe_de(kPs1Telas, std::size(kPs1Telas), 0x80010000)), {}});
    ps.push_back({"n64", n64_rom::duas_telas(tmp + "/duas-telas.z64"), {{"video3d", "processador"}}});
    for (const char* d : {"cube.pbp", "celshading.pbp", "blend.pbp"}) ps.push_back({"psp", ext + "/pspautotests/demos/" + d, {{"teste", "1"}, {"video3d", "processador"}}});
    for (uint32_t k = 1; k <= 2; k++) ps.push_back({"n64", n64_rom::rdp_disputado(tmp + "/rdp-disputado-" + std::to_string(k) + ".z64", k), {{"video3d", "processador"}}, false, true});
    for (const auto& [c, a] : std::vector<std::pair<std::string, std::string>>{
             {"nes", "240pee.nes"}, {"gb", "gb/gb240p.gb"}, {"gbc", "gb/ucity.gbc"}, {"gba", "gba/ucity-advance.gba"}, {"md", "sega/estrelas.md"}, {"md", "sega/cubo.md"}, {"sms", "sega/SMSTestSuite.sms"},
             {"snes", "snes/PPU/Mode7/Perspective/Perspective.sfc"}, {"ps1", "ps1/240p/240pTestSuitePS1-EMU.cue"}, {"n64", "n64/RDP/16BPP/Triangle/Cube/FillTriangle320x240/CubeFillTriangle16BPP320X240.N64"}})
        ps.push_back({c, ext + "/" + a, {}, c != "ps1" && c != "n64"});
    if (!placa.empty()) {
#ifdef RHEMU_COM_EGL
        namespace gl = placa_gl;
        if (!gl::contexto()) return std::printf("sem OpenGL 4.5 nesta máquina: pulado\n"), 77;
        gl::pasta_dos_sombreadores = placa;
        rhemu::g3d::fabrica_computo_de_teste = gl::computo_gl;
        static const std::string fonte = gl::ler_fonte((placa + "/g3d/ubershader.comp").c_str()), fonte_gs = gl::ler_fonte((placa + "/ps2/gs.comp").c_str());
        rhemu::g3d::fabrica_de_teste = []() -> std::unique_ptr<rhemu::g3d::Desenhista> {
            auto a = std::make_unique<gl::Gl>();
            if (!a->abrir(fonte)) std::exit(1);
            return rhemu::g3d::criar_por_lote(std::move(a));
        };
        rhemu::ps2::fabrica_gs_de_teste = []() -> std::unique_ptr<rhemu::ps2::Desenhista> {
            auto g = std::make_unique<gl::GlGs>();
            return g->abrir(fonte_gs) ? rhemu::ps2::desenhista_por_lote(std::move(g)) : nullptr;
        };
        const std::string raster = ext + "/n64/RDP";
        int n = 0;
        for (Programa& p : ps) {
            if (std::find(so.begin(), so.end(), p.console) == so.end() || p.console == "ps1") continue;
            if (p.arquivo.rfind(raster, 0) == 0 || p.arquivo.find("blend.pbp") != std::string::npos || p.arquivo.find("disputado-2") != std::string::npos) continue;   // um de cada tipo chega
            for (auto& [k, v] : p.op) if (k == "video3d") v = "placa";
            na_placa(p, q), n++;
        }
        CONFERE(n, "nenhum programa para conferir na placa");
        return fim("teste_otimizacoes");
#else
        return 77;
#endif
    }
    int n = 0;
    for (const Programa& p : ps) {
        if (!so.empty() && std::find(so.begin(), so.end(), p.console) == so.end()) continue;
        if (!rhemu::existe(p.arquivo)) {
            std::printf("%s: não encontrado, fica de fora\n", p.arquivo.c_str());
            CONFERE(p.arquivo.rfind(tmp, 0), "este é nosso e tinha de ter sido gravado");
            continue;
        }
        conferir(p, p.solto ? std::max(q / 4, 12) : p.console == "ps1" ? q + 240 : q), n++;   // no PS1, a BIOS leva uns 230 quadros para abrir o jogo
    }
    CONFERE(n, "nenhum programa para conferir");
    return fim("teste_otimizacoes");
}
