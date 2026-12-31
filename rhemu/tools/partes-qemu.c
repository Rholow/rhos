/* Plugin do qemu (9.x): conta as instruções executadas e separa por função.
 *
 * Na saída (-d plugin -D arquivo) escreve uma linha "total N", uma linha "f N nome" por função e uma linha
 * "s N endereço" por trecho de 1 MB sem símbolo (o código que o tradutor gerou). O tools/partes.py soma por parte.
 * Compilar: gcc -shared -fPIC -O2 $(pkg-config --cflags glib-2.0) -I<qemu>/include/qemu partes-qemu.c -o partes.so
 */
#include <glib.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include <qemu-plugin.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

typedef struct {
    char* nome;      /* função, ou NULL para código sem símbolo */
    uint64_t pagina; /* endereço >> 20, quando não há símbolo */
    struct qemu_plugin_scoreboard* conta;
} Parte;

static GHashTable* por_nome;
static GHashTable* por_pagina;
static GMutex trava;

static Parte* achar(const char* nome, uint64_t pagina) {
    GHashTable* t = nome ? por_nome : por_pagina;
    const void* chave = nome ? (const void*)nome : (const void*)(uintptr_t)pagina;
    Parte* p = g_hash_table_lookup(t, chave);
    if (!p) {
        p = g_new0(Parte, 1);
        p->nome = nome ? g_strdup(nome) : NULL;
        p->pagina = pagina;
        p->conta = qemu_plugin_scoreboard_new(sizeof(uint64_t));
        g_hash_table_insert(t, nome ? (void*)p->nome : (void*)(uintptr_t)pagina, p);
    }
    return p;
}

static void ao_traduzir(qemu_plugin_id_t id, struct qemu_plugin_tb* tb) {
    (void)id;
    const size_t n = qemu_plugin_tb_n_insns(tb);
    if (!n) return;
    const char* nome = qemu_plugin_insn_symbol(qemu_plugin_tb_get_insn(tb, 0));
    if (nome && !*nome) nome = NULL;
    g_mutex_lock(&trava);
    Parte* p = achar(nome, qemu_plugin_tb_vaddr(tb) >> 20);
    qemu_plugin_u64 c = qemu_plugin_scoreboard_u64(p->conta);
    g_mutex_unlock(&trava);
    qemu_plugin_register_vcpu_tb_exec_inline_per_vcpu(tb, QEMU_PLUGIN_INLINE_ADD_U64, c, n);
}

static uint64_t soma_total;

static void uma(gpointer chave, gpointer valor, gpointer dado) {
    (void)chave;
    (void)dado;
    Parte* p = valor;
    const uint64_t v = qemu_plugin_u64_sum(qemu_plugin_scoreboard_u64(p->conta));
    soma_total += v;
    if (!v) return;
    char* l = p->nome ? g_strdup_printf("f %" PRIu64 " %s\n", v, p->nome)
                      : g_strdup_printf("s %" PRIu64 " %" PRIx64 "\n", v, p->pagina << 20);
    qemu_plugin_outs(l);
    g_free(l);
}

static void ao_sair(qemu_plugin_id_t id, void* p) {
    (void)id;
    (void)p;
    g_hash_table_foreach(por_nome, uma, NULL);
    g_hash_table_foreach(por_pagina, uma, NULL);
    char* l = g_strdup_printf("total %" PRIu64 "\n", soma_total);
    qemu_plugin_outs(l);
    g_free(l);
}

QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t* info, int argc, char** argv) {
    (void)info;
    (void)argc;
    (void)argv;
    por_nome = g_hash_table_new(g_str_hash, g_str_equal);
    por_pagina = g_hash_table_new(g_direct_hash, g_direct_equal);
    qemu_plugin_register_vcpu_tb_trans_cb(id, ao_traduzir);
    qemu_plugin_register_atexit_cb(id, ao_sair, NULL);
    return 0;
}
