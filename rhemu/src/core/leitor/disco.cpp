#include "disco.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>

#include "pacote.hpp"
#include "rhemu/util.hpp"

namespace fs = std::filesystem;

namespace rhemu::leitor {

namespace {
fs::path caminho_de(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

const uint8_t kSync[12] = {0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0};

std::string extensao(const std::string& c) {
    auto u = caminho_de(c).extension().u8string();
    return maiusculas(std::string(u.begin(), u.end()));
}

std::string pasta_de(const std::string& c) {
    auto u = caminho_de(c).parent_path().u8string();
    return std::string(u.begin(), u.end());
}

// Divide uma linha em palavras, respeitando aspas.
std::vector<std::string> palavras(const std::string& l) {
    std::vector<std::string> r;
    size_t i = 0;
    while (i < l.size()) {
        while (i < l.size() && (l[i] == ' ' || l[i] == '\t' || l[i] == '\r')) i++;
        if (i >= l.size()) break;
        std::string p;
        if (l[i] == '"') {
            i++;
            while (i < l.size() && l[i] != '"') p += l[i++];
            i++;
        } else {
            while (i < l.size() && l[i] != ' ' && l[i] != '\t' && l[i] != '\r') p += l[i++];
        }
        r.push_back(p);
    }
    return r;
}

std::vector<std::string> linhas(const std::vector<uint8_t>& d) {
    std::vector<std::string> r;
    std::string l;
    for (uint8_t c : d) {
        if (c == '\n') {
            r.push_back(l);
            l.clear();
        } else if (c != '\r') {
            l += (char)c;
        }
    }
    if (!l.empty()) r.push_back(l);
    return r;
}

uint32_t le32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
}  // namespace

std::string minusculas(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
    return s;
}
std::string maiusculas(std::string s) {
    for (char& c : s)
        if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    return s;
}

std::string aparar(std::string s) {
    const char* esp = " \t\r\n";
    s.erase(0, s.find_first_not_of(esp));
    const auto f = s.find_last_not_of(esp);
    s.erase(f == std::string::npos ? 0 : f + 1);
    return s;
}

bool Disco::abrir_memoria(std::vector<uint8_t> dados, uint32_t tam_setor, uint32_t base_lba) {
    f_ = nullptr;
    mem_ = std::move(dados);
    em_memoria_ = true;
    tam_setor_ = passo_ = tam_setor;
    base_ = base_lba;
    deslocamento_ = 0;
    setores_ = (uint32_t)(mem_.size() / tam_setor_);
    formato_ = tam_setor == 2048 ? "ISO (2048 bytes por setor)" : "imagem crua (2352 bytes por setor)";
    return setores_ > 0;
}

bool Disco::abrir_arquivo(const std::string& caminho, uint32_t tam_setor, uint32_t base, std::string& erro) {
    f_ = Imagem::abrir(caminho, erro);
    if (!f_) return false;
    em_memoria_ = false;
    deslocamento_ = 0;
    if (!f_->faixas.empty()) {   // .chd de CD: a primeira faixa de dados
        // No GD-ROM, o jogo está na área de alta densidade.
        const auto usar = [&](const Imagem::Faixa& q) {
            tam_setor_ = q.tam_setor, passo_ = q.passo ? q.passo : f_->passo, deslocamento_ = q.desloc;
            base_ = (uint32_t)q.no_arquivo, setores_ = (uint32_t)(q.fim - q.no_arquivo);
        };
        const Imagem::Faixa* x = nullptr;
        for (const auto& q : f_->faixas) {
            if (q.audio || (f_->gd && q.no_arquivo < 45000)) continue;
            if (!x) x = &q;
            if (f_->tipo != "CDI") break;
            uint8_t s[2048];   // num .cdi do Dreamcast, o jogo está na faixa da segunda sessão que começa com o IP.BIN
            usar(q);
            if (ler_setor(base_, s) && !std::memcmp(s, "SEGA SEGAKATANA ", 16)) return true;
        }
        if (!x) return erro = "o ." + minusculas(f_->tipo) + " não tem faixa de dados", false;
        usar(*x);
        return true;
    }
    // Setor cru? (sincronismo no começo do arquivo)
    uint8_t cab[12] = {};
    if (f_->ler(0, cab, 12) == 12 && std::memcmp(cab, kSync, 12) == 0) tam_setor = 2352;
    tam_setor_ = passo_ = tam_setor;
    base_ = base;
    setores_ = (uint32_t)(f_->tam / tam_setor_);
    if (!setores_) {
        erro = "imagem vazia ou pequena demais: " + caminho;
        return false;
    }
    return true;
}

bool Disco::abrir(const std::string& pedido, std::string& erro) {
    const std::string caminho = pacote::jogo(pedido, &erro);
    if (caminho.empty()) return false;
    const std::string ext = extensao(caminho);
    iso_ok_ = false;
    if (ext == ".CUE") {
        std::vector<uint8_t> d;
        if (!rhemu::ler_arquivo(caminho, d, erro)) return false;
        std::string arq;
        uint32_t tam = 0, base = 0;
        for (const std::string& l : linhas(d)) {
            auto p = palavras(l);
            if (p.empty()) continue;
            const std::string k = maiusculas(p[0]);
            if (k == "REM" && p.size() >= 2 && maiusculas(p[1]) == "HIGH-DENSITY") {   // GD-ROM: o jogo está na segunda área
                base = 45000, tam = 0, arq.clear();
            } else if (k == "FILE" && p.size() >= 2) {
                if (tam && base) break;
                if (tam) continue;  // a faixa de dados já foi achada no arquivo anterior
                arq = p[1];
            } else if (k == "TRACK" && p.size() >= 3 && !tam) {
                const std::string modo = maiusculas(p[2]);
                if (modo.rfind("MODE", 0) == 0) tam = modo.find("2048") != std::string::npos ? 2048 : modo.find("2336") != std::string::npos ? 2336 : 2352;
            }
        }
        if (arq.empty() || !tam) {
            erro = "o .cue não tem faixa de dados (MODE1/MODE2)";
            return false;
        }
        const std::string bin = juntar(pasta_de(caminho), arq);
        if (!abrir_arquivo(bin, tam, base, erro)) return false;
        formato_ = "CUE/BIN (" + std::to_string(tam_setor_) + " bytes por setor)";
        return true;
    }
    if (ext == ".GDI") {
        std::vector<uint8_t> d;
        if (!rhemu::ler_arquivo(caminho, d, erro)) return false;
        std::string escolhido;
        uint32_t lba = 0, tam = 0;
        bool achou = false;
        auto ls = linhas(d);
        for (size_t i = 1; i < ls.size(); i++) {
            auto p = palavras(ls[i]);
            if (p.size() < 5) continue;
            const uint32_t l = (uint32_t)std::strtoul(p[1].c_str(), nullptr, 10);
            const int tipo = std::atoi(p[2].c_str());
            const uint32_t ts = (uint32_t)std::strtoul(p[3].c_str(), nullptr, 10);
            if (tipo != 4) continue;  // 4 = dados
            // A área de alta densidade (LBA 45000) tem o IP.BIN e o sistema de arquivos do jogo.
            if (!achou || l >= 45000) {
                escolhido = p[4];
                lba = l;
                tam = ts;
                achou = true;
            }
        }
        if (!achou) {
            erro = "o .gdi não tem faixa de dados";
            return false;
        }
        if (!abrir_arquivo(juntar(pasta_de(caminho), escolhido), tam == 2048 ? 2048 : 2352, lba, erro)) return false;
        formato_ = "GDI (faixa de dados no LBA " + std::to_string(lba) + ", " + std::to_string(tam_setor_) + " bytes por setor)";
        return true;
    }
    if (!abrir_arquivo(caminho, 2048, 0, erro)) return false;
    if (f_->tipo.empty()) formato_ = tam_setor_ == 2048 ? "ISO (2048 bytes por setor)" : "imagem crua (2352 bytes por setor)";
    else formato_ = f_->tipo + (f_->faixas.empty() ? " (" : " de CD (") + std::to_string(tam_setor_) + " bytes por setor)";
    return true;
}

bool Disco::ler_setor(uint32_t lba, uint8_t* destino) {
    if (lba < base_ || lba - base_ >= setores_) return false;
    const uint64_t pos = deslocamento_ + (uint64_t)(lba - base_) * passo_;
    setor_.resize(tam_setor_);
    if (em_memoria_) {
        std::memcpy(setor_.data(), mem_.data() + pos, tam_setor_);
    } else {
        if (!f_ || f_->ler(pos, setor_.data(), tam_setor_) != tam_setor_) return false;
    }
    uint32_t off = 0;
    if (tam_setor_ == 2336) off = 8;
    if (tam_setor_ == 2352) off = setor_[15] == 2 ? 24 : 16;  // modo 2 forma 1: subcabeçalho de 8 bytes
    std::memcpy(destino, setor_.data() + off, 2048);
    return true;
}

bool Disco::ler(uint32_t lba, uint32_t bytes, std::vector<uint8_t>& saida) {
    saida.resize(bytes);
    uint8_t s[2048];
    for (uint32_t o = 0; o < bytes; o += 2048, lba++) {
        if (!ler_setor(lba, s)) {
            saida.resize(o);
            return false;
        }
        std::memcpy(saida.data() + o, s, std::min<uint32_t>(2048, bytes - o));
    }
    return true;
}

bool Disco::iso(std::string& erro) {
    uint8_t s[2048];
    // Descritores a partir do setor 16 da faixa: 1 = primário, 255 = fim.
    for (uint32_t i = 16; i < 32; i++) {
        if (!ler_setor(base_ + i, s)) break;
        if (std::memcmp(s + 1, "CD001", 5) != 0) break;
        if (s[0] == 255) break;
        if (s[0] != 1) continue;
        id_sistema_ = aparar(std::string((const char*)s + 8, 32));
        id_volume_ = aparar(std::string((const char*)s + 40, 32));
        const uint8_t* raiz = s + 156;
        raiz_lba_ = le32(raiz + 2);
        raiz_tam_ = le32(raiz + 10);
        iso_ok_ = raiz_tam_ > 0;
        if (!iso_ok_) erro = "ISO 9660 sem diretório raiz";
        return iso_ok_;
    }
    erro = "sem sistema de arquivos ISO 9660";
    return false;
}

bool Disco::ler_dir(uint32_t lba, uint32_t tam, const std::string& prefixo, std::vector<Arquivo>& saida, size_t max,
                    int nivel) {
    if (nivel > 16 || tam > (16u << 20)) return false;
    std::vector<uint8_t> d;
    if (!ler(lba, tam, d)) return false;
    std::vector<Arquivo> pastas;
    size_t i = 0;
    while (i < d.size() && saida.size() < max) {
        const uint8_t n = d[i];
        if (n == 0) {  // o resto do setor está vazio: próximo setor
            i = (i / 2048 + 1) * 2048;
            continue;
        }
        if (i + n > d.size() || n < 34) break;
        const uint8_t* r = d.data() + i;
        const uint8_t nl = r[32];
        if (33 + nl <= n && !(nl == 1 && (r[33] == 0 || r[33] == 1))) {
            std::string nome((const char*)r + 33, nl);
            if (auto p = nome.find(';'); p != std::string::npos) nome.erase(p);
            if (!nome.empty() && nome.back() == '.') nome.pop_back();
            Arquivo a;
            a.caminho = prefixo + nome;
            a.lba = le32(r + 2);
            a.tamanho = le32(r + 10);
            a.pasta = (r[25] & 2) != 0;
            saida.push_back(a);
            if (a.pasta) pastas.push_back(a);
        }
        i += n;
    }
    for (const Arquivo& p : pastas)
        if (saida.size() < max) ler_dir(p.lba, p.tamanho, p.caminho + "/", saida, max, nivel + 1);
    return true;
}

bool Disco::listar(std::vector<Arquivo>& todos, size_t max) {
    todos.clear();
    if (!iso_ok_) return false;
    return ler_dir(raiz_lba_, raiz_tam_, "", todos, max, 0);
}

bool Disco::achar(const std::string& caminho, Arquivo& a) {
    if (!iso_ok_) return false;
    std::string c = maiusculas(caminho);
    std::replace(c.begin(), c.end(), '\\', '/');
    while (!c.empty() && c[0] == '/') c.erase(0, 1);
    if (auto p = c.find(';'); p != std::string::npos) c.erase(p);
    // Desce pasta por pasta (sem listar o disco inteiro).
    uint32_t lba = raiz_lba_, tam = raiz_tam_;
    size_t ini = 0;
    for (;;) {
        const size_t f = c.find('/', ini);
        const std::string parte = c.substr(ini, f == std::string::npos ? std::string::npos : f - ini);
        std::vector<uint8_t> d;
        if (!ler(lba, std::min<uint32_t>(tam, 16u << 20), d)) return false;
        bool achou = false;
        for (size_t i = 0; i < d.size();) {
            const uint8_t n = d[i];
            if (n == 0) {
                i = (i / 2048 + 1) * 2048;
                continue;
            }
            if (i + n > d.size() || n < 34) break;
            const uint8_t* r = d.data() + i;
            const uint8_t nl = r[32];
            std::string nome = 33 + nl <= n ? std::string((const char*)r + 33, nl) : std::string();
            if (auto p = nome.find(';'); p != std::string::npos) nome.erase(p);
            if (!nome.empty() && nome.back() == '.') nome.pop_back();
            if (maiusculas(nome) == parte) {
                a.caminho = c;
                a.lba = le32(r + 2);
                a.tamanho = le32(r + 10);
                a.pasta = (r[25] & 2) != 0;
                achou = true;
                break;
            }
            i += n;
        }
        if (!achou) return false;
        if (f == std::string::npos) return true;
        if (!a.pasta) return false;
        lba = a.lba;
        tam = a.tamanho;
        ini = f + 1;
    }
}

bool Disco::ler_arquivo(const Arquivo& a, std::vector<uint8_t>& saida, size_t max) {
    return ler(a.lba, (uint32_t)std::min<size_t>(a.tamanho, max), saida);
}

}  // namespace rhemu::leitor
