// RH-Emu — IOP em HLE (S6): as bibliotecas do sistema que os módulos importam (números do ps2sdk).
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>

#include "../leitor/disco.hpp"
#include "iop.hpp"

namespace rhemu::ps2 {

namespace {
constexpr uint32_t kSemThread = (uint32_t)-407, kPropria = (uint32_t)-406;
int linha_relogio(int k) { return k < 3 ? 4 + k : 14 + k - 3; }
}  // namespace

bool Iop::do_sistema(const std::string& modulo) {
    static const char* const k[] = {"SIO2MAN", "XSIO2MAN", "PADMAN", "XPADMAN", "MTAPMAN", "XMTAPMAN", "MCMAN", "XMCMAN",
                                    "MCSERV", "XMCSERV", "CDVDMAN", "CDVDFSV", "CDVDSTM", "FILEIO", "LOADFILE", "IOMAN", "IOMANX", "SYSMEM", "LOADCORE",
                                    "THREADMAN", "SIFMAN", "SIFCMD", "TIMRMAN", "TIMEMANI", "MODLOAD", "INTRMANP", "INTRMANI", "HEAPLIB", "EESYNC", "ROMDRV",
                                    "CDVD_DRIVER", "CDVD_EE_DRIVER", "RMMAN", "STDIO", "SYSCLIB", "VBLANK", "EXCEPMAN", "SSBUSC", "DMACMAN"};
    std::string m = leitor::maiusculas(modulo);
    if (const size_t i = m.find_last_of("/\\:"); i != std::string::npos) m = m.substr(i + 1);
    m = m.substr(0, m.find_first_of(".;"));
    return std::any_of(std::begin(k), std::end(k), [&](const char* x) { return m == x; });
}

// O nome que o próprio módulo traz (segmento .iopmod). Muitos jogos carregam os módulos do sistema da memória ou com outro nome de
// arquivo; rodar um desses de verdade disputaria com o HLE o lugar do servidor (D-435).
std::string Iop::nome_interno(const std::vector<uint8_t>& d) {
    const auto u32 = [&](size_t o) { uint32_t v = 0; if (o + 4 <= d.size()) std::memcpy(&v, &d[o], 4); return v; };
    std::string s;
    if (d.size() < 52 || u32(0) != 0x464C457F) return s;
    for (uint32_t k = 0, n = std::min(u32(44) & 0xFFFF, 16u); k < n; k++)
        if (const uint32_t h = u32(28) + 32 * k; u32(h) == 0x70000080)
            for (size_t c = (size_t)u32(h + 4) + 26; c < d.size() && d[c] && s.size() < 64; c++) s += (char)d[c];
    return s;
}
bool Iop::do_sistema(const std::vector<uint8_t>& irx) {
    static const char* const k[] = {"SIO2MAN", "SIO2MAN_LOGGER", "PADMAN", "MTAPMAN", "MULTITAP_MANAGER", "MCMAN", "MCMAN_CEX", "MCMAN_DEX", "MCSERV", "CDVDMAN", "CDVDFSV", "CDVD_DRIVER", "CDVD_EE_DRIVER",
                                    "CDVD_ST_DRIVER", "FILEIO", "FILEIO_SERVICE", "IO/FILE_MANAGER", "IOX/FILE_MANAGER", "IOX/FILE_MANAGER_RPC", "IOMANX", "LOADFILE", "LOADMODULEBYEE", "MOLDULE_FILE_LOADER",
                                    "MODULE_FILE_LOADER", "SYSTEM_MEMORY_MANAGER", "MODULE_MANAGER", "INTERRUPT_MANAGER", "SSBUS_SERVICE", "DMACMAN", "IOP_DMAC_MANAGER", "TIMER_MANAGER", "SYSCLIB", "SYSTEM_C_LIB", "SIFINIT", "HEAP_LIB",
                                    "MULTI_THREAD_MANAGER", "VBLANK_SERVICE", "STDIO", "IOP_SIF_MANAGER", "IOP_SIF_RPC_INTERFACE", "REBOOTBYEE", "SYNCEE", "EXCEPTION_MANAGER", "ROM_FILE_DRIVER"};
    const std::string m = leitor::maiusculas(nome_interno(irx));
    return !m.empty() && std::any_of(std::begin(k), std::end(k), [&](const char* x) { return m == x; });
}
int Iop::registrar_hle(const std::string& nome) {
    const int id = ids_++;
    mods_[id] = Modulo{id, nome, 0, 0, 0, 0};
    return id;
}
int Iop::procurar_modulo(const std::string& nome) const {
    const std::string m = leitor::maiusculas(nome);
    for (const auto& [id, x] : mods_) if (leitor::maiusculas(x.nome) == m) return id;
    return -202;
}
std::string Iop::situacao() const {
    static const char* const esp[] = {"-", "dormindo", "tempo", "semáforo", "evento", "caixa", "vpl", "fpl", "vblank", "RPC"};
    std::string s = "RPC:";
    char q[80];
    std::snprintf(q, sizeof q, " o último, %08x função %u; sem servidor:", rpc_sid_, rpc_fno_), s += q;
    for (const auto& [sid, n] : sem_servidor_) std::snprintf(q, sizeof q, " %08x (%u vezes)", sid, n), s += q;
    s += sem_servidor_.empty() ? " nenhum | IOP:" : " | IOP:";
    for (const auto& [id, m] : mods_) s += " " + m.nome + (m.entrada ? "" : "*");
    s += " | threads";
    int n = 0;
    for (const auto& [id, t] : ths_) {
        if (n++ == 24) { s += " ..."; break; }
        char b[64];
        std::snprintf(b, sizeof b, " %d:%s", id, t->estado == Roda ? "roda" : t->estado == Pronta ? "pronta" : t->estado == Parada ? "parada" : esp[t->esp < 10 ? t->esp : 0]);
        s += b;
        if (t->esp_id) s += "(" + std::to_string(t->esp_id) + ")";
    }
    return s;
}

std::string Iop::formatar(uint32_t f, const std::function<uint32_t()>& prox) {
    std::string s;
    for (char c; (c = (char)*p(f)) != 0; f++) {
        if (c != '%') { s += c; continue; }
        std::string e = "%";
        for (f++; (c = (char)*p(f)) && std::strchr("-+ #0123456789.*", c); f++) {
            if (c == '*') e += std::to_string((int32_t)prox());
            else e += c;
        }
        while (c == 'l' || c == 'h' || c == 'q') c = (char)*p(++f);
        if (!c) break;
        char t[512];
        t[0] = 0;
        switch (c) {
            case 'd': case 'i': e += 'd'; std::snprintf(t, sizeof t, e.c_str(), (int)prox()); break;
            case 'u': case 'x': case 'X': case 'o': e += c; std::snprintf(t, sizeof t, e.c_str(), (unsigned)prox()); break;
            case 'p': e += 'x'; std::snprintf(t, sizeof t, e.c_str(), (unsigned)prox()); break;
            case 'c': e += c; std::snprintf(t, sizeof t, e.c_str(), (int)(prox() & 0xFF)); break;
            case 's': {
                const uint32_t a = prox();
                const std::string x = a ? texto(a) : "(null)";
                if (e == "%") { s += x; continue; }
                e += c;
                std::snprintf(t, sizeof t, e.c_str(), x.c_str());
                break;
            }
            default: t[0] = c, t[1] = 0;
        }
        s += t;
    }
    return s;
}

std::vector<uint8_t> Iop::ler_tudo(const std::string& nome) {
    std::vector<uint8_t> d;
    const int fd = elo.abrir ? elo.abrir(nome, 1) : -1;
    if (fd < 0) return d;
    uint8_t b[4096];
    for (int n; (n = elo.ler(fd, b, sizeof b)) > 0;) d.insert(d.end(), b, b + n);
    elo.fechar(fd);
    return d;
}
int Iop::carregar_por_nome(const std::string& nome, Modulo*& m) {
    m = nullptr;
    if (do_sistema(nome)) return registrar_hle(nome);
    const auto d = ler_tudo(nome);
    if (d.empty()) { falta("IOP: módulo não encontrado: " + nome); return -203; }
    return (int)recusar_ou_rodar(d, nome, m);
}
uint32_t Iop::recusar_ou_rodar(const std::vector<uint8_t>& d, const std::string& nome, Modulo*& m) {
    m = nullptr;
    if (do_sistema(d)) return (uint32_t)registrar_hle(nome_interno(d));
    int e = 0;
    m = instalar(d, nome, e);
    return m ? (uint32_t)m->id : (uint32_t)e;
}
uint32_t Iop::comecar_aqui(Modulo& m, const std::vector<std::string>& args, uint32_t resultado) {
    empilhar(TrFimModulo, m.entrada & ~3u, 0, 0, 0, (uint32_t)m.id, resultado);
    uint32_t argc, argv;
    R()[29] = pilha_args(R()[29], args, argc, argv);
    R()[4] = argc, R()[5] = argv, R()[28] = m.gp;
    return 0;
}

// ---------------------------------------------------------------- objetos
void Iop::sinalizar(int id) {
    Sema& s = semas_[id];
    auto v = esperando(EspSema, id, s.attr & 1);
    if (!v.empty()) acordar(*v[0], 0);
    else s.conta++;
}
void Iop::eventos(int id) {
    Evento& e = evs_[id];
    for (Th* t : esperando(EspEvento, id, e.attr & 1)) {
        if (!evento_serve(e, t->bits, t->modo)) continue;
        if (t->ptr) w32(t->ptr, e.bits);
        if (t->modo & 0x10) e.bits = 0;
        acordar(*t, 0);
    }
}

// ---------------------------------------------------------------- SIF
void Iop::copiar_ee(uint32_t ee, uint32_t iop, uint32_t n) {
    ee &= 0x1FFFFFF, iop &= kIopRam - 1;
    n = std::min({n, 0x2000000 - ee, kIopRam - iop});
    if (!n || !elo.ee_ram) return;
    std::memcpy(elo.ee_ram + ee, ram_ + iop, n);
    elo.ee_escrita(ee, n);
}
uint32_t Iop::enviar(uint32_t cid, uint32_t pacote, uint32_t n, uint32_t de, uint32_t para, uint32_t extra) {
    uint32_t k[28] = {};
    std::memcpy(k, p(pacote), std::min(n, 112u));
    if (extra) copiar_ee(para, de, extra);
    k[0] = (n & 0xFF) | extra << 8, k[1] = para, k[2] = cid;
    elo.comando(k);
    return 1;
}
void Iop::fim_rpc(uint32_t pacote, uint32_t cliente, uint32_t cid, uint32_t sd, uint32_t buf) {
    const uint32_t k[28] = {64, 0, 0x80000008, 0, 0, pacote, 0, cliente, cid, sd, buf, 0};
    elo.comando(k);
}
uint32_t Iop::achar_servidor(uint32_t sid) {
    for (uint32_t q : filas_rpc_)
        for (uint32_t s = r32(q + 8), n = 0; s && n < 256; s = r32(s + 56), n++)
            if (r32(s) == sid) return s;
    const auto i = servidores_.find(sid);
    if (i == servidores_.end()) return 0;
    static_assert(sizeof(uint32_t) == 4);
    for (auto& [a, t] : mem_) if (t == 0x1100 && r32(a) == sid && r32(a + 64) == 0xFFFFFFFF) return a;
    const uint32_t a = alocar(0x1100, 1);
    if (!a) return 0;
    std::memset(p(a), 0, 0x1100);
    w32(a, sid), w32(a + 8, a + 0x100), w32(a + 64, 0xFFFFFFFF);
    return a;
}
void Iop::responder(const Rpc& r) {
    if (r.tam_receber && !r.dados.empty()) {
        const uint32_t e = r.receber & 0x1FFFFFF, n = std::min({(uint32_t)r.dados.size(), r.tam_receber, 0x2000000 - e});
        std::memcpy(elo.ee_ram + e, r.dados.data(), n);
        elo.ee_escrita(e, n);
    }
    if (r.pacote & 1) {  // sem função de fim: o EE pergunta pelo pacote
        std::memset(elo.ee_ram + (r.pacote & 0x1FFFFC0), 0, 64);
        elo.ee_escrita(r.pacote & 0x1FFFFC0, 64);
    } else {
        fim_rpc(r.pacote, r.cliente, 0x8000000A, 0, 0);
    }
}
void Iop::devolver(uint32_t sd, uint32_t dados) {
    if (dados) copiar_ee(r32(sd + 40), dados, r32(sd + 44));
    Rpc r;
    r.pacote = r32(sd + 32) | (r32(sd + 48) ? 0 : 1), r.cliente = r32(sd + 28);
    responder(r);
}
void Iop::comando_do_ee(const uint8_t* pac) {
    uint32_t k[28];
    std::memcpy(k, pac, sizeof k);
    switch (k[2]) {
        case 0x80000000: ee_comandos = k[4]; return;
        case 0x80000001: if (k[4] < 32) sreg[k[4]] = k[5]; return;
        case 0x80000002: {
            if (k[3] == 0) { ee_comandos = k[4]; return; }
            const uint32_t r[28] = {24, 0, 0x80000001, 0, 0, 1};
            elo.comando(r);
            return;
        }
        case 0x80000003: if (elo.reinicio) elo.reinicio(std::string(reinterpret_cast<const char*>(pac) + 24, strnlen(reinterpret_cast<const char*>(pac) + 24, 80))); return;
        case 0x80000009: {
            const uint32_t s = achar_servidor(k[8]);
            if (s) sem_servidor_.erase(k[8]);
            else if (sem_servidor_.size() < 32) sem_servidor_[k[8]]++;
            fim_rpc(k[5], k[7], k[2], s, s ? r32(s + 8) : 0);
            return;
        }
        case 0x8000000A: {
            const uint32_t s = k[13];
            if (!s) return;
            rpc_sid_ = r32(s), rpc_fno_ = k[8];
            if (r32(s + 64) == 0xFFFFFFFF) {
                Rpc r;
                r.pacote = k[5] | (k[12] ? 0 : 1), r.cliente = k[7], r.receber = k[10], r.tam_receber = k[11], r.sid = r32(s), r.fno = k[8];
                const uint8_t* b = p(r32(s + 8));
                r.dados.assign(b, b + std::min(k[9], 0x1000u));
                const auto i = servidores_.find(r.sid);
                if (i != servidores_.end() && i->second(r)) responder(r);
                return;
            }
            w32(s + 28, k[7]), w32(s + 32, k[5]), w32(s + 36, k[8]), w32(s + 12, k[9]);
            w32(s + 40, k[10]), w32(s + 44, k[11]), w32(s + 48, k[12]), w32(s + 52, k[4]), w32(s + 60, 0);
            const uint32_t q = r32(s + 64);
            if (r32(q + 12)) w32(r32(q + 16) + 60, s);
            else w32(q + 12, s);
            w32(q + 16, s);
            const auto v = esperando(EspRpc, (int)q, false);
            if (!v.empty()) acordar(*v[0], 0);
            else if (Th* t = th(r32(q)); t && !r32(q + 4)) {
                if (t->esp == EspDormir) acordar(*t, 0);
                else if (t->estado != Parada) t->acordadas++;
            }
            return;
        }
        case 0x8000000C: {
            copiar_ee(k[9], k[8], k[10]);
            fim_rpc(k[5], k[7], k[2], 0, 0);
            return;
        }
        default: {
            const auto i = cmds_.find(k[2]);
            if (i == cmds_.end()) return;
            std::memcpy(p(0x1200), pac, 112);
            tocar(0x1200);
            chamar(i->second.first, 0x1200, i->second.second);
        }
    }
}

// ---------------------------------------------------------------- tabelas
void Iop::registrar_libs() {
    using I = Iop;
#define F(n, ...) {n, [](I& o) -> uint32_t { [[maybe_unused]] const uint32_t a = o.R()[4], b = o.R()[5], c = o.R()[6], d = o.R()[7]; __VA_ARGS__ }}
    // ---- threads
    std::map<int, Func> th = {
        F(4, int e = 0; Th* t = o.nova(o.r32(a), o.r32(a + 4), o.r32(a + 8), o.r32(a + 12), (int)o.r32(a + 16), e); return t ? (uint32_t)t->id : (uint32_t)e;),
        F(5, if (!a) return kPropria; Th* t = o.th(a); if (!t) return kSemThread; if (t->estado != Parada) return (uint32_t)-414; o.apagar(*t); return 0;),
        F(6, Th* t = o.th(a); if (!t) return kSemThread; if (t->estado != Parada) return (uint32_t)-414; o.comecar(*t, b, 0); return 0;),
        F(7, Th* t = o.th(a); if (!t) return kSemThread; if (t->estado != Parada) return (uint32_t)-414; o.comecar(*t, 0, 0);
             uint32_t sp = t->regs[29]; if (b && c) { sp = (sp - b) & ~7u; std::memmove(o.p(sp), o.p(c), b); } t->regs[4] = b; t->regs[5] = sp; t->regs[29] = sp - 64; return 0;),
        F(8, o.parar_thread(*o.atual_); return 0;),
        F(9, o.parar_thread(*o.atual_); o.atual_->apagar = true; return 0;),
        F(10, if (!a) return kPropria; Th* t = o.th(a); if (!t) return kSemThread; if (t == o.atual_) return kPropria; if (t->estado == Parada) return (uint32_t)-413; o.parar_thread(*t); return 0;),
        F(12, const bool x = o.sem_troca_; o.sem_troca_ = true; return x ? 1 : 0;),
        F(13, o.sem_troca_ = false; return 0;),
        F(14, Th* t = a ? o.th(a) : o.atual_; if (!t) return kSemThread; if (b > 126) return (uint32_t)-403; if (t->estado == Parada) return (uint32_t)-413;
              t->prio = b ? (int)b : o.atual_ ? o.atual_->prio : t->prio_ini; return 0;),
        F(16, const int q = a ? (int)a : o.atual_->prio; if (o.atual_ && !o.em_irq_ && o.atual_->prio == q) { o.guardar(); o.atual_->regs[2] = 0;
              for (auto& [k, t] : o.ths_) if (t->estado == Pronta && t->prio == q) { o.atual_->estado = Pronta; o.atual_->ordem = o.ordem_++; break; } } return 0;),
        F(18, if (!a || (o.atual_ && a == (uint32_t)o.atual_->id)) return kPropria; Th* t = o.th(a); if (!t) return kSemThread; if (!(t->estado & Espera)) return (uint32_t)-416; o.acordar(*t, (uint32_t)-418); return 0;),
        F(20, return o.atual_ ? (uint32_t)o.atual_->id : (uint32_t)-100;),
        F(21, return 0x1000;),
        F(22, Th* t = a ? o.th(a) : o.atual_; if (!t) return kSemThread; const uint32_t v[14] = {t->attr, t->option, (uint32_t)t->estado, t->entrada, t->pilha, t->tam_pilha, t->gp, (uint32_t)t->prio_ini,
              (uint32_t)t->prio, (uint32_t)t->esp, (uint32_t)t->esp_id, (uint32_t)t->acordadas, 0, 0}; for (uint32_t k = 0; k < 14; k++) o.w32(b + 4 * k, v[k]); return 0;),
        F(24, if (o.em_irq_) return (uint32_t)-100; if (o.atual_->acordadas) { o.atual_->acordadas--; return 0; } return o.esperar(EspDormir, 0);),
        F(25, Th* t = a ? o.th(a) : o.atual_; if (!t) return kSemThread; if (t->estado == Parada) return (uint32_t)-413; if (t->esp == EspDormir) o.acordar(*t, 0); else t->acordadas++; return 0;),
        F(27, Th* t = a ? o.th(a) : o.atual_; if (!t) return kSemThread; const int n = t->acordadas; t->acordadas = 0; return (uint32_t)n;),
        F(29, Th* t = o.th(a); if (!t) return kSemThread; if (t == o.atual_) return kPropria; if (t->estado == Parada) return (uint32_t)-413; if (t->estado & Suspensa) return (uint32_t)-415;
              t->estado = t->estado == Espera ? Espera | Suspensa : Suspensa; return 0;),
        F(31, Th* t = o.th(a); if (!t) return kSemThread; if (!(t->estado & Suspensa)) return (uint32_t)-417; if (t->estado & Espera) t->estado = Espera; else o.pronta(*t); return 0;),
        F(33, return o.esperar(EspTempo, 0, o.agora() + std::max<uint64_t>(1, (uint64_t)a * kIopHz / 1000000));),
        F(34, const uint64_t t = o.agora(); o.w32(a, (uint32_t)t); o.w32(a + 4, (uint32_t)(t >> 32)); return 0;),
        F(35, o.alarmes_.push_back({o.agora() + (o.r32(a) | (uint64_t)o.r32(a + 4) << 32), b, c}); return 0;),
        F(37, for (size_t k = 0; k < o.alarmes_.size(); k++) if (o.alarmes_[k].f == a && o.alarmes_[k].arg == b) { o.alarmes_.erase(o.alarmes_.begin() + (long)k); return 0; } return (uint32_t)-105;),
        F(39, const uint64_t t = (uint64_t)a * kIopHz / 1000000; o.w32(b, (uint32_t)t); o.w32(b + 4, (uint32_t)(t >> 32)); return 0;),
        F(40, const uint64_t us = (o.r32(a) | (uint64_t)o.r32(a + 4) << 32) * 1000 / (kIopHz / 1000); o.w32(b, (uint32_t)(us / 1000000)); o.w32(c, (uint32_t)(us % 1000000)); return 0;),
        F(42, return o.atual_ ? (uint32_t)o.atual_->prio : (uint32_t)-100;), F(43, return (uint32_t)o.agora();), F(46, return 0x1000;),
        F(41, for (auto& [k, e] : o.evs_) if (e.option == 0x5359) return (uint32_t)k; const int id = o.ids_++; o.evs_[id] = {2, 0x5359, 0, ~0u}; return (uint32_t)id;),
    };
    // As versões "i" (de dentro de uma interrupção) fazem o mesmo.
    for (auto [i, n] : {std::pair{11, 10}, {15, 14}, {17, 16}, {19, 18}, {23, 22}, {26, 25}, {28, 27}, {30, 29}, {32, 31}, {36, 35}, {38, 37}}) th[i] = th[n];
    libs_.push_back({"thbase", th});

    std::map<int, Func> se = {
        F(4, const int id = o.ids_++; o.semas_[id] = {o.r32(a), o.r32(a + 4), (int)o.r32(a + 8), (int)o.r32(a + 12), (int)o.r32(a + 8)}; return (uint32_t)id;),
        F(5, if (!o.semas_.count((int)a)) return (uint32_t)-408; for (Th* t : o.esperando(EspSema, (int)a, false)) o.acordar(*t, (uint32_t)-425); o.semas_.erase((int)a); return 0;),
        F(6, const auto i = o.semas_.find((int)a); if (i == o.semas_.end()) return (uint32_t)-408; if (i->second.conta >= i->second.max && o.esperando(EspSema, (int)a, false).empty()) return (uint32_t)-420; o.sinalizar((int)a); return 0;),
        F(8, const auto i = o.semas_.find((int)a); if (i == o.semas_.end()) return (uint32_t)-408; if (i->second.conta > 0) { i->second.conta--; return 0; } if (o.em_irq_) return (uint32_t)-100; return o.esperar(EspSema, (int)a);),
        F(9, const auto i = o.semas_.find((int)a); if (i == o.semas_.end()) return (uint32_t)-408; if (i->second.conta <= 0) return (uint32_t)-419; i->second.conta--; return 0;),
        F(11, const auto i = o.semas_.find((int)a); if (i == o.semas_.end()) return (uint32_t)-408; const Sema& s = i->second;
              const uint32_t v[6] = {s.attr, s.option, (uint32_t)s.ini, (uint32_t)s.max, (uint32_t)s.conta, (uint32_t)o.esperando(EspSema, (int)a, false).size()}; for (uint32_t k = 0; k < 6; k++) o.w32(b + 4 * k, v[k]); return 0;),
    };
    se[7] = se[6], se[12] = se[11];
    libs_.push_back({"thsemap", se});

    std::map<int, Func> ev = {
        F(4, const int id = o.ids_++; o.evs_[id] = {o.r32(a), o.r32(a + 4), o.r32(a + 8), o.r32(a + 8)}; return (uint32_t)id;),
        F(5, if (!o.evs_.count((int)a)) return (uint32_t)-409; for (Th* t : o.esperando(EspEvento, (int)a, false)) o.acordar(*t, (uint32_t)-425); o.evs_.erase((int)a); return 0;),
        F(6, const auto i = o.evs_.find((int)a); if (i == o.evs_.end()) return (uint32_t)-409; i->second.bits |= b; o.eventos((int)a); return 0;),
        F(8, const auto i = o.evs_.find((int)a); if (i == o.evs_.end()) return (uint32_t)-409; i->second.bits &= b; return 0;),
        F(10, const auto i = o.evs_.find((int)a); if (i == o.evs_.end()) return (uint32_t)-409; if (!b) return (uint32_t)-423; Evento& e = i->second;
              if (!(e.attr & 2) && !o.esperando(EspEvento, (int)a, false).empty()) return (uint32_t)-422;
              if (o.evento_serve(e, b, c)) { if (d) o.w32(d, e.bits); if (c & 0x10) e.bits = 0; return 0; }
              if (o.em_irq_) return (uint32_t)-100; o.atual_->bits = b; o.atual_->modo = c; o.atual_->ptr = d; return o.esperar(EspEvento, (int)a);),
        F(11, const auto i = o.evs_.find((int)a); if (i == o.evs_.end()) return (uint32_t)-409; if (!b) return (uint32_t)-423; Evento& e = i->second;
              if (!(e.attr & 2) && !o.esperando(EspEvento, (int)a, false).empty()) return (uint32_t)-422; if (!o.evento_serve(e, b, c)) return (uint32_t)-421;
              if (d) o.w32(d, e.bits); if (c & 0x10) e.bits = 0; return 0;),
        F(13, const auto i = o.evs_.find((int)a); if (i == o.evs_.end()) return (uint32_t)-409; const Evento& e = i->second;
              const uint32_t v[5] = {e.attr, e.option, e.ini, e.bits, (uint32_t)o.esperando(EspEvento, (int)a, false).size()}; for (uint32_t k = 0; k < 5; k++) o.w32(b + 4 * k, v[k]); return 0;),
    };
    ev[7] = ev[6], ev[9] = ev[8], ev[14] = ev[13];
    libs_.push_back({"thevent", ev});

    // As mensagens ficam numa lista circular na memória do jogo; aqui só a ordem.
    std::map<int, Func> mb = {
        F(4, const int id = o.ids_++; o.caixas_[id] = {o.r32(a), o.r32(a + 4), {}}; return (uint32_t)id;),
        F(5, if (!o.caixas_.count((int)a)) return (uint32_t)-410; for (Th* t : o.esperando(EspCaixa, (int)a, false)) o.acordar(*t, (uint32_t)-425); o.caixas_.erase((int)a); return 0;),
        F(6, const auto i = o.caixas_.find((int)a); if (i == o.caixas_.end()) return (uint32_t)-410; Caixa& x = i->second;
              const auto v = o.esperando(EspCaixa, (int)a, x.attr & 1); if (!v.empty()) { if (v[0]->ptr) o.w32(v[0]->ptr, b); o.acordar(*v[0], 0); return 0; }
              auto j = x.msgs.end(); if (x.attr & 4) j = std::find_if(x.msgs.begin(), x.msgs.end(), [&](uint32_t m) { return *o.p(m + 4) > *o.p(b + 4); });
              x.msgs.insert(j, b); for (size_t k = 0; k < x.msgs.size(); k++) o.w32(x.msgs[k], x.msgs[(k + 1) % x.msgs.size()]); return 0;),
        F(8, const auto i = o.caixas_.find((int)b); if (i == o.caixas_.end()) return (uint32_t)-410; Caixa& x = i->second;
              if (x.msgs.empty()) { if (o.em_irq_) return (uint32_t)-100; o.atual_->ptr = a; return o.esperar(EspCaixa, (int)b); }
              if (a) o.w32(a, x.msgs[0]); x.msgs.erase(x.msgs.begin()); if (!x.msgs.empty()) o.w32(x.msgs.back(), x.msgs[0]); return 0;),
        F(9, const auto i = o.caixas_.find((int)b); if (i == o.caixas_.end()) return (uint32_t)-410; Caixa& x = i->second; if (x.msgs.empty()) return (uint32_t)-424;
              if (a) o.w32(a, x.msgs[0]); x.msgs.erase(x.msgs.begin()); if (!x.msgs.empty()) o.w32(x.msgs.back(), x.msgs[0]); return 0;),
        F(11, const auto i = o.caixas_.find((int)a); if (i == o.caixas_.end()) return (uint32_t)-410; const Caixa& x = i->second;
              const uint32_t v[5] = {x.attr, x.option, (uint32_t)o.esperando(EspCaixa, (int)a, false).size(), (uint32_t)x.msgs.size(), x.msgs.empty() ? 0 : x.msgs[0]}; for (uint32_t k = 0; k < 5; k++) o.w32(b + 4 * k, v[k]); return 0;),
    };
    mb[7] = mb[6], mb[12] = mb[11];
    libs_.push_back({"thmsgbx", mb});

    // Pools: cada bloco gasta 8 bytes a mais; o pool, 40.
    static const auto vpl_por = [](I& o, Vpl& v, int n) -> uint32_t {
        const uint32_t t = (uint32_t)((n + 7) & ~7) + 8;
        uint32_t ini = v.base;
        for (auto i = v.blocos.begin();; ++i) {
            const uint32_t ate = i == v.blocos.end() ? v.base + (uint32_t)v.tam : i->first;
            if (ate >= ini + t) { v.blocos[ini] = t; v.livre -= (int)t; return ini + 8; }
            if (i == v.blocos.end()) return 0;
            ini = i->first + i->second;
        }
        (void)o;
    };
    std::map<int, Func> vp = {
        F(4, const uint32_t at = o.r32(a), n = o.r32(a + 8); if (at & ~0x201u) return (uint32_t)-401; const int id = o.ids_++; const int t = (int)((n + 3) & ~3u);
             if (n > kIopRam) { o.vpls_[id] = {at, o.r32(a + 4), 0, -4, -4, {}}; return (uint32_t)id; } const uint32_t m = o.alocar((uint32_t)t, at >> 9 & 1); if (!m) return (uint32_t)-400;
             o.vpls_[id] = {at, o.r32(a + 4), m, t - 40, t - 40, {}}; return (uint32_t)id;),
        F(5, const auto i = o.vpls_.find((int)a); if (i == o.vpls_.end()) return (uint32_t)-411; for (Th* t : o.esperando(EspVpl, (int)a, false)) o.acordar(*t, (uint32_t)-425); o.liberar(i->second.base); o.vpls_.erase(i); return 0;),
        F(6, const auto i = o.vpls_.find((int)a); if (i == o.vpls_.end()) return (uint32_t)-411; const int n = (int)b; if (((n + 7) & ~7) > i->second.tam - 8) return (uint32_t)-427; if (((n + 7) & ~7) < 0) return (uint32_t)-400;
             if (const uint32_t m = vpl_por(o, i->second, n)) return m; if (o.em_irq_) return (uint32_t)-100; o.atual_->bits = b; return o.esperar(EspVpl, (int)a);),
        F(7, const auto i = o.vpls_.find((int)a); if (i == o.vpls_.end()) return (uint32_t)-411; const int n = (int)b; if (((n + 7) & ~7) > i->second.tam - 8) return (uint32_t)-427; if (((n + 7) & ~7) < 0) return (uint32_t)-400;
             const uint32_t m = vpl_por(o, i->second, n); return m ? m : (uint32_t)-400;),
        F(9, const auto i = o.vpls_.find((int)a); if (i == o.vpls_.end()) return (uint32_t)-411; const auto j = i->second.blocos.find(b - 8); if (j == i->second.blocos.end()) return (uint32_t)-428;
             i->second.livre += (int)j->second; i->second.blocos.erase(j); for (Th* t : o.esperando(EspVpl, (int)a, i->second.attr & 1)) { const uint32_t m = vpl_por(o, i->second, (int)t->bits); if (!m) break; o.acordar(*t, m); } return 0;),
        F(11, const auto i = o.vpls_.find((int)a); if (i == o.vpls_.end()) return (uint32_t)-411; const Vpl& v = i->second;
              const uint32_t w[5] = {v.attr, v.option, (uint32_t)v.tam, (uint32_t)v.livre, (uint32_t)o.esperando(EspVpl, (int)a, false).size()}; for (uint32_t k = 0; k < 5; k++) o.w32(b + 4 * k, w[k]); return 0;),
    };
    vp[8] = vp[7], vp[12] = vp[11];
    libs_.push_back({"thvpool", vp});
    static const auto fpl_por = [](Fpl& v) -> uint32_t {
        for (uint32_t k = 0; k < v.n; k++) if (!v.usado[k]) { v.usado[k] = true; return v.base + k * v.tam; }
        return 0;
    };
    std::map<int, Func> fp = {
        F(4, const uint32_t at = o.r32(a), t = (o.r32(a + 8) + 3) & ~3u, n = o.r32(a + 12); if (at & ~0x201u) return (uint32_t)-401; const uint32_t m = t && n && n < kIopRam / t ? o.alocar(t * n, at >> 9 & 1) : 0; if (!m) return (uint32_t)-400;
             const int id = o.ids_++; o.fpls_[id] = {at, o.r32(a + 4), m, t, n, std::vector<bool>(n)}; return (uint32_t)id;),
        F(5, const auto i = o.fpls_.find((int)a); if (i == o.fpls_.end()) return (uint32_t)-412; for (Th* t : o.esperando(EspFpl, (int)a, false)) o.acordar(*t, (uint32_t)-425); o.liberar(i->second.base); o.fpls_.erase(i); return 0;),
        F(6, const auto i = o.fpls_.find((int)a); if (i == o.fpls_.end()) return (uint32_t)-412; if (const uint32_t m = fpl_por(i->second)) return m; if (o.em_irq_) return (uint32_t)-100; return o.esperar(EspFpl, (int)a);),
        F(7, const auto i = o.fpls_.find((int)a); if (i == o.fpls_.end()) return (uint32_t)-412; const uint32_t m = fpl_por(i->second); return m ? m : (uint32_t)-400;),
        F(9, const auto i = o.fpls_.find((int)a); if (i == o.fpls_.end()) return (uint32_t)-412; Fpl& v = i->second; const uint32_t k = (b - v.base) / v.tam; if (b < v.base || k >= v.n || !v.usado[k]) return (uint32_t)-428;
             const auto e = o.esperando(EspFpl, (int)a, v.attr & 1); if (!e.empty()) o.acordar(*e[0], b); else v.usado[k] = false; return 0;),
        F(11, const auto i = o.fpls_.find((int)a); if (i == o.fpls_.end()) return (uint32_t)-412; const Fpl& v = i->second;
              const uint32_t w[6] = {v.attr, v.option, v.tam, v.n, (uint32_t)std::count(v.usado.begin(), v.usado.end(), false), (uint32_t)o.esperando(EspFpl, (int)a, false).size()}; for (uint32_t k = 0; k < 6; k++) o.w32(b + 4 * k, w[k]); return 0;),
    };
    fp[8] = fp[7], fp[12] = fp[11];
    libs_.push_back({"thfpool", fp});

    // ---- interrupções
    libs_.push_back({"intrman", {
        F(4, if (a >= 64) return (uint32_t)-101; if (o.trat_[a].tem && (o.trat_[a].f || false)) return (uint32_t)-104; o.trat_[a] = {c, d, b, c != 0}; return 0;),
        F(5, if (a >= 64) return (uint32_t)-101; if (!o.trat_[a].tem) return (uint32_t)-105; o.trat_[a] = {}; return 0;),
        F(6, if ((a & 0xFF) >= 64) return (uint32_t)-101; o.irq_masc_ |= 1ull << (a & 63); return 0;),
        F(7, if ((a & 0xFF) >= 64) return (uint32_t)-101; const bool l = o.irq_masc_ >> (a & 63) & 1; if (b) o.w32(b, l ? a & 0xFF : (uint32_t)-103); o.irq_masc_ &= ~(1ull << (a & 63)); return l ? 0 : (uint32_t)-103;),
        F(8, const bool l = o.irq_on_; o.irq_on_ = false; return l ? 0 : (uint32_t)-102;),
        F(9, o.irq_on_ = true; return 0;),
        F(14, o.empilhar(TrFimModulo, a, b, c, d); return 0;),
        F(15, return 0;), F(16, return 0;),
        F(17, const bool l = o.irq_on_; if (a) o.w32(a, l); o.irq_on_ = false; return l ? 0 : (uint32_t)-102;),
        F(18, o.irq_on_ = a != 0; return 0;),
        F(23, return o.em_irq_ ? 1 : 0;),
        F(24, return 1;),
        F(25, return 0;), F(28, return 0;), F(30, return 0;),
    }});
    libs_.push_back({"excepman", {F(4, return 0;), F(5, return 0;), F(6, return 0;), F(7, return 0;), F(8, return 0;)}});
    libs_.push_back({"vblank", {
        F(4, return o.esperar(EspVblank, 0);), F(5, return o.esperar(EspVblank, 1);), F(6, return o.esperar(EspVblank, 0);), F(7, return o.esperar(EspVblank, 1);),
        F(8, for (auto& v : o.vbl_[a & 1]) if (!v.tem) { v = {c, d, b, true}; return 0; } return (uint32_t)-400;),
        F(9, for (auto& v : o.vbl_[a & 1]) if (v.tem && v.f == b) { v = {}; return 0; } return (uint32_t)-105;),
    }});
    libs_.push_back({"timrman", {
        F(4, for (int k : {5, 4, 3, 2, 0, 1}) { if (o.rel_[k].usado) continue; const bool grande = k >= 3; if ((b == 32) != grande) continue; if (c > 1 && !(k == 2 && c == 8) && k < 4) continue;
             if (a != 1 && !(a == 4 && (k == 1 || k == 3)) && !(a == 2 && k == 0)) continue; o.rel_[k] = {}; o.rel_[k].usado = true; return (uint32_t)(k + 1); } return (uint32_t)-150;),
        F(6, if (a < 1 || a > 6) return (uint32_t)-151; o.rel_[a - 1] = {}; return 0;),
        F(7, if (a < 1 || a > 6) return 0; Relogio& r = o.rel_[a - 1]; r.modo = b; r.base = 0; r.desde = o.agora(); r.passou = false; return 0;),
        F(8, if (a < 1 || a > 6) return 0; const uint32_t v = o.rel_[a - 1].modo; o.rel_[a - 1].modo &= ~0x1800u; return v;),
        F(9, if (a < 1 || a > 6) return 0; o.rel_[a - 1].base = b; o.rel_[a - 1].desde = o.agora(); o.rel_[a - 1].passou = false; return 0;),
        F(10, return a < 1 || a > 6 ? 0 : o.contagem((int)a - 1);),
        F(11, if (a < 1 || a > 6) return 0; Relogio& r = o.rel_[a - 1]; r.base = o.contagem((int)a - 1); r.desde = o.agora(); r.alvo = b; r.passou = false; return 0;),
        F(12, return a < 1 || a > 6 ? 0 : o.rel_[a - 1].alvo;),
        F(16, return a < 1 || a > 6 ? (uint32_t)-151 : (uint32_t)linha_relogio((int)a - 1);),
        F(20, if (a < 1 || a > 6) return (uint32_t)-151; Relogio& r = o.rel_[a - 1]; r.alvo = b; r.f_alvo = c; r.a_alvo = d; return 0;),
        F(21, if (a < 1 || a > 6) return (uint32_t)-151; o.rel_[a - 1].f_volta = b; o.rel_[a - 1].a_volta = c; return 0;),
        F(22, if (a < 1 || a > 6) return (uint32_t)-151; Relogio& r = o.rel_[a - 1]; const uint32_t pre = d == 8 ? (a == 3 ? 0x200 : 0x2000) : d == 16 ? 0x4000 : d == 256 ? 0x6000 : 0; r.modo = pre | (b != 1 ? 0x100 : 0) | c; return 0;),
        F(23, if (a < 1 || a > 6) return (uint32_t)-151; Relogio& r = o.rel_[a - 1]; r.base = 0; r.desde = o.agora(); r.passou = false; r.modo |= (r.f_alvo ? 0x58 : 0) | (r.f_volta ? 0x60 : 0); return 0;),
        F(24, if (a < 1 || a > 6) return (uint32_t)-151; o.rel_[a - 1].modo &= ~0x78u; return 0;),
    }});

    // ---- memória
    libs_.push_back({"sysmem", {
        F(4, return o.alocar(b, a, c);), F(5, return o.liberar(a) ? 0 : (uint32_t)-1;), F(6, return kIopRam;), F(7, return o.memoria_livre(true);), F(8, return o.memoria_livre(false);),
        F(9, for (auto& [x, t] : o.mem_) if (a >= x && a < x + t) return x; return (uint32_t)-1;), F(10, for (auto& [x, t] : o.mem_) if (a >= x && a < x + t) return t; return (uint32_t)-1;),
        F(14, int n = 1; o.elo.texto(o.formatar(a, [&] { return o.A(n++); })); return 0;), F(15, return 0;),
    }});
    std::map<int, Func> hp = {
        F(4, return o.alocar(256);), F(5, o.liberar(a); return 0;), F(6, (void)a; return o.alocar(b);), F(7, return o.liberar(b) ? 0 : (uint32_t)-1;), F(8, return o.memoria_livre(false);), F(11, return 0;), F(15, return 0;),
    };
    libs_.push_back({"heaplib", hp});
    libs_.push_back({"loadcore", {
        F(3, return 0x1800;), F(4, if (o.c_.exec) o.c_.exec->esquecer_tudo(); return 0;), F(5, return 0;),
        F(6, char n[9] = {}; std::memcpy(n, o.p(a + 12), 8); const std::string s = n; if (o.exportadas_.count(s)) return (uint32_t)-1; for (auto& l : o.libs_) if (l.nome == s && !l.f.empty()) return 0; o.exportadas_[s] = a;
             return 0;),
        F(7, char n[9] = {}; std::memcpy(n, o.p(a + 12), 8); o.exportadas_.erase(n); return 0;),
        F(8, o.ligar_importacoes(a, a + b); return 0;), F(9, return 0;), F(10, return 0;), F(11, char n[9] = {}; std::memcpy(n, o.p(a), 8); const auto i = o.exportadas_.find(n); return i == o.exportadas_.end() ? 0 : i->second + 20;),
        F(12, return 0;), F(13, return 0;), F(14, return 0;), F(15, return 0;), F(16, return 0;), F(17, return 0;), F(20, return 0;), F(21, return 0;), F(26, return 0;), F(27, return 0;),
    }});
    // Os canais de DMA do IOP pelas funções do dmacman: os mesmos registradores.
    static const auto canal = [](uint32_t c) { return c < 7 ? 0x1F801080 + 16 * c : 0x1F801500 + 16 * (c - 7); };
    std::map<int, Func> dm = {
        F(4, if (a < 13) o.esc_chip(canal(a), b, 32); return 0;), F(5, return a < 13 ? o.ler_chip(canal(a), 32) : 0;),
        F(6, if (a < 13) o.esc_chip(canal(a) + 4, b, 32); return 0;), F(7, return a < 13 ? o.ler_chip(canal(a) + 4, 32) : 0;),
        F(8, if (a < 13) o.esc_chip(canal(a) + 8, b, 32); return 0;), F(9, return a < 13 ? o.ler_chip(canal(a) + 8, 32) : 0;),
        F(10, if (a < 13) o.esc_chip(canal(a) + 12, b, 32); return 0;), F(11, return a < 13 ? o.ler_chip(canal(a) + 12, 32) : 0;),
        F(12, return 0;), F(13, return 0;), F(14, o.esc_chip(0x1F8010F0, a, 32); return 0;), F(15, return o.ler_chip(0x1F8010F0, 32);),
        F(16, o.esc_chip(0x1F801570, a, 32); return 0;), F(17, return o.ler_chip(0x1F801570, 32);), F(18, o.reg_dpcr_[2] = a; return 0;), F(19, return o.reg_dpcr_[2];),
        F(20, o.esc_chip(0x1F8010F4, a, 32); return 0;), F(21, return o.ler_chip(0x1F8010F4, 32);), F(22, o.esc_chip(0x1F801574, a, 32); return 0;), F(23, return o.ler_chip(0x1F801574, 32);),
        F(24, return 0;), F(25, return 0;), F(26, return 0;), F(27, return 1;),
        F(28, if (a > 12 || a == 6) return 0; const uint32_t e = canal(a); o.esc_chip(e, b & 0xFFFFFF, 32); o.esc_chip(e + 4, (c & 0xFFFF) | d << 16, 32); const uint32_t para = o.A(4);
              o.esc_chip(e + 8, (para & 1) | 0x200 | (para ? 0 : 0x40000000), 32); return 1;),
        F(32, if (a > 12 || a == 6) return 0; o.esc_chip(canal(a) + 8, o.ler_chip(canal(a) + 8, 32) | 0x01000000, 32); return 0;),
        F(33, return 0;), F(34, return 0;), F(35, return 0;),
    };
    libs_.push_back({"dmacman", dm});
    std::map<int, Func> ss;   // tempos do barramento: nada depende deles aqui
    for (int k = 4; k < 18; k++) ss[k] = [](I&) -> uint32_t { return 0; };
    libs_.push_back({"ssbusc", ss});
    libs_.push_back({"modload", {
        F(6, Modulo* m; return (uint32_t)o.carregar_por_nome(o.texto(a), m);),
        F(7, const std::string n = o.texto(a); Modulo* m; const int id = o.carregar_por_nome(n, m); if (!m) { if (d && id > 0) o.w32(d, 0); return (uint32_t)id; }
             std::vector<std::string> v = {n}; for (uint32_t k = 0; k < b;) { v.push_back(o.texto(c + k)); k += (uint32_t)v.back().size() + 1; } return o.comecar_aqui(*m, v, d);),
        F(5, Modulo* m; return (uint32_t)o.carregar_por_nome(o.texto(a), m);),
        F(8, const auto i = o.mods_.find((int)a); if (i == o.mods_.end()) return (uint32_t)-202; if (!i->second.entrada) { if (o.A(4)) o.w32(o.A(4), 0); return a; } std::vector<std::string> v = {o.texto(b)};
             for (uint32_t k = 0; k < c;) { v.push_back(o.texto(d + k)); k += (uint32_t)v.back().size() + 1; } return o.comecar_aqui(i->second, v, o.A(4));),
        F(9, std::vector<uint8_t> v(o.p(a), o.ram_ + kIopRam); Modulo* m; return o.recusar_ou_rodar(v, "memória", m);),
        F(10, std::vector<uint8_t> v(o.p(a), o.ram_ + kIopRam); Modulo* m; return o.recusar_ou_rodar(v, "memória", m);),
        F(16, uint32_t n = 0; for (const auto& [k, m] : o.mods_) if (n < b) o.w32(a + 4 * n++, (uint32_t)k); if (c) o.w32(c, (uint32_t)o.mods_.size()); return n;),
        F(17, const auto i = o.mods_.find((int)a); if (i == o.mods_.end()) return (uint32_t)-202; const Modulo& m = i->second; char n[28] = {}; std::memcpy(n, m.nome.data(), std::min<size_t>(m.nome.size(), 27)); std::memcpy(o.p(b), n, 28);
              const uint32_t w[8] = {0x101, 0, a, m.entrada, m.gp, m.base, m.tam, 0}; for (uint32_t k = 0; k < 8; k++) o.w32(b + 28 + 4 * k, w[k]); o.escrita_externa(b, 60); return 0;),
        F(20, if (!o.mods_.count((int)a)) return (uint32_t)-202; if (o.A(4)) o.w32(o.A(4), 0); return a;),
        F(21, const auto i = o.mods_.find((int)a); if (i == o.mods_.end()) return (uint32_t)-202; if (i->second.base) o.liberar(i->second.base); o.mods_.erase(i); return a;),
        F(22, return (uint32_t)o.procurar_modulo(o.texto(a));),
        F(24, return 0;), F(25, return 0;), F(26, return 0;), F(27, return 0;), F(28, return 0;), F(29, return 0;), F(30, return 0;),
        F(12, return 0;), F(13, return 0;), F(15, return 0;),
    }});

    // ---- texto e C
    libs_.push_back({"stdio", {
        F(4, int n = 1; const std::string s = o.formatar(a, [&] { return o.A(n++); }); o.elo.texto(s); return (uint32_t)s.size();), F(5, return (uint32_t)-1;),
        F(6, o.elo.texto(std::string(1, (char)a)); return a;), F(7, o.elo.texto(o.texto(a) + "\n"); return 0;),
        F(9, int n = 2; const std::string s = o.formatar(b, [&] { return o.A(n++); }); o.elo.texto(s); return (uint32_t)s.size();), F(14, uint32_t v = c; o.elo.texto(o.formatar(b, [&] { v += 4; return o.r32(v - 4); })); return 0;),
    }});
    static const auto por = [](I& o, uint32_t e, const std::string& s) { std::memcpy(o.p(e), s.c_str(), s.size() + 1); o.escrita_externa(e, (uint32_t)s.size() + 1); };
    static const auto cmp = [](int v) { return v < 0 ? ~0u : v > 0 ? 1u : 0u; };
    static const auto tok = [](I& o, uint32_t s, uint32_t sep, uint32_t& pos) -> uint32_t {
        if (!s) s = pos;
        if (!s) return 0;
        const std::string x = o.texto(sep);
        while (*o.p(s) && x.find((char)*o.p(s)) != std::string::npos) s++;
        if (!*o.p(s)) { pos = 0; return 0; }
        const uint32_t ini = s;
        while (*o.p(s) && x.find((char)*o.p(s)) == std::string::npos) s++;
        if (*o.p(s)) o.w8(s, 0), pos = s + 1;
        else pos = 0;
        return ini;
    };
    libs_.push_back({"sysclib", {
        F(4, for (uint32_t k = 0; k < 8; k++) o.w32(a + 12 + 4 * k, o.R()[16 + k]); o.w32(a, o.R()[31]); o.w32(a + 4, o.R()[29]); o.w32(a + 8, o.R()[30]); o.w32(a + 44, o.R()[28]); return 0;),
        F(5, for (uint32_t k = 0; k < 8; k++) o.R()[16 + k] = o.r32(a + 12 + 4 * k); o.c_.ctx.pc = o.R()[31] = o.r32(a); o.R()[29] = o.r32(a + 4); o.R()[30] = o.r32(a + 8); o.R()[28] = o.r32(a + 44); return b;),
        F(6, return (uint32_t)std::toupper((int)(a & 0xFF));), F(7, return (uint32_t)std::tolower((int)(a & 0xFF));), F(8, return *o.p(0x1000 + (a & 0xFF));), F(9, return 0x1000;),
        F(10, for (uint32_t k = 0; k < c; k++) if (*o.p(a + k) == (b & 0xFF)) return a + k; return 0;),
        F(11, return cmp(std::memcmp(o.p(a), o.p(b), std::min(c, kIopRam)));),
        F(12, std::memmove(o.p(a), o.p(b), std::min(c, kIopRam - (a & (kIopRam - 1)))); o.escrita_externa(a, c); o.c_.ctx.ciclos += c / 2; return a;),
        F(13, std::memmove(o.p(a), o.p(b), std::min(c, kIopRam - (a & (kIopRam - 1)))); o.escrita_externa(a, c); o.c_.ctx.ciclos += c / 2; return a;),
        F(14, std::memset(o.p(a), (int)b, std::min(c, kIopRam - (a & (kIopRam - 1)))); o.escrita_externa(a, c); o.c_.ctx.ciclos += c / 4; return a;),
        F(15, return cmp(std::memcmp(o.p(a), o.p(b), std::min(c, kIopRam)));), F(16, std::memmove(o.p(b), o.p(a), std::min(c, kIopRam - (b & (kIopRam - 1)))); o.escrita_externa(b, c); return 0;),
        F(17, std::memset(o.p(a), 0, std::min(b, kIopRam - (a & (kIopRam - 1)))); o.escrita_externa(a, b); return 0;),
        F(19, int n = 2; const std::string s = o.formatar(b, [&] { return o.A(n++); }); por(o, a, s); return (uint32_t)s.size();),
        F(20, por(o, a + (uint32_t)o.texto(a).size(), o.texto(b)); return a;),
        F(21, for (uint32_t k = a;; k++) { if (*o.p(k) == (b & 0xFF)) return k; if (!*o.p(k)) return 0; }),
        F(22, if (!a || !b) return a == b ? 0 : a ? 1u : ~0u; return cmp(o.texto(a).compare(o.texto(b)));),
        F(23, if (!a || !b) return 0; por(o, a, o.texto(b)); return a;), F(24, const std::string s = o.texto(a); const size_t k = s.find_first_of(o.texto(b)); return (uint32_t)(k == std::string::npos ? s.size() : k);),
        F(25, for (uint32_t k = a;; k++) { if (*o.p(k) == (b & 0xFF)) return k; if (!*o.p(k)) return 0; }),
        F(26, const size_t k = o.texto(a).rfind((char)b); return k == std::string::npos ? 0 : a + (uint32_t)k;), F(27, return a ? (uint32_t)o.texto(a).size() : 0;),
        F(28, por(o, a + (uint32_t)o.texto(a).size(), o.texto(b).substr(0, c)); return a;), F(29, if (!a || !b) return a == b ? 0 : a ? 1u : ~0u; return cmp(o.texto(a).substr(0, c).compare(o.texto(b).substr(0, c)));),
        F(30, const std::string s = o.texto(b); for (uint32_t k = 0; k < c && k < kIopRam; k++) *o.p(a + k) = k < s.size() ? (uint8_t)s[k] : 0; o.escrita_externa(a, c); return a;),
        F(31, const size_t k = o.texto(a).find_first_of(o.texto(b)); return k == std::string::npos ? 0 : a + (uint32_t)k;), F(32, const size_t k = o.texto(a).rfind((char)b); return k == std::string::npos ? 0 : a + (uint32_t)k;),
        F(33, const std::string s = o.texto(a); const size_t k = s.find_first_not_of(o.texto(b)); return (uint32_t)(k == std::string::npos ? s.size() : k);),
        F(34, const size_t k = o.texto(a).find(o.texto(b)); return k == std::string::npos ? 0 : a + (uint32_t)k;), F(35, return tok(o, a, b, o.strtok_);),
        F(36, const std::string s = o.texto(a); char* f; const long v = std::strtol(s.c_str(), &f, (int)c); if (b) o.w32(b, a + (uint32_t)(f - s.c_str())); return (uint32_t)v;),
        F(38, const std::string s = o.texto(a); char* f; const unsigned long v = std::strtoul(s.c_str(), &f, (int)c); if (b) o.w32(b, a + (uint32_t)(f - s.c_str())); return (uint32_t)v;),
        F(40, std::memmove(o.p(a), o.p(b), std::min(c & ~3u, kIopRam - (a & (kIopRam - 1)))); o.escrita_externa(a, c); return a;), F(41, for (uint32_t k = 0; k + 4 <= c; k += 4) o.w32(a + k, b); return a;),
        F(42, uint32_t v = c; const std::string s = o.formatar(b, [&] { v += 4; return o.r32(v - 4); }); por(o, a, s); return (uint32_t)s.size();),
        F(43, uint32_t q = o.r32(c); const uint32_t r = tok(o, a, b, q); o.w32(c, q); return r;),
    }});

    // ---- arquivos
    std::map<int, Func> io = {
        F(4, return (uint32_t)o.elo.abrir(o.texto(a), (int)b);), F(5, return (uint32_t)o.elo.fechar((int)a);),
        F(6, const uint32_t n = std::min(c, kIopRam - (b & (kIopRam - 1))); const int r = o.elo.ler((int)a, o.p(b), n); o.escrita_externa(b, n); return (uint32_t)r;),
        F(7, if (a == 1 || a == 2) { o.elo.texto(std::string(reinterpret_cast<char*>(o.p(b)), std::min(c, 4096u))); return c; } return (uint32_t)o.elo.escrever((int)a, o.p(b), std::min(c, kIopRam - (b & (kIopRam - 1))));),
        F(8, return (uint32_t)o.elo.andar((int)a, (int)b, (int)c);), F(20, return 0;), F(21, return 0;),
        F(9, return (uint32_t)-5;), F(10, return (uint32_t)-5;), F(11, return (uint32_t)-5;), F(12, return (uint32_t)-5;), F(13, return (uint32_t)-5;), F(14, return (uint32_t)-5;), F(15, return (uint32_t)-5;),
        F(16, const int f = o.elo.abrir(o.texto(a), 1); if (f < 0) return (uint32_t)f; const int n = o.elo.andar(f, 0, 2); o.elo.fechar(f);
              for (uint32_t k = 0; k < 16; k++) o.w32(b + 4 * k, k == 0 ? 0x21FF : k == 2 ? (uint32_t)n : 0); return 0;), F(17, return 0;), F(18, return (uint32_t)-5;),
    };
    libs_.push_back({"ioman", io});
    libs_.push_back({"iomanx", io});
    libs_.push_back({"iomanX", io});

    // ---- SIF
    static const auto dma = [](I& o, uint32_t l, uint32_t n) -> uint32_t {
        for (uint32_t k = 0; k < n && k < 64; k++, l += 16) o.copiar_ee(o.r32(l + 4), o.r32(l), (o.r32(l + 8) + 15) & ~15u);
        return 1;
    };
    libs_.push_back({"sifman", {
        F(4, return 0;), F(5, return 0;), F(6, return 0;), F(7, return dma(o, a, b);), F(8, return ~0u;), F(9, return dma(o, a, 1);), F(10, return 0;), F(11, return 0;), F(29, return 1;),
        F(32, const uint32_t r = dma(o, a, b); if (c) o.chamar(c, d); return r;), F(21, return 0;), F(22, return 0;), F(23, return 0x70000;), F(24, return 0;), F(25, return 0;), F(26, return 0;), F(27, return 0;),
    }});
    static const auto soltar = [](I& o, uint32_t s) { o.w32(s + 60, 0); };
    std::map<int, Func> sc = {
        F(4, return 0;), F(5, return 0;), F(6, return a < 32 ? o.sreg[a] : 0;), F(7, if (a < 32) o.sreg[a] = b; return 0;), F(8, return 0;), F(9, return 0;),
        F(10, o.cmds_[a] = {b, c}; return 0;), F(11, o.cmds_.erase(a); return 0;), F(12, return o.enviar(a, b, c, d, o.A(4), o.A(5));),
        F(14, return 0;), F(15, o.falta("IOP: RPC do IOP para o EE"); return (uint32_t)-1;), F(16, return (uint32_t)-1;),
        F(17, o.w32(a, b); o.w32(a + 4, c); o.w32(a + 8, d); o.w32(a + 16, o.A(4)); o.w32(a + 20, o.A(5)); const uint32_t q = o.A(6); o.w32(a + 64, q); o.w32(a + 56, 0); o.w32(a + 60, 0);
              uint32_t s = o.r32(q + 8); if (!s) o.w32(q + 8, a); else { while (o.r32(s + 56)) s = o.r32(s + 56); o.w32(s + 56, a); } return 0;),
        F(18, return 0;),
        F(19, o.w32(a, b); for (uint32_t k = 1; k < 6; k++) o.w32(a + 4 * k, 0); if (std::find(o.filas_rpc_.begin(), o.filas_rpc_.end(), a) == o.filas_rpc_.end()) o.filas_rpc_.push_back(a); return 0;),
        F(20, const uint32_t s = o.r32(a + 12); o.w32(a + 4, s != 0); if (s) o.w32(a + 12, o.r32(s + 60)); soltar(o, s ? s : 0x1300); return s;),
        F(21, o.empilhar(TrFimRpc, o.r32(a + 4), o.r32(a + 36), o.r32(a + 8), o.r32(a + 12), a); return 0;),
        F(22, o.c_.ctx.pc = o.pc_chamada_; const uint32_t s = o.r32(a + 12); if (!s) { o.sem_ret_ = true; o.w32(a + 4, 0); return o.esperar(EspRpc, (int)a); }
              o.w32(a + 4, 1); o.w32(a + 12, o.r32(s + 60)); o.w32(s + 60, 0); o.empilhar(TrFimRpc, o.r32(s + 4), o.r32(s + 36), o.r32(s + 8), o.r32(s + 12), s); return 0;),
        F(24, uint32_t q = b + 8; for (uint32_t s = o.r32(q), n = 0; s && n < 256; q = s + 56, s = o.r32(q), n++) if (s == a) { o.w32(q, o.r32(a + 56)); return a; } return 0;),
        F(25, std::erase(o.filas_rpc_, a); return a;), F(26, return 0;), F(27, return 0;),
        F(23, return (uint32_t)-1;), F(28, const uint32_t r = o.enviar(a, b, c, d, o.A(4), o.A(5)); if (o.A(6)) o.chamar(o.A(6), o.A(7)); return r;),
    };
    sc[13] = sc[12], sc[29] = sc[28];
    libs_.push_back({"sifcmd", sc});
#undef F
}
}  // namespace rhemu::ps2
