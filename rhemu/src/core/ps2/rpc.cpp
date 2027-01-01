// RH-Emu — serviços do IOP em HLE (S6): arquivos, módulos, memória, disco, controle e cartão de memória. Números e
// estruturas dos pedidos: cabeçalhos e bibliotecas do ps2sdk (só consulta).
#include <algorithm>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <utility>

#include "ps2.hpp"

namespace rhemu::ps2 {
namespace {
constexpr uint64_t kSetor = 90000, kBusca = 3000000;   // ciclos do EE: ~6,7 MB/s e 10 ms para mudar de lugar
constexpr uint64_t kPausa = 600000;                    // 2 ms: o trabalho dos módulos do IOP que respondem depois
constexpr uint32_t kEe = kRam - 1;
void resp(Rpc& r, std::initializer_list<uint32_t> v) {
    r.dados.assign(v.size() * 4, 0);
    size_t o = 0;
    for (const uint32_t x : v) std::memcpy(&r.dados[o], &x, 4), o += 4;
}
void por(Rpc& r, uint32_t w, uint32_t v) {
    if (r.dados.size() < 4 * w + 4) r.dados.resize(4 * w + 4);
    std::memcpy(&r.dados[4 * w], &v, 4);
}
uint8_t bcd(int v) { return (uint8_t)(v / 10 << 4 | v % 10); }
std::tm hora() {
    const std::time_t t = std::time(nullptr);
    std::tm h{};
#ifdef _WIN32
    localtime_s(&h, &t);
#else
    localtime_r(&t, &h);
#endif
    return h;
}
std::vector<std::string> partir(const std::string& s) {   // argumentos separados por zeros
    std::vector<std::string> v;
    for (size_t i = 0; i < s.size();) {
        const size_t f = s.find('\0', i);
        v.push_back(s.substr(i, f - i));
        if (f == std::string::npos) break;
        i = f + 1;
    }
    return v;
}
}  // namespace

void Ps2::servidores() {
    // ---- arquivos
    iop.servidor(0x80000001, [this](Rpc& r) {
        if (r.fno == 0xFF) {   // a biblioteca do EE escolhe o protocolo pela versão do módulo que está no IOP
            char v[16];
            std::snprintf(v, sizeof v, "%d....", iop_versao_);
            fio_volta_[0] = r.w(0) & kEe, fio_volta_[1] = r.w(4) & kEe;
            r.dados.assign(v, v + 8);
            return true;
        }
        if (iop_versao_ >= 2200) { arquivos_novos(r); return true; }
        if (iop_versao_ >= 2100 && r.fno < 5 && r.fno != 3) {   // resposta direta, mas sem os ponteiros a mais das leituras
            if (r.fno == 0) resp(r, {(uint32_t)arq.abrir(r.texto(8), (int)r.w(0))});
            else if (r.fno == 1) resp(r, {(uint32_t)arq.fechar((int)r.w(0))});
            else if (r.fno == 4) resp(r, {(uint32_t)arq.andar((int)r.w(0), (int)r.w(4), (int)r.w(8))});
            else {
                const uint32_t para = r.w(4) & kEe;
                const int v = arq.ler((int)r.w(0), ram_ + para, std::min(r.w(8), kRam - para));
                if (v > 0) mudou(para, (uint32_t)v);
                resp(r, {(uint32_t)v});
            }
            return true;
        }
        switch (r.fno) {
            case 0: resp(r, {(uint32_t)arq.abrir(r.texto(4), (int)r.w(0))}); return true;
            case 1: resp(r, {(uint32_t)arq.fechar((int)r.w(0))}); return true;
            case 2: {
                const uint32_t para = r.w(4) & kEe, n = std::min(r.w(8), kRam - para), extra = r.w(12) & kEe;
                const int v = arq.ler((int)r.w(0), ram_ + para, n);
                if (v > 0) mudou(para, (uint32_t)v);
                if (extra) w32(extra, 0), w32(extra + 4, 0);
                resp(r, {(uint32_t)v});
                return true;
            }
            case 3: {
                const uint32_t de = r.w(4) & kEe;
                resp(r, {(uint32_t)arq.escrever((int)r.w(0), ram_ + de, std::min(r.w(8), kRam - de))});
                return true;
            }
            case 4: resp(r, {(uint32_t)arq.andar((int)r.w(0), (int)r.w(4), (int)r.w(8))}); return true;
            case 12: {   // GETSTAT {ponteiro, nome}
                const int f = arq.abrir(r.texto(4), 1);
                if (f >= 0) {
                    const uint32_t e = r.w(0) & kEe;
                    for (uint32_t k = 0; k < 16; k++) w32(e + 4 * k, k == 0 ? 0x21FF : k == 2 ? (uint32_t)arq.tamanho(f) : 0);
                    arq.fechar(f);
                }
                resp(r, {f >= 0 ? 0u : (uint32_t)f});
                return true;
            }
            case 6: case 7: case 8: case 14: case 15: case 16: resp(r, {0}); return true;
            case 5: case 9: case 10: case 11: resp(r, {(uint32_t)-19}); return true;
            default: falta("fileio " + std::to_string(r.fno)), resp(r, {(uint32_t)-5}); return true;
        }
    });
    // ---- módulos e programas
    iop.elo.modulo_pronto = [this](const Rpc& pedido, int modulo, int res) {
        Rpc c = pedido;
        resp(c, {(uint32_t)modulo, (uint32_t)res}), iop.responder(c);
    };
    iop.servidor(0x80000006, [this](Rpc& r) {
        const auto modulo = [&](const std::vector<uint8_t>& d, const std::string& nome, const std::string& args) {
            if (Iop::do_sistema(d)) { resp(r, {(uint32_t)iop.registrar_hle(Iop::nome_interno(d)), 0}); return true; }
            std::string erro;
            const int id = iop.carregar_modulo(d, nome, partir(args), &r, erro);
            if (id >= 0) return false;
            falta("IOP: " + nome + ": " + erro);
            resp(r, {(uint32_t)id, 0});
            return true;
        };
        const auto ler = [&](const std::string& nome, std::vector<uint8_t>& d) {
            const int f = arq.abrir(nome, 1);
            if (f < 0) return false;
            d.resize((size_t)std::max(0, arq.tamanho(f)));
            arq.ler(f, d.data(), (uint32_t)d.size()), arq.fechar(f);
            return true;
        };
        switch (r.fno) {
            case 0: case 4: {
                const std::string nome = r.texto(8);
                std::string args;
                for (uint32_t k = 0; k < std::min(r.w(0), 252u) && 260 + k < r.dados.size(); k++) args += (char)r.dados[260 + k];
                if (Iop::do_sistema(nome)) { resp(r, {(uint32_t)iop.registrar_hle(nome), 0}); return true; }
                std::vector<uint8_t> d;
                if (!ler(nome, d)) {
                    falta("IOP: módulo não encontrado: " + nome);
                    resp(r, {(uint32_t)-203, 0});
                    return true;
                }
                return modulo(d, nome, args);
            }
            case 1: case 5: {
                const std::string nome = r.texto(8);
                std::vector<uint8_t> d;
                std::string erro;
                if (!ler(nome, d) || d.size() < 52) { resp(r, {(uint32_t)-203, 0}); return true; }
                const auto w = [&](size_t o) { uint32_t v = 0; if (o + 4 <= d.size()) std::memcpy(&v, &d[o], 4); return v; };
                uint32_t gp = 0;
                for (uint32_t k = 0, n = w(44) & 0xFFFF; k < n; k++) {
                    const uint32_t o = w(28) + k * (w(40) >> 16), de = w(o + 4), para = w(o + 8) & kEe, tq = w(o + 16), mem = w(o + 20);
                    if (w(o) == 0x70000000) gp = w(de + 20);
                    if (w(o) != 1 || de + (uint64_t)tq > d.size() || para + (uint64_t)mem > kRam) continue;
                    std::memset(ram_ + para, 0, mem), std::memcpy(ram_ + para, &d[de], tq), mudou(para, mem);
                }
                resp(r, {w(24), gp});
                return true;
            }
            case 2: {   // SET_ADDR {valor, endereço, tipo}
                uint8_t* m = iop.ram() + (r.w(4) & (kIopRam - 1) & ~3u);
                const uint32_t v = r.w(0), n = r.w(8) == 0 ? 1 : r.w(8) == 1 ? 2 : 4;
                std::memcpy(m, &v, n), iop.escrita_externa(r.w(4) & (kIopRam - 1), n);
                resp(r, {0});
                return true;
            }
            case 3: {
                uint32_t v = 0;
                std::memcpy(&v, iop.ram() + (r.w(4) & (kIopRam - 1) & ~3u), 4);
                resp(r, {v});
                return true;
            }
            case 6: {
                const uint8_t* m = iop.ram() + (r.w(0) & (kIopRam - 1));
                std::vector<uint8_t> d(m, static_cast<const uint8_t*>(iop.ram()) + kIopRam);
                std::string args;
                for (uint32_t k = 0; k < std::min(r.w(4), 252u) && 260 + k < r.dados.size(); k++) args += (char)r.dados[260 + k];
                return modulo(d, "memória", args);
            }
            case 7: case 8: resp(r, {r.w(0), 0}); return true;
            case 9: { const int id = iop.procurar_modulo(r.texto(8)); resp(r, {(uint32_t)(id < 0 && Iop::do_sistema(r.texto(8)) ? 1 : id)}); return true; }
            case 0xFF: resp(r, {iop_versao_ == 2020 ? 0x30323032u : iop_versao_ == 2000 ? 0x30303032u : 0x2E2E2E2Eu}); return true;   // "2020", "2000" ou "...."
            default: falta("loadfile " + std::to_string(r.fno)), resp(r, {(uint32_t)-1, 0}); return true;
        }
    });
    // ---- memória do IOP
    iop.servidor(0x80000003, [this](Rpc& r) {
        if (r.fno == 1) resp(r, {iop.alocar(r.w(0))});
        else if (r.fno == 2) resp(r, {iop.liberar(r.w(0)) ? 0u : ~0u});
        else if (r.fno == 3) {
            const uint32_t a = r.w(0) & (kIopRam - 1);
            const int f = arq.abrir(r.texto(4), 1);
            const int v = f < 0 ? -1 : arq.ler(f, iop.ram() + a, kIopRam - a);
            if (f >= 0) arq.fechar(f);
            if (v > 0) iop.escrita_externa(a, (uint32_t)v);
            resp(r, {v < 0 ? ~0u : 0u});
        } else resp(r, {0});
        return true;
    });
    servidores_disco();
    // ---- multitap: a biblioteca se liga aos três e pergunta porta por porta; não há nenhum
    for (const uint32_t sid : {0x80000901u, 0x80000902u, 0x80000903u}) iop.servidor(sid, [](Rpc& r) { resp(r, {r.w(0), 0, 0, 0}); return true; });

    // ---- controle: o módulo novo (xpadman) e o velho da BIOS
    for (const uint32_t sid : {0x80000100u, 0x80000101u, 0x8000010Fu, 0x8000011Fu}) iop.servidor(sid, [this](Rpc& r) {
        const uint32_t c = r.w(0), porta = r.w(4) & 1;
        const bool velho = c >> 31;
        const uint32_t cmd = velho ? c & 0xF : c;
        r.dados.resize(128);
        // Prompt 4 (D-504): SET_ACTALIGN diz que byte vai para que motor; SET_ACTDIR manda os bytes ({porta, slot, 6 bytes}).
        uint8_t seis[6];
        std::memcpy(seis, &r.dados[12], 6);
        if ((velho && cmd == 7) || (!velho && cmd == 8)) std::memcpy(alinhar_[porta], seis, 6);
        if ((velho && cmd == 6) || (!velho && cmd == 7)) motores(porta, seis);
        if (velho) switch (cmd) {
            case 0: area_pad_[porta] = (r.w(16) & kEe) | 1u << 31, pad_[porta] = {}, por(r, 3, 1); break;
            case 4: {   // INFO_MODE {porta, slot, o quê, índice}
                const uint32_t q = r.w(12), i = r.w(16);
                const uint32_t v = q == 1 ? 7 - 3 * !pad_[porta].analogico : q == 2 ? 7 - 3 * !pad_[porta].analogico : q == 3 ? pad_[porta].analogico : i == ~0u ? 2 : i ? 7 : 4;
                por(r, 5, v);
                break;
            }
            case 5: pad_[porta].analogico = r.w(12) == 1, por(r, 5, 1); break;
            case 8: por(r, 3, 0x3FFFF), por(r, 5, 0x3FFFF); break;
            case 9: pad_[porta].pressao = r.w(12) == 0xFFF, por(r, 4, 1), por(r, 5, 1); break;
            case 11: por(r, 3, 2); break;
            case 12: por(r, 3, 1); break;
            case 13: area_pad_[porta] = 0, por(r, 3, 1); break;
            default: por(r, 3, 1), por(r, 5, 1);
        } else switch (cmd) {
            case 1: area_pad_[porta] = r.w(16) & kEe, pad_[porta] = {}, por(r, 3, 1), por(r, 5, 0); break;
            case 6: pad_[porta].analogico = r.w(12) == 1, por(r, 5, 1); break;
            case 9: por(r, 3, 0x3FFFF); break;
            case 10: pad_[porta].pressao = r.w(12) == 0xFFF, por(r, 4, 1); break;
            case 12: por(r, 3, 2); break;
            case 13: por(r, 3, 1); break;
            case 14: area_pad_[porta] = 0, por(r, 3, 1); break;
            case 0x10: estado_pad_ = r.w(16) & kEe, por(r, 3, 1); break;
            case 0x12: por(r, 3, 0x0400); break;
            default: por(r, 3, 1), por(r, 5, 1);
        }
        return true;
    });

    // ---- cartão de memória: a pasta mc0 no aparelho
    iop.servidor(0x80000400, [this](Rpc& r) {
        namespace fs = std::filesystem;
        static const std::pair<uint32_t, uint32_t> velhos[] = {{0x70, 0xFE}, {0x71, 2}, {0x72, 3}, {0x73, 5}, {0x74, 6}, {0x75, 4}, {0x76, 13}, {0x77, 16}, {0x78, 1}, {0x79, 15}, {0x7A, 10}, {0x7B, 12}, {0x7C, 14}, {0x80, 17}};
        uint32_t f = r.fno;
        bool novo = true;
        for (const auto& [v, n] : velhos) if (f == v) f = n, novo = false;
        // Pedidos com nome: {porta, slot, modo, máximo, ponteiro, nome}. Os outros: {fd, porta, slot, tamanho, desloc, origem, buffer, extra, dados[16]}.
        const bool com_nome = f == 2 || (f >= 12 && f <= 15) || f == 0x12;
        const uint32_t porta = com_nome ? r.w(0) : r.w(4);
        std::string nome = r.texto(20);
        std::replace(nome.begin(), nome.end(), '\\', '/');
        if (com_nome && (nome.empty() || nome[0] != '/')) nome = mc_pasta_ + "/" + nome;
        const bool ruim = nome.find("..") != std::string::npos;
        const auto disco = [&](const std::string& n) { return arq.pasta_mc + "/" + n; };
        const bool ha = porta == 0 && !arq.pasta_mc.empty();
        std::error_code e;
        switch (f) {
            case 0xFE: resp(r, {0, 0x205, 0x206}); return true;
            case 1: {
                const uint32_t x = r.w(28) & kEe;
                uint32_t usado = 0;
                if (ha) for (fs::recursive_directory_iterator i(arq.pasta_mc, e), fim; !e && i != fim; i.increment(e)) usado += i->is_regular_file(e) ? (uint32_t)(i->file_size(e) + 1023) / 1024 : 2;
                if (x) w32(x, ha ? 2 : 0), w32(x + 4, ha ? 8000 - std::min(8000u, usado) : 0), w32(x + 144, ha);
                if (!novo && x) w32(x + 144, 0);
                const bool visto = mc_visto_;
                if (ha) mc_visto_ = true;
                resp(r, {ha ? (visto ? 0u : (uint32_t)-1) : (uint32_t)-10});
                return true;
            }
            case 2: {
                if (!ha || ruim) { resp(r, {(uint32_t)-10}); return true; }
                const uint32_t m = r.w(8);
                if (m & 0x40) { resp(r, {fs::create_directories(disco(nome), e) ? 0u : (uint32_t)-4}); return true; }   // cria pasta
                const int fd = arq.abrir("mc0:" + nome, (int)((m & 3) | (m & 0x200 ? 0x200 : 0)));
                resp(r, {fd < 0 ? (uint32_t)-4 : (uint32_t)fd});
                return true;
            }
            case 3: resp(r, {(uint32_t)(arq.fechar((int)r.w(0)) < 0 ? -4 : 0)}); return true;
            case 4: resp(r, {(uint32_t)arq.andar((int)r.w(0), (int)r.w(16), (int)r.w(20))}); return true;
            case 5: {
                const uint32_t para = r.w(24) & kEe, x = r.w(28) & kEe;
                const int v = arq.ler((int)r.w(0), ram_ + para, std::min(r.w(12), kRam - para));
                if (v > 0) mudou(para, (uint32_t)v);
                if (x) w32(x, 0), w32(x + 4, 0);
                resp(r, {(uint32_t)v});
                return true;
            }
            case 6: {
                const uint32_t n0 = std::min(r.w(20), 16u), de = r.w(24) & kEe;
                int t = 0;
                if (n0 && r.dados.size() >= 48) t += std::max(0, arq.escrever((int)r.w(0), &r.dados[32], n0));
                if (r.w(12)) t += std::max(0, arq.escrever((int)r.w(0), ram_ + de, std::min(r.w(12), kRam - de)));
                resp(r, {(uint32_t)t});
                return true;
            }
            case 10: resp(r, {r.w(0) == ~0u ? (uint32_t)-5 : 0u}); return true;
            case 12: {
                const uint32_t x = r.w(16) & kEe;
                if (x) {
                    const std::string a = mc_pasta_.empty() ? "/" : mc_pasta_;
                    std::memcpy(ram_ + x, a.c_str(), a.size() + 1), mudou(x, (uint32_t)a.size() + 1);
                }
                const bool ok = ha && !ruim && fs::is_directory(disco(nome), e);
                if (ok) mc_pasta_ = nome == "/" ? "" : nome;
                resp(r, {ok ? 0u : (uint32_t)-4});
                return true;
            }
            case 13: {   // GET_DIR com curingas; cada entrada tem 64 bytes
                if (!ha || ruim) { resp(r, {(uint32_t)-10}); return true; }
                if (!(r.w(8) & 0xFFFF)) {
                    mc_lista_.clear();
                    const size_t b = nome.find_last_of('/');
                    const std::string pasta = nome.substr(0, b), filtro = nome.substr(b + 1);
                    if (!fs::is_directory(disco(pasta), e)) { resp(r, {(uint32_t)-4}); return true; }
                    const std::function<bool(const char*, const char*)> casa = [&](const char* q, const char* s) -> bool {
                        for (; *q; q++, s++) {
                            if (*q == '*') { for (;; s++) { if (casa(q + 1, s)) return true; if (!*s) return false; } }
                            if (!*s || (*q != '?' && *q != *s)) return false;
                        }
                        return !*s;
                    };
                    const auto item = [&](const std::string& n, bool dir, uint32_t t) {
                        if (!casa(filtro.c_str(), n.c_str()) || n.size() > 31) return;
                        std::array<uint8_t, 64> d{};
                        const std::tm h = hora();
                        const uint16_t ano = (uint16_t)(h.tm_year + 1900), at = dir ? 0x8427 : 0x8497;
                        for (uint32_t k : {0u, 8u}) d[k + 1] = (uint8_t)h.tm_sec, d[k + 2] = (uint8_t)h.tm_min, d[k + 3] = (uint8_t)h.tm_hour, d[k + 4] = (uint8_t)h.tm_mday, d[k + 5] = (uint8_t)(h.tm_mon + 1), std::memcpy(&d[k + 6], &ano, 2);
                        std::memcpy(&d[16], &t, 4), std::memcpy(&d[20], &at, 2), std::memcpy(&d[32], n.c_str(), n.size());
                        mc_lista_.push_back(d);
                    };
                    if (!pasta.empty()) item(".", true, 0), item("..", true, 0);
                    std::vector<std::pair<std::string, uint32_t>> v;
                    for (fs::directory_iterator i(disco(pasta), e), fim; !e && i != fim; i.increment(e)) v.push_back({i->path().filename().string(), i->is_directory(e) ? ~0u : (uint32_t)i->file_size(e)});
                    std::sort(v.begin(), v.end());
                    for (const auto& [n, t] : v) item(n, t == ~0u, t == ~0u ? 0 : t);
                }
                const uint32_t n = std::min((uint32_t)mc_lista_.size(), r.w(12)), x = r.w(16) & kEe;
                for (uint32_t k = 0; k < n && x + 64 * k + 64 <= kRam; k++) std::memcpy(ram_ + x + 64 * k, mc_lista_[k].data(), 64);
                mudou(x, 64 * n);
                mc_lista_.erase(mc_lista_.begin(), mc_lista_.begin() + n);
                resp(r, {n});
                return true;
            }
            case 14: resp(r, {0}); return true;
            case 15: {
                const std::string a = disco(nome);
                // Só arquivo ou pasta vazia, dentro da pasta do cartão.
                resp(r, {ha && !ruim && nome.size() > 1 && fs::remove(a, e) && !e ? 0u : (uint32_t)-4});
                return true;
            }
            case 16: case 17: resp(r, {0}); return true;   // já nasce formatado; nunca se apaga a pasta toda
            case 0x12: resp(r, {ha ? 500u : (uint32_t)-10}); return true;
            default: resp(r, {(uint32_t)-5}); return true;
        }
    });
}

// A FILEIO do sistema 2.2 em diante (D-435): cada pedido começa com {semáforo, resultado, tamanho}; a chamada volta logo e a resposta vem
// depois, na área que o jogo deu ao abrir a biblioteca, com o comando SIF 0x80000011. Formato conferido no Play! (BSD).
void Ps2::arquivos_novos(Rpc& r) {
    const uint32_t f = r.fno;
    Rpc v;
    const auto volta = [&](std::initializer_list<uint32_t> x) {
        resp(v, {r.w(0), f, r.w(4), r.w(8)});
        for (const uint32_t q : x) por(v, (uint32_t)v.dados.size() / 4, q);
    };
    const auto simples = [&](int x) { volta({(uint32_t)x, 0, 0, 0}); };
    uint64_t demora = 0;
    switch (f) {
        case 0: simples(arq.abrir(r.texto(20), (int)r.w(12))); break;
        case 1: simples(arq.fechar((int)r.w(12))); break;
        case 2: {
            const uint32_t para = r.w(16) & kEe, n = std::min(r.w(20), kRam - para);
            const int x = arq.ler((int)r.w(12), ram_ + para, n);
            if (x > 0) mudou(para, (uint32_t)x);
            simples(x), demora = kPausa + n / 8;
            break;
        }
        case 3: {   // {fd, de onde, quanto, quanto veio junto, dados[64]}
            const uint32_t de = r.w(16) & kEe, junto = std::min({r.w(24), r.w(20), 64u});
            int x = 0;
            if (junto && r.dados.size() >= 28 + junto) x = arq.escrever((int)r.w(12), &r.dados[28], junto);
            if (x >= 0 && r.w(20) > junto) { const int y = arq.escrever((int)r.w(12), ram_ + ((de + junto) & kEe), std::min(r.w(20) - junto, kRam - ((de + junto) & kEe))); x = y < 0 ? y : x + y; }
            simples(x);
            break;
        }
        case 4: simples(arq.andar((int)r.w(12), (int)r.w(16), (int)r.w(20))); break;
        case 6: case 7: case 8: case 13: case 14: case 18: case 19: case 20: case 21: case 23: case 26:
            if (f == 23) falta("fileio devctl " + r.texto(12) + " " + std::to_string(r.w(12 + 0x800)));
            simples(0);
            break;
        case 9: case 10: simples(-19); break;                  // pastas: só pelo cdvd
        case 11: volta({0, r.w(16)}), v.dados.resize(0x158); break;
        case 12: {
            const int d = arq.abrir(r.texto(16), 1), n = d < 0 ? 0 : arq.tamanho(d);
            if (d >= 0) arq.fechar(d);
            volta({d < 0 ? (uint32_t)d : 0u, r.w(12), 0x21FF, 0, (uint32_t)n}), v.dados.resize(16 + 8 + 64);
            break;
        }
        case 22: { const int x = arq.andar((int)r.w(12), (int)r.w(16), (int)r.w(24)); volta({(uint32_t)x, x < 0 ? ~0u : 0u, 0, 0}); break; }
        default: falta("fileio nova " + std::to_string(f)), simples(-5);
    }
    resp(r, {1});
    // Uma de cada vez e na ordem: quem pede depois de uma leitura espera por ela.
    uint64_t t = agora() + demora;
    for (const Adiado& a : adiados_) if (a.motivo == kArquivos) t = std::max(t, a.t);
    adiados_.push_back({t, kArquivos, std::move(v)});
}
void Ps2::mandar_resposta(const Rpc& v) {
    Pacote c;
    c.k[0] = 16, c.k[2] = 0x80000011;
    if (fio_volta_[0]) c.para = fio_volta_[0], c.dados = v.dados;
    comandos_.push_back(std::move(c));
}

void Ps2::atualizar_controles() {
    quadro_pad_++;
    for (int k = 0; k < 2; k++) {
        if (!area_pad_[k]) continue;
        Pad& c = pad_[k];
        if (c.quadros < 100) c.quadros++;
        const bool velho = area_pad_[k] >> 31, ligado = k == 0 || controle2;
        const uint32_t a = area_pad_[k] & kEe & ~63u;
        const uint8_t id = c.analogico ? c.pressao ? 0x79 : 0x73 : 0x41, n = c.analogico ? c.pressao ? 24 : 8 : 4;
        const uint8_t estado = !ligado ? 0 : c.quadros < 4 ? 1 : 6;   // desligado, procurando, estável
        uint8_t d[32] = {};
        d[0] = ligado ? 0 : 0xFF, d[1] = id, d[2] = (uint8_t)botoes[k], d[3] = (uint8_t)(botoes[k] >> 8);
        std::memcpy(d + 4, eixos[k], 4);
        static const uint8_t ordem[12] = {5, 7, 4, 6, 12, 13, 14, 15, 10, 11, 8, 9};   // direita, esquerda, cima, baixo, △○✕□, L1 R1 L2 R2
        for (int q = 0; q < 12; q++) d[8 + q] = botoes[k] >> ordem[q] & 1 ? 0 : 0xFF;
        uint8_t* m = ram_ + a + (velho ? 64 : 128) * (quadro_pad_ & 1);
        if (velho) {
            std::memset(m, 0, 64), std::memcpy(m, &quadro_pad_, 4);
            m[4] = estado, m[5] = 0, m[6] = 1, std::memcpy(m + 8, d, 32), m[40] = n, m[45] = 2, m[46] = 3, m[47] = 1;
        } else {
            std::memset(m, 0, 128), std::memcpy(m, d, 32);
            static const uint8_t motor[2][4] = {{1, 2, 0, 10}, {1, 1, 1, 20}};
            std::memcpy(m + 48, motor, 8);
            const uint16_t modos[4] = {4, 7, 0, 0};
            std::memcpy(m + 80, modos, 8), std::memcpy(m + 88, &quadro_pad_, 4), m[96] = n;
            m[100] = 2, m[101] = id, m[102] = 3, m[103] = 1, m[104] = 2, m[105] = c.analogico, m[106] = 2, m[107] = 1;
            m[112] = estado, m[113] = 0, m[114] = 1, m[115] = 1;
        }
        mudou(a, 256);
    }
    if (estado_pad_) {
        const uint32_t m = estado_pad_ + 128 * (quadro_pad_ & 1);
        w32(m, quadro_pad_), w32(m + 4, 1), w32(m + 8, controle2);
    }
}

// ---------------------------------------------------------------- disco
bool Ps2::ler_setores(uint32_t lba, uint32_t n, uint8_t* m, uint32_t cabe) {
    bool ok = arq.disco != nullptr;
    for (uint32_t k = 0; k < n && 2048 * (k + 1) <= cabe; k++)
        if (!ok || !arq.disco->ler_setor(lba + k, m + 2048 * k)) std::memset(m + 2048 * k, 0, 2048), ok = false;
    const uint64_t t = std::max(agora(), cd_livre_);
    cd_livre_ = t + ((lba == cd_pos_ ? 0 : kBusca) + kSetor * n) / (ajuste.disco_rapido ? 4 : 1);   // D-479
    cd_pos_ = lba + n, cd_erro_ = ok ? 0 : 0x30;
    return ok;
}
uint32_t Ps2::achar_no_disco(const std::string& nome, uint8_t* saida) {
    leitor::Disco::Arquivo f;
    if (!arq.disco || !arq.disco->achar(nome, f)) return 0;
    std::memset(saida, 0, 32), std::memcpy(saida, &f.lba, 4), std::memcpy(saida + 4, &f.tamanho, 4);
    const std::string so = f.caminho.substr(f.caminho.find_last_of('/') + 1) + ";1";
    std::memcpy(saida + 8, so.data(), std::min<size_t>(so.size(), 15));
    return 1;
}
uint32_t Ps2::fluxo(uint32_t lba, uint32_t n, uint32_t cmd, uint8_t* m, uint32_t cabe) {
    switch (cmd) {
        case 1: st_pos_ = lba, st_anda_ = true, st_livre_ = agora() + kBusca; return 1;
        case 2: {
            if (!st_anda_ || agora() < st_livre_) return 0;
            ler_setores(st_pos_, n, m, cabe);
            cd_livre_ = agora(), st_livre_ = agora() + kSetor * n / (ajuste.disco_rapido ? 8 : 2);
            st_pos_ += n;
            return n;
        }
        case 3: st_anda_ = false; return 1;
        case 4: case 9: st_pos_ = lba; return 1;
        case 5: st_tam_ = lba; return 1;
        case 6: return st_anda_ ? st_tam_ : 0;
        case 7: st_anda_ = false; return 1;
        case 8: st_anda_ = true; return 1;
        default: return 0;
    }
}
// A tampa (D-387). O disco em `arq` é de quem chama; `tampa_mudou_` fica até o jogo perguntar por ela.
void Ps2::abrir_tampa() { tampa_ = true, tampa_mudou_ = 1, st_anda_ = false, cd_erro_ = 1, cd_livre_ = std::min(cd_livre_, agora()); }
void Ps2::fechar_tampa() { tampa_ = false, tampa_mudou_ = 1, cd_pos_ = 0, cd_livre_ = agora() + kBusca; }
uint32_t Ps2::pedir_tampa(uint32_t pedido) {   // 0 abre, 1 fecha e 2 pergunta: aqui só quem está jogando mexe nela
    return pedido == 2 ? std::exchange(tampa_mudou_, 0u) : 0;
}
uint32_t Ps2::situacao_disco() const { return tampa_ ? 1 : agora() < cd_livre_ ? 6 : 0xA; }
void Ps2::vencer_disco() {
    const uint64_t t = agora();
    for (size_t k = 0; k < adiados_.size();) {
        if (adiados_[k].t > t) { k++; continue; }
        const Adiado a = std::move(adiados_[k]);
        adiados_.erase(adiados_.begin() + (long)k);
        if (a.motivo == kArquivos) mandar_resposta(a.r);
        else if (a.motivo) { if (cd_volta_) iop.chamar_de_fora(cd_volta_, a.motivo); }
        else iop.responder(a.r);
        k = 0;
    }
}
void Ps2::servidores_disco() {
    iop.servidor(0x80000592, [](Rpc& r) { resp(r, {1, 0x201, 0x201, 0}); return true; });
    // 1 = "avise quando desligarem o console": a resposta É o aviso, então não vem nunca.
    iop.servidor(0x80000596, [](Rpc& r) { if (r.fno == 1) return false; resp(r, {1}); return true; });
    iop.servidor(0x8000059A, [this](Rpc& r) { resp(r, {tampa_ || agora() < cd_livre_ ? 6u : 2u}); return true; });
    iop.servidor(0x8000059C, [this](Rpc& r) { resp(r, {tampa_ || agora() < cd_livre_ ? 6u : 2u}); return true; });
    iop.servidor(0x80000597, [this](Rpc& r) {
        // {arquivo de 32 bytes, nome[256], destino}. Desde a versão 2.0 (0x128 e 0x12C) há um campo de atributos antes do nome (D-435).
        const uint32_t n = (uint32_t)r.dados.size(), o = n >= 0x128 ? 0x24 : 0x20;
        uint8_t f[32];
        const std::string nome = r.texto(o);
        const uint32_t v = achar_no_disco(nome.substr(nome.find(':') + 1), f), x = r.w(o + 256) & kEe;
        if (v && x) std::memcpy(ram_ + x, f, 32), mudou(x, 32);
        if (v && x && o == 0x24) w32(x + 32, 0);
        resp(r, {v});
        return true;
    });
    iop.servidor(0x80000593, [this](Rpc& r) {
        switch (r.fno) {
            case 1: {
                const std::tm h = hora();
                resp(r, {1, 0, 0, 0});
                r.dados[4] = 0, r.dados[5] = bcd(h.tm_sec % 60), r.dados[6] = bcd(h.tm_min), r.dados[7] = bcd(h.tm_hour);
                r.dados[9] = bcd(h.tm_mday), r.dados[10] = bcd(h.tm_mon + 1), r.dados[11] = bcd(h.tm_year % 100);
                return true;
            }
            case 3: resp(r, {arq.disco ? 0x14u : 0u}); return true;
            case 4: resp(r, {cd_erro_}); return true;
            case 5: { const uint32_t v = pedir_tampa(r.w(0)); resp(r, {1, v}); return true; }
            case 12: resp(r, {situacao_disco()}); return true;
            case 22: cd_livre_ = agora(), resp(r, {1}); return true;
            case 39: resp(r, {1, 0, 0, 0}); return true;   // ReadDvdDualInfo: uma camada só
            default: resp(r, {1, 0, 0, 0}); return true;
        }
    });
    iop.servidor(0x80000595, [this](Rpc& r) {
        const auto depois = [&](Rpc c) {
            adiados_.push_back({cd_livre_, 0, std::move(c)});
            return false;
        };
        switch (r.fno) {
            case 1: case 3: {
                const uint32_t m = r.w(8) & kEe, n = std::min(r.w(4), (kRam - m) / 2048), x = r.w(16) & kEe, p2 = r.w(20) & kEe;
                ler_setores(r.w(0), n, ram_ + m, kRam - m), mudou(m, 2048 * n);
                if (x) for (uint32_t k = 0; k < 4; k++) w32(x + 4 * k, 0);
                if (p2) w32(p2, n * 2048);
                resp(r, {1});
                return depois(r);
            }
            case 4: resp(r, {1, 0}); return true;
            case 5: cd_livre_ = agora() + kBusca, cd_pos_ = r.w(0), resp(r, {1}); return depois(r);
            case 9: {
                const uint32_t m = r.w(8) & kEe, n = std::min(r.w(4), (kRam - m) / 2048), c = r.w(12);
                if (c == 2 && st_anda_ && !tampa_) {   // a leitura espera o disco e volta com tudo o que foi pedido
                    const uint64_t t = std::max(st_livre_, agora() + kPausa);
                    st_livre_ = 0;
                    resp(r, {fluxo(0, n, 2, ram_ + m, kRam - m)}), mudou(m, 2048 * n);
                    adiados_.push_back({t, 0, r}), st_livre_ += t - agora();
                    return false;
                }
                const uint32_t v = fluxo(r.w(0), n, c, ram_ + m, kRam - m);
                resp(r, {v});
                return true;
            }
            case 13: {
                const uint32_t m = r.w(8) & (kIopRam - 1), n = std::min(r.w(4), (kIopRam - m) / 2048);
                ler_setores(r.w(0), n, iop.ram() + m, kIopRam - m), iop.escrita_externa(m, 2048 * n);
                resp(r, {1});
                return depois(r);
            }
            case 8: resp(r, {1}); adiados_.push_back({std::max(cd_livre_, agora() + kPausa), 0, r}); return false;
            case 14:   // sem disco em uso a resposta demora um pouco: há jogo que só segue se a thread dele dormir aqui
                if (tampa_ || agora() < cd_livre_) { resp(r, {6}); return true; }
                resp(r, {2}), adiados_.push_back({agora() + kPausa, 0, r});
                return false;
            case 15: case 16: {
                for (uint32_t k = 0; k < 64 && r.w(12 * k) != ~0u && r.w(12 * k + 4) != ~0u; k++) {
                    const uint32_t b = r.w(12 * k + 8);
                    const bool para_iop = b & 1;
                    const uint32_t cabe = para_iop ? kIopRam : kRam, m = b & (cabe - 1) & ~1u, n = std::min(r.w(12 * k + 4), (cabe - m) / 2048);
                    ler_setores(r.w(12 * k), n, (para_iop ? iop.ram() : ram_) + m, cabe - m);
                    if (para_iop) iop.escrita_externa(m, 2048 * n);
                    else mudou(m, 2048 * n);
                }
                resp(r, {1});
                return depois(r);
            }
            default: resp(r, {1, 0}); return true;
        }
    });
    // O mesmo drive visto pelos módulos do jogo no IOP.
    iop.elo.outra = [this](const std::string& lib, int fn, uint32_t& ret) {
        if (lib != "cdvdman" && lib != "cdvdstm") return false;
        const auto A = [&](int k) { return iop.arg(k); };
        const auto avisar = [&](uint32_t motivo) { adiados_.push_back({cd_livre_, motivo, {}}); };
        ret = 1;
        switch (fn) {
            case 4: case 5: case 15: case 38: case 52: return true;
            case 6: case 20: case 62: {
                if (agora() < cd_livre_) { ret = 0; return true; }
                const uint32_t m = A(2) & (kIopRam - 1), n = std::min(A(1), (kIopRam - m) / 2048);
                ler_setores(A(0), n, iop.ram() + m, kIopRam - m), iop.escrita_externa(m, 2048 * n), avisar(1);
                return true;
            }
            case 7: cd_livre_ = agora() + kBusca, cd_pos_ = A(0), avisar(4); return true;
            case 8: ret = cd_erro_; return true;
            case 10: case 84: {
                std::string s;
                for (uint32_t a = A(1); iop.ram()[a & (kIopRam - 1)] && s.size() < 256; a++) s += (char)iop.ram()[a & (kIopRam - 1)];
                uint8_t f[32];
                ret = achar_no_disco(s.substr(s.find(':') + 1), f);
                if (ret) std::memcpy(iop.ram() + (A(0) & (kIopRam - 1)), f, 32), iop.escrita_externa(A(0) & (kIopRam - 1), 32);
                return true;
            }
            case 11:   // Sync: 0 espera (o disco fica pronto já), 1 só pergunta
                if (!(A(0) & 1)) cd_livre_ = std::min(cd_livre_, agora()), ret = 0;
                else ret = agora() < cd_livre_;
                return true;
            case 12: ret = arq.disco ? 0x14 : 0; return true;
            case 14: { const uint32_t v = pedir_tampa(A(0)), a = A(1) & (kIopRam - 4); if (A(1)) std::memcpy(iop.ram() + a, &v, 4), iop.escrita_externa(a, 4); return true; }
            case 13: if (tampa_) { ret = 6; return true; } ret = !(A(0) & 1) || agora() >= cd_livre_ ? 2 : 6; if (ret == 2) cd_livre_ = std::min(cd_livre_, agora()); return true;
            case 21: ret = 1; return true;
            case 24: {
                const std::tm h = hora();
                uint8_t* m = iop.ram() + (A(0) & (kIopRam - 1));
                m[0] = 0, m[1] = bcd(h.tm_sec % 60), m[2] = bcd(h.tm_min), m[3] = bcd(h.tm_hour), m[4] = 0, m[5] = bcd(h.tm_mday), m[6] = bcd(h.tm_mon + 1), m[7] = bcd(h.tm_year % 100);
                iop.escrita_externa(A(0) & (kIopRam - 1), 8);
                return true;
            }
            case 28: ret = situacao_disco(); return true;
            case 37: ret = cd_volta_, cd_volta_ = A(0); return true;
            case 39: cd_livre_ = agora(), adiados_.erase(std::remove_if(adiados_.begin(), adiados_.end(), [](const Adiado& a) { return a.motivo && a.motivo != kArquivos; }), adiados_.end()); return true;
            case 56: ret = fluxo(A(0), 0, 5, nullptr, 0); return true;
            case 57: {
                const uint32_t m = A(1) & (kIopRam - 1), n = std::min(A(0), (kIopRam - m) / 2048);
                ret = fluxo(0, n, 2, iop.ram() + m, kIopRam - m);
                if (ret) iop.escrita_externa(m, 2048 * n);
                if (A(3)) { const uint32_t z = 0; std::memcpy(iop.ram() + (A(3) & (kIopRam - 4)), &z, 4); }
                return true;
            }
            case 58: case 77: ret = fluxo(A(0), 0, 4, nullptr, 0); return true;
            case 59: ret = fluxo(A(0), 0, 1, nullptr, 0); return true;
            case 60: ret = fluxo(0, 0, 6, nullptr, 0); return true;
            case 61: ret = fluxo(0, 0, 3, nullptr, 0); return true;
            case 67: ret = fluxo(0, 0, 7, nullptr, 0); return true;
            case 68: ret = fluxo(0, 0, 8, nullptr, 0); return true;
            case 16: { const uint8_t* m = iop.ram() + (A(0) & (kIopRam - 1)); const auto d = [](uint8_t v) { return (v >> 4) * 10u + (v & 15u); }; ret = (d(m[0]) * 60 + d(m[1])) * 75 + d(m[2]) - 150; return true; }
            case 17: { uint8_t* m = iop.ram() + (A(1) & (kIopRam - 1)); const uint32_t s = A(0) + 150; m[0] = bcd((int)(s / 4500)), m[1] = bcd((int)(s / 75 % 60)), m[2] = bcd((int)(s % 75)), m[3] = 0; iop.escrita_externa(A(1) & (kIopRam - 1), 4); ret = A(1); return true; }
            case 44: ret = 0; return true;
            case 83: for (int k = 0; k < 2; k++) if (const uint32_t a = A(k) & (kIopRam - 4), z = 0; A(k)) std::memcpy(iop.ram() + a, &z, 4), iop.escrita_externa(a, 4); return true;
            case 73: case 74: case 75: case 81: return true;
            case 78: ret = 0; return true;
            default: falta("IOP: cdvdman " + std::to_string(fn)); return true;
        }
    };
}
}  // namespace rhemu::ps2
