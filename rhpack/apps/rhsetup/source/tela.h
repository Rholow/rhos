// RH Setup — tela (SDL2 + fonte do sistema, como o RH Launcher; reserva em texto).
#pragma once
#include <stdbool.h>

#define TELA_LINHAS 5   // itens visíveis de uma vez na lista

typedef enum { ET_NENHUMA = 0, ET_AZUL, ET_VERDE, ET_AMARELA } CorEtiqueta;

typedef struct {
    char        texto[300];
    char        sub[200];       // segunda linha, menor (ID do app, MHz do perfil...)
    char        etiqueta[40];   // pílula à direita ("Demo", "Padrão"...)
    CorEtiqueta cor;
    bool        atual;          // pílula verde "Atual"
} Item;

typedef struct {
    int         passo;          // 1..3 = telas, 4 = fim
    const char *titulo;         // título do cartão da direita
    const char *texto;          // explicação (com \n), no cartão da direita
    const Item *itens;          // lista à esquerda
    int         n;
    int         sel;            // -1 = sem seleção (tela de fim)
    int         topo;
    const char *vazio;          // texto no lugar da lista quando n == 0
    const char *canto;          // canto direito do cabeçalho (modelo do console)
    const char *aviso;          // mensagem curta no rodapé (NULL = nenhuma)
    bool        aviso_erro;
    const char *botao_a;        // texto do A ("Aplicar"...); NULL = sem A
    bool        pular;          // mostra X Pular
    bool        voltar;         // mostra B Voltar
    bool        dialogo;        // caixa de confirmação aberta
    const char *dlg_titulo;
    const char *dlg_texto;
    const char *dlg_sim;
    const char *dlg_nao;
    int         dlg_sel;        // 0 = sim, 1 = não
} Vista;

bool tela_iniciar(void);
bool tela_grafica(void);     // false = reserva em texto
void tela_desenhar(const Vista *v);
bool tela_pediu_sair(void);
void tela_fechar(void);

#ifdef RHS_TESTE_PC
bool tela_salvar(const char *arquivo);
#endif
