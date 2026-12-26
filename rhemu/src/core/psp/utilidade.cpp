// RH-Emu — PSP: sceUtility e bibliotecas opcionais (S5). Os dados salvos ficam na pasta do Memory Stick, cifrados como no
// PSP (D-376); os que o RH-Emu gravava abertos até a v0.3 continuam abrindo.
#include "utilidade.hpp"

#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>

#include "cripto.hpp"
#include "io.hpp"
#include "rhemu/util.hpp"

namespace fs = std::filesystem;

namespace rhemu::psp {

void Utilidade::reiniciar() {
    tipo = DlgNada, estado = 0, abortou = precisa_botao = sim_nao = resposta = 0, param = quadros = ant = 0, t_estado = 0;
    texto.clear(), modulos.clear();
    // 1 canal da rede, 2 economia, 3 formato da data, 4 formato da hora, 5 fuso, 6 horário de verão, 7 língua, 8 botão X.
    const int32_t v[16] = {0, 0, 0, 2, 0, -180, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0};
    std::copy(v, v + 16, sis);
}
void Utilidade::arq(Arq& a) { a.vs(tipo, estado, abortou, precisa_botao, sim_nao, resposta, param, quadros, ant, t_estado, texto, modulos, sis, apelido); }

namespace {
enum : uint32_t { UtEstado = 0x80110001, UtParam = 0x80110004, UtOutro = 0x80110005 };

// ------------------------------------------------------------------ PARAM.SFO
struct Sfo {
    std::map<std::string, std::pair<uint16_t, std::vector<uint8_t>>> v;   // nome -> formato e valor
    std::map<std::string, uint32_t> cabe;
    void texto(const std::string& k, const std::string& s, uint32_t max) {
        std::vector<uint8_t> d(s.begin(), s.begin() + (long)std::min<size_t>(s.size(), max - 1));
        d.push_back(0);
        v[k] = {0x0204, d}, cabe[k] = max;
    }
    void num(const std::string& k, uint32_t n) {
        std::vector<uint8_t> d(4);
        std::memcpy(d.data(), &n, 4);
        v[k] = {0x0404, d}, cabe[k] = 4;
    }
    void bruto(const std::string& k, std::vector<uint8_t> d, uint32_t max) { v[k] = {0x0004, std::move(d)}, cabe[k] = max; }
    std::string txt(const std::string& k) const {
        const auto it = v.find(k);
        if (it == v.end()) return {};
        const auto& d = it->second.second;
        return {d.begin(), std::find(d.begin(), d.end(), 0)};
    }
    uint32_t n(const std::string& k) const {
        const auto it = v.find(k);
        uint32_t x = 0;
        if (it != v.end() && it->second.second.size() >= 4) std::memcpy(&x, it->second.second.data(), 4);
        return x;
    }
    bool ler(const std::vector<uint8_t>& d) {
        const auto r32 = [&](size_t i) {
            uint32_t x = 0;
            if (i + 4 <= d.size()) std::memcpy(&x, &d[i], 4);
            return x;
        };
        if (d.size() < 20 || r32(0) != 0x46535000) return false;
        const uint32_t nomes = r32(8), dados = r32(12), n_ = r32(16);
        for (uint32_t i = 0; i < n_ && i < 64; i++) {
            const uint32_t a = r32(20 + 16 * i), tam = r32(24 + 16 * i), max = r32(28 + 16 * i), o = r32(32 + 16 * i);
            const size_t k = nomes + (a & 0xFFFF), q = (size_t)dados + o;
            if (k >= d.size() || q + tam > d.size()) return false;
            const std::string nome(d.begin() + (long)k, std::find(d.begin() + (long)k, d.end(), 0));
            v[nome] = {(uint16_t)(a >> 16), {d.begin() + (long)q, d.begin() + (long)(q + tam)}}, cabe[nome] = max;
        }
        return true;
    }
    // Onde está o valor de k num arquivo já montado (0 = não está).
    static size_t posicao(const std::vector<uint8_t>& d, const std::string& k) {
        const auto r32 = [&](size_t i) { uint32_t x = 0; if (i + 4 <= d.size()) std::memcpy(&x, &d[i], 4); return x; };
        for (uint32_t i = 0; i < r32(16); i++) {
            const size_t n = r32(8) + (r32(20 + 16 * i) & 0xFFFF);
            if (n + k.size() < d.size() && !std::memcmp(&d[n], k.c_str(), k.size() + 1)) return r32(12) + r32(32 + 16 * i);
        }
        return 0;
    }
    std::vector<uint8_t> montar() const {
        std::vector<uint8_t> ind, nomes, dados, r;
        const auto p32 = [](std::vector<uint8_t>& o, uint32_t x) { for (int i = 0; i < 4; i++) o.push_back((uint8_t)(x >> 8 * i)); };
        for (const auto& [k, x] : v) {
            p32(ind, (uint32_t)nomes.size() | (uint32_t)x.first << 16);
            const uint32_t max = (std::max(cabe.at(k), (uint32_t)x.second.size()) + 3) & ~3u;
            p32(ind, (uint32_t)x.second.size()), p32(ind, max), p32(ind, (uint32_t)dados.size());
            nomes.insert(nomes.end(), k.begin(), k.end()), nomes.push_back(0);
            const size_t b = dados.size();
            dados.insert(dados.end(), x.second.begin(), x.second.end());
            dados.resize(b + max);
        }
        while (nomes.size() & 3) nomes.push_back(0);
        const uint32_t ini = 20 + (uint32_t)ind.size();
        p32(r, 0x46535000), p32(r, 0x101), p32(r, ini), p32(r, ini + (uint32_t)nomes.size()), p32(r, (uint32_t)v.size());
        r.insert(r.end(), ind.begin(), ind.end()), r.insert(r.end(), nomes.begin(), nomes.end()), r.insert(r.end(), dados.begin(), dados.end());
        return r;
    }
};

// ------------------------------------------------------------------ dados salvos
struct Dados {
    Psp& p;
    uint32_t e;
    std::string campo(uint32_t o, uint32_t n) const { return p.txt(e + o, n); }
    uint32_t modo() const { return p.r32(e + 48); }
    std::string jogo() const { return campo(60, 13); }
    std::string arquivo() const { return campo(100, 13); }
    std::string raiz() const { return p.io->real(p, Disp::Ms, "/PSP/SAVEDATA", true); }
    fs::path pasta(const std::string& s) const {
        const std::string n = p.io->real(p, Disp::Ms, "/PSP/SAVEDATA/" + jogo() + (s == "<>" ? "" : s), true);
        return fs::path(std::u8string(n.begin(), n.end()));
    }
    // A chave do jogo e o modo da cifra: só os pedidos de 1536 bytes trazem os dois; o SDK 2.07 trocou o modo.
    std::array<uint8_t, 16> chave() const {
        std::array<uint8_t, 16> k{};
        if (p.r32(e) >= 1536)
            if (const uint8_t* q = p.ptr(e + 1500, 16)) std::memcpy(k.data(), q, 16);
        return k;
    }
    int modo_cifra() const {
        if (p.r32(e) < 1536) return 1;
        const uint32_t v = p.r32(e + 1516);
        const bool novo = p.versao_sdk >= 0x02070000;
        return v == 0 ? (novo ? 5 : 3) : v == 2 ? 3 : v == 3 && novo ? 5 : 1;
    }
    bool falta_chave() const {
        const auto k = chave();
        return p.r32(e) >= 1536 && p.r32(e + 1516) != 1 && std::all_of(k.begin(), k.end(), [](uint8_t b) { return !b; });
    }
    // SAVEDATA_FILE_LIST: 99 linhas de 32 bytes, com o nome (13), o resumo do arquivo (16) e 3 de sobra.
    static constexpr size_t kLista = 99 * 32;
    static const uint8_t* linha_da_lista(const Sfo& f, const std::string& nome) {
        const auto it = f.v.find("SAVEDATA_FILE_LIST");
        if (it == f.v.end()) return nullptr;
        const auto& d = it->second.second;
        for (size_t i = 0; i + 32 <= d.size(); i += 32)
            if (d[i] && !std::strncmp(reinterpret_cast<const char*>(&d[i]), nome.c_str(), 13)) return &d[i];
        return nullptr;
    }
    static int modo_gravado(const Sfo& f) {
        const auto it = f.v.find("SAVEDATA_PARAMS");
        const uint8_t b = it == f.v.end() || it->second.second.empty() ? 0 : it->second.second[0];
        return !b ? 0 : b & 0x40 ? 5 : b & 0x20 ? 3 : 1;
    }
    static bool ler(const fs::path& c, std::vector<uint8_t>& d) {
        std::ifstream f(c, std::ios::binary);
        if (!f) return false;
        d.assign(std::istreambuf_iterator<char>(f), {});
        return true;
    }
    static bool gravar(const fs::path& c, const uint8_t* d, size_t n) {
        std::ofstream f(c, std::ios::binary | std::ios::trunc);
        if (n) f.write(reinterpret_cast<const char*>(d), (std::streamsize)n);
        return f.good();
    }
    // Os nomes da lista do jogo que existem (ou não) no cartão.
    std::vector<std::string> lista() const {
        std::vector<std::string> r;
        const uint32_t l = p.r32(e + 96);
        for (uint32_t i = 0; l && i < 256; i++) {
            const std::string s = p.txt(l + 20 * i, 20);
            if (s.empty()) break;
            r.push_back(s);
        }
        return r;
    }
    bool existe(const std::string& s) const {
        std::error_code ec;
        return fs::is_directory(pasta(s), ec);
    }
    void escreve_nome(const std::string& s) const { p.w_txt(e + 76, s == "<>" ? "" : s, 20); }
    void anexo(const fs::path& d, const char* nome, uint32_t o, bool grava) const {
        const uint32_t buf = p.r32(e + o), max = p.r32(e + o + 4), n = p.r32(e + o + 8);
        if (!buf) return;
        if (grava) {
            if (const uint8_t* b = n ? p.ptr(buf, n) : nullptr) gravar(d / nome, b, n);
            return;
        }
        std::vector<uint8_t> x;
        if (!ler(d / nome, x)) return;
        const uint32_t k = std::min(max, (uint32_t)x.size());
        if (uint8_t* b = k ? p.ptr(buf, k) : nullptr) std::memcpy(b, x.data(), k), p.mudou(buf, k);
        p.w32(e + o + 8, k);
    }
    uint32_t salvar(const std::string& s, bool so_dados, bool cifra = true) const {
        if (cifra && (p.r32(e) >= 1536 && p.r32(e + 1516) > 3)) return so_dados ? 0x80110328 : 0x80110388;
        if (cifra && falta_chave()) return so_dados ? 0x80110328 : 0x80110388;
        const fs::path d = pasta(s);
        std::error_code ec;
        Bloco16 resumo{};
        if (so_dados && !fs::is_directory(d, ec)) return 0x80110327;
        fs::create_directories(d, ec);
        const uint32_t buf = p.r32(e + 116), n = std::min(p.r32(e + 124), p.r32(e + 120));
        if (!arquivo().empty() && buf) {
            const uint8_t* b = n ? p.ptr(buf, n) : nullptr;
            if (n && !b) return so_dados ? 0x80110328 : 0x80110388;
            std::vector<uint8_t> c;
            if (cifra) c = cifrar_save(modo_cifra(), {b, n}, modo_cifra() > 1 ? chave().data() : nullptr, p.hora_base + p.us(), resumo);
            if (!gravar(d / arquivo(), cifra ? c.data() : b, cifra ? c.size() : n)) return so_dados ? 0x80110325 : 0x80110385;
        }
        Sfo x;
        std::vector<uint8_t> velho;
        if (ler(d / "PARAM.SFO", velho)) x.ler(velho);
        if (!so_dados || velho.empty()) {
            x.texto("TITLE", campo(128, 128), 128), x.texto("SAVEDATA_TITLE", campo(256, 128), 128), x.texto("SAVEDATA_DETAIL", campo(384, 1024), 1024);
            x.num("PARENTAL_LEVEL", p.r8(e + 1408)), x.texto("CATEGORY", "MS", 4), x.texto("SAVEDATA_DIRECTORY", jogo() + (s == "<>" ? "" : s), 64);
        }
        const bool era_cifrado = modo_gravado(x) != 0;
        auto& lf = x.v["SAVEDATA_FILE_LIST"];
        lf.first = 0x0004, lf.second.resize(kLista), x.cabe["SAVEDATA_FILE_LIST"] = (uint32_t)kLista;
        if (!arquivo().empty() && buf) {  // a linha deste arquivo: o resumo quando vai cifrado; sem cifra, sai da lista
            uint8_t* l = const_cast<uint8_t*>(linha_da_lista(x, arquivo()));
            for (size_t i = 0; !l && cifra && i < kLista; i += 32)
                if (!lf.second[i]) l = &lf.second[i];
            if (l && cifra) std::memset(l, 0, 32), std::memcpy(l, arquivo().data(), arquivo().size()), std::copy(resumo.begin(), resumo.end(), l + 13);
        }
        x.bruto("SAVEDATA_PARAMS", std::vector<uint8_t>(128), 128);
        auto sfo = x.montar();
        if (cifra || era_cifrado)
            if (const size_t q = Sfo::posicao(sfo, "SAVEDATA_PARAMS")) assinar_sfo(sfo, q, modo_cifra());
        gravar(d / "PARAM.SFO", sfo.data(), sfo.size());
        if (!so_dados) anexo(d, "ICON0.PNG", 1412, true), anexo(d, "ICON1.PMF", 1428, true), anexo(d, "PIC1.PNG", 1444, true), anexo(d, "SND0.AT3", 1460, true);
        return 0;
    }
    uint32_t carregar(const std::string& s, bool so_dados, bool cifra = true) const {
        const uint32_t base = so_dados ? 0x80110320 : 0x80110300;
        if (cifra && ((p.r32(e) >= 1536 && p.r32(e + 1516) > 3) || falta_chave())) return base + 8;
        const fs::path d = pasta(s);
        std::error_code ec;
        if (!fs::is_directory(d, ec)) return base + 7;
        if (!fs::exists(d / "PARAM.SFO", ec)) return base + 6;  // save com defeito
        std::vector<uint8_t> x;
        if (!arquivo().empty()) {
            if (!ler(d / arquivo(), x)) return base + 9;
            if (cifra && !abrir_cifra(d, x)) return base + 6;
            const uint32_t buf = p.r32(e + 116), max = p.r32(e + 120);
            if (x.size() > max) return base + 6;
            if (uint8_t* b = buf && !x.empty() ? p.ptr(buf, (uint32_t)x.size()) : nullptr) std::memcpy(b, x.data(), x.size()), p.mudou(buf, (uint32_t)x.size());
            p.w32(e + 124, (uint32_t)x.size());
        }
        Sfo f;
        if (ler(d / "PARAM.SFO", x) && f.ler(x)) {
            p.w_txt(e + 128, f.txt("TITLE"), 128), p.w_txt(e + 256, f.txt("SAVEDATA_TITLE"), 128), p.w_txt(e + 384, f.txt("SAVEDATA_DETAIL"), 1024);
            p.w8(e + 1408, (uint8_t)f.n("PARENTAL_LEVEL"));
        }
        if (!so_dados) anexo(d, "ICON0.PNG", 1412, false), anexo(d, "ICON1.PMF", 1428, false), anexo(d, "PIC1.PNG", 1444, false), anexo(d, "SND0.AT3", 1460, false);
        p.w32(e + 52, 1021);
        return 0;
    }
    // Como no PSP (pspautotests, utility/savedata/secureversion): vale o modo do pedido, e um arquivo que não bate com o
    // resumo do PARAM.SFO é um save com defeito. SAVEDATA_PARAMS zerado = gravado aberto (RH-Emu até a v0.3, PPSSPP).
    bool abrir_cifra(const fs::path& d, std::vector<uint8_t>& x) const {
        Sfo f;
        std::vector<uint8_t> t, fora;
        if (!ler(d / "PARAM.SFO", t) || !f.ler(t) || !modo_gravado(f)) return true;
        const int m = modo_cifra();
        const uint8_t* l = linha_da_lista(f, arquivo());
        if (!l) return true;  // gravado pelos pedidos sem cifra (MAKEDATA e WRITEDATA)
        const auto k = chave();
        if (!decifrar_save(m, x, m > 1 ? k.data() : nullptr, l + 13, fora)) {
            anotar("PSP: o save %s/%s não bate com o resumo do PARAM.SFO (outra chave, ou arquivo com defeito).", jogo().c_str(), arquivo().c_str());
            return false;
        }
        x = std::move(fora);
        return true;
    }
    uint32_t apagar(const std::string& s, uint32_t erro) const {
        std::error_code ec;
        const fs::path d = pasta(s);
        if (jogo().empty() || !fs::is_directory(d, ec)) return erro;
        fs::remove_all(d, ec);
        return ec ? 0x80110345 : 0;
    }
    void hora(uint32_t o, const fs::path& c) const {
        std::error_code ec;
        const auto t = fs::last_write_time(c, ec);
        const std::time_t q = ec ? 0 : std::time(nullptr) + std::chrono::duration_cast<std::chrono::seconds>(t - fs::file_time_type::clock::now()).count();
        std::tm m{};
        if (const std::tm* g = std::gmtime(&q)) m = *g;
        const int v[6] = {m.tm_year + 1900, m.tm_mon + 1, m.tm_mday, m.tm_hour, m.tm_min, m.tm_sec};
        for (uint32_t k = 0; k < 3; k++) {
            for (uint32_t i = 0; i < 6; i++) p.w16(o + 16 * k + 2 * i, (uint16_t)v[i]);
            p.w32(o + 16 * k + 12, 0);
        }
    }
    static std::string kb(uint64_t n) {
        char b[24];
        if (n < 1024) std::snprintf(b, sizeof b, "%u KB", (unsigned)n);
        else if (n < 1024 * 1024) std::snprintf(b, sizeof b, "%u MB", (unsigned)(n >> 10));
        else std::snprintf(b, sizeof b, "%u.%u GB", (unsigned)(n >> 20), (unsigned)((n >> 10 & 1023) * 10 >> 10));
        return b;
    }
    uint64_t usado(const fs::path& d) const {
        uint64_t n = 32;
        std::error_code ec;
        for (fs::directory_iterator it(d, ec), fim; !ec && it != fim; it.increment(ec)) n += (it->file_size(ec) + 32767) / 32768 * 32;
        return n;
    }
    uint32_t tamanhos(bool detalhado) const {
        if (const uint32_t f = p.r32(e + 1488)) p.w32(f, 32768), p.w32(f + 4, 131072), p.w32(f + 8, 4194304), p.w_txt(f + 12, kb(4194304), 8);
        uint32_t r = 0;
        const auto info = [&](uint32_t o, uint64_t n) {
            p.w32(o, (uint32_t)(n / 32)), p.w32(o + 4, (uint32_t)n), p.w_txt(o + 8, kb(n), 8), p.w32(o + 16, (uint32_t)n), p.w_txt(o + 20, kb(n), 8);
        };
        if (const uint32_t m = p.r32(e + 1492)) {
            const std::string g = p.txt(m, 13), s = p.txt(m + 16, 20);
            const std::string c = p.io->real(p, Disp::Ms, "/PSP/SAVEDATA/" + g + (s == "<>" ? "" : s), false);
            const fs::path d(std::u8string(c.begin(), c.end()));
            std::error_code ec;
            if (fs::is_directory(d, ec)) info(m + 36, usado(d));
            else r = 0x801103C7;
        }
        if (const uint32_t u = p.r32(e + 1496)) {
            uint64_t n = 32 + (p.r32(e + 124) + 32767) / 32768 * 32 + 32;
            for (uint32_t o : {1412u, 1428u, 1444u, 1460u}) n += (p.r32(e + o + 8) + 32767) / 32768 * 32;
            info(u, n);
        }
        (void)detalhado;
        return r;
    }
    uint32_t listar_ids() const {
        const uint32_t l = p.r32(e + 1524);
        if (!l) return 0;
        const uint32_t max = p.r32(l), out = p.r32(l + 8);
        std::vector<std::string> v;
        const std::string pre = leitor::maiusculas(jogo()), filtro = campo(76, 20), r = raiz();
        std::error_code ec;
        for (fs::directory_iterator it(fs::path(std::u8string(r.begin(), r.end())), ec), fim; !ec && it != fim; it.increment(ec)) {
            const auto u = it->path().filename().u8string();
            const std::string n(u.begin(), u.end()), m = leitor::maiusculas(n);
            if (!it->is_directory(ec) || m.rfind(pre, 0)) continue;
            const std::string resto = n.substr(pre.size());
            if (!filtro.empty() && filtro != "<>" && resto.rfind(filtro, 0)) continue;
            v.push_back(resto);
        }
        std::sort(v.begin(), v.end());
        uint32_t k = 0;
        for (const auto& s : v) {
            if (k >= max) break;
            const uint32_t o = out + 72 * k++;
            p.w32(o, 0x11FF), hora(o + 4, pasta(s)), p.w_txt(o + 52, s, 20);
        }
        p.w32(l + 4, k);
        return 0;
    }
    uint32_t listar_arquivos() const {
        const uint32_t l = p.r32(e + 1528);
        const fs::path d = pasta(campo(76, 20));
        std::error_code ec;
        if (!fs::is_directory(d, ec)) return 0x80110327;
        if (!fs::exists(d / "PARAM.SFO", ec)) return 0x80110326;
        if (!l) return 0;
        uint32_t n[3] = {};
        const uint32_t max[3] = {p.r32(l), p.r32(l + 4), p.r32(l + 8)}, out[3] = {p.r32(l + 24), p.r32(l + 28), p.r32(l + 32)};
        std::vector<fs::path> v;
        for (fs::directory_iterator it(d, ec), fim; !ec && it != fim; it.increment(ec)) v.push_back(it->path());
        std::sort(v.begin(), v.end());
        Sfo f;
        if (std::vector<uint8_t> t; ler(d / "PARAM.SFO", t)) f.ler(t);
        for (const auto& c : v) {
            const auto u = c.filename().u8string();
            const std::string s(u.begin(), u.end());
            const int q = s == "PARAM.SFO" || s == "ICON0.PNG" || s == "ICON1.PMF" || s == "PIC1.PNG" || s == "SND0.AT3" ? 2 : linha_da_lista(f, s) ? 0 : 1;
            const uint64_t cifra = q == 0 && modo_gravado(f) ? 16 : 0;
            if (!out[q] || n[q] >= max[q]) continue;
            const uint32_t o = out[q] + 80 * n[q]++;
            p.w32(o, 0x21FF), p.w64(o + 8, std::max(fs::file_size(c, ec), cifra) - cifra), hora(o + 16, c), p.w_txt(o + 64, s, 16);
        }
        for (uint32_t i = 0; i < 3; i++) p.w32(l + 12 + 4 * i, n[i]);
        p.w32(e + 52, 1021);
        return 0;
    }
    uint32_t tamanho_pedido() const {
        const uint32_t s = p.r32(e + 1532);
        if (!s) return 0;
        uint64_t n = 32;
        for (int k = 0; k < 2; k++) {
            const uint32_t q = p.r32(s + 4 * (uint32_t)k), v = p.r32(s + 8 + 4 * (uint32_t)k);
            for (uint32_t i = 0; v && i < std::min(q, 256u); i++) n += (p.ler<uint64_t>(v + 24 * i) + 32767) / 32768 * 32;
        }
        p.w32(s + 16, 32768), p.w32(s + 20, 131072), p.w32(s + 24, 4194304), p.w_txt(s + 28, kb(4194304), 8);
        p.w32(s + 36, 0), p.w_txt(s + 40, kb(0), 8), p.w32(s + 48, 0), p.w_txt(s + 52, kb(0), 8);
        std::error_code ec;
        return fs::is_directory(pasta(campo(76, 20)), ec) ? 0 : 0x801103C7;
    }
    // Sem tela de escolha: carregar pega o mais novo da lista do jogo; salvar usa o primeiro livre, ou o mais antigo.
    std::string escolher(bool carregar_) const {
        const std::string atual = campo(76, 20);
        const auto l = lista();
        if (l.empty() || (carregar_ && existe(atual) && std::find(l.begin(), l.end(), atual) == l.end())) return atual;
        std::string r = l[0];
        fs::file_time_type t{};
        bool tem = false;
        for (const auto& s : l) {
            std::error_code ec;
            const auto q = existe(s) ? fs::last_write_time(pasta(s), ec) : fs::file_time_type{};
            if (!existe(s)) {
                if (!carregar_) return s;
                continue;
            }
            if (!tem || (carregar_ ? q > t : q < t)) r = s, t = q, tem = true;
        }
        return r;
    }
    uint32_t fazer() const {
        const uint32_t m = modo();
        const std::string s = campo(76, 20);
        switch (m) {
            case 0: case 2: return carregar(s, false);
            case 1: case 3: return salvar(s, false);
            case 4: { const auto q = escolher(true); escreve_nome(q); return carregar(q, false); }
            case 5: { const auto q = escolher(false); escreve_nome(q); return salvar(q, false); }
            case 6: case 7: return 1;               // apagar por lista precisa da tela: cancelado
            case 8: return tamanhos(false);
            case 9: case 10: return apagar(s, 0x80110347);
            case 11: return listar_ids();
            case 12: return listar_arquivos();
            case 13: case 14: return salvar(s, false, m == 13);
            case 15: case 16: return carregar(s, true, m == 15);
            case 17: case 18: return salvar(s, true, m == 17);
            case 19: case 20: case 21: {
                std::error_code ec;
                if (!fs::is_directory(pasta(s), ec)) return 0x80110327;
                if (arquivo().empty()) return m == 21 ? 0 : 0x80110329;
                return fs::remove(pasta(s) / arquivo(), ec) || m == 21 ? 0 : 0x80110329;
            }
            case 22: return tamanho_pedido();
        }
        return 0x80110388;
    }
};

// ------------------------------------------------------------------ diálogos
void mudar(Psp& p, uint8_t e) { p.util->estado = e, p.util->t_estado = p.t; }
// Inicio e fim levam um pouco de tempo; a mudança aparece na próxima consulta depois dele.
void andar(Psp& p) {
    Utilidade& u = *p.util;
    const uint64_t d = p.t - u.t_estado;
    if (u.estado == 1 && d > 222u * 1000) mudar(p, 2);
    if (u.estado == 4 && d > 222u * 1000) mudar(p, 0), u.tipo = DlgNada, u.texto.clear();
}
template <uint8_t T> void iniciar(Psp& p) {
    Utilidade& u = *p.util;
    andar(p);
    if (u.estado) return p.ret(UtEstado);
    const uint32_t e = p.a(0);
    if (!p.valido4(e, 48)) return p.ret(UtParam);
    u.tipo = T, u.param = e, u.quadros = 0, u.abortou = 0, u.resposta = 0, u.precisa_botao = 0, u.sim_nao = 0, u.texto.clear(), u.ant = ~0u;
    if (T == DlgMensagem) {
        const uint32_t n = p.r32(e);
        if (n != 572 && n != 580 && n != 708) return u.tipo = DlgNada, p.ret(UtParam);
        const uint32_t op = n >= 580 ? p.r32(e + 572) : 0;
        u.sim_nao = op >> 4 & 1, u.precisa_botao = !(op & 0x80);
        if (p.r32(e + 52) == 0) {
            char b[64];
            std::snprintf(b, sizeof b, "Erro do jogo: %08X", (unsigned)p.r32(e + 56));
            u.texto = b;
        } else {
            u.texto = p.txt(e + 60, 512);
        }
        if (u.texto.empty()) u.texto = " ";
        // 1 = o cursor começa no Não.
        u.resposta = op >> 8 & 1;
    }
    if (T == DlgDados && p.r32(e) < 1480) return u.tipo = DlgNada, p.ret(UtParam);
    mudar(p, 1);
    p.ret(0);
}
template <uint8_t T> void estado(Psp& p) {
    Utilidade& u = *p.util;
    p.gastar(200);
    if (u.tipo != T) return p.ret(u.tipo == DlgNada ? 0 : (uint32_t)UtOutro);
    p.ret(u.estado);
    const uint8_t antes = u.estado;
    andar(p);
    if (antes == 2 && T == DlgDados && ++u.quadros > 600) mudar(p, 3);
}
template <uint8_t T> void fechar(Psp& p) {
    Utilidade& u = *p.util;
    if (u.tipo != T) return p.ret(u.tipo == DlgNada ? (uint32_t)UtEstado : (uint32_t)UtOutro);
    if (u.estado != 3) return p.ret(UtEstado);
    mudar(p, 4), u.texto.clear();
    p.ret(0);
}
template <uint8_t T> void passo(Psp& p) {
    Utilidade& u = *p.util;
    if (u.tipo != T) return p.ret(u.tipo == DlgNada ? (uint32_t)UtEstado : (uint32_t)UtOutro);
    andar(p);
    if (u.estado != 2) return p.ret(UtEstado);
    p.ret(0);
    p.gastar(3000);
    const uint32_t e = u.param, bt = p.botoes, novo = bt & ~u.ant;
    u.ant = bt, u.quadros++;
    const auto fim = [&](uint32_t r) { p.w32(e + 28, r), mudar(p, 3), u.texto.clear(); };
    if (u.abortou) {
        if (T == DlgMensagem) p.w32(e + 576, 0);
        return fim(1);
    }
    if constexpr (T == DlgDados) return fim(Dados{p, e}.fazer());
    if constexpr (T == DlgMensagem) {
        if (u.sim_nao && (novo & (0x80 | 0x20))) u.resposta ^= 1;
        const bool x = novo & 0x4000, o = novo & 0x2000;
        if (!x && !o) return;
        if (p.r32(e) >= 580) p.w32(e + 576, o ? 3 : u.sim_nao && u.resposta ? 2 : 1);
        p.w32(e + 48, 0);
        return fim(0);
    }
    if constexpr (T == DlgTeclado) {
        // Sem teclado na tela: devolve o texto que o jogo já tinha, ou o apelido.
        const uint32_t n = p.r32(e + 48), c = p.r32(e + 52);
        for (uint32_t i = 0; i < std::min(n, 16u); i++) {
            const uint32_t q = c + 52 * i, ini = p.r32(q + 32), max = std::min(p.r32(q + 36), 1024u), out = p.r32(q + 40);
            const uint32_t lim = p.r32(q + 48) ? std::min(p.r32(q + 48) + 1, max) : max;
            uint32_t k = 0;
            for (; ini && k + 1 < lim && p.r16(ini + 2 * k); k++) p.w16(out + 2 * k, p.r16(ini + 2 * k));
            if (!k)
                for (; k + 1 < lim && k < u.apelido.size(); k++) p.w16(out + 2 * k, (uint8_t)u.apelido[k]);
            if (max) p.w16(out + 2 * k, 0);
            p.w32(q + 44, 2);
        }
        return fim(0);
    }
    fim(T == DlgRede ? 1 : 1);
}
template <uint32_t v> void fixo(Psp& p) { p.ret(v); }
void nada(Psp& p) { p.ret(0); }

bool modulo_ok(uint32_t m) {
    return (m >= 0x100 && m <= 0x108) || m == 0x200 || m == 0x201 || (m >= 0x202 && m <= 0x203) || (m >= 0x300 && m <= 0x308) ||
           (m >= 0x400 && m <= 0x402) || m == 0x500 || m == 0x600 || m == 0x601;
}
void carregar_mod(Psp& p, uint32_t m) {
    auto& v = p.util->modulos;
    if (!modulo_ok(m)) return p.ret(0x80111101);
    if (std::find(v.begin(), v.end(), m) != v.end()) return p.ret(0x80111102);
    v.push_back(m);
    p.ret(0);
    if (p.despacho && p.intr && !p.em_intr) p.esperar_ate(EspOcupada, 0, p.t + 222 * 800, false);
}
void soltar_mod(Psp& p, uint32_t m) {
    auto& v = p.util->modulos;
    if (!modulo_ok(m)) return p.ret(0x80111101);
    const auto it = std::find(v.begin(), v.end(), m);
    if (it == v.end()) return p.ret(0x80111103);
    v.erase(it);
    p.ret(0);
}
const Funcao kUtil[] = {
    {"sceUtilitySavedataInitStart", iniciar<DlgDados>}, {"sceUtilitySavedataGetStatus", estado<DlgDados>},
    {"sceUtilitySavedataUpdate", passo<DlgDados>}, {"sceUtilitySavedataShutdownStart", fechar<DlgDados>},
    {"sceUtilityMsgDialogInitStart", iniciar<DlgMensagem>}, {"sceUtilityMsgDialogGetStatus", estado<DlgMensagem>},
    {"sceUtilityMsgDialogUpdate", passo<DlgMensagem>}, {"sceUtilityMsgDialogShutdownStart", fechar<DlgMensagem>},
    {"sceUtilityMsgDialogAbort", [](Psp& p) {
        Utilidade& u = *p.util;
        if (u.tipo != DlgMensagem) return p.ret(u.tipo == DlgNada && !u.t_estado ? (uint32_t)UtOutro : (uint32_t)UtEstado);
        if (u.estado != 2) return p.ret(UtEstado);
        u.abortou = 1, p.ret(0);
    }},
    {"sceUtilityOskInitStart", iniciar<DlgTeclado>}, {"sceUtilityOskGetStatus", estado<DlgTeclado>},
    {"sceUtilityOskUpdate", passo<DlgTeclado>}, {"sceUtilityOskShutdownStart", fechar<DlgTeclado>},
    {"sceUtilityNetconfInitStart", iniciar<DlgRede>}, {"sceUtilityNetconfGetStatus", estado<DlgRede>},
    {"sceUtilityNetconfUpdate", passo<DlgRede>}, {"sceUtilityNetconfShutdownStart", fechar<DlgRede>},
    {"sceUtilityGameSharingInitStart", iniciar<DlgOutro>}, {"sceUtilityGameSharingGetStatus", estado<DlgOutro>},
    {"sceUtilityGameSharingUpdate", passo<DlgOutro>}, {"sceUtilityGameSharingShutdownStart", fechar<DlgOutro>},
    {"sceUtilityHtmlViewerInitStart", iniciar<DlgOutro>}, {"sceUtilityHtmlViewerGetStatus", estado<DlgOutro>},
    {"sceUtilityHtmlViewerUpdate", passo<DlgOutro>}, {"sceUtilityHtmlViewerShutdownStart", fechar<DlgOutro>},
    {"sceUtilityScreenshotInitStart", iniciar<DlgOutro>}, {"sceUtilityScreenshotGetStatus", estado<DlgOutro>},
    {"sceUtilityScreenshotUpdate", passo<DlgOutro>}, {"sceUtilityScreenshotShutdownStart", fechar<DlgOutro>},
    {"sceUtilityScreenshotContStart", nada},
    {"sceUtilityGamedataInstallInitStart", iniciar<DlgOutro>}, {"sceUtilityGamedataInstallGetStatus", estado<DlgOutro>},
    {"sceUtilityGamedataInstallUpdate", passo<DlgOutro>}, {"sceUtilityGamedataInstallShutdownStart", fechar<DlgOutro>},
    {"sceUtilityGamedataInstallAbort", nada},
    {"sceUtilityLoadModule", [](Psp& p) { carregar_mod(p, p.a(0)); }},
    {"sceUtilityUnloadModule", [](Psp& p) { soltar_mod(p, p.a(0)); }},
    {"sceUtilityLoadAvModule", nada}, {"sceUtilityUnloadAvModule", nada},
    {"sceUtilityLoadNetModule", nada}, {"sceUtilityUnloadNetModule", nada},
    {"sceUtilityLoadUsbModule", nada}, {"sceUtilityUnloadUsbModule", nada},
    {"sceUtilityCheckNetParam", fixo<0x80110601>}, {"sceUtilityGetNetParam", fixo<0x80110601>}, {"sceUtilityGetNetParamLatestID", fixo<0x80110601>},
    {"sceUtilityCreateNetParam", fixo<0x80110601>}, {"sceUtilityDeleteNetParam", fixo<0x80110601>}, {"sceUtilitySetNetParam", fixo<0x80110601>},
    {"sceUtilityCopyNetParam", fixo<0x80110601>},
    {"sceUtilityGetSystemParamInt", [](Psp& p) {
        const uint32_t k = p.a(0);
        if (k < 2 || k > 10 || k == 0) return p.ret(0x80110103);
        p.w32(p.a(1), (uint32_t)p.util->sis[k == 8 ? 7 : k == 9 ? 8 : k == 10 ? 9 : k == 6 ? 5 : k == 7 ? 6 : k - 1]);
        p.ret(0);
    }},
    {"sceUtilitySetSystemParamInt", [](Psp& p) {
        if (p.a(0) != 2 && p.a(0) != 3) return p.ret(0x80110103);
        p.util->sis[p.a(0) - 1] = p.s(1), p.ret(0);
    }},
    {"sceUtilityGetSystemParamString", [](Psp& p) {
        if (p.a(0) != 1) return p.ret(0x80110103);
        if (p.a(2) < p.util->apelido.size() + 1) return p.ret(0x80110102);
        p.w_txt(p.a(1), p.util->apelido, (uint32_t)p.util->apelido.size() + 1), p.ret(0);
    }},
    {"sceUtilitySetSystemParamString", [](Psp& p) {
        if (p.a(0) != 1) return p.ret(0x80110103);
        p.util->apelido = p.txt(p.a(1), 127), p.ret(0);
    }},
};

// ------------------------------------------------------------------ fontes, JPEG e USB: respondem que não há nada
const Funcao kFonte[] = {
    {"sceFontNewLib", [](Psp& p) { p.w32(p.a(1), 0), p.ret(1); }}, {"sceFontDoneLib", nada}, {"sceFontGetNumFontList", [](Psp& p) { p.w32(p.a(1), 0), p.ret(0); }},
    {"sceFontFindOptimumFont", [](Psp& p) { p.w32(p.a(2), 0), p.ret(~0u); }}, {"sceFontFindFont", [](Psp& p) { p.w32(p.a(2), 0), p.ret(~0u); }},
    {"sceFontOpen", [](Psp& p) { p.w32(p.a(3), 0x80460002), p.ret(0); }}, {"sceFontOpenUserFile", [](Psp& p) { p.w32(p.a(3), 0x80460002), p.ret(0); }},
    {"sceFontOpenUserMemory", [](Psp& p) { p.w32(p.a(3), 0x80460002), p.ret(0); }}, {"sceFontClose", nada}, {"sceFontSetResolution", nada},
};
const Funcao kJpeg[] = {
    {"sceJpegInitMJpeg", nada}, {"sceJpegFinishMJpeg", nada}, {"sceJpegCreateMJpeg", nada}, {"sceJpegDeleteMJpeg", nada},
    {"sceJpegDecodeMJpeg", fixo<0x80650022>}, {"sceJpegDecodeMJpegYCbCr", fixo<0x80650022>}, {"sceJpegGetOutputInfo", fixo<0x80650022>},
};
const Funcao kUsb[] = {
    {"sceUsbStart", nada}, {"sceUsbStop", nada}, {"sceUsbActivate", nada}, {"sceUsbDeactivate", nada}, {"sceUsbGetState", fixo<0x81>},
};
}  // namespace

void registrar_utilidade(Psp& p) {
    PSP_FUNCS(p, "sceUtility", kUtil);
    PSP_FUNCS(p, "sceLibFont", kFonte);
    PSP_FUNCS(p, "sceJpeg", kJpeg);
    PSP_FUNCS(p, "sceUsb", kUsb);
}

}  // namespace rhemu::psp
