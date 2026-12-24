// RH Setup — o que vem do console: modelo, apps instalados, temas, abrir outro .nro.
// No teste do PC (-DRHS_TESTE_PC) os dados vêm de variáveis de ambiente (ver testes/).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "config.h"

typedef enum { MOD_DESCONHECIDO = 0, MOD_OLED, MOD_LITE, MOD_V2, MOD_ERISTA } Modelo;

Modelo sistema_modelo(void);
const char *modelo_nome(Modelo m);      // "Switch OLED", "Switch Lite"...
const char *modelo_arquivo(Modelo m);   // "oled" ou "lite" (arquivos do perfil); NULL = sem perfis

typedef struct {
    uint64_t id;
    char     nome[0x201];
    bool     demo;          // NACP attribute_flag bit 0
} AppInstalado;

// Jogos e apps instalados (demos primeiro, depois por nome). Devolve quantos (-1 = erro do ns).
int sistema_listar_apps(AppInstalado *v, int max);

typedef struct {
    char caminho[512];      // "sdmc:/themes/pasta/Tema.nxtheme"
    char nome[256];         // "Tema" (ou "pasta/Tema")
} Tema;

// .nxtheme de /themes e de um nível de subpasta, por nome.
int listar_temas(Tema *v, int max);

// Procura o .nro em /switch/<arquivo> e /switch/*/<arquivo>. Devolve false se não achar.
bool achar_nro(const char *arquivo, char *caminho, size_t tam);

// Pede ao hbloader para abrir o .nro quando o RH Setup sair. false = não dá (sem hbloader).
bool sistema_abrir_nro(const char *caminho, const char *argv);

// Tela "Nuvem do RH-Emu" (D3-17): sockets e nifm só enquanto ela está aberta.
bool sistema_rede_iniciar(void);
void sistema_rede_fechar(void);
bool sistema_ip(char *saida, size_t tam);           // "192.168.0.10"; false = sem Wi-Fi
void sistema_aleatorio(void *saida, size_t tam);    // código e sessão do servidor

bool sistema_iniciar(void);
void sistema_fechar(void);
