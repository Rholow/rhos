// RH-Emu — leitor de JSON mínimo para os testes (SingleStepTests). Só números, textos, nulo, booleanos,
// listas e objetos; para no primeiro erro (os arquivos baixados podem vir cortados de propósito).
#pragma once
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace json_mini {

struct Valor {
    enum Tipo { Nulo, Num, Texto, Lista, Objeto, Bool } tipo = Nulo;
    double num = 0;
    std::string texto;
    std::vector<Valor> lista;
    std::vector<std::pair<std::string, Valor>> campos;

    const Valor& operator[](const std::string& k) const {
        static const Valor nada;
        for (const auto& c : campos)
            if (c.first == k) return c.second;
        return nada;
    }
    const Valor& operator[](size_t i) const {
        static const Valor nada;
        return i < lista.size() ? lista[i] : nada;
    }
    uint32_t u() const { return (uint32_t)(int64_t)num; }
    int64_t i64() const { return (int64_t)num; }
    bool nulo() const { return tipo == Nulo; }
};

class Leitor {
public:
    Leitor(const char* p, const char* fim) : p_(p), fim_(fim) {}
    // Lê os elementos de uma lista no topo, um por vez (false = acabou ou cortado).
    bool comecar_lista() {
        espaco();
        if (p_ < fim_ && *p_ == '[') { p_++; return true; }
        return false;
    }
    bool proximo(Valor& v) {
        espaco();
        if (p_ < fim_ && *p_ == ',') p_++;
        espaco();
        if (p_ >= fim_ || *p_ == ']') return false;
        const char* guarda = p_;
        if (!valor(v)) { p_ = guarda; return false; }
        return true;
    }

private:
    const char* p_;
    const char* fim_;
    void espaco() { while (p_ < fim_ && (*p_ == ' ' || *p_ == '\n' || *p_ == '\r' || *p_ == '\t')) p_++; }
    bool valor(Valor& v) {
        espaco();
        if (p_ >= fim_) return false;
        const char c = *p_;
        if (c == '{') {
            v.tipo = Valor::Objeto;
            p_++;
            espaco();
            if (p_ < fim_ && *p_ == '}') { p_++; return true; }
            for (;;) {
                espaco();
                std::string k;
                if (!texto(k)) return false;
                espaco();
                if (p_ >= fim_ || *p_ != ':') return false;
                p_++;
                Valor x;
                if (!valor(x)) return false;
                v.campos.emplace_back(std::move(k), std::move(x));
                espaco();
                if (p_ >= fim_) return false;
                if (*p_ == ',') { p_++; continue; }
                if (*p_ == '}') { p_++; return true; }
                return false;
            }
        }
        if (c == '[') {
            v.tipo = Valor::Lista;
            p_++;
            espaco();
            if (p_ < fim_ && *p_ == ']') { p_++; return true; }
            for (;;) {
                Valor x;
                if (!valor(x)) return false;
                v.lista.push_back(std::move(x));
                espaco();
                if (p_ >= fim_) return false;
                if (*p_ == ',') { p_++; continue; }
                if (*p_ == ']') { p_++; return true; }
                return false;
            }
        }
        if (c == '"') { v.tipo = Valor::Texto; return texto(v.texto); }
        if (c == 'n') { if (fim_ - p_ < 4) return false; p_ += 4; v.tipo = Valor::Nulo; return true; }
        if (c == 't') { if (fim_ - p_ < 4) return false; p_ += 4; v.tipo = Valor::Bool; v.num = 1; return true; }
        if (c == 'f') { if (fim_ - p_ < 5) return false; p_ += 5; v.tipo = Valor::Bool; v.num = 0; return true; }
        const char* ini = p_;
        while (p_ < fim_ && (std::isdigit((unsigned char)*p_) || *p_ == '-' || *p_ == '+' || *p_ == '.' || *p_ == 'e' || *p_ == 'E')) p_++;
        if (p_ == ini || p_ >= fim_) return false;
        v.tipo = Valor::Num;
        v.num = std::strtod(std::string(ini, p_).c_str(), nullptr);
        return true;
    }
    bool texto(std::string& s) {
        if (p_ >= fim_ || *p_ != '"') return false;
        p_++;
        while (p_ < fim_ && *p_ != '"') {
            if (*p_ == '\\' && p_ + 1 < fim_) p_++;
            s.push_back(*p_++);
        }
        if (p_ >= fim_) return false;
        p_++;
        return true;
    }
};

}  // namespace json_mini
