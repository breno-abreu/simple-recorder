// Track.h - modelo de dados da faixa única + cache de picos para desenhar a forma de onda.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

constexpr int kChannels = 2;          // a faixa é sempre armazenada em estéreo intercalado (L,R,L,R...)
constexpr int kSampleRate = 48000;    // taxa de amostragem do projeto

struct Track {
    std::vector<float> data;  // amostras float32 intercaladas
    int64_t offset = 0;       // posição na linha do tempo (em frames) do primeiro frame de 'data'

    int64_t frames() const { return (int64_t)data.size() / kChannels; }
    int64_t end() const { return offset + frames(); }
    bool empty() const { return data.empty(); }
};

namespace TrackOps {

// Escreve 'n' frames na posição 'pos' da linha do tempo (sobrescreve o que houver ali).
// Retorna true se o início da faixa mudou (dados foram inseridos antes do começo).
inline bool write(Track& t, int64_t pos, const float* src, int64_t n) {
    bool structural = false;
    if (t.empty()) {
        t.offset = pos;
        structural = true;
    } else if (pos < t.offset) {
        int64_t pad = t.offset - pos;
        t.data.insert(t.data.begin(), (size_t)(pad * kChannels), 0.f);
        t.offset = pos;
        structural = true;
    }
    int64_t local = pos - t.offset;
    size_t need = (size_t)((local + n) * kChannels);
    if (t.data.size() < need) {
        if (t.data.capacity() < need) t.data.reserve(std::max(need, t.data.capacity() * 3 / 2));
        t.data.resize(need, 0.f);
    }
    std::copy(src, src + n * kChannels, t.data.begin() + local * kChannels);
    return structural;
}

// Apaga o intervalo [a, b) da linha do tempo.
// ripple = false: deixa silêncio no lugar (as pontas são cortadas).
// ripple = true : remove o trecho e puxa o restante para a esquerda.
inline bool erase(Track& t, int64_t a, int64_t b, bool ripple) {
    if (b <= a || t.empty()) return false;
    a = std::max<int64_t>(a, 0);
    const int64_t origOffset = t.offset;
    int64_t shiftBefore = 0;
    if (ripple && a < origOffset) shiftBefore = std::min(b, origOffset) - a;

    int64_t ca = std::max(a, t.offset), cb = std::min(b, t.end());
    bool changed = shiftBefore > 0;
    if (cb > ca) {
        changed = true;
        int64_t la = ca - t.offset, lb = cb - t.offset, n = t.frames();
        auto it0 = t.data.begin() + la * kChannels, it1 = t.data.begin() + lb * kChannels;
        if (la == 0 && lb == n) {
            t.data.clear();
            t.offset = 0;
            return true;
        } else if (la == 0) {
            t.data.erase(it0, it1);
            if (!ripple) t.offset += lb;
        } else if (lb == n) {
            t.data.erase(it0, it1);
        } else if (ripple) {
            t.data.erase(it0, it1);
        } else {
            std::fill(it0, it1, 0.f);
        }
    }
    t.offset = std::max<int64_t>(0, t.offset - shiftBefore);
    return changed;
}

}  // namespace TrackOps

// Guarda mínimos/máximos por bloco para desenhar rapidamente faixas longas.
struct PeakCache {
    static constexpr int64_t kBlock = 256;
    std::vector<float> mn, mx;

    void rebuild(const Track& t) {
        mn.clear();
        mx.clear();
        update(t, 0, t.frames());
    }

    // Atualiza os blocos que cobrem os frames locais [from, to).
    void update(const Track& t, int64_t from, int64_t to) {
        const int64_t frames = t.frames();
        const size_t nb = (size_t)((frames + kBlock - 1) / kBlock);
        mn.resize(nb, 0.f);
        mx.resize(nb, 0.f);
        from = std::max<int64_t>(0, from);
        to = std::min(to, frames);
        if (to <= from) return;
        for (int64_t b = from / kBlock; b <= (to - 1) / kBlock && b < (int64_t)nb; ++b) {
            int64_t f0 = b * kBlock, f1 = std::min(f0 + kBlock, frames);
            float lo = 0.f, hi = 0.f;
            const float* p = t.data.data() + f0 * kChannels;
            for (int64_t i = 0; i < (f1 - f0) * kChannels; ++i) {
                lo = std::min(lo, p[i]);
                hi = std::max(hi, p[i]);
            }
            mn[(size_t)b] = lo;
            mx[(size_t)b] = hi;
        }
    }

    // Mínimo/máximo (dos dois canais) dos frames locais [a, b).
    void range(const Track& t, int64_t a, int64_t b, float& lo, float& hi) const {
        const int64_t frames = t.frames();
        a = std::clamp<int64_t>(a, 0, frames);
        b = std::clamp<int64_t>(b, 0, frames);
        lo = hi = 0.f;
        if (b <= a) return;
        if (b - a >= kBlock * 2) {
            int64_t b0 = a / kBlock, b1 = std::min<int64_t>((b - 1) / kBlock, (int64_t)mn.size() - 1);
            for (int64_t k = b0; k <= b1; ++k) {
                lo = std::min(lo, mn[(size_t)k]);
                hi = std::max(hi, mx[(size_t)k]);
            }
        } else {
            const float* p = t.data.data() + a * kChannels;
            for (int64_t i = 0; i < (b - a) * kChannels; ++i) {
                lo = std::min(lo, p[i]);
                hi = std::max(hi, p[i]);
            }
        }
    }
};
