// RH-Emu — testes: o GS do PS2 na placa e no processador nos casos que derrubariam uma placa sem conferência de limites
// (D-371; gs_casos.hpp), e a placa que falha no meio: o desenho segue pelo processador.
#include <cstdio>
#include <cstdlib>

#include "gs_casos.hpp"
#ifdef RHEMU_TEM_EGL
#include "placa_gl.hpp"
#endif

using namespace rhemu::ps2;
static int falhas = 0;
#define CONFERE(c, ...) do { if (!(c)) { falhas++; std::printf("FALHOU (linha %d): ", __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

#ifdef RHEMU_TEM_EGL
// Confere, a cada envio, tudo o que o sombreador usa como índice; e pode falhar a partir de um lote, como a placa do Switch.
class Vigia final : public PlacaGs {
public:
    explicit Vigia(std::unique_ptr<PlacaGs> p, int falha_em) : p_(std::move(p)), falha_em_(falha_em) {}
    const char* nome() const override { return p_->nome(); }
    uint32_t* bloco(int f, BlocoGs b) override { return p_->bloco(f, b); }
    bool enviar(int f, uint32_t copias, uint32_t inicio, uint32_t grupos, const uint32_t (&u)[kBlocosGs]) override {
        if (falha_em_ >= 0 && envios_++ >= falha_em_) return false;
        for (int k = 1; k < kBlocosGs; k++) CONFERE(u[k] <= kPalavrasGs[k], "bloco %d: %u palavras de %u", k, u[k], kPalavrasGs[k]);
        CONFERE(grupos && inicio + grupos <= kMaxListaGs && copias <= kPaginasGs, "%u cópias, %u grupos", copias, grupos);
        const uint32_t *l = bloco(f, BgLista), *nos = bloco(f, BgNos), *pri = bloco(f, BgPrims), *est = bloco(f, BgEstados);
        for (uint32_t k = 0; k < copias; k++) CONFERE(l[8 * k] < kPaginasGs && l[8 * k + 1] < copias, "cópia %u", k);
        uint64_t total = 0;
        for (uint32_t k = inicio; k < inicio + grupos; k++) {
            const uint32_t* i = l + 8 * k;
            CONFERE((i[0] & 0xFFFF) < 128 && i[0] >> 16 < 256 && i[4] >= 1 && i[4] <= 63, "quadrado %08x, largura %u", i[0], i[4]);
            for (uint32_t no = i[1], ant = ~0u; no != ~0u; ant = no, no = nos[2 * no + 1]) {
                if (2 * no >= u[BgNos] || (ant != ~0u && no <= ant)) { CONFERE(false, "nó %u de %u", no, u[BgNos] / 2); break; }
                total++;
                if (46 * nos[2 * no] >= u[BgPrims] || 36 * pri[46 * nos[2 * no] + 1] >= u[BgEstados]) { CONFERE(false, "primitiva %u", nos[2 * no]); break; }
                const uint32_t* e = est + 36 * pri[46 * nos[2 * no] + 1];
                if ((e[7] & 16) && bits_gs(e[16] >> 20 & 63) <= 8 && e[30] * 256 >= u[BgPaletas]) { CONFERE(false, "paleta %u", e[30]); break; }
            }
        }
        maior = std::max(maior, total);
        return p_->enviar(f, copias, inicio, grupos, u);
    }
    bool esperar(int f) override { return falha_em_ >= 0 && envios_ > falha_em_ ? false : p_->esperar(f); }
    bool trazer(uint8_t* para, uint32_t ini, uint32_t n) override { return p_->trazer(para, ini, n); }
    static inline uint64_t maior = 0;

private:
    std::unique_ptr<PlacaGs> p_;
    int falha_em_, envios_ = 0;
};
#endif

int main(int argc, char** argv) {
    if (argc < 2) return 2;
#ifdef RHEMU_TEM_EGL
    static std::string fonte;
    fonte = placa_gl::ler_fonte(argv[1]);
    if (placa_gl::contexto()) {
        const int cenas = argc > 2 ? std::atoi(argv[2]) : 8;
        const auto nova = [](int falha_em = -1) -> std::unique_ptr<Desenhista> {
            auto g = std::make_unique<placa_gl::GlGs>();
            if (!g->abrir(fonte)) std::printf("o gs.comp não compilou\n"), std::exit(1);
            return desenhista_por_lote(std::make_unique<Vigia>(std::move(g), falha_em));
        };
        for (int k = 1; k <= cenas; k++) {
            auto p = nova();
            auto s = desenhista_software();
            const bool cheio = k % 8 == 0;
            gs_casos::cena(*p, (uint32_t)k, cheio ? 24 : 4 + (uint32_t)k % 20, cheio), gs_casos::cena(*s, (uint32_t)k, cheio ? 24 : 4 + (uint32_t)k % 20, cheio);
            const int r = gs_casos::comparar(*p, *s, 2);
            CONFERE(r <= 1 && !p->falhou(), "cena %d: %d de cada mil palavras diferentes", k, r);
            gs_casos::sem_sentido(*p, (uint32_t)k);
            p->para_cpu(false, 0, kVram);
            CONFERE(!p->falhou(), "cena %d: a placa parou com S, T e Q sem sentido", k);
        }
        {
            auto p = nova();
            auto s = desenhista_software();
            gs_casos::camadas(*p, 70, 6), gs_casos::camadas(*s, 70, 6);
            const int r = gs_casos::comparar(*p, *s, 2);
            CONFERE(r <= 1 && p->envios >= 2, "camadas: %d de cada mil diferentes, %llu lotes", r, (unsigned long long)p->envios);
        }
        std::printf("%d cenas iguais na placa e no processador; maior lote: %llu quadrados\n", cenas, (unsigned long long)Vigia::maior);
        CONFERE(Vigia::maior <= kMaxNosGs, "lote com %llu quadrados", (unsigned long long)Vigia::maior);
        // A placa que falha no 3º lote: o que ela tinha feito fica, e quem troca o desenhista segue pelo processador.
        auto p = nova(2);
        gs_casos::cena(*p, 5, 40, false);
        p->para_cpu(false, 0, kVram);
        CONFERE(p->falhou(), "a falha da placa não apareceu");
        Gs gs;
        gs.trocar_desenhista(std::move(p));
        gs.trocar_desenhista(desenhista_software());
        gs_casos::cena(gs.desenhista(), 6, 12, false);
        auto s = desenhista_software();
        gs_casos::cena(*s, 6, 12, false);
        CONFERE(!gs.desenhista().falhou() && gs_casos::comparar(gs.desenhista(), *s, 0) == 0, "depois da falha o processador não desenhou igual");
        std::printf(falhas ? "%d falha(s)\n" : "teste_gs_casos: tudo certo\n", falhas);
        return falhas != 0;
    }
#endif
    std::printf("sem OpenGL 4.5: pulado\n");
    return 77;
}
