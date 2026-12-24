#include "json.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace rhemu::rede {

struct LeitorJson {
  const char *p, *fim;
  int fundo = 0;

  void espacos() { while (p < fim && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++; }
  bool palavra(const char* t) {
    const size_t n = std::strlen(t);
    if (static_cast<size_t>(fim - p) < n || std::memcmp(p, t, n) != 0) return false;
    p += n;
    return true;
  }
  static void utf8(std::string& s, unsigned c) {
    if (c < 0x80) s += static_cast<char>(c);
    else if (c < 0x800) s += static_cast<char>(0xC0 | c >> 6), s += static_cast<char>(0x80 | (c & 63));
    else if (c < 0x10000) s += static_cast<char>(0xE0 | c >> 12), s += static_cast<char>(0x80 | (c >> 6 & 63)), s += static_cast<char>(0x80 | (c & 63));
    else s += static_cast<char>(0xF0 | c >> 18), s += static_cast<char>(0x80 | (c >> 12 & 63)), s += static_cast<char>(0x80 | (c >> 6 & 63)), s += static_cast<char>(0x80 | (c & 63));
  }
  bool hexa(unsigned& c) {
    if (fim - p < 4) return false;
    c = 0;
    for (int k = 0; k < 4; k++, p++) {
      const char x = *p;
      const int d = x >= '0' && x <= '9' ? x - '0' : x >= 'a' && x <= 'f' ? x - 'a' + 10 : x >= 'A' && x <= 'F' ? x - 'A' + 10 : -1;
      if (d < 0) return false;
      c = c << 4 | static_cast<unsigned>(d);
    }
    return true;
  }
  bool cadeia(std::string& s) {
    if (p >= fim || *p != '"') return false;
    for (p++; p < fim && *p != '"';) {
      if (*p != '\\') { s += *p++; continue; }
      if (++p >= fim) return false;
      const char x = *p++;
      switch (x) {
        case 'n': s += '\n'; break;
        case 't': s += '\t'; break;
        case 'r': s += '\r'; break;
        case 'b': s += '\b'; break;
        case 'f': s += '\f'; break;
        case 'u': {
          unsigned c = 0, d = 0;
          if (!hexa(c)) return false;
          if (c >= 0xD800 && c < 0xDC00 && fim - p >= 6 && p[0] == '\\' && p[1] == 'u') {
            p += 2;
            if (!hexa(d)) return false;
            c = 0x10000 + ((c - 0xD800) << 10) + ((d - 0xDC00) & 0x3FF);
          }
          utf8(s, c);
          break;
        }
        default: s += x; break;
      }
    }
    if (p >= fim) return false;
    p++;
    return true;
  }
  bool valor(Json& j) {
    espacos();
    if (p >= fim || ++fundo > 64) return false;
    bool ok = true;
    if (*p == '{' || *p == '[') {
      const bool obj = *p++ == '{';
      j.tipo_ = obj ? Json::Objeto : Json::Lista;
      espacos();
      if (p < fim && *p == (obj ? '}' : ']')) p++;
      else
        for (;;) {
          std::string nome;
          Json f;
          espacos();
          if (obj) {
            if (!cadeia(nome)) return false;
            espacos();
            if (p >= fim || *p++ != ':') return false;
          }
          if (!valor(f)) return false;
          if (obj) j.c_.emplace_back(std::move(nome), std::move(f));
          else j.v_.push_back(std::move(f));
          espacos();
          if (p >= fim) return false;
          const char x = *p++;
          if (x == (obj ? '}' : ']')) break;
          if (x != ',') return false;
        }
    } else if (*p == '"') {
      j.tipo_ = Json::Texto;
      ok = cadeia(j.s_);
    } else if (palavra("true")) j.tipo_ = Json::Logico, j.n_ = 1;
    else if (palavra("false")) j.tipo_ = Json::Logico;
    else if (palavra("null")) j.tipo_ = Json::Nada;
    else {
      std::string t;
      while (p < fim && std::strchr("+-.0123456789eE", *p) && *p) t += *p++;
      char* f = nullptr;
      j.tipo_ = Json::Numero;
      j.n_ = std::strtod(t.c_str(), &f);
      ok = !t.empty() && !*f;
    }
    fundo--;
    return ok;
  }
};

const Json& Json::vazio() {
  static const Json v;
  return v;
}
bool Json::ler(const std::string& t, Json& j) {
  j = Json();
  LeitorJson l{t.data(), t.data() + t.size()};
  if (!l.valor(j)) { j = Json(); return false; }
  l.espacos();
  return l.p == l.fim;
}

std::string aspas(const std::string& t) {
  std::string r = "\"";
  for (const char c : t) {
    if (c == '"' || c == '\\') r += '\\', r += c;
    else if (static_cast<unsigned char>(c) < 0x20) {
      char b[8];
      std::snprintf(b, sizeof b, "\\u%04x", c);
      r += b;
    } else r += c;
  }
  return r + "\"";
}

}  // namespace rhemu::rede
