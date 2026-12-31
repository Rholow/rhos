// RH-Emu — cache em disco do tradutor universal (S3, D-61 a D-64).
//
// Um arquivo por jogo e por CPU: <raiz>/cache/<serial do jogo>/<cpu>.rhc (no Switch,
// sdmc:/switch/rhemu/cache/nes-0123456789abcdef/2a03.rhc). Cada bloco traduzido fica guardado com:
//   * a chave: PC + xxh3 dos bytes do código original (com as páginas e as faixas de onde vieram);
//   * a IR (otimizada, ou ainda sem otimizar se a sessão acabou antes da thread terminar);
//   * o código ARM64 pronto e os pontos de ligação (só quando gerado para ARM64);
//   * o uso: quantas vezes o bloco foi usado (com meia-vida por sessão) e a última sessão.
// O cabeçalho guarda a versão do formato, da IR, do tradutor de entrada e do gerador, e a configuração
// do gerador. Qualquer diferença descarta o arquivo inteiro (o cache de versão diferente não serve).
// O arquivo termina com o xxh3 de tudo: se não bater (cartão cortado no meio), também é descartado.
//
// Limite: ao salvar, se passar de `limite` bytes, os blocos velhos saem primeiro (última sessão mais
// antiga; empate: menos usados). O cache é pessoal: nunca vai para a nuvem, o GitHub nem o pacote.
// Só a thread do console mexe no cache (a thread de tradução trabalha em cópias).
#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "gerador_arm64.hpp"
#include "ir.hpp"

namespace rhemu::jit {

// Muda quando o formato do arquivo muda.
constexpr uint32_t kFormatoCache = 1;
// Muda quando o código que o gerador ARM64 produz muda (o cache guarda o código pronto).
constexpr uint32_t kVersaoGeradorArm64 = 5;  // 5: RSP do N64 (memória local e vetores novos, D-416); 4: laços de espera e código mais curto (D-245, D-249); 3: S5 (contexto maior, ponto flutuante); 2: S4 (despacho em dois níveis, Ler/Esc de 16/32 bits direto)

struct Assinatura {
    uint32_t formato = kFormatoCache;
    uint32_t ir = kVersaoIR;
    uint32_t tradutor = 0;   // versão do tradutor de entrada (Tradutor::versao())
    uint32_t gerador = kVersaoGeradorArm64;
    uint32_t bits_pagina = 8, mascara_end = 0xFFFF, despacho_rapido = 1;
    bool operator==(const Assinatura&) const = default;
};

struct EntradaCache {
    uint32_t pc = 0;
    uint64_t hash = 0;              // xxh3 do código original (hash_codigo)
    uint8_t nivel = 0;              // 0 = rápido (IR sem otimizar), 1 = otimizado
    uint32_t usos = 0;              // usos acumulados (meia-vida por sessão)
    uint32_t sessao = 0;            // última sessão em que o bloco foi usado
    uint32_t usos_sessao = 0;       // usos nesta sessão (não vai para o disco: entra em `usos` ao salvar)
    Bloco ir;                       // trechos com real = nulo
    std::vector<uint8_t> codigo;    // ARM64 (vazio = sem código pronto)
    std::vector<SiteGerado> sites;
    size_t bytes_no_disco() const;
};

struct EstatisticaCache {
    uint32_t lidos = 0;             // blocos lidos do arquivo ao abrir
    uint32_t achados = 0;           // procuras que acharam
    uint32_t guardados = 0;         // blocos novos ou melhorados nesta sessão
    uint32_t descartados_limite = 0;
    double ms_abrir = 0, ms_salvar = 0;
    uint64_t bytes_arquivo = 0;
};

class CacheDisco {
public:
    CacheDisco(std::string arquivo, const Assinatura& assinatura, uint64_t limite_bytes);

    // Lê o arquivo inteiro (o jogo chama antes da primeira tela). Arquivo ausente = cache vazio.
    // Versão diferente ou arquivo corrompido = cache vazio, e `aviso` diz por quê. Começa uma sessão nova
    // (`nova_sessao` = false: Pré-converter e Otimizar, que não são sessões de jogo; S3b).
    void abrir(std::string& aviso, bool nova_sessao = true);
    // Aplica o limite e grava (troca atômica). false = erro de gravação (o jogo segue).
    bool salvar(std::string& erro);

    // Bloco com este PC e este hash, ou nulo.
    const EntradaCache* procurar(uint32_t pc, uint64_t hash) const;
    // Todos os blocos com este PC (bancos diferentes, código que mudou...).
    const std::vector<EntradaCache>* candidatos(uint32_t pc) const;
    // Guarda ou melhora um bloco (nunca troca um otimizado por um rápido). Mantém os usos já contados.
    void guardar(EntradaCache e);
    // Soma usos desta sessão a um bloco já guardado.
    void usar(uint32_t pc, uint64_t hash, uint32_t usos);
    // Blocos do mais usado para o menos usado (usos acumulados + desta sessão).
    std::vector<const EntradaCache*> por_uso() const;

    uint32_t sessao() const { return sessao_; }
    size_t blocos() const;
    size_t blocos_otimizados() const;
    uint64_t bytes() const;
    uint64_t limite() const { return limite_; }
    const std::string& arquivo() const { return arquivo_; }
    const EstatisticaCache& estatistica() const { return est_; }
    bool mudou() const { return sujo_; }
    std::string descrever() const;

    // Serializa / lê (expostos para os testes).
    std::vector<uint8_t> serializar(std::vector<const EntradaCache*>& escolhidos) const;
    bool desserializar(const std::vector<uint8_t>& dados, std::string& aviso);

private:
    std::string arquivo_;
    Assinatura assinatura_;
    uint64_t limite_;
    uint32_t sessao_ = 0;
    bool sujo_ = false;
    std::unordered_map<uint32_t, std::vector<EntradaCache>> por_pc_;
    EstatisticaCache est_;
};

// xxh3 do código original de um bloco: para cada trecho, a página, a faixa [ini, fim) e os bytes,
// lidos da memória atual pelo mapa (`ler_pag`). Devolve 0 se alguma página não for memória direta.
uint64_t hash_codigo(const std::vector<Trecho>& trechos, const std::vector<uint8_t*>& ler_pag);

// Nome da pasta do jogo dentro de cache/: o serial, quando o console tem um (PS1, PS2...); nos cartuchos
// sem serial, "<sistema>-<xxh3 da ROM em 16 dígitos>". Só letras, números, '-' e '_'.
std::string pasta_do_jogo(const std::string& sistema, const std::string& serial, const void* rom, size_t n);

}  // namespace rhemu::jit
