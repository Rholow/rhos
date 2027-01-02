// RH Setup — conferências da lógica no PC (microSD falso em $RHS_SD). Rodado por logica-pc.sh.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "arquivos.h"
#include "assistente.h"
#include "registro.h"
#include "sistema.h"

static int g_ok, g_falhas;
#define CONFERIR(cond, ...) do { if (cond) { g_ok++; } else { g_falhas++; printf("FALHOU (linha %d): ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char *ler(const char *rel)
{
    char c[600];
    arq_sd(c, sizeof c, rel);
    char *t = arq_ler(c, NULL);
    return t ? t : strdup("");
}

static int conta(const char *txt, const char *sub)
{
    int n = 0;
    for (const char *p = strstr(txt, sub); p; p = strstr(p + 1, sub)) n++;
    return n;
}

static AsResultado tecla(char t)
{
    Teclas k = { 0 };
    switch (t) {
    case 'A': k.a = true; break;
    case 'B': k.b = true; break;
    case 'X': k.x = true; break;
    case '+': k.mais = true; break;
    case 'v': k.baixo = true; break;
    case '^': k.cima = true; break;
    }
    return assist_entrada(&k);
}

static void sel_texto(const char *texto)
{
    Vista v;
    assist_vista(&v);
    for (int i = 0; i < v.n; i++) {
        if (strcmp(v.itens[i].texto, texto) == 0) {
            while (1) { assist_vista(&v); if (strcmp(v.itens[v.sel].texto, texto) == 0) return; tecla('v'); }
        }
    }
    printf("item não achado: %s\n", texto);
    g_falhas++;
}

static void gravar(const char *rel, const char *txt)
{
    char c[600];
    arq_sd(c, sizeof c, rel);
    arq_gravar(c, txt, strlen(txt));
}

static void zerar_estado(void)
{
    Estado z;
    memset(&z, 0, sizeof z);
    z.tela = 1;
    z.perfil = -2;
    estado_gravar(&z);
}

int main(void)
{
    registro_iniciar();
    Vista v;

    // 1. Primeira vez: tela 1, temas (.szs fora, subpasta dentro); "abrindo" só sai no fim
    assist_iniciar();
    assist_vista(&v);
    char c[600];
    arq_sd(c, sizeof c, RHS_ABRINDO);
    CONFERIR(arq_existe(c), "abrindo continua enquanto o RH Setup está aberto");
    assist_fim();
    CONFERIR(!arq_existe(c), "abrindo apagado ao sair");
    CONFERIR(assist_tela() == 1, "tela inicial %d", assist_tela());
    CONFERIR(v.n == 3, "3 temas, veio %d", v.n);
    CONFERIR(v.n == 3 && strcmp(v.itens[0].texto, "com,virgula") == 0 && strcmp(v.itens[1].texto, "Meu Tema") == 0 &&
             strcmp(v.itens[2].texto, "pasta/Outro") == 0, "ordem dos temas");
    CONFERIR(v.botao_a && v.pular && !v.voltar, "botões da tela 1");
    CONFERIR(strcmp(v.canto, "Switch OLED") == 0, "modelo no canto: %s", v.canto);

    // 2. vírgula recusada
    sel_texto("com,virgula");
    tecla('A'); tecla('A');
    assist_vista(&v);
    CONFERIR(assist_tela() == 1 && v.aviso && v.aviso_erro, "vírgula deveria ser recusada");

    // 3. tema com espaço -> NXThemes com (_)
    sel_texto("Meu Tema");
    CONFERIR(tecla('A') == AS_CONTINUA, "A abre a caixa");
    assist_vista(&v);
    CONFERIR(v.dialogo && v.dlg_sel == 0, "caixa do tema");
    CONFERIR(tecla('A') == AS_ABRIR, "A na caixa abre o NXThemes");
    char *abr = getenv("RHS_ABRIR") ? arq_ler(getenv("RHS_ABRIR"), NULL) : NULL;
    CONFERIR(abr && strstr(abr, "/switch/NXThemesInstaller.nro installtheme=") &&
             strstr(abr, "/themes/Meu(_)Tema.nxtheme"), "argv do NXThemes: %s", abr ? abr : "(nada)");
    free(abr);
    Estado e;
    estado_ler(&e);
    CONFERIR(e.tela == 2 && !e.concluido && strcmp(e.tema, "Meu Tema") == 0, "estado depois do tema");

    // 4. volta do NXThemes: continua na tela 2
    assist_iniciar();
    CONFERIR(assist_tela() == 2, "continua na tela 2 (%d)", assist_tela());
    assist_vista(&v);
    CONFERIR(v.n == 3 && v.itens[0].atual, "3 perfis, Original atual");
    CONFERIR(strstr(v.itens[2].sub, "1963") && strstr(v.itens[2].sub, "1152"), "resumo do Desempenho OLED: %s", v.itens[2].sub);

    // 5. Desempenho (OLED): seção com 6 chaves; [values] e outra seção intactas
    char *antes = ler(RHS_HOC_INI);
    sel_texto("Desempenho");
    tecla('A');
    char *depois = ler(RHS_HOC_INI);
    CONFERIR(conta(depois, "[A111111111111111]") == 1, "uma seção do perfil");
    CONFERIR(strstr(depois, "handheld_gpu=768") && strstr(depois, "docked_gpu=1152"), "valores do Desempenho");
    CONFERIR(strstr(depois, "[values]\ncrc32=12345\nis_first_load=0\n") && strstr(depois, "[0100000000010000]\nhandheld_cpu=1020\n"),
             "resto do config.ini intacto:\n%s", depois);
    CONFERIR(hoc_atual("oled") == PERFIL_DESEMPENHO, "hoc_atual Desempenho");
    CONFERIR(assist_tela() == 3, "Desempenho leva à tela 3");
    // 6. Original apaga a seção e volta o arquivo ao que era (sem a seção antiga do perfil)
    hoc_aplicar(PERFIL_SEGURO, "oled");
    CONFERIR(hoc_atual("oled") == PERFIL_SEGURO, "hoc_atual Seguro");
    hoc_aplicar(PERFIL_ORIGINAL, "oled");
    char *orig = ler(RHS_HOC_INI);
    CONFERIR(conta(orig, "A111111111111111") == 0 && strstr(orig, "crc32=12345"), "Original apaga só a seção");
    CONFERIR(hoc_atual("oled") == PERFIL_ORIGINAL, "hoc_atual Original");
    free(antes); free(depois); free(orig);
    hoc_aplicar(PERFIL_DESEMPENHO, "lite");
    char *lite = ler(RHS_HOC_INI);
    CONFERIR(strstr(lite, "[A111111111111111]\nhandheld_cpu=1785\nhandheld_gpu=614\n") && !strstr(lite, "docked_gpu=1152"),
             "Desempenho Lite: %s", lite);
    free(lite);
    hoc_aplicar(PERFIL_ORIGINAL, "lite");

    // 7. App fixo: demos primeiro; gravar ID; Nenhum
    assist_vista(&v);
    CONFERIR(v.n == 4 && strcmp(v.itens[0].texto, "Nenhum") == 0 && v.itens[0].atual, "Nenhum primeiro e atual");
    CONFERIR(v.n == 4 && strcmp(v.itens[1].etiqueta, "Demo") == 0 && strstr(v.itens[1].sub, "0100ABCD00000000"),
             "demo primeiro com ID: %s %s", v.itens[1].texto, v.itens[1].sub);
    sel_texto("Demo Grátis");
    tecla('A');
    char *ov = ler(RHS_OVERRIDE);
    CONFERIR(strstr(ov, "program_id_0=0100ABCD00000000\noverride_key_0=!R\nprogram_id_1=010000000000100D\noverride_key_1=!R\n"),
             "override com o app: %s", ov);
    CONFERIR(conta(ov, "[hbl_config]") == 1 && conta(ov, "\noverride_any_app=true\n") == 1 &&
             conta(ov, "\noverride_any_app_key=R\n") == 1 && strstr(ov, "\noverride_any_app_key=R\n\n[outra]\nchave=1"),
             "override: uma seção, any_app=true, any_app_key=R e outra seção mantidos: %s", ov);
    CONFERIR(conta(ov, "=010000000000100D\n") == 1 && conta(ov, "\nprogram_id_") == 2 && conta(ov, "\noverride_key_") == 2,
             "override: o Álbum uma vez só, sem linha a mais");
    CONFERIR(override_atual() == 0x0100ABCD00000000ULL, "override_atual");
    CONFERIR(assist_tela() == 4, "app leva à nuvem do RH-Emu");
    assist_vista(&v);
    // Prompt U (D43-1): o passo não tem QR nem servidor; um item que abre o RH-Emu, com o estado da conta.
    CONFERIR(v.passo == 4 && v.n == 1 && !strcmp(v.itens[0].texto, "Entrar com a conta do Google") &&
             !strcmp(v.itens[0].etiqueta, "Não ligada"), "nuvem: o item de entrar, Não ligada (%d)", v.n);
    CONFERIR(v.botao_a && !strcmp(v.botao_a, "Entrar pelo QR") && v.pular && v.voltar, "nuvem: A Entrar pelo QR, X e B");
    CONFERIR(!strcmp(v.titulo, "Nuvem dos saves") && strstr(v.texto, "conta do Google pelo QR") &&
             strstr(v.texto, "RH Launcher → Ajustes") && !strstr(v.texto, "nuvem.ini") && !strstr(v.texto, "chave") &&
             !strstr(v.texto, "ID do cliente"), "nuvem: texto do QR, sem ID, chave nem nuvem.ini");
    tecla('X');
    CONFERIR(assist_tela() == 5, "X pula para as conquistas");
    // Prompt R (D44-1): o passo das conquistas, sem login próprio: um item que abre o RH-Emu, com o estado da conta.
    assist_vista(&v);
    CONFERIR(v.passo == 5 && v.n == 1 && !strcmp(v.itens[0].texto, "Entrar no RetroAchievements") &&
             !strcmp(v.itens[0].etiqueta, "Não ligada") && !strcmp(v.titulo, "Conquistas"), "conquistas: o item de entrar, Não ligada");
    CONFERIR(v.botao_a && !strcmp(v.botao_a, "Entrar") && v.pular && v.voltar, "conquistas: A Entrar, X e B");
    CONFERIR(strstr(v.texto, "conta do RetroAchievements") && strstr(v.texto, "não o e-mail") && strstr(v.texto, "celular") &&
             strstr(v.texto, "nunca a senha") && strstr(v.texto, "RH-Emu, − → Conquistas, ou RH Launcher → Ajustes") &&
             !strstr(v.texto, "token"), "conquistas: o texto");
    tecla('X');
    CONFERIR(assist_tela() == 6, "X pula para o fim");
    assist_vista(&v);
    CONFERIR(v.sel == -1 && v.n == 5 && strstr(v.itens[2].sub, "Demo Grátis") && strstr(v.texto, "Reinicie"), "resumo do fim");
    CONFERIR(!strcmp(v.itens[3].texto, "Nuvem dos saves") && strstr(v.itens[3].sub, "Não ligada") &&
             strstr(v.itens[3].sub, "Ajustes"), "fim: nuvem não ligada");
    CONFERIR(v.n == 5 && !strcmp(v.itens[4].texto, "Conquistas") && !strcmp(v.itens[4].etiqueta, "Não ligada") &&
             strstr(v.itens[4].sub, "− → Conquistas"), "fim: conquistas não ligadas");
    CONFERIR(strstr(v.itens[0].sub, "Meu Tema") != NULL, "fim mostra o tema");
    free(ov);
    override_gravar(0);
    ov = ler(RHS_OVERRIDE);
    CONFERIR(strstr(ov, "program_id_0=010000000000100D\noverride_key_0=!R\n") && !strstr(ov, "\nprogram_id_1="),
             "sem app: Álbum no 0, sem program_id_1: %s", ov);
    CONFERIR(conta(ov, "=010000000000100D\n") == 1 && conta(ov, "\noverride_any_app=true\n") == 1 &&
             conta(ov, "\noverride_any_app_key=R\n") == 1 && strstr(ov, "\noverride_any_app_key=R\n\n[outra]\nchave=1"),
             "sem app: Álbum uma vez, any_app e any_app_key mantidos, outra seção: %s", ov);
    free(ov);
    // Gravar de novo (app e depois Nenhum) não duplica nada.
    override_gravar(0x0100ABCD00000000ULL);
    override_gravar(0x0100ABCD00000000ULL);
    ov = ler(RHS_OVERRIDE);
    CONFERIR(conta(ov, "=010000000000100D\n") == 1 && conta(ov, "\noverride_any_app=") == 1 &&
             conta(ov, "\noverride_any_app_key=") == 1 && conta(ov, "program_id_0=0100ABCD00000000\n") == 1,
             "gravar duas vezes não duplica: %s", ov);
    free(ov);
    override_gravar(0);
    // O dono mudou: any_app desligado, outra tecla, o Álbum num slot extra e um jogo dele no 2.
    {
        char cam[600];
        arq_sd(cam, sizeof cam, RHS_OVERRIDE);
        FILE *f = fopen(cam, "w");
        fputs("[hbl_config]\nprogram_id_0=010000000000100D\noverride_key_0=!R\nprogram_id_3=010000000000100D\n"
              "override_key_3=!R\nprogram_id_2=0100EEEE00000000\noverride_key_2=!L\noverride_any_app=false\n"
              "override_any_app_key=ZL\n\n[outra]\nchave=1\n", f);
        fclose(f);
    }
    override_gravar(0x0100ABCD00000000ULL);
    ov = ler(RHS_OVERRIDE);
    CONFERIR(conta(ov, "=010000000000100D\n") == 1 && strstr(ov, "program_id_1=010000000000100D\noverride_key_1=!R\n") &&
             !strstr(ov, "\nprogram_id_3") && !strstr(ov, "\noverride_key_3") &&
             strstr(ov, "program_id_2=0100EEEE00000000\noverride_key_2=!L\n") &&
             conta(ov, "\noverride_any_app=false\n") == 1 && conta(ov, "\noverride_any_app_key=ZL\n") == 1 &&
             strstr(ov, "[outra]\nchave=1"), "valores do dono mantidos, Álbum uma vez: %s", ov);
    free(ov);
    override_gravar(0);
    ov = ler(RHS_OVERRIDE);
    CONFERIR(conta(ov, "=010000000000100D\n") == 1 && !strstr(ov, "\nprogram_id_1") &&
             conta(ov, "\noverride_any_app=false\n") == 1 && conta(ov, "\noverride_any_app_key=ZL\n") == 1,
             "apagar com valores do dono: %s", ov);
    free(ov);
    // Arquivo sem as duas linhas: entram true e R.
    {
        char cam[600];
        arq_sd(cam, sizeof cam, RHS_OVERRIDE);
        FILE *f = fopen(cam, "w");
        fputs("[hbl_config]\nprogram_id_0=010000000000100D\noverride_key_0=!R\n", f);
        fclose(f);
    }
    override_gravar(0x0100ABCD00000000ULL);
    ov = ler(RHS_OVERRIDE);
    CONFERIR(conta(ov, "\noverride_any_app=true\n") == 1 && conta(ov, "\noverride_any_app_key=R\n") == 1 &&
             conta(ov, "=010000000000100D\n") == 1, "sem as linhas: true e R: %s", ov);
    free(ov);
    override_gravar(0);
    ov = ler(RHS_OVERRIDE);
    CONFERIR(override_atual() == 0, "override_atual sem app");
    free(ov);

    // 8. B volta, X pula
    tecla('B');
    CONFERIR(assist_tela() == 5, "B volta para as conquistas");
    tecla('B');
    CONFERIR(assist_tela() == 4, "B volta para a nuvem");
    tecla('B');
    CONFERIR(assist_tela() == 3, "B volta");
    tecla('X');
    CONFERIR(assist_tela() == 4, "X pula para a nuvem");
    tecla('X');
    CONFERIR(assist_tela() == 5, "X pula a nuvem");
    tecla('X');
    CONFERIR(assist_tela() == 6, "X pula as conquistas");

    // 9. Concluir: concluido=1; abrir de novo começa na tela 1, sem voltar sozinho
    CONFERIR(tecla('A') == AS_SAIR, "A no fim sai");
    estado_ler(&e);
    CONFERIR(e.concluido && e.tela == 1, "concluido=1");
    assist_iniciar();
    CONFERIR(assist_tela() == 1, "aberto de novo: tela 1");
    // + abre a caixa; Continuar fecha a caixa
    tecla('+');
    assist_vista(&v);
    CONFERIR(v.dialogo && v.dlg_sel == 1, "caixa do + com Continuar marcado");
    tecla('A');
    assist_vista(&v);
    CONFERIR(!v.dialogo && assist_tela() == 1, "Continuar fecha a caixa");
    tecla('+'); tecla('^');
    CONFERIR(tecla('A') == AS_SAIR, "Sair sai");

    // 10. "Instalar todos os temas" (D3-84): primeira opção e marcada; argv com os 5 separados por vírgula, no
    //     formato que o GetArgsInstallList do NXThemes 3.0.2 aceita; na volta conta quantos entraram e segue.
    static const char *const ARQ[RHS_TODOS_N] = RHS_TODOS_ARQ;
    static const char *const DEST[RHS_TODOS_N] = RHS_TODOS_DEST;
    for (int k = 0; k < RHS_TODOS_N; k++) {
        char rel[200];
        snprintf(rel, sizeof rel, "/themes/%s", ARQ[k]);
        gravar(rel, "tema");
    }
    gravar(DEST[4], "set velho");        // Configurações já tinha um tema
    gravar(DEST[2], "bloqueio velho");   // Tela de bloqueio já tinha um tema (e o NXThemes não troca)
    zerar_estado();
    assist_iniciar();
    assist_vista(&v);
    CONFERIR(assist_tela() == 1 && v.n == 9 && !strcmp(v.itens[0].texto, RHS_TODOS_NOME) && v.itens[0].atual &&
             v.sel == 0 && strstr(v.itens[0].sub, "5 temas"), "todos: primeira opção, marcada (%d itens)", v.n);
    CONFERIR(v.botao_a && !strcmp(v.botao_a, "Instalar") && v.pular, "todos: A Instalar e X pula");
    tecla('A');
    assist_vista(&v);
    CONFERIR(v.dialogo && v.dlg_titulo && !strcmp(v.dlg_titulo, "Instalar todos os temas") && strstr(v.dlg_texto, "+"),
             "todos: caixa");
    CONFERIR(tecla('A') == AS_ABRIR, "todos: abre o NXThemes");
    abr = arq_ler(getenv("RHS_ABRIR"), NULL);
    char *lista = abr ? strstr(abr, "installtheme=") : NULL;
    int n_arg = 0, existem = 0;
    if (lista) {
        lista += strlen("installtheme=");
        lista[strcspn(lista, "\r\n")] = '\0';
        CONFERIR(!strchr(lista, ' ') && !strstr(lista, "installtheme="), "todos: um argumento só, sem espaço");
        char *salvo = NULL;
        for (char *c2 = strtok_r(lista, ",", &salvo); c2; c2 = strtok_r(NULL, ",", &salvo), n_arg++) {
            CONFERIR(strstr(c2, ARQ[n_arg < RHS_TODOS_N ? n_arg : 0]) != NULL, "todos: ordem (%s)", c2);
            existem += arq_existe(c2);
        }
    }
    CONFERIR(n_arg == 5 && existem == 5, "todos: 5 caminhos que existem (%d, %d)", n_arg, existem);
    free(abr);
    estado_ler(&e);
    CONFERIR(e.tela == 2 && !e.concluido && e.todos_n == 5 && e.todos_antes[0] && !strcmp(e.tema, RHS_TODOS_NOME),
             "todos: estado antes de abrir (n=%d)", e.todos_n);
    // o NXThemes instala 4: a Tela de bloqueio fica como estava
    gravar(DEST[0], "home novo"); gravar(DEST[1], "apps novo"); gravar(DEST[3], "psl novo"); gravar(DEST[4], "set novo");
    assist_iniciar();
    assist_vista(&v);
    CONFERIR(assist_tela() == 2 && v.aviso && v.aviso_erro && strstr(v.aviso, "4 de 5") &&
             strstr(v.aviso, "Tela de bloqueio") && strstr(v.aviso, "reiniciar"), "todos: 4 de 5 avisado: %s",
             v.aviso ? v.aviso : "(nada)");
    estado_ler(&e);
    CONFERIR(e.todos_ok == 4 && e.todos_n == 5 && !e.todos_antes[0] && !strcmp(e.todos_falhou, "Tela de bloqueio"),
             "todos: estado depois (%d, %s)", e.todos_ok, e.todos_falhou);
    assist_iniciar();   // aberto de novo: não conta outra vez
    assist_vista(&v);
    CONFERIR(assist_tela() == 2 && !(v.aviso && strstr(v.aviso, "de 5")), "todos: não conta duas vezes");
    tecla('X'); tecla('X'); tecla('X'); tecla('X');
    assist_vista(&v);
    CONFERIR(assist_tela() == 6 && !strcmp(v.itens[0].texto, "Temas") && strstr(v.itens[0].sub, "4 de 5") &&
             strstr(v.itens[0].sub, "Tela de bloqueio"), "todos: resumo do fim: %s", v.itens[0].sub);
    // os 5 entram
    zerar_estado();
    assist_iniciar();
    tecla('A'); tecla('A');
    for (int k = 0; k < RHS_TODOS_N; k++)
        gravar(DEST[k], k == 2 ? "bloqueio novo" : "de novo");
    assist_iniciar();
    assist_vista(&v);
    CONFERIR(assist_tela() == 2 && v.aviso && !v.aviso_erro && strstr(v.aviso, "os 5 temas entraram") &&
             strstr(v.aviso, "reiniciar"), "todos: 5 de 5: %s", v.aviso ? v.aviso : "(nada)");
    // nenhum entra (NXThemes fechado antes): avisa e segue no passo 2
    zerar_estado();
    assist_iniciar();
    tecla('A'); tecla('A');
    assist_iniciar();
    assist_vista(&v);
    CONFERIR(assist_tela() == 2 && v.aviso && v.aviso_erro && strstr(v.aviso, "Nenhum tema entrou"),
             "todos: nenhum: %s", v.aviso ? v.aviso : "(nada)");
    // um tema só continua dando (o índice pula a opção "todos")
    zerar_estado();
    assist_iniciar();
    sel_texto("Meu Tema");
    tecla('A');
    CONFERIR(tecla('A') == AS_ABRIR, "um só: abre");
    abr = arq_ler(getenv("RHS_ABRIR"), NULL);
    CONFERIR(abr && strstr(abr, "/themes/Meu(_)Tema.nxtheme") && !strchr(strstr(abr, "installtheme="), ','),
             "um só: argv %s", abr ? abr : "(nada)");
    free(abr);
    estado_ler(&e);
    CONFERIR(e.todos_n == 0 && !strcmp(e.tema, "Meu Tema"), "um só: sem todos_n");
    // X pula a tela 1 com a opção "todos"
    zerar_estado();
    assist_iniciar();
    tecla('X');
    CONFERIR(assist_tela() == 2, "todos: X pula");

    // 11. Prompt U (D43-1 a D43-4): o passo da nuvem abre o RH-Emu e volta.
    char conta_c[600], rhemu_c[600];
    arq_sd(conta_c, sizeof conta_c, RHS_RHEMU_CONTA);
    arq_sd(rhemu_c, sizeof rhemu_c, RHS_RHEMU_NRO);
    zerar_estado();
    assist_iniciar();
    assist_ir(4);
    remove(getenv("RHS_ABRIR"));
    CONFERIR(tecla('A') == AS_ABRIR, "nuvem: A abre o RH-Emu");
    abr = arq_ler(getenv("RHS_ABRIR"), NULL);
    CONFERIR(abr && strstr(abr, "/switch/rhemu/rhemu.nro\n") && strstr(abr, "/switch/rhemu/rhemu.nro --nuvem --voltar rhsetup\n"),
             "nuvem: argv do RH-Emu: %s", abr ? abr : "(nada)");
    free(abr);
    estado_ler(&e);
    CONFERIR(e.tela == 4 && !e.concluido, "nuvem: estado no passo 4, concluido=0 (o RH Launcher volta aqui se o RH-Emu travar)");
    // voltou sem conta: fica no passo, com o aviso; A tenta de novo
    assist_voltou_da_nuvem();
    assist_vista(&v);
    CONFERIR(assist_tela() == 4 && v.aviso && v.aviso_erro && strstr(v.aviso, "não foi ligada") &&
             v.n == 1 && !strcmp(v.itens[0].etiqueta, "Não ligada"), "voltou sem conta: passo 4, Não ligada");
    CONFERIR(tecla('A') == AS_ABRIR, "voltou sem conta: A tenta de novo");
    // voltou com conta: vai para o passo das conquistas (D44-1); o fim mostra Conta ligada; B volta ao passo, que também mostra
    gravar(RHS_RHEMU_CONTA, "renovar=de-mentira\n");
    assist_voltou_da_nuvem();
    assist_vista(&v);
    CONFERIR(assist_tela() == 5 && v.aviso && !v.aviso_erro && strstr(v.aviso, "conta do Google ligada") && strstr(v.aviso, "conquistas"),
             "voltou com conta: o passo das conquistas, com o aviso");
    tecla('X');
    assist_vista(&v);
    CONFERIR(v.n == 5 && !strcmp(v.itens[3].texto, "Nuvem dos saves") && !strcmp(v.itens[3].etiqueta, "Conta ligada"),
             "fim: Conta ligada");
    tecla('B');
    tecla('B');
    assist_vista(&v);
    CONFERIR(assist_tela() == 4 && v.n == 1 && !strcmp(v.itens[0].etiqueta, "Conta ligada") &&
             !strcmp(v.itens[0].texto, "Ver a conta no RH-Emu") && !strcmp(v.botao_a, "Ver no RH-Emu"),
             "passo 4 com a conta: Conta ligada");
    // saiu da conta no RH-Emu: o RH Setup mostra Não ligada (só a existência do conta.txt conta)
    remove(conta_c);
    assist_ir(4);
    assist_vista(&v);
    CONFERIR(v.n == 1 && !strcmp(v.itens[0].etiqueta, "Não ligada"), "saiu da conta: Não ligada");
    // sem o RH-Emu no cartão: o passo diz e deixa pular
    remove(rhemu_c);
    zerar_estado();
    assist_iniciar();
    assist_ir(4);
    assist_vista(&v);
    CONFERIR(v.n == 0 && v.vazio && strstr(v.vazio, "RH-Emu não está no cartão") && !v.botao_a && v.pular,
             "sem o RH-Emu: o aviso e o X");
    CONFERIR(tecla('A') == AS_CONTINUA, "sem o RH-Emu: A não abre nada");
    tecla('X');
    CONFERIR(assist_tela() == 5, "sem o RH-Emu: X pula");
    // Prompt R (D44-1): o passo das conquistas sem o RH-Emu também diz e deixa pular.
    assist_vista(&v);
    CONFERIR(v.n == 0 && v.vazio && strstr(v.vazio, "RH-Emu não está no cartão") && strstr(v.vazio, "Conquistas do RH-Emu") && !v.botao_a && v.pular,
             "conquistas sem o RH-Emu: o aviso e o X");
    CONFERIR(tecla('A') == AS_CONTINUA, "conquistas sem o RH-Emu: A não abre nada");
    tecla('X');
    CONFERIR(assist_tela() == 6, "conquistas sem o RH-Emu: X pula");
    // --nuvem de um RH Launcher antigo: sem o RH-Emu, o assistente no passo da nuvem; com ele, direto ao RH-Emu
    zerar_estado();
    CONFERIR(assist_so_nuvem() == AS_CONTINUA && assist_tela() == 4, "--nuvem sem o RH-Emu: passo 4");
    gravar(RHS_RHEMU_NRO, "nro");
    gravar(RHS_ABRINDO, "");
    remove(getenv("RHS_ABRIR"));
    CONFERIR(assist_so_nuvem() == AS_ABRIR, "--nuvem com o RH-Emu: abre direto");
    abr = arq_ler(getenv("RHS_ABRIR"), NULL);
    CONFERIR(abr && strstr(abr, "--nuvem --voltar rhlauncher"), "--nuvem: volta para o RH Launcher: %s", abr ? abr : "(nada)");
    free(abr);
    assist_fim();
    arq_sd(c, sizeof c, RHS_ABRINDO);
    CONFERIR(arq_existe(c), "--nuvem não apaga o abrindo");
    remove(c);

    // 12. Prompt R (D44-1): o passo das conquistas abre o RH-Emu com --conquistas e volta com --voltou-das-conquistas.
    char ra_c[600];
    arq_sd(ra_c, sizeof ra_c, RHS_RHEMU_RA_CONTA);
    gravar(RHS_RHEMU_NRO, "nro");
    zerar_estado();
    assist_iniciar();
    assist_ir(5);
    remove(getenv("RHS_ABRIR"));
    CONFERIR(tecla('A') == AS_ABRIR, "conquistas: A abre o RH-Emu");
    abr = arq_ler(getenv("RHS_ABRIR"), NULL);
    CONFERIR(abr && strstr(abr, "/switch/rhemu/rhemu.nro --conquistas --voltar rhsetup\n") && !strstr(abr, "--nuvem"),
             "conquistas: argv do RH-Emu: %s", abr ? abr : "(nada)");
    free(abr);
    estado_ler(&e);
    CONFERIR(e.tela == 5 && !e.concluido, "conquistas: estado no passo 5, concluido=0");
    // voltou sem conta: fica no passo, com o aviso; A tenta de novo
    assist_voltou_das_conquistas();
    assist_vista(&v);
    CONFERIR(assist_tela() == 5 && v.aviso && v.aviso_erro && strstr(v.aviso, "RetroAchievements não foi ligada") && v.n == 1 &&
             !strcmp(v.itens[0].etiqueta, "Não ligada"), "conquistas: voltou sem conta");
    CONFERIR(tecla('A') == AS_ABRIR, "conquistas: voltou sem conta, A tenta de novo");
    // voltou com conta: o fim, com Conta ligada (só a existência do conta.txt conta; o conteúdo nunca é lido)
    gravar(RHS_RHEMU_RA_CONTA, "nao-e-lido\n");
    assist_voltou_das_conquistas();
    assist_vista(&v);
    CONFERIR(assist_tela() == 6 && v.aviso && !v.aviso_erro && strstr(v.aviso, "conta do RetroAchievements ligada"),
             "conquistas: voltou com conta, o fim");
    CONFERIR(v.n == 5 && !strcmp(v.itens[4].texto, "Conquistas") && !strcmp(v.itens[4].etiqueta, "Conta ligada"), "fim: conquistas, Conta ligada");
    tecla('B');
    assist_vista(&v);
    CONFERIR(assist_tela() == 5 && v.n == 1 && !strcmp(v.itens[0].texto, "Ver a conta no RH-Emu") && !strcmp(v.itens[0].etiqueta, "Conta ligada") &&
             !strcmp(v.botao_a, "Ver no RH-Emu"), "passo 5 com a conta");
    remove(ra_c);
    assist_ir(5);
    assist_vista(&v);
    CONFERIR(v.n == 1 && !strcmp(v.itens[0].etiqueta, "Não ligada"), "saiu da conta no RH-Emu: Não ligada");

    printf("%d conferências, %d falhas\n", g_ok + g_falhas, g_falhas);
    return g_falhas ? 1 : 0;
}
