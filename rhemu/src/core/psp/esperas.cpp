// RH-Emu — PSP: semáforos, flags de evento, caixas, canos, mutexes, reservas de memória, TLS, alarmes e
// temporizadores virtuais (ThreadManForUser e Kernel_Library), S5, D-87.
//
// Toda espera guarda o que precisa em Thread::esp.w[]; quem libera o objeto percorre a fila e acorda quem já pode
// seguir. `tentar` faz a mesma conta para uma thread só, quando ela volta de um callback.
#include <algorithm>

#include "psp.hpp"

namespace rhemu::psp {

namespace {

constexpr uint32_t kPorPrio = 0x100;

// sceKernelRefer*Status: tamanho, nome e palavras a partir do atributo.
void referir(Psp& p, uint32_t e, const Objeto& o, std::initializer_list<uint32_t> v) {
    if (p.valido(e, 4) && p.r32(e)) {
        p.w32(e, 36 + 4 * (uint32_t)v.size());
        p.w_txt(e + 4, o.nome, 32);
        uint32_t k = e + 36;
        for (uint32_t x : v) p.w32(k, x), k += 4;
    }
    p.ret(0);
}
uint32_t esperando(const Objeto& o) { return (uint32_t)o.fila.size(); }
void contar_espera(Psp& p, uint32_t e, const Objeto& o) {
    if (p.valido4(e)) p.w32(e, esperando(o));
}
void apagar_objeto(Psp& p, Objeto& o) {
    p.acordar_todas(o, ErrApagada);
    p.apagar(o.uid);
    p.ret(0);
}
// Prazo tão curto que o PSP devolve na hora, sem trocar de thread.
bool prazo_na_hora(Psp& p, uint32_t e) {
    if (!e || !p.valido4(e) || p.r32(e) > 1) return false;
    // Com 1 us o resultado varia de uma vez para outra no PSP: quase sempre volta na hora, às vezes troca de thread.
    if (p.r32(e) == 1 && ++p.curtas % 4 == 0) return false;
    p.gastar_us(5);
    p.ret(ErrTempo);
    return true;
}
void cb_agora(Psp& p, bool cb) {
    if (cb && p.eu()) p.rodar_callbacks(*p.eu(), true);
}

// ------------------------------------------------------------------ semáforo
struct Sema : Objeto {
    int ini = 0, conta = 0, max = 0;
    void arq(Arq& a) override { Objeto::arq(a), a.vs(ini, conta, max); }
    bool tentar(Psp& p, Thread& th, uint32_t& r) override {
        r = 0;
        const Thread* v = p.primeiro(*this, attr & kPorPrio);
        if (v && !((attr & kPorPrio) && th.prio < v->prio)) return false;
        return conta >= (int)th.esp.w[0] ? (conta -= (int)th.esp.w[0], true) : false;
    }
    void repassar(Psp& p) override { soltar(p); }
    void soltar(Psp& p) {
        while (Thread* th = p.primeiro(*this, attr & kPorPrio)) {
            if (conta < (int)th->esp.w[0]) break;
            conta -= (int)th->esp.w[0];
            p.acordar(*th, 0);
        }
    }
};
void espera_sema(Psp& p, bool cb) {
    Sema* o = p.pega<Sema>(p.s(0), ObjSema);
    if (!o) return p.ret(ErrSemSema);
    const int n = p.s(1);
    if (n > o->max || n <= 0) return p.ret(ErrConta);
    if (o->fila.empty() && o->conta >= n) {
        o->conta -= n;
        p.ret(0);
        return cb_agora(p, cb);
    }
    if (prazo_na_hora(p, p.a(2))) return;
    p.esperar(EspSema, o->uid, p.a(2), cb, (uint32_t)n);
}
const Funcao kSema[] = {
    {"sceKernelCreateSema", [](Psp& p) {
        if (!p.a(0)) return p.ret(ErrGeral);
        if (p.a(1) >= 0x200) return p.ret(ErrAtributo);
        Sema* o = p.novo<Sema>(ObjSema, p.txt(p.a(0), 32));
        o->attr = p.a(1), o->ini = o->conta = p.s(2), o->max = p.s(3);
        p.ret((uint32_t)o->uid);
    }},
    {"sceKernelDeleteSema", [](Psp& p) {
        Sema* o = p.pega<Sema>(p.s(0), ObjSema);
        o ? apagar_objeto(p, *o) : p.ret(ErrSemSema);
    }},
    {"sceKernelSignalSema", [](Psp& p) {
        Sema* o = p.pega<Sema>(p.s(0), ObjSema);
        if (!o) return p.ret(ErrSemSema);
        if ((int64_t)o->conta + p.s(1) - (int)esperando(*o) > o->max) return p.ret(ErrSemaCheia);
        o->conta += p.s(1);
        p.ret(0);
        o->soltar(p);
    }},
    {"sceKernelWaitSema", [](Psp& p) { espera_sema(p, false); }, NI | ND},
    {"sceKernelWaitSemaCB", [](Psp& p) { espera_sema(p, true); }, NI | ND},
    {"sceKernelPollSema", [](Psp& p) {
        Sema* o = p.pega<Sema>(p.s(0), ObjSema);
        if (p.s(1) <= 0) return p.ret(ErrConta);
        if (!o) return p.ret(ErrSemSema);
        if (o->conta < p.s(1) || !o->fila.empty()) return p.ret(ErrSemaZero);
        o->conta -= p.s(1);
        p.ret(0);
    }},
    {"sceKernelCancelSema", [](Psp& p) {
        Sema* o = p.pega<Sema>(p.s(0), ObjSema);
        if (!o) return p.ret(ErrSemSema);
        if (p.s(1) > o->max) return p.ret(ErrConta);
        contar_espera(p, p.a(2), *o);
        o->conta = p.s(1) < 0 ? o->ini : p.s(1);
        p.ret(0);
        p.acordar_todas(*o, ErrCancelada);
    }},
    {"sceKernelReferSemaStatus", [](Psp& p) {
        Sema* o = p.pega<Sema>(p.s(0), ObjSema);
        if (!o) return p.ret(ErrSemSema);
        referir(p, p.a(1), *o, {o->attr, (uint32_t)o->ini, (uint32_t)o->conta, (uint32_t)o->max, esperando(*o)});
    }},
};

// ------------------------------------------------------------------ flag de evento
struct Evf : Objeto {
    uint32_t ini = 0, atual = 0;
    void arq(Arq& a) override { Objeto::arq(a), a.vs(ini, atual); }
    // modo: 1 = qualquer bit, 0x10 = limpa tudo, 0x20 = limpa os pedidos
    bool serve(Psp& p, uint32_t bits, uint32_t modo, uint32_t pont) {
        if (modo & 1 ? !(atual & bits) : (atual & bits) != bits) return false;
        if (p.valido4(pont)) p.w32(pont, atual);
        if (modo & 0x20) atual &= ~bits;
        if (modo & 0x10) atual = 0;
        return true;
    }
    bool tentar(Psp& p, Thread& th, uint32_t& r) override { return r = 0, serve(p, th.esp.w[0], th.esp.w[1], th.esp.w[2]); }
    void soltar(Psp& p) {
        for (int id : std::vector<int>(fila))
            if (Thread* th = p.thread(id))
                if (serve(p, th->esp.w[0], th->esp.w[1], th->esp.w[2])) p.acordar(*th, 0);
    }
};
bool modo_evf_ruim(Psp& p) {
    const uint32_t m = p.a(2);
    if ((m & ~0x31u) || (m & 0x30) == 0x30) return p.ret(ErrModo), true;
    if (!p.a(1)) return p.ret(ErrEvfPadrao), true;
    return false;
}
void espera_evf(Psp& p, bool cb) {
    if (modo_evf_ruim(p)) return;
    if (!p.despacho || !p.intr) return p.ret(ErrNaoPodeEsperar);
    Evf* o = p.pega<Evf>(p.s(0), ObjEvf);
    if (!o) return p.ret(ErrSemEvf);
    if (o->serve(p, p.a(1), p.a(2), p.a(3))) return p.ret(0), cb_agora(p, cb);
    if (!o->fila.empty() && !(o->attr & 0x200)) return p.ret(ErrEvfMulti);
    if (prazo_na_hora(p, p.a(4))) return;
    if (p.valido4(p.a(3))) p.w32(p.a(3), o->atual);
    p.esperar(EspEvf, o->uid, p.a(4), cb, p.a(1), p.a(2), p.a(3));
}
const Funcao kEvf[] = {
    {"sceKernelCreateEventFlag", [](Psp& p) {
        if (!p.a(0)) return p.ret(ErrGeral);
        if (p.a(1) & 0x100 || p.a(1) >= 0x400) return p.ret(ErrAtributo);
        Evf* o = p.novo<Evf>(ObjEvf, p.txt(p.a(0), 32));
        o->attr = p.a(1), o->ini = o->atual = p.a(2);
        p.ret((uint32_t)o->uid);
    }},
    {"sceKernelDeleteEventFlag", [](Psp& p) {
        Evf* o = p.pega<Evf>(p.s(0), ObjEvf);
        o ? apagar_objeto(p, *o) : p.ret(ErrSemEvf);
    }},
    {"sceKernelSetEventFlag", [](Psp& p) {
        Evf* o = p.pega<Evf>(p.s(0), ObjEvf);
        if (!o) return p.ret(ErrSemEvf);
        o->atual |= p.a(1);
        p.ret(0);
        o->soltar(p);
    }},
    {"sceKernelClearEventFlag", [](Psp& p) {
        Evf* o = p.pega<Evf>(p.s(0), ObjEvf);
        if (!o) return p.ret(ErrSemEvf);
        o->atual &= p.a(1);
        p.ret(0);
    }},
    {"sceKernelWaitEventFlag", [](Psp& p) { espera_evf(p, false); }, NI},
    {"sceKernelWaitEventFlagCB", [](Psp& p) { espera_evf(p, true); }, NI},
    {"sceKernelPollEventFlag", [](Psp& p) {
        if (modo_evf_ruim(p)) return;
        Evf* o = p.pega<Evf>(p.s(0), ObjEvf);
        if (!o) return p.ret(ErrSemEvf);
        if (o->serve(p, p.a(1), p.a(2), p.a(3))) return p.ret(0);
        if (p.valido4(p.a(3))) p.w32(p.a(3), o->atual);
        p.ret(!o->fila.empty() && !(o->attr & 0x200) ? ErrEvfMulti : ErrEvfCond);
    }},
    {"sceKernelCancelEventFlag", [](Psp& p) {
        Evf* o = p.pega<Evf>(p.s(0), ObjEvf);
        if (!o) return p.ret(ErrSemEvf);
        contar_espera(p, p.a(2), *o);
        o->atual = p.a(1);
        p.ret(0);
        for (int id : o->fila)
            if (Thread* th = p.thread(id); th && p.valido4(th->esp.w[2])) p.w32(th->esp.w[2], o->atual);
        p.acordar_todas(*o, ErrCancelada);
    }},
    {"sceKernelReferEventFlagStatus", [](Psp& p) {
        Evf* o = p.pega<Evf>(p.s(0), ObjEvf);
        if (!o) return p.ret(ErrSemEvf);
        referir(p, p.a(1), *o, {o->attr, o->ini, o->atual, esperando(*o)});
    }},
};

// ------------------------------------------------------------------ caixa de mensagens (lista circular na memória do jogo)
struct Mbx : Objeto {
    // O PSP guarda só a última mensagem; a lista é circular e fica na memória do jogo.
    uint32_t ultima = 0, n = 0;
    void arq(Arq& a) override { Objeto::arq(a), a.vs(ultima, n); }
    uint32_t primeira(Psp& p) const { return ultima ? p.r32(ultima) : 0; }
    // 0 ou o erro de uma lista que o jogo estragou.
    uint32_t tirar(Psp& p, uint32_t onde) {
        const uint32_t m = primeira(p);
        if (!p.valido4(m)) return ErrEndereco;
        if (m == ultima) {
            if (n > 1) return ErrMbxRepetida;
            ultima = 0;
        } else {
            p.w32(ultima, p.r32(m));
        }
        n--;
        p.w32(onde, m);
        return 0;
    }
    bool tentar(Psp& p, Thread& th, uint32_t& r) override {
        r = 0;
        if (!n) return false;
        r = tirar(p, th.esp.w[0]);
        return true;
    }
};
void recebe_mbx(Psp& p, bool cb) {
    Mbx* o = p.pega<Mbx>(p.s(0), ObjMbx);
    if (!o) return p.ret(ErrSemMbx);
    if (o->n) return p.ret(o->tirar(p, p.a(1))), cb_agora(p, cb);
    if (prazo_na_hora(p, p.a(2))) return;
    p.esperar(EspMbx, o->uid, p.a(2), cb, p.a(1));
}
const Funcao kMbx[] = {
    {"sceKernelCreateMbx", [](Psp& p) {
        if (!p.a(0)) return p.ret(ErrGeral);
        if (p.a(1) & ~0x5FFu) return p.ret(ErrAtributo);
        Mbx* o = p.novo<Mbx>(ObjMbx, p.txt(p.a(0), 32));
        o->attr = p.a(1);
        p.ret((uint32_t)o->uid);
    }},
    {"sceKernelDeleteMbx", [](Psp& p) {
        Mbx* o = p.pega<Mbx>(p.s(0), ObjMbx);
        o ? apagar_objeto(p, *o) : p.ret(ErrSemMbx);
    }},
    {"sceKernelSendMbx", [](Psp& p) {
        Mbx* o = p.pega<Mbx>(p.s(0), ObjMbx);
        const uint32_t m = p.a(1);
        if (!o) return p.ret(ErrSemMbx);
        if (!p.valido(m, 4)) return p.ret(ErrEndereco);
        p.ret(0);
        if (Thread* th = p.primeiro(*o, o->attr & kPorPrio)) {
            p.w32(th->esp.w[0], m);
            return p.acordar(*th, 0);
        }
        if (!o->n) {
            p.w32(m, m);
            o->ultima = m;
        } else {
            uint32_t k = o->primeira(p);
            for (uint32_t i = 0; i < o->n && p.valido4(k); i++, k = p.r32(k))
                if (k == m) return p.ret(ErrMbxRepetida);
            const uint32_t u = o->ultima;
            uint32_t ant = u, x = o->primeira(p), i = o->n;
            if (o->attr & 0x400) {  // por prioridade da mensagem
                const uint8_t mp = p.r8(m + 4);
                for (i = 0; i < o->n && p.valido4(x) && p.r8(x + 4) <= mp; i++) ant = x, x = p.r32(x);
            }
            p.w32(m, x), p.w32(ant, m);
            if (i == o->n) o->ultima = m;
        }
        o->n++;
    }},
    {"sceKernelReceiveMbx", [](Psp& p) { recebe_mbx(p, false); }, NI | ND},
    {"sceKernelReceiveMbxCB", [](Psp& p) { recebe_mbx(p, true); }, NI | ND},
    {"sceKernelPollMbx", [](Psp& p) {
        Mbx* o = p.pega<Mbx>(p.s(0), ObjMbx);
        if (!o) return p.ret(ErrSemMbx);
        if (!o->n) return p.ret(ErrMbxVazia);
        p.ret(o->tirar(p, p.a(1)));
    }},
    {"sceKernelCancelReceiveMbx", [](Psp& p) {
        Mbx* o = p.pega<Mbx>(p.s(0), ObjMbx);
        if (!o) return p.ret(ErrSemMbx);
        contar_espera(p, p.a(1), *o);
        p.ret(0);
        p.acordar_todas(*o, ErrCancelada);
    }},
    {"sceKernelReferMbxStatus", [](Psp& p) {
        Mbx* o = p.pega<Mbx>(p.s(0), ObjMbx);
        if (!o) return p.ret(ErrSemMbx);
        referir(p, p.a(1), *o, {o->attr, esperando(*o), o->n, o->primeira(p)});
    }},
};

// ------------------------------------------------------------------ cano de mensagens
// esp.w: 0 endereço que falta, 1 bytes que faltam, 2 modo (1 = o que der), 3 onde contar o total, 4 = 1 recebe / 0 manda
struct Mpp : Objeto {
    uint32_t mem = 0, tam = 0, usados = 0;
    void arq(Arq& a) override { Objeto::arq(a), a.vs(mem, tam, usados); }
    Thread* prox(Psp& p, uint32_t recebe) {
        const bool prio = attr & (recebe ? 0x1000u : 0x100u);
        Thread* m = nullptr;
        for (int id : fila) {
            Thread* th = p.thread(id);
            if (th && th->esp.w[4] == recebe && (!m || (prio && th->prio < m->prio))) m = th;
        }
        return m;
    }
    uint32_t quantos(Psp& p, uint32_t recebe) const {
        uint32_t n = 0;
        for (int id : fila)
            if (Thread* th = p.thread(id)) n += th->esp.w[4] == recebe;
        return n;
    }
    static void copiar(Psp& p, uint32_t d, uint32_t o, uint32_t n) {
        uint8_t* a = p.ptr(d, n);
        const uint8_t* b = p.ptr(o, n);
        if (a && b && n) std::memmove(a, b, n), p.mudou(d, n);
    }
    void andou(Psp& p, Thread& th, uint32_t n) {
        th.esp.w[0] += n, th.esp.w[1] -= n;
        if (p.valido4(th.esp.w[3])) p.w32(th.esp.w[3], p.r32(th.esp.w[3]) + n);
        if (!th.esp.w[1] || th.esp.w[2] == 1) p.acordar(th, 0);
    }
    void tirar(Psp& p, uint32_t d, uint32_t n) {
        copiar(p, d, mem, n);
        usados -= n;
        copiar(p, mem, mem + n, usados);
    }
    // Move o que der entre a reserva e quem espera, até ninguém andar mais.
    void bombear(Psp& p) {
        for (bool mexeu = true; mexeu && tam;) {
            mexeu = false;
            while (Thread* th = usados ? prox(p, 1) : nullptr) {
                const uint32_t n = std::min(th->esp.w[1], usados);
                const int id = th->uid;
                tirar(p, th->esp.w[0], n);
                andou(p, *th, n);
                mexeu = true;
                if (std::find(fila.begin(), fila.end(), id) != fila.end()) break;  // ainda falta: ninguém passa na frente
            }
            while (Thread* th = usados < tam ? prox(p, 0) : nullptr) {
                const uint32_t n = std::min(th->esp.w[1], tam - usados);
                const int id = th->uid;
                copiar(p, mem + usados, th->esp.w[0], n);
                usados += n;
                andou(p, *th, n);
                mexeu = true;
                if (std::find(fila.begin(), fila.end(), id) != fila.end()) break;
            }
        }
    }
    // Devolve 0 = feito, 1 = tem de esperar, ou o erro. `e` e `n` ficam com o que falta.
    uint32_t mandar(Psp& p, uint32_t& e, uint32_t& n, uint32_t modo) {
        if (!tam) {
            const uint32_t e0 = e;
            while (n) {
                Thread* th = prox(p, 1);
                if (!th) break;
                const uint32_t k = std::min(th->esp.w[1], n);
                copiar(p, th->esp.w[0], e, k);
                e += k, n -= k;
                andou(p, *th, k);
            }
            return n && (modo != 1 || e == e0) ? 1 : 0;
        }
        if (n > tam) return ErrTamanho;
        if (!n) return 0;
        uint32_t k = 0;
        if (!prox(p, 0)) k = n <= tam - usados ? n : modo == 1 ? tam - usados : 0;
        if (!k) return 1;
        copiar(p, mem + usados, e, k);
        usados += k, e += k, n -= k;
        bombear(p);
        return 0;
    }
    uint32_t receber(Psp& p, uint32_t& e, uint32_t& n, uint32_t modo) {
        const uint32_t e0 = e;
        if (!tam) {
            while (n) {
                Thread* th = prox(p, 0);
                if (!th) break;
                const uint32_t k = std::min(th->esp.w[1], n);
                copiar(p, e, th->esp.w[0], k);
                e += k, n -= k;
                andou(p, *th, k);
            }
        } else {
            if (n > tam) return ErrTamanho;
            while (usados && n) {
                const uint32_t k = std::min(n, usados);
                tirar(p, e, k);
                e += k, n -= k;
                bombear(p);
            }
        }
        return n && (modo != 1 || e == e0) ? 1 : 0;
    }
    bool tentar(Psp& p, Thread& th, uint32_t& r) override {
        uint32_t e = th.esp.w[0], n = th.esp.w[1];
        r = th.esp.w[4] ? receber(p, e, n, th.esp.w[2]) : mandar(p, e, n, th.esp.w[2]);
        if (p.valido4(th.esp.w[3])) p.w32(th.esp.w[3], p.r32(th.esp.w[3]) + (e - th.esp.w[0]));
        th.esp.w[0] = e, th.esp.w[1] = n;
        return r != 1;
    }
};
// O tamanho do pedido, conferido antes de tudo.
bool mpp_ruim(Psp& p) {
    if (p.s(2) < 0) return p.ret(ErrEndereco), true;
    if (p.a(2) && !p.valido(p.a(1))) return p.ret(ErrEndereco), true;
    if (p.a(3) > 1) return p.ret(ErrModo), true;
    return false;
}
void mpp_op(Psp& p, uint32_t recebe, bool tenta, bool cb) {
    if (mpp_ruim(p)) return;
    if (!tenta && p.em_intr) return p.ret(ErrContexto);
    Mpp* o = p.pega<Mpp>(p.s(0), ObjMpp);
    if (!tenta && (!p.despacho || !p.intr)) return p.ret(ErrNaoPodeEsperar);
    if (!o) return p.ret(ErrSemMpp);
    uint32_t e = p.a(1), n = p.a(2);
    const uint32_t modo = p.a(3), pr = p.a(4);
    const uint32_t r = recebe ? o->receber(p, e, n, modo) : o->mandar(p, e, n, modo);
    if (r > 1) return p.ret(r);
    if (!r) {
        if (p.valido4(pr)) p.w32(pr, e - p.a(1));
        p.ret(0);
        return cb_agora(p, cb);
    }
    if (tenta) {
        if (!o->tam && modo == 1 && p.valido4(pr)) p.w32(pr, e - p.a(1));
        return p.ret(recebe ? ErrMppVazio : ErrMppCheio);
    }
    if (p.valido4(pr)) p.w32(pr, e - p.a(1));
    if (const uint32_t te = p.a(5); te && p.valido4(te) && p.r32(te) <= 2) {
        p.w32(te, 0);
        return p.ret(ErrTempo);
    }
    p.esperar(EspMpp, o->uid, p.a(5), cb, e, n, modo, pr, recebe);
}
const Funcao kMpp[] = {
    {"sceKernelCreateMsgPipe", [](Psp& p) {
        if (!p.a(0)) return p.ret(ErrGeral);
        const int part = p.s(1);
        if (part < 1 || part > 6) return p.ret(ErrArgumento);
        Alocador* al = p.particao(part);
        if (!al) return p.ret(ErrPermissao);
        if (p.a(2) & ~0x51FFu) return p.ret(ErrAtributo);
        uint32_t mem = 0;
        if (p.a(3)) {
            mem = al->alocar(p.a(3), p.a(2) & 0x4000, "MsgPipe");
            if (!mem) return p.ret(ErrMemoria);
        }
        Mpp* o = p.novo<Mpp>(ObjMpp, p.txt(p.a(0), 32));
        o->attr = p.a(2), o->mem = mem, o->tam = p.a(3);
        p.ret((uint32_t)o->uid);
    }},
    {"sceKernelDeleteMsgPipe", [](Psp& p) {
        Mpp* o = p.pega<Mpp>(p.s(0), ObjMpp);
        if (!o) return p.ret(ErrSemMpp);
        if (o->mem && !p.part_usuario.soltar(o->mem)) p.part_vsh.soltar(o->mem);
        apagar_objeto(p, *o);
    }},
    {"sceKernelSendMsgPipe", [](Psp& p) { mpp_op(p, 0, false, false); }},
    {"sceKernelSendMsgPipeCB", [](Psp& p) { mpp_op(p, 0, false, true); }},
    {"sceKernelTrySendMsgPipe", [](Psp& p) { mpp_op(p, 0, true, false); }},
    {"sceKernelReceiveMsgPipe", [](Psp& p) { mpp_op(p, 1, false, false); }},
    {"sceKernelReceiveMsgPipeCB", [](Psp& p) { mpp_op(p, 1, false, true); }},
    {"sceKernelTryReceiveMsgPipe", [](Psp& p) { mpp_op(p, 1, true, false); }},
    {"sceKernelCancelMsgPipe", [](Psp& p) {
        Mpp* o = p.pega<Mpp>(p.s(0), ObjMpp);
        if (!o) return p.ret(ErrSemMpp);
        if (p.valido4(p.a(1))) p.w32(p.a(1), o->quantos(p, 0));
        if (p.valido4(p.a(2))) p.w32(p.a(2), o->quantos(p, 1));
        o->usados = 0;
        p.ret(0);
        p.acordar_todas(*o, ErrCancelada);
    }},
    {"sceKernelReferMsgPipeStatus", [](Psp& p) {
        Mpp* o = p.pega<Mpp>(p.s(0), ObjMpp);
        if (!o) return p.ret(ErrSemMpp);
        referir(p, p.a(1), *o, {o->attr, o->tam, o->tam - o->usados, o->quantos(p, 0), o->quantos(p, 1)});
    }},
};

// ------------------------------------------------------------------ mutex
struct Mutex : Objeto {
    int ini = 0, conta = 0, dono = -1;
    void arq(Arq& a) override { Objeto::arq(a), a.vs(ini, conta, dono); }
    bool tentar(Psp&, Thread& th, uint32_t& r) override {
        r = 0;
        if (conta && dono != th.uid) return false;
        dono = th.uid, conta += (int)th.esp.w[0];
        return true;
    }
    void passar(Psp& p) {
        conta = 0, dono = -1;
        if (Thread* th = p.primeiro(*this, attr & kPorPrio)) {
            dono = th->uid, conta = (int)th->esp.w[0];
            p.acordar(*th, 0);
        }
    }
};
// 0 = pegou, 1 = ocupado, ou o erro.
uint32_t pegar_mutex(Psp& p, Mutex& o, int n) {
    if (n <= 0 || (!(o.attr & 0x200) && n > 1)) return ErrConta;
    if (o.conta && o.dono == p.atual) {
        if (!(o.attr & 0x200)) return ErrMutexRecursivo;
        if ((int64_t)o.conta + n > 0x7FFFFFFF) return ErrMutexSobe;
        o.conta += n;
        return 0;
    }
    if (o.conta) return 1;
    o.dono = p.atual, o.conta = n;
    return 0;
}
void trava_mutex(Psp& p, bool cb) {
    Mutex* o = p.pega<Mutex>(p.s(0), ObjMutex);
    if (!o) return p.ret(ErrSemMutex);
    const uint32_t r = pegar_mutex(p, *o, p.s(1));
    if (r != 1) {
        p.ret(r);
        return cb_agora(p, cb && !r);
    }
    if (prazo_na_hora(p, p.a(2))) return;
    p.esperar(EspMutex, o->uid, p.a(2), cb, p.a(1));
}
const Funcao kMutex[] = {
    {"sceKernelCreateMutex", [](Psp& p) {
        if (!p.a(0)) return p.ret(ErrGeral);
        const uint32_t at = p.a(1);
        const int n = p.s(2);
        if (at & ~0xBFFu) return p.ret(ErrAtributo);
        if (n < 0 || (!(at & 0x200) && n > 1)) return p.ret(ErrConta);
        Mutex* o = p.novo<Mutex>(ObjMutex, p.txt(p.a(0), 32));
        o->attr = at, o->ini = o->conta = n, o->dono = n ? p.atual : -1;
        p.ret((uint32_t)o->uid);
    }},
    {"sceKernelDeleteMutex", [](Psp& p) {
        Mutex* o = p.pega<Mutex>(p.s(0), ObjMutex);
        o ? apagar_objeto(p, *o) : p.ret(ErrSemMutex);
    }},
    {"sceKernelLockMutex", [](Psp& p) { trava_mutex(p, false); }, NI | ND},
    {"sceKernelLockMutexCB", [](Psp& p) { trava_mutex(p, true); }, NI | ND},
    {"sceKernelTryLockMutex", [](Psp& p) {
        Mutex* o = p.pega<Mutex>(p.s(0), ObjMutex);
        if (!o) return p.ret(ErrSemMutex);
        const uint32_t r = pegar_mutex(p, *o, p.s(1));
        p.ret(r == 1 ? (uint32_t)ErrMutexPreso : r);
    }},
    {"sceKernelUnlockMutex", [](Psp& p) {
        Mutex* o = p.pega<Mutex>(p.s(0), ObjMutex);
        const int n = p.s(1);
        if (!o) return p.ret(ErrSemMutex);
        if (n <= 0 || (!(o->attr & 0x200) && n > 1)) return p.ret(ErrConta);
        if (!o->conta || o->dono != p.atual) return p.ret(ErrMutexSolto);
        if (o->conta < n) return p.ret(ErrMutexDesce);
        o->conta -= n;
        p.ret(0);
        if (!o->conta) o->passar(p);
    }},
    {"sceKernelCancelMutex", [](Psp& p) {
        Mutex* o = p.pega<Mutex>(p.s(0), ObjMutex);
        const int n = p.s(1);
        if (!o) return p.ret(ErrSemMutex);
        if (n > 1 && !(o->attr & 0x200)) return p.ret(ErrConta);
        contar_espera(p, p.a(2), *o);
        p.ret(0);
        p.acordar_todas(*o, ErrCancelada);
        o->conta = n < 0 ? o->ini : n;
        o->dono = o->conta > 0 ? p.atual : -1;
    }},
    {"sceKernelReferMutexStatus", [](Psp& p) {
        Mutex* o = p.pega<Mutex>(p.s(0), ObjMutex);
        if (!o) return p.ret(ErrSemMutex);
        referir(p, p.a(1), *o, {o->attr, (uint32_t)o->ini, (uint32_t)o->conta, (uint32_t)o->dono, esperando(*o)});
    }},
};

// ------------------------------------------------------------------ mutex leve: a área de trabalho fica na memória do jogo
enum : uint32_t { LwConta = 0, LwDono = 4, LwAttr = 8, LwEspera = 12, LwUid = 16 };
struct LwMutex : Objeto {
    uint32_t area = 0;
    int ini = 0;
    void arq(Arq& a) override { Objeto::arq(a), a.vs(area, ini); }
    bool tentar(Psp& p, Thread& th, uint32_t& r) override {
        r = 0;
        if (p.r32(area + LwConta) && (int)p.r32(area + LwDono) != th.uid) return false;
        p.w32(area + LwConta, p.r32(area + LwConta) + th.esp.w[0]);
        p.w32(area + LwDono, (uint32_t)th.uid);
        contar(p);
        return true;
    }
    void contar(Psp& p) const { p.w32(area + LwEspera, (uint32_t)fila.size()); }
};
uint32_t pegar_lw(Psp& p, uint32_t e, int n) {
    if ((int)p.r32(e + LwUid) == -1) return ErrSemLw;
    const uint32_t at = p.r32(e + LwAttr);
    const int conta = (int)p.r32(e + LwConta);
    if (n <= 0 || (n > 1 && !(at & 0x200))) return ErrConta;
    if (conta && (int)p.r32(e + LwDono) == p.atual) {
        if (!(at & 0x200)) return ErrLwRecursivo;
        if ((int64_t)conta + n > 0x7FFFFFFF) return ErrLwSobe;
        p.w32(e + LwConta, (uint32_t)(conta + n));
        return 0;
    }
    if (conta) return 1;
    p.w32(e + LwConta, (uint32_t)n), p.w32(e + LwDono, (uint32_t)p.atual);
    return 0;
}
void trava_lw(Psp& p, bool cb) {
    const uint32_t e = p.a(0);
    if (!p.valido4(e, 32)) return p.ret(ErrEndereco);
    const uint32_t r = pegar_lw(p, e, p.s(1));
    if (r != 1) return p.ret(r);  // sem disputa nem entra no sistema: os callbacks ficam para depois
    LwMutex* o = p.pega<LwMutex>((int)p.r32(e + LwUid), ObjLwMutex);
    if (!o) return p.ret(ErrSemLw);
    if (prazo_na_hora(p, p.a(2))) return;
    p.esperar(EspLwMutex, o->uid, p.a(2), cb, p.a(1));
    o->contar(p);
}
void refere_lw(Psp& p, LwMutex* o, uint32_t e) {
    if (!o) return p.ret(ErrSemLw);
    referir(p, e, *o, {o->attr, (uint32_t)o->uid, o->area, (uint32_t)o->ini, p.r32(o->area + LwConta), p.r32(o->area + LwConta) ? p.r32(o->area + LwDono) : ~0u, esperando(*o)});
}
const Funcao kLw[] = {
    {"sceKernelCreateLwMutex", [](Psp& p) {
        const uint32_t e = p.a(0), at = p.a(2);
        const int n = p.s(3);
        if (!p.a(1)) return p.ret(ErrGeral);
        if (at >= 0x400) return p.ret(ErrAtributo);
        if (n < 0 || (n > 1 && !(at & 0x200))) return p.ret(ErrConta);
        LwMutex* o = p.novo<LwMutex>(ObjLwMutex, p.txt(p.a(1), 32));
        o->attr = at, o->area = e, o->ini = n;
        for (uint32_t k = 0; k < 32; k += 4) p.w32(e + k, 0);
        p.w32(e + LwConta, (uint32_t)n), p.w32(e + LwDono, n ? (uint32_t)p.atual : 0), p.w32(e + LwAttr, at), p.w32(e + LwUid, (uint32_t)o->uid);
        p.ret(0);
    }},
    {"sceKernelDeleteLwMutex", [](Psp& p) {
        const uint32_t e = p.a(0);
        if (!p.valido4(e, 32)) return p.ret(ErrEndereco);
        LwMutex* o = p.pega<LwMutex>((int)p.r32(e + LwUid), ObjLwMutex);
        if (!o) return p.ret(ErrSemLw);
        p.w32(e + LwConta, 0), p.w32(e + LwDono, ~0u), p.w32(e + LwEspera, 0), p.w32(e + LwUid, ~0u);
        apagar_objeto(p, *o);
    }},
    {"sceKernelReferLwMutexStatusByID", [](Psp& p) { refere_lw(p, p.pega<LwMutex>(p.s(0), ObjLwMutex), p.a(1)); }},
};
const Funcao kLwBib[] = {
    {"sceKernelLockLwMutex", [](Psp& p) { trava_lw(p, false); }, NI | ND},
    {"sceKernelLockLwMutexCB", [](Psp& p) { trava_lw(p, true); }, NI | ND},
    {"sceKernelTryLockLwMutex", [](Psp& p) {
        const uint32_t r = pegar_lw(p, p.a(0), p.s(1));
        p.ret(r ? (uint32_t)ErrMutexPreso : 0);
    }},
    {"sceKernelTryLockLwMutex_600", [](Psp& p) {
        const uint32_t r = pegar_lw(p, p.a(0), p.s(1));
        p.ret(r == 1 ? (uint32_t)ErrLwPreso : r);
    }},
    {"sceKernelUnlockLwMutex", [](Psp& p) {
        const uint32_t e = p.a(0);
        const int n = p.s(1), conta = (int)p.r32(e + LwConta);
        if ((int)p.r32(e + LwUid) == -1) return p.ret(ErrSemLw);
        if (n <= 0 || (n > 1 && !(p.r32(e + LwAttr) & 0x200))) return p.ret(ErrConta);
        if (!conta || (int)p.r32(e + LwDono) != p.atual) return p.ret(ErrLwSolto);
        if (conta < n) return p.ret(ErrLwDesce);
        p.w32(e + LwConta, (uint32_t)(conta - n));
        p.ret(0);
        if (conta != n) return;
        p.w32(e + LwDono, 0);
        LwMutex* o = p.pega<LwMutex>((int)p.r32(e + LwUid), ObjLwMutex);
        if (!o) return;
        if (Thread* th = p.primeiro(*o, o->attr & kPorPrio)) {
            p.w32(e + LwConta, th->esp.w[0]), p.w32(e + LwDono, (uint32_t)th->uid);
            p.acordar(*th, 0);
            o->contar(p);
        }
    }},
    {"sceKernelReferLwMutexStatus", [](Psp& p) {
        refere_lw(p, p.valido4(p.a(0), 32) ? p.pega<LwMutex>((int)p.r32(p.a(0) + LwUid), ObjLwMutex) : nullptr, p.a(1));
    }},
};

// ------------------------------------------------------------------ reserva de blocos fixos
struct Fpl : Objeto {
    uint32_t mem = 0, bloco = 0, passo = 0, total = 0, prox = 0;
    std::vector<uint8_t> uso;
    void arq(Arq& a) override { Objeto::arq(a), a.vs(mem, bloco, passo, total, prox, uso); }
    uint32_t livres() const { return (uint32_t)std::count(uso.begin(), uso.end(), 0); }
    uint32_t pegar() {
        for (uint32_t i = 0; i < total; i++) {
            const uint32_t k = prox;
            prox = (prox + 1) % total;
            if (!uso[k]) return uso[k] = 1, mem + k * passo;
        }
        return 0;
    }
    bool tentar(Psp& p, Thread& th, uint32_t& r) override {
        r = 0;
        const uint32_t e = pegar();
        if (e) p.w32(th.esp.w[0], e);
        return e != 0;
    }
};
void pega_fpl(Psp& p, bool cb) {
    Fpl* o = p.pega<Fpl>(p.s(0), ObjFpl);
    if (!o) return p.ret(ErrSemFpl);
    if (const uint32_t e = o->pegar()) return p.w32(p.a(1), e), p.ret(0), cb_agora(p, cb);
    if (prazo_na_hora(p, p.a(2))) return;
    p.esperar(EspFpl, o->uid, p.a(2), cb, p.a(1));
}
void soltar_mem(Psp& p, uint32_t e) {
    if (!p.part_usuario.soltar(e)) p.part_vsh.soltar(e);
}
const Funcao kFpl[] = {
    {"sceKernelCreateFpl", [](Psp& p) {
        if (!p.a(0)) return p.ret(ErrMemoria);
        const int part = p.s(1);
        if (part < 1 || part > 6) return p.ret(ErrArgumento);
        Alocador* al = p.particao(part);
        if (!al) return p.ret(ErrPermissao);
        const uint32_t at = p.a(2), tam = p.a(3), n = p.a(4), op = p.a(5);
        if (at & ~0x41FFu) return p.ret(ErrAtributo);
        if (!tam || !n || (((uint64_t)tam + 3) & ~3ull) * n > 0xFFFFFFFFull) return p.ret(ErrTamMem);
        uint32_t alinha = 4;
        if (p.valido(op, 8) && p.r32(op) >= 4) {
            alinha = p.r32(op + 4);
            if (alinha & (alinha - 1)) return p.ret(ErrArgumento);
            alinha = std::max<uint32_t>(alinha, 4);
        }
        const uint64_t passo = ((uint64_t)tam + alinha - 1) & ~((uint64_t)alinha - 1);
        if (passo * n > 0xFFFFFFFFull) return p.ret(ErrTamMem);
        const uint32_t mem = al->alocar((uint32_t)(passo * n), at & 0x4000, "FPL");
        if (!mem) return p.ret(ErrMemoria);
        Fpl* o = p.novo<Fpl>(ObjFpl, p.txt(p.a(0), 32));
        o->attr = at, o->mem = mem, o->bloco = tam, o->passo = (uint32_t)passo, o->total = n;
        o->uso.assign(n, 0);
        p.ret((uint32_t)o->uid);
    }},
    {"sceKernelDeleteFpl", [](Psp& p) {
        Fpl* o = p.pega<Fpl>(p.s(0), ObjFpl);
        if (!o) return p.ret(ErrSemFpl);
        soltar_mem(p, o->mem);
        apagar_objeto(p, *o);
    }},
    {"sceKernelAllocateFpl", [](Psp& p) { pega_fpl(p, false); }, NI | ND},
    {"sceKernelAllocateFplCB", [](Psp& p) { pega_fpl(p, true); }, NI | ND},
    {"sceKernelTryAllocateFpl", [](Psp& p) {
        Fpl* o = p.pega<Fpl>(p.s(0), ObjFpl);
        if (!o) return p.ret(ErrSemFpl);
        const uint32_t e = o->pegar();
        if (!e) return p.ret(ErrMemoria);
        p.w32(p.a(1), e);
        p.ret(0);
    }},
    {"sceKernelFreeFpl", [](Psp& p) {
        if (p.a(1) & 0x80000000) return p.ret(ErrEndereco);
        Fpl* o = p.pega<Fpl>(p.s(0), ObjFpl);
        if (!o) return p.ret(ErrSemFpl);
        const uint32_t k = p.a(1) >= o->mem ? (p.a(1) - o->mem) / o->passo : ~0u;
        if (k >= o->total || !o->uso[k]) return p.ret(ErrBlocoMem);
        o->uso[k] = 0;
        p.ret(0);
        while (Thread* th = p.primeiro(*o, o->attr & kPorPrio)) {
            const uint32_t e = o->pegar();
            if (!e) break;
            p.w32(th->esp.w[0], e);
            p.acordar(*th, 0);
        }
    }},
    {"sceKernelCancelFpl", [](Psp& p) {
        Fpl* o = p.pega<Fpl>(p.s(0), ObjFpl);
        if (!o) return p.ret(ErrSemFpl);
        contar_espera(p, p.a(1), *o);
        p.ret(0);
        p.acordar_todas(*o, ErrCancelada);
    }},
    {"sceKernelReferFplStatus", [](Psp& p) {
        Fpl* o = p.pega<Fpl>(p.s(0), ObjFpl);
        if (!o) return p.ret(ErrSemFpl);
        referir(p, p.a(1), *o, {o->attr, o->bloco, o->total, o->livres(), esperando(*o)});
    }},
};

// ------------------------------------------------------------------ reserva de blocos variáveis
// A lista de livres fica na própria memória do jogo, em unidades de 8 bytes, circular e em ordem de endereço, e o bloco
// sai do fim do primeiro vão que serve, a partir de onde a última busca parou.
struct Vpl : Objeto {
    uint32_t mem = 0, tam = 0;
    void arq(Arq& a) override { Objeto::arq(a), a.vs(mem, tam); }
    static constexpr uint32_t kUsadas = 16, kCabeca = 20, kPrimeiro = 24;
    void iniciar(Psp& p) const {
        const uint32_t fim = mem + tam - 8;
        const uint32_t v[8] = {mem + 1, mem + 1, mem + 8, tam - 8, 0, mem + kPrimeiro, fim, (tam - 0x20) / 8};
        for (int i = 0; i < 8; i++) p.w32(mem + 4 * (uint32_t)i, v[i]);
        p.w32(fim, mem + kPrimeiro), p.w32(fim + 4, 0);
    }
    uint32_t livre(Psp& p) const { return tam - 0x20 - 8 * p.r32(mem + kUsadas); }
    uint32_t pegar(Psp& p, uint32_t n) const {
        const uint32_t q = (n + 7) / 8 + 1;
        const uint32_t comeco = p.r32(mem + kCabeca);
        uint32_t ant = comeco;
        for (uint32_t voltas = 0; voltas < tam / 8 + 4; voltas++) {
            uint32_t b = p.r32(ant);
            const uint32_t s = p.r32(b + 4);
            if (s >= q) {
                if (s == q) {
                    p.w32(ant, p.r32(b));
                } else {
                    p.w32(b + 4, s - q);
                    b += (s - q) * 8;
                    p.w32(b + 4, q);
                }
                p.w32(b, mem + 8);
                p.w32(mem + kUsadas, p.r32(mem + kUsadas) + q);
                p.w32(mem + kCabeca, ant);
                return b + 8;
            }
            ant = b;
            if (ant == comeco) break;
        }
        return 0;
    }
    bool soltar(Psp& p, uint32_t e) const {
        const uint32_t b = e - 8;
        if (e < mem + 0x20 || e >= mem + tam || (b & 7) || p.r32(b) != mem + 8) return false;
        const uint32_t s = p.r32(b + 4);
        uint32_t ant = p.r32(mem + kCabeca);
        for (uint32_t voltas = 0; voltas < tam / 8 + 4; voltas++) {
            const uint32_t prox = p.r32(ant);
            if ((ant < b && b < prox) || (prox <= ant && (b > ant || b < prox))) break;
            ant = prox;
        }
        uint32_t prox = p.r32(ant), n = s;
        p.w32(b, 0);
        if (b + s * 8 == prox && p.r32(prox + 4)) n += p.r32(prox + 4), prox = p.r32(prox);
        if (p.r32(ant + 4) && ant + p.r32(ant + 4) * 8 == b) {
            p.w32(ant + 4, p.r32(ant + 4) + n);
            p.w32(ant, prox);
        } else {
            p.w32(b, prox), p.w32(b + 4, n);
            p.w32(ant, b);
        }
        p.w32(mem + kUsadas, p.r32(mem + kUsadas) - s);
        p.w32(mem + kCabeca, ant);
        return true;
    }
    bool tentar(Psp& p, Thread& th, uint32_t& r) override {
        r = 0;
        const uint32_t e = pegar(p, th.esp.w[0]);
        if (e) p.w32(th.esp.w[1], e);
        return e != 0;
    }
    void repassar(Psp& p) override {
        // Na ordem de chegada para no primeiro que não cabe; por prioridade tenta todos.
        std::vector<int> f = fila;
        if (attr & kPorPrio)
            std::stable_sort(f.begin(), f.end(), [&](int a, int b) { return p.thread(a)->prio < p.thread(b)->prio; });
        for (int id : f) {
            Thread* th = p.thread(id);
            uint32_t r = 0;
            if (th && tentar(p, *th, r)) p.acordar(*th, 0);
            else if (!(attr & kPorPrio)) break;
        }
    }
};
void pega_vpl(Psp& p, bool tenta, bool cb) {
    Vpl* o = p.pega<Vpl>(p.s(0), ObjVpl);
    if (!o) return p.ret(ErrSemVpl);
    const uint32_t n = p.a(1);
    if (!n || n > o->tam - 0x20) return p.ret(ErrTamMem);
    if (tenta || (o->attr & 0x300) || o->fila.empty())
        if (const uint32_t e = o->pegar(p, n)) return p.w32(p.a(2), e), p.ret(0), cb_agora(p, cb);
    if (tenta) return p.ret(ErrMemoria);
    if (prazo_na_hora(p, p.a(3))) return;
    p.esperar(EspVpl, o->uid, p.a(3), cb, n, p.a(2));
}
const Funcao kVpl[] = {
    {"sceKernelCreateVpl", [](Psp& p) {
        if (!p.a(0)) return p.ret(ErrGeral);
        const int part = p.s(1);
        if (part < 1 || part > 6) return p.ret(ErrArgumento);
        Alocador* al = p.particao(part);
        if (!al) return p.ret(ErrPermissao);
        uint32_t tam = p.a(3);
        if (p.a(2) & ~0x43FFu) return p.ret(ErrAtributo);
        if (!tam) return p.ret(ErrTamMem);
        if (tam >= 0x80000000) return p.ret(ErrMemoria);
        tam = tam <= 0x30 ? 0x1000 : (tam + 7) & ~7u;
        const uint32_t mem = al->alocar(tam, p.a(2) & 0x4000, "VPL");
        if (!mem) return p.ret(ErrMemoria);
        Vpl* o = p.novo<Vpl>(ObjVpl, p.txt(p.a(0), 32));
        o->attr = p.a(2), o->mem = mem, o->tam = tam;
        o->iniciar(p);
        p.ret((uint32_t)o->uid);
    }},
    {"sceKernelDeleteVpl", [](Psp& p) {
        Vpl* o = p.pega<Vpl>(p.s(0), ObjVpl);
        if (!o) return p.ret(ErrSemVpl);
        soltar_mem(p, o->mem);
        apagar_objeto(p, *o);
    }},
    {"sceKernelAllocateVpl", [](Psp& p) { pega_vpl(p, false, false); }, NI | ND},
    {"sceKernelAllocateVplCB", [](Psp& p) { pega_vpl(p, false, true); }, NI | ND},
    {"sceKernelTryAllocateVpl", [](Psp& p) { pega_vpl(p, true, false); }},
    {"sceKernelFreeVpl", [](Psp& p) {
        if (p.a(1) && !p.valido(p.a(1))) return p.ret(ErrEndereco);
        Vpl* o = p.pega<Vpl>(p.s(0), ObjVpl);
        if (!o) return p.ret(ErrSemVpl);
        if (!o->soltar(p, p.a(1))) return p.ret(ErrBlocoMem);
        p.ret(0);
        o->repassar(p);
    }},
    {"sceKernelCancelVpl", [](Psp& p) {
        Vpl* o = p.pega<Vpl>(p.s(0), ObjVpl);
        if (!o) return p.ret(ErrSemVpl);
        contar_espera(p, p.a(1), *o);
        p.ret(0);
        p.acordar_todas(*o, ErrCancelada);
    }},
    {"sceKernelReferVplStatus", [](Psp& p) {
        Vpl* o = p.pega<Vpl>(p.s(0), ObjVpl);
        if (!o) return p.ret(ErrSemVpl);
        referir(p, p.a(1), *o, {o->attr, o->tam - 0x20, o->livre(p), esperando(*o)});
    }},
};

// ------------------------------------------------------------------ memória por thread
struct Tls : Objeto {
    uint32_t mem = 0, bloco = 0, passo = 0, total = 0, prox = 0, indice = 0;
    std::vector<int> dono;
    void arq(Arq& a) override { Objeto::arq(a), a.vs(mem, bloco, passo, total, prox, indice, dono); }
    uint32_t de(int th) const {
        for (uint32_t i = 0; i < total; i++)
            if (dono[i] == th) return mem + i * passo;
        return 0;
    }
    uint32_t pegar(Psp& p, int th) {
        if (const uint32_t e = de(th)) return e;
        for (uint32_t i = 0; i < total; i++) {
            const uint32_t k = prox;
            prox = (prox + 1) % total;
            if (dono[k]) continue;
            dono[k] = th;
            return mem + k * passo;
        }
        return 0;
    }
    bool tentar(Psp& p, Thread& th, uint32_t& r) override { return entregar(p, th, r), r || th.esp.w[0]; }
    void entregar(Psp& p, Thread& th, uint32_t& r) {
        r = pegar(p, th.uid);
        if (th.esp.w[0] && r) p.w32(th.esp.w[0], r), r = 0;
    }
    void soltar(Psp& p, int th) {
        for (uint32_t i = 0; i < total; i++) {
            if (dono[i] != th) continue;
            dono[i] = 0;
            const uint32_t e = mem + i * passo;
            if (uint8_t* d = p.ptr(e, bloco)) std::memset(d, 0, bloco), p.mudou(e, bloco);
            if (Thread* q = p.primeiro(*this, attr & kPorPrio)) {
                prox = i;
                uint32_t r = 0;
                entregar(p, *q, r);
                p.acordar(*q, r);
            }
        }
    }
};
const Funcao kTls[] = {
    {"sceKernelCreateTlspl", [](Psp& p) {
        if (!p.a(0)) return p.ret(ErrMemoria);
        const uint32_t at = p.a(2), tam = p.a(3), n = p.a(4), op = p.a(5);
        if (at & ~0x41FFu) return p.ret(ErrAtributo);
        const int part = p.s(1);
        if (part < 1 || part > 6) return p.ret(ErrArgumento);
        Alocador* al = p.particao(part);
        if (!al) return p.ret(ErrPermissao);
        if (!tam || !n || (((uint64_t)tam + 3) & ~3ull) * n > 0xFFFFFFFFull) return p.ret(ErrTamMem);
        uint32_t usado = 0, alinha = 4;
        for (auto& [id, o] : p.objetos)
            if (o->tipo == ObjTls) usado |= 1u << static_cast<Tls*>(o.get())->indice;
        if (usado == 0xFFFF) return p.ret(ErrTlsMuitos);
        if (p.valido(op, 8) && p.r32(op) >= 8) {
            alinha = p.r32(op + 4);
            if (alinha & (alinha - 1)) return p.ret(ErrArgumento);
            alinha = std::max<uint32_t>(alinha, 4);
        }
        const uint32_t passo = (tam + alinha - 1) & ~(alinha - 1);
        const uint32_t mem = al->alocar(passo * n, at & 0x4000, "TLS");
        if (!mem) return p.ret(ErrMemoria);
        Tls* o = p.novo<Tls>(ObjTls, p.txt(p.a(0), 32));
        o->attr = at, o->mem = mem, o->bloco = tam, o->passo = passo, o->total = n, o->dono.assign(n, 0);
        if (uint8_t* d = p.ptr(mem, passo * n)) std::memset(d, 0, passo * n), p.mudou(mem, passo * n);
        while (usado >> o->indice & 1) o->indice++;
        p.ret((uint32_t)o->uid);
    }},
    {"sceKernelDeleteTlspl", [](Psp& p) {
        Tls* o = p.pega<Tls>(p.s(0), ObjTls);
        if (!o) return p.ret(ErrSemTls);
        for (int d : o->dono)
            if (d && d != p.atual) return p.ret(ErrTlsEmUso);
        soltar_mem(p, o->mem);
        p.acordar_todas(*o, 0);  // sceKernelGetTlsAddr devolve nulo
        p.apagar(o->uid);
        p.ret(0);
    }},
    {"sceKernelFreeTlspl", [](Psp& p) {
        Tls* o = p.pega<Tls>(p.s(0), ObjTls);
        if (!o) return p.ret(ErrSemTls);
        p.ret(0);
        o->soltar(p, p.atual);
    }},
    {"_sceKernelAllocateTlspl", [](Psp& p) {
        // (pool, onde guardar o endereço, tempo)
        Tls* o = p.pega<Tls>(p.s(0), ObjTls);
        if ((p.a(1) | p.a(2)) & 0x80000000) return p.ret(ErrEndereco);
        if (!o) return p.ret(ErrSemTls);
        if (!p.despacho || !p.intr) return p.ret(ErrNaoPodeEsperar);
        if (const uint32_t e = o->pegar(p, p.atual)) return p.w32(p.a(1), e), p.ret(0);
        if (prazo_na_hora(p, p.a(2))) return;
        p.esperar(EspTls, o->uid, p.a(2), false, p.a(1));
    }},
    {"sceKernelReferTlsplStatus", [](Psp& p) {
        Tls* o = p.pega<Tls>(p.s(0), ObjTls);
        if (!o) return p.ret(ErrSemTls);
        referir(p, p.a(1), *o, {o->attr, o->indice, o->bloco, o->total, (uint32_t)std::count(o->dono.begin(), o->dono.end(), 0), esperando(*o)});
    }},
};
const Funcao kTlsBib[] = {
    {"sceKernelGetTlsAddr", [](Psp& p) {
        Tls* o = p.pega<Tls>(p.s(0), ObjTls);
        if (!o || p.em_intr) return p.ret(0);
        if (const uint32_t e = o->pegar(p, p.atual)) return p.ret(e);
        if (!p.despacho || !p.intr) return p.ret(0);
        p.esperar(EspTls, o->uid);
    }},
};

// ------------------------------------------------------------------ alarmes e temporizadores
struct Alarme : Objeto {
    uint32_t func = 0, comum = 0;
    uint64_t quando = 0;  // us
    void arq(Arq& a) override { Objeto::arq(a), a.vs(func, comum, quando); }
    void disparar(Psp& p, uint32_t) override {
        const int id = uid;
        const uint32_t r = p.chamar(func, comum);
        if (p.pega<Alarme>(id, ObjAlarme) != this) return;
        if (!r) return p.apagar(id);
        quando = p.us() + r;
        p.marcar((p.us() + std::max<uint64_t>(r, 205) + 5) * 222, EvAlarme, id);
    }
};
void novo_alarme(Psp& p, uint64_t us) {
    if (!p.valido(p.a(1), 4)) return p.ret(ErrEndereco);
    Alarme* o = p.novo<Alarme>(ObjAlarme, "alarme");
    o->func = p.a(1), o->comum = p.a(2);
    o->quando = p.us() + us;
    p.marcar((p.us() + std::min<uint64_t>(std::max<uint64_t>(us, 205), 1ull << 50) + 30) * 222, EvAlarme, o->uid);
    p.gastar_us(35);
    p.ret((uint32_t)o->uid);
}
struct Vtimer : Objeto {
    uint32_t ativo = 0, func = 0, comum = 0, rodando = 0;
    uint64_t base = 0, corrido = 0, prazo = 0;  // us
    void arq(Arq& a) override { Objeto::arq(a), a.vs(ativo, func, comum, rodando, base, corrido, prazo); }
    uint64_t agora(const Psp& p) const { return corrido + (ativo ? p.us() - base : 0); }
    void agendar(Psp& p) {
        p.desmarcar(EvVtimer, uid);
        if (!ativo || !func) return;
        const uint64_t n = agora(p);
        p.marcar((p.us() + std::min<uint64_t>(std::max<uint64_t>(prazo > n ? prazo - n : 0, 205), 1ull << 50) + 5) * 222, EvVtimer, uid);
    }
    void disparar(Psp& p, uint32_t) override {
        if (!ativo || !func) return;
        const int id = uid;
        // Dois tempos de 64 bits na pilha das interrupções: o prazo e a hora de agora.
        const uint32_t e = kPilhaIntr + 0x40;
        p.w64(e, prazo), p.w64(e + 8, agora(p));
        rodando = 1;
        const uint32_t r = p.chamar(func, (uint32_t)id, e, e + 8, comum);
        if (p.pega<Vtimer>(id, ObjVtimer) != this) return;
        rodando = 0;
        if (!r) return void(func = 0);
        prazo += r;
        agendar(p);
    }
};
Vtimer* vt(Psp& p) {
    Vtimer* o = p.pega<Vtimer>(p.s(0), ObjVtimer);
    if (!o) p.ret(ErrSemVt);
    return o;
}
void tratador_vt(Psp& p, uint64_t prazo, uint32_t func, uint32_t comum) {
    Vtimer* o = vt(p);
    if (!o) return;
    o->prazo = prazo;
    o->func = func;
    if (func) o->comum = comum;
    o->agendar(p);
    p.ret(0);
}
void hora_vt(Psp& p, Vtimer& o, uint64_t v) {
    o.corrido = v - (o.ativo ? p.us() - o.base : 0);
    o.agendar(p);
}
const Funcao kTempo[] = {
    {"sceKernelSetAlarm", [](Psp& p) { novo_alarme(p, p.a(0)); }},
    {"sceKernelSetSysClockAlarm", [](Psp& p) {
        if (!p.valido(p.a(0), 8)) return p.ret(ErrGeral);
        novo_alarme(p, p.ler<uint64_t>(p.a(0)));
    }},
    {"sceKernelCancelAlarm", [](Psp& p) {
        if (!p.pega<Alarme>(p.s(0), ObjAlarme)) return p.ret(ErrSemAlarme);
        p.desmarcar(EvAlarme, p.s(0));
        p.apagar(p.s(0));
        p.ret(0);
    }},
    {"sceKernelReferAlarmStatus", [](Psp& p) {
        Alarme* o = p.pega<Alarme>(p.s(0), ObjAlarme);
        if (!o) return p.ret(ErrSemAlarme);
        const uint32_t e = p.a(1);
        if (!p.valido(e, 20)) return p.ret(~0u);
        const uint32_t tam = p.r32(e);
        const uint32_t v[5] = {20, (uint32_t)o->quando, (uint32_t)(o->quando >> 32), o->func, o->comum};
        for (uint32_t i = 0; i < 5 && 4 * i < tam; i++) p.w32(e + 4 * i, v[i]);
        p.ret(0);
    }},
    {"sceKernelCreateVTimer", [](Psp& p) {
        if (!p.a(0)) return p.ret(ErrGeral);
        Vtimer* o = p.novo<Vtimer>(ObjVtimer, p.txt(p.a(0), 32));
        p.ret((uint32_t)o->uid);
    }, NI},
    {"sceKernelDeleteVTimer", [](Psp& p) {
        if (!vt(p)) return;
        p.desmarcar(EvVtimer, p.s(0));
        p.apagar(p.s(0));
        p.ret(0);
    }, NI},
    {"sceKernelStartVTimer", [](Psp& p) {
        if (!p.s(0)) return p.ret(ErrVtIlegal);
        if (Vtimer* o = vt(p)) {
            if (o->ativo) return p.ret(1);
            o->ativo = 1, o->base = p.us();
            o->agendar(p);
            p.ret(0);
        }
    }},
    {"sceKernelStopVTimer", [](Psp& p) {
        if (!p.s(0)) return p.ret(ErrVtIlegal);
        if (Vtimer* o = vt(p)) {
            if (!o->ativo) return p.ret(0);
            o->corrido = o->agora(p), o->ativo = 0, o->base = 0;
            p.desmarcar(EvVtimer, o->uid);
            p.ret(1);
        }
    }},
    {"sceKernelGetVTimerBase", [](Psp& p) {
        if (Vtimer* o = vt(p)) p.w64(p.a(1), o->base), p.ret(0);
    }},
    {"sceKernelGetVTimerBaseWide", [](Psp& p) {
        Vtimer* o = p.pega<Vtimer>(p.s(0), ObjVtimer);
        p.ret64(o ? o->base : ~0ull);
    }},
    {"sceKernelGetVTimerTime", [](Psp& p) {
        if (Vtimer* o = vt(p)) p.w64(p.a(1), o->agora(p)), p.ret(0);
    }},
    {"sceKernelGetVTimerTimeWide", [](Psp& p) {
        Vtimer* o = p.pega<Vtimer>(p.s(0), ObjVtimer);
        p.ret64(o ? o->agora(p) : ~0ull);
    }},
    {"sceKernelSetVTimerTime", [](Psp& p) {
        if (Vtimer* o = vt(p)) {
            const uint64_t antes = o->agora(p);
            hora_vt(p, *o, p.ler<uint64_t>(p.a(1)));
            p.w64(p.a(1), antes);
            p.ret(0);
        }
    }},
    {"sceKernelSetVTimerTimeWide", [](Psp& p) {
        Vtimer* o = p.em_intr ? nullptr : p.pega<Vtimer>(p.s(0), ObjVtimer);
        if (!o) return p.ret64(~0ull);
        const uint64_t antes = o->agora(p);
        hora_vt(p, *o, p.a64(2));
        p.ret64(antes);
    }},
    {"sceKernelSetVTimerHandler", [](Psp& p) {
        if (!p.s(0)) return p.ret(ErrVtIlegal);
        if (!p.valido(p.a(1), 8)) return p.ret(vt(p) ? (uint32_t)ErrGeral : (uint32_t)ErrSemVt);
        tratador_vt(p, p.ler<uint64_t>(p.a(1)), p.a(2), p.a(3));
    }},
    {"sceKernelSetVTimerHandlerWide", [](Psp& p) {
        if (!p.s(0)) return p.ret(ErrVtIlegal);
        tratador_vt(p, p.a64(2), p.a(4), p.a(5));
    }},
    {"sceKernelCancelVTimerHandler", [](Psp& p) {
        if (!p.s(0)) return p.ret(ErrVtIlegal);
        if (Vtimer* o = vt(p)) {
            if (o->rodando) return p.ret(ErrVtIlegal);
            p.desmarcar(EvVtimer, o->uid);
            o->func = 0;
            p.ret(0);
        }
    }},
    {"sceKernelReferVTimerStatus", [](Psp& p) {
        Vtimer* o = vt(p);
        if (!o) return;
        const uint64_t n = o->agora(p);
        referir(p, p.a(1), *o, {o->ativo, (uint32_t)o->base, (uint32_t)(o->base >> 32), (uint32_t)n, (uint32_t)(n >> 32), (uint32_t)o->prazo,
                                (uint32_t)(o->prazo >> 32), o->func, o->comum});
    }},
};

}  // namespace

void soltar_tls(Psp& p, int thread) {
    std::vector<int> ids;
    for (auto& [id, o] : p.objetos)
        if (o->tipo == ObjTls) ids.push_back(id);
    for (int id : ids)
        if (Tls* o = p.pega<Tls>(id, ObjTls)) o->soltar(p, thread);
}
void mutexes_da_thread(Psp& p, int thread) {
    std::vector<int> ids;
    for (auto& [id, o] : p.objetos)
        if (o->tipo == ObjMutex) ids.push_back(id);
    for (int id : ids)
        if (Mutex* o = p.pega<Mutex>(id, ObjMutex); o && o->conta && o->dono == thread) o->passar(p);
}
std::unique_ptr<Objeto> novo_objeto_espera(int tipo) {
    switch (tipo) {
        case ObjSema: return std::make_unique<Sema>();
        case ObjEvf: return std::make_unique<Evf>();
        case ObjMbx: return std::make_unique<Mbx>();
        case ObjVpl: return std::make_unique<Vpl>();
        case ObjFpl: return std::make_unique<Fpl>();
        case ObjMpp: return std::make_unique<Mpp>();
        case ObjMutex: return std::make_unique<Mutex>();
        case ObjLwMutex: return std::make_unique<LwMutex>();
        case ObjTls: return std::make_unique<Tls>();
        case ObjAlarme: return std::make_unique<Alarme>();
        case ObjVtimer: return std::make_unique<Vtimer>();
    }
    return nullptr;
}

void registrar_esperas(Psp& p) {
    const char* tm = "ThreadManForUser";
    PSP_FUNCS(p, tm, kSema);
    PSP_FUNCS(p, tm, kEvf);
    PSP_FUNCS(p, tm, kMbx);
    PSP_FUNCS(p, tm, kMpp);
    PSP_FUNCS(p, tm, kMutex);
    PSP_FUNCS(p, tm, kLw);
    PSP_FUNCS(p, "Kernel_Library", kLwBib);
    PSP_FUNCS(p, tm, kFpl);
    PSP_FUNCS(p, tm, kVpl);
    PSP_FUNCS(p, tm, kTls);
    PSP_FUNCS(p, "Kernel_Library", kTlsBib);
    PSP_FUNCS(p, tm, kTempo);
}

}  // namespace rhemu::psp
