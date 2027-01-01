// RH-Emu — trapaças .cht e o motor (Prompt 4, D-505 a D-507). Ver rhemu/trapacas.hpp.
// Os formatos dos códigos seguem a documentação pública de cada aparelho (Game Genie, Pro Action Replay, GameShark, Action
// Replay, CodeBreaker, CWCheat) e, para conferir, o Genesis Plus GX, o snes9x e o mGBA (só consulta, nada copiado).
#include "rhemu/trapacas.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

#include "rhemu/ajustes.hpp"

namespace rhemu {

namespace {
std::string hex(uint32_t v, int n) {
  static const char d[] = "0123456789ABCDEF";
  std::string s(static_cast<size_t>(n), '0');
  for (int i = n - 1; i >= 0; i--, v >>= 4) s[static_cast<size_t>(i)] = d[v & 15];
  return s;
}
// O formato avançado da RetroArch: só "pôr o valor" (cheat_type 1) em 8, 16 ou 32 bits, com as repetições.
std::string codigo_avancado(const MapaAjustes& m, const std::string& p) {
  const auto campo = [&](const char* k, const char* padrao) {
    const auto it = m.find(p + k);
    return it == m.end() ? std::string(padrao) : it->second;
  };
  const uint32_t tam = static_cast<uint32_t>(std::strtoul(campo("memory_search_size", "3").c_str(), nullptr, 10));
  const uint32_t tipo = static_cast<uint32_t>(std::strtoul(campo("cheat_type", "1").c_str(), nullptr, 10));
  if (tam < 3 || tam > 5 || tipo != 1) return "?avancado:" + std::to_string(tam) + ":" + std::to_string(tipo);
  const int digitos = tam == 3 ? 2 : tam == 4 ? 4 : 8;
  uint32_t end = static_cast<uint32_t>(std::strtoul(campo("address", "0").c_str(), nullptr, 10));
  uint32_t val = static_cast<uint32_t>(std::strtoul(campo("value", "0").c_str(), nullptr, 10));
  const uint32_t vezes = std::clamp<uint32_t>(static_cast<uint32_t>(std::strtoul(campo("repeat_count", "1").c_str(), nullptr, 10)), 1, 4096);
  const uint32_t mais_end = static_cast<uint32_t>(std::strtoul(campo("repeat_add_to_address", "0").c_str(), nullptr, 10));
  const uint32_t mais_val = static_cast<uint32_t>(std::strtoul(campo("repeat_add_to_value", "0").c_str(), nullptr, 10));
  const bool grande = campo("big_endian", "false") == "true";
  std::string s;
  for (uint32_t k = 0; k < vezes; k++, end += mais_end * (tam == 3 ? 1 : tam == 4 ? 2 : 4), val += mais_val)
    s += (s.empty() ? "" : "+") + std::string(grande ? "@!" : "@") + hex(end, 8) + ":" + hex(val, digitos);
  return s;
}
}  // namespace

bool ler_cht(const std::string& texto, std::vector<Trapaca>& saida, std::string& erro) {
  MapaAjustes m;
  if (!ler_ajustes_texto(texto, m, erro)) return false;
  auto it = m.find("cheats");
  if (it == m.end()) {
    erro = "falta a linha 'cheats = N'";
    return false;
  }
  long n = std::strtol(it->second.c_str(), nullptr, 10);
  if (n < 0 || n > 100000) {
    erro = "número de trapaças inválido";
    return false;
  }
  saida.clear();
  for (long i = 0; i < n; i++) {
    std::string p = "cheat" + std::to_string(i) + "_";
    Trapaca t;
    if (auto d = m.find(p + "desc"); d != m.end()) t.descricao = d->second;
    if (auto c = m.find(p + "code"); c != m.end()) t.codigo = c->second;
    if (auto e = m.find(p + "enable"); e != m.end()) t.ligada = (e->second == "true" || e->second == "1");
    if (auto h = m.find(p + "handler"); t.codigo.empty() && h != m.end() && h->second == "1") t.codigo = codigo_avancado(m, p);
    saida.push_back(std::move(t));
  }
  return true;
}

std::string escrever_cht(const std::vector<Trapaca>& t) {
  std::string s = "cheats = " + std::to_string(t.size()) + "\n\n";
  for (size_t i = 0; i < t.size(); i++) {
    std::string p = "cheat" + std::to_string(i) + "_";
    s += p + "desc = \"" + t[i].descricao + "\"\n";
    s += p + "code = \"" + t[i].codigo + "\"\n";
    s += p + "enable = " + (t[i].ligada ? "true" : "false") + "\n\n";
  }
  return s;
}

void aplicar_trapacas(Core& c, const std::vector<Trapaca>& t) {
  c.limpar_trapacas();
  for (size_t i = 0; i < t.size(); i++)
    if (t[i].ligada) c.definir_trapaca(static_cast<unsigned>(i), true, t[i].codigo);
}

// ------------------------------------------------------------------ endereços
bool endereco_ra(const std::string& s, uint32_t a, uint32_t& ra) {
  if (s == "nes") {
    if (a < 0x2000) return ra = a & 0x7FF, true;
    if (a >= 0x6000 && a < 0x8000) return ra = a, true;
    return false;
  }
  if (s == "snes") {
    const uint32_t b = a >> 16 & 0xFF, o = a & 0xFFFF;
    if (b == 0x7E || b == 0x7F) return ra = a - 0x7E0000, true;
    if ((b & 0x7F) < 0x40 && o < 0x2000) return ra = o, true;
    if (b >= 0x70 && b < 0x7E && o < 0x8000) return ra = 0x20000 + ((b & 0xF) << 15 | o), true;
    return false;
  }
  if (s == "md") {
    if ((a & 0xFFFFFF) >= 0xE00000) return ra = (a & 0xFFFF) ^ 1, true;
    return false;
  }
  if (s == "sms" || s == "gg") {
    if ((a & 0xFFFF) >= 0xC000) return ra = a & 0x1FFF, true;
    return false;
  }
  if (s == "gb" || s == "gbc") {
    if (a >= 0xA000 && a < 0x10000) return ra = a, true;
    return false;
  }
  if (s == "gba") {
    const uint32_t r = a >> 24;
    if (r == 3) return ra = a & 0x7FFF, true;
    if (r == 2) return ra = 0x8000 + (a & 0x3FFFF), true;
    return false;
  }
  if (s == "n64") return ra = a & 0x7FFFFF, true;
  if (s == "ps1") return ra = a & 0x1FFFFF, true;
  if (s == "ps2") return ra = a & 0x1FFFFFF, true;
  if (s == "psp") {
    const uint32_t f = a & 0x3FFFFFFF;
    if (f >= 0x08000000 && f < 0x0A000000) return ra = f - 0x08000000, true;
    return false;
  }
  if (s == "nds") {
    if ((a >> 24) == 2) return ra = a & 0x3FFFFF, true;
    return false;
  }
  if (s == "dc") return ra = a & 0xFFFFFF, true;
  if (s == "saturn") {
    const uint32_t f = a & 0x07FFFFFF;
    if (f >= 0x00200000 && f < 0x00300000) return ra = (f - 0x00200000) ^ 1, true;
    if (f >= 0x06000000 && f < 0x06100000) return ra = (0x100000 + (f - 0x06000000)) ^ 1, true;
    return false;
  }
  return false;
}

// ------------------------------------------------------------------ códigos
namespace {
bool so_hex(const std::string& s) {
  return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)); });
}
uint32_t de_hex(const std::string& s) { return static_cast<uint32_t>(std::strtoul(s.c_str(), nullptr, 16)); }
bool grande_endian(const std::string& s) { return s == "md" || s == "saturn" || s == "n64"; }
uint8_t largura_do_valor(size_t digitos) { return digitos <= 2 ? 1 : digitos <= 4 ? 2 : 4; }

OpTrapaca gravar(uint32_t end, uint32_t val, uint8_t larg) {
  OpTrapaca o;
  o.endereco = end, o.valor = val, o.largura = larg;
  return o;
}
OpTrapaca se(bool igual, uint32_t end, uint32_t val, uint8_t larg, uint8_t pula = 1) {
  OpTrapaca o = gravar(end, val, larg);
  o.tipo = igual ? OpTrapaca::SeIgual : OpTrapaca::SeDiferente, o.pula = pula;
  return o;
}
OpTrapaca rom(uint32_t end, uint32_t val, uint8_t larg, int32_t cmp = -1) {
  OpTrapaca o = gravar(end, val, larg);
  o.tipo = OpTrapaca::Rom, o.comparar = cmp;
  return o;
}
OpTrapaca nada() {
  OpTrapaca o;
  o.tipo = OpTrapaca::Nada;
  return o;
}

// "AAAA:VV", "AAAA?CC:VV", "@AAAAAAAA:VV" (e "@!" = valor do byte mais alto para o mais baixo)
bool direta(const std::string& s, const std::string& t, std::vector<OpTrapaca>& ops, std::string& erro) {
  std::string x = t;
  bool ra = false, grande = grande_endian(s);
  if (!x.empty() && x[0] == '@') {
    ra = true, grande = false, x.erase(0, 1);
    if (!x.empty() && x[0] == '!') grande = true, x.erase(0, 1);
  }
  const size_t dois = x.find(':');
  std::string end = x.substr(0, dois), val = x.substr(dois + 1), cmp;
  if (const size_t q = end.find('?'); q != std::string::npos) cmp = end.substr(q + 1), end.resize(q);
  if (!so_hex(end) || !so_hex(val) || val.size() > 8 || end.size() > 8 || (!cmp.empty() && !so_hex(cmp))) return erro = "\"" + t + "\" não é endereço:valor", false;
  const uint32_t a = de_hex(end), v = de_hex(val);
  const uint8_t larg = largura_do_valor(val.size());
  OpTrapaca o = gravar(a, v, larg);
  o.ra = ra, o.grande = grande;
  uint32_t r = 0;
  if (!ra && !endereco_ra(s, a, r)) {   // fora da RAM: na ROM (os consoles de cartucho), como o Game Genie
    if (s == "nes" || s == "snes" || s == "md" || s == "sms" || s == "gg" || s == "gb" || s == "gbc") {
      ops.push_back(rom(a, v, larg, cmp.empty() ? -1 : static_cast<int32_t>(de_hex(cmp))));
      ops.back().grande = grande;
      return true;
    }
    return erro = "\"" + t + "\": o endereço " + end + " não é da RAM", false;
  }
  if (!cmp.empty()) ops.push_back(se(true, a, de_hex(cmp), larg)), ops.back().ra = ra;
  ops.push_back(o);
  return true;
}

// Game Genie do NES: 6 ou 8 letras.
bool gg_nes(const std::string& t, std::vector<OpTrapaca>& ops) {
  static const char kLetras[] = "APZLGITYEOXUKSVN";
  if (t.size() != 6 && t.size() != 8) return false;
  uint32_t n[8] = {};
  for (size_t i = 0; i < t.size(); i++) {
    const char* p = std::strchr(kLetras, t[i]);
    if (!p || !*p) return false;
    n[i] = static_cast<uint32_t>(p - kLetras);
  }
  const uint32_t a = 0x8000 + (((n[3] & 7) << 12) | ((n[5] & 7) << 8) | ((n[4] & 8) << 8) | ((n[2] & 7) << 4) | ((n[1] & 8) << 4) | (n[4] & 7) | (n[3] & 8));
  if (t.size() == 6) {
    ops.push_back(rom(a, ((n[1] & 7) << 4) | ((n[0] & 8) << 4) | (n[0] & 7) | (n[5] & 8), 1));
  } else {
    const uint32_t v = ((n[1] & 7) << 4) | ((n[0] & 8) << 4) | (n[0] & 7) | (n[7] & 8);
    const uint32_t c = ((n[7] & 7) << 4) | ((n[6] & 8) << 4) | (n[6] & 7) | (n[5] & 8);
    ops.push_back(rom(a, v, 1, static_cast<int32_t>(c)));
  }
  return true;
}

// Game Genie do SNES: XXXX-XXXX com as letras DF4709156BC8A23E (como no snes9x).
bool gg_snes(const std::string& t, std::vector<OpTrapaca>& ops) {
  static const char kLetras[] = "DF4709156BC8A23E";
  if (t.size() != 8) return false;
  uint32_t v = 0;
  for (const char c : t) {
    const char* p = std::strchr(kLetras, c);
    if (!p || !*p) return false;
    v = v << 4 | static_cast<uint32_t>(p - kLetras);
  }
  const uint32_t d = v & 0xFFFFFF;
  const uint32_t a = ((d & 0x003C00) << 10) + ((d & 0x00003C) << 14) + ((d & 0xF00000) >> 8) + ((d & 0x000003) << 10) + ((d & 0x00C000) >> 6) +
                     ((d & 0x0F0000) >> 12) + ((d & 0x0003C0) >> 6);
  ops.push_back(rom(a, v >> 24, 1));
  return true;
}

// Game Genie do Mega Drive: XXXX-XXXX com as letras ABCDEFGHJKLMNPRSTVWXYZ0123456789; troca uma palavra da ROM.
bool gg_md(const std::string& t, std::vector<OpTrapaca>& ops) {
  static const char kLetras[] = "ABCDEFGHJKLMNPRSTVWXYZ0123456789";
  if (t.size() != 8) return false;
  uint32_t a = 0, d = 0;
  for (size_t i = 0; i < 8; i++) {
    const char* p = std::strchr(kLetras, t[i]);
    if (!p || !*p) return false;
    const uint32_t n = static_cast<uint32_t>(p - kLetras);
    switch (i) {
      case 0: d |= n << 3; break;
      case 1: d |= n >> 2, a |= (n & 3) << 14; break;
      case 2: a |= n << 9; break;
      case 3: a |= (n & 0xF) << 20 | (n >> 4) << 8; break;
      case 4: d |= (n & 1) << 12, a |= (n >> 1) << 16; break;
      case 5: d |= (n & 1) << 15 | (n >> 1) << 8; break;
      case 6: d |= (n >> 3) << 13, a |= (n & 7) << 5; break;
      case 7: a |= n; break;
    }
  }
  ops.push_back(rom(a, d, 2)), ops.back().grande = true;
  return true;
}

// Game Genie do Game Boy, do Master System e do Game Gear: ABC-DEF(-GHI).
bool gg_8bits(const std::string& t, std::vector<OpTrapaca>& ops) {
  if ((t.size() != 6 && t.size() != 9) || !so_hex(t)) return false;
  const auto h = [&](size_t i) { return de_hex(std::string(1, t[i])); };
  const uint32_t v = h(0) << 4 | h(1);
  const uint32_t a = ((h(5) ^ 0xF) << 12) | h(2) << 8 | h(3) << 4 | h(4);
  int32_t c = -1;
  if (t.size() == 9) {
    uint32_t x = h(6) << 4 | h(8);
    x = ((x >> 2) | (x << 6)) & 0xFF;
    c = static_cast<int32_t>(x ^ 0xBA);
  }
  ops.push_back(rom(a, v, 1, c));
  return true;
}

// GameShark e Action Replay do GBA, v1 e v2: cifra TEA com as sementes de fábrica.
void decifrar_gba(uint32_t& a, uint32_t& b) {
  static const uint32_t k[4] = {0x09F4FBBD, 0x9681884A, 0x352027E9, 0xF3DEE5A7};
  uint32_t soma = 0xC6EF3720;
  for (int i = 0; i < 32; i++) {
    b -= ((a << 4) + k[2]) ^ (a + soma) ^ ((a >> 5) + k[3]);
    a -= ((b << 4) + k[0]) ^ (b + soma) ^ ((b >> 5) + k[1]);
    soma -= 0x9E3779B9;
  }
}
bool gba_ram(uint32_t a) { return (a >> 24) == 2 || (a >> 24) == 3; }
bool gs_gba(uint32_t a, uint32_t b, std::vector<OpTrapaca>& ops) {
  const uint32_t t = a >> 28, end = a & 0x0FFFFFFF;
  if (t <= 2 && gba_ram(end)) return ops.push_back(gravar(end, t == 0 ? b & 0xFF : t == 1 ? b & 0xFFFF : b, static_cast<uint8_t>(1u << t))), true;
  if (t == 0xD && gba_ram(end)) return ops.push_back(se(true, end, b & 0xFFFF, 2)), true;
  if (t == 0x9 || t == 0xF) return ops.push_back(nada()), true;   // código mestre: o RH-Emu não precisa
  return false;
}
}  // namespace

bool decodificar_trapaca(const std::string& s, const std::string& codigo, std::vector<OpTrapaca>& ops, std::string& erro) {
  ops.clear();
  // Partes: '+', ';' e quebras de linha separam; dentro de cada uma, espaços e "0x" saem.
  std::vector<std::pair<std::string, bool>> partes;   // (texto, tinha '-')
  std::string atual;
  const auto fechar = [&] {
    std::string t, tok;
    bool traco = false;
    const auto junta_tok = [&] {
      if (tok.size() > 2 && tok[0] == '0' && tok[1] == 'X') tok.erase(0, 2);
      if (tok != "_L" && tok != "_C0" && tok != "_C1") t += tok;
      tok.clear();
    };
    for (const char c0 : atual) {
      const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(c0)));
      if (c == ' ' || c == '\t' || c == '\r') junta_tok();
      else if (c == '-') traco = true;
      else tok += c;
    }
    junta_tok();
    if (!t.empty()) partes.emplace_back(t, traco);
    atual.clear();
  };
  for (const char c : codigo) {
    if (c == '+' || c == ';' || c == '\n') fechar();
    else atual += c;
  }
  fechar();
  if (partes.empty()) return erro = "código vazio", false;
  if (!partes[0].first.empty() && partes[0].first[0] == '?') return erro = "formato avançado da RetroArch que o RH-Emu não lê (" + partes[0].first + ")", false;
  // pnach do PS2: patch=1,EE,ENDEREÇO,extended|byte|short|word,VALOR
  if (s == "ps2") {
    std::vector<std::pair<std::string, bool>> p2;
    for (auto& [t, tr] : partes) {
      if (t.rfind("PATCH=", 0) != 0) { p2.emplace_back(t, tr); continue; }
      std::vector<std::string> c;
      size_t i = 6;
      for (size_t j; (j = t.find(',', i)) != std::string::npos; i = j + 1) c.push_back(t.substr(i, j - i));
      c.push_back(t.substr(i));
      if (c.size() < 5 || !so_hex(c[2]) || !so_hex(c[4])) return erro = "linha de .pnach que o RH-Emu não lê: " + t, false;
      uint32_t a = de_hex(c[2]) & 0x0FFFFFFF;
      if (c[3] == "SHORT") a |= 0x10000000;
      else if (c[3] == "WORD") a |= 0x20000000;
      else if (c[3] != "BYTE" && c[3] != "EXTENDED") return erro = "tipo de .pnach que o RH-Emu não lê: " + c[3], false;
      if (c[3] == "EXTENDED") a = de_hex(c[2]);
      p2.emplace_back(hex(a, 8) + hex(de_hex(c[4]), 8), false);
    }
    partes.swap(p2);
  }
  // Consoles de 32 bits: "AAAAAAAA" e "VVVV(VVVV)" vêm separados por '+' no .cht; juntam-se.
  const bool pares = s == "gba" || s == "nds" || s == "psp" || s == "ps2" || s == "dc" || s == "saturn" || s == "n64" || s == "ps1";
  if (pares) {
    std::vector<std::pair<std::string, bool>> p2;
    for (size_t i = 0; i < partes.size(); i++) {
      const std::string& t = partes[i].first;
      if (t.size() == 8 && so_hex(t) && i + 1 < partes.size() && so_hex(partes[i + 1].first) &&
          (partes[i + 1].first.size() == 4 || partes[i + 1].first.size() == 8)) {
        p2.emplace_back(t + partes[i + 1].first, false), i++;
      } else {
        p2.push_back(partes[i]);
      }
    }
    partes.swap(p2);
  }
  for (size_t i = 0; i < partes.size(); i++) {
    const std::string& t = partes[i].first;
    const bool traco = partes[i].second;
    const size_t antes = ops.size();
    const auto ruim = [&](const std::string& por) { return erro = "\"" + t + "\": " + por, false; };
    if (t.find(':') != std::string::npos) {
      if (!direta(s, t, ops, erro)) return false;
      continue;
    }
    const uint32_t n = static_cast<uint32_t>(t.size());
    if (s == "nes") {
      if (!gg_nes(t, ops)) return ruim("não é Game Genie do NES nem endereço:valor");
    } else if (s == "snes") {
      if (traco || !so_hex(t)) {
        if (!gg_snes(t, ops)) return ruim("não é Game Genie do SNES");
      } else if (n == 8) {
        const uint32_t a = de_hex(t.substr(0, 6)), v = de_hex(t.substr(6));
        uint32_t r = 0;
        ops.push_back(endereco_ra(s, a, r) ? gravar(a, v, 1) : rom(a, v, 1));
      } else {
        return ruim("não é Pro Action Replay (AAAAAAVV) nem Game Genie (XXXX-XXXX)");
      }
    } else if (s == "md") {
      if (!gg_md(t, ops)) return ruim("não é Game Genie do Mega Drive nem AAAAAA:VVVV");
    } else if (s == "sms" || s == "gg") {
      if (!gg_8bits(t, ops)) return ruim("não é Game Genie (XXX-XXX-XXX) nem AAAA:VV");
    } else if (s == "gb" || s == "gbc") {
      if (traco || n == 6 || n == 9) {
        if (!gg_8bits(t, ops)) return ruim("não é Game Genie do Game Boy");
      } else if (n == 8 && so_hex(t)) {   // GameShark: 01VVLLHH (9x = banco de WRAM do GBC)
        const uint32_t tipo = de_hex(t.substr(0, 2)), v = de_hex(t.substr(2, 2)), a = de_hex(t.substr(6, 2)) << 8 | de_hex(t.substr(4, 2));
        if (tipo != 0x01 && (tipo < 0x80 || tipo > 0x9F)) return ruim("tipo de GameShark do Game Boy que o RH-Emu não lê");
        OpTrapaca o = gravar(a, v, 1);
        const uint32_t banco = tipo & 7;
        if (tipo >= 0x90 && banco >= 2 && a >= 0xD000 && a < 0xE000) o.ra = true, o.endereco = 0x10000 + (banco - 2) * 0x1000 + (a - 0xD000);
        ops.push_back(o);
      } else {
        return ruim("não é Game Genie nem GameShark do Game Boy");
      }
    } else if (s == "gba") {
      if (!so_hex(t)) return ruim("não é código do GBA");
      if (n == 16) {
        uint32_t a = de_hex(t.substr(0, 8)), b = de_hex(t.substr(8));
        const uint32_t a0 = a, b0 = b;
        decifrar_gba(a, b);
        if (!gs_gba(a, b, ops) && !gs_gba(a0, b0, ops)) return ruim("GameShark/Action Replay que o RH-Emu não lê (só v1 e v2)");
      } else if (n == 12) {   // CodeBreaker sem cifra: TAAAAAAA VVVV
        const uint32_t tipo = de_hex(t.substr(0, 1)), a = de_hex(t.substr(1, 7)), v = de_hex(t.substr(8));
        if (tipo == 3 && gba_ram(a)) ops.push_back(gravar(a, v & 0xFF, 1));
        else if (tipo == 8 && gba_ram(a)) ops.push_back(gravar(a, v, 2));
        else if (tipo == 7 && gba_ram(a)) ops.push_back(se(true, a, v, 2));
        else if (tipo == 0 || tipo == 1 || tipo == 9) ops.push_back(nada());   // código mestre
        else return ruim("tipo de CodeBreaker que o RH-Emu não lê");
      } else {
        return ruim("não é GameShark (16 dígitos) nem CodeBreaker (12)");
      }
    } else if (s == "n64") {
      if (n != 12 || !so_hex(t)) return ruim("não é GameShark do N64 (TTAAAAAA VVVV)");
      const uint32_t tipo = de_hex(t.substr(0, 2)), a = 0x80000000u | de_hex(t.substr(2, 6)), v = de_hex(t.substr(8));
      switch (tipo) {
        case 0x80: case 0xA0: case 0x88: case 0xF0: ops.push_back(gravar(a, v & 0xFF, 1)); break;
        case 0x81: case 0xA1: case 0x89: case 0xF1: ops.push_back(gravar(a, v, 2)); break;
        case 0xD0: ops.push_back(se(true, a, v & 0xFF, 1)); break;
        case 0xD1: ops.push_back(se(true, a, v, 2)); break;
        case 0xD2: ops.push_back(se(false, a, v & 0xFF, 1)); break;
        case 0xD3: ops.push_back(se(false, a, v, 2)); break;
        case 0xEE: case 0xDE: case 0xFF: case 0xCC: ops.push_back(nada()); break;
        case 0x50: {   // 5000NNSS VVVV: o próximo código NN vezes, o endereço + SS e o valor + VVVV
          if (i + 1 >= partes.size()) return ruim("repetição sem o código seguinte");
          std::vector<OpTrapaca> um;
          if (!decodificar_trapaca(s, partes[i + 1].first, um, erro) || um.size() != 1 || um[0].tipo != OpTrapaca::Gravar) return ruim("repetição de um código que não é de escrever");
          const uint32_t vezes = a >> 8 & 0xFF, passo = a & 0xFF;
          for (uint32_t k = 0; k < vezes; k++) ops.push_back(gravar(um[0].endereco + k * passo, um[0].valor + k * v, um[0].largura));
          i++;
          break;
        }
        default: return ruim("tipo de GameShark do N64 que o RH-Emu não lê");
      }
    } else if (s == "ps1") {
      if (n != 12 || !so_hex(t)) return ruim("não é GameShark do PS1 (TTAAAAAA VVVV)");
      const uint32_t tipo = de_hex(t.substr(0, 2)), a = 0x80000000u | de_hex(t.substr(2, 6)), v = de_hex(t.substr(8));
      OpTrapaca o = gravar(a, v, 2);
      switch (tipo) {
        case 0x80: break;
        case 0x30: o.valor &= 0xFF, o.largura = 1; break;
        case 0x10: o.tipo = OpTrapaca::Somar; break;
        case 0x11: o.tipo = OpTrapaca::Subtrair; break;
        case 0x20: o.tipo = OpTrapaca::Somar, o.valor &= 0xFF, o.largura = 1; break;
        case 0x21: o.tipo = OpTrapaca::Subtrair, o.valor &= 0xFF, o.largura = 1; break;
        case 0xD0: o = se(true, a, v, 2); break;
        case 0xD1: o = se(false, a, v, 2); break;
        case 0xE0: o = se(true, a, v & 0xFF, 1); break;
        case 0xE1: o = se(false, a, v & 0xFF, 1); break;
        case 0x50: {
          if (i + 1 >= partes.size()) return ruim("repetição sem o código seguinte");
          std::vector<OpTrapaca> um;
          if (!decodificar_trapaca(s, partes[i + 1].first, um, erro) || um.size() != 1 || um[0].tipo != OpTrapaca::Gravar) return ruim("repetição de um código que não é de escrever");
          const uint32_t vezes = a >> 8 & 0xFF, passo = a & 0xFF;
          for (uint32_t k = 0; k < vezes; k++) ops.push_back(gravar(um[0].endereco + k * passo, um[0].valor + k * v, um[0].largura));
          i++;
          continue;
        }
        default: return ruim("tipo de GameShark do PS1 que o RH-Emu não lê");
      }
      ops.push_back(o);
    } else if (s == "ps2" || s == "psp" || s == "nds" || s == "dc") {
      if (n != 16 || !so_hex(t)) return ruim("não é código de 16 dígitos (TAAAAAAA VVVVVVVV)");
      const uint32_t w = de_hex(t.substr(0, 8)), v = de_hex(t.substr(8)), tipo = w >> 28;
      const uint32_t a = s == "psp" ? 0x08800000u + (w & 0x0FFFFFFF) : s == "dc" ? 0x0C000000u | (w & 0xFFFFFF) : w & 0x0FFFFFFF;
      if (s == "nds") {   // Action Replay: 0 = 32 bits, 1 = 16, 2 = 8
        if (tipo <= 2) ops.push_back(gravar(a, tipo == 0 ? v : tipo == 1 ? v & 0xFFFF : v & 0xFF, static_cast<uint8_t>(4 >> tipo)));
        else if (w >> 24 == 0xD0 || w >> 24 == 0xD1 || w >> 24 == 0xD2) ops.push_back(nada());
        else return ruim("tipo de Action Replay do DS que o RH-Emu não lê (só 0, 1 e 2)");
      } else if (tipo <= 2) {
        ops.push_back(gravar(a, tipo == 0 ? v & 0xFF : tipo == 1 ? v & 0xFFFF : v, static_cast<uint8_t>(1u << tipo)));
      } else if (tipo == 0xD && (v >> 16 == 0 || v >> 16 == 0x10)) {   // D: se 16 bits igual (0000) ou diferente (0010), o próximo
        ops.push_back(se(v >> 16 == 0, a, v & 0xFFFF, 2));
      } else if (tipo == 0xE && s == "ps2") {   // Ennnvvvv taaaaaaa: as nnn linhas seguintes, se 16 bits igual (t=0) ou diferente (1)
        const uint32_t linhas = w >> 16 & 0xFFF, t2 = v >> 28;
        if (t2 > 1) return ruim("condição do tipo E que o RH-Emu não lê");
        ops.push_back(se(t2 == 0, v & 0x0FFFFFFF, w & 0xFFFF, 2, static_cast<uint8_t>(std::min<uint32_t>(linhas, 255))));
      } else {
        return ruim("tipo de código que o RH-Emu não lê neste console");
      }
    } else if (s == "saturn") {
      if (n != 12 || !so_hex(t)) return ruim("não é Pro Action Replay do Saturn (TAAAAAAA VVVV)");
      const uint32_t tipo = de_hex(t.substr(0, 1)), a = de_hex(t.substr(1, 7)), v = de_hex(t.substr(8));
      if (tipo == 1) ops.push_back(gravar(a, v, 2));
      else if (tipo == 3) ops.push_back(gravar(a, v & 0xFF, 1));
      else if (tipo == 0xD) ops.push_back(se(true, a, v, 2));
      else if (tipo == 0xF || tipo == 0xB || tipo == 0) ops.push_back(nada());
      else return ruim("tipo de Pro Action Replay do Saturn que o RH-Emu não lê");
    } else {
      return ruim("este console não tem trapaças no RH-Emu");
    }
    for (size_t k = antes; k < ops.size(); k++) ops[k].grande = ops[k].grande || grande_endian(s);
  }
  // Os endereços fora da RAM (que não são da ROM) não são aceitos: o código não acharia nada.
  for (const OpTrapaca& o : ops) {
    uint32_t r = 0;
    if (o.tipo != OpTrapaca::Rom && o.tipo != OpTrapaca::Nada && !o.ra && !endereco_ra(s, o.endereco, r))
      return erro = "o endereço " + hex(o.endereco, 8) + " não é da RAM deste console", false;
  }
  return true;
}

// ------------------------------------------------------------------ motor
void MotorTrapacas::comecar(Core* c, const std::string& sistema) {
  ligadas_.clear();
  c_ = c, sistema_ = sistema;
}

bool MotorTrapacas::ligada(unsigned indice) const {
  return std::any_of(ligadas_.begin(), ligadas_.end(), [&](const Ligada& l) { return l.indice == indice; });
}

bool MotorTrapacas::ligar(unsigned indice, const std::string& codigo, std::string& erro) {
  if (!c_) return erro = "nenhum jogo aberto", false;
  desligar(indice);
  Ligada l;
  l.indice = indice;
  if (!decodificar_trapaca(sistema_, codigo, l.ops, erro)) return false;
  // A ROM: uma vez, guardando o que havia. Com o byte de comparação, onde ele estiver (todos os bancos); sem, onde o
  // endereço aponta agora.
  bool mexeu = false;
  for (const OpTrapaca& o : l.ops) {
    if (o.tipo != OpTrapaca::Rom) continue;
    const std::span<uint8_t> r = c_->memoria_rom();
    if (r.empty()) return erro = "este núcleo não deixa mudar a ROM (Game Genie)", false;
    bool achou = false;
    for (uint32_t k = 0; k < o.largura; k++) {
      const uint8_t v = static_cast<uint8_t>(o.grande ? o.valor >> (8 * (o.largura - 1 - k)) : o.valor >> (8 * k));
      std::vector<uint32_t> onde = c_->rom_do_endereco(o.endereco + k);
      if (o.comparar < 0 && onde.size() > 1) onde.resize(1);
      for (const uint32_t p : onde) {
        if (p >= r.size() || (o.comparar >= 0 && r[p] != static_cast<uint8_t>(o.comparar))) continue;
        l.rom_antes.emplace_back(p, r[p]);
        r[p] = v, achou = mexeu = true;
      }
    }
    if (!achou && o.comparar >= 0) continue;   // o banco certo ainda não tem o byte: normal nos jogos com banco
    if (!achou) {
      for (auto it = l.rom_antes.rbegin(); it != l.rom_antes.rend(); ++it) r[it->first] = it->second;
      if (mexeu) c_->rom_mudou();
      return erro = "o endereço " + hex(o.endereco, 6) + " não é da ROM", false;
    }
  }
  if (mexeu) c_->rom_mudou();
  ligadas_.push_back(std::move(l));
  return true;
}

void MotorTrapacas::desligar(unsigned indice) {
  for (auto it = ligadas_.begin(); it != ligadas_.end(); ++it) {
    if (it->indice != indice) continue;
    if (!it->rom_antes.empty() && c_) {
      const std::span<uint8_t> r = c_->memoria_rom();
      for (auto b = it->rom_antes.rbegin(); b != it->rom_antes.rend(); ++b)
        if (b->first < r.size()) r[b->first] = b->second;
      c_->rom_mudou();
    }
    ligadas_.erase(it);
    return;
  }
}

void MotorTrapacas::esquecer() {
  while (!ligadas_.empty()) desligar(ligadas_.back().indice);
}

bool MotorTrapacas::ponteiro(const OpTrapaca& o, uint32_t k, uint8_t*& p) {
  uint32_t ra = 0;
  if (o.ra) ra = o.endereco + k;
  else if (!endereco_ra(sistema_, o.endereco + k, ra)) return false;
  for (const TrechoMemoria& t : trechos_) {
    if (ra < t.inicio || ra - t.inicio >= t.tamanho || !t.p) continue;
    p = const_cast<uint8_t*>(t.p) + ((ra - t.inicio) ^ t.troca);   // a memória é do núcleo: o trecho só a mostra
    return true;
  }
  return false;
}

bool MotorTrapacas::ler(const OpTrapaca& o, uint32_t& v) {
  v = 0;
  for (uint32_t k = 0; k < o.largura; k++) {
    uint8_t* p = nullptr;
    if (!ponteiro(o, k, p)) return false;
    v |= static_cast<uint32_t>(*p) << (o.grande ? 8 * (o.largura - 1 - k) : 8 * k);
  }
  return true;
}

void MotorTrapacas::gravar(const OpTrapaca& o, uint32_t v) {
  for (uint32_t k = 0; k < o.largura; k++) {
    uint8_t* p = nullptr;
    if (ponteiro(o, k, p)) *p = static_cast<uint8_t>(o.grande ? v >> (8 * (o.largura - 1 - k)) : v >> (8 * k));
  }
}

void MotorTrapacas::rodar(const std::vector<OpTrapaca>& ops) {
  for (size_t i = 0; i < ops.size(); i++) {
    const OpTrapaca& o = ops[i];
    const uint32_t masc = o.largura == 4 ? 0xFFFFFFFFu : (1u << (8 * o.largura)) - 1;
    uint32_t v = 0;
    switch (o.tipo) {
      case OpTrapaca::Gravar: gravar(o, o.valor); break;
      case OpTrapaca::Somar: if (ler(o, v)) gravar(o, (v + o.valor) & masc); break;
      case OpTrapaca::Subtrair: if (ler(o, v)) gravar(o, (v - o.valor) & masc); break;
      case OpTrapaca::SeIgual:
      case OpTrapaca::SeDiferente: {
        const bool ok = ler(o, v) && ((v == (o.valor & masc)) == (o.tipo == OpTrapaca::SeIgual));
        if (!ok) i += o.pula;
        break;
      }
      case OpTrapaca::Rom: case OpTrapaca::Nada: break;
    }
  }
}

void MotorTrapacas::quadro() {
  if (!c_ || ligadas_.empty()) return;
  trechos_ = c_->memoria_conquistas();
  for (const Ligada& l : ligadas_) rodar(l.ops);
}

}  // namespace rhemu
