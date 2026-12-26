// RH-Emu — PSP: som comprimido e vídeo dos jogos (sceMp3, sceAudiocodec, sceAtrac3plus, sceMpeg, scePsmf e scePsmfPlayer).
// O comportamento vem dos resultados do PSP de verdade no pspautotests; os decodificadores são o minimp3 (CC0), os ATRAC
// do FFmpeg (LGPL 2.1+), o edge264 (BSD-3), D-121, e o AAC-LC do FAAD2 (GPL 2 ou mais nova), D-390.
#pragma once
#include <deque>
#include <map>
#include <memory>
#include <vector>

#include "psp.hpp"

struct Atrac;
struct Aac;

namespace rhemu::psp {

// Cabeçalho de um quadro MP3. versao: 3 = MPEG-1, 2 = MPEG-2, 0 = MPEG-2.5.
struct CabMp3 {
    int versao = 0, camada = 0, kbps = 0, hz = 0, canais = 0, amostras = 0, bytes = 0;
    static bool ler(const uint8_t* b, CabMp3& c);   // falso = não é um cabeçalho completo de MP3 (camada III)
};
struct DecMp3 {
    std::vector<uint8_t> e;
    // Decodifica exatamente um quadro, sempre em estéreo intercalado. Sem dados do quadro anterior sai silêncio.
    void quadro(const uint8_t* d, const CabMp3& c, int16_t* sai);
    void zerar() { e.clear(); }
    void arq(Arq& a) { a.v(e); }
};
struct DecAtrac {
    DecAtrac() = default;
    ~DecAtrac() { fechar(); }
    DecAtrac(const DecAtrac&) = delete;
    DecAtrac& operator=(const DecAtrac&) = delete;
    uint8_t plus = 0, junto = 0;
    int canais = 0, bytes = 0;
    bool abrir(bool plus, int canais, int bytes, bool junto);
    void fechar();
    bool aberto() const { return d_ != nullptr; }
    int amostras() const { return plus ? 2048 : 1024; }
    // Um quadro; falso se os dados não prestam. `sai` pode ser nulo; `n_canais` é o que sai (1 ou 2, intercalado).
    bool quadro(const uint8_t* dados, int16_t* sai, int n_canais);
    void arq(Arq& a);

private:
    ::Atrac* d_ = nullptr;
    std::deque<std::vector<uint8_t>> ultimos_;   // para o estado salvo: reabre e decodifica de novo os últimos quadros
};

// AAC-LC: quadros de 1024 amostras, sempre em estéreo intercalado.
struct DecAac {
    DecAac() = default;
    ~DecAac() { fechar(); }
    DecAac(const DecAac&) = delete;
    DecAac& operator=(const DecAac&) = delete;
    DecAac(DecAac&& o) noexcept { *this = std::move(o); }
    DecAac& operator=(DecAac&& o) noexcept {
        std::swap(hz, o.hz), std::swap(canais, o.canais), std::swap(quadros, o.quadros), std::swap(d_, o.d_), std::swap(ultimo_, o.ultimo_);
        return std::swap(semente_, o.semente_), *this;
    }
    int hz = 0, canais = 0;
    uint32_t quadros = 0;           // decodificados desde que abriu
    bool abrir(int hz, int canais);
    void fechar();
    bool aberto() const { return d_ != nullptr; }
    // Um quadro sem cabeçalho ADTS: devolve quantos bytes ele tinha, ou 0 se os dados não prestam. `sai` pode ser nulo.
    int quadro(const uint8_t* d, size_t n, int16_t* sai);
    void arq(Arq& a);

private:
    ::Aac* d_ = nullptr;
    std::vector<uint8_t> ultimo_;   // para o estado salvo
    uint32_t semente_[2] = {};
};
int cab_adts(const uint8_t* b, size_t n, int& quadro);

struct TocaAac {     // sceAac
    uint8_t usado = 0;
    uint64_t ini = 0, fim = 0, fonte = 0, posto = 0, lido = 0;      // `posto` e `lido`: bytes que entraram no anel e que saíram dele
    uint32_t buf = 0, tam = 0, pcm = 0, tam_pcm = 0, saida = 0, soma = 0;
    int hz = 0;
    int32_t laco = -1;
    DecAac dec;
    void arq(Arq& a) { a.vs(usado, ini, fim, fonte, posto, lido, buf, tam, pcm, tam_pcm, saida, soma, hz, laco, dec); }
};

struct Mp3 {
    uint8_t usado = 0, com_dados = 0, pronto = 0, baixo = 0, saida = 0;
    uint64_t ini = 0, fim = 0;
    uint32_t buf = 0, tam = 0, pcm = 0, tam_pcm = 0;
    int32_t laco = -1;
    uint32_t soma = 0;
    uint64_t fonte = 0, tocando = 0;    // posição no arquivo do que falta pedir e do próximo quadro
    int64_t posto = 0, lido = 0;        // bytes no anel desde a última volta ao começo
    int versao = 0, kbps = 0, hz = 0, canais = 0, max = 0;
    DecMp3 dec;
    void arq(Arq& a) {
        a.vs(usado, com_dados, pronto, baixo, saida, ini, fim, buf, tam, pcm, tam_pcm, laco, soma, fonte, tocando, posto, lido, versao, kbps, hz,
             canais, max, dec);
    }
};

// Voz de ATRAC3 do sceSasCore: lê os quadros direto do contexto do sceAtrac, que o jogo mexe.
struct VozAtrac {
    uint32_t ctx = 0, p = 0, resta = 0, bloco = 0;
    uint8_t lendo = 0, fim = 0, morta = 0;
    std::vector<uint8_t> meio;          // começo de um quadro que continua no pedaço seguinte
    std::vector<int16_t> som;
    uint32_t pos = 0;
    DecAtrac dec;
    void fechar() { dec.fechar(), som.clear(), meio.clear(), ctx = pos = 0, lendo = fim = morta = 0; }
    void arq(Arq& a) { a.vs(ctx, p, resta, bloco, lendo, fim, morta, meio, som, pos, dec); }
    // A próxima amostra; `acabou` quando o fluxo terminou de vez.
    int proxima(Psp& psp, bool& acabou);
};

struct Video;
struct Midia {
    Midia();
    ~Midia();
    // sceMp3
    uint8_t mp3_ligado = 0;
    Mp3 mp3[2];
    // sceAudiocodec: um decodificador por contexto do jogo
    struct Codec { DecMp3 mp3; DecAtrac at; DecAac aac; uint8_t comecou = 0; void arq(Arq& a) { a.vs(mp3, at, aac, comecou); } };
    std::map<uint32_t, Codec> codec;
    std::vector<TocaAac> aac;       // sceAac
    // sceAtrac3plus: o estado de cada número fica na memória do PSP, onde o jogo e o sceSas o leem
    uint32_t at_tipo[6] = {0x1000, 0x1000, 0x1001, 0x1001};
    uint8_t at_usado[6] = {}, at_canais[6] = {2, 2, 2, 2, 2, 2};
    DecAtrac at[6];
    VozAtrac voz[32];
    std::unique_ptr<Video> video;
    void arq(Psp& p, Arq& a);
};

constexpr uint32_t kCtxAtrac = 0x08020000;      // 6 contextos de 256 bytes, na memória do sistema
int16_t para_s16(float x);
// Devolve `v` depois de `us` microssegundos, com a thread esperando (as outras rodam, como no PSP, onde quem decodifica é o Media Engine).
void devolver(Psp& p, uint32_t v, uint32_t us);
void registrar_midia(Psp&);
void registrar_atrac(Psp&);
void registrar_aac(Psp&);
void registrar_videos(Psp&);

}  // namespace rhemu::psp
