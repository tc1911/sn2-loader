#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace sn2 {

// Streaming SHA-256, used to verify the plugin DLL against the hash recorded in
// its manifest. Implemented here so the loader stays dependency free.
class Sha256 {
public:
    Sha256();

    void update(const void* data, std::size_t size);
    std::string hex_digest();

private:
    void transform(const std::uint8_t* block);

    std::uint32_t state_[8];
    std::uint8_t buffer_[64];
    std::size_t buffer_size_ = 0;
    std::uint64_t bit_count_ = 0;
};

bool sha256_file(const std::string& path, std::string& hex_digest);
bool sha256_text(const std::string& text, std::string& hex_digest);

}  // namespace sn2
