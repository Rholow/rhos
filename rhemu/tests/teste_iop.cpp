// RH-Emu — IOP do PS2 (S6): roda os módulos .irx livres do ps2autotests (ISC) e compara o texto com o do console de verdade
// (arquivos .expected), com o tradutor conferido contra o interpretador a cada fatia.
// Uso: teste_iop <pasta tests do ps2autotests> [filtro] [--texto]
#include "externos.hpp"
#include <cstdio>
#include <filesystem>
#include <memory>

#include "../src/core/ps2/iop.hpp"
#include "rhemu/util.hpp"

using namespace rhemu;
namespace fs = std::filesystem;

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    pular_sem_externo(argv[1]);
    const std::string filtro = argc > 2 ? argv[2] : "";
    const bool mostra = argc > 3;
    std::vector<std::string> todos;
    for (const auto& e : fs::recursive_directory_iterator(argv[1]))
        if (e.path().extension() == ".irx" && e.path().string().find(filtro) != std::string::npos) todos.push_back(e.path().string());
    std::sort(todos.begin(), todos.end());
    int falhas = 0;
    for (const auto& c : todos) {
        auto o = std::make_unique<ps2::Iop>();
        OpcoesCpu op;
        op.comparar = true;
        o->configurar(op);
        std::string texto, erro;
        // Acaba na marca do fim: o lsudelay volta do _start com "lw ra; jr ra" e se perde depois dela (no console também).
        bool fim = false;
        o->elo.texto = [&](const std::string& s) {
            if (!fim) texto += s;
            fim |= texto.ends_with("-- TEST END\n");
        };
        o->reiniciar();
        std::vector<uint8_t> d, esp;
        ler_arquivo(c, d, erro);
        ler_arquivo(c.substr(0, c.size() - 3) + "expected", esp, erro);
        if (o->carregar_modulo(d, c, {}, nullptr, erro) < 0) std::printf("%s\n", erro.c_str());
        for (int q = 0; q < 600 && !fim && !o->cpu().exec->diferenca(); q++) {
            o->rodar(o->agora() + 566000);
            o->vblank(true);
            o->rodar(o->agora() + 49000);
            o->vblank(false);
        }
        std::erase(texto, '\r');
        std::erase(esp, '\r');
        const std::string e(esp.begin(), esp.end());
        const bool ok = fim && texto == e && !o->cpu().exec->diferenca();
        falhas += !ok;
        std::printf("%-8s %s (%llu instruções comparadas)%s\n", ok ? "certo" : "FALHOU", c.substr(std::string(argv[1]).size()).c_str(),
                    (unsigned long long)o->cpu().exec->estatistica().instrucoes_comparadas, fim ? "" : " não terminou");
        if (!o->diario().empty()) std::printf("%s", o->diario().c_str());
        if (o->cpu().exec->diferenca()) std::printf("%.3000s\n", o->cpu().exec->relatorio().c_str());
        if (!ok && !mostra) {
            size_t i = 0;
            while (i < e.size() && i < texto.size() && e[i] == texto[i]) i++;
            const size_t l = e.rfind('\n', i ? i - 1 : 0) + 1;
            std::printf("  esperado: %s\n  saiu:     %s\n", e.substr(l, e.find('\n', i) - l).c_str(), l < texto.size() ? texto.substr(l, texto.find('\n', i) - l).c_str() : "(nada)");
        }
        if (mostra) std::printf("%s", texto.c_str());
    }
    std::printf("%zu módulos, %d com falha\n", todos.size(), falhas);
    return falhas != 0;
}
