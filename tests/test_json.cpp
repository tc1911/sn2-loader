#include "json.h"

#include <iostream>
#include <string>

namespace {

int failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "line " << line << ": CHECK failed: " << expression
                  << "\n";
        ++failures;
    }
}

}  // namespace

#define CHECK(condition) check((condition), #condition, __LINE__)

int main() {
    const char* valid =
        R"({"a":1,"b":[true,null,"x"],"c":{"d":-2.5e1},"e":"\u0041\u4F60"})";
    sn2::Json json;
    std::string error;
    CHECK(sn2::parse_json(valid, json, error));
    CHECK(error.empty());
    CHECK(json.type() == sn2::Json::Type::Object);
    CHECK(json.find("missing") == nullptr);
    CHECK(json.find("a") != nullptr);
    CHECK(json.find("a")->as_number() == 1.0);
    CHECK(json.find("b") != nullptr);
    const auto& array = json.find("b")->as_array();
    CHECK(array.size() == 3);
    CHECK(array[0].as_bool() == true);
    CHECK(array[1].is_null());
    CHECK(array[2].as_string() == "x");
    CHECK(json.find("c") != nullptr);
    CHECK(json.find("c")->find("d") != nullptr);
    CHECK(json.find("c")->find("d")->as_number() == -25.0);
    CHECK(json.find("e") != nullptr);
    CHECK(json.find("e")->as_string() == "A你");

    const std::string bom = "\xEF\xBB\xBF{\"ok\":true}";
    sn2::Json bom_json;
    error.clear();
    CHECK(sn2::parse_json(bom, bom_json, error));
    CHECK(bom_json.find("ok") != nullptr);
    CHECK(bom_json.find("ok")->as_bool() == true);

    auto expect_fail = [](const char* text) {
        sn2::Json value;
        std::string message;
        const bool ok = sn2::parse_json(text, value, message);
        CHECK(!ok);
        CHECK(!message.empty());
    };

    expect_fail("");
    expect_fail("{\"a\":1,}");
    expect_fail("{\"a\" 1}");
    expect_fail("{a:1}");
    expect_fail("{\"a\":1} trailing");
    expect_fail("{\"a\":1,\"a\":2}");
    expect_fail("\"\\q\"");
    expect_fail("[1,]");
    expect_fail("01");
    expect_fail("1.");
    expect_fail("-");
    expect_fail("\"a\nb\"");

    std::string deep;
    for (int i = 0; i < 100; ++i) {
        deep.push_back('[');
    }
    for (int i = 0; i < 100; ++i) {
        deep.push_back(']');
    }
    expect_fail(deep.c_str());

    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    return 0;
}
