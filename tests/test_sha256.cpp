#include "sha256.h"

#include <algorithm>
#include <iostream>
#include <string>

namespace {
int failures = 0;
void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "line " << line << ": CHECK failed: " << expression << "\n";
        ++failures;
    }
}
}  // namespace

#define CHECK(condition) check((condition), #condition, __LINE__)

int main() {
    struct Vector {
        const char* text;
        const char* hex;
    };
    const Vector vectors[] = {
        {"", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
        {"abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
        {"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
         "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"},
        {"The quick brown fox jumps over the lazy dog",
         "d7a8fbb307d7809469ca9abcb0082e4f8d5651e46d3cdb762d02d0bf37c9e592"},
    };

    for (const Vector& vector : vectors) {
        std::string hex;
        CHECK(sn2::sha256_text(vector.text, hex));
        CHECK(hex == vector.hex);
    }

    // 1,000,000 'a' - crosses many blocks and exercises the padding path.
    std::string big(1000000, 'a');
    std::string hex;
    CHECK(sn2::sha256_text(big, hex));
    CHECK(hex == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");

    // Streaming in odd chunk sizes must match a one-shot hash.
    sn2::Sha256 streamed;
    const std::string text = "streamed input in 3 byte chunks";
    for (std::size_t i = 0; i < text.size(); i += 3) {
        streamed.update(text.data() + i, std::min<std::size_t>(3, text.size() - i));
    }
    std::string expected;
    CHECK(sn2::sha256_text(text, expected));
    CHECK(streamed.hex_digest() == expected);

    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "sha256 ok\n";
    return 0;
}
