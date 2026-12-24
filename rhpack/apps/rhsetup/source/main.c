// RH Setup — assistente da primeira vez do RH Pack (tema, perfil do Horizon OC e app fixo).
//
// Aberto pelo RH Launcher na primeira vez (e depois pela lista dele). Funciona como qualquer app
// do hbmenu: ao sair, o hbloader abre o RH Launcher de novo; para aplicar um tema, o RH Setup chama
// envSetNextLoad com o NXThemes Installer e sai.
//
// Controles: A escolhe, X pula a tela, B volta, + sai. Cima/baixo andam (segurando repete);
// esquerda/direita pulam uma página.
#include <string.h>
#include <switch.h>

#include "assistente.h"
#include "config.h"
#include "registro.h"
#include "sistema.h"
#include "tela.h"

#define REPETIR_1_NS 400000000ULL   // segurar cima/baixo: começa a repetir em 0,4 s
#define REPETIR_NS    80000000ULL   // ... e anda uma linha a cada 0,08 s

int main(int argc, char *argv[])
{
    // --nuvem: aberto pelo RH Launcher → Ajustes → Nuvem do RH-Emu (D3-17): só a tela da nuvem.
    bool so_nuvem = false;
    for (int i = 1; i < argc; i++)
        if (argv[i] && !strcmp(argv[i], "--nuvem"))
            so_nuvem = true;

    registro_iniciar();
    registro("início: %s v%s, applet tipo %d", RHS_NOME, APP_VERSION, (int)appletGetAppletType());
    sistema_iniciar();
    if (so_nuvem)
        assist_iniciar_nuvem();
    else
        assist_iniciar();

    tela_iniciar();
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);

    u64 segurando = 0, ultimo = 0;
    AsResultado r = AS_CONTINUA;
    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 baixo = padGetButtonsDown(&pad);
        u64 seg = padGetButtons(&pad);
        u64 agora = armGetSystemTick();
        Teclas k = {
            .a = baixo & HidNpadButton_A, .b = baixo & HidNpadButton_B, .x = baixo & HidNpadButton_X,
            .mais = baixo & HidNpadButton_Plus, .cima = baixo & HidNpadButton_AnyUp,
            .baixo = baixo & HidNpadButton_AnyDown, .esq = baixo & HidNpadButton_AnyLeft,
            .dir = baixo & HidNpadButton_AnyRight,
        };
        if (k.cima || k.baixo) {
            segurando = ultimo = agora;
        } else if ((seg & (HidNpadButton_AnyUp | HidNpadButton_AnyDown)) &&
                   armTicksToNs(agora - segurando) > REPETIR_1_NS && armTicksToNs(agora - ultimo) > REPETIR_NS) {
            // repetição: sem dar a volta no fim da lista (a volta é só no toque)
            Vista v;
            assist_vista(&v);
            bool cima = seg & HidNpadButton_AnyUp;
            if (!v.dialogo && !((cima && v.sel == 0) || (!cima && v.sel == v.n - 1))) {
                k.cima = cima;
                k.baixo = !cima;
            }
            ultimo = agora;
        }
        r = assist_entrada(&k);
        if (r != AS_CONTINUA)
            break;

        Vista v;
        assist_vista(&v);
        tela_desenhar(&v);
        if (tela_pediu_sair()) {
            registro("saída: pedido do sistema");
            break;
        }
    }

    tela_fechar();
    sistema_fechar();
    assist_fim();
    registro(r == AS_ABRIR ? "saindo para o NXThemes" : "fim");
    return 0;
}
