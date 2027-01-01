// RH-Emu — núcleo do PSP (S5, D-87): o Allegrex pelo tradutor universal, o sistema por HLE (psp/) e o GE pela camada
// 3D comum. Não usa BIOS nem chave nenhuma: o EBOOT criptografado (~PSP) abre na memória (D-375).
//
// Opções (além das comuns de cpu_traduzida.hpp): video3d = auto | processador; teste = 0 | 1 (o dispositivo
// "emulator:" dos programas de teste, com o texto no status);
// rede_imagem = 0 | 1 (as linhas "PSP 1 s" do log e a troca para o processador, D-568; o app liga).
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "../app/tela.hpp"
#include "cpu_traduzida.hpp"
#include "leitor/pacote.hpp"
#include "psp/audio.hpp"
#include "psp/cripto.hpp"
#include "psp/ge.hpp"
#include "psp/io.hpp"
#include "psp/psp.hpp"
#include "psp/utilidade.hpp"
#include "rede_imagem.hpp"
#include "rhemu/util.hpp"

namespace rhemu {

namespace {

namespace fs = std::filesystem;
constexpr uint64_t kQuadro = 3703700;  // ciclos de 222 MHz por quadro (59,94 Hz)
constexpr unsigned kL = 480, kA = 272;

fs::path de(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string para(const fs::path& c) {
    const auto u = c.u8string();
    return {u.begin(), u.end()};
}

class NucleoPsp final : public NucleoTraduzido {
public:
    explicit NucleoPsp(std::string pasta_dados) : pasta_(std::move(pasta_dados)) {}
    ~NucleoPsp() override { descarregar_jogo(); }

    InfoNucleo info() const override { return {"psp", "RH-Emu S5 (Allegrex traduzido, HLE)", "iso|cso|chd|pbp|elf|prx"}; }

    bool carregar_jogo(const std::string& caminho, std::string& erro) override {
        descarregar_jogo();
        caminho_ = caminho;
        p_ = std::make_unique<psp::Psp>();
        p_->ge->ot = &op_.ot;
        op_.ot.pulo.esquecer(), igual_ = {};
        if (!iniciar(erro)) return p_.reset(), false;
        aberto_ = true;
        return true;
    }
    void descarregar_jogo() override {
        aberto_ = false;
        p_.reset();
        som_.clear();
    }
    InfoAV av() const override {
        InfoAV a;
        a.fps = 222000000.0 / kQuadro;
        a.taxa_audio = 44100;
        a.largura = a.largura_max = kL;
        a.altura = a.altura_max = kA;
        a.proporcao = 480.f / 272.f;
        return a;
    }
    void definir_entrada(const Entrada& en) override {
        if (!p_) return;
        const EntradaJogador& j = en.jogador[0];
        const uint32_t b = sem_opostas(j.botoes);
        static constexpr std::pair<int, uint32_t> kBotoes[] = {
            {BotaoSelect, 0x1}, {BotaoStart, 0x8}, {BotaoCima, 0x10}, {BotaoDireita, 0x20}, {BotaoBaixo, 0x40}, {BotaoEsquerda, 0x80},
            {BotaoL, 0x100}, {BotaoR, 0x200}, {BotaoX, 0x1000}, {BotaoA, 0x2000}, {BotaoB, 0x4000}, {BotaoY, 0x8000},
        };
        uint32_t k = 0;
        for (const auto& [de_, para_] : kBotoes)
            if (b >> de_ & 1) k |= para_;
        p_->botoes = k;
        p_->lx = (uint32_t)std::clamp((j.analogico[0][0] >> 8) + 128, 0, 255);
        p_->ly = (uint32_t)std::clamp((j.analogico[0][1] >> 8) + 128, 0, 255);
    }
    void rodar_quadro(Saida& s) override {
        if (!aberto_) return;
        {
            Medidor::Trecho t(medidor_, parte_cpu_);
            if (op_.ot.cpu.valer()) p_->resto_mhz = 0;
            p_->oitavos = op_.ot.cpu.oitavos, p_->disco_rapido = op_.ot.disco;
            if (p_->parou.empty() && !p_->saiu) p_->rodar_ate(p_->t + kQuadro - (p_->t - inicio_) % kQuadro);
            p_->c.contar_quadro();
            if (p_->saiu && !p_->trocar_por.empty()) trocar_programa();
        }
        mostrar(s);
        p_->som->levar(*p_, som_);
        entregar_som(s);
    }
    void reiniciar() override {
        std::string e;
        if (aberto_ && !iniciar(e)) p_->parou = e;
    }

    bool salvar_estado(std::vector<uint8_t>& d) override {
        if (!aberto_) return false;
        // Interrupções na espera são chamadas do C++ e não cabem no arquivo: anda até elas saírem.
        for (int i = 0; i < 200 && !p_->pendentes.empty() && p_->parou.empty(); i++) p_->rodar_ate(p_->t + 222 * 100);
        if (!p_->pendentes.empty()) return false;
        d.assign({'R', 'H', 'P', 'S', 2, 0, 0, 0});
        psp::Arq a;
        a.s = &d;
        p_->arq(a);
        a.v(inicio_);
        return true;
    }
    bool carregar_estado(std::span<const uint8_t> d) override {
        if (!aberto_ || d.size() < 8 || std::memcmp(d.data(), "RHPS", 4) || d[4] < 1 || d[4] > 2) return false;
        std::vector<uint8_t> antes;
        salvar_estado(antes);
        if (ler_estado(d)) return true;
        ler_estado(antes);
        return false;
    }

    void definir_opcao(const std::string& k, const std::string& v) override {
        bool refazer = false;
        if (op_.definir(k, v, refazer)) {
            if (p_) {
                p_->disco_rapido = op_.ot.disco;
                if (refazer) p_->ge->vram_pronta(), p_->c.criar(op_, p_->trad, p_->ref, 32u << 20);
            }
        } else if (k == "video3d") {
            video3d_ = v;
            if (p_) escolher_video();
        } else if (k == "video_thread") {   // D-403: 0 = o GE pinta na mesma thread da CPU
            video_thread_ = v != "0";
            if (p_ && aberto_ && !op_.so_mapa) p_->ge->video_thread(video_thread_);
        } else if (k == "video_desenho") {  // só para medir: 0 = nada é pintado
            video_desenho_ = v != "0";
            if (p_) p_->ge->video_desenho(video_desenho_);
        } else if (k == "rede_imagem") {
            rede_ligada_ = v == "1";
        } else if (k == "teste") {
            teste_ = v == "1" || v == "sim";
            if (p_) p_->teste = teste_;
        } else if (k == "raiz") {      // a pasta que vira host0: (os programas de teste leem arquivos de pastas vizinhas)
            raiz_ = v;
        } else if (k == "rastro") {
            rastro_ = v == "1";
            if (p_) p_->rastro = rastro_;
        }
    }
    bool ficou_no_processador() override { return std::exchange(gravar_, false); }
    // S7 (D-114): o programa principal, já no lugar em que o PSP o carrega. Os módulos do jogo (.prx) entram jogando.
    void partes_de_codigo(std::vector<jit::ParteCodigo>& v) override {
        if (!p_ || p_->c.arquivo.empty()) return;
        jit::ParteCodigo p = p_->c.parte("Allegrex", p_->trad);
        p.opcoes.so_rom = false;
        for (const auto& [uid, o] : p_->objetos) {
            if (o->tipo != psp::ObjModulo) continue;
            const auto* m = static_cast<const psp::Modulo*>(o.get());
            const uint32_t n = m->tam_texto ? m->tam_texto : m->tam;
            const uint8_t* q = m->nomod || !n ? nullptr : p_->ptr(m->texto, n);
            if (!q) continue;
            p.opcoes.faixas.push_back({m->texto, m->texto + n});
            p.entradas.push_back(m->inicio);
            jit::achar_funcoes(jit::Cara::Mips, q, n, m->texto, p.entradas);
        }
        if (!p.opcoes.faixas.empty()) v.push_back(std::move(p));
    }

    std::vector<TrechoMemoria> memoria_conquistas() override {
        if (!p_) return {};
        return {{0, (uint32_t)p_->ram.size(), p_->ram.data()}};
    }

    std::string status() const override {
        if (!p_) return {};
        if (teste_) return p_->saida_teste;
        std::string s = p_->c.status();
        s += std::string("Vídeo 3D: ") + p_->ge->d.nome() + "; " + p_->ge->d.fila.texto() + "\n";
        if (!p_->faltou.empty()) {
            s += "Funções do PSP que faltam:";
            int n = 0;
            for (const auto& [i, vezes] : p_->faltou) {
                char b[96];
                std::snprintf(b, sizeof b, " %s_%08X (%u)", p_->funcoes[i].lib.c_str(), (unsigned)p_->funcoes[i].nid, (unsigned)vezes);
                if (++n <= 12) s += b;
            }
            s += "\n";
        }
        return s;
    }
    std::string parada() const override {
        if (!p_) return {};
        if (p_->c.exec && p_->c.exec->diferenca()) return p_->c.exec->relatorio();
        if (!p_->parou.empty()) return p_->parou;
        return p_->saiu && p_->trocar_por.empty() ? "o jogo pediu para sair" : std::string();
    }

private:
    bool iniciar(std::string& erro) {
        psp::Psp& p = *p_;
        p.reiniciar();
        p.teste = teste_, p.rastro = rastro_;
        inicio_ = 0;
        p.pasta_ms = pasta_ + "/psp/ms";
        std::error_code ec;
        for (const char* q : {"/PSP/SAVEDATA", "/PSP/GAME"}) fs::create_directories(de(p.pasta_ms + q), ec);
        p.hora_base = teste_ ? 1600000000000000ull
                             : (uint64_t)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        std::vector<uint8_t> exec;
        std::string argv0 = "disc0:/PSP_GAME/SYSDIR/EBOOT.BIN", nome = para(de(caminho_).stem());
        const std::string ext = leitor::maiusculas(para(de(caminho_).extension()));
        p.io->tem_disco = false;
        if (ext == ".ISO" || ext == ".CSO" || ext == ".ZSO" || ext == ".CHD") {
            if (!p.io->disco.abrir(caminho_, erro) || !p.io->disco.iso(erro)) return false;
            p.io->tem_disco = true;
            leitor::Disco::Arquivo a;
            // D-375: primeiro o "<nome do jogo>.EBOOT.BIN" do dono, ao lado da imagem; depois o BOOT.BIN, que é o mesmo
            // programa sem criptografia, quando o disco traz ele inteiro; depois o EBOOT.BIN, que abre só na memória.
            std::string motivo;
            const auto tentar = [&](const char* de_onde, const std::vector<uint8_t>& d, bool diz) {
                std::string e;
                std::vector<uint8_t> x = p.desembrulhar(d, e);
                if (x.empty() || !psp::elf_presta(x, e)) {
                    if (diz) motivo += (motivo.empty() ? "" : "; ") + std::string(de_onde) + ": " + e;
                    return false;
                }
                anotar("PSP: abrindo pelo %s%s", de_onde, psp::e_psp(d) ? " (descriptografado na memória)" : "");
                exec = std::move(x);
                return true;
            };
            std::string ao_lado = caminho_;
            leitor::pacote::dentro(caminho_, &ao_lado);
            if (std::ifstream f(de(ao_lado).replace_extension(".EBOOT.BIN"), std::ios::binary); f) {
                const std::vector<uint8_t> d{std::istreambuf_iterator<char>(f), {}};
                tentar("EBOOT.BIN ao lado do jogo", d, true);
            }
            bool tem = false;
            for (const char* q : {"BOOT.BIN", "EBOOT.BIN"}) {
                std::vector<uint8_t> d;
                if (!exec.empty() || !p.io->disco.achar(std::string("PSP_GAME/SYSDIR/") + q, a) || !p.io->disco.ler_arquivo(a, d) || d.size() < 64) continue;
                tem = true;
                tentar(q, d, *q == 'E');
            }
            if (exec.empty() && !tem && motivo.empty()) return erro = "a imagem não tem PSP_GAME/SYSDIR/EBOOT.BIN: não é um jogo de PSP", false;
            if (exec.empty()) return erro = motivo.empty() ? "o BOOT.BIN do disco está vazio e não há EBOOT.BIN" : motivo, false;
        } else {
            if (!ler_arquivo(caminho_, exec, erro)) return false;
            p.io->pasta_host = para(de(caminho_).parent_path());
            argv0 = "host0:/" + para(de(caminho_).filename());
            if (!raiz_.empty()) p.io->pasta_host = raiz_, argv0 = "host0:/" + de(caminho_).lexically_relative(de(raiz_)).generic_string();
        }
        // A pasta do jogo no cache de código traduzido: o nome do arquivo.
        std::string pasta = nome;
        for (char& ch : pasta)
            if (!std::isalnum((unsigned char)ch) && ch != '-') ch = '_';
        p.c.abrir_cache(op_, "psp-" + pasta, p.trad);
        p.c.criar(op_, p.trad, p.ref, 32u << 20);
        escolher_video();
        rede_.recomecar(), quando_ = {}, log_s_ = preta_s_ = sem_lista_s_ = 0, listas_ = p.ge->listas, log_n_ = situacoes_ = 0, gravar_ = false, conta_ = {0, 0, p.ge->listas, p.ge->primitivas};
        return p.iniciar_jogo(exec, argv0, erro);
    }
    void escolher_video() { por_desenhista(video3d_ != "processador"); }
    void por_desenhista(bool placa) {
        std::unique_ptr<g3d::Desenhista> d;
        if (placa) d = g3d::criar_gpu();
        pela_placa_ = d != nullptr;
        p_->ge->usar(d ? std::move(d) : g3d::criar_software());
        p_->ge->video_desenho(video_desenho_);
        p_->ge->video_thread(video_thread_ && !op_.so_mapa);
    }
    void trocar_programa() {
        // sceKernelLoadExec: outro programa toma o lugar, com o mesmo disco e o mesmo cartão.
        const std::vector<uint8_t> d = std::move(p_->trocar_por);
        const std::string arg = p_->trocar_arg;
        const uint64_t hora = p_->hora_base + p_->us();
        const auto host = p_->io->pasta_host;
        p_->reiniciar();
        inicio_ = 0;
        p_->hora_base = hora, p_->io->pasta_host = host;
        p_->c.criar(op_, p_->trad, p_->ref, 32u << 20);
        rede_.recomecar();
        escolher_video();
        std::string e;
        if (!p_->iniciar_jogo(d, arg, e)) p_->parou = e;
    }
    bool ler_estado(std::span<const uint8_t> d) {
        psp::Arq a;
        a.versao = d[4];   // a 1 (v0.4.1) não tem Thread::ult_vblank
        a.lendo = true, a.p = d.data() + 8, a.fim = d.data() + d.size();
        p_->arq(a);
        a.v(inicio_);
        if (!a.ok || a.p != a.fim) return false;
        p_->c.exec->esquecer_tudo();
        som_.clear();
        return true;
    }
    // A rede de segurança do PS2 (D-438 e D-439) no PSP (D-568): as linhas do log dos primeiros 30 s, a troca para o processador
    // quando a placa só dá tela preta e, com a CPU parada, onde ela está.
    void vigiar(bool preta) {
        const auto agora = std::chrono::steady_clock::now();
        const double real = quando_.time_since_epoch().count() ? std::chrono::duration<double>(agora - quando_).count() : 0;
        const double s = std::max(kQuadro / 222e6, std::min(real, 0.25));
        quando_ = agora;
        psp::Ge& ge = *p_->ge;
        const bool listas = ge.listas != listas_, era_placa = pela_placa_, provando = rede_.provando();
        listas_ = ge.listas, sem_lista_s_ = listas ? 0 : sem_lista_s_ + s;
        uint64_t h = 0;
        if (!preta && rede_.provando()) h = xxh3(px_.data(), px_.size() * 4);
        switch (rede_.quadro(preta, listas, h, pela_placa_, s)) {
            case RedeImagem::Nada: break;
            case RedeImagem::Processador:
                por_desenhista(false);
                anotar(provando ? "PSP: a placa continua sem desenhar: de volta ao processador." : "PSP: 5 s de tela preta pela placa, com listas do GE chegando: o desenho passou para o processador.");
                if (!provando) avisar_dono("Tela preta pela placa: desenhando agora pelo processador");
                break;
            case RedeImagem::Placa:
                por_desenhista(true);
                anotar("PSP: a imagem apareceu pelo processador; provando a placa de novo.");
                break;
            case RedeImagem::Gravar:
                video3d_ = "processador", gravar_ = true;
                anotar("PSP: a imagem só aparece pelo processador: este jogo fica nele.");
                break;
            case RedeImagem::Desenho:
                anotar("PSP: 5 s de tela preta também pelo processador: mostrando o último desenho do jogo no lugar da tela. O jogo mostra %08x e desenhou em %08x.", p_->tela.end, ge.ultimo.end);
                avisar_dono("Sem imagem do jogo: mostrando o último desenho dele. Mande uma foto");
                break;
            case RedeImagem::Avisar:
                avisar_dono("O jogo está rodando, mas nenhuma imagem chegou à tela ainda");
                break;
        }
        if (log_n_ < 30) {
            conta_.quadros++, conta_.pretos += preta, log_s_ += s;
            if (log_s_ >= log_n_ + 1) {
                log_n_ = std::min(30, (int)log_s_);
                const psp::Psp::Tela& t = p_->tela;
                static const char* const formatos[4] = {"5650", "5551", "4444", "8888"};
                anotar("PSP %d s: %s | mostrou %08x, %s, passo %u: %s (%u de %u quadros pretos) | GE: +%llu listas, +%llu desenhos, o último em %08x | funções: %s", log_n_, era_placa ? "placa" : "processador", t.end,
                       formatos[t.formato & 3], t.largura, preta ? "TODA PRETA" : "com imagem", conta_.pretos, conta_.quadros, (unsigned long long)(ge.listas - conta_.listas),
                       (unsigned long long)(ge.primitivas - conta_.prim), ge.ultimo.end, p_->mais_chamadas().c_str());
                conta_ = {0, 0, ge.listas, ge.primitivas};
            }
        }
        if (!preta) {
            preta_s_ = 0;
            return;
        }
        const double antes = preta_s_;
        preta_s_ += s;
        for (const double q : {5., 15., 30.})
            if (antes < q && preta_s_ >= q && situacoes_ < 6) {
                situacoes_++;
                anotar("PSP: %d s de tela preta, %s", (int)q, sem_lista_s_ >= 4 ? "sem nenhuma lista do GE. Onde a CPU está:" : "com listas do GE chegando. Onde a CPU está:");
                const std::string onde = p_->situacao();
                for (size_t a = 0, b; a < onde.size(); a = b + 1) b = std::min(onde.find('\n', a), onde.size()), anotar("PSP: %s", onde.substr(a, b - a).c_str());
            }
    }
    void mostrar(Saida& s) {
        psp::Psp::Tela t = p_->tela;
        if (rede_ligada_ && rede_.mostrar_desenho() && p_->ge->ultimo.end) t = {p_->ge->ultimo.end, p_->ge->ultimo.passo, p_->ge->ultimo.formato};
        const uint32_t passo = t.largura ? t.largura : 512, bpp = t.formato == 3 ? 4 : 2;
        const uint32_t n = (passo * (kA - 1) + kL) * bpp;
        if (t.end && (t.end & 0x0F000000) == 0x04000000) op_.ot.pulo.mostra(t.end & 0x1FFFF0);
        if (op_.ot.pulo.ligado() && !p_->util->aberto()) {   // D-476: o que o jogo mostra não foi pintado: a imagem de antes fica
            const bool vram = (t.end & 0x0F000000) == 0x04000000;
            if (!op_.ot.pulo.vale(vram ? t.end & 0x1FFFF0 : PuloTrocas::kFora)) {
                p_->ge->fim_do_quadro();
                if (rede_ligada_) vigiar(preta_);
                return entregar(s, nullptr, kL, kA, kL * 4);
            }
        }
        const uint8_t* b = t.end ? p_->ptr_cru(t.end, n) : nullptr;
        if (t.end && !b && t.end != fora_) fora_ = t.end, anotar("PSP: o jogo mostrou %08x (passo %u, formato %u), que não cabe na memória: tela preta", t.end, t.largura, t.formato);
        // O quadro pendente que não está na tela fica para depois: com duas telas, a espera cai no quadro seguinte (D-400).
        if (b && (t.end & 0x0F000000) == 0x04000000 && p_->ge->pinta_em((uint32_t)(b - p_->vram.data()), n)) p_->ge->vram_pronta();
        p_->ge->fim_do_quadro();
        if (op_.ot.repetidos) {   // D-483: a mesma tela, com os mesmos bytes: nada é convertido nem mandado de novo
            const Igual novo{t.end, passo, t.formato, b && !p_->util->aberto() ? xxh3(b, n) : 0};
            const bool mesma = novo.h && novo.h == igual_.h && novo.end == igual_.end && novo.passo == igual_.passo && novo.formato == igual_.formato;
            igual_ = novo;
            if (mesma) {
                if (rede_ligada_) vigiar(preta_);
                return entregar(s, nullptr, kL, kA, kL * 4);
            }
        } else igual_ = {};
        for (unsigned y = 0; y < kA; y++) {
            uint32_t* o = &px_[y * kL];
            if (!b) {
                std::fill_n(o, kL, 0u);
                continue;
            }
            const uint8_t* l = b + (size_t)y * passo * bpp;
            for (unsigned x = 0; x < kL; x++) {
                uint32_t c;
                uint16_t c16;
                if (bpp == 4) std::memcpy(&c, l + 4 * x, 4);
                else std::memcpy(&c16, l + 2 * x, 2), c = t.formato == 0 ? g3d::abrir565(c16) : t.formato == 1 ? g3d::abrir5551(c16) : g3d::abrir4444(c16);
                o[x] = (c & 0xFF) << 16 | (c & 0xFF00) | (c >> 16 & 0xFF);
            }
        }
        if (rede_ligada_) vigiar(preta_ = !p_->util->aberto() && std::all_of(px_.begin(), px_.end(), [](uint32_t c) { return !(c & 0xFFFFFF); }));
        if (p_->util->aberto()) desenhar_dialogo();
        entregar(s, px_.data(), kL, kA, kL * 4);
    }
    // A mensagem do sistema por cima do jogo (sceUtilityMsgDialog).
    void desenhar_dialogo() {
        const psp::Utilidade& u = *p_->util;
        app::Tela tela(kL, kA);
        tela.limpar(0xB0000000);
        const auto l = app::Tela::quebrar(u.texto, 56);
        int y = 136 - (int)l.size() * 6 - 10;
        for (const auto& k : l) tela.texto_sombra((int)(kL - (unsigned)app::Tela::largura_texto(k)) / 2, y, k, 0xFFFFFFFF), y += 12;
        const std::string op = u.sim_nao ? (u.resposta ? "  Sim   [Não]" : " [Sim]   Não ") : std::string();
        if (!op.empty()) tela.texto_sombra((int)(kL - (unsigned)app::Tela::largura_texto(op)) / 2, y + 12, op, 0xFFFFE080);
        const std::string dica = "B (X do PSP) = confirmar    A (O do PSP) = voltar";
        tela.texto_sombra((int)(kL - (unsigned)app::Tela::largura_texto(dica)) / 2, 250, dica, 0xFFB0B0B0);
        for (unsigned i = 0; i < kL * kA; i++) {
            const uint32_t c = tela.pixels()[i], a = c >> 24;
            uint32_t r = 0;
            for (int k = 0; k < 24; k += 8) r |= (((c >> k & 255) * a + (px_[i] >> k & 255) * (255 - a)) / 255) << k;
            px_[i] = r;
        }
    }

    std::string pasta_, caminho_, video3d_ = "auto";
    std::unique_ptr<psp::Psp> p_;
    std::vector<uint32_t> px_ = std::vector<uint32_t>(kL * kA);
    std::string raiz_;
    bool aberto_ = false, teste_ = false, rastro_ = false, video_thread_ = g3d::FilaVideo::de_fabrica, video_desenho_ = true;
    uint64_t inicio_ = 0;
    // A rede de segurança da imagem (D-568).
    RedeImagem rede_;
    std::chrono::steady_clock::time_point quando_{};
    bool rede_ligada_ = false, pela_placa_ = false, gravar_ = false;
    double log_s_ = 0, preta_s_ = 0, sem_lista_s_ = 0;
    int log_n_ = 0, situacoes_ = 0;
    uint64_t listas_ = 0;
    uint32_t fora_ = 0;
    struct Igual { uint32_t end = 0, passo = 0, formato = 0; uint64_t h = 0; } igual_;   // D-483: o último quadro entregue
    bool preta_ = false;
    struct { uint32_t pretos = 0, quadros = 0; uint64_t listas = 0, prim = 0; } conta_;
};

}  // namespace

std::unique_ptr<Core> criar_nucleo_psp(const std::string& pasta_dados) { return std::make_unique<NucleoPsp>(pasta_dados); }

}  // namespace rhemu
