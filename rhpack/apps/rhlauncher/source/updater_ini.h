// RH Updater — componentes (updater.ini) e versões instaladas (versoes.ini).
#pragma once
#include <stdbool.h>
#include <stddef.h>

#define UPD_MAX_COMP    32
#define UPD_MAX_LISTA   24

typedef enum { VERSAO_ULTIMA = 0, VERSAO_APROVADA } VersaoModo;

typedef struct {
    char nome[64];
    char repo[96];                       // dono/nome no GitHub (rh=1: vem do fonte-rh.ini)
    char arquivos[4][96];                // padrões dos arquivos da release
    int  n_arquivos;
    char destino[128];                   // pasta no microSD, sem "/" no começo ("" = raiz)
    char somente[4][128];                // só estes arquivos do zip (vazio = todos)
    int  n_somente;
    char excluir[UPD_MAX_LISTA][128];    // arquivos do zip que não são copiados
    int  n_excluir;
    char ren_de[4][96], ren_para[4][160];
    int  n_renomear;
    char extra_rh[96];                   // arquivo da release do RH que vem junto (ex.: hoc.kip)
    char extra_rh_destino[2][160];       // onde ele é gravado (ex.: o uso e a cópia de recuperação)
    int  n_extra_destinos;
    char grupo[32];                      // componentes do mesmo grupo são atualizados juntos
    VersaoModo modo;
    bool reiniciar;                      // reinicia no RH Boot depois
    bool firmware;                       // confere o firmware nas notas (Atmosphère)
    bool rh;                             // componente do RH (pode gravar o RH Boot e o hbmenu.nro)
    bool launcher;                       // é o próprio RH Launcher (abre de novo no fim)
    char recusa[160];                    // não vazio: item recusado, com o motivo
} Componente;

typedef struct {
    Componente c[UPD_MAX_COMP];
    int  n;
    char preservar[UPD_MAX_LISTA][128];  // arquivos de configuração que nunca são trocados
    int  n_preservar;
    char fonte[96];                      // fonte-rh.ini: repositório das partes do RH ("" = só pelo zip)
    char fonte_erro[160];                // fonte-rh.ini com endereço inválido: o motivo
    char aprovados_arquivo[96];          // arquivo da release do RH com as versões aprovadas
    bool embutido;                       // veio da cópia dentro do .nro (faltou o arquivo)
} UpdaterIni;

// Lê o texto de um updater.ini. Itens perigosos ficam com recusa preenchida.
void updini_ler_texto(UpdaterIni *u, const char *texto);
// Lê sdmc:/switch/rh-launcher/updater.ini; sem ele, usa a cópia embutida (e grava no microSD).
void updini_carregar(UpdaterIni *u);
// "dono/nome" (ou o link do GitHub colado) -> "dono/nome". false = inválido.
bool updini_repo(const char *txt, char *out, size_t tam);
const Componente *updini_achar(const UpdaterIni *u, const char *nome);

// ------------------------------------------------------------------ versoes.ini

typedef struct {
    char nome[UPD_MAX_COMP * 2][64];
    char tag[UPD_MAX_COMP * 2][48];
    int  n;
    bool preparado;                      // Parte B: Atmosphère e RH Boot prontos para a NAND original
} Versoes;

void versoes_carregar(Versoes *v);
bool versoes_salvar(const Versoes *v);
const char *versoes_de(const Versoes *v, const char *nome);   // "" se não sabe
void versoes_por(Versoes *v, const char *nome, const char *tag);
