#include "sistemas.hpp"

#include <sstream>

namespace rhemu {

namespace {
std::string minusculas(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
    return s;
}
std::string extensao(const std::string& c) {
    const size_t b = c.find_last_of("/\\");
    const size_t p = c.find_last_of('.');
    if (p == std::string::npos || (b != std::string::npos && p < b)) return {};
    return minusculas(c.substr(p));
}
std::string pasta_mae(const std::string& c) {
    const size_t b = c.find_last_of("/\\");
    if (b == std::string::npos) return {};
    const size_t a = c.find_last_of("/\\", b - 1);
    return minusculas(c.substr(a == std::string::npos ? 0 : a + 1, b - (a == std::string::npos ? 0 : a + 1)));
}
bool tem_ext(const Sistema& s, const std::string& e) {
    std::istringstream in(s.extensoes);
    std::string x;
    while (in >> x)
        if (x == e) return true;
    return false;
}
}  // namespace

const std::vector<Sistema>& sistemas() {
    static const std::vector<Sistema> t = {
        {"nes", "NES", "NES", "nes", ".nes", "2a03", false, true, true, ""},
        {"snes", "Super Nintendo", "SNES", "snes", ".sfc .smc", "65816", false, true, true, ""},
        {"gb", "Game Boy", "GB", "gb", ".gb", "sm83", false, true, true, ""},
        {"gbc", "Game Boy Color", "GBC", "gbc", ".gbc .cgb", "sm83", false, true, true, ""},
        {"gba", "Game Boy Advance", "GBA", "gba", ".gba", "arm7tdmi", false, true, true, ""},
        {"sms", "Master System", "SMS", "sms", ".sms", "z80", false, true, true, ""},
        {"gg", "Game Gear", "GG", "gg", ".gg", "z80", false, true, true, ""},
        {"md", "Mega Drive", "MD", "md", ".md .gen .smd", "68000", false, true, true, ""},
        {"ps1", "PlayStation", "PS1", "ps1", ".cue .chd .pbp .iso .img .exe", "r3000", true, true, true, ""},
        {"ps2", "PlayStation 2", "PS2", "ps2", ".iso .chd .cso", "ee", true, false, false, "tradutor EE na S7"},
        {"psp", "PSP", "PSP", "psp", ".iso .cso .pbp", "allegrex", true, true, true, ""},
        // S5: a CPU já tem tradutor de entrada; os chips de vídeo e som ainda não (docs/origem.md, "Chips dos consoles 3D").
        {"saturn", "Saturn", "SAT", "saturn", ".cue .chd", "sh2", true, true, false, "núcleo com os chips de vídeo e som, depois da S5"},
        {"dc", "Dreamcast", "DC", "dc", ".gdi .cdi .chd", "sh4", true, true, false, "núcleo com os chips de vídeo e som, depois da S5"},
        {"n64", "Nintendo 64", "N64", "n64", ".z64 .n64 .v64", "vr4300", false, true, false, "núcleo com os chips de vídeo e som, depois da S5"},
        {"nds", "Nintendo DS", "DS", "nds", ".nds", "arm946e-s", false, true, false, "núcleo com os chips de vídeo e som, depois da S5"},
        {"3ds", "Nintendo 3DS", "3DS", "3ds", ".3ds .cci", "arm11", false, true, false, "núcleo com os chips de vídeo e som, depois da S5"},
    };
    return t;
}

const Sistema* sistema_por_id(const std::string& id) {
    for (const Sistema& s : sistemas())
        if (id == s.id) return &s;
    return nullptr;
}

std::string sistema_do_caminho(const std::string& caminho) {
    const std::string e = extensao(caminho), pasta = pasta_mae(caminho);
    if (e.empty()) return {};
    // Na pasta de um sistema de cartucho, a extensão dele (ou .bin) decide.
    for (const Sistema& s : sistemas())
        if (!s.disco && pasta == s.pasta && (tem_ext(s, e) || e == ".bin")) return s.id;
    for (const Sistema& s : sistemas())
        if (!s.disco && tem_ext(s, e)) return s.id;
    if (e == ".iso" || e == ".bin" || e == ".cue" || e == ".img" || e == ".gdi" || e == ".chd" || e == ".cso" ||
        e == ".cdi" || e == ".pbp")
        return "disco";
    if (e == ".exe" && pasta == "ps1") return "ps1";
    return {};
}

std::string pastas_e_extensoes(bool so_com_nucleo) {
    std::string r;
    for (const Sistema& s : sistemas()) {
        if (so_com_nucleo && !s.nucleo) continue;
        if (!r.empty()) r += ", ";
        r += std::string("jogos/") + s.pasta + "/ (" + s.extensoes + ")";
    }
    return r;
}

}  // namespace rhemu
