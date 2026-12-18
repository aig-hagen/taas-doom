#include "io/parser.h"

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <stdexcept>
#include <vector>

namespace doom {

namespace {

inline bool is_space(char c) { return c == ' ' || c == '\t' || c == '\r'; }

[[noreturn]] void fail(const std::string& msg, uint64_t line) {
    throw std::runtime_error("parse error (line " + std::to_string(line) + "): " + msg);
}

// Reads an unsigned integer at p; advances p. Returns false if no digit is present.
inline bool read_uint(const char*& p, const char* end, uint64_t& out) {
    while (p < end && is_space(*p)) ++p;
    if (p >= end || *p < '0' || *p > '9') return false;
    uint64_t v = 0;
    while (p < end && *p >= '0' && *p <= '9') {
        v = v * 10 + static_cast<uint64_t>(*p - '0');
        if (v > 0xFFFFFFFFull) return false;
        ++p;
    }
    out = v;
    return true;
}

inline void skip_line(const char*& p, const char* end) {
    while (p < end && *p != '\n') ++p;
    if (p < end) ++p;
}

}  // namespace

AF parse_af_buffer(const char* data, size_t size) {
    const char* p = data;
    const char* end = data + size;
    uint64_t line = 0;
    bool have_header = false;
    uint64_t n = 0;
    std::vector<arg_t> src, dst;
    src.reserve(size / 8);
    dst.reserve(size / 8);

    while (p < end) {
        ++line;
        while (p < end && is_space(*p)) ++p;
        if (p >= end) break;
        const char c = *p;
        if (c == '\n') {  // blank line
            ++p;
            continue;
        }
        if (c == '#') {
            skip_line(p, end);
            continue;
        }
        if (c == 'p') {
            if (have_header) fail("duplicate p-line", line);
            ++p;
            while (p < end && is_space(*p)) ++p;
            if (end - p < 2 || p[0] != 'a' || p[1] != 'f') fail("expected 'p af <n>'", line);
            p += 2;
            if (!read_uint(p, end, n)) fail("missing argument count", line);
            have_header = true;
            skip_line(p, end);
            continue;
        }
        if (!have_header) fail("attack before p-line", line);
        uint64_t a = 0, b = 0;
        if (!read_uint(p, end, a) || !read_uint(p, end, b)) fail("expected '<i> <j>'", line);
        if (a < 1 || a > n || b < 1 || b > n) fail("argument id out of range", line);
        src.push_back(static_cast<arg_t>(a - 1));
        dst.push_back(static_cast<arg_t>(b - 1));
        while (p < end && is_space(*p)) ++p;
        if (p < end && *p != '\n') fail("trailing characters", line);
        if (p < end) ++p;
    }
    if (!have_header) fail("missing p-line", line);
    return build_af(static_cast<arg_t>(n), src, dst);
}

AF parse_af_file(const std::string& path) {
    const int fd = ::open(path.c_str(), O_RDONLY);
    if (fd < 0) throw std::runtime_error("cannot open " + path);
    struct stat st {};
    if (::fstat(fd, &st) != 0) {
        ::close(fd);
        throw std::runtime_error("cannot stat " + path);
    }
    const size_t size = static_cast<size_t>(st.st_size);
    if (size == 0) {
        ::close(fd);
        throw std::runtime_error("empty file " + path);
    }
    void* map = ::mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
    ::close(fd);
    if (map == MAP_FAILED) throw std::runtime_error("cannot mmap " + path);
    ::madvise(map, size, MADV_SEQUENTIAL);
    try {
        AF af = parse_af_buffer(static_cast<const char*>(map), size);
        ::munmap(map, size);
        return af;
    } catch (...) {
        ::munmap(map, size);
        throw;
    }
}

}  // namespace doom
