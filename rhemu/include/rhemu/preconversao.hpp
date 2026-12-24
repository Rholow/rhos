// RH-Emu — Pré-converter e Otimizar jogos (S3b, D-66 a D-69), em todos os consoles que rodam (S7, D-114).
//
//   * Pré-converter: lê o jogo (leitor de formatos), acha os pontos de entrada, percorre o código a partir
//     deles (descoberta estática) e traduz cada bloco alcançado para o cache do jogo, o mesmo da S3.
//   * Otimizar: abre o cache do jogo e termina, com calma, os blocos que ficaram no nível rápido (a sessão
//     acabou antes da thread de tradução) e os que ainda não têm o código ARM64 pronto.
//
// Os dois trabalham em fatias (passo) para a tela seguir viva e para poder pausar: suspender() grava o que
// já foi feito e solta o cache; o passo seguinte reabre do disco e continua. Um jogo aberto no meio usa o
// mesmo arquivo sem conflito, porque o trabalho fica suspenso enquanto o jogo roda (o app cuida disso).
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace rhemu {

enum class TipoTrabalho : uint8_t { PreConverter, Otimizar };

struct EstadoTrabalho {
    enum Fase : uint8_t { Esperando, Percorrendo, Traduzindo, Pronto, NadaAFazer, SemTradutor, Erro };
    Fase fase = Esperando;
    size_t feitos = 0, total = 0;  // blocos (total = 0 enquanto percorre)
    std::string texto;             // uma linha para a tela
    bool terminou() const { return fase >= Pronto; }
    double fracao() const { return fase == Pronto || fase == NadaAFazer ? 1.0 : total ? double(feitos) / double(total) : 0.0; }
};

class TrabalhoJogo {
public:
    virtual ~TrabalhoJogo() = default;
    // Trabalha até `max_ms`. true = terminou (pronto, nada a fazer, sem tradutor ou erro).
    virtual bool passo(double max_ms) = 0;
    // Pausa: grava o que já foi feito e solta o arquivo do cache.
    virtual void suspender() = 0;
    virtual EstadoTrabalho estado() const = 0;
    // Linha para o log quando termina (números da descoberta, do cache...).
    virtual std::string relatorio() const = 0;
    virtual TipoTrabalho tipo() const = 0;
};

// `pasta_cache` = <raiz>/cache; `limite` = cache_mb em bytes.
std::unique_ptr<TrabalhoJogo> criar_trabalho(TipoTrabalho tipo, const std::string& jogo, const std::string& pasta_cache,
                                             uint64_t limite);

// Chamada no começo da thread de fundo do app: 3º núcleo, prioridade baixa (como a thread de tradução).
// Devolve o texto para o log.
std::string preparar_thread_de_fundo();

// O que a biblioteca mostra de cada jogo sem abrir o cache inteiro.
struct SituacaoCache {
    std::string sistema;          // do leitor ("nes", "ps1"...); vazio = não deu para ler
    std::string arquivo;          // o .rhc do jogo ("" = este sistema ainda não tem cache)
    bool existe = false;
    uint64_t bytes = 0;
    bool preconvertido = false;   // a pré-conversão terminou com a versão atual do tradutor
    size_t blocos_pre = 0;        // blocos alcançados pela pré-conversão
    bool tem_tradutor = false;
    std::string texto;            // "pré-convertido, 1.234 blocos, 2,1 MB" / por que este console não tem pré-conversão
    std::string nota;             // S7: o que neste console continua sendo traduzido durante o jogo
};
SituacaoCache situacao_cache(const std::string& jogo, const std::string& pasta_cache);

}  // namespace rhemu
