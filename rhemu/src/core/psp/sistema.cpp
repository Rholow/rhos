// RH-Emu — PSP: memória, escalonador, eventos, callbacks e atendimento das funções (S5, D-87).
#include <algorithm>

#include "audio.hpp"
#include "ge.hpp"
#include "io.hpp"
#include "psp.hpp"
#include "video.hpp"
#include "utilidade.hpp"

namespace rhemu::psp {

using namespace allegrex;

namespace {
constexpr uint64_t kQuadro = 3703700;        // 1001/60000 s a 222 MHz
constexpr uint64_t kVisivel = kQuadro - 162392;  // o vblank começa 0,73 ms antes do fim

uint32_t sha1_inicio(const std::string& s) {
    std::vector<uint8_t> m(s.begin(), s.end());
    m.push_back(0x80);
    while (m.size() % 64 != 56) m.push_back(0);
    for (int i = 7; i >= 0; i--) m.push_back((uint8_t)((uint64_t)s.size() * 8 >> (8 * i)));
    uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    const auto rol = [](uint32_t v, int n) { return v << n | v >> (32 - n); };
    for (size_t o = 0; o < m.size(); o += 64) {
        uint32_t w[80];
        for (int i = 0; i < 16; i++) w[i] = (uint32_t)m[o + 4 * i] << 24 | m[o + 4 * i + 1] << 16 | m[o + 4 * i + 2] << 8 | m[o + 4 * i + 3];
        for (int i = 16; i < 80; i++) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; i++) {
            uint32_t f, k;
            if (i < 20) f = (b & c) | (~b & d), k = 0x5A827999;
            else if (i < 40) f = b ^ c ^ d, k = 0x6ED9EBA1;
            else if (i < 60) f = (b & c) | (b & d) | (c & d), k = 0x8F1BBCDC;
            else f = b ^ c ^ d, k = 0xCA62C1D6;
            const uint32_t x = rol(a, 5) + f + e + k + w[i];
            e = d, d = c, c = rol(b, 30), b = a, a = x;
        }
        h[0] += a, h[1] += b, h[2] += c, h[3] += d, h[4] += e;
    }
    return __builtin_bswap32(h[0]);
}
}  // namespace

uint32_t nid_do_nome(const char* nome) { return sha1_inicio(nome); }

// ------------------------------------------------------------------ alocador
uint32_t Alocador::alocar(uint32_t tam, bool alto, const std::string& nome, uint32_t alinha, uint32_t fixo) {
    if (!tam || tam > fim - ini) return 0;
    const uint32_t pede = alinha;
    alinha = std::max<uint32_t>(alinha, 256);
    tam = (tam + 255) & ~255u;
    // Vãos: antes de cada bloco e depois do último.
    const size_t n = blocos.size();
    const auto vao = [&](size_t k, uint32_t& a, uint32_t& b) {
        a = k ? blocos[k - 1].ini + blocos[k - 1].tam : ini;
        b = k < n ? blocos[k].ini : fim;
    };
    for (size_t j = 0; j <= n; j++) {
        const size_t k = alto ? n - j : j;
        uint32_t a, b, e;
        vao(k, a, b);
        if (b - a < tam) continue;
        if (fixo) {
            e = fixo & ~255u;
            const uint32_t fim_b = (fixo + tam + 255) & ~255u;
            if (e < a || fim_b > b) continue;
            tam = fim_b - e;
        } else if (alto) {
            e = (b - tam) & ~(alinha - 1);
            if (e < a) continue;
            if (pede > 256) tam = std::min(b - e, (tam + alinha - 1) & ~(alinha - 1));
        } else {
            e = (a + alinha - 1) & ~(alinha - 1);
            if (e < a || e > b || b - e < tam) continue;
        }
        blocos.insert(blocos.begin() + (long)k, Bloco{e, tam, 0, nome});
        return e;
    }
    return 0;
}
Alocador::Bloco* Alocador::achar(uint32_t i) {
    for (Bloco& b : blocos)
        if (b.ini == i) return &b;
    return nullptr;
}
bool Alocador::soltar(uint32_t i) {
    Bloco* b = achar(i);
    if (!b) return false;
    blocos.erase(blocos.begin() + (b - blocos.data()));
    return true;
}
uint32_t Alocador::livre() const {
    uint32_t l = fim - ini;
    for (const Bloco& b : blocos) l -= b.tam;
    return l;
}
uint32_t Alocador::maior() const {
    uint32_t m = 0, a = ini;
    for (const Bloco& b : blocos) m = std::max(m, b.ini - a), a = b.ini + b.tam;
    return std::max(m, fim - a);
}

// ------------------------------------------------------------------ sistema
Psp::Psp() {
    jit::Mapa& m = c.mapa;
    m.preparar(29, 12);
    m.bits_pc = 32;
    m.chip = this;
    m.espera = true;   // sem tabela: o programa não fala com chip nenhum, tudo passa pelas funções do sistema (D-246)
    m.chip_ler = [](void* d, uint32_t e) -> uint32_t {
        Psp& p = *static_cast<Psp*>(d);
        if (!p.fora_ler.vezes++) p.fora_ler.end = e, p.fora_ler.pc = p.c.ctx.pc;
        return 0;
    };
    m.chip_esc = [](void* d, uint32_t e, uint32_t) {
        Psp& p = *static_cast<Psp*>(d);
        if (!p.fora_esc.vezes++) p.fora_esc.end = e, p.fora_esc.pc = p.c.ctx.pc;
    };
    m.ligar(0x08000000, kRam, ram.data(), true, true);
    for (uint32_t a = 0; a < 0x800000; a += kVram) m.ligar(0x04000000 + a, kVram, vram.data(), true, true);
    m.ligar(0x00010000, kRapida, rapida.data(), true, true);
    ganchos.dono = this;
    ganchos.syscall = [](void* d, uint32_t codigo) {
        Psp& p = *static_cast<Psp*>(d);
        p.syscall_pend = (int)codigo;
        p.c.exec->sair();
    };
    ganchos.parada = [](void* d, uint32_t codigo, uint32_t pc) {
        Psp& p = *static_cast<Psp*>(d);
        char b[80];
        std::snprintf(b, sizeof b, "BREAK %u em %08x", codigo, pc);
        p.parou = b;
        p.c.exec->sair();
    };
    c.ctx.usuario = &ganchos;
    io = std::make_unique<Io>();
    ge = std::make_unique<Ge>(*this);
    som = std::make_unique<Audio>();
    util = std::make_unique<Utilidade>();
    midia = std::make_unique<Midia>();
    registrar_threads(*this);
    registrar_esperas(*this);
    registrar_sistema(*this);
    registrar_io(*this);
    registrar_video(*this);
    registrar_som(*this);
    registrar_utilidade(*this);
    registrar_midia(*this);
    funcoes_base = funcoes.size();
}
Psp::~Psp() { c.fechar(); }

uint8_t* Psp::ptr(uint32_t a, uint32_t n) {
    uint8_t* q = ptr_cru(a, n);
    if (vram_presa && q >= vram.data() && q < vram.data() + kVram) ge->vram_pronta();
    return q;
}
uint8_t* Psp::ptr_cru(uint32_t a, uint32_t n) {
    const uint32_t alto = a >> 29;
    if (alto != 0 && alto != 2 && alto != 4 && alto != 5) return nullptr;
    a &= 0x1FFFFFFF;
    if (a - 0x08000000 < kRam && kRam - (a - 0x08000000) >= n) return ram.data() + (a - 0x08000000);
    if (a - 0x04000000 < 0x800000) {
        const uint32_t o = (a - 0x04000000) & (kVram - 1);
        return kVram - o >= n ? vram.data() + o : nullptr;
    }
    if (a - 0x00010000 < kRapida && kRapida - (a - 0x00010000) >= n) return rapida.data() + (a - 0x00010000);
    return nullptr;
}
void Psp::mudou(uint32_t a, uint32_t n) {
    uint8_t* p = n ? ptr_cru(a, n) : nullptr;
    if (!p || !c.exec) return;
    uint8_t* base = p >= ram.data() && p < ram.data() + kRam ? ram.data() : p >= vram.data() && p < vram.data() + kVram ? vram.data() : rapida.data();
    const uint32_t o = (uint32_t)(p - base);
    for (uint32_t k = o & ~0xFFFu; k < o + n; k += 0x1000) c.exec->escrita_externa(base, k);
}
std::string Psp::txt(uint32_t a, uint32_t max) {
    std::string s;
    while (s.size() < max) {
        const uint8_t* p = ptr(a++);
        if (!p || !*p) break;
        s += (char)*p;
    }
    return s;
}
void Psp::w_txt(uint32_t a, const std::string& s, uint32_t tam) {
    uint8_t* p = ptr(a, tam);
    if (!p || !tam) return;
    std::memset(p, 0, tam);
    std::memcpy(p, s.data(), std::min<size_t>(s.size(), tam - 1));
}

// ------------------------------------------------------------------ eventos
void Psp::desmarcar(uint8_t tipo, int id) {
    eventos.erase(std::remove_if(eventos.begin(), eventos.end(), [&](const Evento& e) { return e.tipo == tipo && e.id == id; }), eventos.end());
}
uint64_t Psp::proximo_evento() const {
    uint64_t m = kNunca;
    for (const Evento& e : eventos) m = std::min(m, e.t);
    return m;
}
void Psp::atender_eventos() {
    if (em_intr) return;
    for (;;) {
        size_t k = eventos.size();
        for (size_t i = 0; i < eventos.size(); i++)
            if (eventos[i].t <= t && (k == eventos.size() || eventos[i].t < eventos[k].t ||
                                      (eventos[i].t == eventos[k].t && (int32_t)(eventos[i].ordem - eventos[k].ordem) < 0)))
                k = i;
        if (k == eventos.size()) return;
        const Evento e = eventos[k];
        eventos.erase(eventos.begin() + (long)k);
        switch (e.tipo) {
            case EvPrazo: {
                Thread* th = thread(e.id);
                if (!th || !(th->estado & Esperando) || th->esp.prazo > t) break;
                if (th->esp.tipo == EspAtraso || th->esp.tipo == EspOcupada || th->esp.tipo == EspAudio) {
                    acordar(*th, th->ctx.r[2]);
                } else {
                    th->esp.avisou = 1;
                    acordar(*th, ErrTempo);
                }
                break;
            }
            case EvVblank: vblank(); break;
            case EvFimVblank: fim_vblank(); break;
            case EvGe: ge->evento(e.p); break;
            case EvAudio: som->evento(*this); break;
            case EvIo: io->evento(*this, e.id); break;
            case EvAcordar:
                if (Thread* th = thread(e.id)) acordar(*th, e.p);
                break;
            case EvAlarme:
            case EvVtimer:
                interrupcao([this, id = e.id, p = e.p] {
                    if (const auto it = objetos.find(id); it != objetos.end()) it->second->disparar(*this, p);
                });
                break;
        }
    }
}
void Psp::vblank() {
    no_vblank = 1;
    vcount++;
    adiado = false;   // a interrupção sempre reconfere quem deve rodar
    hcount_base += 286;   // as linhas contam a partir daqui (D-569)
    if (tela_mudou) tela = tela_prox, tela_mudou = 0;
    amostrar_controle();
    std::vector<int> ids;
    for (auto& [id, o] : objetos)
        if (o->tipo == ObjThread) ids.push_back(id);
    for (int id : ids) {
        Thread* th = thread(id);
        if (!(th->estado & Esperando)) continue;
        if (th->esp.tipo == EspVblank || (th->esp.tipo == EspMultiVblank && (int32_t)(vcount - th->esp.w[0]) >= 0)) acordar(*th, 0), th->ult_vblank = vcount;
    }
    marcar(t_quadro + kQuadro, EvFimVblank, 0);
    subinterrupcao(30);
}
void Psp::fim_vblank() {
    no_vblank = 0;
    t_quadro += kQuadro;
    marcar(t_quadro + kVisivel, EvVblank, 0);
}

// ------------------------------------------------------------------ escalonador
void Psp::salvar_ctx(ContextoCpu& k) {
    std::memcpy(k.r, c.ctx.regs, sizeof k.r);
    k.pc = c.ctx.pc;
}
void Psp::repor_ctx(const ContextoCpu& k) {
    std::memcpy(c.ctx.regs, k.r, sizeof k.r);
    c.ctx.pc = k.pc;
    c.ctx.fp_modo = modo_fp(k.r[FCR31]);
}
void Psp::por_na_fila(Thread& th, bool frente) {
    auto& f = prontas[th.prio & 127];
    if (const Thread* cur = eu(); cur && th.prio < cur->prio) adiado = false;
    if (frente) f.push_front(th.uid);
    else f.push_back(th.uid);
}
void Psp::tirar_da_fila(Thread& th) {
    for (auto& f : prontas) f.erase(std::remove(f.begin(), f.end(), th.uid), f.end());
}
int Psp::pior_prio() const {
    for (int i = 0; i < 128; i++)
        if (!prontas[i].empty()) return i;
    return 128;
}
void Psp::escolher() {
    if (em_intr) return;
    Thread* cur = eu();
    if (cur && cur->estado == Rodando) {
        if (!despacho || !intr || adiado) return;
        if (pior_prio() >= cur->prio) return;
        salvar_ctx(cur->ctx);
        cur->estado = Pronta;
        cur->preemp_thr++;
        por_na_fila(*cur, true);
    }
    atual = 0, adiado = false;
    const int p = pior_prio();
    if (p == 128) return;
    Thread* th = thread(prontas[p].front());
    prontas[p].pop_front();
    if (!th) return escolher();
    th->estado = Rodando;
    th->rodou++;
    atual = th->uid;
    t += 300;
    if (th->cb_vem) {
        th->cb_vem = 0;
        for (int id : th->cbs)
            if (Callback* cb = pega<Callback>(id, ObjCallback); cb && cb->conta) {
                entrar_callback(*th, *cb);
                return repor_ctx(th->ctx);
            }
        // O callback foi cancelado ou apagado antes de começar: volta à espera.
        repor_ctx(th->ctx);
        c.ctx.regs[2] = 0;
        th->molduras.back().cb = 0;
        fim_callback();
        return escolher();
    }
    repor_ctx(th->ctx);
}
Thread* Psp::primeiro(Objeto& o, bool por_prio) {
    Thread* m = nullptr;
    for (int id : o.fila) {
        Thread* th = thread(id);
        if (!th) continue;
        if (!m || (por_prio && th->prio < m->prio)) m = th;
    }
    return m;
}
void Psp::esperar_ate(int tipo, int id, uint64_t prazo, bool cb) {
    esperar(tipo, id, 0, cb);
    Thread* th = thread(ultima_espera_);
    if (!th) return;
    if (th->cb_vem) {
        th->molduras.back().esp.prazo = prazo;  // um callback pendente entrou na frente da espera
    } else if (th->estado & Esperando) {
        th->esp.prazo = prazo;
        marcar(prazo, EvPrazo, th->uid);
    }
}
void Psp::esperar(int tipo, int id, uint32_t pont, bool cb, uint32_t w0, uint32_t w1, uint32_t w2, uint32_t w3, uint32_t w4) {
    Thread* th = eu();
    if (!th) return;
    ultima_espera_ = th->uid;
    Espera& e = th->esp;
    e = Espera{};
    e.tipo = tipo, e.id = id, e.cb = cb, e.pont = pont;
    e.w[0] = w0, e.w[1] = w1, e.w[2] = w2, e.w[3] = w3, e.w[4] = w4;
    if (pont && valido4(pont)) {
        e.prazo = t + (std::max<uint64_t>(r32(pont), 205) + 31) * 222;  // o temporizador do PSP não faz menos que 205 us
        marcar(e.prazo, EvPrazo, th->uid);
    }
    salvar_ctx(th->ctx);
    th->estado = Esperando;
    atual = 0;
    if (id)
        if (auto it = objetos.find(id); it != objetos.end()) it->second->fila.push_back(th->uid);
    if (cb) {
        ultima_viva_ = th->uid;
        rodar_callbacks(*th, false);
        ultima_viva_ = 0;
    }
}
void Psp::sair_da_espera(Thread& th) {
    if (th.esp.id)
        if (auto it = objetos.find(th.esp.id); it != objetos.end()) {
            auto& f = it->second->fila;
            f.erase(std::remove(f.begin(), f.end(), th.uid), f.end());
        }
    if (th.esp.prazo != kNunca) desmarcar(EvPrazo, th.uid);
}
void Psp::acordar(Thread& th, uint32_t r) {
    if (!(th.estado & Esperando)) return;
    const int obj = r == ErrTempo || r == ErrSolta ? th.esp.id : 0;
    sair_da_espera(th);
    if (th.esp.pont && valido4(th.esp.pont))
        w32(th.esp.pont, th.esp.avisou || th.esp.prazo <= t || th.esp.prazo == kNunca ? 0 : (uint32_t)((th.esp.prazo - t) / 222));
    th.esp = Espera{};
    th.ctx.r[2] = r;
    if (th.suspensa) {
        th.estado = Suspensa;
    } else {
        th.estado = Pronta;
        por_na_fila(th);
    }
    if (obj)
        if (const auto it = objetos.find(obj); it != objetos.end()) it->second->repassar(*this);
}
void Psp::acordar_todas(Objeto& o, uint32_t r) {
    const std::vector<int> f = o.fila;
    for (int id : f)
        if (Thread* th = thread(id)) acordar(*th, r);
    // Quem está num callback por cima da espera descobre no fim dele (Objeto::tentar ou objeto apagado).
}
void Psp::acordar_tipo(int tipo, int id, uint32_t r) {
    std::vector<int> ids;
    for (auto& [k, o] : objetos)
        if (o->tipo == ObjThread) {
            const auto* th = static_cast<Thread*>(o.get());
            if ((th->estado & Esperando) && th->esp.tipo == tipo && th->esp.id == id) ids.push_back(k);
        }
    for (int k : ids) acordar(*thread(k), r);
}

// ------------------------------------------------------------------ callbacks
bool Psp::rodar_callbacks(Thread& th, bool conferir) {
    Callback* cb = nullptr;
    for (int id : th.cbs) {
        Callback* k = pega<Callback>(id, ObjCallback);
        if (k && k->conta) {
            cb = k;
            break;
        }
    }
    if (!cb || (th.estado & (Suspensa | Dormente))) return false;
    const bool viva = th.uid == atual;
    if (viva) salvar_ctx(th.ctx);
    Moldura m;
    m.ctx = th.ctx;
    m.esperando = !conferir && (th.estado & Esperando);
    if (m.esperando) {
        m.esp = th.esp;
        sair_da_espera(th);
    }
    th.molduras.push_back(m);
    th.esp = Espera{};
    if (viva) {
        entrar_callback(th, *cb);
        repor_ctx(th.ctx);
    } else {
        // As notificações se somam até a thread ganhar o processador; só aí o callback começa.
        th.cb_vem = 1;
        if (th.estado & Esperando) {
            th.estado = Pronta;
            por_na_fila(th, th.uid == ultima_viva_);
        }
    }
    return true;
}
void Psp::entrar_callback(Thread& th, Callback& c0) {
    Callback* cb = &c0;
    th.molduras.back().cb = cb->uid;
    ContextoCpu& k = th.ctx;
    k.r[29] = (k.r[29] - 0x40) & ~15u;
    k.r[31] = kRetCallback;
    k.r[4] = cb->conta, k.r[5] = cb->arg, k.r[6] = cb->comum;
    k.pc = cb->func;
    cb->conta = 0, cb->arg = 0;
}
void Psp::fim_callback() {
    Thread* th = eu();
    if (!th || th->molduras.empty()) return;
    Moldura m = th->molduras.back();
    th->molduras.pop_back();
    if (m.cb && c.ctx.regs[2] != 0) {
        th->cbs.erase(std::remove(th->cbs.begin(), th->cbs.end(), m.cb), th->cbs.end());
        apagar(m.cb);
    }
    // O próximo callback pendente entra na mesma moldura.
    th->ctx = m.ctx;
    repor_ctx(m.ctx);
    if (!m.esperando) {
        rodar_callbacks(*th, true);
        return;
    }
    // Volta a esperar (na fila do objeto) ou descobre que a espera acabou enquanto o callback rodava.
    uint32_t r = 0;
    bool pronto = false;
    th->esp = m.esp;
    if (m.esp.id) {
        const auto it = objetos.find(m.esp.id);
        if (it == objetos.end()) r = ErrApagada, pronto = true;
        else pronto = it->second->tentar(*this, *th, r);
    } else if (m.esp.tipo == EspSono && th->acordares) {
        th->acordares--, pronto = true;
    } else if ((m.esp.tipo == EspVblank && vcount != m.esp.w[1]) || (m.esp.tipo == EspMultiVblank && (int32_t)(vcount - m.esp.w[0]) >= 0)) {
        pronto = true;
    } else if (m.esp.tipo == EspIo) {       // D-564: o aviso de que a leitura acabou é justamente o que chamou o callback
        pronto = io->colher(*this, (int)m.esp.w[0], m.esp.w[1], r);
    } else if (m.esp.tipo == EspUmd && (m.esp.w[0] & estado_umd())) {
        pronto = true;
    }
    if (!pronto && m.esp.prazo <= t) {
        r = m.esp.tipo == EspAtraso ? 0 : m.esp.tipo == EspOcupada || m.esp.tipo == EspAudio ? th->ctx.r[2] : (uint32_t)ErrTempo, pronto = true;
        th->esp.avisou = 1;
    }
    th->estado = Esperando;
    atual = 0;
    if (m.esp.id)
        if (auto it = objetos.find(m.esp.id); it != objetos.end()) it->second->fila.push_back(th->uid);
    if (pronto) return acordar(*th, r);
    if (m.esp.prazo != kNunca) marcar(m.esp.prazo, EvPrazo, th->uid);
    rodar_callbacks(*th, false);
}
void Psp::notificar(int id, uint32_t arg) {
    Callback* cb = pega<Callback>(id, ObjCallback);
    if (!cb) return;
    cb->conta++;
    cb->arg = arg;
    Thread* th = thread(cb->thread);
    if (th && th->estado == Esperando && th->esp.cb) rodar_callbacks(*th, false);
}

// ------------------------------------------------------------------ interrupções
uint32_t Psp::chamar(uint32_t func, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3) {
    if (!valido(func, 4)) return 0;
    ContextoCpu antes;
    salvar_ctx(antes);
    if (Thread* th = eu(); th && !em_intr) th->preemp_int++;
    jit::Contexto& x = c.ctx;
    x.regs[4] = a0, x.regs[5] = a1, x.regs[6] = a2, x.regs[7] = a3;
    x.regs[31] = kRetChamada;
    x.regs[29] = em_intr ? (antes.r[29] - 0x100) & ~15u : kPilhaIntr;
    x.regs[ATRASO] = 0, x.regs[PFX_SUJO] = 0;
    x.pc = func;
    em_intr++;
    fim_chamada = false;
    const uint64_t limite = t + 222000000ull * 2;
    while (!fim_chamada && parou.empty() && !c.exec->diferenca()) {
        executar(t + 200000);
        if (t > limite) parou = "uma interrupção não terminou";
    }
    fim_chamada = false;
    em_intr--;
    const uint32_t r = x.regs[2];
    repor_ctx(antes);
    return r;
}
void Psp::rodar_na_thread(uint32_t func, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t gp, const uint32_t (&w)[5]) {
    Thread* th = eu();
    if (!th || em_intr) return mpeg_put_volta(*this, w, chamar(func, a0, a1, a2));
    Moldura m;
    salvar_ctx(m.ctx);
    m.cb = -(int)th->molduras.size() - 1;
    std::memcpy(m.esp.w, w, sizeof w);
    th->molduras.push_back(m);
    jit::Contexto& x = c.ctx;
    x.regs[4] = a0, x.regs[5] = a1, x.regs[6] = a2, x.regs[28] = gp, x.regs[31] = kRetVolta;
    x.regs[29] = (m.ctx.r[29] - 0x40) & ~15u;
    x.regs[ATRASO] = 0, x.regs[PFX_SUJO] = 0;
    x.pc = func;
}
void Psp::interrupcao(std::function<void()> f) {
    if (!intr) return void(pendentes.push_back(std::move(f)));
    f();
}
void Psp::intr_ligada_mudou() {
    while (intr && !pendentes.empty()) {
        auto f = std::move(pendentes.front());
        pendentes.erase(pendentes.begin());
        f();
    }
}
void Psp::subinterrupcao(int n, int so) {
    interrupcao([this, n, so] {
        for (int k = so >= 0 ? so : 0; k < (so >= 0 ? so + 1 : 32); k++) {
            const auto it = subintr.find((uint32_t)n << 8 | (uint32_t)k);
            if (it != subintr.end() && it->second.ligada && it->second.func) chamar(it->second.func, (uint32_t)k, it->second.arg);
        }
    });
}

// ------------------------------------------------------------------ execução
void Psp::executar(uint64_t ate) {
    const uint32_t ini = c.ctx.ciclos;
    const uint64_t n = ate > t ? std::max<uint64_t>(std::min<uint64_t>(ate - t, 1u << 22) * mhz * 8 / (222 * oitavos), 1) : 1;
    c.exec->rodar(ini + (uint32_t)n);
    // `t` anda sempre a 222 MHz; com o processador em outra velocidade os ciclos dele valem mais ou menos tempo.
    uint32_t foram = c.ctx.ciclos - ini;
    if (oitavos != 8) {
        const uint64_t v = (uint64_t)foram * 222 * oitavos + resto_mhz;
        foram = (uint32_t)(v / (mhz * 8)), resto_mhz = (uint32_t)(v % (mhz * 8));
    } else if (mhz != 222) {
        const uint64_t v = (uint64_t)foram * 222 + resto_mhz;
        foram = (uint32_t)(v / mhz), resto_mhz = (uint32_t)(v % mhz);
    }
    t += foram;
    if (Thread* th = eu(); th && !em_intr) th->ciclos += foram;
    if (syscall_pend >= 0) {
        const uint32_t k = (uint32_t)syscall_pend;
        syscall_pend = -1;
        atender_syscall(k);
    }
}
void Psp::rodar_ate(uint64_t fim) {
    while (t < fim && parou.empty() && !saiu && !c.exec->diferenca()) {
        const uint64_t prox = std::min(fim, proximo_evento());
        if (atual) {
            if (prox > t) executar(prox);
        } else {
            t = std::max(t, prox);
        }
        atender_eventos();
        escolher();
    }
}
void Psp::atender_syscall(uint32_t k) {
    switch (k) {
        case SysFimThread:
            if (Thread* th = eu()) {
                th->molduras.clear();
                fim_da_thread(*th, (int32_t)c.ctx.regs[2] < 0 ? (uint32_t)ErrArgumento : c.ctx.regs[2], false);
            }
            return escolher();
        case SysFimCallback: fim_callback(); return escolher();
        case SysFimChamada: fim_chamada = true; return;
        case SysFimExtensao:
            if (Thread* th = eu(); th && !th->molduras.empty()) {
                Moldura m = th->molduras.back();
                th->molduras.pop_back();
                part_usuario.soltar(th->pilha_ext);
                th->pilha_ext = m.esp.w[0], th->tam_pilha = m.esp.w[1];
                m.ctx.r[2] = c.ctx.regs[2];
                repor_ctx(m.ctx);
            }
            return escolher();
        case SysFimVolta:
            if (Thread* th = eu(); th && !th->molduras.empty()) {
                const Moldura m = th->molduras.back();
                th->molduras.pop_back();
                const uint32_t r = c.ctx.regs[2];
                repor_ctx(m.ctx);
                mpeg_put_volta(*this, m.esp.w, r);
            }
            return escolher();
    }
    if (k >= funcoes.size()) {
        parou = "SYSCALL desconhecida " + std::to_string(k);
        return;
    }
    const Funcao* f = funcoes[k].f;
    t += 220;
    if (chamadas.size() <= k) chamadas.resize(funcoes.size());
    chamadas[k]++;
    if (Thread* th = eu(); th && !em_intr) th->funcao = k, th->chamou_de = c.ctx.regs[31];
    if (!f) {
        faltou[k]++;
        ret(0);
        return;
    }
    c.ctx.regs[allegrex::LLBIT] = 0;  // a volta do sistema desfaz o LL
    if (rastro)
        std::fprintf(stderr, "[%llu us] %d %s(%x, %x, %x, %x) ra=%08x\n", (unsigned long long)us(), atual, f->nome, a(0), a(1), a(2), a(3), c.ctx.regs[31]);
    if ((f->regras & NI) && em_intr) return ret(ErrContexto);
    if ((f->regras & ND) && (!despacho || !intr)) return ret(ErrNaoPodeEsperar);
    f->f(*this);
    escolher();
}

std::string Psp::mais_chamadas() {
    std::string s;
    for (int n = 0; n < 3; n++) {
        const auto it = std::max_element(chamadas.begin(), chamadas.end());
        if (it == chamadas.end() || !*it) break;
        const FuncaoLigada& f = funcoes[(size_t)(it - chamadas.begin())];
        char b[64];
        std::snprintf(b, sizeof b, "%s_%08X", f.lib.c_str(), f.nid);
        s += (n ? ", " : "") + std::string(f.f ? f.f->nome : b) + " " + std::to_string(*it), *it = 0;
    }
    std::fill(chamadas.begin(), chamadas.end(), 0u);
    return s.empty() ? "nenhuma" : s;
}
// Uma linha por thread: o que ela espera, a última função do sistema que chamou e de onde (D-568).
std::string Psp::situacao() {
    const auto espera = [&](const Espera& w) -> std::string {
        static const std::pair<int, const char*> nomes[] = {
            {EspSono, "sceKernelWakeupThread"}, {EspAtraso, "o tempo passar"}, {EspSema, "semáforo"}, {EspEvf, "sinalizador de eventos"}, {EspMbx, "caixa de mensagens"},
            {EspVpl, "memória (vpl)"}, {EspFpl, "memória (fpl)"}, {EspMpp, "canal de mensagens"}, {EspFim, "o fim da thread"}, {EspMutex, "mutex"}, {EspLwMutex, "mutex leve"},
            {EspTls, "tls"}, {EspVblank, "o vblank"}, {EspMultiVblank, "o vblank"}, {EspAudio, "o som"}, {EspCtrl, "o controle"}, {EspUmd, "o disco"}, {EspIo, "o arquivo"},
            {EspGe, "o GE"}, {EspDialogo, "uma janela do sistema"}, {EspModulo, "um módulo"}, {EspOcupada, "uma função demorada"}};
        std::string s = "espera " + std::to_string(w.tipo);
        for (const auto& [k, n] : nomes) if (k == w.tipo) s = std::string("espera ") + n;
        if (w.id) {
            s += " " + std::to_string(w.id);
            if (const auto o = objetos.find(w.id); o != objetos.end() && !o->second->nome.empty()) s += " \"" + o->second->nome + "\"";
        }
        if (w.prazo != kNunca) s += " por mais " + std::to_string(w.prazo > t ? (w.prazo - t) / 222 : 0) + " us";
        return s + (w.cb ? " (aceita callback)" : "");
    };
    std::string s;
    char b[160];
    int n = 0;
    for (const auto& [uid, o] : objetos) {
        if (o->tipo != ObjThread || ++n > 16) continue;
        const Thread& th = static_cast<const Thread&>(*o);
        const bool roda = uid == atual;
        std::snprintf(b, sizeof b, "thread %d \"%s\" prio %d: ", uid, th.nome.c_str(), th.prio), s += b;
        s += roda ? "rodando" : th.estado == Dormente ? "parada" : th.esp.tipo ? espera(th.esp) : "pronta";
        if (th.suspensa) s += ", suspensa";
        std::snprintf(b, sizeof b, ", em %08x; a última função foi %s, chamada de %08x\n", roda ? c.ctx.pc : th.ctx.pc,
                      !th.chamou_de ? "nenhuma" : !funcoes[th.funcao].f ? "uma que falta" : funcoes[th.funcao].f->nome, th.chamou_de);
        s += b;
    }
    std::snprintf(b, sizeof b, "interrupções %s, troca de thread %s, %zu interrupções presas; ", intr ? "ligadas" : "DESLIGADAS", despacho ? "ligada" : "DESLIGADA", pendentes.size());
    s += b + std::string("GE: ") + ge->situacao();
    if (fora_ler.vezes || fora_esc.vezes) {
        std::snprintf(b, sizeof b, "\nendereços fora da memória: %u leituras (a primeira %08x, perto de %08x), %u escritas (a primeira %08x, perto de %08x)",
                      fora_ler.vezes, fora_ler.end, fora_ler.pc, fora_esc.vezes, fora_esc.end, fora_esc.pc);
        s += b;
    }
    return s;
}

// ------------------------------------------------------------------ funções
void Psp::registrar(const char* lib, const Funcao* f, size_t n) {
    for (size_t i = 0; i < n; i++) {
        const uint32_t nid = f[i].nid ? f[i].nid : nid_do_nome(f[i].nome);
        if (por_nid.count(nid)) continue;
        por_nid[nid] = (int)funcoes.size();
        funcoes.push_back({lib, &f[i], nid});
    }
}
int Psp::achar_funcao(const std::string&, uint32_t nid) const {
    const auto it = por_nid.find(nid);
    return it == por_nid.end() ? -1 : it->second;
}

// ------------------------------------------------------------------ começo
void Psp::reiniciar() {
    c.fechar();
    objetos.clear();
    prox_uid = 0x101;
    eventos.clear();
    for (auto& f : prontas) f.clear();
    pendentes.clear();
    subintr.clear();
    tratadores.clear();
    exportados.clear();
    if (ge) ge->vram_pronta();
    sem_dono.clear();
    adiado = false, curtas = 0;
    atual = 0, despacho = intr = true, em_intr = 0, syscall_pend = -1, fim_chamada = false;
    parou.clear(), saiu = false, saida_teste.clear();
    t = 0, t_quadro = 0, vcount = 0, no_vblank = 0, hcount_base = 0;
    tela = tela_prox = {0x04000000, 512, 3}, tela_mudou = 0, modo[0] = 0, modo[1] = 480, modo[2] = 272;
    ctrl_modo = ctrl_ciclo = ctrl_fez = ctrl_quebrou = ctrl_apertou = ctrl_ant = ctrl_conta = ctrl_w = ctrl_r = 0;
    versao_sdk = versao_compilador = 0, volatil_preso = 0, umd_ativo = 1, cb_umd = 0, mhz = 222, mhz_bus = 111, resto_mhz = 0;
    std::fill(std::begin(cb_energia), std::end(cb_energia), 0);
    ctrl_ocioso[0] = ctrl_ocioso[1] = -1;
    trocar_por.clear();
    tty.clear(), funcoes.resize(funcoes_base), faltou.clear();
    fora_ler = {}, fora_esc = {}, chamadas.clear();
    std::fill(ram.begin(), ram.end(), 0);
    std::fill(vram.begin(), vram.end(), 0);
    std::fill(rapida.begin(), rapida.end(), 0);
    part_usuario.preparar(kUsuario, kUsuarioFim);
    part_kernel.preparar(0x08100000, 0x08300000);
    part_vsh.preparar(0x08400000, 0x08800000);
    part_usuario.alocar(0x4000, false, "usersystemlib");
    const auto fixa = [&](uint32_t e, uint32_t k) { w32(e, 0x03E00008), w32(e + 4, k << 6 | 0x0C); };  // jr ra; syscall k
    fixa(kRetThread, SysFimThread), fixa(kRetCallback, SysFimCallback), fixa(kRetChamada, SysFimChamada), fixa(kRetExtensao, SysFimExtensao), fixa(kRetVolta, SysFimVolta);
    allegrex::reiniciar(c.ctx, 0);
    c.ctx.ciclos = 0;
    marcar(kVisivel, EvVblank, 0);
    io->reiniciar(*this);
    ge->reiniciar();
    som->reiniciar(*this);
    util->reiniciar();
    midia = std::make_unique<Midia>();
}

}  // namespace rhemu::psp
