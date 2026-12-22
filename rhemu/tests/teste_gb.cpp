// RH-Emu — teste do núcleo de Game Boy e Color (S4b, D-81): a CPU SM83 traduzida com os chips do SameBoy.
//  1. dmg-acid2 e cgb-acid2 (mattcurrie, MIT): a tela tem de ser igual à imagem de referência do autor;
//  2. ROMs de teste do blargg (CPU, tempo da memória, HALT, interrupção e som): todas dizem "Passed";
//  3. programas de verdade (240p test suite e o jogo livre µCity): os quadros são os da CPU do SameBoy, o modo de
//     comparação não acha diferença, há som, e o estado, a SRAM e o cache em disco funcionam.
// Uso: teste_gb <pasta tests/externos> <pasta temporária> [rápido]
#include <filesystem>

#include "consoles.hpp"

using namespace consoles;
using rhemu::BotaoA;
using rhemu::BotaoBaixo;
using rhemu::BotaoDireita;
using rhemu::BotaoStart;

namespace {

std::string pasta;
bool rapido = false;

void acid2(const char* nucleo, const char* rom, uint64_t esperado) {
    const std::string arq = pasta + "/gb/" + rom;
    if (!tem(arq)) return;
    for (const Opcoes& modo : {Opcoes{{"cpu", "tradutor"}}, Opcoes{{"cpu", "tradutor"}, {"comparar", "1"}},
                               Opcoes{{"cpu", "ir"}}, Opcoes{{"cpu", "interpretador"}}}) {
        Jogo j;
        Opcoes o = modo;
        o.push_back({"cores", "puras"});
        if (!j.abrir(nucleo, arq, o) || !j.rodar(30)) return;
        ver(j.c, rom);
        CONFERE(j.c.hash() == esperado, "%s: tela %016llx, a referência é %016llx", rom,
                (unsigned long long)j.c.hash(), (unsigned long long)esperado);
    }
    if (!consoles::falhas) std::printf("%s: igual à imagem de referência\n", rom);
}

// A tela final é a mesma com a CPU do SameBoy, que passa ("Passed") em todas.
void blargg(const char* rom, int quadros, uint64_t passou) {
    const std::string arq = pasta + "/gb/" + rom;
    if (!tem(arq)) return;
    Jogo j;
    if (!j.abrir("gbc", arq, {{"cores", "puras"}}) || !j.rodar(quadros)) return;
    ver(j.c, rom);
    CONFERE(j.c.hash() == passou, "%s: tela %016llx, a que passa é %016llx", rom, (unsigned long long)j.c.hash(),
            (unsigned long long)passou);
    if (j.c.hash() == passou) std::printf("%s: passou\n", rom);
}

uint32_t roteiro(int q) {
    if (q % 90 < 6) return 1u << BotaoStart;
    if (q % 90 >= 30 && q % 90 < 36) return 1u << BotaoA;
    if (q % 90 >= 60 && q % 90 < 64) return 1u << (q % 180 < 90 ? BotaoBaixo : BotaoDireita);
    return 0;
}

void programa(const char* nucleo, const char* rom, int quadros, bool sram) {
    const std::string arq = pasta + "/gb/" + rom;
    if (!tem(arq)) return;
    Jogo ref, trad, comp;
    if (!ref.abrir(nucleo, arq, {{"cpu", "chips"}}) || !trad.abrir(nucleo, arq, {}) ||
        !comp.abrir(nucleo, arq, {{"comparar", "1"}}))
        return;
    if (!ref.rodar(quadros, roteiro) || !trad.rodar(quadros, roteiro) || !comp.rodar(quadros / 3, roteiro)) return;
    ver(trad.c, rom);
    const int fora = fora_do_lugar(ref.quadros, trad.quadros, 2);
    std::printf("%s: %d quadros, %d diferentes da CPU do SameBoy; som RMS %.0f (SameBoy %.0f), %llu amostras\n", rom,
                quadros, fora, trad.c.rms(), ref.c.rms(), (unsigned long long)trad.c.amostras);
    CONFERE(fora * 50 <= quadros, "%s: %d de %d quadros diferentes da CPU do SameBoy", rom, fora, quadros);
    const double por_quadro = double(trad.c.amostras) / quadros;
    CONFERE(por_quadro > 780 && por_quadro < 830, "amostras por quadro: %.1f", por_quadro);
    CONFERE(std::fabs(trad.c.rms() - ref.c.rms()) <= 0.05 * ref.c.rms() + 1, "som diferente do SameBoy");
    conferir_estado(trad, 60, roteiro);
    CONFERE(trad.n->memoria_save().empty() == !sram, "SRAM: %zu bytes", trad.n->memoria_save().size());
}

void save_e_cache(const char* rom, const std::string& tmp) {
    const std::string arq = pasta + "/gb/" + rom;
    if (!tem(arq)) return;
    Jogo a;
    if (!a.abrir("gbc", arq, {})) return;
    auto s = a.n->memoria_save();
    CONFERE(s.size() >= 8192, "SRAM pequena: %zu", s.size());
    for (size_t k = 0; k < s.size(); k++) s[k] = uint8_t(k * 7);  // como o app lendo o .srm
    a.rodar(1);
    auto t = a.n->memoria_save();
    size_t iguais = 0;
    for (size_t k = 0; k < t.size(); k++) iguais += t[k] == uint8_t(k * 7);
    CONFERE(iguais == t.size(), "a SRAM não chegou ao cartucho (%zu de %zu)", iguais, t.size());

    std::filesystem::remove_all(tmp);
    std::vector<uint64_t> q[2];
    for (int v = 0; v < 2; v++) {
        Jogo j;
        if (!j.abrir("gbc", arq, {{"cache", tmp}, {"thread", "1"}}) || !j.rodar(120, roteiro)) return;
        q[v] = j.quadros;
        const std::string st = j.n->status();
        if (v == 1) CONFERE(st.find(" 0 blocos do cache") == std::string::npos, "nada veio do cache:\n%s", st.c_str());
    }
    CONFERE(q[0] == q[1], "a segunda sessão (com o cache) deu quadros diferentes");
    std::filesystem::remove_all(tmp);
}

}  // namespace

int main(int argc, char** argv) {
    pasta = argc > 1 ? argv[1] : "tests/externos";
    const std::string tmp = argc > 2 ? argv[2] : "tmp-gb";
    rapido = argc > 3;
    acid2("gb", "dmg-acid2.gb", 0x5fff914a893f6789);
    acid2("gbc", "cgb-acid2.gbc", 0xc075af977603844c);
    blargg("instr_timing.gb", 200, 0x35a0987a718463e4);
    blargg("mem_timing.gb", 400, 0xb5ba346034a7f3cb);
    blargg("halt_bug.gb", 200, 0x1b71a092f7e0e3a7);
    blargg("interrupt_time.gb", 200, 0xecaf8fe50563fe14);
    if (!rapido) {
        blargg("cpu_instrs.gb", 3300, 0x46e05d2099bbdd79);
        blargg("cgb_sound.gb", 2400, 0xfbb076f8dd43cc2e);
        blargg("dmg_sound.gb", 2400, 0x40deefb20ed80309);
    }
    programa("gb", "gb240p.gb", rapido ? 300 : 1200, false);
    programa("gbc", "ucity.gbc", rapido ? 300 : 1200, true);
    save_e_cache("ucity.gbc", tmp);
    return fim("teste_gb");
}
