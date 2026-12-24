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
        {"ps1", "PlayStation", "PS1", "ps1", ".cue .chd .cso .pbp .iso .img .exe", "r3000", true, true, true, "", "no .cue, deixe os .bin ao lado"},
        {"ps2", "PlayStation 2", "PS2", "ps2", ".iso .chd .cso", "ee", true, true, true, "",
         "nenhum jogo comercial foi testado ainda"},
        {"psp", "PSP", "PSP", "psp", ".iso .cso .chd .pbp", "allegrex", true, true, true, "",
         "nenhum jogo comercial foi testado ainda"},
        {"n64", "Nintendo 64", "N64", "n64", ".z64 .n64 .v64", "vr4300", false, true, true, "",
         "nenhum jogo comercial foi testado ainda"},
        {"nds", "Nintendo DS", "DS", "nds", ".nds", "arm946e-s", false, true, true, "",
         "nenhum jogo comercial foi testado ainda"},
        {"dc", "Dreamcast", "DC", "dc", ".gdi .chd .cue .iso .cdi", "sh4", true, true, true, "",
         "nenhum jogo comercial foi testado ainda; no .gdi e no .cue, deixe as faixas ao lado"},
        {"saturn", "Saturn", "SAT", "saturn", ".cue .chd .iso", "sh2", true, true, true, "",
         "nenhum jogo comercial foi testado ainda; no .cue, deixe o .bin ao lado"},
        // S5: a CPU já tem tradutor de entrada; os chips de vídeo e som ainda não (docs/origem.md, "Chips dos consoles 3D").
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

std::vector<std::string> extensoes_que_abrem(const Sistema& s) {
    static const char* const nao_abrem[] = {".cdi", ".pbp", ".exe"};
    std::vector<std::string> r;
    std::istringstream in(s.extensoes);
    std::string x;
    while (in >> x) {
        bool fora = false;
        for (const char* n : nao_abrem) fora = fora || x == n;
        if (!fora) r.push_back(x);
    }
    return r;
}

namespace {
std::string texto_json(const std::string& s) {
    std::string r = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') r += '\\';
        r += c;
    }
    return r + "\"";
}
}  // namespace

std::string consoles_json() {
    std::string r =
        "{\n  \"leia\": \"Gerado pelo build do RH-Emu (rhemu-consoles) a partir de src/core/sistemas.cpp: não edite à mão. "
        "'extensoes': só os formatos que abrem de verdade. 'pronto': false aparece como (em breve). 'aviso' é opcional "
        "e sai no LEIA-ME.\",\n  \"formato\": 1,\n  \"consoles\": [\n";
    const auto& t = sistemas();
    for (size_t i = 0; i < t.size(); i++) {
        const Sistema& s = t[i];
        r += "    {\"id\": " + texto_json(s.id) + ", \"nome\": " + texto_json(s.nome) + ", \"pasta\": " +
             texto_json(s.pasta) + ", \"extensoes\": [";
        const auto ex = extensoes_que_abrem(s);
        for (size_t k = 0; k < ex.size(); k++) r += (k ? ", " : "") + texto_json(ex[k]);
        r += std::string("], \"pronto\": ") + (s.nucleo ? "true" : "false");
        if (*s.aviso) r += ", \"aviso\": " + texto_json(s.aviso);
        r += i + 1 < t.size() ? "},\n" : "}\n";
    }
    return r + "  ]\n}\n";
}

}  // namespace rhemu
