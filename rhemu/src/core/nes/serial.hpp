// RH-Emu — gravação e leitura de estado do NES (bytes crus, na mesma ordem nos dois sentidos).
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace rhemu::nes {

class Serial {
public:
    explicit Serial(std::vector<uint8_t>& saida) : saida_(&saida) {}
    Serial(const uint8_t* dados, size_t n) : ent_(dados), n_(n) {}
    bool salvando() const { return saida_ != nullptr; }
    bool ok() const { return ok_; }
    void bytes(void* p, size_t n) {
        if (saida_) {
            const uint8_t* b = static_cast<const uint8_t*>(p);
            saida_->insert(saida_->end(), b, b + n);
        } else if (pos_ + n <= n_) {
            std::memcpy(p, ent_ + pos_, n);
            pos_ += n;
        } else {
            ok_ = false;
        }
    }
    template <class T> void campo(T& v) { bytes(&v, sizeof v); }
    void vetor(std::vector<uint8_t>& v) {
        uint32_t n = (uint32_t)v.size();
        campo(n);
        if (!saida_ && n != v.size()) { ok_ = false; return; }
        if (n) bytes(v.data(), n);
    }

private:
    std::vector<uint8_t>* saida_ = nullptr;
    const uint8_t* ent_ = nullptr;
    size_t n_ = 0, pos_ = 0;
    bool ok_ = true;
};

}  // namespace rhemu::nes
