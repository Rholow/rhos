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
    CONFERIR(v.passo == 4 && v.qr && strstr(v.qr, "/?c=") && v.codigo && strlen(v.codigo) == 4 &&
             v.estado && strstr(v.estado, "Ainda não"), "tela da nuvem: QR, código e estado");
    CONFERIR(v.botao_a && !strcmp(v.botao_a, "Continuar") && v.pular && v.voltar, "nuvem: A Continuar, X e B");
    tecla('A');
    CONFERIR(assist_tela() == 5, "Continuar leva ao fim");
    assist_vista(&v);
    CONFERIR(v.sel == -1 && v.n == 4 && strstr(v.itens[2].sub, "Demo Grátis") && strstr(v.texto, "Reinicie"), "resumo do fim");
    CONFERIR(!strcmp(v.itens[3].texto, "Nuvem do RH-Emu") && strstr(v.itens[3].sub, "Ajustes"), "fim: nuvem pulada");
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
    CONFERIR(assist_tela() == 4, "B volta para a nuvem");
    tecla('B');
    CONFERIR(assist_tela() == 3, "B volta");
    tecla('X');
    CONFERIR(assist_tela() == 4, "X pula para a nuvem");
    tecla('X');
    CONFERIR(assist_tela() == 5, "X pula a nuvem");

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

    printf("%d conferências, %d falhas\n", g_ok + g_falhas, g_falhas);
    return g_falhas ? 1 : 0;
}
