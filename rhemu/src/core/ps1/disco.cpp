#include "disco.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#include "../leitor/disco.hpp"
#include "rhemu/util.hpp"

namespace fs = std::filesystem;

namespace rhemu::ps1 {

namespace {
const uint8_t kSinc[12] = {0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0};
fs::path caminho_de(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

bool ir_para(FILE* f, uint64_t p) {
#if defined(_WIN32)
    return _fseeki64(f, (long long)p, SEEK_SET) == 0;
#else
    return fseeko(f, (off_t)p, SEEK_SET) == 0;
#endif
}

std::vector<std::string> palavras(const std::string& l) {
    std::vector<std::string> r;
    size_t i = 0;
    while ((i = l.find_first_not_of(" \t\r", i)) != std::string::npos) {
        const bool aspas = l[i] == '"';
        const size_t f = aspas ? l.find('"', i + 1) : l.find_first_of(" \t\r", i);
        r.push_back(l.substr(aspas ? i + 1 : i, f == std::string::npos ? f : f - i - (aspas ? 1 : 0)));
        if (f == std::string::npos) break;
        i = f + 1;
    }
    return r;
}

int32_t tempo(const std::string& s) {  // mm:ss:ff
    int m = 0, sg = 0, q = 0;
    if (std::sscanf(s.c_str(), "%d:%d:%d", &m, &sg, &q) != 3) return -1;
    return (m * 60 + sg) * 75 + q;
}
void msf(int32_t a, uint8_t* d) {
    a = std::max(a, 0);
    d[0] = bcd(a / 4500), d[1] = bcd(a / 75 % 60), d[2] = bcd(a % 75);
}
}  // namespace

void Disco::fechar() {
    faixas_.clear();
    arqs_.clear();
}

int Disco::abrir_arquivo(const std::string& c, std::string& erro) {
    Arq a;
#if defined(_WIN32)
    a.f.reset(_wfopen(caminho_de(c).c_str(), L"rb"));
#else
    a.f.reset(std::fopen(c.c_str(), "rb"));
#endif
    std::error_code ec;
    a.tam = fs::file_size(caminho_de(c), ec);
    if (!a.f || ec) {
        erro = "não consegui abrir " + c;
        return -1;
    }
    arqs_.push_back(std::move(a));
    return (int)arqs_.size() - 1;
}

bool Disco::cue(const std::string& c, std::string& erro) {
    std::vector<uint8_t> d;
    if (!rhemu::ler_arquivo(c, d, erro)) return false;
    const auto pu = caminho_de(c).parent_path().u8string();
    const std::string pasta(pu.begin(), pu.end());
    int arq = -1;
    int32_t base = 0;      // LBA do começo do arquivo atual
    int32_t pausa = 0;     // setores de PREGAP que não existem no arquivo, somados até aqui
    int32_t indice0 = -1;
    uint64_t pos_seg = 0;  // posição no arquivo já contada em bytes
    int32_t set_seg = 0;   // e em setores
    struct Lida { Faixa f; int32_t ini = -1, mus = -1, pre = 0; };
    std::vector<Lida> l;
    std::vector<int32_t> fim_arq;
    size_t primeira = 0;   // primeira faixa do arquivo atual

    auto fechar_arquivo = [&] {  // só no fim do arquivo se sabe onde acaba a última faixa dele
        if (arq < 0 || primeira >= l.size()) return;
        pos_seg = 0, set_seg = 0;
        for (size_t k = primeira; k < l.size(); k++) {
            Lida& x = l[k];
            if (x.mus < 0) x.mus = 0;
            if (x.ini < 0) x.ini = x.mus;
            x.f.arquivo = arq;
            x.f.desloc = pos_seg + (uint64_t)(x.ini - set_seg) * x.f.tam_setor;
            pos_seg = x.f.desloc;
            set_seg = x.ini;
            pausa += x.pre;
            x.f.no_arquivo = base + x.ini + pausa;
            x.f.inicio = x.f.no_arquivo - x.pre;
            x.f.musica = base + x.mus + pausa;
            // tamanho até a próxima faixa do mesmo arquivo, no tamanho de setor desta
            if (k + 1 < l.size()) {
                const int32_t prox = l[k + 1].ini >= 0 ? l[k + 1].ini : l[k + 1].mus;
                x.f.fim = base + prox + pausa;
                pos_seg += (uint64_t)(prox - x.ini) * x.f.tam_setor;
                set_seg = prox;
            } else {
                const uint64_t t = arqs_[(size_t)arq].tam;
                const int32_t n = t > x.f.desloc ? (int32_t)((t - x.f.desloc) / x.f.tam_setor) : 0;
                x.f.fim = base + x.ini + pausa + n;
                base += x.ini + n;
            }
        }
        primeira = l.size();
    };

    std::string t(d.begin(), d.end());
    size_t i = 0;
    while (i < t.size()) {
        const size_t f = std::min(t.find('\n', i), t.size());
        const auto p = palavras(t.substr(i, f - i));
        i = f + 1;
        if (p.empty()) continue;
        const std::string k = leitor::maiusculas(p[0]);
        if (k == "FILE" && p.size() >= 2) {
            fechar_arquivo();
            arq = abrir_arquivo(rhemu::juntar(pasta, p[1]), erro);
            if (arq < 0) return false;
            if (p.size() >= 3 && leitor::maiusculas(p[2]) == "WAVE") {
                erro = "o .cue usa faixas em WAVE; só .bin (BINARY) funciona";
                return false;
            }
        } else if (k == "TRACK" && p.size() >= 3) {
            Lida x;
            x.f.numero = (uint8_t)std::atoi(p[1].c_str());
            const std::string m = leitor::maiusculas(p[2]);
            x.f.audio = m == "AUDIO";
            x.f.tam_setor = m.find("2048") != std::string::npos ? 2048 : m.find("2336") != std::string::npos ? 2336 : 2352;
            l.push_back(x);
            indice0 = -1;
        } else if (k == "INDEX" && p.size() >= 3 && !l.empty()) {
            const int n = std::atoi(p[1].c_str());
            const int32_t v = tempo(p[2]);
            if (v < 0) continue;
            if (n == 0) indice0 = v, l.back().ini = v;
            else if (n == 1) l.back().mus = v;
        } else if (k == "PREGAP" && p.size() >= 2 && !l.empty()) {
            l.back().pre = std::max(0, tempo(p[1]));
        }
    }
    (void)indice0;
    fechar_arquivo();
    for (const Lida& x : l)
        if (x.f.arquivo >= 0) faixas_.push_back(x.f);
    if (faixas_.empty()) {
        erro = "o .cue não tem faixas";
        return false;
    }
    // A primeira faixa começa no LBA 0 (os 2 segundos antes dela não estão na imagem).
    if (!faixas_[0].audio && faixas_[0].inicio > 0 && faixas_[0].inicio == faixas_[0].no_arquivo) faixas_[0].inicio = 0;
    for (size_t k = 0; k + 1 < faixas_.size(); k++) faixas_[k].fim = faixas_[k + 1].inicio;
    return true;
}

bool Disco::abrir(const std::string& caminho, std::string& erro) {
    fechar();
    const auto eu = caminho_de(caminho).extension().u8string();
    const std::string ext = leitor::maiusculas(std::string(eu.begin(), eu.end()));
    if (ext == ".CUE") {
        if (cue(caminho, erro)) return true;
        fechar();
        return false;
    }
    if (ext == ".CHD" || ext == ".PBP") {
        erro = "imagens " + ext + " do PS1 ainda não são lidas; use .cue/.bin ou .iso";
        return false;
    }
    const int a = abrir_arquivo(caminho, erro);
    if (a < 0) return false;
    uint8_t cab[12] = {};
    const bool cru = std::fread(cab, 1, 12, arqs_[0].f.get()) == 12 && !std::memcmp(cab, kSinc, 12);
    Faixa f;
    f.arquivo = a;
    f.tam_setor = cru ? 2352 : 2048;
    f.fim = (int32_t)(arqs_[0].tam / f.tam_setor);
    if (f.fim < 17) {
        erro = "imagem vazia ou pequena demais: " + caminho;
        fechar();
        return false;
    }
    faixas_.push_back(f);
    return true;
}

const Disco::Faixa* Disco::faixa_em(int32_t lba) const {
    for (const Faixa& f : faixas_)
        if (lba >= f.inicio && lba < f.fim) return &f;
    return nullptr;
}

const Disco::Faixa* Disco::faixa(int n) const {
    for (const Faixa& f : faixas_)
        if (f.numero == n) return &f;
    return nullptr;
}

bool Disco::tem_dados() const {
    return std::any_of(faixas_.begin(), faixas_.end(), [](const Faixa& f) { return !f.audio; });
}

void Disco::ler(int32_t lba, uint8_t* d) {
    std::memset(d, 0, 2352);
    const Faixa* f = faixa_em(lba);
    auto cabecalho = [&] {
        std::memcpy(d, kSinc, 12);
        msf(lba + 150, d + 12);
        d[15] = 2;
    };
    if (!f) {  // antes do começo ou depois do fim: setor de dados vazio
        cabecalho();
        return;
    }
    if (lba < f->no_arquivo) {
        if (!f->audio) cabecalho();
        return;
    }
    Arq& a = arqs_[(size_t)f->arquivo];
    const uint64_t p = f->desloc + (uint64_t)(lba - f->no_arquivo) * f->tam_setor;
    if (a.pos != p && !ir_para(a.f.get(), p)) return;
    uint8_t* onde = d + (f->tam_setor == 2352 ? 0 : f->tam_setor == 2336 ? 16 : 24);
    const size_t n = std::fread(onde, 1, f->tam_setor, a.f.get());
    a.pos = n == f->tam_setor ? p + n : ~0ull;
    if (f->tam_setor != 2352) cabecalho();
    if (f->tam_setor == 2048) d[18] = d[22] = 0x08;  // sub-cabeçalho: dados, forma 1
}

void Disco::sub_q(int32_t lba, uint8_t* q) const {
    std::memset(q, 0, 10);
    const Faixa* f = faixa_em(lba);
    msf(lba + 150, q + 7);
    if (!f) {
        if (lba >= fim()) {  // área final
            q[0] = 0x41, q[1] = 0xAA, q[2] = 1;
            msf(lba - fim(), q + 3);
        } else {  // os 2 segundos antes da primeira faixa
            q[0] = 0x41, q[1] = 1;
            msf(-lba, q + 3);
        }
        return;
    }
    q[0] = f->audio ? 0x01 : 0x41;
    q[1] = bcd(f->numero);
    q[2] = lba >= f->musica ? 1 : 0;
    msf(lba >= f->musica ? lba - f->musica : f->musica - lba, q + 3);
}

char Disco::regiao() {
    if (!faixa_em(4) || faixa_em(4)->audio) return 0;
    uint8_t s[2352];
    ler(4, s);
    std::string t;
    for (int k = 24; k < 24 + 128; k++)
        if (s[k] > ' ') t += (char)s[k];  // o texto tem espaços no meio ("Euro pe", "Amer  ica")
    if (t.find("Amer") != std::string::npos) return 'A';
    if (t.find("Euro") != std::string::npos) return 'E';
    if (t.find("SonyComputerEntertainment") != std::string::npos) return 'I';
    return 0;
}

}  // namespace rhemu::ps1
