// RH Updater — aba do RH Launcher que atualiza os componentes do pack e o firmware da emuNAND.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "updater_ini.h"

typedef enum {
    LIN_ESPERA = 0,     // ainda não procurou
    LIN_PROCURANDO,
    LIN_EM_DIA,
    LIN_NOVA,           // tem versão nova: botão Atualizar
    LIN_AVISO_FW,       // tem versão nova, mas não deu para confirmar o firmware (não vai sozinha)
    LIN_TRAVADO,        // a combinação de versões não pode ser trocada agora (o motivo vai na nota)
    LIN_RECUSADO,       // item do updater.ini recusado (chaves, firmware, sigpatches, jogos)
    LIN_ERRO,
    LIN_MAIS_NOVA,      // instalada é mais nova que a disponível
    LIN_INSTALADO,      // atualizado agora
    LIN_PELO_ZIP,       // parte do RH Pack que o console não enxerga: vem pelo zip da release
} LinEstado;

typedef enum {
    FWE_NADA = 0,       // procure atualizações primeiro
    FWE_SEM_EMUNAND,
    FWE_SEM_LEITURA,    // falta o sysnand_fw.txt
    FWE_IGUAL,          // emuNAND = NAND original: pode preparar para atualizar a NAND original
    FWE_ESPERAR,        // NAND original mais nova e ainda sem Atmosphère/RH Boot para ela
    FWE_PREPARAR,       // NAND original mais nova: atualizar Atmosphère/RH Boot primeiro
    FWE_COPIAR,         // NAND original mais nova e tudo pronto: "Atualizar firmware"
    FWE_INSTALAR,       // firmware copiado pelo RH Boot esperando a instalação
    FWE_EMU_MAIS_NOVA,
    FWE_ERRO,
} FwEstado;

typedef enum {
    DLG_NENHUM = 0,
    DLG_PROGRESSO,      // trabalhando (B cancela o download)
    DLG_CARREGADOR,     // bateria baixa: espera o carregador
    DLG_PERGUNTA,       // botões ok/não
    DLG_AVISO,          // só OK
    DLG_REINICIAR,      // contagem para reiniciar no RH Boot
    DLG_FW_INSTALAR,    // tela de instalação do firmware
} DlgTipo;

typedef struct {
    LinEstado estado;
    char      nome[64];
    char      instalada[48];
    char      nova[48];
    char      nota[200];
    char      motivo[600];              // texto completo da janela do A (Travado e Pelo zip)
    bool      reiniciar;
} UpdLinha;

// Cópia do estado para desenhar (tirada com o lock).
typedef struct {
    int       n;                        // componentes
    UpdLinha  lin[UPD_MAX_COMP];
    int       sel;                      // 0 = Atualizar tudo, 1 = firmware, 2.. = componentes
    int       topo;
    bool      procurou, ocupado;
    int       n_novas, n_erros;
    char      fw_emu[16];               // firmware da emuNAND (em uso)
    char      resumo[200];              // linha de cima da lista
    FwEstado  fw;
    char      fw_titulo[160];
    char      fw_nota[300];
    // janela
    DlgTipo   dlg;
    char      dlg_titulo[120];
    char      dlg_texto[700];
    char      dlg_ok[48];
    char      dlg_nao[48];
    int       dlg_sel;                  // 0 = ok, 1 = não
    char      passo[200];
    uint64_t  feito, total;
    bool      pode_cancelar;
    int       conta;                    // segundos para reiniciar
    int       bateria;
    bool      carregando;
} UpdVista;

#define UPD_LINHAS 6   // linhas visíveis

typedef struct {
    bool a, b, x, y, cima, baixo, esq, dir;
} UpdTeclas;

typedef enum { UPD_NADA = 0, UPD_REABRIR_LAUNCHER } UpdAcao;

// Carrega updater.ini e versoes.ini, termina arquivos pendentes e confere o firmware copiado.
// Devolve true se há firmware copiado esperando (o launcher abre a aba e a tela de instalação).
bool updater_iniciar(bool modo_applet);
void updater_fechar(void);
void updater_entrou_na_aba(void);      // a 1ª vez procura sozinho
UpdAcao updater_entrada(const UpdTeclas *t);
void updater_vista(UpdVista *v);
bool updater_prende_tela(void);        // trabalhando ou com janela aberta: L/R e + não valem
bool updater_pegar_aviso(char *txt, int tam, bool *erro);

// Para os testes no PC: espera a thread terminar o trabalho atual.
void updater_esperar(void);
