// RH-Emu — overclock (D-106, D-117) com serviços falsos do Horizon OC e do sys-clk, com as mesmas conferências de tamanho
// que os de verdade fazem.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

#include "../src/app/clocks.hpp"

using namespace rhemu;
static int falhas = 0;
#define CONFERE(c) do { if (!(c)) std::printf("FALHOU linha %d: %s\n", __LINE__, #c), falhas++; } while (0)

struct Falso final : ServicoClk {
    bool tem_hoc = false, tem_sys = false, ligado = true, sem_limites = false, atrasado = false;
    uint32_t api_hoc = 2, api_sys = 4;
    uint32_t forcada[5] = {}, vista[5] = {};   // "vista" é o que aparece no contexto, que o serviço só renova de tempos em tempos
    int aberto = 0, abertos = 0;               // 1 = hoc, 2 = sys
    std::vector<uint32_t> comandos;

    bool existe(const char* n) override { return std::strcmp(n, "hoc:clk") ? tem_sys : tem_hoc; }
    bool abrir(const char* n) override { return aberto = std::strcmp(n, "hoc:clk") ? 2 : 1, abertos++, true; }
    void fechar() override { aberto = 0; }
    const uint32_t* ver() { if (!atrasado) std::memcpy(vista, forcada, sizeof vista); return vista; }
    bool pedir(uint32_t c, const void* e, size_t te, void* s, size_t ts) override {
        comandos.push_back(c);
        if (c == 0 && ts == 4) return std::memcpy(s, aberto == 1 ? &api_hoc : &api_sys, 4), true;
        if (c == 2 && aberto == 2 && ts == 88) {   // sys-clk: SysClkContext na mensagem
            uint8_t b[88] = {};
            b[0] = ligado;
            std::memcpy(b + 20 + 24, ver(), 12);
            return std::memcpy(s, b, 88), true;
        }
        if (c == 8 && te == 8) {
            uint32_t a[2];
            std::memcpy(a, e, 8);
            if (a[0] >= 5) return false;
            return forcada[a[0]] = a[1], true;
        }
        return false;   // no Horizon OC o contexto (2) e os ajustes (9) só saem por buffer
    }
    bool pedir_buffer(uint32_t c, void* s, size_t ts) override {
        comandos.push_back(c);
        if (aberto != 1) return false;
        if (c == 2 && ts >= 0x500) return std::memset(s, 0, 0x500), std::memcpy(static_cast<uint8_t*>(s) + 40, ver(), 20), true;
        if (c == 9 && ts >= 180 * 8) {
            uint64_t v = sem_limites;
            return std::memset(s, 0, 180 * 8), std::memcpy(static_cast<uint8_t*>(s) + 40, &v, 8), true;
        }
        return false;
    }
};

static bool tem(const std::string& t, const char* p) { return t.find(p) != std::string::npos; }

int main() {
    const std::map<std::string, uint32_t> god = {{"cpu", 1785}, {"gpu", 768}, {"mem", 1600}};
    // 1. Os dois serviços, um por vez: pede, devolve só o que é nosso, fecha.
    for (const bool hoc : {true, false}) {
        Falso f;
        (hoc ? f.tem_hoc : f.tem_sys) = true;
        const char* nome = hoc ? "Horizon OC" : "sys-clk";
        {
            Clocks c(f);
            CONFERE(c.pedir({}).empty() && f.comandos.empty());
            const std::string t = c.pedir(god);
            std::printf("%s\n", t.c_str());
            CONFERE(t == std::string("overclock pedido ao ") + nome + ": cpu 1785 MHz gpu 768 MHz mem 1600 MHz");
            CONFERE(f.aberto == (hoc ? 1 : 2) && f.forcada[0] == 1785000000u && f.forcada[1] == 768000000u && f.forcada[2] == 1600000000u);
            CONFERE(c.pedir({}) == std::string("clocks devolvidos ao ") + nome);
            CONFERE(!f.forcada[0] && !f.forcada[1] && !f.forcada[2] && c.pedir({}).empty());
            // O dono fixou a CPU no serviço: a dele fica, e nós não a soltamos na pausa.
            f.forcada[0] = 1224000000u;
            const std::string d = c.pedir(god);
            CONFERE(tem(d, "cpu (fica o que você fixou no ") && tem(d, "gpu 768 MHz"));
            c.pedir({});
            CONFERE(f.forcada[0] == 1224000000u && !f.forcada[1]);
            // Só o que o perfil pede; ao fechar, devolve.
            f.forcada[0] = 0;
            CONFERE(c.pedir({{"cpu", 1785}, {"gpu", 0}}) == std::string("overclock pedido ao ") + nome + ": cpu 1785 MHz" && !f.forcada[1] && !f.forcada[2]);
        }
        CONFERE(!f.forcada[0] && !f.aberto && f.abertos == 1);
    }
    // 2. Os dois instalados: vale o Horizon OC. Versão desconhecida dele: sobra o sys-clk.
    {
        Falso f;
        f.tem_hoc = f.tem_sys = true;
        Clocks c(f);
        CONFERE(tem(c.pedir(god), "Horizon OC") && f.aberto == 1);
    }
    {
        Falso f;
        f.tem_hoc = f.tem_sys = true, f.api_hoc = 3;
        Clocks c(f);
        CONFERE(tem(c.pedir(god), "ao sys-clk") && f.aberto == 2);
    }
    // 3. Nada instalado, versões diferentes e sys-clk desligado: diz por quê e não mexe em nada.
    {
        Falso f;
        Clocks c(f);
        CONFERE(c.pedir(god) == "sem overclock: nem o Horizon OC nem o sys-clk estão rodando" && f.comandos.empty());
        f.tem_hoc = f.tem_sys = true, f.api_hoc = 1, f.api_sys = 3;
        const std::string t = c.pedir(god);
        CONFERE(tem(t, "Horizon OC") && tem(t, "(1)") && tem(t, "sys-clk") && tem(t, "(3)") && !f.aberto && !f.forcada[0]);
        f.tem_hoc = false, f.api_sys = 4, f.ligado = false;
        CONFERE(tem(c.pedir(god), "desligado") && !f.forcada[0]);
    }
    // 4. "Uncapped Clocks" no Horizon OC: sem o limite dele por modo, a GPU fica quieta e a CPU para em 1581.
    {
        Falso f;
        f.tem_hoc = f.sem_limites = true;
        Clocks c(f);
        const std::string t = c.pedir(god);
        CONFERE(f.forcada[0] == 1581000000u && !f.forcada[1] && f.forcada[2] == 1600000000u && tem(t, "Uncapped"));
    }
    // 5. Pausa rápida: o contexto ainda mostra o nosso pedido velho, que não pode passar por um valor fixado pelo dono.
    for (const bool hoc : {true, false}) {
        Falso f;
        (hoc ? f.tem_hoc : f.tem_sys) = true;
        Clocks c(f);
        c.pedir(god);
        f.ver();
        f.atrasado = true;
        c.pedir({});
        CONFERE(tem(c.pedir(god), "cpu 1785 MHz gpu 768 MHz mem 1600 MHz") && f.forcada[0] == 1785000000u);
    }
    // 6. v0.4, Prompt 1 (D-231): a marca do que está forçado. Gravada ao forçar, apagada ao devolver; a que ficou de uma
    // vez que fechou à força é desfeita na abertura (só o que o serviço ainda mostra com o nosso valor); o tratador de
    // exceção devolve sem abrir nada.
    const std::string marca = (std::filesystem::temp_directory_path() / "rhemu-teste-clock-forcado.txt").string();
    const auto ler = [&] { std::ifstream a(marca); std::stringstream b; b << a.rdbuf(); return b.str(); };
    for (const bool hoc : {true, false}) {
        std::remove(marca.c_str());
        Falso f;
        (hoc ? f.tem_hoc : f.tem_sys) = true;
        {
            Clocks c(f);
            c.marcar_em(marca);
            CONFERE(c.desfazer_anterior().empty() && f.comandos.empty());   // sem marca: nem abre o serviço
            c.pedir(god);
            CONFERE(tem(ler(), "cpu 1785000000\n") && tem(ler(), "gpu 768000000\n") && tem(ler(), "mem 1600000000\n"));
            c.pedir({});
            CONFERE(!std::filesystem::exists(marca));
            c.pedir({{"cpu", 1785}});
            CONFERE(tem(ler(), "cpu 1785000000\n") && !tem(ler(), "gpu"));
            c.devolver_ja();   // como o tratador de exceção faria
            CONFERE(!f.forcada[0] && !std::filesystem::exists(marca));
        }
        // O app foi fechado à força com a CPU e a GPU forçadas; o dono mudou a GPU depois.
        { std::ofstream(marca) << "# marca\ncpu 1785000000\ngpu 768000000\n"; }
        f.forcada[0] = 1785000000u, f.forcada[1] = 921000000u;
        {
            Clocks c(f);
            c.marcar_em(marca);
            const std::string t = c.desfazer_anterior();
            std::printf("%s\n", t.c_str());
            CONFERE(tem(t, "devolvido ao ") && tem(t, "cpu 1785 MHz") && tem(t, "gpu (ficou o que foi mudado depois)"));
            CONFERE(!f.forcada[0] && f.forcada[1] == 921000000u && !std::filesystem::exists(marca));
            CONFERE(c.desfazer_anterior().empty());
        }
        f.forcada[1] = 0;
    }
    {   // Marca sem serviço nenhum: não há clock forçado; a marca some.
        Falso f;
        { std::ofstream(marca) << "cpu 1785000000\n"; }
        Clocks c(f);
        c.marcar_em(marca);
        CONFERE(tem(c.desfazer_anterior(), "nada a desfazer") && !std::filesystem::exists(marca));
    }
    std::printf("clocks: %s\n", falhas ? "FALHOU" : "tudo certo");
    return falhas != 0;
}
