// A tiny process for the tests to read and write: it maps a page, fills it
// with known values, prints where they are, and changes them on command.

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/mman.h>

struct Values {
    uint32_t i32;
    uint32_t padding0;
    uint64_t i64;
    float f;
    uint32_t padding1;
    double d;
    char text[32];
};

int main() {
    constexpr size_t size = 1024 * 1024;
    auto *base = static_cast<unsigned char *>(mmap(nullptr, size, PROT_READ | PROT_WRITE,
                                                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    if (base == MAP_FAILED)
        return 1;
    std::memset(base, 0, size);
    auto *values = reinterpret_cast<Values *>(base + 0x100);
    values->i32 = 123456;
    values->i64 = 0x1234567890LL;
    values->f = 1.5f;
    values->d = 2.25;
    std::strcpy(values->text, "kook-test-value");

    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    std::printf("{\"base\":\"0x%llx\",\"size\":%zu,\"i32\":\"0x%llx\",\"i64\":\"0x%llx\","
                "\"f\":\"0x%llx\",\"d\":\"0x%llx\"}\n",
                (unsigned long long)(uintptr_t)base, size, (unsigned long long)(uintptr_t)&values->i32,
                (unsigned long long)(uintptr_t)&values->i64, (unsigned long long)(uintptr_t)&values->f,
                (unsigned long long)(uintptr_t)&values->d);
    std::fflush(stdout);

    char line[256];
    while (std::fgets(line, sizeof line, stdin)) {
        if (std::strncmp(line, "set-i32 ", 8) == 0)
            values->i32 = uint32_t(std::strtoul(line + 8, nullptr, 0));
        else if (std::strncmp(line, "mutate", 6) == 0)
            values->i32 += 1;
        else if (std::strncmp(line, "get-i32", 7) == 0)
            std::printf("{\"i32\":%u}\n", values->i32);
        else if (std::strncmp(line, "quit", 4) == 0)
            break;
        std::fflush(stdout);
    }
    return 0;
}