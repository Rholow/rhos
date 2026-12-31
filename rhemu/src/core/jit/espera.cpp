#include "espera.hpp"

#include <algorithm>
#include <vector>

#include "executor.hpp"
#include "otimizador.hpp"

namespace rhemu::jit {

namespace {

// O bloco pode fazer parte de um laço de espera: nada escreve na memória nem chama ajuda, e a saída tem destino conhecido.
bool puro(const Bloco& b) {
    if (b.instrucoes > kMaxInstrucoesLaco) return false;
    for (const Inst& in : b.insts) {
        if (eh_vetor(in.op)) return false;
        switch (in.op) {
            case Op::Esc: case Op::Ajuda: case Op::FModo: case Op::LerCiclos: return false;
            default: break;
        }
    }
    return true;
}

bool escreve_na_memoria(const Bloco& b) {   // antes de gastar tempo com cópia e otimizador
    for (const Inst& in : b.insts)
        if (in.op == Op::Esc || in.op == Op::Ajuda || in.op == Op::VEsc) return true;
    return b.instrucoes > kMaxInstrucoesLaco;
}

bool volta_para(const Bloco& b, uint32_t pc) {   // alguma saída fixa vai para `pc`
    for (const Inst& in : b.insts)
        if ((in.op == Op::SaiK && in.a == pc) || (in.op == Op::SaiSeK && in.b == pc)) return true;
    return false;
}

// Procura em `o` (já otimizado) as voltas para o começo que são de espera e marca. O que decide: nenhum registrador mudado na
// volta é lido no começo da seguinte. Aí a volta é função só do que ela não muda (registradores, memória e chips parados).
bool marcar(Bloco& o) {
    std::vector<uint32_t> ultimo(kMaxRegs, UINT32_MAX);   // valor da última escrita de cada registrador
    std::vector<uint16_t> escritos, lidos;
    bool achou = false;
    for (uint32_t i = 0; i < o.insts.size(); i++) {
        Inst& in = o.insts[i];
        if (in.op == Op::LerReg) lidos.push_back(in.aux);
        else if (in.op == Op::EscReg) {
            if (ultimo[in.aux] == UINT32_MAX) escritos.push_back(in.aux);
            ultimo[in.aux] = in.a;
        }
        if (!(in.op == Op::SaiK && in.a == o.pc) && !(in.op == Op::SaiSeK && in.b == o.pc)) continue;
        bool fixo = true;
        for (uint16_t r : escritos) {
            const Inst& v = o.insts[ultimo[r]];
            if (v.op == Op::LerReg && v.aux == r) continue;   // voltou ao valor de antes
            fixo = fixo && std::find(lidos.begin(), lidos.end(), r) == lidos.end();
        }
        in.aux = fixo;
        achou = achou || fixo;
    }
    if (!achou) return false;
    for (Inst& in : o.insts) {
        uint32_t* ops[3] = {&in.a, &in.b, &in.c};
        for (int k = 0; k < info(in.op).operandos; k++) ++*ops[k];
    }
    Inst ini;
    ini.op = Op::EsperaIni;
    o.insts.insert(o.insts.begin(), ini);
    return true;
}

// `a` seguido de `b` pela saída `i` de `a`: a última (SaiK), ou o último SaiSeK. No SaiSeK a condição vira ao contrário, e o que
// vinha entre ele e o fim (só ciclos: o desvio tomado do ARM custa mais) entra antes da saída e é descontado para quem fica.
Bloco juntar(const Bloco& a, uint32_t i, const Bloco& b) {
    Bloco r = a;
    r.insts.resize(i);
    const auto por = [&](Op op, uint32_t x, uint32_t y = 0) {
        Inst in;
        in.op = op, in.a = x, in.b = y;
        r.insts.push_back(in);
        return (uint32_t)r.insts.size() - 1;
    };
    if (a.insts[i].op == Op::SaiSeK) {
        const uint32_t nao = por(Op::Igual, a.insts[i].a, por(Op::Const, 0)), n = (uint32_t)a.insts.size() - 1, desl = (uint32_t)r.insts.size() - i - 1;
        const auto ciclos = [&](bool volta) {
            for (uint32_t k = i + 1; k < n; k++) {
                Inst in = a.insts[k];
                if (volta && in.op == Op::Const) continue;
                if (in.op == Op::CiclosTab && in.a > i) in.a += desl;
                if (volta) (in.op == Op::Ciclos ? in.a : in.b) *= ~0u;
                r.insts.push_back(in);
            }
        };
        ciclos(false);
        por(Op::SaiSeK, nao, a.insts[n].a);
        ciclos(true);
    }
    por(Op::SaiLimite, b.pc);   // entre dois blocos o executor confere o fim da fatia: aqui também
    const uint32_t base = (uint32_t)r.insts.size();
    for (Inst in : b.insts) {
        uint32_t* ops[3] = {&in.a, &in.b, &in.c};
        for (int k = 0; k < info(in.op).operandos; k++) *ops[k] += base;
        r.insts.push_back(in);
    }
    r.trechos.insert(r.trechos.end(), b.trechos.begin(), b.trechos.end());
    r.bytes += b.bytes, r.instrucoes += b.instrucoes;
    otimizar(r);
    return r;
}

bool procurar(Tradutor& t, const Mapa& m, const Bloco& a, uint32_t nblocos, Bloco& saida) {
    const uint32_t n = (uint32_t)a.insts.size();
    if (!n || a.insts[n - 1].op != Op::SaiK) return false;
    uint32_t ultimo = n - 1;   // o último SaiSeK, se depois dele só há ciclos
    while (ultimo > 0 && (a.insts[ultimo - 1].op == Op::Const || a.insts[ultimo - 1].op == Op::Ciclos || a.insts[ultimo - 1].op == Op::CiclosTab)) ultimo--;
    for (uint32_t k = 0; k < 2; k++) {
        if (k && (!ultimo || a.insts[ultimo - 1].op != Op::SaiSeK)) break;
        const uint32_t i = k ? ultimo - 1 : n - 1;
        const Inst& in = a.insts[i];
        const uint32_t alvo = in.op == Op::SaiK ? in.a : in.b;
        if (alvo == a.pc) continue;
        Bloco b;
        if (!m.de_codigo()[(alvo & m.mascara_end()) >> m.bits_pagina] || !t.traduzir(alvo, m, b) || b.pc != alvo) continue;
        if (escreve_na_memoria(b) || a.instrucoes + b.instrucoes > kMaxInstrucoesLaco) continue;
        // No último bloco, se ele não volta para o começo não há laço (a saída calculada só se sabe depois de juntar).
        const bool ultimo_bloco = nblocos + 1 >= kMaxBlocosLaco;
        if (ultimo_bloco && b.insts.back().op != Op::Sai && !volta_para(b, a.pc)) continue;
        otimizar(b);
        Bloco j = juntar(a, i, b);
        if (!puro(j) || !validar(j)) continue;
        if (Bloco x; volta_para(j, a.pc) && marcar(x = j)) return saida = std::move(x), true;
        if (!ultimo_bloco && procurar(t, m, j, nblocos + 1, saida)) return true;
    }
    return false;
}

}  // namespace

bool traduzir_bloco(Tradutor& t, uint32_t pc, const Mapa& m, Bloco& b) {
    if (!t.traduzir(pc, m, b)) return false;
    if (!m.espera || b.pc != pc || escreve_na_memoria(b) || !validar(b)) return true;
    Bloco o = b, achado;
    otimizar(o);
    if (!puro(o)) return true;
    if (Bloco x; volta_para(o, pc) && marcar(x = o)) achado = std::move(x);
    else if (!procurar(t, m, o, 1, achado)) return true;
    b = std::move(achado);
    return true;
}

void pular_espera(Contexto* c) {
    const uint32_t volta = c->ciclos - c->espera_ini;
    uint32_t ate = c->limite;
    if (c->espera_viva == 2 && passou(ate, c->espera_ate)) ate = c->espera_ate;
    if (!volta || (int32_t)volta < 0 || passou(c->ciclos, ate)) return;
    const uint32_t n = (ate - c->ciclos) / volta * volta;
    c->ciclos += n;
    c->espera_pulados += n;
}

}  // namespace rhemu::jit
