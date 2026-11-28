#include "core/model.h"

#include <random>

namespace zn {

std::string newUuidBytes() {
    static std::mt19937_64 rng{std::random_device{}() ^ (uint64_t)unixNowMs()};
    uint64_t ms = (uint64_t)unixNowMs();
    uint64_t r1 = rng(), r2 = rng();
    std::string b(16, '\0');
    for (int i = 0; i < 6; ++i) b[i] = char((ms >> (8 * (5 - i))) & 0xFF);
    for (int i = 6; i < 16; ++i) b[i] = char(((i < 12 ? r1 : r2) >> (8 * (i % 8))) & 0xFF);
    b[6] = char((b[6] & 0x0F) | 0x70);
    b[8] = char((b[8] & 0x3F) | 0x80);
    return b;
}

std::string uuidHex(const std::string& raw) {
    static const char* h = "0123456789abcdef";
    std::string o;
    for (size_t i = 0; i < raw.size(); ++i) {
        unsigned char c = (unsigned char)raw[i];
        o += h[c >> 4];
        o += h[c & 15];
        if (i == 3 || i == 5 || i == 7 || i == 9) o += '-';
    }
    return o;
}

}  // namespace zn
