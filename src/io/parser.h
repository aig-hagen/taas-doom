// Parser for the ICCMA'23+ AF format:
//   p af <n>
//   <i> <j>        (argument i attacks argument j, 1-based)
//   # comment
#pragma once

#include <string>

#include "graph/af.h"

namespace doom {

// Parses the file via mmap. Throws std::runtime_error on malformed input.
AF parse_af_file(const std::string& path);

// Parses an in-memory buffer (used by tests).
AF parse_af_buffer(const char* data, size_t size);

}  // namespace doom
