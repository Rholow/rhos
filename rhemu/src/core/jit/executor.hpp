// RH-Emu — executor do tradutor universal (S2): acha ou traduz o bloco do PC, executa (gerador ARM64 ou
// interpretador da IR), liga os blocos entre si e, se pedido, compara com o interpretador de referência.
//
//  * Mapa de memória do console (D-47): páginas com ponteiro = RAM/ROM direta; nulas = chip.
//  * Blocos são guardados pela chave (PC, ponteiro real da página): ao trocar de banco, os blocos da
//    página saem da tabela ativa, mas a tradução fica guardada para quando o banco voltar.
//  * Ligação direta (D-49): cada SaiK/SaiSeK vira um ponto de ligação remendado para o bloco de destino
//    enquanto ele está ativo; ao desativar o destino, o remendo é desfeito.
//  * Comparação (D-50): ver Executor::comparar.
//  * Cache em disco e thread de tradução (S3, D-61 a D-64): o bloco novo roda na hora pela IR sem
//    otimizar; a thread de tradução (3º núcleo, prioridade baixa) otimiza e gera o código, e o
//    resultado vai para o bloco e para o cache do jogo. Na próxima sessão o bloco vem do cache pela
//    chave PC + xxh3 do código original, sem traduzir de novo; os mais usados vêm (e são otimizados)
//    primeiro.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "contexto.hpp"
#include "espera.hpp"
#include "gerador_arm64.hpp"
#include "ir.hpp"
#include "otimizador.hpp"
#include "referencia.hpp"

namespace rhemu::jit {

class MemoriaExec;
class CacheDisco;
struct EntradaCache;
class FilaTraducao;

// Leituras de chip sem efeito (D-246): [ini, fim) depois da máscara do endereço. O valor é o mesmo até o próximo evento do
// console (o fim da fatia), ou, com `pergunta`, por quantos ciclos Mapa::vale disser. O que não está na tabela tem efeito.
struct LeituraFixa {
    uint32_t ini, fim, mascara = 0xFFFFFFFFu;
    bool pergunta = false;
};
constexpr uint32_t kValeAteOFim = 0xFFFFFFFFu;

struct Mapa {
    uint32_t bits_endereco = 16, bits_pagina = 8;
    // S4: espaço dos PCs, quando é maior que o da memória (PS1: PC de 32 bits, memória física de 29);
    // 0 = igual a bits_endereco.
    uint32_t bits_pc = 0;
    bool grande_endian = false;      // S4: 68000
    std::vector<uint8_t*> ler, esc;  // por página: ponteiro do começo da página, ou nulo (chip)
    // S4b: de onde vem o código, quando não é o que a CPU lê como dado (a BIOS do GBA só se deixa ler por ela mesma).
    // Vazio = `ler`. Não muda depois de o executor ser criado.
    std::vector<uint8_t*> codigo;
    const std::vector<uint8_t*>& de_codigo() const { return codigo.empty() ? ler : codigo; }
    void* chip = nullptr;
    uint32_t (*chip_ler)(void* chip, uint32_t endereco) = nullptr;   // 8 bits
    void (*chip_esc)(void* chip, uint32_t endereco, uint32_t valor) = nullptr;
    // S4: acesso alinhado de 16/32 bits num chip, de uma vez (registradores de 32 bits do PS1 e do GBA).
    // Nulo = o acesso vira bytes pelo chip_ler/chip_esc.
    uint32_t (*chip_ler_larg)(void* chip, uint32_t endereco, uint32_t larg) = nullptr;
    void (*chip_esc_larg)(void* chip, uint32_t endereco, uint32_t valor, uint32_t larg) = nullptr;
    // S6: RAM num bloco só ("fastmem"): o endereço que não tem nenhum destes bits cai em ram[endereço & mascara_ram],
    // e o código gerado lê dali sem passar pela tabela. As páginas do mapa continuam valendo para o resto e para as
    // escritas (que precisam saber se há código na página). Zero = desligado.
    uint8_t* ram = nullptr;
    uint32_t fora_da_ram = 0, mascara_ram = 0;
    bool local = false;   // D-416: `ram` é a memória local da IR (aux = 1), com mascara_ram + 1 bytes; nela não há código
    // Laços de espera (D-245): o tradutor procura e o executor pula. As leituras de chip que não têm efeito, declaradas pelo
    // console; de fábrica, nenhuma.
    bool espera = false;
    std::vector<LeituraFixa> fixas;
    uint32_t (*vale)(void* chip, uint32_t endereco) = nullptr;   // por quantos ciclos da CPU o valor ainda é este (0 = não sei)
    uint32_t mascara_end() const { return bits_endereco >= 32 ? 0xFFFFFFFFu : (1u << bits_endereco) - 1; }
    uint32_t mascara_pc() const {
        const uint32_t b = bits_pc ? bits_pc : bits_endereco;
        return b >= 32 ? 0xFFFFFFFFu : (1u << b) - 1;
    }

    void preparar(uint32_t bits_end, uint32_t bits_pag) {
        bits_endereco = bits_end;
        bits_pagina = bits_pag;
        ler.assign(size_t(1) << (bits_end - bits_pag), nullptr);
        esc.assign(ler.size(), nullptr);
    }
    uint32_t paginas() const { return (uint32_t)ler.size(); }
    uint32_t tamanho_pagina() const { return 1u << bits_pagina; }
    // Liga `n` bytes de memória do aparelho a partir do endereço do console `ini` (múltiplos de página).
    void ligar(uint32_t ini, uint32_t n, uint8_t* mem, bool leitura, bool escrita) {
        for (uint32_t o = 0; o < n; o += tamanho_pagina()) {
            const uint32_t p = (ini + o) >> bits_pagina;
            ler[p] = leitura ? mem + o : nullptr;
            esc[p] = escrita ? mem + o : nullptr;
        }
    }
};

// Tradutor de entrada de uma CPU (6502 hoje).
class Tradutor {
public:
    virtual ~Tradutor() = default;
    virtual const char* nome() const = 0;
    // Traduz o bloco em `pc` lendo o código pelo mapa (só páginas com ponteiro). Preenche pc, bytes,
    // instrucoes, trechos e insts (sem otimizar). false = nem a primeira instrução dá para traduzir.
    virtual bool traduzir(uint32_t pc, const Mapa& mapa, Bloco& b) = 0;
    virtual void instalar_ajudas(Contexto&) {}
    // S4: os bits de baixo do PC que são sempre zero (MIPS 2, 68000 1; ARM/Thumb 0, porque o Thumb vai
    // como PC|1). O despacho em dois níveis usa as folhas menores.
    virtual uint32_t desloc_pc() const { return 0; }
    // S5: a CPU usa as contas de ponto flutuante da IR: a fatia roda no modo de Contexto::fp_modo.
    virtual bool usa_fp() const { return false; }
    // Muda quando a IR que o tradutor gera muda (o cache de versão diferente é descartado).
    virtual uint32_t versao() const { return 1; }
};

struct ConfigGerador;
// A configuração do gerador para esta CPU; o executor e o Pré-converter têm de usar a mesma (o código vai para o disco).
ConfigGerador config_do_gerador(const Tradutor& t, const Mapa& m, bool despacho_rapido);

// S4: tabela por PC em dois níveis (folhas de 64 KB de endereços, criadas quando usadas). Serve para o
// bloco ativo e para o despacho rápido do código gerado (Contexto::despacho).
template <class T>
class TabelaPC {
public:
    void preparar(uint32_t mascara_pc, uint32_t desloc) {
        desloc_ = desloc;
        topo_.assign(size_t(mascara_pc >> 16) + 1, nullptr);
        folhas_.clear();
        usados_.clear();
    }
    T get(uint32_t pc) const {
        const T* f = topo_[pc >> 16];
        return f ? f[(pc & 0xFFFF) >> desloc_] : T{};
    }
    T& operator[](uint32_t pc) {
        T*& f = topo_[pc >> 16];
        if (!f) {
            folhas_.push_back(std::make_unique<T[]>(size_t(0x10000) >> desloc_));
            f = folhas_.back().get();
            usados_.push_back(pc >> 16);
        }
        return f[(pc & 0xFFFF) >> desloc_];
    }
    void limpar() {  // solta as folhas (o topo fica no mesmo lugar: o código gerado guarda o ponteiro)
        for (uint32_t i : usados_) topo_[i] = nullptr;
        usados_.clear();
        folhas_.clear();
    }
    T* const* topo() const { return topo_.data(); }

private:
    uint32_t desloc_ = 0;
    std::vector<T*> topo_;
    std::vector<uint32_t> usados_;
    std::vector<std::unique_ptr<T[]>> folhas_;
};

enum class Motor : uint8_t {
    Gerador,          // código ARM64 (só em aparelho ARM64)
    InterpretadorIR,  // a mesma IR, interpretada (PC x86-64 até a P2)
    Referencia,       // só o interpretador de referência, sem tradutor
};
const char* nome_motor(Motor m);
Motor motor_padrao();

struct OpcoesExecutor {
    Motor motor = motor_padrao();
    bool ligar_blocos = true;     // ligação direta entre blocos (só no Gerador)
    bool despacho_rapido = true;  // saída calculada procura o bloco direto no código gerado
    bool otimizar = true;
    size_t memoria = 16u << 20;   // memória executável
    // S3
    CacheDisco* cache = nullptr;  // cache em disco do jogo (o dono é o console); nulo = sem cache
    bool segundo_plano = false;   // otimizador e gerador na thread de tradução
    int nucleo_thread = 2;        // 3º núcleo
    bool laco_espera = true;      // pula os laços de espera (D-245), se o console ligou em Mapa::espera
    bool fila_pausada = false;    // testes: a thread só começa em liberar_fila()
};

struct EstatisticaExecutor {
    uint64_t entradas = 0;          // vezes que o executor entrou no código traduzido
    uint64_t passos_referencia = 0; // instruções pelo interpretador (motor Referencia ou reserva)
    uint32_t traduzidos = 0, reativados = 0, invalidados = 0, desativados = 0, limpezas = 0;
    uint32_t ligacoes = 0;          // remendos feitos
    uint64_t bytes_codigo = 0;
    uint64_t janelas = 0, instrucoes_comparadas = 0;
    // S3
    uint32_t do_cache = 0;          // blocos que vieram do cache em disco (sem traduzir)
    uint32_t precarregados = 0;     // desses, os instalados ao abrir o jogo (antes da 1ª tela)
    uint32_t pedidos_fila = 0;      // trabalhos mandados para a thread de tradução
    uint32_t prontos_fila = 0;      // resultados recebidos
    uint32_t trocados = 0;          // blocos que estavam rodando no nível rápido e ganharam o otimizado
    uint32_t erros_fila = 0;
    uint32_t codigo_reusado = 0;    // blocos que usaram código já na memória executável
    uint32_t codigo_antecipado = 0; // código de bancos não mapeados colocado ao abrir o jogo
    double us_fila = 0;             // tempo de trabalho da thread
    uint32_t lacos_espera = 0;      // blocos que são um laço de espera (PCs diferentes)
    std::vector<uint32_t> ordem_fila;  // PCs na ordem em que a thread terminou (os 256 primeiros)
};

class Executor {
public:
    Executor(Tradutor& t, Referencia& ref, Contexto& ctx, Mapa& mapa, OpcoesExecutor o = {});
    ~Executor();
    Executor(const Executor&) = delete;
    Executor& operator=(const Executor&) = delete;

    // Roda a partir de ctx.pc até ctx.ciclos passar de `ate` (pelo menos uma instrução).
    void rodar(uint32_t ate);
    // O console trocou ponteiros do mapa (banco): chame depois de mudar mapa.ler/esc.
    void mapa_mudou(uint32_t pagina, uint32_t n);
    // O mesmo quando só mapa.codigo mudou nesta página (o PC pode ter bits de modo que o endereço não tem).
    void codigo_mudou(uint32_t pagina) { paginas_mudadas_.push_back(pagina), pedir_parada(); }
    // D-403: tranca páginas de memória direta sem mudar o mapa: enquanto a segunda thread de vídeo ou a placa escrevem nelas, o
    // primeiro acesso da CPU chama `abrir`, que espera o desenho e chama destrancar(). Chamado fora do código traduzido.
    struct Paginas { uint32_t ini, n; };
    void trancar(std::span<const Paginas> quais, void (*abrir)(void*), void* dono);
    void destrancar();
    uint32_t tranca_tocada() const { return tranca_end_; }   // o endereço do acesso que chamou `abrir`
    bool tranca_escrita() const { return tranca_escrevendo_; }   // e se ele era uma escrita
    // D-480: a CPU lê o que houver nas páginas trancadas; a escrita continua chamando `abrir`.
    void soltar_leitura();
    // Para a CPU no próximo ponto de ligação (o bloco atual termina).
    void pedir_parada();
    // S4: termina o rodar() atual no fim do bloco (WAI/STP do 65816, HALT do SM83): o console decide o resto.
    void sair() {
        pedir_parada();
        sair_pedido_ = true;
    }
    void esquecer_tudo();
    // S4: memória escrita por fora da CPU (DMA, porta da WRAM do SNES). `base` é o começo de um bloco de memória
    // ligado ao mapa em páginas inteiras e `off` o byte escrito; o bloco com código ali é descartado depois.
    void escrita_externa(const uint8_t* base, uint32_t off) {
        if (codigo_na_pagina_.empty()) return;
        const uint32_t pm = mapa_.tamanho_pagina() - 1;
        const uint8_t* real = base + (off & ~pm);
        if (!sujas_real_.empty() && sujas_real_.back() == real && sujas_.back() == kPaginaToda) return;
        if (!codigo_na_pagina_.count(real)) return;
        sujas_real_.push_back(real);  // a página inteira (uma DMA escreve muitos bytes)
        sujas_.push_back(kPaginaToda);
        ctx_.regs[kRegCodigoEscrito] = 1;
        pedir_parada();
    }

    // O mesmo, gravando também a memória: para o que um registrador do console escreve no meio da fatia (DMA na hora, BIOS
    // livre). O modo de comparação desfaz e refaz essas escritas junto com o acesso que as causou.
    void escrever_fora(uint8_t* base, uint32_t off, const void* d, uint32_t n) {
        if (gravando_) {
            const auto* x = static_cast<const uint8_t*>(d);
            externas_.push_back({registro_.size(), base + off, {base + off, base + off + n}, {x, x + n}});
        }
        std::memcpy(base + off, d, n);
        escrita_externa(base, off);
    }

    // S5: dois processadores na mesma memória (os SH-2 do Saturn), cada um com o seu executor e o seu mapa. A escrita de
    // um numa página com código do outro vai pelo caminho lento e derruba os blocos do outro.
    void juntar(Executor& outro);

    // S3. Instala os blocos do cache que valem para a memória de agora (os mais usados primeiro) e
    // manda para a thread os que ainda estão no nível rápido. Chamado ao abrir o jogo e ao reiniciar.
    void precarregar();
    // Passa para o cache o uso de cada bloco e os blocos que ainda esperam a thread (nível rápido).
    void exportar_para_cache();
    // Recebe o que a thread terminou (o rodar() já chama).
    void receber();
    bool esperar_fila(double segundos);  // testes e fim de jogo
    void liberar_fila();
    size_t pendentes_fila() const;

    // Modo de comparação: cada chamada de rodar() é uma fatia; o tradutor roda, depois o
    // interpretador de referência repete a fatia com as leituras de chip gravadas e confere tudo.
    // Na primeira diferença o executor para (diferenca() = true) e monta o relatório.
    void comparar(bool ligado);
    bool comparando() const { return comparar_; }
    bool repetindo() const { return repetindo_; }   // o interpretador está refazendo a fatia: os ganchos não mudam o console de novo
    bool diferenca() const { return !relatorio_.empty(); }
    const std::string& relatorio() const { return relatorio_; }

    Motor motor() const { return o_.motor; }
    const EstatisticaExecutor& estatistica() const { return est_; }
    bool laco_espera() const { return ctx_.espera_liga; }   // os laços de espera estão sendo pulados
    Barramento& barramento();  // memória de verdade (mapa + chips), p/ interrupções e reserva
    std::string descrever() const;
    // Medição (D-250): instruções ARM64 que o gerador faria para os blocos desta sessão, por operação da IR e pesadas pelas
    // vezes que cada bloco rodou. Só no interpretador da IR (o PC), que guarda a IR.
    std::string relatorio_arm64() const;

    // Usados pelo código gerado e pelo interpretador da IR (caminho lento).
    uint32_t ler_lento(uint32_t endereco, uint32_t larg);
    void esc_lento(uint32_t endereco, uint32_t valor, uint32_t larg);
    void vler_lento(uint32_t endereco, uint32_t larg);  // S6: 64 ou 128 bits, por Contexto::vet
    void vesc_lento(uint32_t endereco, uint32_t larg);

private:
    struct Site { uint32_t alvo; uint32_t deslocamento; };
    struct BlocoX {
        uint32_t pc = 0;
        std::vector<Trecho> trechos;
        Bloco ir;                     // guardado no interpretador da IR (e para depuração)
        uint8_t* codigo = nullptr;    // endereço executável (Gerador)
        std::vector<Site> sites;      // pontos de ligação deste bloco
        bool ativo = false, morto = false;
        uint64_t hash = 0;            // xxh3 do código original (chave do cache; 0 = sem cache)
        uint8_t nivel = 1;            // 0 = rápido (IR sem otimizar, esperando a thread)
        uint32_t usos = 0;            // entradas nesta sessão
    };
    struct RefSite { BlocoX* origem; uint32_t indice; };
    struct Acesso {   // registro do modo de comparação
        bool escrita;
        uint8_t larg;              // 8, ou 16/32 num acesso largo a chip (Mapa::chip_ler_larg)
        uint32_t endereco, valor;
        uint8_t* ram;              // escrita direta: onde (para desfazer)
        uint8_t antigo;
        uint32_t ciclos_extra;     // o chip mudou ctx.ciclos (DMA)
        int32_t foto;              // nº de mudanças do mapa já feitas depois do acesso (-1 = não mudou)
        // Escrita pelo chip numa página que se lê direto (VRAM do GBA): os 4 bytes de antes e de depois.
        uint8_t* lida = nullptr;
        uint8_t antes[4] = {}, depois[4] = {};
        uint32_t marca = 0;        // o que o console pôs em kRegCodigoEscrito (falta de página da MMU do SH-4)
    };
    struct Externa { size_t acesso; uint8_t* onde; std::vector<uint8_t> antes, depois; };   // escrever_fora() numa fatia comparada
    std::vector<Externa> externas_;
    void anotar_lida(uint8_t* p, const uint8_t* antes) {
        if (!p) return;
        Acesso& a = registro_.back();
        a.lida = p;
        for (int k = 0; k < 4; k++) a.antes[k] = antes[k], a.depois[k] = p[k];
    }
    uint8_t* palavra_lida(uint32_t end) const {
        uint8_t* p = mapa_.ler[end >> mapa_.bits_pagina];
        return p ? p + (end & (mapa_.tamanho_pagina() - 1) & ~3u) : nullptr;
    }

    BlocoX* achar(uint32_t pc);
    bool valido(const BlocoX& b) const;
    BlocoX* traduzir(uint32_t pc);
    BlocoX* do_cache(uint32_t pc);
    BlocoX* instalar(const EntradaCache& e);
    BlocoX* registrar(std::unique_ptr<BlocoX> bx);
    uint8_t* colocar(const std::vector<uint8_t>& codigo);
    uint8_t* codigo_para(BlocoX* b, const std::vector<uint8_t>& codigo, const std::vector<SiteGerado>& sites);
    void dar_codigo(BlocoX* b, uint8_t* codigo, const std::vector<SiteGerado>& sites);
    void enfileirar(BlocoX* b, uint32_t prioridade);
    void contabilizar(BlocoX* b);
    bool usar_cache() const;
    bool gerador() const;
    void ativar(BlocoX* b);
    void desativar(BlocoX* b);
    void destruir(BlocoX* b);
    void remendar(BlocoX* origem, uint32_t indice, BlocoX* destino);
    void marcar_codigo(const BlocoX* b, int delta);
    void recalcular_escrita(uint32_t pagina);
    void processar_pendencias();
    void rodar_normal(uint32_t ate);
    void rodar_comparando(uint32_t ate);
    void entrar(BlocoX* b);
    uint32_t ler8(uint32_t end);
    void esc8(uint32_t end, uint32_t v);
    uint32_t ler_chip_larg(uint32_t end, uint32_t larg);
    void leitura_na_espera(uint32_t end, uint32_t larg);
    uint32_t com_efeito_[2] = {0, 0};   // última leitura (endereço, largura) fora da tabela Mapa::fixas
    void ligar_espera() { ctx_.espera_liga = o_.laco_espera && mapa_.espera && !comparar_; }
    void esc_chip_larg(uint32_t end, uint32_t v, uint32_t larg);
    ConfigGerador config_gerador() const;
    void montar_relatorio(const std::string& motivo, const Contexto& antes, const Contexto& depois,
                          const Contexto& ref, const std::vector<std::string>& rastro);

    Tradutor& t_;
    Referencia& ref_;
    Contexto& ctx_;
    Mapa& mapa_;
    OpcoesExecutor o_;
    std::unique_ptr<MemoriaExec> mem_;
    uint8_t* trampolim_ = nullptr;    // entrar(ctx, código)
    std::vector<uint8_t> rascunho_codigo_;
    std::vector<uint32_t> rascunho_valores_;

    std::vector<std::unique_ptr<BlocoX>> blocos_;
    std::unordered_map<uint64_t, BlocoX*> por_chave_;   // (pc, ponteiro real da 1ª página)
    TabelaPC<BlocoX*> ativo_;                           // por PC
    TabelaPC<void*> despacho_;                          // por PC: código ativo (despacho rápido)
    uint32_t mascara_pc_ = 0xFFFF;
    std::vector<std::vector<BlocoX*>> ativos_na_pagina_;
    std::unordered_map<uint32_t, std::vector<RefSite>> sites_por_alvo_;
    std::unordered_map<const uint8_t*, uint32_t> codigo_na_pagina_;  // página real -> nº de blocos
    std::unordered_map<const uint8_t*, std::vector<BlocoX*>> blocos_da_pagina_;
    std::vector<uint8_t*> esc_rapida_, esc_nula_;
    std::vector<uint8_t*> ler_rapida_;            // só com tranca (D-403): a tabela de leitura do código traduzido
    std::vector<Paginas> tranca_;                 // páginas trancadas agora
    void (*tranca_abrir_)(void*) = nullptr;
    void* tranca_dono_ = nullptr;
    uint32_t tranca_end_ = 0;
    bool tranca_escrevendo_ = false, tranca_so_escrita_ = false;
    bool trancada(uint32_t pagina) const {
        for (const Paginas& t : tranca_) if (pagina - t.ini < t.n) return true;
        return false;
    }
    std::vector<uint8_t*> ler_conhecido_, esc_conhecido_;
    // S4: páginas do mapa por ponteiro de escrita (os espelhos da mesma RAM), para não varrer o mapa inteiro
    // (o PS1 e o GBA têm dezenas de milhares de páginas).
    std::unordered_map<const uint8_t*, std::vector<uint32_t>> esc_por_real_;
    static constexpr uint32_t kPaginasIndiceTardio = 1024;
    bool indice_sujo_ = false;  // esc_por_real_ desatualizado (só em mapa de até kPaginasIndiceTardio páginas)
    void indexar_escrita(uint32_t pagina);
    void recalcular_real(const uint8_t* real);
    Executor* par_ = nullptr;
    std::vector<uint32_t> paginas_mudadas_;
    std::vector<uint32_t> sujas_;   // endereços (reais) de código escrito
    static constexpr uint32_t kPaginaToda = 0xFFFFFFFFu;
    std::vector<const uint8_t*> sujas_real_;
    bool parar_pedido_ = false;
    bool sair_pedido_ = false;
    uint32_t versao_mapa_ = 0;

    // comparação
    bool comparar_ = false, gravando_ = false, repetindo_ = false;
    std::vector<Acesso> registro_;
    // Páginas de leitura que mudaram durante a fatia (S4: copiar o mapa inteiro a cada fatia custava 8 MB no PS1).
    struct MudancaMapa { uint32_t pagina; uint8_t* antigo; uint8_t* novo; };
    std::vector<MudancaMapa> mudancas_;
    std::string relatorio_;
    std::unique_ptr<Barramento> bus_real_;

    // S3
    std::unique_ptr<FilaTraducao> fila_;
    std::unordered_map<uint64_t, std::vector<BlocoX*>> esperando_;  // chave (pc, hash) -> blocos no nível rápido
    std::unordered_map<uint64_t, uint32_t> pedidos_;                 // chave -> trabalhos na fila
    uint32_t geracao_ = 0;                                           // muda em esquecer_tudo
    // Código já na memória executável, pela chave de conteúdo: o bloco que volta (código reescrito com os
    // mesmos bytes, banco que volta) e os blocos dos bancos ainda não mapeados (colocados ao abrir o
    // jogo) usam o mesmo código, sem copiar de novo. `dono` nulo = ninguém usa ainda.
    struct Pronto { uint8_t* codigo; uint32_t nsites; BlocoX* dono; };
    std::unordered_map<uint64_t, Pronto> pronto_;
    std::unordered_set<uint32_t> lacos_;   // PCs dos laços de espera achados

    EstatisticaExecutor est_;
};

}  // namespace rhemu::jit
