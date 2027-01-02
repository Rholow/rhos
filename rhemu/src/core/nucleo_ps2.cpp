// RH-Emu — núcleo do PS2 (S6, D-101 a D-106): EE, VU0, VU1 e IOP pelo tradutor universal, sistema em HLE (ps2/) e o GS
// na placa de vídeo. Funciona sem BIOS; a do dono, em bios/, só empresta os módulos "rom0:" que algum jogo pedir.
//
// Opções (além das comuns de cpu_traduzida.hpp): video3d = auto | processador; vu_thread, prender_vu, video_thread = 0 | 1; video_desenho = 0 e video_metade = 1 (só para medir);
// ciclos_ee = 50 a 150; teste = 0 | 1 (o texto do programa no status); rede_imagem = 0 | 1 (D-438 e D-439; o app liga).
#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "cpu_traduzida.hpp"
#include "g3d/fila_video.hpp"
#include "ps2/perfis.hpp"
#include "ps2/ps2.hpp"
#include "rede_imagem.hpp"
#include "rhemu/ajustes.hpp"
#include "rhemu/util.hpp"

namespace rhemu {
namespace {
namespace fs = std::filesystem;

fs::path de(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
std::string para(const fs::path& c) {
    const auto u = c.u8string();
    return {u.begin(), u.end()};
}

class NucleoPs2 final : public NucleoTraduzido {
public:
    explicit NucleoPs2(Pastas p) : pastas_(std::move(p)) {}
    ~NucleoPs2() override { descarregar_jogo(); }

    InfoNucleo info() const override { return {"ps2", "RH-Emu S6 (EE, VUs e IOP traduzidos, HLE)", "iso|chd|cso|elf"}; }

    bool carregar_jogo(const std::string& caminho, std::string& erro) override {
        descarregar_jogo();
        caminho_ = primeiro_ = caminho;
        p_ = std::make_unique<ps2::Ps2>();
        p_->gs.ot = &op_.ot;
        op_.ot.pulo.esquecer();
        if (!iniciar(erro)) return p_.reset(), false;
        aberto_ = true;
        return true;
    }
    void descarregar_jogo() override {
        aberto_ = false;
        refeita_.reset();
        if (p_) p_->fechar();
        p_.reset();
        disco_.reset(), novo_.reset(), tampa_ = 0;
        som_.clear(), texto_.clear();
    }
    InfoAV av() const override {
        InfoAV a;
        a.fps = p_ ? p_->fps() : 59.94;
        a.taxa_audio = 48000;
        a.largura = 640, a.altura = 448;
        a.largura_max = 1920, a.altura_max = 1080;
        a.proporcao = 4.f / 3.f;
        return a;
    }
    void ligar_medidor(Medidor* m) override {
        medidor_ = m;
        if (!m) return;
        m->definir_partes({"EE", "VU1+GS", "espera", "video", "audio"});
        parte_cpu_ = m->indice("EE"), parte_vu_ = m->indice("VU1+GS"), parte_espera_ = m->indice("espera"), parte_video_ = m->indice("video"), parte_audio_ = m->indice("audio");
    }
    unsigned portas() const override { return 2; }   // Prompt 4 (D-500)
    void vibracao(unsigned j, float& forte, float& fraco) override {   // Prompt 4 (D-504): o padman (HLE) ou o SIO2, o maior
        forte = fraco = 0;
        if (!aberto_ || !p_ || j > 1) return;
        forte = std::max(p_->motor[j][1], p_->iop.sio2.motor[j][1]) / 255.0f;
        fraco = (p_->motor[j][0] | p_->iop.sio2.motor[j][0]) ? 1.0f : 0.0f;
    }
    void definir_entrada(const Entrada& en) override {
        if (!p_) return;
        static constexpr std::pair<int, int> kBotoes[] = {
            {BotaoSelect, 0}, {BotaoL3, 1}, {BotaoR3, 2}, {BotaoStart, 3}, {BotaoCima, 4}, {BotaoDireita, 5}, {BotaoBaixo, 6}, {BotaoEsquerda, 7},
            {BotaoL2, 8}, {BotaoR2, 9}, {BotaoL, 10}, {BotaoR, 11}, {BotaoX, 12}, {BotaoA, 13}, {BotaoB, 14}, {BotaoY, 15},
        };
        for (int k = 0; k < 2; k++) {
            const EntradaJogador& j = en.jogador[k];
            const uint32_t b = sem_opostas(j.botoes);
            uint32_t v = 0xFFFF;
            for (const auto& [de_, para_] : kBotoes)
                if (b >> de_ & 1) v &= ~(1u << para_);
            p_->botoes[k] = v;
            const auto e = [](int x) { return (uint8_t)std::clamp((x >> 8) + 128, 0, 255); };
            p_->eixos[k][0] = e(j.analogico[1][0]), p_->eixos[k][1] = e(j.analogico[1][1]);   // o direito vem primeiro
            p_->eixos[k][2] = e(j.analogico[0][0]), p_->eixos[k][3] = e(j.analogico[0][1]);
            if (k && b) p_->controle2 = true;   // o segundo controle aparece quando alguém mexe nele
        }
    }
    // D-387: a troca de disco. Enquanto a conta corre, a tampa está aberta.
    bool por_disco(const std::string& caminho, std::string& erro, bool ja) override {
        auto d = std::make_unique<leitor::Disco>();
        if (!aberto_ || !disco_) return erro = "não há disco para trocar", false;
        if (!d->abrir(caminho, erro) || !d->iso(erro)) return false;
        novo_ = std::move(d), caminho_ = caminho;
        if (ja) return fechar_tampa(), true;
        p_->arq.disco = nullptr;
        p_->abrir_tampa();
        tampa_ = kQuadrosTampa;
        return true;
    }
    void fechar_tampa() {
        tampa_ = 0;
        refeita_.reset();   // ela lê o disco de antes
        if (novo_) disco_ = std::move(novo_);
        p_->arq.disco = disco_.get();
        p_->fechar_tampa();
    }

    void rodar_quadro(Saida& s) override {
        if (!aberto_) return;
        if (tampa_ && !--tampa_) fechar_tampa();
        const ps2::Ps2::Tempos t0 = p_->tempos();
        {
            Medidor::Trecho t(medidor_, parte_cpu_);
            if (op_.ot.cpu.valer()) acertar_cpu();
            p_->ajuste.disco_rapido = op_.ot.disco;
            if (!p_->acabou()) p_->quadro(), quadros_++;
        }
        const ps2::Ps2::Tempos t1 = p_->tempos();
        if (medidor_) {
            // Sem a thread, a VU1 e o GS correm dentro do EE: saem da conta dele.
            const double vu = t1.vu_ms - t0.vu_ms, esp = t1.espera_ms - t0.espera_ms;
            medidor_->somar(parte_vu_, vu), medidor_->somar(parte_espera_, esp);
            medidor_->somar(parte_cpu_, -(p_->com_thread() ? esp : vu));
        }
        const bool repete = p_->tela_repete() && !tela_.pixels.empty();
        if (!repete) p_->tela(tela_);
        const ps2::TelaGs& t = rede_ligada_ ? vigiar() : tela_;
        entregar(s, repete && &t == &tela_ && dada_ ? nullptr : t.pixels.data(), t.largura, t.altura, (size_t)t.largura * 4);
        dada_ = &t == &tela_;
        som_.swap(p_->spu.som());
        p_->spu.som().clear();
        entregar_som(s);
    }
    void reiniciar() override {
        std::string e;
        novo_.reset(), tampa_ = 0;
        if (!aberto_ || iniciar(e)) return;
        if (caminho_ != primeiro_) {   // o disco 2 pode não ter programa: volta o primeiro
            const std::string este = caminho_;
            anotar("Reiniciar pelo disco %s: %s; volta o primeiro", caminho_.c_str(), e.c_str());
            caminho_ = primeiro_;
            if (iniciar(e)) return void(por_disco(este, e, true));
        }
        erro_ = e;
    }
    bool salvar_estado(std::vector<uint8_t>& d) override {
        if (!aberto_ || p_->acabou() || p_->diferenca()) return false;
        d.assign({'R', 'H', 'P', '2', 1, 0, 0, 0});
        d.reserve(24u << 20);
        Arq a;
        a.s = &d;
        std::string jogo = identidade();
        a.v(jogo), p_->estado(a);
        return true;
    }
    bool carregar_estado(std::span<const uint8_t> d) override {
        if (!aberto_ || d.size() < 8 || std::memcmp(d.data(), "RHP2\1", 5)) return false;
        std::vector<uint8_t> antes;
        const bool ha = salvar_estado(antes);
        if (ler_estado(d)) return true;
        if (ha) ler_estado(antes);
        return false;
    }

    void definir_opcao(const std::string& k, const std::string& v) override {
        bool refazer = false;
        if (op_.definir(k, v, refazer)) {
            if (p_ && refazer) p_->configurar(op_);
        } else if (k == "video3d") {
            video3d_ = v;
            if (p_) escolher_video(), rede_.recomecar();
        } else if (k == "rede_imagem") {
            rede_ligada_ = v == "1";
        } else if (k == "teste") {
            teste_ = v == "1" || v == "sim";
        } else if (k == "video_thread" || k == "video_desenho" || k == "video_metade") {   // D-443: o GS pinta noutra thread (0 = na mesma); video_desenho=0: só para medir
            (k == "video_thread" ? video_thread_ : k == "video_metade" ? video_metade_ : video_desenho_) = v != "0";
            if (p_) aplicar(), escolher_video();
        } else if (k == "ciclos_ee" || k == "vu_thread" || k == "prender_vu") {
            linha_[k] = v;
            if (p_) aplicar();
        }
    }
    bool ficou_no_processador() override { return std::exchange(gravar_, false); }
    std::map<std::string, uint32_t> clocks() const override {
        if (!p_) return {};
        return {{"cpu", perfil_.clock_cpu}, {"gpu", perfil_.clock_gpu}, {"mem", perfil_.clock_mem}};
    }
    // S7 (D-114): o programa principal do disco, que já está na RAM. Os das VUs e os módulos do IOP o jogo carrega jogando.
    void partes_de_codigo(std::vector<jit::ParteCodigo>& v) override {
        if (!p_ || p_->ee.arquivo.empty()) return;
        jit::ParteCodigo p = p_->ee.parte("EE", p_->tradutor_ee());
        p.opcoes.so_rom = false;
        p.opcoes.faixas = faixas_, p.entradas = entradas_;
        v.push_back(std::move(p));
    }

    std::vector<TrechoMemoria> memoria_conquistas() override {
        if (!p_) return {};
        return {{0, ps2::kRam, p_->ram()}, {0x2000000, 0x4000, p_->rapida()}};
    }

    std::string status() const override {
        if (!p_) return {};
        if (teste_) return texto_;
        std::string s;
        const std::pair<const char*, const CpuTraduzida*> cpus[] = {{"EE", &p_->ee}, {"VU0", &p_->vu0}, {"VU1", &p_->vu1}, {"IOP", &p_->iop.cpu()}};
        for (const auto& [n, c] : cpus) s += std::string(n) + ": " + c->status();
        s += std::string("GS: ") + p_->gs.desenhista().nome() + (p_->com_thread() ? ", VU1 e GS na thread deles" : "");
        if (const std::string t = p_->gs.desenhista().texto(); !t.empty()) s += "; " + t;
        s += "\n";
        s += p_->gs.descrever() + "\n";
        if (tela_.pixels.empty() || tela_.preta()) s += "Tela preta. " + p_->situacao() + "\n" + p_->iop.situacao() + "\n";
        if (!serial_.empty()) s += "Jogo " + serial_ + ", perfil: " + perfil_.de + " (EE a " + std::to_string(p_->ajuste.ciclos_ee) + "%)\n";
        if (!p_->diario().empty()) s += "O que o jogo pediu e falta:\n" + p_->diario();
        if (!p_->iop.diario().empty()) s += "No IOP:\n" + p_->iop.diario();
        return s;
    }
    std::string parada() const override {
        if (!p_) return {};
        if (p_->diferenca()) return p_->relatorio();
        if (!erro_.empty()) return erro_;
        return p_->acabou() && !teste_ ? motivo() : std::string();
    }
    TipoParada tipo_parada() const override {
        if (!p_ || p_->diferenca()) return TipoParada::Diferenca;
        return erro_.empty() && p_->fim() == ps2::Ps2::Fim::Saiu ? TipoParada::Saiu : TipoParada::Parou;
    }

private:
    std::string motivo() const { return p_->motivo().empty() ? "o console do PS2 parou" : p_->motivo(); }
    std::string identidade() const { return serial_1_.empty() ? para(de(primeiro_).stem()) : serial_1_; }   // a do disco com que o jogo abriu
    bool ler_estado(std::span<const uint8_t> d) {
        Arq a;
        a.lendo = true, a.p = d.data() + 8, a.fim = d.data() + d.size();
        std::string jogo;
        a.v(jogo);
        if (!a.ok || jogo != identidade()) return false;
        if (tampa_) fechar_tampa();
        p_->estado(a);
        erro_.clear();
        rede_.recomecar();
        return a.ok && a.p == a.fim;
    }
    bool iniciar(std::string& erro) {
        ps2::Ps2& p = *p_;
        erro_.clear(), texto_.clear();
        std::vector<uint8_t> elf;
        std::string nome;
        const std::string ext = leitor::maiusculas(para(de(caminho_).extension()));
        serial_.clear();
        refeita_.reset(), preso_ = {}, quadros_ = 0;
        p.fechar();
        p.arq.disco = nullptr;
        if (ext == ".ELF") {
            if (!ler_arquivo(caminho_, elf, erro)) return false;
            p.arq.pasta_host = para(de(caminho_).parent_path());
            nome = "host0:" + para(de(caminho_).filename());
        } else {
            disco_ = std::make_unique<leitor::Disco>();
            if (!disco_->abrir(caminho_, erro) || !disco_->iso(erro)) return false;
            leitor::Disco::Arquivo a;
            std::vector<uint8_t> cnf;
            if (!disco_->achar("SYSTEM.CNF", a) || !disco_->ler_arquivo(a, cnf, 4096)) return erro = "o disco não tem SYSTEM.CNF: não é um jogo de PS2", false;
            nome = programa(std::string(cnf.begin(), cnf.end()));
            if (nome.empty()) return erro = "o SYSTEM.CNF do disco não diz o programa (BOOT2): não é um jogo de PS2", false;
            if (!disco_->achar(nome.substr(nome.find(':') + 1), a) || !disco_->ler_arquivo(a, elf)) return erro = "o programa do jogo (" + nome + ") não está no disco", false;
            serial_ = serial(a.caminho);
            p.arq.disco = disco_.get();
        }
        if (caminho_ == primeiro_) serial_1_ = serial_;
        std::error_code ec;
        p.arq.pasta_mc = pastas_.saves + "/ps2/cartao";
        fs::create_directories(de(p.arq.pasta_mc), ec);
        abrir_bios(p.arq.bios);
        std::string pasta = serial_.empty() ? para(de(caminho_).stem()) : serial_;
        for (char& ch : pasta)
            if (!std::isalnum((unsigned char)ch) && ch != '-') ch = '_';
        arq_perfil_ = para(de(pastas_.dados).parent_path()) + "/config/ps2/" + pasta + ".conf";
        aplicar();
        p.abrir_caches(op_, "ps2-" + pasta);
        p.configurar(op_);
        p.reiniciar();
        p.texto = [this](const std::string& s) {
            texto_ += s;
            if (texto_.size() > 1u << 16) texto_.erase(0, texto_.size() - (1u << 15));
        };
        escolher_video();
        rede_.recomecar(), log_s_ = 0, log_n_ = 0, gravar_ = false, tela_ = {}, conta_ = {};
        if (!p.carregar_elf(elf, nome, {}, erro)) return false;
        nome_elf_ = nome;
        elf_ = elf;
        faixas_.clear(), entradas_.clear();
        if (op_.so_mapa) {
            const auto w = [&](size_t o) { uint32_t x = 0; if (o + 4 <= elf.size()) std::memcpy(&x, &elf[o], 4); return x; };
            entradas_.push_back(w(24));
            for (uint32_t k = 0, o = w(28); k < (w(44) & 0xFFFF); k++, o += w(40) >> 16) {
                const uint32_t de = w(o + 4), para = w(o + 8), n = w(o + 16);
                if (w(o) != 1 || !n || de + (uint64_t)n > elf.size() || !(w(o + 24) & 1)) continue;   // só o que tem código
                faixas_.push_back({para, para + n});
                jit::achar_funcoes(jit::Cara::Mips, elf.data() + de, n, para, entradas_);
            }
        }
        return true;
    }
    void aplicar() {
        perfil_ = ps2::perfil_de_fabrica(serial_);
        MapaAjustes m;
        std::string e;
        if (std::error_code ec; !arq_perfil_.empty() && fs::is_regular_file(de(arq_perfil_), ec)) {
            if (ler_ajustes_arquivo(arq_perfil_, m, e)) ps2::aplicar_perfil(perfil_, m);
        }
        const std::string de_onde = perfil_.de;
        ps2::aplicar_perfil(perfil_, linha_);
        perfil_.de = de_onde;
        acertar_cpu(), p_->ajuste.prender_vu = perfil_.prender_vu, p_->ajuste.vu_thread = perfil_.vu_thread;
        p_->ajuste.video_thread = video_thread_ && !op_.comparar && !op_.so_mapa, p_->ajuste.video_desenho = video_desenho_, p_->ajuste.video_metade = video_metade_;
    }
    // D-477: a velocidade do EE do perfil do jogo, vezes a que o dono escolheu.
    void acertar_cpu() { p_->ajuste.ciclos_ee = std::max(perfil_.ciclos_ee * 8 / op_.ot.cpu.oitavos, 25u); }
    void escolher_video() { por_desenhista(video3d_ != "processador"); }
    void por_desenhista(bool placa) {
        std::unique_ptr<ps2::Desenhista> d;
        if (placa) d = ps2::desenhista_gpu();
        p_->trocar_desenhista(d ? std::move(d) : ps2::desenhista_software());
    }
    const char* caminho_do_desenho() const { return p_->gs.desenhista().pela_placa() ? "placa" : "processador"; }
    // A rede de segurança (D-438) e as linhas do log dos primeiros 30 s (D-439). Devolve a imagem que vai para a tela.
    const ps2::TelaGs& vigiar() {
        const auto agora = std::chrono::steady_clock::now();
        const double real = quando_.time_since_epoch().count() ? std::chrono::duration<double>(agora - quando_).count() : 0;
        const double s = std::max(1 / p_->fps(), std::min(real, 0.25));   // um jogo lento conta pelo relógio; a pausa não conta
        quando_ = agora;
        const bool preta = tela_.preta();
        const uint64_t prim = p_->gs.primitivas, cop = p_->gs.copias;
        const bool desenhou = prim != prim_ || cop != cop_;
        prim_ = prim, cop_ = cop;
        const uint64_t h = preta || !rede_.provando() ? 0 : xxh3(tela_.pixels.data(), tela_.pixels.size() * 4);
        switch (rede_.quadro(preta, desenhou, h, p_->gs.desenhista().pela_placa(), s)) {
            case RedeImagem::Nada: break;
            case RedeImagem::Processador:
                por_desenhista(false);
                anotar("PS2: 5 s de tela preta pela placa, com o jogo desenhando: o desenho passou para o processador.");
                avisar_dono("Tela preta pela placa: desenhando agora pelo processador");
                break;
            case RedeImagem::Placa:
                por_desenhista(true);
                anotar("PS2: a imagem apareceu pelo processador; provando a placa de novo.");
                break;
            case RedeImagem::Gravar:
                video3d_ = "processador", gravar_ = true;
                anotar("PS2: a imagem só aparece pelo processador: este jogo fica nele.");
                break;
            case RedeImagem::Desenho:
                anotar("PS2: 5 s de tela preta também pelo processador: mostrando o desenho mais novo do jogo no lugar da tela. %s", p_->gs.descrever().c_str());
                avisar_dono("Sem imagem do jogo: mostrando o último desenho dele. Mande uma foto");
                break;
            case RedeImagem::Avisar:
                avisar_dono("O jogo está rodando, mas nenhuma imagem chegou à tela ainda");
                break;
        }
        olhar_preso(preta, s);
        bool desenho = false;
        if (preta && rede_.mostrar_desenho()) desenho = p_->tela_do_desenho(desenho_);
        if (log_n_ < 30) {
            conta_.quadros++, conta_.pretos += preta, log_s_ += s;
            if (log_s_ >= log_n_ + 1) {
                log_n_ = std::min(30, (int)log_s_);
                anotar("PS2 %d s: %s | mostrou %s, %ux%u, %s (%u de %u quadros pretos) | %s | +%llu primitivas, +%llu imagens", log_n_, caminho_do_desenho(),
                       desenho ? "o desenho mais novo" : tela_.ligada ? "a tela do jogo" : "nada: tela desligada pelo jogo", desenho ? desenho_.largura : tela_.largura, desenho ? desenho_.altura : tela_.altura,
                       desenho ? "com imagem" : preta ? "TODA PRETA" : "com imagem", conta_.pretos, conta_.quadros, p_->gs.descrever().c_str(),
                       (unsigned long long)(prim - conta_.prim), (unsigned long long)(cop - conta_.cop));
                if (preta && (log_n_ == 5 || log_n_ == 15 || log_n_ == 30)) {
                    anotar("PS2: %s", p_->situacao().c_str()), anotar("PS2: %s", p_->iop.situacao().c_str());
                    const std::string onde = p_->onde_gira();   // uma linha de log por linha
                    for (size_t a = 0, b; a < onde.size(); a = b + 1) b = std::min(onde.find('\n', a), onde.size()), anotar("PS2: %s", onde.substr(a, b - a).c_str());
                    std::string fim = texto_.substr(texto_.size() - std::min<size_t>(texto_.size(), 300));
                    for (char& c : fim) if ((unsigned char)c < 32) c = ' ';
                    anotar("PS2: o jogo escreveu: %s", fim.empty() ? "nada" : fim.c_str());
                }
                conta_ = {0, 0, prim, cop};
            }
        }
        return desenho ? desenho_ : tela_;
    }
    // ---- o jogo preso antes da imagem (D-627 a D-632)
    // O mesmo texto com dois nomes: o segundo é o que o "Pegar do console" do RH Transfer já lista (comparacao-*.txt), sem mudar o pack.
    static constexpr const char* kPreso[] = {"ps2-preso.txt", "comparacao-ps2-preso.txt"};
    void gravar_preso() {
        std::string t = preso_.texto;
        std::string topo = preso_.parada + p_->texto_interrompidos();   // D-684: o que parou e os que não voltaram vêm primeiro
        if (!topo.empty()) topo += '\n';
        if (t.size() + topo.size() > ps2::kMaxTexto) t.resize(ps2::kMaxTexto - std::min(topo.size(), ps2::kMaxTexto)), t += "\n";
        t.insert(std::min(t.find('\n'), t.size() - 1) + 1, topo);
        if (const std::string i = p_->texto_isca(); !i.empty()) t += "\n== O que o jogo fez na página reservada depois da saída de segurança\n" + i;
        t += preso_.leituras.empty() && refeita_ ? std::string("\n(as primeiras leituras desde a partida ainda estavam sendo refeitas)\n") : preso_.leituras;
        if (t.size() > ps2::kMaxPreso) t.resize(ps2::kMaxPreso);
        std::string erro;
        for (const char* n : kPreso)
            if (!gravar_atomico(para(de(pastas_.dados).parent_path()) + "/" + n, std::vector<uint8_t>(t.begin(), t.end()), erro)) anotar("PS2: não gravei o ps2-preso.txt: %s", erro.c_str());
    }
    std::string cabeca_preso(const std::string& linha) const {
        std::string c = "RH-Emu, PS2: " + linha + "\nJogo " + (serial_.empty() ? "sem serial" : serial_) + "; " + ps2::descrever_elf(elf_);
        return preso_.antes.empty() ? c : c + "Antes, nesta partida:\n" + preso_.antes;
    }
    void situacao_preso(const std::string& linha, const char* motivo) {   // o resto do arquivo, sem um laço do programa para mostrar
        ps2::Laco l;
        l.motivo = motivo;
        preso_.texto = p_->texto_preso(cabeca_preso(linha), l);
    }
    void olhar_preso(bool preta, double s) {
        // O que o jogo pediu e o sistema não tem só aparecia no status.
        for (auto [d, n, nome] : {std::tuple<const std::string*, size_t*, const char*>{&p_->diario(), &preso_.diario, "falta"}, {&p_->iop.diario(), &preso_.diario_iop, "falta no IOP"}})
            for (*n = std::min(*n, d->size()); *n < d->size();) {
                const size_t f = std::min(d->find('\n', *n), d->size());
                anotar("PS2: %s: %s", nome, d->substr(*n, f - *n).c_str()), *n = f + 1;
            }
        if (p_->preso_mudou()) {   // um tratador ou uma função do jogo não voltou e foi interrompido (D-680)
            if (!preso_.do_laco) situacao_preso("o que não voltou foi interrompido; detalhes abaixo", "interrompido");
            gravar_preso();
        }
        if ((p_->acabou() || p_->diferenca()) && preso_.parada.empty()) {   // toda parada também deixa o arquivo
            const std::string t = p_->diferenca() ? "diferença entre o tradutor e o interpretador" : motivo();
            preso_.parada = "\n== O jogo parou no quadro " + std::to_string(quadros_) + "\n" + t + "\n";
            situacao_preso(t, "o jogo parou"), gravar_preso();
            anotar("PS2: %s; detalhes em ps2-preso.txt", t.c_str());
        }
        preso_.preto = preta ? preso_.preto + s : 0, preso_.viu |= !preta;
        if (!preta) preso_.vez = 0;
        if (refeita_) refazer_partida();
        if (p_->isca_mudou()) {
            const std::string t = p_->texto_isca();
            size_t k = 0;
            for (size_t a = 0, b; a < t.size(); a = b + 1, k++)
                if (b = t.find('\n', a), k >= preso_.isca) anotar("PS2: página reservada:%s", t.substr(a + 1, b - a - 1).c_str());
            preso_.isca = k, gravar_preso();
        }
        static constexpr double kQuando[] = {3, 5, 8, 12, 20, 30, 60};
        if (preso_.vez >= std::size(kQuando) || preso_.preto < kQuando[preso_.vez] || preso_.tentativas >= 14 || p_->acabou() || p_->diferenca() || p_->saidas() >= 4) return;
        preso_.vez++;
        const ps2::Laco l = p_->procurar_laco(preso_.tentativas++ ? 8000000 : 3000000);
        const bool parado = !l.fechado && !preso_.viu && preso_.vez == 5 && preso_.texto.empty();
        if (!l.fechado && !parado) return;
        if (l.fechado && preso_.pc == l.ini) return;   // o mesmo de antes, sem saída por aqui
        std::string linha = l.fechado ? "laço sem saída em " + hex(l.ini) : "20 s sem imagem, e não é um laço sem saída: " + l.motivo;
        const ps2::Laco::Chamada* c = l.busca();
        if (!c && !l.chamadas.empty()) c = &l.chamadas[0];
        if (c) linha += "; chama " + hex(c->f) + " com a1 " + hex(c->a[1]) + " e recebe " + hex(c->v0);
        anotar("PS2: %s; detalhes em ps2-preso.txt", linha.c_str());
        const std::string cabeca = cabeca_preso(linha);
        preso_.antes += "  " + linha + "\n", preso_.pc = l.fechado ? l.ini : 0;
        preso_.texto = p_->texto_preso(cabeca, l), preso_.do_laco = true;
        if (l.fechado && p_->soltar(l)) {
            anotar("PS2: o laço procura no kernel do console algo que não há aqui: saída de segurança, com a página reservada 80078000");
            preso_.texto.insert(preso_.texto.find('\n') + 1, "Saída de segurança usada: a busca do jogo recebeu a página reservada 80078000.\n"), preso_.vez = 0, preso_.preto = 0;
        }
        gravar_preso();
        if (!refeita_ && preso_.leituras.empty()) comecar_refeita(l.fechado ? l.ini : ~0u);
    }
    static std::string hex(uint32_t v) { char b[12]; return std::snprintf(b, sizeof b, "%08x", v), b; }
    // A partida do jogo outra vez, num console à parte e sem tela, só com o interpretador, para saber o que ele leu do kernel, da ROM, dos
    // chips e do COP0 antes de se prender: no jogo de verdade observar isso não custa nada (D-630). Um pedaço por quadro.
    struct Refeita { OpcoesCpu op; ps2::Olheiro olho; ps2::Ps2 p; };
    void comecar_refeita(uint32_t alvo) {
        auto r = std::make_unique<Refeita>();
        r->op.motor = jit::Motor::Referencia;
        r->olho.alvo = alvo;
        r->p.calado = true, r->p.interpretador = &r->olho, r->p.gs.ot = &r->op.ot;
        r->p.ajuste = p_->ajuste, r->p.ajuste.vu_thread = r->p.ajuste.video_thread = r->p.ajuste.video_desenho = false;
        r->p.arq.disco = disco_.get(), r->p.arq.bios = p_->arq.bios;
        r->p.configurar(r->op), r->p.reiniciar(), r->p.trocar_desenhista(ps2::desenhista_software());
        std::string erro;
        if (r->p.carregar_elf(elf_, nome_elf_, {}, erro)) refeita_ = std::move(r);
    }
    void refazer_partida() {
        Refeita& r = *refeita_;
        const uint64_t de = r.olho.passos;
        for (int k = 0; k < 64 && r.olho.passos - de < 400000 && !r.olho.chegou && !r.p.acabou(); k++) r.p.rodar(r.p.agora() + 100000);
        if (!r.olho.chegou && !r.p.acabou() && r.olho.passos < 40000000 && r.p.agora() < 20 * ps2::kEeHz) return;
        preso_.leituras = r.olho.lidas.texto();
        refeita_.reset();
        gravar_preso();
    }
    // BIOS do dono: qualquer arquivo de 4 MB com a tabela de módulos ("RESET"). Só leitura e só na memória.
    void abrir_bios(std::vector<uint8_t>& b) {
        b.clear();
        std::error_code ec;
        for (fs::directory_iterator i(de(pastas_.bios), ec), f; !ec && i != f; i.increment(ec)) {
            if (!i->is_regular_file(ec) || i->file_size(ec) != 4u << 20) continue;
            std::string e;
            if (!ler_arquivo(para(i->path()), b, e)) continue;
            static const char r[] = "RESET";
            if (std::search(b.begin(), b.end(), r, r + 6) != b.end()) return;
            b.clear();
        }
    }
    static std::string programa(const std::string& cnf) {
        size_t i = 0;
        while (i < cnf.size()) {
            const size_t f = std::min(cnf.find('\n', i), cnf.size());
            const std::string l = cnf.substr(i, f - i);
            i = f + 1;
            const size_t ig = l.find('=');
            if (ig == std::string::npos || leitor::maiusculas(leitor::aparar(l.substr(0, ig))) != "BOOT2") continue;
            std::string v = leitor::aparar(l.substr(ig + 1));
            return v.substr(0, v.find(' '));
        }
        return {};
    }
    static std::string serial(std::string b) {   // "SLUS_203.12" -> "SLUS-20312"
        b = b.substr(b.find_last_of("/\\") + 1);
        std::string r;
        for (const char c : b) if (c == '_') r += '-'; else if (std::isalnum((unsigned char)c) || c == '-') r += c;
        return leitor::maiusculas(r);
    }

    Pastas pastas_;
    std::vector<std::pair<uint32_t, uint32_t>> faixas_;   // código do programa (Pré-converter)
    std::vector<uint32_t> entradas_;
    std::string caminho_, primeiro_, serial_, serial_1_, video3d_ = "auto", texto_, erro_, arq_perfil_;
    std::unique_ptr<leitor::Disco> disco_, novo_;   // novo_: entra quando a tampa fechar (D-387)
    int tampa_ = 0;                                 // quadros até lá
    std::unique_ptr<ps2::Ps2> p_;
    ps2::Perfil perfil_;
    MapaAjustes linha_;
    bool video_thread_ = g3d::FilaVideo::de_fabrica, video_desenho_ = true, video_metade_ = false;
    ps2::TelaGs tela_, desenho_;
    RedeImagem rede_;
    bool rede_ligada_ = false, gravar_ = false, dada_ = false;   // dada_: o último quadro entregue foi a tela do jogo
    std::chrono::steady_clock::time_point quando_{};
    std::vector<uint8_t> elf_;                      // o programa do disco e o nome dele
    std::string nome_elf_;
    struct { double preto = 0; bool viu = false; uint32_t vez = 0, tentativas = 0, pc = 0; size_t diario = 0, diario_iop = 0, isca = 0; std::string texto, leituras, antes, parada; bool do_laco = false; } preso_;
    uint64_t quadros_ = 0;
    std::unique_ptr<Refeita> refeita_;
    uint64_t prim_ = 0, cop_ = 0;
    double log_s_ = 0;
    int log_n_ = 0;
    struct { uint32_t quadros = 0, pretos = 0; uint64_t prim = 0, cop = 0; } conta_;
    bool aberto_ = false, teste_ = false;
    int parte_vu_ = -1, parte_espera_ = -1;
};
}  // namespace

std::unique_ptr<Core> criar_nucleo_ps2(const Pastas& p) { return std::make_unique<NucleoPs2>(p); }
}  // namespace rhemu
