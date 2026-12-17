#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <random>

// The seed and step number are enough to replay a failed sequence.
struct Chaos {
    const unsigned seed;
    std::mt19937 random;
    unsigned step = 0;
    explicit Chaos(unsigned value) : seed(value), random(value) {}
    unsigned pick(unsigned count) { return random() % count; }
    void check(bool valid, const char *what) const
    {
        if (!valid) {
            std::fprintf(stderr, "Chaos seed=%u step=%u: %s\n", seed, step, what);
            std::abort();
        }
    }
    static unsigned setting(const char *key, unsigned fallback)
    {
        const auto *v = std::getenv(key);
        if (!v || !*v)
            return fallback;
        char *end = nullptr;
        const auto n = std::strtoul(v, &end, 0);
        if (*end || n > UINT32_MAX)
            std::abort();
        return unsigned(n);
    }
};
