// RH-Emu — grava ou lê o estado salvo com a mesma função `arq` de cada objeto: uma lista de campos só, sem poder divergir.
#pragma once
#include <cstdint>
#include <cstring>
#include <deque>
#include <map>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace rhemu {

struct Arq {
    bool lendo = false, ok = true;
    int versao = 2;   // só o PSP usa: a do arquivo que está sendo lido
    std::vector<uint8_t>* s = nullptr;
    const uint8_t *p = nullptr, *fim = nullptr;
    void bytes(void* d, size_t n) {
        if (!lendo) {
            const auto* b = static_cast<const uint8_t*>(d);
            s->insert(s->end(), b, b + n);
        } else if (!ok || (size_t)(fim - p) < n) {
            ok = false;
        } else {
            std::memcpy(d, p, n), p += n;
        }
    }
    // Memória grande: só as páginas de 4 KB que não são zero.
    void memoria(uint8_t* d, size_t n) {
        constexpr size_t kPag = 4096;
        for (size_t o = 0; o < n && ok; o += kPag) {
            const size_t m = n - o < kPag ? n - o : kPag;
            uint8_t tem = !lendo && !zerada(d + o, m);
            v(tem);
            if (tem) bytes(d + o, m);
            else if (lendo && ok) std::memset(d + o, 0, m);
        }
    }
    template <class T> void v(T& x) {
        static_assert(std::is_trivially_copyable_v<T>);
        bytes(&x, sizeof x);
    }
    void v(std::string& x) { lista(x); }
    template <class T> void v(std::vector<T>& x) { lista(x); }
    void v(std::vector<bool>& x) {
        std::vector<uint8_t> t(x.begin(), x.end());
        lista(t);
        if (lendo) x.assign(t.begin(), t.end());
    }
    template <class T> void v(std::deque<T>& x) {
        std::vector<T> t(x.begin(), x.end());
        lista(t);
        if (lendo) x.assign(t.begin(), t.end());
    }
    template <class A, class B> void v(std::pair<A, B>& x) { item(x.first), item(x.second); }
    template <class K, class V> void v(std::map<K, V>& x) {
        uint32_t n = (uint32_t)x.size();
        v(n);
        if (!lendo) {
            for (auto& [k, e] : x) { K c = k; item(c), item(e); }
            return;
        }
        x.clear();
        for (uint32_t i = 0; i < n && ok; i++) {
            K c{};
            item(c);
            if (ok) item(x[c]);
        }
    }
    template <class... T> void vs(T&... x) { (item(x), ...); }

private:
    static bool zerada(const uint8_t* d, size_t n) { return !d[0] && !std::memcmp(d, d + 1, n - 1); }
    template <class T> void item(T& x) {
        if constexpr (requires { x.arq(*this); }) x.arq(*this);
        else v(x);
    }
    template <class L> void lista(L& x) {
        uint32_t n = (uint32_t)x.size();
        v(n);
        if (lendo) {
            if (!ok || n > (size_t)(fim - p)) return void(ok = false);
            x.resize(n);
        }
        if constexpr (std::is_trivially_copyable_v<typename L::value_type>) {
            if (n) bytes(x.data(), n * sizeof x[0]);
        } else {
            for (auto& e : x) item(e);
        }
    }
};
}  // namespace rhemu
