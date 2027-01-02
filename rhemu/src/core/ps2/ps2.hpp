// RH-Emu — PlayStation 2 (S6): o console inteiro. O EE, as duas VUs e o IOP rodam no tradutor universal; o kernel do EE
// e o sistema do IOP são em HLE, sem precisar da BIOS (a do dono, se houver, só empresta os módulos "rom0:").
//
// Tempo: tudo é contado em ciclos do EE (294,912 MHz). O EE anda até o próximo evento e o IOP alcança. Um DMA é feito de
// uma vez no fim do bloco que o ligou e fica "ocupado" pelo tempo que levaria.
//
// Thread da VU1 e do GS (D-105): o DMA copia os dados do VIF1 e do GIF para uma fila e o EE segue; a thread desempacota,
// roda a VU1 e desenha. O EE só espera por ela no fim do DMA (que tem hora marcada) ou quando olha para algo que ela
// mexe, então o resultado não depende de qual das duas correu mais.
#pragma once
#include <array>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <set>
#include <thread>

#include "../leitor/disco.hpp"
#include "../mips/ee.hpp"
#include "gs.hpp"
#include "iop.hpp"
#include "ipu.hpp"
#include "preso.hpp"
#include "spu2.hpp"
#include "vu.hpp"

namespace rhemu::ps2 {

constexpr uint32_t kRam = 0x2000000;
constexpr uint64_t kEeHz = 294912000;

struct Arquivos {   // host0/cdrom0/mc0/rom0, comum ao EE e ao IOP
    std::string pasta_host, pasta_mc;
    leitor::Disco* disco = nullptr;
    std::vector<uint8_t> bios;
    std::function<void(const std::string&)> texto;
    int abrir(const std::string& nome, int modo);
    int fechar(int fd);
    int ler(int fd, uint8_t* p, uint32_t n);
    int escrever(int fd, const uint8_t* p, uint32_t n);
    int andar(int fd, int desloc, int de);
    int tamanho(int fd);
    void fechar_todos() { abertos_.clear(); }
    void estado(Arq& a);          // os abertos, pelo nome; dos que estão sendo gravados, também o conteúdo
    ~Arquivos() { fechar_todos(); }

private:
    struct Aberto { std::vector<uint8_t> d; uint32_t lba = 0, tam = 0, pos = 0; bool do_disco = false, sujo = false; std::string caminho, nome; };
    int montar(const std::string& nome, int modo, Aberto& a) const;
    bool do_rom0(const std::string& nome, std::vector<uint8_t>& d) const;
    std::map<int, Aberto> abertos_;
    int prox_ = 3;
};

class Ps2 {
public:
    Ps2();
    ~Ps2();
    CpuTraduzida ee, vu0, vu1;
    Iop iop;
    Gs gs;
    Spu2 spu;
    Arquivos arq;
    std::function<void(const std::string&)> texto;
    uint32_t botoes[2] = {0xFFFF, 0xFFFF};          // como o controle manda: 0 = apertado
    uint8_t eixos[2][4] = {{128, 128, 128, 128}, {128, 128, 128, 128}};

    bool controle2 = false;

    void configurar(const OpcoesCpu& op);
    void reiniciar();
    bool carregar_elf(const std::vector<uint8_t>& elf, const std::string& nome, const std::vector<std::string>& args, std::string& erro);
    void estado(Arq& a);                             // só entre quadros (estado.cpp)
    void quadro();                                   // até o começo do próximo apagamento vertical
    void rodar(uint64_t ate);
    uint64_t agora() const { return t_ + (uint64_t)(uint32_t)(ee.ctx.ciclos - base_) * 100 / ajuste.ciclos_ee; }
    bool acabou() const { return acabou_; }
    bool diferenca() const;
    enum class Fim { Anda, Saiu, Parou };                               // D-683: o jogo pediu para sair, ou o console não tem como seguir
    Fim fim() const { return fim_; }
    const std::string& motivo() const { return motivo_; }
    std::string relatorio() const;
    void abrir_tampa();    // o disco já saiu de `arq`
    void fechar_tampa();   // com o disco novo em `arq`
    double fps() const { return gs.modo() == 3 ? 50.0 : 59.94; }
    const std::string& diario() const { return diario_; }
    void falta(const std::string& s) {
        std::string& d = std::this_thread::get_id() == id_fio_ ? diario_vu_ : diario_;
        if (d.size() < 8000 && d.find(s) == std::string::npos) d += s + "\n";
    }
    // Perfil por jogo (perfis.hpp).
    struct Ajustes { uint32_t ciclos_ee = 100; bool prender_vu = true, vu_thread = false, video_thread = false, video_desenho = true, video_metade = false, disco_rapido = false; } ajuste;
    uint8_t* ram() { return ram_; }
    const uint8_t* rapida() const { return spr_; }
    jit::Tradutor& tradutor_ee() { return trad_; }
    void abrir_caches(const OpcoesCpu& op, const std::string& pasta);   // antes de configurar()
    void fechar();                                                      // guarda os caches e para a thread
    void trocar_desenhista(std::unique_ptr<Desenhista> d);
    void tela(TelaGs& t);
    bool tela_repete();                                                 // Prompt O: a tela deste quadro é a de antes; uma vez por quadro, antes de tela()
    bool tela_do_desenho(TelaGs& t);
    std::string onde_gira() const;                                      // o laço em que o EE está: código e registradores (D-566)
    uint32_t deci2(uint32_t f, uint32_t q);
    // O diagnóstico de um jogo preso (preso.cpp, D-627 a D-632).
    Laco procurar_laco(uint32_t limite, Giro* g = nullptr);             // anda até `limite` instruções do jogo; só entre quadros (ou num que não volta: g)
    bool soltar(const Laco& l);                                         // a saída de segurança
    std::string texto_preso(const std::string& cabeca, const Laco& l, size_t cabe = kMaxTexto);
    bool preso_mudou() { return std::exchange(preso_novo_, false); }    // um tratador (ou função do jogo) foi interrompido
    std::string texto_interrompidos() const;                            // e o que se viu dele, para o topo do ps2-preso.txt (D-684)
    bool isca_mudou() { return std::exchange(isca_nova_, false); }      // o jogo mexeu na página reservada
    struct Isca { uint32_t e, v, pc, ra, larg; };
    std::string texto_isca() const;                                     // o que ele fez ali, uma linha por vez
    uint32_t saidas() const { return saidas_; }
    jit::Referencia* interpretador = nullptr;                           // no lugar do de sempre; antes de configurar()
    bool calado = false;                                                // não escreve no log (a partida refeita do diagnóstico, D-630)
    std::string situacao() const;                                       // onde cada thread do EE está, para o log
    bool com_thread() const { return fio_.joinable(); }
    struct Tempos { double vu_ms = 0, espera_ms = 0; };
    Tempos tempos() const { return tempos_; }

private:
    static Ps2* eu(void* p) { return static_cast<Ps2*>(p); }
    // ---- memória
    uint8_t* p(uint32_t a) { return (a & 0x70000000) == 0x70000000 ? spr_ + (a & 0x3FFF) : ram_ + (a & (kRam - 1)); }
    uint32_t r32(uint32_t a) { uint32_t v; std::memcpy(&v, p(a & ~3u), 4); return v; }
    void w32(uint32_t a, uint32_t v) { std::memcpy(p(a & ~3u), &v, 4); mudou(a, 4); }
    void mudou(uint32_t a, uint32_t n);
    std::string str(uint32_t a) { std::string s; while (*p(a) && s.size() < 1024) s += (char)*p(a++); return s; }
    uint32_t ler_reg(uint32_t e, uint32_t l);
    uint32_t valor_reg(uint32_t e, uint32_t l);
    void esc_reg(uint32_t e, uint32_t v, uint32_t l);
    uint32_t* R() { return ee.ctx.regs; }
    void parar() { if (ee.exec) ee.exec->sair(); }

    // ---- kernel do EE (kernel.cpp)
    enum { Roda = 1, Pronta = 2, Espera = 4, Suspensa = 8, Parada = 16 };
    struct Th {
        int id;
        uint32_t entrada = 0, pilha = 0, tam = 0, gp = 0, attr = 0, option = 0;
        int prio_ini = 0, prio = 0, estado = Parada, esp = 0, esp_id = 0, acordadas = 0;
        uint64_t ordem = 0;
        uint32_t regs[ee::ATRASO] = {}, pc = 0;
    };
    struct Sema { int conta, max, ini; uint32_t attr, option; };
    struct Trat { int id; uint32_t f, arg, gp, dois; };   // gp: o de quem registrou
    struct Alarme { int id; uint64_t t; uint32_t f, arg, tempo, gp; };
    Th* th(uint32_t id) { auto i = ths_.find((int)id); return i == ths_.end() ? nullptr : &i->second; }
    void syscall();
    void atender_syscall();
    bool quieto() const;
    const char* passo_visto(jit::Barramento& b, bool tudo = false);
    void proteger_isca(bool sim);
    void isca_escrita(uint32_t e, uint32_t v, uint32_t larg);
    void isca_chamada();
    void anotar_syscall(ChamadaSys& s);
    ChamadaSys fila_sys_[kFilaSys];
    uint32_t fila_sys_n_ = 0, quadros_ = 0, saidas_ = 0;
    bool isca_ = false, isca_nova_ = false;
    std::vector<Isca> isca_escritas_, isca_chamadas_;
    static constexpr uint32_t kSysOriginal = 4;      // código da instrução syscall dos trechos da tabela (kernel.cpp)
    void memoria_do_kernel();
    void armadilha_da_volta();
    static constexpr uint32_t kSysVolta = 6, kVoltaJogo = 0x1020;   // o da volta de uma função do jogo, e onde ele está
    uint32_t vai_ao_jogo(uint32_t n);
    // As chamadas que a função do jogo está atendendo (D-678): de quem (a thread, ou menos o nível do tratador), a função, para onde e com que
    // registradores o jogo volta. `gasto`: ciclos seguidos dentro dela (D-681).
    struct Volta { uint64_t gasto = 0; int dono = 0; uint32_t n = 0, f = 0, pc = 0, sp = 0, regs[ee::ATRASO] = {}; };
    static_assert(std::has_unique_object_representations_v<Volta>, "vai inteira para o estado salvo");
    std::vector<Volta> voltas_;
    int dono() const { return em_irq_ ? -em_irq_ : atual_ ? atual_->id : 0; }
    void esquecer_voltas(int dono) { std::erase_if(voltas_, [&](const Volta& v) { return v.dono == dono; }); }
    void levar_ao_jogo(uint32_t n, uint32_t f);
    bool voltar_ao_jogo();
    void devolver(const Volta& v);
    uint32_t tlb(uint32_t n, const uint32_t* a);
    void reset_ee(uint32_t bits);
    // Linhas do log, até 24 de cada por partida.
    void anotar_entrada(uint32_t n, uint32_t f);
    uint32_t entradas_ = 0, copias_ = 0, resets_ = 0;
    std::set<std::array<uint32_t, 4>> levadas_;
    void trocar_chamada(uint32_t n, uint32_t f);
    uint32_t achar_palavra(uint32_t de, uint32_t ate, uint32_t valor);
    uint32_t trocas_ = 0;                            // linhas do log
    // Os tratadores, os alarmes e as funções do jogo que não voltam (D-679 a D-681). tipo: 0 INTC, 1 DMAC, 2 alarme, 3 função do jogo.
    static constexpr uint64_t kFolga = 2000000, kLimiteTrat = 300000000, kLimiteCalado = 20000000;
    struct Preso {
        int tipo; uint32_t n, f, arg, gp;
        std::array<uint32_t, 3> chave() const { return {(uint32_t)tipo, tipo == 2 ? 0 : n, f}; }
    };
    uint32_t chamar(int tipo, uint32_t n, uint32_t f, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t gp);
    bool interromper(const Preso& q, uint64_t ciclos);
    void ler_passo_a_passo();
    std::string nome_de(const Preso& q) const;
    std::string linhas(uint32_t de, uint32_t ate, uint32_t pc, const Laco& l);
    void tirar(const Preso& q);
    void vigiar_volta(int de, uint64_t ciclos);
    void acabar(Fim f, const std::string& motivo) { if (!acabou_) fim_ = f, motivo_ = motivo; acabou_ = true, parar(); }
    Fim fim_ = Fim::Anda;
    std::string motivo_;
    std::map<std::array<uint32_t, 3>, uint32_t> contas_;
    std::set<uint32_t> alarmes_mudos_;
    std::vector<Lido> lidas_;                        // as 64 primeiras leituras de chip do tratador de agora
    std::vector<std::pair<std::array<uint32_t, 3>, std::string>> interrompidos_;
    uint64_t maior_trat_ = 0;
    bool solto_ = false, cortou_ = false, avisou_solto_ = false, lidas_certas_ = false, preso_novo_ = false;
    void guardar();
    void escolher();
    void pronta(Th& t) { t.estado = Pronta, t.ordem = ordem_++; }
    void acordar(Th& t, uint32_t ret);
    void comecar(Th& t, uint32_t arg);
    void zerar(Th& t) { esquecer_voltas(t.id), t.estado = Parada, t.esp = t.esp_id = 0, t.acordadas = 0, t.prio = t.prio_ini; }
    void ret(uint32_t v) { R()[8] = v, R()[9] = (uint32_t)((int32_t)v >> 31); }
    void intc(int causa) { i_stat_ |= 1u << causa; }
    void atender_irq();
    bool irq_aberta();
    int por_tratador(std::vector<Trat>& l, uint32_t f, int antes, uint32_t arg, bool dois);
    bool executar(const std::string& nome, const std::vector<std::string>& args);
    void sif_dma(uint32_t lista, uint32_t n);
    void entregar_comandos();
    void servidores();
    void servidores_disco();

    // ---- DMA, VIF e relógios (dma.cpp)
    struct Canal { uint32_t chcr = 0, madr = 0, qwc = 0, tadr = 0, asr[2] = {}, sadr = 0; uint64_t fim = 0; bool ativo = false, pendente = false, tag_fim = false, pela_fila = false; uint32_t gasto = 0; uint64_t desde = 0; };
    struct Vif {
        int n = 0;
        uint32_t stat = 0, err = 0, mark = 0, cycle = 0x0404, mode = 0, num = 0, mask = 0, code = 0, itops = 0, base = 0, ofst = 0, tops = 0, itop = 0, top = 0;
        uint32_t row[4] = {}, col[4] = {};
        uint32_t cmd = 0, faltam = 0;        // comando de agora e quantas palavras faltam dele
        uint32_t pos = 0;
        std::vector<uint32_t> dados;         // do UNPACK, MPG ou DIRECT ainda incompleto
        std::vector<uint32_t> fifo;          // parado: o que ficou para depois
        bool parado = false, parar_depois = false;
        void arq(Arq& a);
    } vif_[2];
    void rodar_canal(int k);
    bool buscar_tag(int k);
    void continuar_vif(int n);
    void escrever_micro(int n, uint32_t a, const void* d, uint32_t b);
    void kick(uint32_t qw);
    void correr(uint64_t n);
    void acontecer();                                // o que vence fora do EE, antes de cada fatia dele
    void fatia(uint64_t ate);
    void gif3(uint32_t v);
    uint32_t ler_canal(int k, uint32_t r);
    void esc_canal(int k, uint32_t r, uint32_t v);
    void vblank(bool inicio);
    void comecar_programa(uint32_t entrada, uint32_t gp, const std::vector<std::string>& args);
    void reiniciar_iop(const std::string& args);
    uint32_t mover(int k, uint32_t& madr, uint32_t qwc);
    void fim_canal(int k);
    void ligar_dma();
    void alimentar_ipu();                            // entrada, comando e saída da IPU até nada mais andar
    void vif(int n, const uint32_t* w, uint32_t palavras);
    void vif_dados(Vif& v);
    void vif_codigo(Vif& v, uint32_t c);
    void desempacotar(Vif& v, const uint32_t* w, size_t n);
    void rodar_vu(int n, uint32_t pc, bool continua);
    void vu0_macro(uint32_t inst, uint32_t valor);
    void iniciar_vu0(uint32_t pc);
    void preparar_vu(int n);
    uint64_t passo_relogio(int k) const;
    uint32_t contagem(int k);
    // O kernel deixa os relógios 2 e 3 contando antes do jogo, sem interrupção, e há jogo que conta com isso (D-634). Vale até o jogo mexer
    // num deles; como nada interrompe, não há acontecimento a marcar.
    bool do_kernel(int k) const { const Relogio& r = rel_[k]; return k >= 2 && !r.desde && !r.base && r.comp == 0xFFFF && r.modo == (k == 3 ? 0x100u : 0u); }
    uint64_t proximo_relogio(int k) const;
    void vencer_relogio(int k);
    uint64_t proximo(uint64_t ate) const;
    void vencer();

    alignas(16) uint8_t ram_[kRam + 16];
    alignas(16) uint8_t spr_[0x4000 + 16];
    alignas(16) uint8_t micro_[2][0x4000 + 16], dados_[2][0x4000 + 16];
    ee::Tradutor trad_;
    ee::Interpretador ref_;
    ee::Ganchos ganchos_;
    vu::Tradutor trad_vu_[2] = {vu::Tradutor(0xFF0, 0xFF8, "VU0"), vu::Tradutor()};
    vu::Interpretador ref_vu_[2] = {vu::Interpretador(0xFF0, 0xFF8), vu::Interpretador()};
    vu::GanchosVu ganchos_vu_[2];
    bool vu_fim_[2] = {}, micro_mudou_[2] = {true, true};
    uint32_t leitores_[2] = {};
    uint64_t gasto_vu_ = 0;             // da VU1, desde a última vez que o canal 1 acertou as contas

    // ---- a thread da VU1 e do GS (fio.cpp)
    struct Pedido { int via; std::vector<uint32_t> d; };   // 1 = VIF1, 3 = GIF pelo caminho 3
    void ligar_fio();
    void parar_fio();
    void trabalhar();
    void juntar();                      // espera a fila esvaziar e recolhe o que ela anotou
    bool mandar(int via, const uint32_t* w, uint32_t palavras);   // falso = tem de ser feito aqui, na hora
    bool simples(const uint32_t* w, uint32_t palavras);
    std::thread fio_;
    std::mutex mu_;
    std::condition_variable tem_, vazia_;
    std::deque<Pedido> fila_;
    std::vector<std::vector<uint32_t>> livres_;
    size_t na_fila_ = 0;                // palavras
    bool fazendo_ = false, sair_ = false, usou_fio_ = false;
    std::thread::id id_fio_;
    bool gs_irq_ = false;
    std::string diario_vu_;
    bool olho_certo_ = false;
    struct Olheiro { uint32_t faltam = 0, cycle = 0; } olho_;   // onde o VIF1 vai estar quando a fila acabar
    uint32_t est_dma_ = 0, est_vu_ = 0;                         // a conta do último DMA do canal 1: transferência e VU1
    Tempos tempos_;

    uint64_t t_ = 0, proximo_vbl_ = 0, fim_vbl_ = 0;
    uint32_t base_ = 0, campo_ = 0;
    // Espera vazia: o mesmo registrador lido várias vezes seguidas, com o mesmo valor e quase nada no meio.
    uint32_t esp_end_ = 0, esp_valor_ = 0, esp_vezes_ = 0;
    uint64_t esp_t_ = 0;
    bool ocioso_ = false;
    bool quadro_novo_ = false, acabou_ = false;
    bool sys_ = false, sys_ret_ = false;
    uint32_t sys_cod_ = 0;
    struct ChamadaVu { uint32_t inst, valor; };
    std::vector<ChamadaVu> vu_pedidos_;
    std::vector<std::pair<int, std::array<uint32_t, 4>>> fifo_ee_;   // escritas nos FIFOs do VIF e do GIF, atendidas entre fatias
    uint64_t iop_volta_ = 0, iop_desde_ = 0;
    std::string args_iop_;
    std::vector<std::string> args_ee_;
    int saida_ = 0, sif_espera_ = 0;
    uint64_t sif_quando_ = 0;                        // o último SifSetDma: a fila ainda "anda" por um instante
    uint32_t sif_num_ = 0;
    uint32_t vif_volta_ = 0;
    void atualizar_controles();
    int em_irq_ = 0;
    std::map<int, Th> ths_;
    Th* atual_ = nullptr;
    int ids_ = 1, sids_ = 1, hids_ = 1, aids_ = 1;
    uint64_t ordem_ = 1ull << 62, frente_ = 1ull << 62;
    bool sem_troca_ = false, se_suspendeu_ = false;
    std::map<int, Sema> semas_;
    std::vector<Trat> trat_intc_[16], trat_dma_[16];
    std::vector<Alarme> alarmes_;
    std::map<uint32_t, uint32_t> sys_jogo_;
    uint32_t i_stat_ = 0, i_mask_ = 0, d_ctrl_ = 0, d_stat_ = 0, d_pcr_ = 0, d_sqwc_ = 0, d_rbsr_ = 0, d_rbor_ = 0, d_stadr_ = 0, d_enable_ = 0x1201;
    Canal can_[10];
    struct Relogio { uint32_t modo = 0, comp = 0xFFFF, hold = 0, base = 0; uint64_t desde = 0; bool passou = false; } rel_[4];
    uint32_t sif_reg_[8] = {}, sif_soft_[32] = {};
    // Um comando do IOP para o EE; os dados que o acompanham só vão para a memória quando ele é entregue.
    struct Pacote { std::array<uint32_t, 28> k{}; uint32_t para = 0; std::vector<uint8_t> dados; void arq(Arq& a) { a.vs(k, para, dados); } };
    std::deque<Pacote> comandos_;
    Ipu ipu_;
    uint32_t ipu_le_[4] = {};                        // o bloco que o EE está lendo do FIFO de saída
    uint32_t gif_ctrl_ = 0, gif_mode_ = 0, m3p_ = 0, fifo_[4] = {};
    uint32_t fim_heap_ = 0, osd_[2] = {};
    uint32_t vsync_flag_[2] = {};
    std::map<uint32_t, uint32_t> outros_;   // registradores sem efeito aqui: o que foi escrito volta
    std::string diario_, nome_elf_;
    uint32_t area_pad_[2] = {}, quadro_pad_ = 0, estado_pad_ = 0;   // área: bit 31 = formato velho
    struct Pad { int quadros = 0; bool analogico = false, pressao = false; } pad_[2];
public:
    // Prompt 4 (D-504): os motores do DualShock 2 de cada porta ([0] o pequeno, 0 ou 1; [1] o grande, 0 a 255), pelo SET_ACTALIGN e
    // o SET_ACTDIR do padman (HLE) ou pelo comando 0x42 do SIO2. Fora do estado salvo: o jogo manda de novo.
    uint8_t motor[2][2] = {};
private:
    uint8_t alinhar_[2][6] = {{0, 1, 0xFF, 0xFF, 0xFF, 0xFF}, {0, 1, 0xFF, 0xFF, 0xFF, 0xFF}};
    void motores(uint32_t porta, const uint8_t* d) {
        for (int i = 0; i < 6; i++) {
            if (alinhar_[porta][i] == 0) motor[porta][0] = d[i] & 1;
            else if (alinhar_[porta][i] == 1) motor[porta][1] = d[i];
        }
    }
    std::string mc_pasta_;
    std::vector<std::array<uint8_t, 64>> mc_lista_;
    bool mc_visto_ = false;
    int iop_versao_ = 1000;                          // da imagem com que o jogo reiniciou o IOP (IOPRP*.IMG)
    uint32_t fio_volta_[2] = {};                     // onde a FILEIO nova põe as respostas
    static constexpr uint32_t kArquivos = 0xF11E;    // Adiado::motivo de uma resposta dela
    void arquivos_novos(Rpc& r);
    void mandar_resposta(const Rpc& v);
    int versao_da_imagem(const std::string& args) const;
    // disco
    struct Adiado { uint64_t t = 0; uint32_t motivo = 0; Rpc r; void arq(Arq& a) { a.vs(t, motivo, r); } };   // motivo 0 = resposta ao EE; outro = aviso ao módulo do IOP
    std::vector<Adiado> adiados_;
    uint64_t cd_livre_ = 0, st_livre_ = 0;
    bool tampa_ = false;            // aberta; fora do estado salvo, que sempre volta com ela fechada
    uint32_t tampa_mudou_ = 0;
    uint32_t cd_pos_ = 0, cd_erro_ = 0, cd_volta_ = 0, st_pos_ = 0, st_tam_ = 0;
    bool st_anda_ = false;
    bool ler_setores(uint32_t lba, uint32_t n, uint8_t* m, uint32_t cabe);
    uint32_t achar_no_disco(const std::string& nome, uint8_t* saida);
    uint32_t fluxo(uint32_t lba, uint32_t n, uint32_t cmd, uint8_t* m, uint32_t cabe);
    void vencer_disco();
    uint32_t pedir_tampa(uint32_t pedido);
    uint32_t situacao_disco() const;
};
}  // namespace rhemu::ps2
