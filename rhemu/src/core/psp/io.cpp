// RH-Emu — PSP: arquivos (S5, D-87).
#include "io.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <filesystem>

namespace fs = std::filesystem;

namespace rhemu::psp {

namespace {
enum : uint32_t { FLe = 1, FEsc = 2, FAnexa = 0x100, FCria = 0x200, FZera = 0x400, FExcl = 0x800 };

fs::path de(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string para(const fs::path& c) {
    const auto u = c.u8string();
    return {u.begin(), u.end()};
}
FILE* abrir_c(const std::string& c, const char* modo) {
#if defined(_WIN32)
    const std::wstring m(modo, modo + std::strlen(modo));
    return _wfopen(de(c).c_str(), m.c_str());
#else
    return std::fopen(c.c_str(), modo);
#endif
}
void ir(FILE* f, uint64_t p) {
#if defined(_WIN32)
    _fseeki64(f, (long long)p, SEEK_SET);
#else
    fseeko(f, (off_t)p, SEEK_SET);
#endif
}
bool igual(const std::string& a, const std::string& b) { return leitor::maiusculas(a) == leitor::maiusculas(b); }
std::vector<std::string> partes(const std::string& rel) {
    std::vector<std::string> v;
    std::string x;
    for (char ch : rel + "/") {
        if (ch != '/' && ch != '\\') { x += ch; continue; }
        if (x == "..") { if (!v.empty()) v.pop_back(); }
        else if (!x.empty() && x != ".") v.push_back(x);
        x.clear();
    }
    return v;
}
int64_t hora_de(const fs::path& c) {
    std::error_code ec;
    const auto t = fs::last_write_time(c, ec);
    if (ec) return 0;
    const auto d = t - fs::file_time_type::clock::now();
    return (int64_t)std::time(nullptr) + std::chrono::duration_cast<std::chrono::seconds>(d).count();
}
void esc_hora(Psp& p, uint32_t e, int64_t t) {
    const std::time_t q = (std::time_t)t;
    std::tm m{};
    if (const std::tm* g = std::gmtime(&q)) m = *g;
    const int v[6] = {m.tm_year + 1900, m.tm_mon + 1, m.tm_mday, m.tm_hour, m.tm_min, m.tm_sec};
    for (uint32_t i = 0; i < 6; i++) p.w16(e + 2 * i, (uint16_t)v[i]);
    p.w32(e + 12, 0);
}
void esc_stat(Psp& p, uint32_t e, bool pasta, bool umd, uint64_t tam, int64_t hora, uint32_t lba) {
    if (!p.valido(e, 88)) return;
    std::memset(p.ptr(e, 64), 0, 64);   // os 24 bytes do fim são do jogo; o disco põe neles onde o arquivo começa
    p.w32(e, pasta ? 0x11FF : umd ? 0x216D : 0x21FF);
    p.w32(e + 4, pasta ? 0x10 : 0x20);
    p.w64(e + 8, pasta ? 0 : tam);
    for (uint32_t k = 16; k < 64; k += 16) esc_hora(p, e + k, hora);
    if (umd) p.w32(e + 64, lba);
}
// Tempo de uma leitura ou escrita: o Memory Stick e o UMD de verdade são bem mais lentos; aqui só o bastante para o
// jogo ver as threads trocarem.
uint64_t tempo_io(const Psp& p, uint32_t n) { return (uint64_t)(100 + n / 32) * 222 / (p.disco_rapido ? 4 : 1); }
void ocupar(Psp& p, uint32_t n) {
    if (p.eu() && p.despacho && p.intr && !p.em_intr) p.esperar_ate(EspOcupada, 0, p.t + tempo_io(p, n), false);
}
}  // namespace

Io::~Io() {
    for (auto& a : abertos)
        if (a->f) std::fclose(a->f);
}
void Io::reiniciar(Psp&) {
    for (auto& a : abertos)
        if (a->f) std::fclose(a->f);
    abertos.clear();
    pastas.clear();
    cwd = "ms0:/";
    cb_ms = 0;
}
ArqAberto* Io::achar(int fd) {
    for (auto& a : abertos)
        if (a->fd == fd) return a.get();
    return nullptr;
}
int Io::livre() const {
    for (int k = 3; k < 64; k++) {
        bool usa = false;
        for (auto& a : abertos) usa |= a->fd == k;
        for (auto& a : pastas) usa |= a->fd == k;
        if (!usa) return k;
    }
    return -1;
}
uint32_t Io::separar(Psp&, const std::string& c0, Disp& d, std::string& rel) {
    std::string c = c0;
    const size_t dp = c.find(':');
    if (dp == std::string::npos) c = (c.empty() || c[0] != '/' ? cwd + (cwd.empty() || cwd.back() == '/' ? "" : "/") : cwd.substr(0, cwd.find(':') + 1)) + c;
    const size_t q = c.find(':');
    std::string disp = c.substr(0, q);
    for (char& ch : disp) ch = (char)std::tolower((unsigned char)ch);
    std::string nome = disp;
    while (!nome.empty() && nome.back() >= '0' && nome.back() <= '9') nome.pop_back();
    rel = c.substr(q + 1);
    if (nome == "ms" || nome == "fatms" || nome == "ef" || nome == "fatef") d = Disp::Ms;
    else if (nome == "disc" || nome == "isofs") d = Disp::Umd;
    else if (nome == "umd") d = rel.empty() || rel == "/" ? Disp::UmdCru : Disp::Umd;
    else if (nome == "host") d = Disp::Host;
    else if (nome == "flash") d = Disp::Flash;
    else if (nome == "tty") d = Disp::Tty;
    else if (nome == "emulator" || nome == "kemulator") d = Disp::Emulador;
    else return ErrSemDisp;
    if ((d == Disp::Umd || d == Disp::UmdCru) && !tem_disco) return ErrSemDisp;
    return 0;
}
std::string Io::real(Psp& p, Disp d, const std::string& rel, bool) {
    fs::path b = de(d == Disp::Host ? pasta_host : d == Disp::Flash ? p.pasta_ms + "/../flash" : p.pasta_ms);
    if (d == Disp::Host && pasta_host.empty()) b = de(p.pasta_ms);
    std::error_code ec;
    for (const std::string& x : partes(rel)) {
        fs::path q = b / de(x);
        if (!fs::exists(q, ec))
            for (fs::directory_iterator it(b, ec), fim; !ec && it != fim; it.increment(ec))
                if (igual(para(it->path().filename()), x)) {
                    q = it->path();
                    break;
                }
        b = q;
    }
    return para(b);
}
bool Io::ler_umd(uint32_t lba, uint64_t pos, uint8_t* d, uint32_t n) {
    uint8_t s[2048];
    while (n) {
        const uint32_t o = (uint32_t)(pos % 2048), k = std::min(n, 2048 - o);
        if (!disco.ler_setor(lba + (uint32_t)(pos / 2048), k == 2048 ? d : s)) return false;
        if (k != 2048) std::memcpy(d, s + o, k);
        pos += k, d += k, n -= k;
    }
    return true;
}
uint32_t Io::abrir(Psp& p, const std::string& c, uint32_t fl, std::unique_ptr<ArqAberto>& s) {
    Disp d;
    std::string rel;
    if (const uint32_t e = separar(p, c, d, rel)) return e;
    auto a = std::make_unique<ArqAberto>();
    a->disp = d, a->caminho = c, a->flags = fl;
    if (d == Disp::Tty || d == Disp::Emulador) return s = std::move(a), 0;
    if (d == Disp::UmdCru) {
        a->tam = disco.setores();
        return s = std::move(a), 0;
    }
    if (d == Disp::Umd) {
        unsigned lbn = 0, tam = 0;
        if (std::sscanf(rel.c_str(), "/sce_lbn0x%x_size0x%x", &lbn, &tam) == 2 || std::sscanf(rel.c_str(), "/sce_lbn%x_size%x", &lbn, &tam) == 2) {
            a->lba = lbn, a->tam = tam;
            return s = std::move(a), 0;
        }
        leitor::Disco::Arquivo q;
        std::string limpo;
        for (const auto& x : partes(rel)) limpo += (limpo.empty() ? "" : "/") + x;
        if (fl & FEsc) return ErrSoLeitura;
        if (!disco.achar(limpo, q)) return ErrNoEnt;
        if (q.pasta) return ErrGeral + 0;
        a->lba = q.lba, a->tam = q.tamanho;
        return s = std::move(a), 0;
    }
    const std::string r = real(p, d, rel, fl & FCria);
    std::error_code ec;
    if (fs::is_directory(de(r), ec)) return ErrNoEnt;
    const bool existe = fs::exists(de(r), ec);
    if (!existe && !(fl & FCria)) return ErrNoEnt;
    if (existe && (fl & FCria) && (fl & FExcl)) return ErrExiste;
    if (!existe && !fs::is_directory(de(r).parent_path(), ec)) return ErrNoEnt;
    a->real = r;
    a->f = abrir_c(r, (fl & FEsc) ? (!existe || (fl & FZera) ? "w+b" : "r+b") : "rb");
    if (!a->f && (fl & FEsc)) return ErrPermArq;
    if (!a->f) return ErrNoEnt;
    a->tam = existe && !((fl & FZera) && (fl & FEsc)) ? (uint64_t)fs::file_size(de(r), ec) : 0;
    s = std::move(a);
    return 0;
}
int64_t Io::ler(Psp& p, ArqAberto& f, uint32_t e, uint32_t n) {
    if (f.disp == Disp::Tty) return 0;
    if (f.disp == Disp::UmdCru) {
        const uint32_t k = (uint32_t)std::min<uint64_t>(n, f.tam > f.pos ? f.tam - f.pos : 0);
        uint8_t* d = k ? p.ptr(e, k * 2048) : nullptr;
        if (!d || !ler_umd((uint32_t)f.pos, 0, d, k * 2048)) return 0;
        f.pos += k;
        p.mudou(e, k * 2048);
        return k;
    }
    const uint32_t k = (uint32_t)std::min<uint64_t>(n, f.tam > f.pos ? f.tam - f.pos : 0);
    if (!k) return 0;
    uint8_t* d = p.ptr(e, k);
    if (!d) return (int32_t)ErrEndereco;
    if (f.disp == Disp::Umd) {
        if (!ler_umd(f.lba, f.pos, d, k)) return (int32_t)0x80010005;
    } else {
        ir(f.f, f.pos);
        if (std::fread(d, 1, k, f.f) != k) return (int32_t)0x80010005;
    }
    f.pos += k;
    p.mudou(e, k);
    return k;
}
int64_t Io::escrever(Psp& p, ArqAberto& f, uint32_t e, uint32_t n) {
    const uint8_t* d = n ? p.ptr(e, n) : nullptr;
    if (n && !d) return (int32_t)ErrEndereco;
    if (f.disp == Disp::Tty) return n;
    if (!f.f || !n) return n ? (int32_t)ErrBadf : 0;
    if (f.flags & FAnexa) f.pos = f.tam;
    ir(f.f, f.pos);
    std::fwrite(d, 1, n, f.f);
    std::fflush(f.f);  // o tamanho aparece na hora para quem consulta
    f.pos += n;
    f.tam = std::max(f.tam, f.pos);
    return n;
}
int64_t Io::mover(ArqAberto& f, int64_t o, int w) {
    if (w < 0 || w > 2) return (int32_t)ErrInval;
    const int64_t b = w == 0 ? 0 : w == 1 ? (int64_t)f.pos : (int64_t)f.tam;
    if (b + o < 0 || b + o > 0xFFFFFFFFll) return (int32_t)ErrInvalido;
    f.pos = (uint64_t)(b + o);
    return b + o;
}
uint32_t Io::ler_tudo(Psp& p, const std::string& c, std::vector<uint8_t>& d) {
    std::unique_ptr<ArqAberto> a;
    if (const uint32_t e = abrir(p, c, FLe, a)) return e;
    if (a->tam > (64u << 20)) return ErrMemoria;
    d.resize(a->tam);
    bool ok = true;
    if (a->disp == Disp::Umd) ok = ler_umd(a->lba, 0, d.data(), (uint32_t)d.size());
    else if (a->f) ok = std::fread(d.data(), 1, d.size(), a->f) == d.size();
    if (a->f) std::fclose(a->f);
    return ok ? 0 : (uint32_t)ErrArquivo;
}
bool Io::ler_aberto(Psp& p, int fd, std::vector<uint8_t>& d) {
    ArqAberto* a = achar(fd);
    return a && !ler_tudo(p, a->caminho, d);
}

// ------------------------------------------------------------------ operações em segundo plano
enum : uint8_t { OpLer = 1, OpEscrever, OpMover, OpAbrir, OpFechar };
void Io::evento(Psp& p, int fd) {
    ArqAberto* a = achar(fd);
    if (!a || a->op != 1) return;
    switch (a->tipo) {
        case OpLer: a->res = ler(p, *a, a->oa, a->on); break;
        case OpEscrever: a->res = escrever(p, *a, a->oa, a->on); break;
        case OpMover: a->res = mover(*a, a->oseek, a->whence); break;
        case OpFechar: a->res = 0, a->fechar = true; break;
        default: break;  // OpAbrir: o resultado já está em res
    }
    a->op = 2;
    if (a->cb) p.notificar(a->cb, a->cb_arg);
    // Quem espera recolhe o resultado.
    Thread* m = nullptr;
    for (auto& [id, o] : p.objetos)
        if (o->tipo == ObjThread)
            if (auto* th = static_cast<Thread*>(o.get()); (th->estado & Esperando) && th->esp.tipo == EspIo && (int)th->esp.w[0] == fd) {
                m = th;
                break;
            }
    uint32_t r = 0;
    if (m && colher(p, fd, m->esp.w[1], r)) p.acordar(*m, r);
}
// Entrega a quem esperava o resultado de um pedido que acabou. Falso = ainda está em andamento.
bool Io::colher(Psp& p, int fd, uint32_t pr, uint32_t& r) {
    ArqAberto* a = achar(fd);
    if (!a) return r = ErrApagada, true;
    if (a->op == 1) return false;
    if (!a->op) return r = ErrSemAsync, true;       // outra thread recolheu antes
    if (p.valido(pr, 8)) p.w64(pr, (uint64_t)a->res);
    a->op = 0, r = 0;
    if (a->fechar) {
        if (a->f) std::fclose(a->f);
        abertos.erase(std::find_if(abertos.begin(), abertos.end(), [&](auto& x) { return x.get() == a; }));
    }
    return true;
}
void Io::arq(Psp& p, Arq& a) {
    a.v(cwd), a.v(cb_ms);
    uint32_t n = (uint32_t)abertos.size();
    a.v(n);
    if (a.lendo) {
        const auto pasta = cwd;
        const int cb = cb_ms;
        reiniciar(p), cwd = pasta, cb_ms = cb;
    }
    for (uint32_t i = 0; i < n && a.ok; i++) {
        ArqAberto t;
        ArqAberto& x = a.lendo ? t : *abertos[i];
        a.vs(x.fd, x.caminho, x.flags, x.pos, x.op, x.tipo, x.oa, x.on, x.oseek, x.whence, x.res, x.fechar, x.cb, x.cb_arg);
        if (!a.lendo) continue;
        std::unique_ptr<ArqAberto> novo;
        if (abrir(p, t.caminho, t.flags & ~(FZera | FExcl), novo)) novo = std::make_unique<ArqAberto>(), novo->disp = Disp::Tty;
        novo->fd = t.fd, novo->caminho = t.caminho, novo->flags = t.flags, novo->pos = t.pos, novo->op = t.op, novo->tipo = t.tipo;
        novo->oa = t.oa, novo->on = t.on, novo->oseek = t.oseek, novo->whence = t.whence, novo->res = t.res, novo->fechar = t.fechar;
        novo->cb = t.cb, novo->cb_arg = t.cb_arg;
        abertos.push_back(std::move(novo));
    }
    // Pastas abertas não atravessam o estado salvo: o jogo recebe "fim da lista".
    if (a.lendo) pastas.clear();
}

namespace {

ArqAberto* fd_ok(Psp& p, bool ocupado = true) {
    ArqAberto* a = p.io->achar(p.s(0));
    if (!a) return p.ret(ErrBadf), nullptr;
    if (ocupado && a->op) return p.ret(ErrAsyncOcupado), nullptr;
    return a;
}
void fechar(Psp& p, ArqAberto* a) {
    if (a->f) std::fclose(a->f);
    p.desmarcar(EvIo, a->fd);
    const int fd = a->fd;
    auto& v = p.io->abertos;
    v.erase(std::find_if(v.begin(), v.end(), [&](auto& x) { return x.get() == a; }));
    std::vector<int> ids;
    for (auto& [id, o] : p.objetos)
        if (o->tipo == ObjThread)
            if (auto* th = static_cast<Thread*>(o.get()); (th->estado & Esperando) && th->esp.tipo == EspIo && (int)th->esp.w[0] == fd) ids.push_back(id);
    for (int id : ids) p.acordar(*p.thread(id), ErrApagada);
}
void agendar(Psp& p, ArqAberto& a, uint8_t tipo, uint32_t n) {
    a.op = 1, a.tipo = tipo;
    p.marcar(p.t + tempo_io(p, n), EvIo, a.fd);
    p.ret(0);
}
void abrir_fd(Psp& p, bool async) {
    if (!p.a(0)) return p.ret(ErrInvalido);
    if (p.em_intr) return p.ret(ErrContexto);
    if (!p.despacho || !p.intr) return p.ret(~0u);
    const int fd = p.io->livre();
    if (fd < 0) return p.ret(ErrMFile);
    std::unique_ptr<ArqAberto> a;
    const uint32_t e = p.io->abrir(p, p.txt(p.a(0)), p.a(1), a);
    if (e && (!async || e == ErrSemDisp)) return p.ret(e), ocupar(p, 0);
    if (!a) a = std::make_unique<ArqAberto>();
    a->fd = fd;
    if (async) {
        a->res = e ? (int32_t)e : fd, a->fechar = e != 0;
        agendar(p, *a, OpAbrir, 0);
    }
    p.io->abertos.push_back(std::move(a));
    p.ret((uint32_t)fd);
    if (!async) ocupar(p, 0);
}
bool conferir_faixa(Psp& p) {
    if (p.s(2) < 0) return p.ret(ErrEndereco), false;
    if (!p.a(1)) return p.ret(ErrInvalido), false;
    if (p.a(1) >> 31) return p.ret(ErrEndereco), false;
    return true;
}
void ler_fd(Psp& p, bool async) {
    const int fd = p.s(0);
    if (fd == 0) return p.ret(0);
    ArqAberto* a = fd_ok(p);
    if (!a) return;
    if (!(a->flags & FLe) && a->disp != Disp::UmdCru) return p.ret(ErrBadf);
    if (!conferir_faixa(p)) return;
    const uint32_t n = p.a(2), bytes = a->disp == Disp::UmdCru ? n * 2048 : n;
    if (async) return a->oa = p.a(1), a->on = n, agendar(p, *a, OpLer, bytes);
    const int64_t r = p.io->ler(p, *a, p.a(1), n);
    p.ret((uint32_t)r);
    ocupar(p, r > 0 ? bytes : 0);
}
void escrever_fd(Psp& p, bool async) {
    const int fd = p.s(0);
    if (fd == 1 || fd == 2) {
        const uint32_t n = p.a(2);
        if (const uint8_t* d = n ? p.ptr(p.a(1), n) : nullptr) p.tty.append(reinterpret_cast<const char*>(d), n);
        return p.ret(n);
    }
    ArqAberto* a = fd_ok(p);
    if (!a) return;
    if (!(a->flags & FEsc)) return p.ret(ErrBadf);
    if (!conferir_faixa(p)) return;
    if (async) return a->oa = p.a(1), a->on = p.a(2), agendar(p, *a, OpEscrever, p.a(2));
    p.ret((uint32_t)p.io->escrever(p, *a, p.a(1), p.a(2)));
    ocupar(p, p.a(2));
}
void mover_fd(Psp& p, bool largo, bool async) {
    ArqAberto* a = p.io->achar(p.s(0));
    const int64_t o = largo ? (int64_t)p.a64(2) : (int64_t)p.s(1);
    const int w = largo ? p.s(4) : p.s(2);
    const uint32_t e = !a ? (uint32_t)ErrBadf : a->op ? (uint32_t)ErrAsyncOcupado : 0;
    if (e) return largo && !async ? p.ret64((uint64_t)(int64_t)(int32_t)e) : p.ret(e);
    if (async) return a->oseek = o, a->whence = w, agendar(p, *a, OpMover, 0);
    const int64_t r = p.io->mover(*a, o, w);
    p.gastar(1400);
    largo ? p.ret64((uint64_t)r) : p.ret((uint32_t)r);
}
void recolher(Psp& p, uint32_t pr, bool esperar, bool cb) {
    ArqAberto* a = p.io->achar(p.s(0));
    if (!a) return p.ret(ErrBadf);
    if (!a->op) return p.ret(ErrSemAsync);
    if (a->op == 1) {
        if (!esperar) return p.ret(1);
        if (!p.despacho || !p.intr) return p.ret(ErrNaoPodeEsperar);
        if (p.em_intr) return p.ret(ErrContexto);
        return p.esperar(EspIo, 0, 0, cb, (uint32_t)a->fd, pr);
    }
    if (p.valido(pr, 8)) p.w64(pr, (uint64_t)a->res);
    a->op = 0;
    if (a->fechar) fechar(p, a);
    p.ret(0);
    if (cb && p.eu()) p.rodar_callbacks(*p.eu(), true);
}
// Caminho de um pedido que mexe em arquivos do Memory Stick; false = já respondeu o erro.
bool caminho_real(Psp& p, const std::string& c, std::string& real, bool escrever, Disp* qual = nullptr) {
    Disp d;
    std::string rel;
    if (const uint32_t e = p.io->separar(p, c, d, rel)) return p.ret(e), false;
    if (qual) *qual = d;
    if (d == Disp::Umd || d == Disp::UmdCru) return p.ret(escrever ? (uint32_t)ErrSoLeitura : 0), false;
    if (d == Disp::Tty || d == Disp::Emulador) return p.ret(ErrUnsup), false;
    real = p.io->real(p, d, rel, true);
    return true;
}
void pegar_stat(Psp& p) {
    const std::string c = p.txt(p.a(0));
    Disp d;
    std::string rel;
    if (const uint32_t e = p.io->separar(p, c, d, rel)) return p.ret(e);
    if (d == Disp::Umd) {
        leitor::Disco::Arquivo q;
        std::string limpo;
        for (const auto& x : partes(rel)) limpo += (limpo.empty() ? "" : "/") + x;
        if (limpo.empty()) q.pasta = true;
        else if (!p.io->disco.achar(limpo, q)) return p.ret(ErrNoEnt);
        esc_stat(p, p.a(1), q.pasta, true, q.tamanho, 0, q.lba);
        return p.ret(0);
    }
    if (d == Disp::UmdCru || d == Disp::Tty || d == Disp::Emulador) return p.ret(ErrUnsup);
    const std::string r = p.io->real(p, d, rel, false);
    std::error_code ec;
    if (!fs::exists(de(r), ec)) return p.ret(ErrNoEnt), ocupar(p, 0);
    const bool pasta = fs::is_directory(de(r), ec);
    esc_stat(p, p.a(1), pasta, false, pasta ? 0 : (uint64_t)fs::file_size(de(r), ec), hora_de(de(r)), 0);
    p.ret(0);
    ocupar(p, 0);
}
void abrir_pasta(Psp& p) {
    const std::string c = p.txt(p.a(0));
    Disp d;
    std::string rel;
    if (const uint32_t e = p.io->separar(p, c, d, rel)) return p.ret(e);
    auto a = std::make_unique<PastaAberta>();
    if (d == Disp::Umd || d == Disp::UmdCru) {
        std::string limpo;
        for (const auto& x : partes(rel)) limpo += (limpo.empty() ? "" : "/") + x;
        leitor::Disco::Arquivo q;
        if (!limpo.empty() && (!p.io->disco.achar(limpo, q) || !q.pasta)) return p.ret(ErrNoEnt);
        std::vector<leitor::Disco::Arquivo> todos;
        p.io->disco.listar(todos);
        a->itens.push_back({".", 0, true, 0, 0}), a->itens.push_back({"..", 0, true, 0, 0});
        const std::string pre = limpo.empty() ? "" : leitor::maiusculas(limpo) + "/";
        for (const auto& x : todos) {
            const std::string m = leitor::maiusculas(x.caminho);
            if (m.rfind(pre, 0) || m.find('/', pre.size()) != std::string::npos || m.size() <= pre.size()) continue;
            a->itens.push_back({x.caminho.substr(pre.size()), x.tamanho, x.pasta, x.lba, 0});
        }
    } else {
        if (d == Disp::Tty || d == Disp::Emulador) return p.ret(ErrUnsup);
        const std::string r = p.io->real(p, d, rel, false);
        std::error_code ec;
        if (!fs::is_directory(de(r), ec)) return p.ret(ErrNoEnt);
        if (!partes(rel).empty()) a->itens.push_back({".", 0, true, 0, 0}), a->itens.push_back({"..", 0, true, 0, 0});
        for (fs::directory_iterator it(de(r), ec), fim; !ec && it != fim; it.increment(ec)) {
            const bool pasta = it->is_directory(ec);
            a->itens.push_back({para(it->path().filename()), pasta ? 0 : (uint32_t)it->file_size(ec), pasta, 0, hora_de(it->path())});
        }
        std::sort(a->itens.begin(), a->itens.end(), [](const auto& x, const auto& y) { return x.nome < y.nome; });
    }
    a->fd = p.io->livre();
    if (a->fd < 0) return p.ret(ErrMFile);
    p.ret((uint32_t)a->fd);
    p.io->pastas.push_back(std::move(a));
}
void devctl(Psp& p) {
    const std::string dev = p.txt(p.a(0), 32);
    const uint32_t cmd = p.a(1), arg = p.a(2), na = p.a(3), out = p.a(4), no = p.a(5);
    if (dev.rfind("emulator:", 0) == 0 || dev.rfind("kemulator:", 0) == 0) {
        if (!p.teste) return p.ret(ErrSemDisp);
        switch (cmd) {
            case 1: p.w32(out, 0); return p.ret(0);
            case 2:
                if (const uint8_t* d = p.ptr(arg, na)) p.saida_teste.append(reinterpret_cast<const char*>(d), na);
                return p.ret(0);
            case 3: return p.ret(0);
            case 0x20: return p.ret(0);
        }
        return p.ret(~0u);
    }
    if (dev.rfind("ms", 0) == 0 || dev.rfind("fatms", 0) == 0 || dev.rfind("mscmhc", 0) == 0) {
        switch (cmd) {
            case 0x02025801: case 0x02025806: case 0x02425823:  // cartão no lugar e pronto
                if (out && no >= 4) p.w32(out, cmd == 0x02025801 ? 4 : 1);
                return p.ret(0);
            case 0x02015804: case 0x02415821: {
                const int cb = (int)p.r32(arg);
                if (!p.pega<Callback>(cb, ObjCallback)) return p.ret(cmd == 0x02015804 ? 0x80010016 : 0x80010016);
                p.io->cb_ms = cb;
                p.ret(0);
                p.notificar(cb, 1);
                return;
            }
            case 0x02015805: case 0x02415822: p.io->cb_ms = 0; return p.ret(0);
            case 0x02425818: case 0x02425824: {
                const uint32_t e = cmd == 0x02425818 ? p.r32(arg) : 0;
                if (cmd == 0x02425824) {
                    if (out) p.w32(out, 0);
                    return p.ret(0);
                }
                // 4 GB livres de 8 GB em grupos de 32 KB
                const uint32_t v[5] = {262144, 131072, 131072, 512, 64};
                for (uint32_t i = 0; i < 5; i++) p.w32(e + 4 * i, v[i]);
                return p.ret(0);
            }
        }
        return p.ret(ErrUnsup);
    }
    if (dev.rfind("umd", 0) == 0 || dev.rfind("disc", 0) == 0) {
        if (cmd == 0x01F20001 && out) p.w32(out, 0), p.w32(out + 4, 0x10);
        else if (cmd == 0x01F20002 && out) p.w32(out, p.io->disco.setores());
        else if (cmd == 0x01F20003 && out) p.w32(out, p.io->disco.setores());
        return p.ret(0);
    }
    p.ret(dev.find(':') == std::string::npos || dev.rfind("flash", 0) == 0 ? ErrUnsup : ErrSemDisp);
}

const Funcao kIo[] = {
    {"sceIoOpen", [](Psp& p) { abrir_fd(p, false); }},
    {"sceIoOpenAsync", [](Psp& p) { abrir_fd(p, true); }},
    {"sceIoClose", [](Psp& p) {
        if (p.em_intr) return p.ret(ErrContexto);
        if (ArqAberto* a = fd_ok(p, false)) fechar(p, a), p.ret(0), ocupar(p, 0);
    }},
    {"sceIoCloseAsync", [](Psp& p) {
        if (ArqAberto* a = fd_ok(p)) agendar(p, *a, OpFechar, 0);
    }},
    {"sceIoRead", [](Psp& p) { ler_fd(p, false); }},
    {"sceIoReadAsync", [](Psp& p) { ler_fd(p, true); }},
    {"sceIoWrite", [](Psp& p) { escrever_fd(p, false); }},
    {"sceIoWriteAsync", [](Psp& p) { escrever_fd(p, true); }},
    {"sceIoLseek", [](Psp& p) { mover_fd(p, true, false); }},
    {"sceIoLseekAsync", [](Psp& p) { mover_fd(p, true, true); }},
    {"sceIoLseek32", [](Psp& p) { mover_fd(p, false, false); }},
    {"sceIoLseek32Async", [](Psp& p) { mover_fd(p, false, true); }},
    {"sceIoWaitAsync", [](Psp& p) { recolher(p, p.a(1), true, false); }},
    {"sceIoWaitAsyncCB", [](Psp& p) { recolher(p, p.a(1), true, true); }},
    {"sceIoPollAsync", [](Psp& p) { recolher(p, p.a(1), false, false); }},
    {"sceIoGetAsyncStat", [](Psp& p) { recolher(p, p.a(2), p.a(1) == 0, false); }},
    {"sceIoSetAsyncCallback", [](Psp& p) {
        ArqAberto* a = fd_ok(p, false);
        if (!a) return;
        if (!p.pega<Callback>(p.s(1), ObjCallback)) return p.ret(ErrSemCb);
        a->cb = p.s(1), a->cb_arg = p.a(2), p.ret(0);
    }},
    {"sceIoChangeAsyncPriority", [](Psp& p) {
        if (p.s(0) != -1 && !fd_ok(p, false)) return;
        p.ret(p.s(1) == -1 || (p.s(1) >= 8 && p.s(1) <= 0x77) ? 0 : (uint32_t)ErrPrioridade);
    }},
    {"sceIoCancel", [](Psp& p) {
        if (fd_ok(p, false)) p.ret(ErrUnsup);
    }},
    {"sceIoGetstat", pegar_stat},
    {"sceIoChstat", [](Psp& p) { p.ret(0); }},
    {"sceIoDopen", abrir_pasta},
    {"sceIoDread", [](Psp& p) {
        for (auto& a : p.io->pastas)
            if (a->fd == p.s(0)) {
                const uint32_t e = p.a(1);
                if (!p.valido(e, 352)) return p.ret(ErrPonteiro);
                if (a->k >= a->itens.size()) return p.w8(e + 88, 0), p.ret(0);
                const auto& i = a->itens[a->k++];
                esc_stat(p, e, i.pasta, i.lba != 0, i.tam, i.hora, i.lba);
                p.w_txt(e + 88, i.nome, 256);
                p.ret(1);
                return ocupar(p, 0);
            }
        p.ret(ErrBadf);
    }},
    {"sceIoDclose", [](Psp& p) {
        auto& v = p.io->pastas;
        for (auto it = v.begin(); it != v.end(); ++it)
            if ((*it)->fd == p.s(0)) return (void)v.erase(it), p.ret(0);
        p.ret(ErrBadf);
    }},
    {"sceIoMkdir", [](Psp& p) {
        std::string r;
        if (!caminho_real(p, p.txt(p.a(0)), r, true)) return;
        std::error_code ec;
        if (partes(p.txt(p.a(0)).substr(p.txt(p.a(0)).find(':') + 1)).empty()) return p.ret(ErrInvalido);
        if (fs::exists(de(r), ec)) return p.ret(ErrExiste);
        if (!fs::is_directory(de(r).parent_path(), ec)) return p.ret(ErrNoEnt);
        p.ret(fs::create_directory(de(r), ec) ? 0 : (uint32_t)ErrPermArq);
        ocupar(p, 0);
    }},
    {"sceIoRmdir", [](Psp& p) {
        std::string r;
        if (!caminho_real(p, p.txt(p.a(0)), r, true)) return;
        std::error_code ec;
        if (!fs::exists(de(r), ec)) return p.ret(ErrNoEnt);
        if (!fs::is_directory(de(r), ec) || !fs::is_empty(de(r), ec)) return p.ret(ErrPermArq);
        p.ret(fs::remove(de(r), ec) ? 0 : (uint32_t)ErrPermArq);
        ocupar(p, 0);
    }},
    {"sceIoRemove", [](Psp& p) {
        std::string r;
        if (!caminho_real(p, p.txt(p.a(0)), r, true)) return;
        std::error_code ec;
        if (!fs::exists(de(r), ec)) return p.ret(ErrNoEnt), ocupar(p, 0);
        if (fs::is_directory(de(r), ec)) return p.ret(ErrPermArq);
        for (auto& a : p.io->abertos)
            if (a->real == r) return p.ret(ErrPermArq);
        p.ret(fs::remove(de(r), ec) ? 0 : (uint32_t)ErrPermArq);
        ocupar(p, 0);
    }},
    {"sceIoRename", [](Psp& p) {
        std::string a, b;
        std::string c0 = p.txt(p.a(0)), c1 = p.txt(p.a(1));
        if (c0.find_first_of("*?") != std::string::npos || c1.find_first_of("*?") != std::string::npos) return p.ret(ErrInvalido);
        Disp d0, d1;
        if (!caminho_real(p, c0, a, true, &d0)) return;
        // O novo nome sem dispositivo fica na pasta do antigo.
        if (c1.find(':') == std::string::npos) c1 = c0.substr(0, c0.find_last_of("/:") + 1) + c1.substr(c1.find_last_of('/') == std::string::npos ? 0 : c1.find_last_of('/') + 1);
        if (!caminho_real(p, c1, b, true, &d1)) return;
        if (d0 != d1) return p.ret(ErrXDev);
        std::error_code ec;
        if (!fs::exists(de(a), ec)) return p.ret(ErrNoEnt), ocupar(p, 0);
        if (fs::exists(de(b), ec) || !fs::is_directory(de(b).parent_path(), ec)) return p.ret(ErrExiste), ocupar(p, 0);
        fs::rename(de(a), de(b), ec);
        p.ret(ec ? (uint32_t)ErrPermArq : 0);
        ocupar(p, 0);
    }},
    {"sceIoChdir", [](Psp& p) {
        std::string c = p.txt(p.a(0)), r;
        Disp d;
        std::string rel;
        if (const uint32_t e = p.io->separar(p, c, d, rel)) return p.ret(e == ErrSemDisp ? (uint32_t)ErrSemDisp : e);
        if (d != Disp::Umd && d != Disp::UmdCru) {
            std::error_code ec;
            if (!fs::is_directory(de(p.io->real(p, d, rel, false)), ec)) return p.ret(ErrNoEnt);
        }
        const size_t q = c.find(':');
        std::string base = q == std::string::npos ? p.io->cwd.substr(0, p.io->cwd.find(':') + 1) : c.substr(0, q + 1);
        std::string cam = q == std::string::npos ? (c[0] == '/' ? c : p.io->cwd.substr(p.io->cwd.find(':') + 1) + "/" + c) : c.substr(q + 1);
        for (const auto& x : partes(cam)) base += "/" + x;
        p.io->cwd = base + "/";
        p.ret(0);
    }},
    {"sceIoSync", [](Psp& p) {
        for (auto& a : p.io->abertos)
            if (a->f) std::fflush(a->f);
        p.ret(0);
    }},
    {"sceIoDevctl", devctl},
    {"sceIoIoctl", [](Psp& p) {
        ArqAberto* a = fd_ok(p, false);
        if (!a) return;
        const uint32_t cmd = p.a(1), in = p.a(2), out = p.a(4);
        if (a->disp == Disp::Umd || a->disp == Disp::UmdCru) {
            switch (cmd) {
                case 0x01020003: case 0x01020007: case 0x01F20001: break;
                case 0x01020004: p.w32(out, (uint32_t)a->pos); break;
                case 0x01020006: p.w32(out, a->lba); break;
                case 0x01010005: case 0x01F100A6: case 0x01020001: case 0x01020002:
                    if (in) p.io->mover(*a, p.ler<int64_t>(in), (int)p.r32(in + 12));
                    break;
                case 0x01030008: case 0x01F30003: {
                    const uint32_t n = p.r32(in) * (a->disp == Disp::UmdCru ? 1 : 1);
                    return p.ret((uint32_t)p.io->ler(p, *a, out, n));
                }
            }
            return p.ret(0);
        }
        p.ret(cmd == 0x04100001 || cmd == 0x04100002 ? 0 : (uint32_t)ErrUnsup);
    }},
    {"sceIoGetDevType", [](Psp& p) {
        if (ArqAberto* a = fd_ok(p, false)) p.ret(a->disp == Disp::UmdCru ? 4 : 16);
    }},
    {"sceIoGetFdList", [](Psp& p) {
        uint32_t n = 0;
        for (auto& a : p.io->abertos)
            if (n < p.a(1)) p.w32(p.a(0) + 4 * n++, (uint32_t)a->fd);
        if (p.valido4(p.a(2))) p.w32(p.a(2), n);
        p.ret(n);
    }},
    {"sceIoAssign", [](Psp& p) { p.ret(0); }},
    {"sceIoUnassign", [](Psp& p) { p.ret(0); }},
    {"sceIoGetThreadCwd", [](Psp& p) { p.w_txt(p.a(1), p.io->cwd, p.a(2)), p.ret(0); }},
};
}  // namespace

void registrar_io(Psp& p) { PSP_FUNCS(p, "IoFileMgrForUser", kIo); }

}  // namespace rhemu::psp
