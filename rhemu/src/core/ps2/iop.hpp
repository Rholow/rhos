// RH-Emu — IOP do PlayStation 2 (S6, D-103): o R3000A do PS1 no tradutor universal, com o sistema dele em HLE.
//
// Os módulos do jogo (.irx) rodam de verdade; as bibliotecas do sistema que eles importam (threads, semáforos, memória,
// arquivos, SIF...) são atendidas aqui. Cada importação vira um SYSCALL no lugar do "jr ra": o tradutor para nele, o
// console atende entre fatias e devolve o resultado em v0. Números e estruturas: cabeçalhos do ps2sdk; o comportamento
// vem dos resultados do console de verdade no ps2autotests.
#pragma once
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../arq.hpp"
#include "../cpu_traduzida.hpp"
#include "../mips/interpretador.hpp"
#include "../mips/r3000.hpp"
#include "../mips/tradutor.hpp"
#include "sio2.hpp"

namespace rhemu::ps2 {

constexpr uint32_t kIopRam = 0x200000;
constexpr uint32_t kIopHz = 36864000;

// Um pedido RPC do EE a um servidor do IOP (SIF).
struct Rpc {
    uint32_t pacote = 0, cliente = 0, receber = 0, tam_receber = 0, sid = 0, fno = 0;  // endereços do EE
    std::vector<uint8_t> dados;   // o que o EE mandou; a resposta sai por aqui também
    uint32_t w(uint32_t o) const { uint32_t v = 0; if (o + 4 <= dados.size()) std::memcpy(&v, &dados[o], 4); return v; }
    std::string texto(uint32_t o) const { std::string s; while (o < dados.size() && dados[o]) s += (char)dados[o++]; return s; }
    void arq(Arq& a) { a.vs(pacote, cliente, receber, tam_receber, sid, fno, dados); }
};

class Iop {
public:
    // O que o resto do console oferece ao IOP.
    struct Elos {
        uint8_t* ee_ram = nullptr;                                         // 32 MB
        std::function<void(uint32_t ini, uint32_t n)> ee_escrita;          // o DMA mudou a RAM do EE
        std::function<void(const uint32_t* pacote)> comando;               // pacote de comando SIF de 112 bytes para o EE
        std::function<void(const std::string& argumentos)> reinicio;       // SIF_CMD_RESET
        std::function<void(const std::string&)> texto;                     // printf
        std::function<int(const std::string& nome, int modo)> abrir;
        std::function<int(int fd)> fechar;
        std::function<int(int fd, uint8_t* p, uint32_t n)> ler;
        std::function<int(int fd, const uint8_t* p, uint32_t n)> escrever;
        std::function<int(int fd, int desloc, int de)> andar;
        std::function<uint32_t(uint32_t e, uint32_t larg)> chip_ler;       // SPU2 e o que não é daqui
        std::function<void(uint32_t e, uint32_t v, uint32_t larg)> chip_esc;
        std::function<uint64_t(int canal, uint32_t madr, uint32_t palavras, bool para_chip)> dma_spu;  // devolve quanto demora
        std::function<bool(const std::string& lib, int fn, uint32_t& ret)> outra;  // biblioteca que não é do sistema
        std::function<void(const Rpc& pedido, int modulo, int resultado)> modulo_pronto;  // o _start de um módulo pedido pelo EE acabou
    };
    Elos elo;

    Iop();
    void reiniciar();
    void configurar(const OpcoesCpu& op) { c_.criar(op, trad_, ref_, 8u << 20); }
    CpuTraduzida& cpu() { return c_; }
    uint8_t* ram() { return ram_; }

    uint64_t agora() const { return t_ + (uint32_t)(c_.ctx.ciclos - base_); }
    void rodar(uint64_t ate);           // em ciclos do IOP
    void interrupcao(int linha) { irq_pend_ |= 1ull << linha; }
    void vblank(bool inicio);
    void escrita_externa(uint32_t a, uint32_t n);

    // Carrega um módulo e o põe para começar numa thread própria. Com `pedido`, elo.modulo_pronto avisa quando ele acabar.
    int carregar_modulo(const std::vector<uint8_t>& irx, const std::string& nome, const std::vector<std::string>& args,
                        const Rpc* pedido, std::string& erro);
    bool parado() const { return !atual_ && filas_vazias(); }   // ninguém pronto para rodar
    const std::string& diario() const { return diario_; }        // o que faltou (funções desconhecidas)

    // SIF: comando e RPC que chegam do EE.
    void comando_do_ee(const uint8_t* pacote);
    using Servidor = std::function<bool(Rpc&)>;   // false = responde depois (com `responder`)
    void servidor(uint32_t sid, Servidor s) { servidores_[sid] = std::move(s); }
    void responder(const Rpc& r);
    static bool do_sistema(const std::string& modulo);   // módulo que o HLE substitui (padman, mcman, cdvdman...)
    static std::string nome_interno(const std::vector<uint8_t>& irx);
    static bool do_sistema(const std::vector<uint8_t>& irx);   // o mesmo, pelo nome de dentro do arquivo (D-435)
    int registrar_hle(const std::string& nome);          // um módulo do sistema ganha número, mas nada roda
    int procurar_modulo(const std::string& nome) const;  // pelo nome de dentro; negativo = não está carregado
    std::string situacao() const;        // para o log.txt: o que cada thread espera e as chamadas que faltaram
    Sio2 sio2;
    uint32_t ee_comandos = 0;            // onde o EE recebe os pacotes de comando
    uint32_t sreg[32] = {};
    uint32_t alocar(uint32_t n, uint32_t modo = 0, uint32_t end = 0);
    bool liberar(uint32_t a);
    uint32_t memoria_livre(bool maior) const;
    uint32_t arg(int n) { return A(n); }                                              // da chamada de agora (elo.outra)
    void chamar_de_fora(uint32_t f, uint32_t a0) { chamar(f, a0); }
    void estado(Arq& a);                 // entre fatias (estado.cpp)

private:
    enum { Roda = 1, Pronta = 2, Espera = 4, Suspensa = 8, Parada = 16 };
    enum { EspDormir = 1, EspTempo, EspSema, EspEvento, EspCaixa, EspVpl, EspFpl, EspVblank, EspRpc };
    enum Armadilha : uint32_t { TrFimThread = 1, TrRetorno, TrFimModulo, TrFimRpc, TrFimCarga, TrOcioso };
    struct Moldura { int tipo; uint32_t regs[34], pc, aux, aux2; };
    struct Th {
        int id;
        uint32_t attr, option, entrada, pilha, tam_pilha, gp;
        int prio_ini, prio, estado;
        int esp = 0, esp_id = 0, acordadas = 0;
        uint64_t acorda = 0, ordem = 0;
        uint32_t bits = 0, modo = 0, ptr = 0;   // da espera
        uint32_t regs[34], pc;
        std::vector<Moldura> molduras;
        Rpc pedido;                             // de um módulo pedido pelo console
        int modulo = 0;
        bool com_pedido = false, apagar = false, irq = true;
        void arq(Arq& a);
    };
    struct Sema { uint32_t attr, option; int ini, max, conta; };
    struct Evento { uint32_t attr, option, ini, bits; };
    struct Caixa { uint32_t attr, option; std::vector<uint32_t> msgs; void arq(Arq& a) { a.vs(attr, option, msgs); } };
    struct Vpl { uint32_t attr, option, base; int tam, livre; std::map<uint32_t, uint32_t> blocos; void arq(Arq& a) { a.vs(attr, option, base, tam, livre, blocos); } };
    struct Fpl { uint32_t attr, option, base; uint32_t tam, n; std::vector<bool> usado; void arq(Arq& a) { a.vs(attr, option, base, tam, n, usado); } };
    struct Trat { uint32_t f = 0, arg = 0, modo = 0; bool tem = false; };
    struct Alarme { uint64_t t; uint32_t f, arg; };
    struct Relogio { uint32_t modo = 0, alvo = 0, base = 0; uint64_t desde = 0; uint32_t f_alvo = 0, a_alvo = 0, f_volta = 0, a_volta = 0; bool usado = false, passou = false; };
    struct Modulo { int id; std::string nome; uint32_t base, tam, entrada, gp; void arq(Arq& a) { a.vs(id, nome, base, tam, entrada, gp); } };
    using Func = uint32_t (*)(Iop&);
    struct Lib { std::string nome; std::map<int, Func> f; };

    static Iop* eu(void* p) { return static_cast<Iop*>(p); }
    // memória
    uint8_t* p(uint32_t a) { return ram_ + (a & (kIopRam - 1)); }
    uint32_t r32(uint32_t a) { uint32_t v; std::memcpy(&v, p(a & ~3u), 4); return v; }
    void w32(uint32_t a, uint32_t v) { std::memcpy(p(a & ~3u), &v, 4); tocar(a); }
    void w8(uint32_t a, uint8_t v) { *p(a) = v; tocar(a); }
    void tocar(uint32_t a) { if (c_.exec) c_.exec->escrita_externa(ram_, a & (kIopRam - 1)); }
    std::string texto(uint32_t a) { std::string s; while (*p(a) && s.size() < 4096) s += (char)*p(a++); return s; }
    uint32_t ler_chip(uint32_t e, uint32_t l);
    void esc_chip(uint32_t e, uint32_t v, uint32_t l);
    // chamadas
    uint32_t A(int n) { return n < 4 ? R()[4 + n] : r32(R()[29] + 4 * (uint32_t)n); }
    uint32_t* R() { return c_.ctx.regs; }
    void parar() { if (c_.exec) c_.exec->sair(); }
    void atender();
    void correr(uint32_t n);
    void armadilha(uint32_t k);
    uint32_t chamar(uint32_t f, uint32_t a0 = 0, uint32_t a1 = 0, uint32_t a2 = 0, uint32_t a3 = 0);
    void empilhar(int tipo, uint32_t f, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t aux = 0, uint32_t aux2 = 0);
    void falta(const std::string& s) { if (diario_.size() < 8000 && diario_.find(s) == std::string::npos) diario_ += s + "\n"; }
    std::string formatar(uint32_t fmt, const std::function<uint32_t()>& prox);
    // threads
    Th* th(uint32_t id) { auto i = ths_.find((int)id); return i == ths_.end() ? nullptr : i->second.get(); }
    bool filas_vazias() const { for (const auto& [k, t] : ths_) if (t->estado == Pronta) return false; return true; }
    Th* nova(uint32_t attr, uint32_t option, uint32_t f, uint32_t tam, int prio, int& erro);
    void comecar(Th& t, uint32_t a0, uint32_t a1);
    void pronta(Th& t);
    void acordar(Th& t, uint32_t ret);
    uint32_t esperar(int tipo, int id, uint64_t acorda = 0);
    void parar_thread(Th& t);
    void apagar(Th& t);
    void guardar();
    void escolher();
    std::vector<Th*> esperando(int tipo, int id, bool por_prio);
    void sinalizar(int id);
    void eventos(int id);
    bool evento_serve(const Evento& e, uint32_t bits, uint32_t modo) const { return modo & 1 ? e.bits & bits : (e.bits & bits) == bits; }
    // tempo e interrupções
    uint64_t proximo(uint64_t ate) const;
    void vencer();
    void fim_dma(int banco, int k);
    void sio2_dma(uint32_t* c);
    void atender_irq();
    uint64_t passo_relogio(int k) const;
    uint32_t contagem(int k) const;
    uint64_t estouro(int k, bool alvo) const;
    // módulos
    uint32_t recusar_ou_rodar(const std::vector<uint8_t>& d, const std::string& nome, Modulo*& m);
    Modulo* instalar(const std::vector<uint8_t>& d, const std::string& nome, int& erro);
    void ligar_importacoes(uint32_t ini, uint32_t fim);
    int carregar_por_nome(const std::string& nome, Modulo*& m);
    uint32_t comecar_aqui(Modulo& m, const std::vector<std::string>& args, uint32_t resultado);
    std::vector<uint8_t> ler_tudo(const std::string& nome);
    void copiar_ee(uint32_t ee, uint32_t iop, uint32_t n);
    uint32_t enviar(uint32_t cid, uint32_t pacote, uint32_t n, uint32_t de, uint32_t para, uint32_t extra);
    uint32_t pilha_args(uint32_t sp, const std::vector<std::string>& args, uint32_t& argc, uint32_t& argv);
    void registrar_libs();
    // SIF
    uint32_t achar_servidor(uint32_t sid);
    void devolver(uint32_t sd, uint32_t dados);
    void fim_rpc(uint32_t pacote, uint32_t cliente, uint32_t cid, uint32_t sd, uint32_t buf);

    uint8_t ram_[kIopRam + 16];
    uint8_t rapida_[0x1000];
    CpuTraduzida c_;
    mips::Tradutor trad_;
    mips::Interpretador ref_;
    mips::Ganchos ganchos_;
    uint64_t t_ = 0;
    uint32_t base_ = 0, pc_chamada_ = 0;
    bool chamada_ = false;
    std::map<int, std::unique_ptr<Th>> ths_;
    Th* atual_ = nullptr;
    int ids_ = 1;
    uint64_t ordem_ = 1ull << 62, frente_ = 1ull << 62;
    bool sem_troca_ = false, irq_on_ = true, ret_visto_ = false, sem_ret_ = false;
    int em_irq_ = 0;
    std::map<int, Sema> semas_;
    std::map<int, Evento> evs_;
    std::map<int, Caixa> caixas_;
    std::map<int, Vpl> vpls_;
    std::map<int, Fpl> fpls_;
    std::map<uint32_t, uint32_t> mem_;
    std::vector<Alarme> alarmes_;
    Relogio rel_[6];
    Trat trat_[64], vbl_[2][8];
    uint64_t irq_pend_ = 0, irq_masc_ = 0;
    uint32_t reg_istat_ = 0, reg_imask_ = 0, reg_dma_[2][4 * 7] = {}, reg_dpcr_[3] = {}, reg_dicr_[2] = {}, reg_outro_[0x100] = {};
    uint64_t dma_volta_[2] = {};   // DMA do som andando: quando acaba
    std::vector<Lib> libs_;
    std::map<std::string, uint32_t> exportadas_;   // biblioteca de um módulo do jogo -> tabela
    std::map<int, Modulo> mods_;
    std::map<uint32_t, Servidor> servidores_;
    std::vector<uint32_t> filas_rpc_;
    std::map<uint32_t, std::pair<uint32_t, uint32_t>> cmds_;   // sifcmd: função e argumento
    uint32_t strtok_ = 0;
    std::map<uint32_t, uint32_t> sem_servidor_;   // SIDs que o jogo procurou e não achou, e quantas vezes (para o log)
    uint32_t rpc_sid_ = 0, rpc_fno_ = 0;
    std::string diario_;
};

}  // namespace rhemu::ps2
