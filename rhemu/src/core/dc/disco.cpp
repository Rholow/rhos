// RH-Emu — disco do Dreamcast. Ver disco.hpp.
#include "disco.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <sstream>

#include "../leitor/pacote.hpp"
#include "rhemu/util.hpp"

namespace rhemu::dc {
namespace {
namespace fs = std::filesystem;
fs::path de_texto(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string texto(const std::u8string& s) { return std::string(s.begin(), s.end()); }
std::string maiusc(std::string s) {
    for (char& c : s) if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    return s;
}
std::vector<std::vector<std::string>> palavras(const std::vector<uint8_t>& d) {
    std::vector<std::vector<std::string>> r;
    std::istringstream t(std::string(d.begin(), d.end()));
    for (std::string l; std::getline(t, l);) {
        std::vector<std::string> p;
        for (size_t i = 0; i < l.size();) {
            if ((uint8_t)l[i] <= ' ') { i++; continue; }
            std::string x;
            if (l[i] == '"') { for (i++; i < l.size() && l[i] != '"'; i++) x += l[i]; i++; }
            else for (; i < l.size() && (uint8_t)l[i] > ' '; i++) x += l[i];
            p.push_back(x);
        }
        r.push_back(std::move(p));
    }
    return r;
}
uint32_t le32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
uint32_t msf(const std::string& s) {
    unsigned a = 0, b = 0, c = 0;
    return std::sscanf(s.c_str(), "%u:%u:%u", &a, &b, &c) == 3 ? (a * 60 + b) * 75 + c : 0;
}
}  // namespace

const Disco::Faixa* Disco::faixa(uint32_t fad) const {
    for (const Faixa& f : faixas_) if (fad >= std::min(f.inicio, f.no_arquivo) && fad < f.fim) return &f;
    return nullptr;
}
uint32_t Disco::fim(bool alta) const {
    if (!gd_ || alta) return gd_ ? 549300u : faixas_.empty() ? 150 : faixas_.back().fim;
    uint32_t f = 150;
    for (const Faixa& x : faixas_) if (x.inicio < kFadAlta) f = std::max(f, x.fim);
    return f;
}
size_t Disco::cru(const Faixa& f, uint32_t fad, uint32_t de, void* d, uint32_t n) {
    if (fad < f.no_arquivo) return 0;
    return f.imagem->ler(f.desloc + (uint64_t)(fad - f.no_arquivo) * f.passo + de, d, n);
}
bool Disco::dados(uint32_t fad, uint8_t* d) {
    const Faixa* f = faixa(fad);
    if (!f || f->audio) return std::memset(d, 0, 2048), false;
    uint32_t de = 0;
    if (f->tam_setor == 2352) {
        uint8_t modo = 0;
        cru(*f, fad, 15, &modo, 1);
        de = modo == 2 ? 24 : 16;
    } else if (f->tam_setor == 2336) de = 8;
    if (cru(*f, fad, de, d, 2048) == 2048) return true;
    std::memset(d, 0, 2048);
    return false;
}
bool Disco::bruto(uint32_t fad, uint8_t* d) {
    const Faixa* f = faixa(fad);
    if (f && f->audio) return audio(fad, reinterpret_cast<int16_t*>(d));
    if (f && f->tam_setor == 2352) return cru(*f, fad, 0, d, 2352) == 2352;
    // A imagem só tem os dados: a sincronia e o cabeçalho são refeitos; a correção de erros fica em zero.
    std::memset(d, 0, 2352), std::memset(d + 1, 0xFF, 10);
    const auto bcd = [](uint32_t v) { return (uint8_t)(v / 10 << 4 | v % 10); };
    d[12] = bcd(fad / 4500), d[13] = bcd(fad / 75 % 60), d[14] = bcd(fad % 75), d[15] = 1;
    return dados(fad, d + 16);
}
bool Disco::audio(uint32_t fad, int16_t* d) {
    const Faixa* f = faixa(fad);
    if (!f || !f->audio || cru(*f, fad, 0, d, 2352) != 2352) return std::memset(d, 0, 2352), false;
    if (f->trocar) for (int k = 0; k < 1176; k++) d[k] = (int16_t)((uint16_t)d[k] << 8 | (uint16_t)d[k] >> 8);
    return true;
}
void Disco::indice(bool alta, uint8_t* d) const {
    std::memset(d, 0xFF, 408);
    const auto por = [&](int k, uint8_t c, uint32_t v) { d[k * 4] = c, d[k * 4 + 1] = (uint8_t)(v >> 16), d[k * 4 + 2] = (uint8_t)(v >> 8), d[k * 4 + 3] = (uint8_t)v; };
    const Faixa *p = nullptr, *u = nullptr;
    for (const Faixa& f : faixas_) {
        if (gd_ && (f.inicio >= kFadAlta) != alta) continue;
        if (!p) p = &f;
        u = &f;
        por(f.numero - 1, f.audio ? 0x01 : 0x41, f.inicio);
    }
    if (!p) return;
    por(99, p->audio ? 0x01 : 0x41, (uint32_t)p->numero << 16), por(100, u->audio ? 0x01 : 0x41, (uint32_t)u->numero << 16);
    por(101, u->audio ? 0x01 : 0x41, fim(alta));
}
bool Disco::arquivo(const std::string& nome, std::vector<uint8_t>& d) {
    uint8_t s[2048];
    if (!dados(base_ + 16, s) || std::memcmp(s + 1, "CD001", 5)) return false;
    uint32_t lba = le32(s + 158), n = le32(s + 166);
    const std::string alvo = maiusc(nome);
    for (uint32_t k = 0; k < (n + 2047) / 2048 && k < 256; k++) {
        if (!dados(lba + 150 + k, s)) return false;
        for (uint32_t o = 0; o + 33 < 2048 && s[o]; o += s[o]) {
            std::string x(reinterpret_cast<const char*>(s + o + 33), std::min<uint32_t>(s[o + 32], 2048 - o - 33));
            x = maiusc(x.substr(0, x.find(';')));
            if (x != alvo || (s[o + 25] & 2)) continue;
            const uint32_t de = le32(s + o + 2) + 150, t = le32(s + o + 10);
            if (t > 64u << 20) return false;
            d.resize((t + 2047) / 2048 * 2048);
            for (uint32_t j = 0; j < d.size() / 2048; j++) if (!dados(de + j, &d[j * 2048])) return false;
            d.resize(t);
            return true;
        }
    }
    return false;
}

bool Disco::gdi(const std::string& caminho, std::string& erro) {
    std::vector<uint8_t> d;
    if (!ler_arquivo(caminho, d, erro)) return false;
    const std::string pasta = texto(de_texto(caminho).parent_path().u8string());
    for (const auto& p : palavras(d)) {
        if (p.size() < 5) continue;
        Faixa f;
        f.numero = std::atoi(p[0].c_str()), f.audio = std::atoi(p[2].c_str()) != 4;
        f.no_arquivo = f.inicio = (uint32_t)std::strtoul(p[1].c_str(), nullptr, 10) + 150;
        f.tam_setor = f.passo = (uint32_t)std::strtoul(p[3].c_str(), nullptr, 10);
        f.desloc = p.size() > 5 ? std::strtoull(p[5].c_str(), nullptr, 10) : 0;
        if (f.numero != (int)faixas_.size() + 1 || (f.passo != 2048 && f.passo != 2336 && f.passo != 2352)) return erro = "o .gdi tem uma linha inválida", false;
        f.imagem = leitor::Imagem::abrir(juntar(pasta, p[4]), erro);
        if (!f.imagem) return false;
        f.fim = f.inicio + (uint32_t)((f.imagem->tam - std::min(f.imagem->tam, f.desloc)) / f.passo);
        faixas_.push_back(std::move(f));
    }
    if (faixas_.size() < 3) return erro = "o .gdi tem menos de três faixas", false;
    return true;
}
bool Disco::cue(const std::string& caminho, std::string& erro) {
    std::vector<uint8_t> d;
    if (!ler_arquivo(caminho, d, erro)) return false;
    const std::string pasta = texto(de_texto(caminho).parent_path().u8string());
    std::shared_ptr<leitor::Imagem> im;
    uint32_t arq = 150, pausa = 0;   // FAD onde o arquivo atual começa
    uint64_t pos = 0;                // no arquivo: byte do último índice
    uint32_t setor = 0;              // e o setor dele
    const auto fechar = [&] {        // o arquivo acabou: a última faixa vai até o fim dele
        if (!im || faixas_.empty() || faixas_.back().fim) return;
        Faixa& f = faixas_.back();
        f.fim = f.no_arquivo + (uint32_t)((im->tam - std::min(im->tam, f.desloc)) / f.passo);
        arq = f.fim;
    };
    for (const auto& p : palavras(d)) {
        if (p.empty()) continue;
        const std::string k = maiusc(p[0]);
        if (k == "REM" && p.size() > 1 && maiusc(p[1]) == "HIGH-DENSITY") fechar(), im = nullptr, arq = kFadAlta, gd_ = true;
        else if (k == "FILE" && p.size() > 1) {
            fechar();
            im = leitor::Imagem::abrir_faixa(juntar(pasta, p[1]), p.size() > 2 ? p[2] : "", erro);
            if (!im) return false;
            pos = 0, setor = 0;
        } else if (k == "TRACK" && p.size() > 2 && im) {
            const std::string m = maiusc(p[2]);
            Faixa f;
            f.numero = (int)faixas_.size() + 1, f.audio = m == "AUDIO", f.trocar = f.audio && im->trocar, f.imagem = im;
            f.tam_setor = f.passo = m.find("2048") != std::string::npos ? 2048 : m.find("2336") != std::string::npos ? 2336 : 2352;
            pausa = 0;
            faixas_.push_back(std::move(f));
        } else if (k == "PREGAP" && p.size() > 1) pausa = msf(p[1]);
        else if (k == "INDEX" && p.size() > 2 && !faixas_.empty() && im) {
            Faixa& f = faixas_.back();
            const uint32_t i = (uint32_t)std::atoi(p[1].c_str()), t = msf(p[2]);
            if (i > 1) continue;
            const uint32_t passo = faixas_.size() > 1 && faixas_[faixas_.size() - 2].imagem == im ? faixas_[faixas_.size() - 2].passo : f.passo;
            if (i == 0 || !f.no_arquivo) {   // o primeiro índice desta faixa
                pos += (uint64_t)(t - setor) * passo, setor = t;
                if (faixas_.size() > 1) { Faixa& a = faixas_[faixas_.size() - 2]; if (a.imagem == im && !a.fim) a.fim = arq + t; }
                arq += pausa;
                f.desloc = pos, f.no_arquivo = arq + t;
            }
            if (i == 1) f.inicio = arq + t;
        }
    }
    fechar();
    if (faixas_.empty()) return erro = "o .cue não tem faixas", false;
    for (Faixa& f : faixas_) if (!f.inicio) f.inicio = f.no_arquivo;
    return true;
}

bool Disco::abrir(const std::string& pedido, std::string& erro) {
    *this = Disco();
    const std::string caminho = leitor::pacote::jogo(pedido, &erro);
    if (caminho.empty()) return false;
    const std::string ext = maiusc(texto(de_texto(caminho).extension().u8string()));
    if (ext == ".GDI") {
        if (!gdi(caminho, erro)) return faixas_.clear(), false;
    } else if (ext == ".CUE") {
        if (!cue(caminho, erro)) return faixas_.clear(), false;
    } else {
        std::shared_ptr<leitor::Imagem> im = leitor::Imagem::abrir(caminho, erro);
        if (!im) return false;
        for (const auto& x : im->faixas) {
            Faixa f;
            f.numero = x.numero, f.audio = x.audio, f.trocar = x.trocar, f.tam_setor = x.tam_setor, f.passo = x.passo ? x.passo : im->passo, f.imagem = im;
            f.inicio = (uint32_t)x.musica + 150, f.no_arquivo = (uint32_t)x.no_arquivo + 150, f.fim = (uint32_t)x.fim + 150, f.desloc = x.desloc;
            faixas_.push_back(f);
        }
        gd_ = im->gd;
        if (faixas_.empty()) {
            uint8_t c[12] = {};
            Faixa f;
            f.tam_setor = f.passo = im->ler(0, c, 12) == 12 && c[0] == 0 && c[1] == 0xFF && c[10] == 0xFF && c[11] == 0 ? 2352 : 2048;
            f.inicio = f.no_arquivo = 150, f.fim = 150 + (uint32_t)(im->tam / f.passo), f.imagem = im;
            faixas_.push_back(f);
        }
    }
    gd_ |= faixas_.size() >= 3 && faixas_[2].inicio == kFadAlta;
    // O jogo começa na primeira faixa da área de alta densidade ou, num CD, na última faixa de dados.
    Faixa* b = nullptr;
    for (Faixa& f : faixas_) {
        if (f.audio) continue;
        if (!gd_) b = &f;
        else if (!b && f.inicio >= kFadAlta) b = &f;
    }
    if (!b) return erro = "o disco não tem uma faixa de dados do Dreamcast", faixas_.clear(), false;
    base_ = b->inicio;
    if (!gd_ && faixas_.size() > 1) {
        // Um CD com duas sessões: o .cue não diz o espaço entre elas. A pasta principal aponta para ela mesma quando acertamos.
        const uint32_t n = b->fim - b->inicio;
        for (const uint32_t c : {b->inicio, b->inicio + 11400, b->inicio + 11250, 11852u}) {
            const uint32_t d = c - b->inicio;
            b->inicio += d, b->no_arquivo += d, b->fim += d;
            uint8_t s[2048];
            uint32_t raiz = 0;
            if (dados(c + 16, s) && !std::memcmp(s + 1, "CD001", 5)) raiz = le32(s + 158);
            if (raiz && raiz + 150 >= c && raiz + 150 < c + n && dados(raiz + 150, s) && le32(s + 2) == raiz) { base_ = c; break; }
            b->inicio -= d, b->no_arquivo -= d, b->fim -= d;
        }
    }
    return true;
}

}  // namespace rhemu::dc
