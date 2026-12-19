/* SPDX-License-Identifier: MIT */
#pragma once

#include <cstdint>
#include <numeric>

namespace retro::presentation {

struct Aspect {
    int num;
    int den;
};

// Read a complete positive W:H pair. Bound each term before doing products.
inline bool parse_aspect(const char* text, Aspect& out) {
    if (!text) return false;
    const auto term = [&]() {
        int value = 0, digits = 0;
        while (*text >= '0' && *text <= '9') {
            value = value * 10 + (*text++ - '0');
            if (++digits > 4) return 0;
        }
        return value;
    };
    const int n = term();
    if (!n || *text++ != ':') return false;
    const int d = term();
    if (!d || *text) return false;
    out = {n, d};
    return true;
}

inline bool wider(Aspect a, Aspect b) {
    return int64_t(a.num) * b.den > int64_t(b.num) * a.den;
}

// Showing 16:9 over a 10:7 picture expands by 56/45. A renderer calibrated
// to 4:3 should therefore receive 224:135. Swap reference and base to convert
// a renderer width limit back into display coordinates. Inputs are positive
// ratios of ordinary display dimensions.
inline Aspect expanded_aspect(Aspect target, Aspect base, Aspect reference) {
    if (!wider(target, base)) return reference;
    if (!wider(base, reference) && !wider(reference, base)) return target;
    int64_t n = int64_t(target.num) * base.den * reference.num;
    int64_t d = int64_t(target.den) * base.num * reference.den;
    const auto gcd = std::gcd(n, d);
    n /= gcd;
    d /= gcd;
    // Bound fixed-point rasterizer products even for relatively prime
    // custom dimensions combined with an arbitrary window size.
    const auto scale = ((n > d ? n : d) + 32766) / 32767;
    if (scale > 1) {
        n = (n + scale / 2) / scale;
        d = (d + scale / 2) / scale;
    }
    return {int(n ? n : 1), int(d ? d : 1)};
}

} // namespace retro::presentation
