#include "fm.hpp"

#include "ymfm_opl.h"
#include "ymfm_opn.h"

namespace rhemu::sega {

struct Ym2612::Chip final : ymfm::ymfm_interface {
    uint64_t agora = 0, fim[2] = {}, ocupado = 0;
    bool ligado[2] = {};
    ymfm::ym2612 ym{*this};

    void ymfm_set_timer(uint32_t n, int32_t dur) override {
        ligado[n & 1] = dur >= 0;
        fim[n & 1] = agora + (dur > 0 ? (uint32_t)dur : 0);
    }
    void ymfm_set_busy_end(uint32_t n) override { ocupado = agora + n; }
    bool ymfm_is_busy() override { return agora < ocupado; }
    void ir(uint64_t t) {
        if (t <= agora) return;
        for (int voltas = 0; voltas < 64; voltas++) {
            const int k = ligado[1] && (!ligado[0] || fim[1] < fim[0]) ? 1 : 0;
            if (!ligado[k] || fim[k] > t) break;
            if (fim[k] > agora) agora = fim[k];
            ligado[k] = false;
            m_engine->engine_timer_expired((uint32_t)k);  // religa o temporizador, se for o caso
        }
        agora = t;
    }
};

Ym2612::Ym2612() : c_(std::make_unique<Chip>()) { c_->ym.reset(); }
Ym2612::~Ym2612() = default;
void Ym2612::reiniciar() {
    c_->ligado[0] = c_->ligado[1] = false;
    c_->ocupado = 0;
    c_->ym.reset();
}
void Ym2612::escrever(uint32_t porta, uint8_t v, uint64_t ciclo) {
    c_->ir(ciclo);
    c_->ym.write(porta & 3, v);
}
uint8_t Ym2612::status(uint64_t ciclo) {
    c_->ir(ciclo);
    return c_->ym.read_status();
}
void Ym2612::amostra(uint64_t ciclo, int32_t& e, int32_t& d) {
    c_->ir(ciclo);
    ymfm::ym2612::output_data o;
    c_->ym.generate(&o);
    e = o.data[0];
    d = o.data[1];
}
void Ym2612::salvar(std::vector<uint8_t>& v) {
    v.clear();
    ymfm::ymfm_saved_state s(v, true);
    c_->ym.save_restore(s);
    const uint64_t x[4] = {c_->agora, c_->ligado[0] ? c_->fim[0] : ~0ull, c_->ligado[1] ? c_->fim[1] : ~0ull, c_->ocupado};
    const auto* p = reinterpret_cast<const uint8_t*>(x);
    v.insert(v.end(), p, p + sizeof x);
}
bool Ym2612::carregar(const std::vector<uint8_t>& v) {
    uint64_t x[4];
    if (v.size() < sizeof x) return false;
    std::vector<uint8_t> t(v.begin(), v.end() - (long)sizeof x);
    ymfm::ymfm_saved_state s(t, false);
    c_->ym.save_restore(s);
    std::copy(v.end() - (long)sizeof x, v.end(), reinterpret_cast<uint8_t*>(x));
    c_->agora = x[0];
    for (int k = 0; k < 2; k++) c_->ligado[k] = x[1 + k] != ~0ull, c_->fim[k] = x[1 + k];
    c_->ocupado = x[3];
    c_->ym.invalidate_caches();
    return true;
}

struct Ym2413::Chip final : ymfm::ymfm_interface {
    ymfm::ym2413 ym{*this};
};
Ym2413::Ym2413() : c_(std::make_unique<Chip>()) { c_->ym.reset(); }
Ym2413::~Ym2413() = default;
void Ym2413::reiniciar() { c_->ym.reset(); }
void Ym2413::escrever(uint32_t porta, uint8_t v) { c_->ym.write(porta & 1, v); }
int32_t Ym2413::amostra() {
    ymfm::ym2413::output_data o;
    c_->ym.generate(&o);
    return o.data[0] + o.data[1];
}
void Ym2413::salvar(std::vector<uint8_t>& v) {
    v.clear();
    ymfm::ymfm_saved_state s(v, true);
    c_->ym.save_restore(s);
}
bool Ym2413::carregar(const std::vector<uint8_t>& v) {
    std::vector<uint8_t> t = v;
    ymfm::ymfm_saved_state s(t, false);
    c_->ym.save_restore(s);
    c_->ym.invalidate_caches();
    return true;
}

}  // namespace rhemu::sega
