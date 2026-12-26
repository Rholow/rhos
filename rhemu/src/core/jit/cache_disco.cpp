#include "cache_disco.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

#include "rhemu/util.hpp"

namespace rhemu::jit {

namespace {

constexpr uint32_t kMagica = 0x31434852;  // "RHC1"
constexpr uint32_t kMaxTrechos = 64, kMaxInsts = 1u << 16, kMaxCodigo = 1u << 22, kMaxSites = 1u << 12;

double ms_desde(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

struct Escritor {
    std::vector<uint8_t>& d;
    void u8(uint8_t v) { d.push_back(v); }
    void u16(uint16_t v) { u8(uint8_t(v)); u8(uint8_t(v >> 8)); }
    void u32(uint32_t v) { for (int i = 0; i < 4; i++) u8(uint8_t(v >> (8 * i))); }
    void u64(uint64_t v) { for (int i = 0; i < 8; i++) u8(uint8_t(v >> (8 * i))); }
    void bytes(const void* p, size_t n) { d.insert(d.end(), (const uint8_t*)p, (const uint8_t*)p + n); }
};

struct Leitor {
    const uint8_t* p;
    size_t n, i = 0;
    bool ok = true;
    bool tem(size_t k) {
        if (!ok || n - i < k) ok = false;
        return ok;
    }
    uint8_t u8() { return tem(1) ? p[i++] : 0; }
    uint16_t u16() { uint16_t v = u8(); return uint16_t(v | (u8() << 8)); }
    uint32_t u32() { uint32_t v = 0; for (int k = 0; k < 4; k++) v |= uint32_t(u8()) << (8 * k); return v; }
    uint64_t u64() { uint64_t v = 0; for (int k = 0; k < 8; k++) v |= uint64_t(u8()) << (8 * k); return v; }
    bool bytes(void* dst, size_t k) {
        if (!tem(k)) return false;
        if (k) std::memcpy(dst, p + i, k);   // D-241: k = 0 com p nulo (o UBSan recusa o memcpy de nulo)
        i += k;
        return true;
    }
};

void escrever_assinatura(Escritor& w, const Assinatura& a) {
    w.u32(a.formato);
    w.u32(a.ir);
    w.u32(a.tradutor);
    w.u32(a.gerador);
    w.u32(a.bits_pagina);
    w.u32(a.mascara_end);
    w.u32(a.despacho_rapido);
}

Assinatura ler_assinatura(Leitor& r) {
    Assinatura a;
    a.formato = r.u32();
    a.ir = r.u32();
    a.tradutor = r.u32();
    a.gerador = r.u32();
    a.bits_pagina = r.u32();
    a.mascara_end = r.u32();
    a.despacho_rapido = r.u32();
    return a;
}

std::string texto_assinatura(const Assinatura& a) {
    char t[160];
    std::snprintf(t, sizeof t, "formato %u, IR %u, tradutor %u, gerador %u, páginas de %u bits", a.formato, a.ir,
                  a.tradutor, a.gerador, a.bits_pagina);
    return t;
}

// Ordem de quem fica quando o cache passa do limite: usado mais recentemente, depois mais usado.
bool mais_valioso(const EntradaCache* x, const EntradaCache* y) {
    if (x->sessao != y->sessao) return x->sessao > y->sessao;
    if (x->usos != y->usos) return x->usos > y->usos;
    if (x->pc != y->pc) return x->pc < y->pc;
    return x->hash < y->hash;
}

}  // namespace

size_t EntradaCache::bytes_no_disco() const {
    return 4 + 8 + 4 + 4 + 4 + 4 + 4 + 4 + ir.trechos.size() * 12 + 4 + ir.insts.size() * 16 + 4 + codigo.size() + 4 +
           sites.size() * 8;
}

CacheDisco::CacheDisco(std::string arquivo, const Assinatura& assinatura, uint64_t limite_bytes)
    : arquivo_(std::move(arquivo)), assinatura_(assinatura), limite_(limite_bytes ? limite_bytes : 1) {}

void CacheDisco::abrir(std::string& aviso, bool nova_sessao) {
    const auto t0 = std::chrono::steady_clock::now();
    por_pc_.clear();
    est_ = {};
    sessao_ = 1;
    aviso.clear();
    if (existe(arquivo_) || existe(arquivo_ + ".old")) {
        std::vector<uint8_t> d;
        std::string erro;
        if (!ler_arquivo_atomico(arquivo_, d, erro)) {
            aviso = "cache não lido (" + erro + "): começa vazio";
        } else {
            est_.bytes_arquivo = d.size();
            if (!desserializar(d, aviso)) por_pc_.clear();
        }
    }
    if (!nova_sessao && sessao_ > 1) sessao_--;  // fica na sessão do arquivo
    est_.ms_abrir = ms_desde(t0);
}

std::vector<uint8_t> CacheDisco::serializar(std::vector<const EntradaCache*>& lista) const {
    std::vector<uint8_t> d;
    size_t total = 64;
    for (const EntradaCache* e : lista) total += e->bytes_no_disco();
    d.reserve(total);
    Escritor w{d};
    w.u32(kMagica);
    escrever_assinatura(w, assinatura_);
    w.u32(sessao_);
    w.u32((uint32_t)lista.size());
    for (const EntradaCache* e : lista) {
        w.u32(e->pc);
        w.u64(e->hash);
        w.u8(e->nivel);
        w.u8(0);
        w.u16(0);
        w.u32(e->usos);
        w.u32(e->sessao);
        w.u32(e->ir.bytes);
        w.u32(e->ir.instrucoes);
        w.u32((uint32_t)e->ir.trechos.size());
        for (const Trecho& t : e->ir.trechos) {
            w.u32(t.pagina);
            w.u32(t.ini);
            w.u32(t.fim);
        }
        w.u32((uint32_t)e->ir.insts.size());
        for (const Inst& in : e->ir.insts) {
            w.u8((uint8_t)in.op);
            w.u8(in.larg);
            w.u16(in.aux);
            w.u32(in.a);
            w.u32(in.b);
            w.u32(in.c);
        }
        w.u32((uint32_t)e->codigo.size());
        w.bytes(e->codigo.data(), e->codigo.size());
        w.u32((uint32_t)e->sites.size());
        for (const SiteGerado& s : e->sites) {
            w.u32(s.alvo);
            w.u32(s.deslocamento);
        }
    }
    w.u64(xxh3(d.data(), d.size()));
    return d;
}

bool CacheDisco::desserializar(const std::vector<uint8_t>& d, std::string& aviso) {
    por_pc_.clear();
    if (d.size() < 4 + 28 + 8 + 8) {
        aviso = "cache curto demais (arquivo cortado): descartado";
        return false;
    }
    uint64_t gravado = 0;
    for (int k = 0; k < 8; k++) gravado |= uint64_t(d[d.size() - 8 + k]) << (8 * k);
    Leitor r{d.data(), d.size() - 8};
    if (r.u32() != kMagica) {
        aviso = "não é um arquivo de cache do RH-Emu: descartado";
        return false;
    }
    const Assinatura a = ler_assinatura(r);
    if (!(a == assinatura_)) {
        aviso = "cache de outra versão (" + texto_assinatura(a) + "; esta: " + texto_assinatura(assinatura_) +
                "): descartado";
        return false;
    }
    if (xxh3(d.data(), d.size() - 8) != gravado) {
        aviso = "cache corrompido (o xxh3 não confere): descartado";
        return false;
    }
    const uint32_t sessao_arquivo = r.u32();
    const uint32_t n = r.u32();
    for (uint32_t k = 0; k < n && r.ok; k++) {
        EntradaCache e;
        e.pc = r.u32();
        e.hash = r.u64();
        e.nivel = r.u8();
        r.u8();
        r.u16();
        e.usos = r.u32();
        e.sessao = r.u32();
        e.ir.pc = e.pc;
        e.ir.bytes = r.u32();
        e.ir.instrucoes = r.u32();
        const uint32_t nt = r.u32();
        if (nt == 0 || nt > kMaxTrechos) r.ok = false;
        for (uint32_t i = 0; i < nt && r.ok; i++) {
            Trecho t;
            t.pagina = r.u32();
            t.ini = r.u32();
            t.fim = r.u32();
            if (t.fim <= t.ini || t.fim > (1u << assinatura_.bits_pagina)) r.ok = false;
            e.ir.trechos.push_back(t);
        }
        const uint32_t ni = r.ok ? r.u32() : 0;
        if (ni == 0 || ni > kMaxInsts) r.ok = false;
        if (r.ok) e.ir.insts.resize(ni);
        for (uint32_t i = 0; i < ni && r.ok; i++) {
            Inst& in = e.ir.insts[i];
            in.op = (Op)r.u8();
            in.larg = r.u8();
            in.aux = r.u16();
            in.a = r.u32();
            in.b = r.u32();
            in.c = r.u32();
        }
        const uint32_t nc = r.ok ? r.u32() : 0;
        if (nc > kMaxCodigo || (nc % 4) != 0) r.ok = false;
        if (r.ok) {
            e.codigo.resize(nc);
            r.bytes(e.codigo.data(), nc);
        }
        const uint32_t ns = r.ok ? r.u32() : 0;
        if (ns > kMaxSites) r.ok = false;
        for (uint32_t i = 0; i < ns && r.ok; i++) {
            SiteGerado s;
            s.alvo = r.u32();
            s.deslocamento = r.u32();
            if (s.deslocamento + 4 > nc) r.ok = false;
            e.sites.push_back(s);
        }
        std::string erro;
        if (r.ok && !validar(e.ir, &erro)) {
            aviso = "cache com um bloco inválido em $" + std::to_string(e.pc) + " (" + erro + "): descartado";
            return false;
        }
        if (r.ok) por_pc_[e.pc].push_back(std::move(e));
    }
    if (!r.ok || r.i != r.n) {
        aviso = "cache com o conteúdo fora do formato: descartado";
        return false;
    }
    sessao_ = sessao_arquivo + 1;
    est_.lidos = n;
    return true;
}

bool CacheDisco::salvar(std::string& erro) {
    const auto t0 = std::chrono::steady_clock::now();
    // Meia-vida: o uso das sessões anteriores vale metade a cada sessão em que o bloco é usado de novo.
    std::vector<const EntradaCache*> todos;
    for (auto& [pc, l] : por_pc_)
        for (EntradaCache& e : l) {
            if (e.usos_sessao) {
                const uint64_t u = uint64_t(e.usos / 2) + e.usos_sessao;
                e.usos = u > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)u;
                e.sessao = sessao_;
                e.usos_sessao = 0;
            }
            todos.push_back(&e);
        }
    std::sort(todos.begin(), todos.end(), mais_valioso);
    std::vector<const EntradaCache*> ficam;
    uint64_t total = 4 + 28 + 8 + 8;
    uint32_t fora = 0;
    for (const EntradaCache* e : todos) {
        const uint64_t t = e->bytes_no_disco();
        if (total + t > limite_) {
            fora++;
            continue;
        }
        total += t;
        ficam.push_back(e);
    }
    std::vector<uint8_t> d = serializar(ficam);
    if (fora) {
        // Tira da memória também (o cache em memória fica igual ao do disco).
        std::unordered_map<uint32_t, std::vector<EntradaCache>> novo;
        for (const EntradaCache* e : ficam) novo[e->pc].push_back(*e);
        por_pc_.swap(novo);
        est_.descartados_limite += fora;
    }
    const auto barra = arquivo_.find_last_of('/');
    if (barra != std::string::npos) criar_pastas(arquivo_.substr(0, barra));
    const bool ok = gravar_atomico(arquivo_, d, erro);
    if (ok) {
        sujo_ = false;
        est_.bytes_arquivo = d.size();
    }
    est_.ms_salvar = ms_desde(t0);
    return ok;
}

const EntradaCache* CacheDisco::procurar(uint32_t pc, uint64_t hash) const {
    auto it = por_pc_.find(pc);
    if (it == por_pc_.end()) return nullptr;
    for (const EntradaCache& e : it->second)
        if (e.hash == hash) return &e;
    return nullptr;
}

const std::vector<EntradaCache>* CacheDisco::candidatos(uint32_t pc) const {
    auto it = por_pc_.find(pc);
    return it == por_pc_.end() ? nullptr : &it->second;
}

void CacheDisco::guardar(EntradaCache e) {
    for (Trecho& t : e.ir.trechos) t.real = nullptr;
    auto& l = por_pc_[e.pc];
    for (EntradaCache& x : l)
        if (x.hash == e.hash) {
            if (e.nivel < x.nivel || (e.nivel == x.nivel && (!x.codigo.empty() || e.codigo.empty()))) return;
            e.usos = x.usos;
            e.sessao = x.sessao;
            e.usos_sessao = x.usos_sessao;
            x = std::move(e);
            sujo_ = true;
            est_.guardados++;
            return;
        }
    if (e.sessao == 0) e.sessao = sessao_;
    l.push_back(std::move(e));
    sujo_ = true;
    est_.guardados++;
}

void CacheDisco::usar(uint32_t pc, uint64_t hash, uint32_t usos) {
    if (!usos) return;
    auto it = por_pc_.find(pc);
    if (it == por_pc_.end()) return;
    for (EntradaCache& e : it->second)
        if (e.hash == hash) {
            const uint64_t u = uint64_t(e.usos_sessao) + usos;
            e.usos_sessao = u > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)u;
            sujo_ = true;
            return;
        }
}

std::vector<const EntradaCache*> CacheDisco::por_uso() const {
    std::vector<const EntradaCache*> v;
    for (auto& [pc, l] : por_pc_)
        for (const EntradaCache& e : l) v.push_back(&e);
    std::sort(v.begin(), v.end(), [](const EntradaCache* x, const EntradaCache* y) {
        const uint64_t ux = uint64_t(x->usos) + x->usos_sessao, uy = uint64_t(y->usos) + y->usos_sessao;
        if (ux != uy) return ux > uy;
        if (x->pc != y->pc) return x->pc < y->pc;
        return x->hash < y->hash;
    });
    return v;
}

size_t CacheDisco::blocos() const {
    size_t n = 0;
    for (auto& [pc, l] : por_pc_) n += l.size();
    return n;
}

size_t CacheDisco::blocos_otimizados() const {
    size_t n = 0;
    for (auto& [pc, l] : por_pc_)
        for (const EntradaCache& e : l) n += e.nivel >= 1;
    return n;
}

uint64_t CacheDisco::bytes() const {
    uint64_t n = 4 + 28 + 8 + 8;
    for (auto& [pc, l] : por_pc_)
        for (const EntradaCache& e : l) n += e.bytes_no_disco();
    return n;
}

std::string CacheDisco::descrever() const {
    char t[400], de[32] = "";
    if (limite_ < 1ull << 40) std::snprintf(de, sizeof de, " de %.0f MB", limite_ / (1024.0 * 1024.0));
    std::snprintf(t, sizeof t,
                  "Cache: %s, sessão %u, %zu blocos (%zu otimizados, %.1f KB%s), %u lidos do disco em "
                  "%.1f ms, %u achados, %u novos/melhorados",
                  arquivo_.c_str(), sessao_, blocos(), blocos_otimizados(), bytes() / 1024.0,
                  de, est_.lidos, est_.ms_abrir, est_.achados, est_.guardados);
    return t;
}

uint64_t hash_codigo(const std::vector<Trecho>& trechos, const std::vector<uint8_t*>& ler_pag) {
    if (trechos.empty()) return 0;
    // Buffer de rascunho por thread (só a thread do console chama; o thread_local evita alocar por bloco).
    thread_local std::vector<uint8_t> rascunho;
    size_t total = 0;
    for (const Trecho& t : trechos) total += 12 + (t.fim - t.ini);
    if (rascunho.size() < total) rascunho.resize(total < 512 ? 512 : total);
    uint8_t* buf = rascunho.data();
    size_t i = 0;
    auto u32 = [&](uint32_t v) {
        for (int k = 0; k < 4; k++) buf[i++] = uint8_t(v >> (8 * k));
    };
    for (const Trecho& t : trechos) {
        if (t.pagina >= ler_pag.size()) return 0;
        const uint8_t* p = ler_pag[t.pagina];
        if (!p) return 0;
        u32(t.pagina);
        u32(t.ini);
        u32(t.fim);
        std::memcpy(buf + i, p + t.ini, t.fim - t.ini);
        i += t.fim - t.ini;
    }
    const uint64_t h = xxh3(buf, i);
    return h ? h : 1;
}

std::string pasta_do_jogo(const std::string& sistema, const std::string& serial, const void* rom, size_t n) {
    std::string s;
    for (char c : serial.empty() ? sistema + "-" + hex64(xxh3(rom, n)) : serial) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
        s += ok ? c : '_';
    }
    return s;
}

}  // namespace rhemu::jit
