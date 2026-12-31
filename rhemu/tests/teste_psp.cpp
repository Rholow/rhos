// RH-Emu — PSP (S5): programas livres do pspautotests, com a saída conferida contra a do PSP de verdade (arquivos
// .expected do mesmo projeto).
// Uso: teste_psp <pasta dos testes> <pasta temporária> [opções] nome...
//   nome = "cpu/cpu_alu/cpu_alu" (sem .prx); "@arquivo" = lista de nomes, um por linha, com # para comentário.
//   --placa <ubershader.comp> = desenha pelo ubershader (só onde há EGL; sem OpenGL 4.5 o teste é pulado).
//   --cpu X, --comparar = opções do núcleo; --tudo = todos os .prx da pasta, só relatório; --ver = mostra as diferenças.
#include "../src/core/g3d/fila_video.hpp"
#include "externos.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

#include "rhemu/core.hpp"
#ifdef RHEMU_COM_EGL
#include "placa_gl.hpp"
#endif

using namespace rhemu;
namespace fs = std::filesystem;

namespace {
struct Nada final : Saida {
    void video(const Quadro&) override {}
    void audio(const int16_t*, size_t) override {}
};
std::string ler(const fs::path& c) {
    std::ifstream f(c, std::ios::binary);
    std::stringstream s;
    s << f.rdbuf();
    return s.str();
}
// O cartão de memória na hora de salvar o estado. O estado não leva os arquivos do cartão; aqui o quadro é repetido, então
// eles voltam junto (um programa que apaga o save no quadro a mais não acharia mais nada).
using Cartao = std::map<std::string, std::string>;
Cartao ler_cartao(const fs::path& d) {
    Cartao r;
    std::error_code ec;
    for (fs::recursive_directory_iterator i(d, ec), fim; !ec && i != fim; i.increment(ec))
        r[i->path().string()] = i->is_directory() ? std::string(1, '\0') : "f" + ler(i->path());
    return r;
}
void por_cartao(const fs::path& d, const Cartao& c) {
    if (ler_cartao(d) == c) return;
    fs::remove_all(d);
    if (!c.empty()) fs::create_directories(d);
    for (const auto& [n, x] : c)   // em ordem: a pasta vem antes do que está nela
        if (x[0] == 'f') std::ofstream(n, std::ios::binary).write(x.data() + 1, (std::streamsize)x.size() - 1);
        else fs::create_directories(n);
}
std::vector<std::string> linhas(const std::string& t) {
    std::vector<std::string> r;
    std::string l;
    std::istringstream s(t);
    while (std::getline(s, l)) {
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        r.push_back(l);
    }
    while (!r.empty() && r.back().empty()) r.pop_back();
    return r;
}
}  // namespace

int main(int argc, char** argv) {
    if (const char* t = std::getenv("RHEMU_TESTE_VIDEO_THREAD")) rhemu::g3d::FilaVideo::de_fabrica = *t != '0';   // D-407
    if (argc < 3) return 2;
    pular_sem_externo(argv[1]);
    const fs::path raiz = fs::absolute(argv[1]).lexically_normal(), tmp = argv[2];
    std::vector<std::string> nomes;
    std::string cpu = "tradutor", so;
    bool comparar = false, tudo = false, ver = false, rastro = false, estado = false;
    int quadros = 1200, parte = 0, partes = 1;
    for (int i = 3; i < argc; i++) {
        const std::string a = argv[i];
        if (a == "--cpu" && i + 1 < argc) cpu = argv[++i];
        else if (a == "--comparar") comparar = true;
        else if (a == "--tudo") tudo = true;
        else if (a == "--ver") ver = true;
        else if (a == "--rastro") rastro = true;
        else if (a == "--estado") estado = true;  // salva e carrega a cada 3 quadros: o resultado não pode mudar
        else if (a == "--parte" && i + 2 < argc) parte = std::atoi(argv[i + 1]), partes = std::atoi(argv[i + 2]), i += 2;
#ifdef RHEMU_COM_EGL
        else if (a == "--placa" && i + 1 < argc) {
            static std::string fonte = placa_gl::ler_fonte(argv[++i]);
            if (!placa_gl::contexto()) return std::printf("sem OpenGL 4.5 nesta máquina: pulado\n"), 77;
            g3d::fabrica_de_teste = []() -> std::unique_ptr<g3d::Desenhista> {
                auto a = std::make_unique<placa_gl::Gl>();
                if (!a->abrir(fonte)) std::exit(1);
                return g3d::criar_por_lote(std::move(a));
            };
        }
#endif
        else if (a == "--so" && i + 1 < argc) so = argv[++i];
        else if (a == "--quadros" && i + 1 < argc) quadros = std::atoi(argv[++i]);
        else if (a[0] == '@') {
            std::ifstream f(a.substr(1));
            for (std::string l; std::getline(f, l);)
                if (!l.empty() && l[0] != '#') nomes.push_back(l);
        } else nomes.push_back(a);
    }
    std::erase_if(nomes, [&](const std::string& n) { return n.rfind(so, 0) != 0; });  // --so gpu/ = só os que começam assim
    if (partes > 1) {
        std::vector<std::string> v;
        for (size_t i = (size_t)parte; i < nomes.size(); i += (size_t)partes) v.push_back(nomes[i]);
        nomes = v;
    }
    if (tudo) {
        std::vector<std::string> v;
        for (const auto& e : fs::recursive_directory_iterator(raiz)) {
            fs::path c = e.path();
            if (c.extension() != ".prx" || !fs::exists(fs::path(c).replace_extension(".expected"))) continue;
            const std::string n = fs::relative(c.replace_extension(""), raiz).generic_string();
            if (nomes.empty() || std::any_of(nomes.begin(), nomes.end(), [&](auto& p) { return n.rfind(p, 0) == 0; })) v.push_back(n);
        }
        std::sort(v.begin(), v.end());
        nomes = v;
    }
    int ruins = 0;
    for (const auto& n : nomes) {
        const fs::path prx = raiz / (n + ".prx");
        if (!fs::exists(prx)) {
            std::printf("FALTA  %s (rode tests/baixar-externos.sh)\n", n.c_str());
            ruins++;
            continue;
        }
        fs::remove_all(tmp);
        Pastas p;
        p.dados = tmp.string();
        std::string erro;
        auto c = abrir_nucleo("psp", p, erro);
        c->definir_opcao("teste", "1");
        c->definir_opcao("raiz", raiz.parent_path().string());
        c->definir_opcao("cpu", cpu);
        if (rastro) c->definir_opcao("rastro", "1");
        if (comparar) c->definir_opcao("comparar", "1");
        if (!c->carregar_jogo(prx.string(), erro)) {
            std::printf("FALHOU %s: %s\n", n.c_str(), erro.c_str());
            ruins++;
            continue;
        }
        Nada s;
        int q = 0;
        std::vector<uint8_t> salvo;
        for (; q < quadros && c->parada().empty(); q++) {
            c->rodar_quadro(s);
            if (!estado || q % 3) continue;
            if (!c->salvar_estado(salvo)) continue;  // com uma interrupção presa o núcleo pede para tentar de novo
            const Cartao cartao = ler_cartao(tmp);
            c->rodar_quadro(s);
            por_cartao(tmp, cartao);
            if (!c->carregar_estado(salvo)) { std::printf("FALHOU %s: o estado não carregou\n", n.c_str()); break; }
        }
        const auto tem = linhas(c->status()), quer = linhas(ler(raiz / (n + ".expected")));
        size_t dif = std::max(tem.size(), quer.size()) - std::min(tem.size(), quer.size()), mostrou = 0;
        for (size_t i = 0; i < std::min(tem.size(), quer.size()); i++) dif += tem[i] != quer[i];
        const std::string fim = c->parada();
        const bool ok = dif == 0 && fim == "o jogo pediu para sair";
        std::printf("%s %s (%zu linhas, %zu diferentes, %d quadros%s%s)\n", ok ? "ok    " : "FALHOU", n.c_str(), quer.size(), dif, q,
                    ok ? "" : ", fim: ", ok ? "" : fim.empty() ? "não terminou" : fim.substr(0, 300).c_str());
        if (ver)
            for (size_t i = 0; i < std::max(tem.size(), quer.size()) && mostrou < 40; i++) {
                const std::string a = i < quer.size() ? quer[i] : "<fim>", b = i < tem.size() ? tem[i] : "<fim>";
                if (a != b) std::printf("  %4zu PSP: %s\n       aqui: %s\n", i + 1, a.c_str(), b.c_str()), mostrou++;
            }
        ruins += !ok;
        std::fflush(stdout);
    }
    fs::remove_all(tmp);
    std::printf("%s: %zu programas, %d com problema\n", ruins ? "FALHOU" : "PASSOU", nomes.size(), ruins);
    return ruins ? 1 : 0;
}
