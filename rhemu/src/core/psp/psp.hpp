// RH-Emu — sistema do PSP por HLE (S5, D-87): memória, carregador, escalonador, objetos de espera e os módulos que
// os jogos importam. O Allegrex traduzido roda o jogo; a instrução SYSCALL só anota o número da função, e aqui ela é
// atendida entre fatias. O comportamento vem da documentação do pspsdk, dos resultados do PSP de verdade no
// pspautotests e da leitura do PPSSPP (GPL: só referência, nenhum código dele entrou).
#pragma once
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "../arq.hpp"
#include "../cpu_traduzida.hpp"
#include "../leitor/disco.hpp"
#include "../mips/allegrex.hpp"
#include "../mips/allegrex_interp.hpp"
#include "../mips/allegrex_tradutor.hpp"
#include "erros.hpp"

namespace rhemu::psp {

constexpr uint64_t kNunca = ~0ull;
constexpr uint32_t kHz = 222000000;
constexpr uint32_t kRam = 32u << 20, kVram = 2u << 20, kRapida = 16u << 10;
constexpr uint32_t kUsuario = 0x08800000, kUsuarioFim = 0x0A000000;
constexpr int kNumRegs = allegrex::kRegsUsados;
constexpr uint32_t kPfxPadraoTh = allegrex::kPfxPadrao;

using rhemu::Arq;   // estado salvo

// Partição de memória: blocos em ordem de endereço.
struct Alocador {
    struct Bloco {
        uint32_t ini, tam;
        int uid;
        std::string nome;
        void arq(Arq& a) { a.vs(ini, tam, uid, nome); }
    };
    uint32_t ini = 0, fim = 0;
    std::vector<Bloco> blocos;
    void preparar(uint32_t i, uint32_t f) { ini = i, fim = f, blocos.clear(); }
    // Devolve 0 se não couber. `alto` = do fim para o começo; `fixo` = endereço exato.
    uint32_t alocar(uint32_t tam, bool alto, const std::string& nome, uint32_t alinha = 256, uint32_t fixo = 0);
    bool soltar(uint32_t ini);
    uint32_t livre() const, maior() const;
    Bloco* achar(uint32_t ini);
};

enum TipoObj : int {
    ObjThread = 1, ObjSema, ObjEvf, ObjMbx, ObjVpl, ObjFpl, ObjMpp, ObjCallback, ObjTeh, ObjAlarme, ObjVtimer,
    ObjMutex, ObjLwMutex, ObjTls, ObjBloco, ObjModulo, ObjArquivo, ObjPasta, ObjHeap,
};
enum Estado : int { Rodando = 1, Pronta = 2, Esperando = 4, Suspensa = 8, Dormente = 16, Morta = 32 };
// Os tipos de espera com os números que o jogo vê em sceKernelReferThreadStatus.
enum TipoEspera : int {
    EspNada = 0, EspSono = 1, EspAtraso = 2, EspSema = 3, EspEvf = 4, EspMbx = 5, EspVpl = 6, EspFpl = 7, EspMpp = 8, EspFim = 9,
    EspMutex = 13, EspLwMutex = 14, EspTls = 15, EspVblank = 32, EspAudio, EspCtrl, EspUmd, EspIo, EspGe, EspDialogo, EspModulo,
    EspMultiVblank, EspOcupada,
};

struct Psp;
struct Thread;

struct Objeto {
    int uid = 0, tipo = 0;
    std::string nome;
    uint32_t attr = 0;
    std::vector<int> fila;  // threads esperando neste objeto, na ordem de chegada
    virtual ~Objeto() = default;
    virtual void arq(Arq& a) { a.vs(uid, tipo, nome, attr, fila); }
    // A thread tenta terminar a espera agora (depois de um callback). true = terminou, com o resultado em `r`.
    virtual bool tentar(Psp&, Thread&, uint32_t& r) { return r = 0, false; }
    virtual void repassar(Psp&) {}  // quem estava na frente da fila desistiu: os próximos podem caber
    virtual void disparar(Psp&, uint32_t) {}  // alarme ou temporizador vencido
};

struct Espera {
    int tipo = EspNada, id = 0;
    uint8_t cb = 0, avisou = 0;
    uint32_t w[5] = {};
    uint32_t pont = 0;         // onde o jogo quer o tempo que sobrou
    uint64_t prazo = kNunca;
};
struct ContextoCpu {
    uint32_t r[kNumRegs] = {};
    uint32_t pc = 0;
};
// Callback rodando por cima de uma espera (ou de sceKernelCheckCallback): o que restaurar no fim dele.
struct Moldura {
    Espera esp;
    ContextoCpu ctx;
    int cb = 0;
    uint8_t esperando = 0;
};

struct Thread : Objeto {
    int estado = Dormente, prio = 0, prio_ini = 0, exit = (int)ErrDormente, modulo = 0;
    uint32_t entrada = 0, pilha = 0, tam_pilha = 0, gp = 0;
    uint32_t acordares = 0, rodou = 0, preemp_int = 0, preemp_thr = 0, soltas = 0;
    uint64_t ciclos = 0;
    uint32_t pilha_ext = 0;
    uint8_t suspensa = 0, apagar = 0;
    uint8_t cb_vem = 0;         // saiu da espera para um callback, que começa quando a thread ganhar o processador
    ContextoCpu ctx;
    Espera esp;
    std::vector<int> cbs;       // callbacks desta thread
    std::vector<Moldura> molduras;
    uint32_t ult_vblank = 0;    // o vblank em que acabou a última espera por ele (D-569)
    uint32_t funcao = 0, chamou_de = 0;   // a última função do sistema e quem chamou: só para o log, fora do estado salvo
    void arq(Arq& a) override {
        Objeto::arq(a);
        a.vs(estado, prio, prio_ini, exit, modulo, entrada, pilha, tam_pilha, gp, acordares, rodou, preemp_int, preemp_thr, soltas, ciclos,
             pilha_ext, suspensa, apagar, cb_vem, ctx, esp, cbs, molduras);
        if (a.versao >= 2) a.v(ult_vblank);
    }
};

struct Callback : Objeto {
    int thread = 0;
    uint32_t func = 0, comum = 0, conta = 0, arg = 0;
    void arq(Arq& a) override { Objeto::arq(a), a.vs(thread, func, comum, conta, arg); }
};

struct Modulo : Objeto {
    uint32_t base = 0, tam = 0, gp = 0, entrada = 0, inicio = 0, parar = 0, texto = 0, tam_texto = 0, dados = 0, bss = 0, info_attr = 0;
    uint32_t seg_ini[4] = {}, seg_tam[4] = {}, nseg = 0;
    uint32_t prio = 0x20, pilha = 0x40000, attr_thread = 0;  // module_start_thread_parameter
    uint32_t nomod = 0;    // 1 = módulo do sistema atendido pelo HLE
    int estado = 0;        // 0 carregado, 1 iniciado, 2 parado
    int thread_inicio = 0;  // a thread de module_start ou module_stop
    int esperando = 0;     // quem espera por ela
    uint8_t parando = 0;
    uint32_t pont_status = 0;
    int bloco = 0;
    uint8_t versao[2] = {};
    void arq(Arq& a) override {
        Objeto::arq(a);
        a.vs(base, tam, gp, entrada, inicio, parar, texto, tam_texto, dados, bss, info_attr, seg_ini, seg_tam, nseg, prio, pilha, attr_thread,
             nomod, estado, thread_inicio, esperando, parando, pont_status, bloco, versao);
    }
};

struct BlocoMem : Objeto {
    uint32_t ini = 0;
    int part = 2;
    void arq(Arq& a) override { Objeto::arq(a), a.vs(ini, part); }
};

enum TipoEvento : uint8_t { EvPrazo, EvVblank, EvFimVblank, EvAlarme, EvVtimer, EvGe, EvAudio, EvIo, EvAcordar };
struct Evento {
    uint64_t t;
    uint32_t ordem;
    uint8_t tipo;
    uint8_t zero[3];   // vai no estado salvo: sem nome, o enchimento levava lixo da pilha
    int id;
    uint32_t p;
};

// Funções importadas pelos jogos.
enum : uint8_t { NI = 1 /* não numa interrupção */, ND = 2 /* não com o despacho parado */ };
struct Funcao {
    const char* nome;
    void (*f)(Psp&);
    uint8_t regras = 0;
    uint32_t nid = 0;  // 0 = os 4 primeiros bytes do SHA-1 do nome
};
struct FuncaoLigada {
    std::string lib;
    const Funcao* f;
    uint32_t nid;
};

struct SubIntr {
    uint32_t func = 0, arg = 0;
    uint8_t ligada = 0, existe = 0;
};

struct Io;       // io.cpp
struct Ge;       // ge.hpp
struct Audio;    // audio.cpp
struct Utilidade;  // utilidade.cpp
struct Midia;      // midia.cpp, atrac.cpp e video.cpp

struct Psp {
    // ---------------------------------------------------------------- memória
    std::vector<uint8_t> ram = std::vector<uint8_t>(kRam), vram = std::vector<uint8_t>(kVram), rapida = std::vector<uint8_t>(kRapida);
    CpuTraduzida c;
    allegrex::Tradutor trad;
    allegrex::Interpretador ref;
    allegrex::Ganchos ganchos;

    Psp();
    ~Psp();
    // Ponteiro para n bytes do console, ou nulo se o endereço não é memória.
    uint8_t* ptr(uint32_t a, uint32_t n = 1);
    uint8_t* ptr_cru(uint32_t a, uint32_t n = 1);   // sem esperar pelo desenho pendente (D-403)
    // Endereços que não são memória, usados pelo programa: a leitura dá 0 e a escrita some. Só para o log (D-568).
    struct { uint32_t vezes = 0, end = 0, pc = 0; } fora_ler, fora_esc;
    std::vector<uint32_t> chamadas;                  // quantas vezes cada função foi chamada desde mais_chamadas()
    std::string mais_chamadas();                     // as três mais chamadas, e zera a conta
    std::string situacao();                          // onde cada thread está, para o log
    bool vram_presa = false;                         // há desenho pendente: ptr() na memória de vídeo espera por ele
    bool valido(uint32_t a, uint32_t n = 1) { return ptr_cru(a, n) != nullptr; }
    bool valido4(uint32_t a, uint32_t n = 4) { return !(a & 3) && ptr_cru(a, n); }
    template <class T> T ler(uint32_t a) {
        T v{};
        if (const uint8_t* p = ptr(a, sizeof v)) std::memcpy(&v, p, sizeof v);
        return v;
    }
    template <class T> void esc(uint32_t a, T v) {
        if (uint8_t* p = ptr(a, sizeof v)) std::memcpy(p, &v, sizeof v);
    }
    uint32_t r32(uint32_t a) { return ler<uint32_t>(a); }
    uint16_t r16(uint32_t a) { return ler<uint16_t>(a); }
    uint8_t r8(uint32_t a) { return ler<uint8_t>(a); }
    void w32(uint32_t a, uint32_t v) { esc<uint32_t>(a, v); }
    void w16(uint32_t a, uint16_t v) { esc<uint16_t>(a, v); }
    void w8(uint32_t a, uint8_t v) { esc<uint8_t>(a, v); }
    void w64(uint32_t a, uint64_t v) { esc<uint64_t>(a, v); }
    // O sistema escreveu nesta faixa: descarta código traduzido dela.
    void mudou(uint32_t a, uint32_t n);
    std::string txt(uint32_t a, uint32_t max = 1024);
    void w_txt(uint32_t a, const std::string& s, uint32_t tam);  // preenche com zeros

    // ---------------------------------------------------------------- argumentos e resultado da função atual
    uint32_t a(int n) { return n < 8 ? c.ctx.regs[4 + n] : r32(c.ctx.regs[29] + 4 * (n - 8)); }
    int s(int n) { return (int)a(n); }
    uint64_t a64(int n) { return a(n) | (uint64_t)a(n + 1) << 32; }
    float f(int n) {
        float x;
        std::memcpy(&x, &c.ctx.regs[allegrex::F0 + 12 + n], 4);
        return x;
    }
    void ret(uint32_t v) { c.ctx.regs[2] = v; }
    void ret64(uint64_t v) { c.ctx.regs[2] = (uint32_t)v, c.ctx.regs[3] = (uint32_t)(v >> 32); }
    void retf(float x) { std::memcpy(&c.ctx.regs[allegrex::F0], &x, 4); }
    void gastar(uint32_t ciclos) { t += ciclos; }
    void gastar_us(uint32_t us) { t += (uint64_t)us * 222; }

    // ---------------------------------------------------------------- objetos
    std::map<int, std::unique_ptr<Objeto>> objetos;
    int prox_uid = 0x101;
    bool adiado = false;  // sceKernelTerminateThread acorda quem esperava, mas não troca de thread
    uint32_t curtas = 0;  // esperas de 0 ou 1 us já feitas
    template <class T> T* novo(int tipo, const std::string& nome) {
        auto o = std::make_unique<T>();
        T* p = o.get();
        p->tipo = tipo;
        p->nome = nome.substr(0, 31);
        while (objetos.count(prox_uid)) prox_uid++;
        p->uid = prox_uid;
        prox_uid += 2;
        objetos[p->uid] = std::move(o);
        return p;
    }
    template <class T> T* pega(int uid, int tipo) {
        auto it = objetos.find(uid);
        return it == objetos.end() || it->second->tipo != tipo ? nullptr : static_cast<T*>(it->second.get());
    }
    Thread* thread(int uid) { return pega<Thread>(uid, ObjThread); }
    void apagar(int uid) { objetos.erase(uid); }

    // ---------------------------------------------------------------- tempo e eventos
    uint64_t t = 0;                 // ciclos de 222 MHz desde o começo
    std::vector<Evento> eventos;
    uint32_t ordem_ev = 0;
    uint64_t us() const { return t / 222; }
    void marcar(uint64_t quando, uint8_t tipo, int id, uint32_t p = 0) { eventos.push_back({quando, ordem_ev++, tipo, {}, id, p}); }
    void desmarcar(uint8_t tipo, int id);
    void atender_eventos();
    uint64_t proximo_evento() const;

    // ---------------------------------------------------------------- escalonador
    int atual = 0;                  // thread rodando (0 = nenhuma: o processador espera)
    std::deque<int> prontas[128];
    bool despacho = true, intr = true;
    int em_intr = 0;
    bool replanejar = false;
    Thread* eu() { return thread(atual); }
    void salvar_ctx(ContextoCpu& k), repor_ctx(const ContextoCpu& k);
    void por_na_fila(Thread& th, bool frente = false);
    void tirar_da_fila(Thread& th);
    void escolher();
    int pior_prio() const;
    // Põe a thread atual para esperar. O resultado chega por `acordar`.
    void esperar(int tipo, int id, uint32_t pont_tempo = 0, bool cb = false, uint32_t w0 = 0, uint32_t w1 = 0, uint32_t w2 = 0,
                 uint32_t w3 = 0, uint32_t w4 = 0);
    void esperar_ate(int tipo, int id, uint64_t prazo, bool cb);
    void acordar(Thread& th, uint32_t resultado);
    void acordar_todas(Objeto& o, uint32_t resultado);
    void acordar_tipo(int tipo, int id, uint32_t resultado);
    void sair_da_espera(Thread& th);     // tira das filas do objeto
    Thread* primeiro(Objeto& o, bool por_prio);  // próximo da fila
    int criar_thread(const std::string& nome, uint32_t entrada, int prio, uint32_t pilha, uint32_t attr, uint32_t opcoes, uint32_t& erro);
    int iniciar_thread(Thread& th, uint32_t tam, uint32_t arg);
    void zerar_thread(Thread& th);
    void fim_da_thread(Thread& th, uint32_t exit, bool apagar);
    void encerrar_thread(Thread& th);    // solta memória, callbacks e o objeto
    uint32_t frente_pilha(Thread& th);
    void entrar_callback(Thread& th, Callback& cb);
    bool rodar_callbacks(Thread& th, bool conferir);
    void fim_callback();
    // Roda uma função do jogo na própria thread (ela pode esperar) e continua em mpeg_put_volta com os números `w`.
    void rodar_na_thread(uint32_t func, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t gp, const uint32_t (&w)[5]);
    void notificar(int cb, uint32_t arg);
    int ultima_espera_ = 0, ultima_viva_ = 0;
    // Roda uma função do jogo como interrupção (não pode esperar) e devolve o v0.
    uint32_t chamar(uint32_t func, uint32_t a0 = 0, uint32_t a1 = 0, uint32_t a2 = 0, uint32_t a3 = 0);
    bool fim_chamada = false;
    std::vector<std::function<void()>> pendentes;  // interrupções que chegaram com elas desligadas
    void interrupcao(std::function<void()> f);
    void avisar_eventos_thread(int quem, uint32_t qual);

    void executar(uint64_t ate);
    void rodar_ate(uint64_t fim);
    void atender_syscall(uint32_t codigo);
    int syscall_pend = -1;
    std::string parou;              // motivo de o sistema ter parado (vazio = rodando)
    bool saiu = false;              // sceKernelExitGame (com trocar_por cheio: sceKernelLoadExec)
    std::vector<uint8_t> trocar_por;
    std::string trocar_arg;
    std::vector<int> tratadores;    // sceKernelRegisterThreadEventHandler
    std::map<uint32_t, SubIntr> subintr;  // (interrupção << 8 | número)
    void subinterrupcao(int n, int so = -1);
    void intr_ligada_mudou();

    // ---------------------------------------------------------------- vídeo e tempo de quadro
    uint64_t t_quadro = 0;          // começo do quadro atual (fim do vblank)
    uint64_t t_vblank() const { return t_quadro - 162392 + (no_vblank ? 3703700 : 0); }   // o último começo de vblank
    uint32_t vcount = 0, no_vblank = 0;
    uint64_t hcount_base = 0;
    struct Tela {
        uint32_t end = 0, largura = 0, formato = 0;
    } tela, tela_prox;
    uint8_t tela_mudou = 0;
    uint32_t modo[3] = {0, 480, 272};
    void vblank(), fim_vblank();

    // ---------------------------------------------------------------- controle
    uint32_t botoes = 0, lx = 128, ly = 128;
    uint32_t ctrl_modo = 0, ctrl_ciclo = 0, ctrl_fez = 0, ctrl_quebrou = 0, ctrl_apertou = 0, ctrl_ant = 0;
    uint32_t ctrl_conta = 0;
    struct AmostraCtrl { uint32_t us, botoes, eixos, z1, z2; } ctrl[64] = {};
    uint32_t ctrl_w = 0, ctrl_r = 0;
    void amostrar_controle();

    // ---------------------------------------------------------------- memória do sistema
    Alocador part_usuario, part_kernel, part_vsh;
    Alocador* particao(int n) { return n == 2 || n == 6 ? &part_usuario : n == 5 ? &part_vsh : nullptr; }
    uint32_t versao_sdk = 0, versao_compilador = 0;
    uint8_t volatil_preso = 0, umd_ativo = 1;
    uint32_t estado_umd() const { return umd_ativo ? 0x32 : 0x12; }   // 0x32 = presente, inicializado e pronto
    int cb_energia[16] = {}, cb_umd = 0;
    uint32_t mhz = 222, mhz_bus = 111, resto_mhz = 0;
    uint32_t oitavos = 8;        // D-477: quanto tempo passa a cada ciclo, em oitavos (o jogo não vê)
    bool disco_rapido = false;   // D-479
    uint64_t hora_base = 0;         // microssegundos desde 1970 no começo do jogo
    int ctrl_ocioso[2] = {-1, -1};

    // ---------------------------------------------------------------- funções e módulos
    std::vector<FuncaoLigada> funcoes;
    size_t funcoes_base = 0;         // daqui em diante: importações sem implementação, na ordem em que apareceram
    std::unordered_map<uint64_t, int> por_nid;     // (hash da lib, nid) -> índice
    std::map<std::pair<std::string, uint32_t>, uint32_t> exportados;   // de módulos do jogo
    struct Pendente { std::string lib; uint32_t nid, stub; };
    std::vector<Pendente> sem_dono;
    void registrar(const char* lib, const Funcao* f, size_t n);
    int achar_funcao(const std::string& lib, uint32_t nid) const;
    // Carrega um ELF/PRX (ou PBP já aberto). Devolve o módulo ou nulo.
    Modulo* carregar_modulo(const std::vector<uint8_t>& d, const std::string& nome, std::string& erro);
    std::vector<uint8_t> desembrulhar(const std::vector<uint8_t>& d, std::string& erro);  // PBP e ~PSP
    bool iniciar_jogo(const std::vector<uint8_t>& exec, const std::string& argv0, std::string& erro);
    std::string argv0;
    std::map<uint32_t, uint32_t> faltou;           // funções sem implementação chamadas (índice -> vezes)
    int diz_faltou = 0;

    // ---------------------------------------------------------------- partes
    std::unique_ptr<Io> io;
    std::unique_ptr<Ge> ge;
    std::unique_ptr<Audio> som;
    std::unique_ptr<Utilidade> util;
    std::unique_ptr<Midia> midia;
    std::string id_jogo, titulo;
    std::string pasta_ms;           // o Memory Stick no disco do aparelho
    std::string saida_teste;        // texto de programas de teste (emulator:)
    std::string tty;                // o que o programa escreve em stdout e stderr
    bool teste = false;             // responde ao dispositivo "emulator:"
    bool rastro = false;            // escreve cada função chamada no stderr (desenvolvimento)

    void reiniciar();
    void arq(Arq& a);
};

uint32_t nid_do_nome(const char* nome);
void registrar_threads(Psp&);
void registrar_esperas(Psp&);
void registrar_sistema(Psp&);
void registrar_io(Psp&);
void registrar_video(Psp&);
void registrar_som(Psp&);
void registrar_utilidade(Psp&);

// Endereços dos retornos falsos no kernel.
constexpr uint32_t kRetThread = 0x08000100, kRetCallback = 0x08000110, kRetChamada = 0x08000120, kRetExtensao = 0x08000130, kRetVolta = 0x08000140, kPilhaIntr = 0x08010000;
enum : uint32_t { SysFimThread = 0xFFF00, SysFimCallback, SysFimChamada, SysFimExtensao, SysFimVolta };

#define PSP_FUNCS(psp, lib, tab) (psp).registrar(lib, tab, sizeof(tab) / sizeof((tab)[0]))

}  // namespace rhemu::psp
