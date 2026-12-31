// RH-Emu — PSP: estado salvo (S5). Tudo o que muda durante o jogo passa por aqui, na mesma ordem para gravar e ler.
#include "audio.hpp"
#include "ge.hpp"
#include "io.hpp"
#include "psp.hpp"
#include "midia.hpp"
#include "utilidade.hpp"

namespace rhemu::psp {

std::unique_ptr<Objeto> novo_teh();                  // threads.cpp
std::unique_ptr<Objeto> novo_objeto_espera(int tipo);  // esperas.cpp

static std::unique_ptr<Objeto> novo_objeto(int tipo) {
    switch (tipo) {
        case ObjThread: return std::make_unique<Thread>();
        case ObjCallback: return std::make_unique<Callback>();
        case ObjModulo: return std::make_unique<Modulo>();
        case ObjBloco: return std::make_unique<BlocoMem>();
        case ObjTeh: return novo_teh();
        default: return novo_objeto_espera(tipo);
    }
}

template <class M, class F> static void mapa(Arq& a, M& m, F&& valor) {
    uint32_t n = (uint32_t)m.size();
    a.v(n);
    if (!a.lendo) {
        for (auto& [k, v] : m) {
            auto c = k;
            a.v(c), valor(v);
        }
        return;
    }
    m.clear();
    for (uint32_t i = 0; i < n && a.ok; i++) {
        typename M::key_type k{};
        a.v(k);
        valor(m[k]);
    }
}

void Psp::arq(Arq& a) {
    ge->vram_pronta();   // o desenho pendente entra no estado (ou não pisa no que chega)
    a.bytes(ram.data(), ram.size()), a.bytes(vram.data(), vram.size()), a.bytes(rapida.data(), rapida.size());
    a.bytes(c.ctx.regs, sizeof c.ctx.regs);
    a.vs(c.ctx.pc, c.ctx.ciclos, c.ctx.fp_modo, tty, saida_teste);

    // As funções sem implementação ganham número na ordem em que os módulos carregam.
    uint32_t extras = (uint32_t)(funcoes.size() - funcoes_base);
    a.v(extras);
    if (a.lendo) funcoes.resize(funcoes_base);
    for (uint32_t i = 0; i < extras && a.ok; i++) {
        FuncaoLigada f = a.lendo ? FuncaoLigada{{}, nullptr, 0} : funcoes[funcoes_base + i];
        a.vs(f.lib, f.nid);
        if (a.lendo) funcoes.push_back(f);
    }

    uint32_t n = (uint32_t)objetos.size();
    a.v(n);
    if (a.lendo) {
        objetos.clear();
        for (uint32_t i = 0; i < n && a.ok; i++) {
            int tipo = 0;
            a.v(tipo);
            auto o = novo_objeto(tipo);
            if (!o) return void(a.ok = false);
            o->arq(a);
            objetos[o->uid] = std::move(o);
        }
    } else {
        for (auto& [id, o] : objetos) a.v(o->tipo), o->arq(a);
    }
    a.vs(prox_uid, t, eventos, ordem_ev, atual);
    for (auto& f : prontas) a.v(f);
    a.vs(despacho, intr, em_intr, replanejar, ultima_espera_, syscall_pend, tratadores);
    mapa(a, subintr, [&](SubIntr& s) { a.v(s); });
    a.vs(t_quadro, vcount, no_vblank, hcount_base, tela, tela_prox, tela_mudou, modo);
    a.vs(botoes, lx, ly, ctrl_modo, ctrl_ciclo, ctrl_fez, ctrl_quebrou, ctrl_apertou, ctrl_ant, ctrl_conta, ctrl, ctrl_w, ctrl_r, ctrl_ocioso);
    a.vs(part_usuario.blocos, part_kernel.blocos, part_vsh.blocos);
    a.vs(versao_sdk, versao_compilador, volatil_preso, umd_ativo, cb_energia, cb_umd, mhz, mhz_bus, resto_mhz, hora_base);
    uint32_t ne = (uint32_t)exportados.size();
    a.v(ne);
    if (a.lendo) {
        exportados.clear();
        for (uint32_t i = 0; i < ne && a.ok; i++) {
            std::string l;
            uint32_t nid = 0, e = 0;
            a.vs(l, nid, e);
            exportados[{l, nid}] = e;
        }
    } else {
        for (auto& [k, e] : exportados) {
            auto l = k;
            a.vs(l.first, l.second, e);
        }
    }
    uint32_t ns = (uint32_t)sem_dono.size();
    a.v(ns);
    if (a.lendo) sem_dono.assign(std::min(ns, 65536u), {});
    for (auto& q : sem_dono) a.vs(q.lib, q.nid, q.stub);
    io->arq(*this, a);
    ge->arq(a);
    som->arq(a);
    util->arq(a);
    midia->arq(*this, a);
    if (a.lendo) parou.clear(), pendentes.clear(), saiu = false, fim_chamada = false;
}

}  // namespace rhemu::psp
