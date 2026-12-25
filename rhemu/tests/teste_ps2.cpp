// RH-Emu — console PS2 (S6): roda os programas .elf livres do ps2autotests (ISC) no console inteiro e compara o texto com
// o do console de verdade (arquivos .expected), com os tradutores do EE, do IOP e das VUs conferidos contra os
// interpretadores a cada fatia.
// Uso: teste_ps2 <pasta tests do ps2autotests> [filtro] [--texto] [--rapido] [--thread] [--lista arquivo de esperados]
#include "externos.hpp"
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <set>

#include "../src/core/ps2/ps2.hpp"
#include "rhemu/util.hpp"

using namespace rhemu;
namespace fs = std::filesystem;

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    pular_sem_externo(argv[1]);
    std::string filtro, lista;
    bool mostra = false, rapido = false, fio = false;
    for (int k = 2; k < argc; k++) {
        const std::string a = argv[k];
        if (a == "--texto") mostra = true;
        else if (a == "--rapido") rapido = true;
        else if (a == "--thread") fio = rapido = true;   // VU1 e GS na thread deles: o texto tem de ser o mesmo
        else if (a == "--lista" && k + 1 < argc) lista = argv[++k];
        else filtro = a;
    }
    std::string erro;
    std::set<std::string> conhecidos;   // os que ainda não batem: precisam continuar na lista, e só eles
    if (!lista.empty()) {
        std::vector<uint8_t> d;
        if (!ler_arquivo(lista, d, erro)) { std::printf("%s\n", erro.c_str()); return 2; }
        std::string l;
        for (const uint8_t c : d) {
            if (c != '\n') { l += (char)c; continue; }
            if (!l.empty() && l[0] != '#') conhecidos.insert(l.substr(0, l.find(' ')));
            l.clear();
        }
    }
    std::vector<std::string> todos;
    for (const auto& e : fs::recursive_directory_iterator(argv[1]))
        if (e.path().extension() == ".elf" && fs::relative(e.path(), argv[1]).generic_string().rfind(filtro, 0) == 0 && fs::exists(fs::path(e.path()).replace_extension("expected"))) todos.push_back(e.path().string());
    std::sort(todos.begin(), todos.end());
    int falhas = 0, certos = 0, sabidos = 0;
    uint64_t instrucoes = 0;
    for (const auto& c : todos) {
        const std::string nome = fs::relative(c, argv[1]).generic_string();
        auto o = std::make_unique<ps2::Ps2>();
        OpcoesCpu op;
        op.comparar = !rapido;
        o->ajuste.vu_thread = fio;
        o->configurar(op);
        std::string texto;
        bool fim = false;
        o->texto = [&](const std::string& s) {
            if (!fim) texto += s;
            if (mostra) std::printf("%s", s.c_str()), std::fflush(stdout);
            fim |= texto.find("-- TEST END\n") != std::string::npos;
        };
        o->reiniciar();
        o->arq.pasta_host = fs::path(c).parent_path().string();
        std::vector<uint8_t> d, esp;
        ler_arquivo(c, d, erro);
        ler_arquivo(c.substr(0, c.size() - 3) + "expected", esp, erro);
        if (!o->carregar_elf(d, "host0:" + fs::path(c).filename().string(), {}, erro)) std::printf("%s\n", erro.c_str());
        const auto t0 = std::chrono::steady_clock::now();
        int q = 0;
        for (; q < 300 && !fim && !o->acabou() && !o->diferenca(); q++) o->quadro();
        const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::erase(texto, '\r');
        std::erase(esp, '\r');
        const std::string e(esp.begin(), esp.end());
        const bool dif = o->diferenca(), ok = fim && texto == e && !dif, sabido = !ok && !dif && conhecidos.count(nome);
        falhas += !ok && !sabido, certos += ok, sabidos += sabido;
        if (ok && conhecidos.count(nome)) std::printf("%s passou: tire da lista\n", nome.c_str()), falhas++;
        const uint64_t n = o->ee.exec->estatistica().instrucoes_comparadas + o->vu0.exec->estatistica().instrucoes_comparadas + o->vu1.exec->estatistica().instrucoes_comparadas + o->iop.cpu().exec->estatistica().instrucoes_comparadas;
        instrucoes += n;
        std::printf("%-8s %s (%llu instruções, %d quadros, %.1f s)%s\n", ok ? "certo" : sabido ? "sabido" : "FALHOU", nome.c_str(), (unsigned long long)n, q, s, fim ? "" : " não terminou");
        if (!o->diario().empty()) std::printf("%s", o->diario().c_str());
        if (!o->iop.diario().empty()) std::printf("%s", o->iop.diario().c_str());
        if (dif) std::printf("%.3000s\n", o->relatorio().c_str());
        if (!ok && !sabido && !mostra) {
            size_t i = 0;
            while (i < e.size() && i < texto.size() && e[i] == texto[i]) i++;
            const size_t l = i ? e.rfind('\n', i - 1) + 1 : 0;
            std::printf("  esperado: %.200s\n  saiu:     %.200s\n", e.substr(l, e.find('\n', i) - l).c_str(), l < texto.size() ? texto.substr(l, texto.find('\n', i) - l).c_str() : "(nada)");
        }
        std::fflush(stdout);
    }
    std::printf("%zu programas: %d certos, %d diferenças já conhecidas, %d falhas; %llu instruções comparadas\n", todos.size(), certos, sabidos, falhas, (unsigned long long)instrucoes);
    return falhas != 0 || todos.empty();
}
