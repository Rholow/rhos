// RH-Emu — patches de fã na memória (Prompt 4, D-508 a D-510). Ver rhemu/remendos.hpp.
// Os formatos seguem as especificações públicas: IPS, BPS e UPS (as do byuu/Near), VCDIFF (RFC 3284, com o Adler-32 de
// janela do xdelta3) e PPF 1, 2 e 3 (a do Icarus/Paradox). Código nosso.
#include "rhemu/remendos.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <map>
#include <mutex>

#include "leitor/imagem.hpp"
#include "rhemu/util.hpp"

namespace rhemu::remendos {

namespace {
uint32_t crc32(const uint8_t* d, size_t n) {
  static const auto tab = [] {
    std::array<uint32_t, 256> t{};
    for (uint32_t i = 0; i < 256; i++) {
      uint32_t c = i;
      for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      t[i] = c;
    }
    return t;
  }();
  uint32_t c = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; i++) c = tab[(c ^ d[i]) & 255] ^ (c >> 8);
  return c ^ 0xFFFFFFFFu;
}
uint32_t le32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24; }
uint64_t le64(const uint8_t* p) { return le32(p) | static_cast<uint64_t>(le32(p + 4)) << 32; }
std::string hex8(uint32_t v) {
  char b[9];
  std::snprintf(b, sizeof b, "%08X", v);
  return b;
}

// O número de tamanho variável do BPS e do UPS.
bool num(const std::vector<uint8_t>& p, size_t& i, size_t fim, uint64_t& v) {
  v = 0;
  uint64_t s = 1;
  while (i < fim) {
    const uint8_t x = p[i++];
    v += (x & 0x7F) * s;
    if (x & 0x80) return true;
    if (s > (1ull << 50)) return false;
    s <<= 7;
    v += s;
  }
  return false;
}
// O do VCDIFF: base 128, o mais alto primeiro, bit 7 = continua.
bool vint(const std::vector<uint8_t>& p, size_t& i, size_t fim, uint64_t& v) {
  v = 0;
  for (int k = 0; k < 10 && i < fim; k++) {
    const uint8_t x = p[i++];
    v = v << 7 | (x & 0x7F);
    if (!(x & 0x80)) return true;
  }
  return false;
}
uint32_t adler32(const uint8_t* d, size_t n, uint32_t a = 1) {
  uint32_t s1 = a & 0xFFFF, s2 = a >> 16;
  for (size_t i = 0; i < n; i++) s1 = (s1 + d[i]) % 65521, s2 = (s2 + s1) % 65521;
  return s2 << 16 | s1;
}

// Para onde vai o que um patch manda: a ROM inteira (vetor) ou os trechos por cima do disco.
struct Saida {
  virtual ~Saida() = default;
  virtual uint64_t feito() const = 0;
  virtual uint64_t tam_fonte() const = 0;
  virtual bool fonte(uint64_t de, uint64_t n) = 0;        // da fonte, na posição `de`
  virtual void novo(const uint8_t* d, uint64_t n) = 0;    // bytes que vêm no patch
  virtual bool meu(uint64_t de, uint64_t n) = 0;          // do que já saiu (pode encostar no que está saindo)
  virtual bool ler_meu(uint64_t de, uint8_t* d, size_t n) const = 0;
};

struct SaidaVetor final : Saida {
  const std::vector<uint8_t>& src;
  std::vector<uint8_t> out;
  explicit SaidaVetor(const std::vector<uint8_t>& s) : src(s) {}
  uint64_t feito() const override { return out.size(); }
  uint64_t tam_fonte() const override { return src.size(); }
  bool fonte(uint64_t de, uint64_t n) override {
    if (de > src.size() || n > src.size() - de) return false;
    out.insert(out.end(), src.begin() + static_cast<ptrdiff_t>(de), src.begin() + static_cast<ptrdiff_t>(de + n));
    return true;
  }
  void novo(const uint8_t* d, uint64_t n) override { out.insert(out.end(), d, d + n); }
  bool meu(uint64_t de, uint64_t n) override {
    if (de >= out.size()) return false;
    out.reserve(out.size() + n);
    for (uint64_t k = 0; k < n; k++) out.push_back(out[de + k]);
    return true;
  }
  bool ler_meu(uint64_t de, uint8_t* d, size_t n) const override {
    if (de > out.size() || n > out.size() - de) return false;
    std::memcpy(d, out.data() + de, n);
    return true;
  }
};

// Os trechos: da fonte (posição nela) ou novos (posição em `lit`).
struct Trecho {
  uint64_t ini, n;
  bool novo;
  uint64_t de;
};
class LeituraTrechos final : public Leitura {
 public:
  std::shared_ptr<const Leitura> src;
  std::vector<Trecho> t;
  std::vector<uint8_t> lit;
  uint64_t tam = 0;
  uint64_t tamanho() const override { return tam; }
  size_t ler(uint64_t pos, uint8_t* d, size_t n) const override {
    if (pos >= tam) return 0;
    n = static_cast<size_t>(std::min<uint64_t>(n, tam - pos));
    auto it = std::upper_bound(t.begin(), t.end(), pos, [](uint64_t p, const Trecho& x) { return p < x.ini; });
    if (it == t.begin()) return 0;
    --it;
    size_t feito = 0;
    for (; feito < n && it != t.end(); ++it) {
      const uint64_t dentro = pos + feito - it->ini;
      const size_t k = static_cast<size_t>(std::min<uint64_t>(n - feito, it->n - dentro));
      if (it->novo) {
        std::memcpy(d + feito, lit.data() + it->de + dentro, k);
      } else if (src->ler(it->de + dentro, d + feito, k) != k) {
        return feito;
      }
      feito += k;
    }
    return feito;
  }
  void por(const Trecho& x) {
    if (!x.n) return;
    if (!t.empty()) {
      Trecho& u = t.back();
      if (u.novo == x.novo && u.de + u.n == x.de) {
        u.n += x.n, tam += x.n;
        return;
      }
    }
    t.push_back({tam, x.n, x.novo, x.de});
    tam += x.n;
  }
};

struct SaidaTrechos final : Saida {
  std::shared_ptr<LeituraTrechos> r = std::make_shared<LeituraTrechos>();
  explicit SaidaTrechos(std::shared_ptr<const Leitura> s) { r->src = std::move(s); }
  uint64_t feito() const override { return r->tam; }
  uint64_t tam_fonte() const override { return r->src->tamanho(); }
  bool fonte(uint64_t de, uint64_t n) override {
    if (de > tam_fonte() || n > tam_fonte() - de) return false;
    r->por({0, n, false, de});
    return true;
  }
  void novo(const uint8_t* d, uint64_t n) override {
    const uint64_t o = r->lit.size();
    r->lit.insert(r->lit.end(), d, d + n);
    r->por({0, n, true, o});
  }
  bool meu(uint64_t de, uint64_t n) override {
    if (de >= r->tam) return false;
    if (de + n > r->tam) {   // encosta no que está saindo: repete o pedaço que já existe
      const uint64_t p = r->tam - de;
      std::vector<uint8_t> a(static_cast<size_t>(p)), b;
      if (!ler_meu(de, a.data(), a.size())) return false;
      b.reserve(static_cast<size_t>(n));
      for (uint64_t k = 0; k < n; k++) b.push_back(a[static_cast<size_t>(k % p)]);
      novo(b.data(), n);
      return true;
    }
    std::vector<Trecho> v;
    auto it = std::upper_bound(r->t.begin(), r->t.end(), de, [](uint64_t p, const Trecho& x) { return p < x.ini; });
    --it;
    for (uint64_t pos = de; pos < de + n; ++it) {
      const uint64_t dentro = pos - it->ini, k = std::min(de + n - pos, it->n - dentro);
      v.push_back({0, k, it->novo, it->de + dentro});
      pos += k;
    }
    for (const Trecho& x : v) r->por(x);
    return true;
  }
  bool ler_meu(uint64_t de, uint8_t* d, size_t n) const override { return r->ler(de, d, n) == n; }
};

// ---- VCDIFF (xdelta)
struct Codigo {
  uint8_t tipo[2], tam[2], modo[2];   // tipo: 0 nada, 1 ADD, 2 RUN, 3 COPY
};
const std::array<Codigo, 256>& tabela_padrao() {
  static const std::array<Codigo, 256> t = [] {
    std::array<Codigo, 256> x{};
    size_t k = 0;
    x[k++] = {{2, 0}, {0, 0}, {0, 0}};
    for (uint8_t s = 0; s <= 17; s++) x[k++] = {{1, 0}, {s, 0}, {0, 0}};
    for (uint8_t m = 0; m < 9; m++) {
      x[k++] = {{3, 0}, {0, 0}, {m, 0}};
      for (uint8_t s = 4; s <= 18; s++) x[k++] = {{3, 0}, {s, 0}, {m, 0}};
    }
    for (uint8_t m = 0; m < 6; m++)
      for (uint8_t a = 1; a <= 4; a++)
        for (uint8_t c = 4; c <= 6; c++) x[k++] = {{1, 3}, {a, c}, {0, m}};
    for (uint8_t m = 6; m < 9; m++)
      for (uint8_t a = 1; a <= 4; a++) x[k++] = {{1, 3}, {a, 4}, {0, m}};
    for (uint8_t m = 0; m < 9; m++) x[k++] = {{3, 1}, {4, 1}, {m, 0}};
    return x;
  }();
  return t;
}

bool vcdiff(const std::vector<uint8_t>& p, Saida& s, std::string& erro) {
  if (p.size() < 5 || p[0] != 0xD6 || p[1] != 0xC3 || p[2] != 0xC4) return erro = "não é um xdelta (VCDIFF)", false;
  const uint8_t hi = p[4];
  size_t i = 5;
  if (hi & 1) return erro = "xdelta com compressão secundária (refaça o patch com \"xdelta3 -S none\")", false;
  if (hi & 2) return erro = "xdelta com tabela de códigos própria", false;
  if (hi & 4) {
    uint64_t n = 0;
    if (!vint(p, i, p.size(), n) || n > p.size() - i) return erro = "xdelta cortado", false;
    i += static_cast<size_t>(n);
  }
  const auto& tab = tabela_padrao();
  while (i < p.size()) {
    const uint8_t wi = p[i++];
    uint64_t slen = 0, spos = 0, dlen = 0, tlen = 0, ld = 0, lins = 0, lend = 0;
    if ((wi & 3) == 3) return erro = "janela do xdelta com fonte dupla", false;
    const bool de_alvo = wi & 2;
    if ((wi & 3) && (!vint(p, i, p.size(), slen) || !vint(p, i, p.size(), spos))) return erro = "xdelta cortado", false;
    if (!vint(p, i, p.size(), dlen) || !vint(p, i, p.size(), tlen) || i >= p.size()) return erro = "xdelta cortado", false;
    if (p[i++]) return erro = "xdelta com compressão secundária (refaça o patch com \"xdelta3 -S none\")", false;
    if (!vint(p, i, p.size(), ld) || !vint(p, i, p.size(), lins) || !vint(p, i, p.size(), lend)) return erro = "xdelta cortado", false;
    uint32_t soma = 0;
    const bool com_soma = wi & 4;
    if (com_soma) {
      if (i + 4 > p.size()) return erro = "xdelta cortado", false;
      soma = static_cast<uint32_t>(p[i]) << 24 | p[i + 1] << 16 | p[i + 2] << 8 | p[i + 3];
      i += 4;
    }
    if (ld > p.size() - i || lins > p.size() - i - ld || lend > p.size() - i - ld - lins) return erro = "xdelta cortado", false;
    if (!de_alvo && (spos > s.tam_fonte() || slen > s.tam_fonte() - spos))
      return erro = "o xdelta pede um arquivo de origem maior (é para outra versão do jogo)", false;
    if (de_alvo && spos + slen > s.feito()) return erro = "xdelta estragado", false;
    const size_t dados = i, ins = dados + static_cast<size_t>(ld), ends = ins + static_cast<size_t>(lins), fim = ends + static_cast<size_t>(lend);
    const uint64_t inicio = s.feito();
    uint64_t perto[4] = {}, igual[768] = {}, feito = 0;
    size_t qual = 0, pd = dados, pi = ins, pe = ends;
    const auto fazer = [&](uint8_t tipo, uint64_t tam, uint8_t modo) -> bool {
      if (tipo == 1) {
        if (tam > ins - pd) return false;
        s.novo(&p[pd], tam), pd += static_cast<size_t>(tam);
      } else if (tipo == 2) {
        if (pd >= ins || tam > (1ull << 32)) return false;
        const std::vector<uint8_t> r(static_cast<size_t>(tam), p[pd++]);
        s.novo(r.data(), tam);
      } else if (tipo == 3) {
        const uint64_t aqui = slen + feito;
        uint64_t a = 0, x = 0;
        if (modo == 0) {
          if (!vint(p, pe, fim, a)) return false;
        } else if (modo == 1) {
          if (!vint(p, pe, fim, x) || x > aqui) return false;
          a = aqui - x;
        } else if (modo < 6) {
          if (!vint(p, pe, fim, x)) return false;
          a = perto[modo - 2] + x;
        } else {
          if (pe >= fim) return false;
          a = igual[(modo - 6) * 256 + p[pe++]];
        }
        perto[qual] = a, qual = (qual + 1) % 4, igual[a % 768] = a;
        if (a >= aqui) return false;
        if (a < slen) {
          const uint64_t k = std::min(tam, slen - a);
          if (de_alvo ? !s.meu(spos + a, k) : !s.fonte(spos + a, k)) return false;
          if (tam > k && !s.meu(inicio, tam - k)) return false;
        } else if (!s.meu(inicio + (a - slen), tam)) {
          return false;
        }
      }
      feito += tam;
      return true;
    };
    while (pi < ends) {
      const Codigo& c = tab[p[pi++]];
      for (int k = 0; k < 2; k++) {
        if (!c.tipo[k]) continue;
        uint64_t tam = c.tam[k];
        if (!tam && !vint(p, pi, ends, tam)) return erro = "xdelta estragado", false;
        if (!fazer(c.tipo[k], tam, c.modo[k])) return erro = "xdelta estragado", false;
      }
    }
    if (feito != tlen) return erro = "xdelta estragado (a janela não fecha)", false;
    if (com_soma) {
      uint32_t a = 1;
      std::vector<uint8_t> b(1 << 16);
      for (uint64_t o = 0; o < tlen;) {
        const size_t k = static_cast<size_t>(std::min<uint64_t>(b.size(), tlen - o));
        if (!s.ler_meu(inicio + o, b.data(), k)) return erro = "xdelta estragado", false;
        a = adler32(b.data(), k, a), o += k;
      }
      if (a != soma) return erro = "o xdelta é para outra versão do jogo (a soma não bate)", false;
    }
    i = fim;
  }
  return true;
}

// ---- BPS
bool bps(const std::vector<uint8_t>& p, const std::vector<uint8_t>& src, std::vector<uint8_t>& out, std::string& erro) {
  if (p.size() < 4 + 12 || std::memcmp(p.data(), "BPS1", 4)) return erro = "não é um BPS", false;
  const size_t fim = p.size() - 12;
  if (crc32(p.data(), p.size() - 4) != le32(&p[p.size() - 4])) return erro = "o arquivo do BPS está estragado (CRC do patch)", false;
  const uint32_t crc_src = le32(&p[fim]), crc_alvo = le32(&p[fim + 4]);
  if (crc32(src.data(), src.size()) != crc_src) return erro = "o BPS é para outra versão do jogo (CRC " + hex8(crc_src) + ", o jogo tem " + hex8(crc32(src.data(), src.size())) + ")", false;
  size_t i = 4;
  uint64_t ts = 0, tt = 0, tm = 0;
  if (!num(p, i, fim, ts) || !num(p, i, fim, tt) || !num(p, i, fim, tm) || tm > fim - i) return erro = "BPS estragado", false;
  i += static_cast<size_t>(tm);
  if (ts != src.size() || tt > (1ull << 31)) return erro = "BPS estragado", false;
  out.assign(static_cast<size_t>(tt), 0);
  uint64_t o = 0, rs = 0, rt = 0;
  while (i < fim) {
    uint64_t d = 0;
    if (!num(p, i, fim, d)) return erro = "BPS estragado", false;
    const uint64_t n = (d >> 2) + 1;
    if (n > tt - o) return erro = "BPS estragado", false;
    switch (d & 3) {
      case 0:
        if (o + n > src.size()) return erro = "BPS estragado", false;
        std::memcpy(&out[o], &src[o], n);
        break;
      case 1:
        if (n > fim - i) return erro = "BPS estragado", false;
        std::memcpy(&out[o], &p[i], n), i += static_cast<size_t>(n);
        break;
      case 2:
      case 3: {
        uint64_t x = 0;
        if (!num(p, i, fim, x)) return erro = "BPS estragado", false;
        uint64_t& r = (d & 3) == 2 ? rs : rt;
        const uint64_t m = x >> 1;
        if (x & 1) {
          if (m > r) return erro = "BPS estragado", false;
          r -= m;
        } else {
          r += m;
        }
        if ((d & 3) == 2) {
          if (r + n > src.size()) return erro = "BPS estragado", false;
          std::memcpy(&out[o], &src[r], n), r += n;
        } else {
          if (r >= o) return erro = "BPS estragado", false;
          for (uint64_t k = 0; k < n; k++) out[o + k] = out[r++];
        }
        break;
      }
    }
    o += n;
  }
  if (o != tt || crc32(out.data(), out.size()) != crc_alvo) return erro = "o BPS não deu o jogo esperado (CRC do resultado)", false;
  return true;
}

// ---- UPS
bool ups(const std::vector<uint8_t>& p, const std::vector<uint8_t>& src, std::vector<uint8_t>& out, std::string& erro) {
  if (p.size() < 4 + 12 || std::memcmp(p.data(), "UPS1", 4)) return erro = "não é um UPS", false;
  const size_t fim = p.size() - 12;
  if (crc32(p.data(), p.size() - 4) != le32(&p[p.size() - 4])) return erro = "o arquivo do UPS está estragado (CRC do patch)", false;
  const uint32_t crc_src = le32(&p[fim]), crc_alvo = le32(&p[fim + 4]);
  if (crc32(src.data(), src.size()) != crc_src) return erro = "o UPS é para outra versão do jogo (CRC " + hex8(crc_src) + ", o jogo tem " + hex8(crc32(src.data(), src.size())) + ")", false;
  size_t i = 4;
  uint64_t ta = 0, tb = 0;
  if (!num(p, i, fim, ta) || !num(p, i, fim, tb) || ta != src.size() || tb > (1ull << 31)) return erro = "UPS estragado", false;
  out.assign(static_cast<size_t>(tb), 0);
  std::memcpy(out.data(), src.data(), std::min(src.size(), out.size()));
  uint64_t o = 0;
  while (i < fim) {
    uint64_t pula = 0;
    if (!num(p, i, fim, pula)) return erro = "UPS estragado", false;
    o += pula;
    for (;;) {
      if (i >= fim) return erro = "UPS estragado", false;
      const uint8_t x = p[i++];
      if (!x) {
        o++;
        break;
      }
      if (o < out.size()) out[o] ^= x;   // depois do fim do alvo: é a parte da volta (o UPS serve para os dois lados)
      o++;
    }
  }
  if (crc32(out.data(), out.size()) != crc_alvo) return erro = "o UPS não deu o jogo esperado (CRC do resultado)", false;
  return true;
}

// ---- IPS
bool ips(const std::vector<uint8_t>& p, std::vector<uint8_t>& out, std::string& erro) {
  if (p.size() < 8 || std::memcmp(p.data(), "PATCH", 5)) return erro = "não é um IPS", false;
  size_t i = 5;
  for (;;) {
    if (i + 3 > p.size()) return erro = "IPS cortado", false;
    const uint32_t o = static_cast<uint32_t>(p[i]) << 16 | p[i + 1] << 8 | p[i + 2];
    i += 3;
    if (o == 0x454F46) break;   // "EOF"
    if (i + 2 > p.size()) return erro = "IPS cortado", false;
    uint32_t n = p[i] << 8 | p[i + 1];
    i += 2;
    if (n) {
      if (n > p.size() - i) return erro = "IPS cortado", false;
      if (o + n > out.size()) out.resize(o + n, 0);
      std::memcpy(&out[o], &p[i], n), i += n;
    } else {
      if (i + 3 > p.size()) return erro = "IPS cortado", false;
      n = p[i] << 8 | p[i + 1];
      if (o + n > out.size()) out.resize(o + n, 0);
      std::memset(&out[o], p[i + 2], n), i += 3;
    }
  }
  if (i + 3 <= p.size()) out.resize(static_cast<uint32_t>(p[i]) << 16 | p[i + 1] << 8 | p[i + 2]);   // o tamanho final
  return true;
}

// ---- PPF: os registros (posição e bytes) e a conferência da imagem.
struct Ppf {
  struct Reg {
    uint64_t pos;
    size_t de, n;
  };
  std::vector<Reg> regs;
  uint64_t checar_em = 0;
  size_t checar = 0;   // onde estão os 1024 bytes de conferência no patch (0 = sem)
};
bool ler_ppf(const std::vector<uint8_t>& p, Ppf& r, std::string& erro) {
  if (p.size() < 56 || std::memcmp(p.data(), "PPF", 3)) return erro = "não é um PPF", false;
  const uint8_t v = p[5];
  size_t fim = p.size();
  static const char kDiz[] = "@BEGIN_FILE_ID.DIZ";
  const auto it = std::search(p.begin(), p.end(), kDiz, kDiz + sizeof kDiz - 1);
  if (it != p.end()) fim = static_cast<size_t>(it - p.begin());
  size_t i = 0;
  bool grande = false, desfazer = false;
  if (v == 0) {
    i = 56;
  } else if (v == 1) {
    if (p.size() < 1084) return erro = "PPF cortado", false;
    r.checar = 60, r.checar_em = 0x9320, i = 1084;
  } else if (v == 2) {
    if (p.size() < 60) return erro = "PPF cortado", false;
    const bool gi = p[56] == 1, bloco = p[57] != 0;
    desfazer = p[58] != 0, grande = true, i = 60;
    if (bloco) {
      if (p.size() < 1084) return erro = "PPF cortado", false;
      r.checar = 60, r.checar_em = gi ? 0x80A0 : 0x9320, i = 1084;
    }
  } else {
    return erro = "PPF de versão desconhecida", false;
  }
  while (i < fim) {
    const size_t cab = grande ? 9 : 5;
    if (i + cab > fim) return erro = "PPF cortado", false;
    const uint64_t pos = grande ? le64(&p[i]) : le32(&p[i]);
    const size_t n = p[i + cab - 1];
    i += cab;
    if (n > fim - i) return erro = "PPF cortado", false;
    r.regs.push_back({pos, i, n});
    i += n * (desfazer ? 2 : 1);
  }
  return true;
}

bool eh_descritor(const std::string& c) {
  const size_t p = c.rfind('.');
  if (p == std::string::npos) return false;
  std::string e = c.substr(p + 1);
  for (char& x : e) x = static_cast<char>(std::tolower(static_cast<unsigned char>(x)));
  return e == "cue" || e == "gdi" || e == "m3u" || e == "ccd" || e == "toc";
}
std::string pasta_de(const std::string& c) {
  const size_t p = c.find_last_of("/\\");
  return p == std::string::npos ? "" : c.substr(0, p);
}
std::string nome_de(const std::string& c) {
  const size_t p = c.find_last_of("/\\");
  return p == std::string::npos ? c : c.substr(p + 1);
}

struct Registro {
  std::mutex mu;
  std::string alvo, preso;
  std::vector<std::string> arquivos, avisos, aplicados;
  std::function<void(const std::vector<uint8_t>&)> ao_ler;
};
Registro& reg() {
  static Registro r;
  return r;
}
void guardar(const std::vector<std::string>& ok, const std::vector<std::string>& av) {
  Registro& r = reg();
  std::lock_guard g(r.mu);
  r.aplicados = ok;
  for (const std::string& a : av)
    if (std::find(r.avisos.begin(), r.avisos.end(), a) == r.avisos.end()) r.avisos.push_back(a);
}

class DeImagem final : public Leitura {
 public:
  explicit DeImagem(leitor::Imagem* i) : i_(i) {}
  uint64_t tamanho() const override { return i_->tam; }
  size_t ler(uint64_t pos, uint8_t* d, size_t n) const override { return i_->ler(pos, d, n); }

 private:
  leitor::Imagem* i_;
};
class ImagemRemendada final : public leitor::Imagem {
 public:
  ImagemRemendada(std::unique_ptr<leitor::Imagem> base, std::shared_ptr<const Leitura> l) : base_(std::move(base)), l_(std::move(l)) {
    tam = l_->tamanho(), tipo = base_->tipo, faixas = base_->faixas, passo = base_->passo, trocar = base_->trocar, gd = base_->gd;
  }
  size_t ler(uint64_t pos, void* d, size_t n) override { return l_->ler(pos, static_cast<uint8_t*>(d), n); }

 private:
  std::unique_ptr<leitor::Imagem> base_;   // antes de l_: a cadeia lê dela até o fim
  std::shared_ptr<const Leitura> l_;
};
}  // namespace

Formato formato(const std::vector<uint8_t>& p) {
  const auto e = [&](const char* m) { return p.size() >= std::strlen(m) && !std::memcmp(p.data(), m, std::strlen(m)); };
  if (e("PATCH")) return Formato::Ips;
  if (e("BPS1")) return Formato::Bps;
  if (e("UPS1")) return Formato::Ups;
  if (p.size() >= 4 && p[0] == 0xD6 && p[1] == 0xC3 && p[2] == 0xC4) return Formato::Xdelta;
  if (e("PPF")) return Formato::Ppf;
  return Formato::Nenhum;
}
const char* nome(Formato f) {
  switch (f) {
    case Formato::Ips: return "IPS";
    case Formato::Bps: return "BPS";
    case Formato::Ups: return "UPS";
    case Formato::Xdelta: return "xdelta";
    case Formato::Ppf: return "PPF";
    default: return "?";
  }
}

bool aplicar(std::vector<uint8_t>& dados, const std::vector<uint8_t>& p, std::string& erro) {
  std::vector<uint8_t> out;
  switch (formato(p)) {
    case Formato::Ips:
      out = dados;
      if (!ips(p, out, erro)) return false;
      break;
    case Formato::Bps:
    case Formato::Ups: {
      const bool b = formato(p) == Formato::Bps;
      if (!(b ? bps(p, dados, out, erro) : ups(p, dados, out, erro))) {
        // A ROM de SNES com os 512 bytes da copiadora: tenta sem eles (o patch quase sempre é da ROM sem cabeçalho).
        if (dados.size() % 1024 != 512 || dados.size() < 1024) return false;
        std::string e2;
        const std::vector<uint8_t> sem(dados.begin() + 512, dados.end());
        if (!(b ? bps(p, sem, out, e2) : ups(p, sem, out, e2))) return false;
      }
      break;
    }
    case Formato::Xdelta: {
      SaidaVetor s(dados);
      if (!vcdiff(p, s, erro)) return false;
      out.swap(s.out);
      break;
    }
    case Formato::Ppf: {
      Ppf r;
      if (!ler_ppf(p, r, erro)) return false;
      if (r.checar && (r.checar_em + 1024 > dados.size() || std::memcmp(&dados[r.checar_em], &p[r.checar], 1024)))
        return erro = "o PPF é para outra versão do jogo (o pedaço conferido não bate)", false;
      out = dados;
      for (const Ppf::Reg& x : r.regs) {
        if (x.pos + x.n > out.size()) out.resize(x.pos + x.n, 0);
        std::memcpy(&out[x.pos], &p[x.de], x.n);
      }
      break;
    }
    default: return erro = "formato de patch desconhecido (o RH-Emu lê IPS, BPS, UPS, xdelta e PPF)", false;
  }
  dados.swap(out);
  return true;
}

std::shared_ptr<const Leitura> remendar(std::shared_ptr<const Leitura> fonte, const std::vector<uint8_t>& p, std::string& erro) {
  const Formato f = formato(p);
  if (f == Formato::Xdelta) {
    SaidaTrechos s(fonte);
    if (!vcdiff(p, s, erro)) return nullptr;
    return s.r;
  }
  if (f != Formato::Ppf) return erro = std::string("nos discos o RH-Emu lê xdelta e PPF (este é ") + nome(f) + ")", nullptr;
  Ppf r;
  if (!ler_ppf(p, r, erro)) return nullptr;
  if (r.checar) {
    uint8_t b[1024];
    if (fonte->ler(r.checar_em, b, sizeof b) != sizeof b || std::memcmp(b, &p[r.checar], 1024)) return erro = "o PPF é para outra versão do jogo (o pedaço conferido não bate)", nullptr;
  }
  // Os registros por cima da fonte: um mapa de trechos novos; o último que escreve vale.
  std::map<uint64_t, std::pair<uint64_t, uint64_t>> m;   // início -> (tamanho, posição em lit)
  auto l = std::make_shared<LeituraTrechos>();
  l->src = fonte;
  for (const Ppf::Reg& x : r.regs) {
    if (!x.n) continue;
    const uint64_t a = x.pos, b = x.pos + x.n, lo = l->lit.size();
    l->lit.insert(l->lit.end(), p.begin() + static_cast<ptrdiff_t>(x.de), p.begin() + static_cast<ptrdiff_t>(x.de + x.n));
    auto it = m.lower_bound(a);
    if (it != m.begin()) {
      auto q = std::prev(it);
      const uint64_t fq = q->first + q->second.first;
      if (fq > a) {
        if (fq > b) m[b] = {fq - b, q->second.second + (b - q->first)};
        q->second.first = a - q->first;
      }
    }
    for (it = m.lower_bound(a); it != m.end() && it->first < b;) {
      const uint64_t fi = it->first + it->second.first;
      if (fi > b) m[b] = {fi - b, it->second.second + (b - it->first)};
      it = m.erase(it);
    }
    m[a] = {x.n, lo};
  }
  const uint64_t n = fonte->tamanho();
  uint64_t pos = 0;
  for (const auto& [ini, v] : m) {
    if (!v.first) continue;
    if (ini > pos) {
      const uint64_t k = std::min(ini, n);
      if (k > pos) l->por({0, k - pos, false, pos});
      if (ini > k) {   // depois do fim da imagem: zeros até o registro
        const uint64_t z = l->lit.size(), q = ini - std::max(pos, k);
        l->lit.resize(static_cast<size_t>(z + q), 0);
        l->por({0, q, true, z});
      }
    }
    l->por({0, v.first, true, v.second});
    pos = ini + v.first;
  }
  if (pos < n) l->por({0, n - pos, false, pos});
  return l;
}

void preparar(const std::string& alvo, const std::vector<std::string>& arquivos) {
  Registro& r = reg();
  std::lock_guard g(r.mu);
  r.alvo = arquivos.empty() ? "" : alvo, r.arquivos = arquivos, r.preso.clear(), r.avisos.clear(), r.aplicados.clear();
}
void esquecer() {
  Registro& r = reg();
  std::lock_guard g(r.mu);
  r.alvo.clear(), r.preso.clear(), r.arquivos.clear(), r.aplicados.clear(), r.ao_ler = nullptr;
}
std::vector<std::string> avisos() {
  Registro& r = reg();
  std::lock_guard g(r.mu);
  std::vector<std::string> v;
  v.swap(r.avisos);
  return v;
}
std::vector<std::string> aplicados() {
  Registro& r = reg();
  std::lock_guard g(r.mu);
  return r.aplicados;
}
void ao_ler_rom(std::function<void(const std::vector<uint8_t>&)> f) {
  Registro& r = reg();
  std::lock_guard g(r.mu);
  r.ao_ler = std::move(f);
}

bool ler_rom(const std::string& caminho, std::vector<uint8_t>& dados, std::string& erro) {
  if (!ler_arquivo(caminho, dados, erro)) return false;
  std::vector<std::string> arqs;
  std::function<void(const std::vector<uint8_t>&)> f;
  {
    Registro& r = reg();
    std::lock_guard g(r.mu);
    if (r.alvo.empty() || caminho != r.alvo) return true;
    arqs = r.arquivos, f = r.ao_ler;
  }
  std::vector<std::string> ok, av;
  for (const std::string& a : arqs) {
    std::vector<uint8_t> p;
    std::string e;
    if (!ler_arquivo(a, p, e) || !aplicar(dados, p, e)) {
      av.push_back(nome_de(a) + ": " + e);
      anotar("Patch %s não entrou: %s", a.c_str(), e.c_str());
      continue;
    }
    ok.push_back(nome_de(a));
    anotar("Patch %s aplicado na memória (%s).", a.c_str(), nome(formato(p)));
  }
  guardar(ok, av);
  if (f && !ok.empty()) f(dados);
  return true;
}

std::unique_ptr<leitor::Imagem> sobre_imagem(const std::string& pedido, std::unique_ptr<leitor::Imagem> im) {
  if (!im) return im;
  std::vector<std::string> arqs;
  {
    Registro& r = reg();
    std::lock_guard g(r.mu);
    if (r.alvo.empty()) return im;
    // "jogo.pbp|2" é o disco 2 do .pbp: o alvo sem a barra vale para ele (e o contrário).
    const auto mesmo = [](const std::string& x, const std::string& y) { return x == y || x.rfind(y + "|", 0) == 0 || y.rfind(x + "|", 0) == 0; };
    const bool meu = r.preso.empty() ? mesmo(pedido, r.alvo) || (eh_descritor(r.alvo) && pasta_de(pedido) == pasta_de(r.alvo)) : pedido == r.preso;
    if (!meu) return im;
    r.preso = pedido, arqs = r.arquivos;
  }
  std::shared_ptr<const Leitura> l = std::make_shared<DeImagem>(im.get());
  std::vector<std::string> ok, av;
  for (const std::string& a : arqs) {
    std::vector<uint8_t> p;
    std::string e;
    std::shared_ptr<const Leitura> n;
    if (ler_arquivo(a, p, e)) n = remendar(l, p, e);
    if (!n) {
      av.push_back(nome_de(a) + ": " + e);
      anotar("Patch %s não entrou em %s: %s", a.c_str(), pedido.c_str(), e.c_str());
      continue;
    }
    l = n;
    ok.push_back(nome_de(a));
    anotar("Patch %s por cima de %s (%s).", a.c_str(), pedido.c_str(), nome(formato(p)));
  }
  guardar(ok, av);
  if (ok.empty()) return im;
  return std::make_unique<ImagemRemendada>(std::move(im), l);
}

}  // namespace rhemu::remendos
