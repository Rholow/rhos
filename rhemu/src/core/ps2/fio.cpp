// RH-Emu — PS2 (S6, D-105): a thread da VU1 e do GS. Ver o começo de ps2.hpp.
#include <chrono>

#include "ps2.hpp"

#ifdef __SWITCH__
#include <switch.h>
#endif

namespace rhemu::ps2 {
namespace {
constexpr size_t kMaxFila = 1u << 20;   // palavras à espera: 4 MB
double ms_desde(std::chrono::steady_clock::time_point t) { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count(); }
}  // namespace

void Ps2::ligar_fio() {
    if (fio_.joinable()) return;
    sair_ = fazendo_ = usou_fio_ = false;
    // A memória da VU1 passa a ser vista pelo EE como chip: é a hora de esperar por ela.
    ee.ligar(0x11008000, 0x8000, nullptr, nullptr);
    std::unique_lock<std::mutex> l(mu_);
    fio_ = std::thread([this] { trabalhar(); });
    id_fio_ = fio_.get_id();
}
void Ps2::parar_fio() {
    if (!fio_.joinable()) return;
    juntar();
    {
        std::lock_guard<std::mutex> l(mu_);
        sair_ = true;
    }
    tem_.notify_one();
    fio_.join();
    id_fio_ = {};
    ee.ligar(0x11008000, 0x4000, micro_[1], nullptr), ee.ligar(0x1100C000, 0x4000, dados_[1], dados_[1]);
}
void Ps2::trabalhar() {
#ifdef __SWITCH__
    // Núcleo 1, com a prioridade do jogo: o 0 é do EE e do app, o 2 é da tradução.
    svcSetThreadCoreMask(CUR_THREAD_HANDLE, 1, 1u << 1);
    svcSetThreadPriority(CUR_THREAD_HANDLE, 0x2C);
#endif
    std::unique_lock<std::mutex> l(mu_);
    while (true) {
        tem_.wait(l, [&] { return sair_ || !fila_.empty(); });
        if (fila_.empty()) return;
        Pedido p = std::move(fila_.front());
        fila_.pop_front();
        fazendo_ = true;
        l.unlock();
        const auto t0 = std::chrono::steady_clock::now();
        if (p.via == 1) vif(1, p.d.data(), (uint32_t)p.d.size());
        else gs.gif(3, reinterpret_cast<const uint8_t*>(p.d.data()), (uint32_t)p.d.size() / 4);
        const double ms = ms_desde(t0);
        l.lock();
        tempos_.vu_ms += ms;
        na_fila_ -= p.d.size();
        if (livres_.size() < 64) p.d.clear(), livres_.push_back(std::move(p.d));
        fazendo_ = false;
        if (fila_.empty() || na_fila_ < kMaxFila / 2) vazia_.notify_all();
    }
}
void Ps2::juntar() {
    if (!usou_fio_ || std::this_thread::get_id() == id_fio_) return;
    {
        std::unique_lock<std::mutex> l(mu_);
        if (!fila_.empty() || fazendo_) {
            const auto t0 = std::chrono::steady_clock::now();
            vazia_.wait(l, [&] { return fila_.empty() && !fazendo_; });
            tempos_.espera_ms += ms_desde(t0);
        }
    }
    usou_fio_ = false;
    if (gs_irq_) gs_irq_ = false, intc(0), parar();
    if (!diario_vu_.empty()) {
        std::string d;
        d.swap(diario_vu_);
        for (size_t i = 0; i < d.size();) { const size_t f = d.find('\n', i); falta(d.substr(i, f - i)); i = f + 1; }
    }
}
// Só o que não mexe com o EE vai para a fila: sem interrupção (bit I), sem segurar o caminho 3 e sem código desconhecido.
// Anda pelos códigos do VIF sem fazer nada deles.
bool Ps2::simples(const uint32_t* w, uint32_t q) {
    Olheiro o = olho_;
    for (uint32_t k = 0; k < q;) {
        if (o.faltam) { const uint32_t m = std::min(o.faltam, q - k); o.faltam -= m, k += m; continue; }
        const uint32_t c = w[k++], cmd = c >> 24 & 0x7F, num = (c >> 16 & 255) ? c >> 16 & 255 : 256, imm = c & 0xFFFF;
        if (c >> 31) return false;
        switch (cmd) {
            case 0x00: case 0x02: case 0x03: case 0x04: case 0x05: case 0x07: case 0x10: case 0x11: case 0x13: case 0x14: case 0x15: case 0x17: break;
            case 0x01: o.cycle = imm; break;
            case 0x20: o.faltam = 1; break;
            case 0x30: case 0x31: o.faltam = 4; break;
            case 0x4A: o.faltam = num * 2; break;
            case 0x50: case 0x51: o.faltam = (imm ? imm : 65536) * 4; break;
            default: {
                if (cmd < 0x60) return false;
                const uint32_t vn = cmd >> 2 & 3, vl = cmd & 3, cl = o.cycle & 255, wl = (o.cycle >> 8 & 255) ? o.cycle >> 8 & 255 : 256;
                const uint32_t n = wl <= cl ? num : cl * (num / wl) + std::min(num % wl, cl), bits = vl == 3 && vn == 3 ? 16 : (32 >> vl) * (vn + 1);
                o.faltam = (bits * n + 31) / 32;
            }
        }
    }
    olho_ = o;
    return true;
}
bool Ps2::mandar(int via, const uint32_t* w, uint32_t q) {
    if (!fio_.joinable() || std::this_thread::get_id() == id_fio_) return false;
    if (via == 1) {
        if (!usou_fio_) olho_certo_ = false;
        if (!olho_certo_) {   // na fila não há nada do VIF1: dá para olhar para ele
            const Vif& v = vif_[1];
            if (v.parado || v.parar_depois || !v.fifo.empty()) return juntar(), false;
            olho_ = {v.faltam, v.cycle}, olho_certo_ = true;
        }
        if (!simples(w, q)) return juntar(), false;
        can_[1].pela_fila = true;
    } else if (!usou_fio_) {
        olho_certo_ = false;
    }
    {
        std::unique_lock<std::mutex> l(mu_);
        if (na_fila_ > kMaxFila) vazia_.wait(l, [&] { return na_fila_ < kMaxFila / 2; });
        if (!fila_.empty() && fila_.back().via == via && fila_.back().d.size() + q < 65536) {
            fila_.back().d.insert(fila_.back().d.end(), w, w + q);
        } else {
            Pedido p{via, {}};
            if (!livres_.empty()) p.d = std::move(livres_.back()), livres_.pop_back();
            p.d.assign(w, w + q);
            fila_.push_back(std::move(p));
        }
        na_fila_ += q;
        usou_fio_ = true;
    }
    tem_.notify_one();
    return true;
}

void Ps2::trocar_desenhista(std::unique_ptr<Desenhista> d) {
    juntar();
    if (ajuste.video_metade) d->so_metade();
    gs.trocar_desenhista(ajuste.video_thread ? desenhista_na_fila(std::move(d)) : std::move(d));
    if (!ajuste.video_desenho) gs.desenhista().soltar(true);
}
bool Ps2::tela_do_desenho(TelaGs& t) { return juntar(), gs.tela_do_desenho(t); }
bool Ps2::tela_repete() {
    juntar();
    const bool pulou = gs.pulou_tela(), igual = gs.tela_igual();
    return (pulou || igual) && !gs.desenhista().falhou();
}
void Ps2::tela(TelaGs& t) {
    juntar();
    gs.tela(t);
    if (gs.desenhista().falhou()) falta("GS: a placa de vídeo parou de responder; o processador assumiu"), trocar_desenhista(desenhista_software());
}
}  // namespace rhemu::ps2
