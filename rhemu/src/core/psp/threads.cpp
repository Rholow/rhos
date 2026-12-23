// RH-Emu — PSP: threads, callbacks, sono e tempo (ThreadManForUser), S5, D-87.
#include <algorithm>

#include "psp.hpp"

namespace rhemu::psp {

namespace {
constexpr uint32_t kAttrUsuario = 0xF8F060FF, kAttrSomem = 0x78800000, kSemEncher = 0x00100000, kLimpar = 0x00200000, kPilhaBaixa = 0x00400000;
struct Teh : Objeto {
    int thread = 0;
    uint32_t mascara = 0, func = 0, comum = 0;
    void arq(Arq& a) override { Objeto::arq(a), a.vs(thread, mascara, func, comum); }
};
enum : uint32_t { TevCria = 1, TevComeca = 2, TevAcaba = 4, TevApaga = 8 };
}  // namespace

std::unique_ptr<Objeto> novo_teh() { return std::make_unique<Teh>(); }

int Psp::criar_thread(const std::string& nome, uint32_t entrada, int prio, uint32_t pilha, uint32_t attr, uint32_t, uint32_t& erro) {
    erro = 0;
    if (pilha < 0x200) return erro = ErrTamPilha, 0;
    if (prio < 8 || prio > 0x77) return erro = ErrPrioridade, 0;
    if (entrada && !valido(entrada)) return erro = ErrEndereco, 0;
    if (attr & ~kAttrUsuario) return erro = ErrAtributo, 0;
    const uint32_t tam = (pilha + 255) & ~255u;
    const uint32_t p = pilha > kUsuarioFim - kUsuario ? 0 : part_usuario.alocar(tam, !(attr & kPilhaBaixa), "stack/" + nome);
    if (!p) return erro = ErrMemoria, 0;
    Thread* th = novo<Thread>(ObjThread, nome);
    th->attr = (attr & ~kAttrSomem) | 0x800000FF;
    th->entrada = entrada;
    th->prio = th->prio_ini = prio;
    th->pilha = p, th->tam_pilha = tam;
    th->gp = eu() ? c.ctx.regs[28] : 0;
    if (Thread* pai = eu()) th->modulo = pai->modulo;
    if (!(attr & kSemEncher)) {
        std::memset(ptr(p, tam), 0xFF, tam);
        mudou(p, tam);
        gastar(tam);
    }
    w32(p, (uint32_t)th->uid);
    despacho = true;
    return th->uid;
}
void Psp::zerar_thread(Thread& th) {
    th.ctx = ContextoCpu{};
    for (uint32_t i = 1; i < 32; i++) th.ctx.r[i] = 0xDEADBEEF;
    th.ctx.r[allegrex::HI] = th.ctx.r[allegrex::LO] = 0xDEADBEEF;
    for (uint32_t i = 0; i < 32; i++) th.ctx.r[allegrex::F0 + i] = 0x7F800001;
    for (uint32_t i = 0; i < 128; i++) th.ctx.r[allegrex::V0 + i] = 0x7F800001;
    th.ctx.r[allegrex::FCR31] = 0x00000E00;
    th.ctx.r[allegrex::PFXS] = th.ctx.r[allegrex::PFXT] = kPfxPadraoTh;
    th.ctx.r[allegrex::VCTRL + 3] = 0x3F;
    th.ctx.r[allegrex::VCTRL + 7] = 0x7772CEAB;
    th.ctx.r[allegrex::VCTRL + 8] = 0x3F800001;
    for (uint32_t i = 1; i < 8; i++) th.ctx.r[allegrex::VCTRL + 8 + i] = 0x3F800000 + (i == 1 ? 2 : 1 << i);
    th.esp = Espera{};
    th.molduras.clear();
    th.exit = (int)ErrNaoDormente;
    if (!(th.attr & kSemEncher)) std::memset(ptr(th.pilha, th.tam_pilha), 0xFF, th.tam_pilha), mudou(th.pilha, th.tam_pilha);
    // O sistema guarda 256 bytes no topo da pilha (k0 aponta para eles).
    const uint32_t k0 = th.pilha + th.tam_pilha - 0x100;
    std::memset(ptr(k0, 0x100), 0, 0x100);
    w32(k0 + 0xC0, (uint32_t)th.uid), w32(k0 + 0xC8, th.pilha), w32(k0 + 0xF8, ~0u), w32(k0 + 0xFC, ~0u);
    w32(th.pilha, (uint32_t)th.uid);
    th.ctx.r[26] = k0;
    th.ctx.r[29] = k0;
    th.ctx.r[28] = th.gp;
    th.ctx.r[31] = kRetThread;
    th.ctx.pc = th.entrada;
}
int Psp::iniciar_thread(Thread& th, uint32_t tam, uint32_t arg) {
    zerar_thread(th);
    uint32_t& sp = th.ctx.r[29];
    th.ctx.r[4] = th.ctx.r[5] = 0;
    if (arg && tam) {
        sp -= (tam + 15) & ~15u;
        th.ctx.r[4] = tam, th.ctx.r[5] = sp;
        if (uint8_t* d = ptr(sp, tam))
            if (const uint8_t* o = ptr(arg, tam)) std::memmove(d, o, tam);
    }
    sp -= 64;
    w32(sp, 0x03E00008), w32(sp + 4, SysFimThread << 6 | 0x0C), w32(sp + 8, 0x1000FFFF), w32(sp + 12, 0);
    mudou(sp, 64);
    th.ctx.r[31] = th.ctx.r[30] = sp;
    if (const Thread* cur = eu(); !cur || cur->prio <= th.prio) despacho = true;
    if (th.suspensa) {
        th.estado = Suspensa;
    } else {
        th.estado = Pronta;
        por_na_fila(th);
    }
    avisar_eventos_thread(th.uid, TevComeca);
    return 0;
}
void soltar_tls(Psp&, int thread);  // esperas.cpp
void mutexes_da_thread(Psp&, int thread);
void Psp::fim_da_thread(Thread& th, uint32_t exit, bool apagar_ela) {
    const int id = th.uid;
    if (th.estado & Esperando) sair_da_espera(th);
    tirar_da_fila(th);
    th.esp = Espera{};
    th.molduras.clear();
    th.exit = (int)exit;
    th.estado = Dormente;
    th.suspensa = 0;
    th.acordares = 0;
    if (atual == id) atual = 0;
    soltar_tls(*this, id);
    mutexes_da_thread(*this, id);
    avisar_eventos_thread(id, TevAcaba);
    Thread* v = thread(id);
    if (!v) return;
    acordar_todas(*v, exit);
    // Módulo esperando a sua thread de início ou de parada.
    for (auto& [k, o] : objetos)
        if (o->tipo == ObjModulo) {
            auto* m = static_cast<Modulo*>(o.get());
            if (m->thread_inicio != id) continue;
            m->thread_inicio = 0;
            if (m->pont_status) w32(m->pont_status, exit), m->pont_status = 0;
            m->estado = m->parando ? 2 : 1;
            if (Thread* q = thread(m->esperando)) {
                m->esperando = 0;
                acordar(*q, m->parando ? 0 : (uint32_t)m->uid);
            }
            m->parando = 0;
            apagar_ela = true;
            break;
        }
    if (apagar_ela) encerrar_thread(*v);
}
void Psp::encerrar_thread(Thread& th) {
    const int id = th.uid;
    avisar_eventos_thread(id, TevApaga);
    Thread* v = thread(id);
    if (!v) return;
    acordar_todas(*v, (uint32_t)v->exit);
    for (int cb : std::vector<int>(v->cbs)) apagar(cb);
    part_usuario.soltar(v->pilha);
    if (v->pilha_ext) part_usuario.soltar(v->pilha_ext);
    if (atual == id) atual = 0;
    apagar(id);
}
void Psp::avisar_eventos_thread(int quem, uint32_t qual) {
    for (int id : std::vector<int>(tratadores)) {
        Teh* h = pega<Teh>(id, ObjTeh);
        if (!h || !(h->mascara & qual)) continue;
        const bool serve = h->thread == quem || (uint32_t)h->thread == 0xFFFFFFF0 || (h->thread == 0 && quem == atual);
        if (!serve) continue;
        if (chamar(h->func, qual, (uint32_t)quem, h->comum) != 0) {
            tratadores.erase(std::remove(tratadores.begin(), tratadores.end(), id), tratadores.end());
            apagar(id);
        }
    }
}

namespace {

uint64_t prazo_atraso(Psp& p, uint64_t us) {
    if (us > 0x8000000000000000ull) us -= 0x8000000000000000ull;
    if (us > 0x0010000000000000ull) us >>= 12;
    return p.t + (std::max<uint64_t>(us, 205) + 23) * 222;
}
void dormir(Psp& p, bool cb) {
    Thread* th = p.eu();
    if (!th) return p.ret(ErrContexto);
    p.ret(0);
    if (th->acordares) {
        th->acordares--;
        if (cb) p.rodar_callbacks(*th, true);
        return;
    }
    p.esperar(EspSono, 0, 0, cb);
}
void atraso(Psp& p, uint64_t us, bool cb) {
    p.ret(0);
    if (!us && ++p.curtas % 2) return p.gastar_us(5), cb && p.eu() ? (void)p.rodar_callbacks(*p.eu(), true) : void();
    p.esperar_ate(EspAtraso, 0, prazo_atraso(p, us), cb);
}
void esperar_fim(Psp& p, bool cb) {
    const int id = p.s(0);
    if (!id || id == p.atual) return p.ret(ErrThid);
    if (!p.despacho || !p.intr) return p.ret(ErrNaoPodeEsperar);
    if (p.em_intr) return p.ret(ErrContexto);
    Thread* th = p.thread(id);
    if (!th) return p.ret(ErrSemThid);
    if (th->estado == Dormente) {
        p.ret((uint32_t)th->exit);
        if (cb && p.eu()) p.rodar_callbacks(*p.eu(), true);
        return;
    }
    p.esperar(EspFim, id, p.a(1), cb);
}
Thread* alvo(Psp& p, int id) { return p.thread(id ? id : p.atual); }

void info_thread(Psp& p, const Thread& th, uint32_t e, uint32_t max) {
    uint8_t b[108] = {};
    const auto u = [&](int o, uint32_t v) { std::memcpy(b + o, &v, 4); };
    u(0, 104);
    std::memcpy(b + 4, th.nome.data(), th.nome.size());
    u(36, th.attr);
    const uint32_t est = (uint32_t)(th.estado == Rodando && th.uid != p.atual ? Pronta : th.estado) | (th.suspensa ? Suspensa : 0);
    u(40, est), u(44, th.entrada), u(48, th.pilha_ext ? th.pilha_ext : th.pilha), u(52, th.tam_pilha), u(56, th.gp), u(60, (uint32_t)th.prio_ini), u(64, (uint32_t)th.prio);
    u(68, th.esp.tipo < 32 ? (uint32_t)th.esp.tipo : 1), u(72, (uint32_t)th.esp.id), u(76, th.acordares), u(80, (uint32_t)th.exit);
    const uint64_t us = th.ciclos / 222;
    std::memcpy(b + 84, &us, 8);
    u(92, th.preemp_int), u(96, th.preemp_thr), u(100, th.soltas);
    if (uint8_t* d = p.ptr(e, max)) std::memcpy(d, b, max);
}

const Funcao kThreads[] = {
    {"sceKernelCreateThread", [](Psp& p) {
        if (!p.a(0)) return p.ret(ErrGeral);
        if (!p.valido(p.a(0))) return p.ret(ErrGeral);
        uint32_t erro = 0;
        p.gastar(32000);
        const int id = p.criar_thread(p.txt(p.a(0), 64), p.a(1), p.s(2), p.a(3), p.a(4), p.a(5), erro);
        p.ret(erro ? erro : (uint32_t)id);
        if (!erro) p.avisar_eventos_thread(id, TevCria);
    }, NI},
    {"sceKernelStartThread", [](Psp& p) {
        const int id = p.s(0);
        if (!id) return p.ret(ErrThid);
        if (p.s(1) < 0 || (p.a(2) & 0x80000000)) return p.ret(ErrEndereco);
        Thread* th = p.thread(id);
        if (!th) return p.ret(ErrSemThid);
        if (th->estado != Dormente) return p.ret(ErrNaoDormente);
        p.ret(0);
        p.gastar(2000);
        // Uma thread que foi rebaixada volta à prioridade de criação quando recomeça.
        if (const Thread* cur = p.eu(); cur && th->prio < cur->prio) th->prio = th->prio_ini;
        p.iniciar_thread(*th, p.a(1), p.a(2));
    }, NI},
    {"sceKernelExitThread", [](Psp& p) {
        if (p.em_intr) return p.ret(ErrContexto);
        if (Thread* th = p.eu()) p.fim_da_thread(*th, p.s(0) < 0 ? (uint32_t)ErrArgumento : p.a(0), false);
    }},
    {"_sceKernelExitThread", [](Psp& p) {
        if (Thread* th = p.eu()) p.fim_da_thread(*th, p.a(0), false);
    }},
    {"sceKernelExitDeleteThread", [](Psp& p) {
        if (p.em_intr) return p.ret(ErrContexto);
        if (Thread* th = p.eu()) p.fim_da_thread(*th, p.a(0), true);
    }},
    {"sceKernelDeleteThread", [](Psp& p) {
        const int id = p.s(0);
        if (!id || id == p.atual) return p.ret(ErrNaoDormente);
        Thread* th = p.thread(id);
        if (!th) return p.ret(ErrSemThid);
        if (th->estado != Dormente) return p.ret(ErrNaoDormente);
        p.ret(0);
        p.gastar(15000);
        p.encerrar_thread(*th);
    }},
    {"sceKernelTerminateThread", [](Psp& p) {
        const int id = p.s(0);
        const bool novo = p.versao_sdk >= 0x03080000;
        if (novo && p.em_intr) return p.ret(ErrContexto);
        if (novo && !p.despacho) return p.ret(ErrNaoPodeEsperar);
        if (!id || id == p.atual) return p.ret(ErrThid);
        Thread* th = p.thread(id);
        if (!th) return p.ret(ErrSemThid);
        if (th->estado == Dormente) return p.ret(ErrDormente);
        p.ret(0);
        th->prio = th->prio_ini;
        p.fim_da_thread(*th, ErrTerminada, false);
        p.adiado = true;
    }},
    {"sceKernelTerminateDeleteThread", [](Psp& p) {
        const int id = p.s(0);
        if (!id || id == p.atual) return p.ret(ErrThid);
        if (!p.despacho && p.versao_sdk >= 0x03080000) return p.ret(ErrNaoPodeEsperar);
        Thread* th = p.thread(id);
        if (!th) return p.ret(ErrSemThid);
        p.ret(0);
        if (th->estado == Dormente) p.encerrar_thread(*th);
        else p.fim_da_thread(*th, ErrTerminada, true), p.adiado = true;
    }},
    {"sceKernelSleepThread", [](Psp& p) { dormir(p, false); }, NI | ND},
    {"sceKernelSleepThreadCB", [](Psp& p) { dormir(p, true); }, NI | ND},
    {"sceKernelWakeupThread", [](Psp& p) {
        const int id = p.s(0);
        if (id == p.atual && !p.em_intr) return p.ret(ErrThid);
        if (!id) return p.ret(ErrThid);
        Thread* th = p.thread(id);
        if (!th) return p.ret(ErrSemThid);
        if (th->estado == Dormente) return p.ret(ErrDormente);
        p.ret(0);
        if ((th->estado & Esperando) && th->esp.tipo == EspSono) p.acordar(*th, 0);
        else th->acordares++;
    }},
    {"sceKernelCancelWakeupThread", [](Psp& p) {
        Thread* th = alvo(p, p.s(0));
        if (!th) return p.ret(ErrSemThid);
        p.ret(th->acordares);
        th->acordares = 0;
    }},
    {"sceKernelDelayThread", [](Psp& p) { atraso(p, p.a(0), false); }, NI | ND},
    {"sceKernelDelayThreadCB", [](Psp& p) { atraso(p, p.a(0), true); }, NI | ND},
    {"sceKernelDelaySysClockThread", [](Psp& p) {
        if (!p.valido(p.a(0), 8)) return p.ret(ErrGeral);
        atraso(p, p.ler<uint64_t>(p.a(0)), false);
    }, NI | ND},
    {"sceKernelDelaySysClockThreadCB", [](Psp& p) {
        if (!p.valido(p.a(0), 8)) return p.ret(ErrGeral);
        atraso(p, p.ler<uint64_t>(p.a(0)), true);
    }, NI | ND},
    {"sceKernelWaitThreadEnd", [](Psp& p) { esperar_fim(p, false); }},
    {"sceKernelWaitThreadEndCB", [](Psp& p) { esperar_fim(p, true); }},
    {"sceKernelSuspendThread", [](Psp& p) {
        const int id = p.s(0);
        if (!id || id == p.atual) return p.ret(ErrThid);
        Thread* th = p.thread(id);
        if (!th) return p.ret(ErrSemThid);
        if (th->estado == Dormente) return p.ret(ErrDormente);
        if (th->suspensa) return p.ret(ErrSuspensa);
        th->suspensa = 1;
        if (th->estado == Pronta) p.tirar_da_fila(*th), th->estado = Suspensa;
        p.ret(0);
    }},
    {"sceKernelResumeThread", [](Psp& p) {
        const int id = p.s(0);
        if (!id || id == p.atual) return p.ret(ErrThid);
        Thread* th = p.thread(id);
        if (!th) return p.ret(ErrSemThid);
        if (!th->suspensa) return p.ret(ErrNaoSuspensa);
        th->suspensa = 0;
        if (th->estado == Suspensa) th->estado = Pronta, p.por_na_fila(*th);
        else if (th->estado == Esperando && th->esp.cb) p.rodar_callbacks(*th, false);
        p.ret(0);
    }},
    {"sceKernelReleaseWaitThread", [](Psp& p) {
        const int id = p.s(0);
        if (!id || id == p.atual) return p.ret(ErrThid);
        Thread* th = p.thread(id);
        if (!th) return p.ret(ErrSemThid);
        if (!(th->estado & Esperando) || th->esp.tipo == EspModulo || th->esp.tipo == EspOcupada) return p.ret(ErrNaoEspera);
        th->soltas++;
        p.acordar(*th, ErrSolta);
        p.ret(0);
    }},
    {"sceKernelGetThreadId", [](Psp& p) { p.ret((uint32_t)p.atual); }, NI},
    {"sceKernelGetThreadCurrentPriority", [](Psp& p) {
        if (p.em_intr) return p.ret(ErrContexto);
        p.ret(p.eu() ? (uint32_t)p.eu()->prio : 0x7F);
    }},
    {"sceKernelGetThreadExitStatus", [](Psp& p) {
        Thread* th = p.thread(p.s(0));
        if (!th) return p.ret(ErrSemThid);
        p.ret(th->estado == Dormente ? (uint32_t)th->exit : (uint32_t)ErrNaoDormente);
    }},
    {"sceKernelGetThreadStackFreeSize", [](Psp& p) {
        Thread* th = alvo(p, p.s(0));
        if (!th) return p.ret(ErrSemThid);
        const uint32_t base = th->pilha_ext ? th->pilha_ext : th->pilha;
        uint32_t n = 0;
        while (n + 0x10 < th->tam_pilha && p.r8(base + 0x10 + n) == 0xFF) n++;
        p.ret(n & ~3u);
    }},
    {"sceKernelCheckThreadStack", [](Psp& p) {
        Thread* th = p.eu();
        if (!th) return p.ret(~0u);
        const uint32_t base = th->pilha_ext ? th->pilha_ext : th->pilha;
        p.ret(p.c.ctx.regs[29] - base);
    }},
    {"sceKernelChangeThreadPriority", [](Psp& p) {
        Thread* th = alvo(p, p.s(0));
        int prio = p.s(1);
        if (!prio && p.eu()) prio = p.eu()->prio;
        if (!th) return p.ret(ErrSemThid);
        if (th->estado == Dormente) return p.ret(ErrDormente);
        if (prio < 8 || prio > 0x77) return p.ret(ErrPrioridade);
        if (th->estado == Pronta) p.tirar_da_fila(*th);
        const int antes = th->prio;
        th->prio = prio;
        if (th->estado == Pronta) p.por_na_fila(*th);
        p.ret(0);
        // Mudar a própria prioridade deixa quem já esperava na mesma prioridade passar na frente.
        p.adiado = false;
        (void)antes;
        if (th->uid == p.atual && p.despacho && p.intr && !p.prontas[prio].empty()) {
            p.salvar_ctx(th->ctx);
            th->estado = Pronta;
            p.por_na_fila(*th);
            p.atual = 0;
        }
    }},
    {"sceKernelRotateThreadReadyQueue", [](Psp& p) {
        Thread* cur = p.eu();
        int prio = p.s(0);
        if (!prio && cur) prio = cur->prio;
        if (prio < 8 || prio > 0x77) return p.ret(ErrPrioridade);
        p.ret(0);
        p.adiado = false;
        auto& f = p.prontas[prio];
        if (f.empty()) return;
        if (cur && cur->prio == prio && cur->estado == Rodando) {
            if (!p.despacho || !p.intr) return;
            p.salvar_ctx(cur->ctx);
            cur->estado = Pronta;
            p.por_na_fila(*cur);
            p.atual = 0;
        } else {
            f.push_back(f.front());
            f.pop_front();
        }
    }},
    {"sceKernelChangeCurrentThreadAttr", [](Psp& p) {
        if ((p.a(0) | p.a(1)) & ~0x4000u) return p.ret(ErrAtributo);
        Thread* th = p.eu();
        if (!th) return p.ret(ErrContexto);
        th->attr = (th->attr & ~p.a(0)) | p.a(1);
        p.ret(0);
    }},
    {"sceKernelExtendThreadStack", [](Psp& p) {
        // Roda a função com uma pilha própria e devolve o que ela devolver.
        const uint32_t tam = p.a(0), func = p.a(1), arg = p.a(2);
        if (tam < 512) return p.ret(ErrTamPilha);
        Thread* th = p.eu();
        if (!th) return p.ret(ErrContexto);
        const uint32_t pi = p.part_usuario.alocar(tam, true, "stack/ext");
        if (!pi) return p.ret(ErrMemoria);
        std::memset(p.ptr(pi, tam & ~3u), 0xFF, tam & ~3u);
        Moldura m;
        p.salvar_ctx(m.ctx);
        m.cb = -(int)th->molduras.size() - 1;
        m.esp.w[0] = th->pilha_ext, m.esp.w[1] = th->tam_pilha;
        th->molduras.push_back(m);
        th->pilha_ext = pi, th->tam_pilha = (tam + 255) & ~255u;
        p.w32(pi, (uint32_t)th->uid);
        p.c.ctx.regs[4] = arg;
        p.c.ctx.regs[29] = pi + th->tam_pilha - 0x40;
        p.c.ctx.regs[31] = kRetExtensao;
        p.c.ctx.pc = func;
    }},
    {"sceKernelSuspendDispatchThread", [](Psp& p) {
        if (!p.intr) return p.ret(ErrCpuDi);
        p.ret(p.despacho);
        p.despacho = false;
    }, NI},
    {"sceKernelResumeDispatchThread", [](Psp& p) {
        if (!p.intr) return p.ret(ErrCpuDi);
        p.despacho = p.a(0) != 0;
        p.ret(0);
    }, NI},
    {"sceKernelReferThreadStatus", [](Psp& p) {
        Thread* th = alvo(p, p.s(0));
        if (!th) return p.ret(ErrSemThid);
        if (!p.valido(p.a(1), 4)) return p.ret(ErrEndereco);
        const uint32_t tam = p.r32(p.a(1));
        const uint32_t cheio = p.versao_sdk > 0x02060010 ? 108 : 104;
        if (cheio == 108 && tam > 108) return p.ret(ErrTamanho);
        info_thread(p, *th, p.a(1), std::min<uint32_t>(tam, cheio));
        if (tam) p.w32(p.a(1), cheio);
        p.ret(0);
    }},
    {"sceKernelReferThreadRunStatus", [](Psp& p) {
        Thread* th = alvo(p, p.s(0));
        if (!th) return p.ret(ErrSemThid);
        if (!p.valido(p.a(1), 4)) return p.ret(ErrGeral);
        const uint32_t e = p.a(1), tam = p.r32(e);
        if (tam) {
            const uint32_t v[11] = {44, (uint32_t)th->estado | (th->suspensa ? Suspensa : 0), (uint32_t)th->prio, (uint32_t)th->esp.tipo, (uint32_t)th->esp.id,
                                    th->acordares, (uint32_t)(th->ciclos / 222), (uint32_t)(th->ciclos / 222 >> 32), th->preemp_int, th->preemp_thr, th->soltas};
            for (uint32_t i = 0; i < 11 && 4 * i < tam; i++) p.w32(e + 4 * i, v[i]);
        }
        p.ret(0);
    }},
    {"sceKernelReferSystemStatus", [](Psp& p) {
        const uint32_t e = p.a(0);
        if (p.valido(e, 4) && p.r32(e)) {
            const uint32_t v[7] = {28, 0, 0, 0, 0, 0, 0};
            for (uint32_t i = 0; i < 7 && 4 * i < p.r32(e); i++) p.w32(e + 4 * i, v[i]);
        }
        p.ret(0);
    }},
    {"sceKernelReferThreadProfiler", [](Psp& p) { p.ret(0); }},
    {"sceKernelReferGlobalProfiler", [](Psp& p) { p.ret(0); }},
    {"sceKernelGetThreadmanIdType", [](Psp& p) {
        const auto it = p.objetos.find(p.s(0));
        static const uint8_t k[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14};
        if (it == p.objetos.end() || it->second->tipo > ObjTls) return p.ret(ErrArgumento);
        p.ret(k[it->second->tipo]);
    }},
    {"sceKernelGetThreadmanIdList", [](Psp& p) {
        const uint32_t tipo = p.a(0), e = p.a(1), max = p.a(2), pn = p.a(3);
        if (max >= 0x8000000) return p.ret(ErrEndereco);
        if (max && !p.valido(e)) return p.ret(ErrArgumento);
        if (!(tipo >= 1 && tipo <= 14) && !(tipo >= 64 && tipo <= 67)) return p.ret(ErrTipo);
        uint32_t n = 0;
        for (auto& [id, o] : p.objetos) {
            bool serve = tipo < 64 && o->tipo == (int)tipo;
            if (tipo >= 64 && o->tipo == ObjThread) {
                const auto* th = static_cast<Thread*>(o.get());
                serve = tipo == 64   ? (th->estado & Esperando) && th->esp.tipo == EspSono
                        : tipo == 65 ? (th->estado & Esperando) && th->esp.tipo == EspAtraso
                        : tipo == 66 ? th->suspensa != 0
                                     : th->estado == Dormente;
            }
            if (!serve) continue;
            if (n < max) p.w32(e + 4 * n, (uint32_t)id);
            n++;
        }
        if (p.valido(pn, 4)) p.w32(pn, n);
        p.ret(std::min(n, max));
    }},
    {"sceKernelRegisterThreadEventHandler", [](Psp& p) {
        const uint32_t th = p.a(1), masc = p.a(2);
        if (!p.a(0)) return p.ret(ErrGeral);
        if (!th && masc != TevAcaba) return p.ret(ErrAtributo);
        if (th != 0xFFFFFFF0 && th && !p.thread((int)th)) return p.ret(ErrSemThid);
        if (masc & ~15u) return p.ret(ErrMascara);
        Teh* h = p.novo<Teh>(ObjTeh, p.txt(p.a(0), 32));
        h->thread = (int)th, h->mascara = masc, h->func = p.a(3), h->comum = p.a(4);
        p.tratadores.push_back(h->uid);
        p.ret((uint32_t)h->uid);
    }},
    {"sceKernelReleaseThreadEventHandler", [](Psp& p) {
        if (!p.pega<Teh>(p.s(0), ObjTeh)) return p.ret(ErrSemTeh);
        p.tratadores.erase(std::remove(p.tratadores.begin(), p.tratadores.end(), p.s(0)), p.tratadores.end());
        p.apagar(p.s(0));
        p.ret(0);
    }},
    {"sceKernelReferThreadEventHandlerStatus", [](Psp& p) {
        Teh* h = p.pega<Teh>(p.s(0), ObjTeh);
        if (!h) return p.ret(ErrSemTeh);
        const uint32_t e = p.a(1);
        if (p.valido(e, 52) && p.r32(e)) {
            p.w32(e, 52), p.w_txt(e + 4, h->nome, 32);
            p.w32(e + 36, (uint32_t)h->thread), p.w32(e + 40, h->mascara), p.w32(e + 44, h->func), p.w32(e + 48, h->comum);
        }
        p.ret(0);
    }},
    // ---------------------------------------------------------------- callbacks
    {"sceKernelCreateCallback", [](Psp& p) {
        if (!p.a(0)) return p.ret(ErrGeral);
        if (p.a(1) & 0xF0000000) return p.ret(ErrEndereco);
        Callback* cb = p.novo<Callback>(ObjCallback, p.txt(p.a(0), 32));
        cb->thread = p.atual, cb->func = p.a(1), cb->comum = p.a(2);
        if (Thread* th = p.eu()) th->cbs.push_back(cb->uid);
        p.ret((uint32_t)cb->uid);
    }},
    {"sceKernelDeleteCallback", [](Psp& p) {
        Callback* cb = p.pega<Callback>(p.s(0), ObjCallback);
        if (!cb) return p.ret(ErrSemCb);
        if (Thread* th = p.thread(cb->thread)) th->cbs.erase(std::remove(th->cbs.begin(), th->cbs.end(), cb->uid), th->cbs.end());
        p.apagar(cb->uid);
        p.ret(0);
    }},
    {"sceKernelNotifyCallback", [](Psp& p) {
        if (!p.pega<Callback>(p.s(0), ObjCallback)) return p.ret(ErrSemCb);
        p.ret(0);
        p.notificar(p.s(0), p.a(1));
    }},
    {"sceKernelCancelCallback", [](Psp& p) {
        Callback* cb = p.pega<Callback>(p.s(0), ObjCallback);
        if (!cb) return p.ret(ErrSemCb);
        cb->conta = cb->arg = 0;
        p.ret(0);
    }},
    {"sceKernelGetCallbackCount", [](Psp& p) {
        Callback* cb = p.pega<Callback>(p.s(0), ObjCallback);
        p.ret(cb ? cb->conta : (uint32_t)ErrSemCb);
    }},
    {"sceKernelCheckCallback", [](Psp& p) {
        Thread* th = p.eu();
        if (!th) return p.ret(0);
        for (const Moldura& m : th->molduras)
            if (m.cb > 0) return p.ret(ErrContexto);
        p.ret(1);
        if (!p.rodar_callbacks(*th, true)) p.ret(0);
    }},
    {"sceKernelReferCallbackStatus", [](Psp& p) {
        Callback* cb = p.pega<Callback>(p.s(0), ObjCallback);
        if (!cb) return p.ret(ErrSemCb);
        const uint32_t e = p.a(1);
        if (p.valido(e, 56) && p.r32(e)) {
            p.w32(e, 56), p.w_txt(e + 4, cb->nome, 32);
            p.w32(e + 36, (uint32_t)cb->thread), p.w32(e + 40, cb->func), p.w32(e + 44, cb->comum), p.w32(e + 48, cb->conta), p.w32(e + 52, cb->arg);
        }
        p.ret(0);
    }},
    // ---------------------------------------------------------------- tempo
    {"sceKernelGetSystemTimeWide", [](Psp& p) { p.gastar(600), p.ret64(p.us()); }},
    {"sceKernelGetSystemTimeLow", [](Psp& p) { p.gastar(100), p.ret((uint32_t)p.us()); }},
    {"sceKernelGetSystemTime", [](Psp& p) {
        if (p.valido(p.a(0), 8)) p.w64(p.a(0), p.us());
        p.gastar(100), p.ret(0);
    }},
    {"sceKernelSysClock2USec", [](Psp& p) {
        const uint64_t v = p.ler<uint64_t>(p.a(0));
        if (p.a(1)) p.w32(p.a(1), p.a(2) ? (uint32_t)(v / 1000000) : (uint32_t)v);
        if (p.a(2)) p.w32(p.a(2), (uint32_t)(v % 1000000));
        p.ret(0);
    }},
    {"sceKernelSysClock2USecWide", [](Psp& p) {
        const uint64_t v = p.a64(0);
        if (p.a(2)) p.w32(p.a(2), p.a(3) ? (uint32_t)(v / 1000000) : (uint32_t)v);
        if (p.a(3)) p.w32(p.a(3), (uint32_t)(v % 1000000));
        p.ret(0);
    }},
    {"sceKernelUSec2SysClock", [](Psp& p) {
        if (p.a(1)) p.w64(p.a(1), p.a(0));
        p.ret(0);
    }},
    {"sceKernelUSec2SysClockWide", [](Psp& p) { p.ret64(p.a(0)); }},
};
}  // namespace

void registrar_threads(Psp& p) { PSP_FUNCS(p, "ThreadManForUser", kThreads); }

}  // namespace rhemu::psp
