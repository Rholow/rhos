// RH-Emu — a segunda thread de vídeo do Saturn, do Dreamcast, do DS, do PSP e do N64 (Prompt 5, item 5; D-401 a D-407 e D-423), com os nossos
// programas de tests/dados e um programa livre do pspautotests:
//   teste_video_thread <pasta temporária> <pasta do pspautotests> [--placa <src/core>] [--quadros N] [console...]
//   1. video_thread=1 e =0: os mesmos quadros, o mesmo som e o mesmo estado salvo, byte por byte;
//   2. o estado salvo a cada 3 quadros, com desenho no caminho, e carregado noutro console: segue igual, com 1 e com 0;
//   3. o voltar no tempo (o do app) com a thread ligada;
//   4. ligar e desligar a thread no meio do jogo;
//   5. com --placa: a placa falha com um quadro no caminho; aquele quadro sai pelo processador e nenhum pixel muda.
#include <ctime>
#include <filesystem>

#include "../src/app/velocidade.hpp"
#include "../src/app/voltar.hpp"
#include "consoles.hpp"
#include "n64_montador.hpp"
#ifdef RHEMU_COM_EGL
#include "placa_gl.hpp"
#endif

using namespace consoles;
namespace fs = std::filesystem;

// O relógio do console sai da hora de quando ele abre e vai no estado salvo: parado, os dois que se comparam abrem na mesma hora.
#ifndef _WIN32
extern "C" time_t time(time_t* t) noexcept {
    constexpr time_t agora = 1767225600;
    if (t) *t = agora;
    return agora;
}
#endif

namespace {
struct Programa { std::string console, arquivo; Opcoes op; };
// O DS e o Dreamcast mostram uma das 72 cenas enquanto o gatilho está apertado (ver nds.c e dc.c): do quadro 20 em diante, uma nova
// a cada 6 quadros, que o jogo desenha de novo em cada um. O roteiro só depende do número do quadro.
uint32_t botoes(const Programa& p, int quadro) {
    using namespace rhemu;
    static const int ds[8] = {BotaoA, BotaoB, BotaoSelect, BotaoStart, BotaoDireita, BotaoCima, BotaoL, BotaoR};
    static const int dc[8] = {BotaoB, BotaoA, BotaoY, BotaoX, BotaoStart, BotaoCima, BotaoEsquerda, BotaoR2};
    if (quadro < 20 || (p.console != "nds" && p.console != "dc")) return 0;
    const int* no = p.console == "nds" ? ds : dc;
    const int cena = quadro / 6 * 13 % 72;
    uint32_t b = quadro % 6 ? 1u << no[7] : 0;
    for (int k = 0; k < 7; k++) if (cena >> k & 1) b |= 1u << no[k];
    return b;
}
// Anda `n` quadros, a partir do quadro `desde` do roteiro.
bool anda(Jogo& j, const Programa& p, int n, size_t desde) {
    const int soma = (int)desde - (int)j.quadros.size();
    return j.rodar(n, [&](int k) { return botoes(p, k + soma); });
}
Opcoes com(const Programa& p, const char* thread, const char* v3d = "processador") {
    Opcoes o = p.op;
    o.push_back({"video3d", v3d}), o.push_back({"video_thread", thread});
    return o;
}
// O programa do PSP roda com teste=1 (o relógio fixo), que troca o status pela saída do programa.
std::string status(Jogo& j) { j.n->definir_opcao("teste", "0"); return j.n->status(); }
int diferentes(const std::vector<uint64_t>& a, const std::vector<uint64_t>& b, size_t desde = 0) {
    int n = a.size() == b.size() + desde ? 0 : 1000;
    for (size_t k = 0; k < b.size() && k + desde < a.size(); k++) n += a[k + desde] != b[k];
    return n;
}

void conferir(const Programa& p, int q) {
    const char* c = p.console.c_str();
    // 1 e 2: dois consoles lado a lado; a cada 3 quadros os estados têm de ser os mesmos.
    Jogo um, zero;
    if (!um.abrir(p.console, p.arquivo, com(p, "1")) || !zero.abrir(p.console, p.arquivo, com(p, "0"))) return;
    struct Foto { size_t quadro; std::vector<uint8_t> d; };
    std::vector<Foto> fotos;
    int estados_ruins = 0;
    for (int k = 0; k < q; k += 3) {
        if (!anda(um, p, 3, (size_t)k) || !anda(zero, p, 3, (size_t)k)) return;
        std::vector<uint8_t> a, b;
        CONFERE(um.n->salvar_estado(a) && zero.n->salvar_estado(b), "%s: o estado não salvou no quadro %d", c, k + 3);
        if (a != b && !estados_ruins++) {   // onde: ajuda a achar o campo
            size_t n = 0, de = 0, ate = 0;
            for (size_t i = 0; i < std::min(a.size(), b.size()); i++)
                if (a[i] != b[i]) de = n++ ? de : i, ate = i;
            std::printf("%s: quadro %d, estados de %zu e %zu bytes, %zu diferentes entre %zu e %zu\n", c, k + 3, a.size(), b.size(), n, de, ate);
        }
        if (k / 3 % 10 == 4) fotos.push_back({um.quadros.size(), std::move(a)});
    }
    CONFERE(!diferentes(um.quadros, zero.quadros), "%s: %d quadros diferentes entre video_thread 1 e 0", c, diferentes(um.quadros, zero.quadros));
    CONFERE(um.c.hash_som == zero.c.hash_som && um.c.amostras, "%s: o som mudou", c);
    CONFERE(!estados_ruins, "%s: %d estados diferentes entre video_thread 1 e 0", c, estados_ruins);
    // O mesmo sem salvar nada: salvar não pode mudar o jogo.
    Jogo direto;
    if (!direto.abrir(p.console, p.arquivo, com(p, "1")) || !anda(direto, p, q, 0)) return;
    CONFERE(!diferentes(direto.quadros, um.quadros), "%s: salvar o estado mudou %d quadros", c, diferentes(direto.quadros, um.quadros));
    CONFERE(status(direto).find("em outra thread") != std::string::npos, "%s: a thread de vídeo não ligou:\n%s", c, status(direto).c_str());
    // Cada estado segue igual noutro console, que já estava no meio de outro quadro.
    for (const char* t : {"1", "0"}) {
        Jogo j;
        if (!j.abrir(p.console, p.arquivo, com(p, t)) || !anda(j, p, 23, 0)) return;
        for (const Foto& f : fotos) {
            j.quadros.clear();
            CONFERE(j.n->carregar_estado(f.d), "%s: o estado do quadro %zu não carregou", c, f.quadro);
            const int n = std::min(12, q - (int)f.quadro);
            if (n <= 0 || !anda(j, p, n, f.quadro)) break;
            int ruins = 0;
            for (int k = 0; k < n; k++) ruins += j.quadros[(size_t)k] != direto.quadros[f.quadro + (size_t)k];
            CONFERE(!ruins, "%s: depois do estado do quadro %zu, %d de %d quadros diferentes (video_thread=%s)", c, f.quadro, ruins, n, t);
        }
    }
    // 3: o voltar no tempo do app.
    {
        Jogo j;
        if (!j.abrir(p.console, p.arquivo, com(p, "1"))) return;
        rhemu::app::VoltarNoTempo v;
        v.abrir(p.console, 1e9);
        const int ate = std::max(q, (int)(v.entre_fotos() * 60) + 10);   // uma foto e mais um pouco
        for (int k = 0; k < ate; k++) {
            if (!anda(j, p, 1, (size_t)k)) return;
            v.quadro(*j.n);
        }
        if (ate > q && !anda(direto, p, ate - q, (size_t)q)) return;
        v.acompanhar();
        double voltou = 0;
        CONFERE(v.voltar(*j.n, 0.15, voltou) && voltou > 0, "%s: o voltar no tempo não voltou (%s)", c, v.motivo().c_str());
        const size_t onde = j.quadros.size() - (size_t)std::lround(voltou * 60);
        j.quadros.clear();
        const int n = std::min(30, ate - (int)onde);
        if (!anda(j, p, n, onde)) return;
        int ruins = 0;
        for (int k = 0; k < n; k++) ruins += j.quadros[(size_t)k] != direto.quadros[onde + (size_t)k];
        CONFERE(!ruins && n > 5, "%s: depois de voltar %.2f s, %d de %d quadros diferentes", c, voltou, ruins, n);
    }
    // 4: liga e desliga no meio do jogo.
    {
        Jogo j;
        if (!j.abrir(p.console, p.arquivo, com(p, "1"))) return;
        for (int k = 0; k < q; k++) {
            if (k % 5 == 4) j.n->definir_opcao("video_thread", k / 5 % 2 ? "1" : "0");
            if (!anda(j, p, 1, (size_t)k)) return;
        }
        direto.quadros.resize((size_t)q);
        CONFERE(!diferentes(direto.quadros, j.quadros), "%s: ligar e desligar a thread mudou %d quadros", c, diferentes(direto.quadros, j.quadros));
    }
    std::printf("%s: %d quadros e %zu estados conferidos com video_thread 1 e 0\n", c, q, fotos.size());
}

#ifdef RHEMU_COM_EGL
void placa_que_falha(const Programa& p, int q) {
    const char* c = p.console.c_str();
    for (const char* t : {"1", "0"}) {
        Jogo certo;
        if (!certo.abrir(p.console, p.arquivo, com(p, t, "placa")) || !anda(certo, p, q, 0)) return;
        const std::string na_placa = status(certo);
        CONFERE(na_placa.find("OpenGL") != std::string::npos, "%s: não está na placa:\n%s", c, na_placa.c_str());
        if (p.console == "n64") {   // o RDP dá os mesmos bits na placa e no processador (D-124), mesmo com a CPU mexendo no quadro
            Jogo cpu;
            if (!cpu.abrir(p.console, p.arquivo, com(p, t)) || !anda(cpu, p, q, 0)) return;
            CONFERE(!diferentes(certo.quadros, cpu.quadros), "n64: %d quadros diferentes entre a placa e o processador (video_thread=%s)", diferentes(certo.quadros, cpu.quadros), t);
        }
        for (int qual : {1, 2, 7}) {
            Jogo j;
            if (!j.abrir(p.console, p.arquivo, com(p, t, "placa")) || !anda(j, p, 24, 0)) return;
            int& falhar = p.console == "psp" ? placa_gl::Gl::falhar : placa_gl::GlComputo::falhar;
            falhar = qual;
            const bool foi = anda(j, p, q - 24, 24);
            const std::string s = status(j);   // espera a outra thread
            CONFERE(!falhar, "%s: a placa não chegou a falhar (faltaram %d)", c, falhar);
            falhar = 0;
            if (!foi) return;
            CONFERE(s.find("processador") != std::string::npos, "%s: não voltou para o processador:\n%s", c, s.c_str());
            CONFERE(!diferentes(certo.quadros, j.quadros), "%s: a falha %d mudou %d quadros (video_thread=%s)", c, qual, diferentes(certo.quadros, j.quadros), t);
        }
    }
    std::printf("%s: conferida a placa que falha com um quadro no caminho\n", c);
}
#endif
}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    std::string placa;
    std::vector<std::string> so;
    int q = 90;
    for (int k = 3; k < argc; k++) {
        const std::string a = argv[k];
        if (a == "--placa" && k + 1 < argc) placa = argv[++k];
        else if (a == "--quadros" && k + 1 < argc) q = std::atoi(argv[++k]);
        else so.push_back(a);
    }
    std::vector<Programa> ps;
    for (const auto& p : rhemu::app::programas_de_teste(argv[1]))
        if (p.video3d == "placa") ps.push_back({p.console, p.arquivo, p.opcoes});
    const std::string psp = std::string(argv[2]) + "/demos/cube.pbp";
    if (!tem(psp)) return 1;
    ps.push_back({"psp", psp, {{"teste", "1"}}});
    // N64 (D-423): a CPU, o cartucho e o RSP mexem no quadro que o RDP está pintando.
    for (uint32_t k = 1; k <= 2; k++) ps.push_back({"n64", n64_rom::rdp_disputado(std::string(argv[1]) + "/rdp-disputado-" + std::to_string(k) + ".z64", k), {}});
    if (!so.empty()) std::erase_if(ps, [&](const Programa& p) { return std::find(so.begin(), so.end(), p.console) == so.end(); });
    if (placa.empty()) {
        for (const Programa& p : ps) conferir(p, q);
    } else {
#ifdef RHEMU_COM_EGL
        namespace gl = placa_gl;
        if (!gl::contexto()) return std::printf("sem OpenGL 4.5 nesta máquina: pulado\n"), 77;
        gl::pasta_dos_sombreadores = placa;
        rhemu::g3d::fabrica_computo_de_teste = gl::computo_gl;
        static const std::string fonte = gl::ler_fonte((placa + "/g3d/ubershader.comp").c_str());
        rhemu::g3d::fabrica_de_teste = []() -> std::unique_ptr<rhemu::g3d::Desenhista> {
            auto a = std::make_unique<gl::Gl>();
            if (!a->abrir(fonte)) std::exit(1);
            return rhemu::g3d::criar_por_lote(std::move(a));
        };
        for (const Programa& p : ps) placa_que_falha(p, q);
#else
        return 77;
#endif
    }
    std::printf(falhas ? "%d falha(s)\n" : "teste_video_thread: tudo certo\n", falhas);
    return falhas != 0;
}
