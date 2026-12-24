// RH Transfer — os destinos e a conferência do nome do arquivo (notas 4.6).
// Só C padrão, para ser testado também no PC.
//
// Prompt 2 da v0.3 (D3-12 a D3-14): "Jogos do RH-Emu" (a pasta do console sai do rhemu/consoles.json pela
// extensão, switch/rhemu/jogos/<pasta>/), "BIOS do RH-Emu" (switch/rhemu/bios/) e "Nuvem do RH-Emu" (o
// switch/rhemu/nuvem.ini, conferido e gravado sem o conteúdo ir para o log nem para a tela).
#pragma once
#include <stdbool.h>
#include <stddef.h>

#define DESTINO_NOME_MAX 200   // bytes em UTF-8, sem contar o '\0'

typedef enum {
    DESTINO_COMUM = 0,   // pasta fixa
    DESTINO_RHEMU,       // switch/rhemu/jogos/<pasta do console>/
    DESTINO_BIOS,        // switch/rhemu/bios/ (o conteúdo não é conferido)
    DESTINO_NUVEM,       // switch/rhemu/nuvem.ini (o arquivo vira o nuvem.ini, depois de conferido)
} DestinoTipo;

typedef struct {
    const char *chave;    // "jogos", "homebrew", "temas", "rhemu", "bios", "nuvem" (o que a página manda)
    const char *rotulo;   // "Jogos para instalar"
    const char *pasta;    // "/rhpack/instalar/" (com a barra no fim)
    const char *aceita;   // ".nsp .nsz .xci .xcz" (para a mensagem de erro)
    DestinoTipo tipo;
} Destino;

// Um console do RH-Emu (gerado do rhemu/consoles.json em source/consoles_rhemu.h).
typedef struct ConsoleRhemu {
    const char *id, *nome, *pasta;
    const char *ext;      // " .cue .iso .img " (com espaço antes e depois de cada uma)
    bool pronto;          // false = "(em breve)": ainda não abre no RH-Emu
} ConsoleRhemu;

// Destino pela chave, ou NULL.
const Destino *destino_por_chave(const char *chave);
// Destino número i (0..), ou NULL; para varrer todos.
const Destino *destino_numero(int i);

// Decodifica %XX de um valor da URL. Falso se o resultado não cabe ou tem %XX inválido.
bool destino_decodificar(const char *ent, char *sai, size_t tam);

// Confere o nome (sem pasta, sem caracteres proibidos, UTF-8 válido, até 200 bytes) e a
// extensão do destino. Se recusar, escreve o motivo em português em `motivo`.
// Devolve 0 se aceito, 400 se o nome é inválido, 415 se a extensão não é aceita.
int destino_conferir_nome(const Destino *d, const char *nome, char *motivo, size_t tam);

// Jogos do RH-Emu: o console do arquivo, pela extensão e pelo pedido da página (`pedido` = id do console,
// ou "" se ela não mandou). .bin vai com o console do .cue. Extensão de mais de um console sem pedido → 400,
// com a lista em `motivo`. Devolve 0 e o console em `*c`, ou o status HTTP.
int destino_console(const char *nome, const char *pedido, const ConsoleRhemu **c, char *motivo, size_t tam);
// Console número i (0..), ou NULL.
const ConsoleRhemu *destino_console_numero(int i);
// A lista dos consoles em JSON, para a página.
const char *destino_consoles_json(void);
