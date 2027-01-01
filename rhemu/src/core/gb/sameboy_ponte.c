// RH-Emu — ponte do SameBoy (ver sameboy_ponte.h). Inclui o sm83_cpu.c para usar as funções internas dele sem
// mudar o arquivo de terceiros.
#include "sm83_cpu.c"

#include <stdlib.h>
#include <string.h>

#include "sameboy_ponte.h"

struct RhGb {
    GB_gameboy_t gb;
    RhGbAvisos av;
};

static uint32_t cor_rgb(GB_gameboy_t *gb, uint8_t r, uint8_t g, uint8_t b)
{
    return (uint32_t)r << 16 | (uint32_t)g << 8 | b;
}
static void amostra(GB_gameboy_t *gb, GB_sample_t *s)
{
    RhGb *g = GB_get_user_data(gb);
    g->av.amostra(g->av.usuario, s->left, s->right);
}
static void quadro(GB_gameboy_t *gb, GB_vblank_type_t tipo)
{
    RhGb *g = GB_get_user_data(gb);
    g->av.quadro(g->av.usuario);
}
static bool escrita(GB_gameboy_t *gb, uint16_t end, uint8_t v)
{
    if (end >= 0xC000 && end < 0xFE00) {
        RhGb *g = GB_get_user_data(gb);
        uint32_t off = end & 0xFFF;
        if (end & 0x1000) off += 0x1000 * (gb->cgb_ram_bank ? gb->cgb_ram_bank : 1);
        g->av.escrita_ram(g->av.usuario, off);
    }
    return true;
}
static void sem_log(GB_gameboy_t *gb, const char *s, GB_log_attributes_t a) {}

RhGb *rh_gb_criar(bool cor, const RhGbAvisos *avisos)
{
    RhGb *g = calloc(1, sizeof(*g));
    g->av = *avisos;
    GB_random_set_enabled(false);  // a RAM ao ligar é sempre a mesma: quadros repetíveis
    GB_init(&g->gb, cor ? GB_MODEL_CGB_E : GB_MODEL_DMG_B);
    GB_set_user_data(&g->gb, g);
    GB_set_log_callback(&g->gb, sem_log);
    GB_set_rgb_encode_callback(&g->gb, cor_rgb);
    GB_set_vblank_callback(&g->gb, quadro);
    GB_apu_set_sample_callback(&g->gb, amostra);
    GB_set_write_memory_callback(&g->gb, escrita);
    GB_set_sample_rate(&g->gb, 48000);
    GB_set_highpass_filter_mode(&g->gb, GB_HIGHPASS_ACCURATE);
    GB_set_emulate_joypad_bouncing(&g->gb, false);
    return g;
}
void rh_gb_destruir(RhGb *g)
{
    if (!g) return;
    GB_free(&g->gb);
    free(g);
}
void rh_gb_carregar_rom(RhGb *g, const uint8_t *rom, size_t n) { GB_load_rom_from_buffer(&g->gb, rom, n); }
void rh_gb_tela(RhGb *g, uint32_t *p) { GB_set_pixels_output(&g->gb, p); }
void rh_gb_sem_imagem(RhGb *g, bool sim) { GB_set_rendering_disabled(&g->gb, sim); }
void rh_gb_cores(RhGb *g, bool corrigir, int paleta)
{
    static const GB_palette_t *const t[4] = {&GB_PALETTE_GREY, &GB_PALETTE_DMG, &GB_PALETTE_MGB, &GB_PALETTE_GBL};
    GB_set_palette(&g->gb, t[paleta & 3]);
    GB_set_color_correction_mode(&g->gb, corrigir ? GB_COLOR_CORRECTION_MODERN_BALANCED : GB_COLOR_CORRECTION_DISABLED);
}
void rh_gb_teclas(RhGb *g, uint32_t m)
{
    for (int k = 0; k < GB_KEY_MAX; k++) GB_set_key_state(&g->gb, (GB_key_t)k, (m >> k) & 1);
}

static void por_regs(GB_gameboy_t *gb, const RhGbRegs *r)
{
    gb->af = r->af, gb->bc = r->bc, gb->de = r->de, gb->hl = r->hl, gb->sp = r->sp, gb->pc = r->pc;
    gb->ime = r->ime;
    gb->ime_toggle = r->ei && !r->ime;
}
static void tirar_regs(const GB_gameboy_t *gb, RhGbRegs *r)
{
    r->af = gb->af & 0xFFF0, r->bc = gb->bc, r->de = gb->de, r->hl = gb->hl, r->sp = gb->sp, r->pc = gb->pc;
    r->ime = gb->ime;
    r->ei = gb->ime_toggle;
}

// Prompt 6 (D-418): os passos de 4 T-states em que nada acontece andam juntos, com a mesma conta que o
// GB_advance_cycles faria um por um. Sobra um passo inteiro só quando o timer estoura, o som divide (DIV) ou há DMA, STOP,
// troca de velocidade, impressora, câmera ou infravermelho.
//
// O som: o SameBoy só roda a APU quando chega a hora de uma amostra ou quando algo pede ciclo a ciclo. A conta dele é
// linear (quick_fraction_multiply_cache[i] = (i + 1) * [0]), então juntar os ciclos dá as mesmas amostras; o canal de onda
// tocando não precisa de ciclo a ciclo (só o defeito de leitura com ele parado, que olha o barramento).
static void som_junto(GB_gameboy_t *gb, uint32_t n)
{
    const uint32_t a = gb->cgb_double_speed ? 1 : 2, s = gb->apu_output.sample_rate << a, clock = gb->clock_rate;
    while (n) {
        const bool um = gb->apu.square_sweep_calculate_countdown || gb->apu.channel_1_restart_hold ||
                        gb->apu.square_sweep_calculate_countdown_reload_timer || gb->apu.wave_channel.bugged_read_countdown ||
                        (gb->apu.wave_channel.enable && gb->apu.wave_channel.pulsed && !gb->apu.is_active[GB_WAVE]);
        uint32_t k = 1;
        if (!um) {
            const uint32_t c = gb->apu.apu_cycles + gb->apu_output.cycles_since_render, max = gb->apu_output.max_cycles_per_sample;
            const uint32_t q = gb->apu_output.sample_cycles;
            const uint32_t k1 = c < max ? (max - c + a - 1) / a : 1;
            const uint32_t k2 = !s ? k1 : q < clock ? (clock - q + s - 1) / s : 1;
            k = k1 < k2 ? k1 : k2;
        }
        const bool roda = k <= n;
        if (!roda) k = n;
        gb->apu.apu_cycles += k * a;
        gb->apu_output.sample_cycles += k * s;
        gb->apu.pcm_mask[0] = gb->apu.pcm_mask[1] = 0xFF;
        if (roda) GB_apu_run(gb, false);
        n -= k;
    }
}
// Anda até `max` passos de 4 T-states; devolve quantos andou (0 = este passo precisa ser inteiro). `tela`: o último
// passo pode ser aquele em que a PPU acorda (ela é a última a andar dentro do passo).
static uint32_t andar_junto(GB_gameboy_t *gb, uint32_t max, bool tela)
{
    if (gb->speed_switch_countdown || gb->speed_switch_halt_countdown || gb->speed_switch_freeze || gb->stopped ||
        gb->tima_reload_state != GB_TIMA_RUNNING || gb->apu.pending_envelope_tick || gb->dma_current_dest != 0xA1 ||
        !gb->joypad_is_stable || gb->inputs_changed || gb->div_state != 2 || gb->div_cycles > 0 || gb->div_cycles <= -4 ||
        gb->delayed_glitch_hblank_interrupt || gb->printer_callback || gb->printer_done_callback ||
        gb->accessory == GB_ACCESSORY_PRINTER || (gb->wy_check_scheduled && !gb->wy_triggered) || gb->model > GB_MODEL_CGB_E) return 0;
    const uint8_t *io = gb->io_registers;
    const GB_cartridge_t *cart = gb->cartridge_type;
    if (cart->mbc_type == GB_CAMERA || cart->mbc_type == GB_HUC1 || cart->mbc_type == GB_HUC3) return 0;
    if (gb->cgb_mode && ((io[GB_IO_RP] & 0xC0) == 0xC0 || (io[GB_IO_RP] & 1) || gb->infrared_input ||
                         gb->cart_ir || gb->ir_warmup || gb->ir_decay)) return 0;
    const uint32_t cyc = gb->cgb_double_speed ? 4 : 8, div = gb->div_counter;
    uint32_t n = max;
#define ATE(x) do { const int32_t q_ = (int32_t)(x); if (q_ <= 0) return 0; if ((uint32_t)q_ < n) n = (uint32_t)q_; } while (0)
    const uint32_t apu = gb->cgb_double_speed ? 0x2000 : 0x1000;
    ATE((apu - (div & (apu - 1)) - 1) / 4);
    const bool tima = io[GB_IO_TAC] & 4;
    static const uint16_t bits[4] = {512, 8, 32, 128};
    const uint32_t b2 = 2u * bits[io[GB_IO_TAC] & 3];
    if (tima) ATE(((0x100u - io[GB_IO_TIMA]) * b2 - (div & (b2 - 1)) - 1) / 4);
    const uint32_t s2 = 2u * gb->serial_mask;
    if (s2 && (io[GB_IO_SC] & 0x81) == 0x81) ATE((s2 - (div & (s2 - 1)) - 1) / 4);
    if (cart->has_rtc) {
        if (gb->rtc_mode != GB_RTC_MODE_SYNC_TO_HOST) return 0;
        const uint32_t lim = gb->unmultiplied_clock_rate / 16;
        if (gb->rtc_cycles >= lim) return 0;
        ATE((lim - gb->rtc_cycles - 1) / cyc);
    }
    // A PPU: dormindo até display_cycles passar de 0, ou juntando ciclos (estados 5 e 3, GB_BATCHPOINT).
    const int32_t dc = gb->display_cycles;
    int32_t dorme = gb->display_state == 5 ? 159 - dc : gb->display_state == 3 ? 2 * gb->mode3_batching_length - 1 - dc : -dc;
    if (io[GB_IO_LCDC] & GB_LCDC_ENABLE) {
        const int32_t linha = 456 * 2 - 2 * gb->cycles_for_line - dc;
        if (linha < dorme) dorme = linha;
    }
    const uint32_t quietos = dorme > 0 ? (uint32_t)dorme / cyc : 0;
    bool acorda = false;
    if (quietos < n) {
        if (tela) n = quietos + 1, acorda = true;
        else if (!(n = quietos)) return 0;
    }
#undef ATE

    if (tima) gb->io_registers[GB_IO_TIMA] += ((div & (b2 - 1)) + 4 * n) / b2;
    if (s2) gb->serial_master_clock ^= (((div & (s2 - 1)) + 4 * n) / s2) & 1;
    gb->div_counter = div + 4 * n;
    const uint32_t t = n * cyc;
    if (io[GB_IO_LCDC] & GB_LCDC_ENABLE) gb->double_speed_alignment += t;
    gb->dma_cycles = 4;
    gb->cycles_since_last_sync += t;
    gb->cycles_since_run += t;
    gb->rumble_on_cycles += n * (gb->rumble_strength & 3);
    gb->rumble_off_cycles += n * ((gb->rumble_strength & 3) ^ 3);
    if (gb->data_bus_decay_countdown) {
        if (gb->data_bus_decay_countdown <= t) gb->data_bus_decay_countdown = 0, gb->data_bus = 0xFF;
        else gb->data_bus_decay_countdown -= t;
    }
    if (cart->has_rtc) gb->rtc_cycles += t;
    if (gb->cgb_mode) gb->effective_ir_input = false;
    som_junto(gb, n);
    if (gb->wy_triggered) gb->wy_check_scheduled = false;
    const uint32_t d = acorda ? t - cyc : t;
    gb->display_cycles += d;
    gb->cycles_since_vblank_callback += d / 2;
    gb->frame_parity_ticks += d;
    gb->wy_check_modulo += d;
    gb->frame_repeat_countdown = d < gb->frame_repeat_countdown ? gb->frame_repeat_countdown - d : 0;
    if (acorda) GB_display_run(gb, cyc, false);
    return n;
}

void rh_gb_andar(RhGb *g, uint32_t t)
{
    while (t) {
        const uint32_t n = t >= 4 ? andar_junto(&g->gb, t / 4, true) : 0;
        if (n) {
            t -= 4 * n;
            continue;
        }
        const uint32_t p = t > 4 ? 4 : t;
        GB_advance_cycles(&g->gb, p);
        t -= p;
    }
}
uint8_t rh_gb_ler(RhGb *g, uint16_t end)
{
    g->gb.address_bus = end;
    return GB_read_memory(&g->gb, end);
}
uint32_t rh_gb_escrever(RhGb *g, uint16_t end, uint8_t v, uint32_t pend)
{
    g->gb.pending_cycles = pend;
    cycle_write(&g->gb, end, v);
    const uint32_t resto = g->gb.pending_cycles;
    g->gb.pending_cycles = 0;
    return resto;
}

bool rh_gb_irq(const RhGb *g) { return g->gb.interrupt_enable & g->gb.io_registers[GB_IO_IF] & 0x1F; }
bool rh_gb_especial(const RhGb *g)
{
    return g->gb.halted || g->gb.stopped || g->gb.halt_bug || g->gb.hdma_on || g->gb.speed_switch_halt_countdown;
}

// T-states da CPU que os chips andaram desde `antes` (cycles_since_run conta em 8 MHz).
static uint32_t gastos(const GB_gameboy_t *gb, uint32_t antes)
{
    const uint32_t d = (uint32_t)(gb->cycles_since_run - antes);
    return gb->cgb_double_speed ? d : d / 2;
}
uint32_t rh_gb_halt(RhGb *g, RhGbRegs *r)
{
    GB_gameboy_t *gb = &g->gb;
    // o tradutor já contou os 4 T-states do opcode e os chips já andaram até aqui
    por_regs(gb, r);
    gb->pending_cycles = 0;
    halt(gb, 0x76);
    gb->pending_cycles = 0;
    tirar_regs(gb, r);
    return 0;
}
uint32_t rh_gb_stop(RhGb *g, RhGbRegs *r)
{
    GB_gameboy_t *gb = &g->gb;
    por_regs(gb, r);
    gb->pending_cycles = 0;
    const uint32_t antes = gb->cycles_since_run;
    stop(gb, 0x10);
    flush_pending_cycles(gb);
    tirar_regs(gb, r);
    return gastos(gb, antes);
}
void rh_gb_travar(RhGb *g)
{
    g->gb.interrupt_enable = 0;
    g->gb.halted = true;
}
uint32_t rh_gb_passo(RhGb *g, RhGbRegs *r)
{
    GB_gameboy_t *gb = &g->gb;
    por_regs(gb, r);
    const uint32_t antes = gb->cycles_since_run;
    // Parado no HALT sem interrupção à espera: nada pode acordar a CPU antes de um passo inteiro.
    if (!gb->halted || gb->just_halted || gb->ime_toggle || (gb->interrupt_enable & gb->io_registers[GB_IO_IF] & 0x1F) ||
        !andar_junto(gb, 0x4000, false)) GB_cpu_run(gb);
    tirar_regs(gb, r);
    return gastos(gb, antes);
}

const uint8_t *rh_gb_rom_banco(const RhGb *g, int metade)
{
    const GB_gameboy_t *gb = &g->gb;
    const uint32_t b = metade ? gb->mbc_rom_bank : gb->mbc_rom0_bank;
    return gb->rom + ((b * 0x4000u) & (gb->rom_size - 1));
}
uint8_t *rh_gb_wram(RhGb *g, uint32_t *n)
{
    *n = g->gb.ram_size;
    return g->gb.ram;
}
// Prompt 4 (D-506): a ROM para o Game Genie e onde cada metade aponta agora.
uint8_t *rh_gb_rom(RhGb *g, uint32_t *n)
{
    *n = g->gb.rom_size;
    return g->gb.rom;
}
uint32_t rh_gb_rom_onde(const RhGb *g, int metade)
{
    const GB_gameboy_t *gb = &g->gb;
    const uint32_t b = metade ? gb->mbc_rom_bank : gb->mbc_rom0_bank;
    return (b * 0x4000u) & (gb->rom_size - 1);
}
uint32_t rh_gb_wram_banco(const RhGb *g) { return g->gb.cgb_ram_bank ? g->gb.cgb_ram_bank : 1; }
// Prompt 9B (D-176): onde ficam os bancos do mapa, para o núcleo ver sem chamada se o mapa mudou.
void rh_gb_bancos(const RhGb *g, const uint16_t **rom0, const uint16_t **rom1, const uint8_t **wram)
{
    *rom0 = &g->gb.mbc_rom0_bank;
    *rom1 = &g->gb.mbc_rom_bank;
    *wram = &g->gb.cgb_ram_bank;
}
uint8_t *rh_gb_hram(RhGb *g) { return g->gb.hram; }
const uint8_t *rh_gb_memoria(RhGb *g, RhGbMemoria m, uint32_t *n)
{
    GB_gameboy_t *gb = &g->gb;
    switch (m) {
        case RH_GB_VRAM: *n = gb->vram_size; return gb->vram;
        case RH_GB_CARTUCHO: *n = gb->mbc_ram_size; return gb->mbc_ram;
        case RH_GB_WRAM: *n = gb->ram_size; return gb->ram;
        case RH_GB_OAM: *n = sizeof gb->oam; return gb->oam;
        case RH_GB_IO: *n = sizeof gb->io_registers; return gb->io_registers;
        case RH_GB_HRAM: *n = sizeof gb->hram; return gb->hram;
        case RH_GB_IE: *n = 1; return &gb->interrupt_enable;
    }
    *n = 0;
    return NULL;
}

// O estado que a ROM de boot deixa, sem ela: registradores, E/S, o logo do cartucho na VRAM (alguns jogos do
// Game Boy usam) e a tela já rodando na linha 0.
void rh_gb_ligar(RhGb *g, RhGbRegs *r)
{
    GB_gameboy_t *gb = &g->gb;
    GB_reset(gb);
    const bool cor = GB_is_cgb(gb);
    static const struct { uint8_t reg, v; } es[] = {
        {GB_IO_NR52, 0x80}, {GB_IO_NR51, 0xF3}, {GB_IO_NR50, 0x77}, {GB_IO_NR11, 0x80}, {GB_IO_NR12, 0xF3},
        {GB_IO_BGP, 0xFC},  {GB_IO_JOYP, 0x30}, {GB_IO_TAC, 0},     {GB_IO_LCDC, 0x91},
    };
    if (!cor) {
        for (unsigned k = 0; k < 0x30; k++) {  // logo do cabeçalho do cartucho, dobrado como no boot
            const uint8_t b = gb->rom[0x104 + k];
            for (int n = 0; n < 2; n++) {
                const uint8_t q = n ? b & 0xF : b >> 4;
                uint8_t d = 0;
                for (int i = 0; i < 4; i++) if (q >> i & 1) d |= 3 << (2 * i);
                gb->vram[0x10 + k * 8 + n * 4] = gb->vram[0x12 + k * 8 + n * 4] = d;
            }
        }
        for (unsigned k = 0; k < 12; k++) gb->vram[0x1904 + k] = 1 + k, gb->vram[0x1924 + k] = 13 + k;
        static const uint8_t marca[8] = {0x3C, 0x42, 0xB9, 0xA5, 0xB9, 0xA5, 0x42, 0x3C};
        for (unsigned k = 0; k < 8; k++) gb->vram[0x190 + 2 * k] = marca[k];
        gb->vram[0x1910] = 0x19;
    } else {
        memset(gb->ram, 0, gb->ram_size);
        for (unsigned k = 0; k < 0x40; k++) gb->background_palettes_data[k] = k & 1 ? 0x7F : 0xFF;
        memset(gb->object_palettes_data, 0xFF, 0x40);
        for (unsigned k = 0; k < 32; k++) GB_palette_changed(gb, true, k * 2), GB_palette_changed(gb, false, k * 2);
    }
    for (unsigned k = 0; k < sizeof(es) / sizeof(es[0]); k++) GB_write_memory(gb, 0xFF00 + es[k].reg, es[k].v);
    GB_write_memory(gb, 0xFF50, 1);
    // dois quadros para a tela estabilizar, até o começo da linha 0
    for (int q = 0; q < 2; q++) {
        while (gb->io_registers[GB_IO_LY] < 144) GB_advance_cycles(gb, 4);
        while (gb->io_registers[GB_IO_LY] >= 144) GB_advance_cycles(gb, 4);
    }
    gb->div_counter = cor ? 0x1EA0 : 0xABCC;
    gb->io_registers[GB_IO_IF] = 1;
    memset(r, 0, sizeof(*r));
    if (cor) r->af = 0x1180, r->bc = 0x0000, r->de = 0xFF56, r->hl = 0x000D;
    else r->af = 0x01B0, r->bc = 0x0013, r->de = 0x00D8, r->hl = 0x014D;
    r->sp = 0xFFFE;
    r->pc = 0x0100;
    por_regs(gb, r);
}

size_t rh_gb_save_tamanho(RhGb *g)
{
    const int n = GB_save_battery_size(&g->gb);
    return n > 0 ? (size_t)n : 0;
}
void rh_gb_save_ler(RhGb *g, uint8_t *d, size_t n) { GB_save_battery_to_buffer(&g->gb, d, n); }
void rh_gb_save_gravar(RhGb *g, const uint8_t *d, size_t n) { GB_load_battery_from_buffer(&g->gb, d, n); }
size_t rh_gb_estado_tamanho(RhGb *g) { return GB_get_save_state_size(&g->gb); }
void rh_gb_estado_salvar(RhGb *g, const RhGbRegs *r, uint8_t *d)
{
    por_regs(&g->gb, r);
    GB_save_state_to_buffer(&g->gb, d);
}
bool rh_gb_estado_carregar(RhGb *g, RhGbRegs *r, const uint8_t *d, size_t n)
{
    if (GB_load_state_from_buffer(&g->gb, d, n) != 0) return false;
    tirar_regs(&g->gb, r);
    return true;
}
