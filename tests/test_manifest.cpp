#include "manifest.h"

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
    const char* valid = R"({
        "id": "hello",
        "name": "Hello Plugin",
        "version": "0.1.0",
        "abi": 1,
        "compiler": "mingw-w64",
        "crt": "ucrt",
        "arch": "x64",
        "entry": "SN2_PluginEntry",
        "dll": "hello.dll"
    })";

    sn2::Manifest manifest;
    std::string error;
    CHECK(sn2::parse_manifest(valid, manifest, error));
    CHECK(error.empty());
    CHECK(manifest.id == "hello");
    CHECK(manifest.name == "Hello Plugin");
    CHECK(manifest.version == "0.1.0");
    CHECK(manifest.abi == 1);
    CHECK(manifest.compiler == "mingw-w64");
    CHECK(manifest.crt == "ucrt");
    CHECK(manifest.arch == "x64");
    CHECK(manifest.entry == "SN2_PluginEntry");
    CHECK(manifest.dll == "hello.dll");
    CHECK(manifest.enabled);

    const char* minimal = R"({
        "id": "x",
        "version": "1",
        "abi": 1,
        "compiler": "mingw-w64",
        "crt": "ucrt",
        "arch": "x64"
    })";
    CHECK(sn2::parse_manifest(minimal, manifest, error));
    CHECK(manifest.name == "x");
    CHECK(manifest.entry == "SN2_PluginEntry");
    CHECK(manifest.dll == "x.dll");
    CHECK(manifest.enabled);

    auto expect_bad = [](const char* text) {
        sn2::Manifest value;
        std::string message;
        CHECK(!sn2::parse_manifest(text, value, message));
        CHECK(!message.empty());
    };

    expect_bad(R"({"version":"1","abi":1,"compiler":"mingw-w64","crt":"ucrt","arch":"x64"})");
    expect_bad(R"({"id":"Bad","version":"1","abi":1,"compiler":"mingw-w64","crt":"ucrt","arch":"x64"})");
    expect_bad(R"({"id":"a/b","version":"1","abi":1,"compiler":"mingw-w64","crt":"ucrt","arch":"x64"})");
    expect_bad(R"({"id":"x","version":"1","abi":2,"compiler":"mingw-w64","crt":"ucrt","arch":"x64"})");
    expect_bad(R"({"id":"x","version":"1","abi":1.5,"compiler":"mingw-w64","crt":"ucrt","arch":"x64"})");
    expect_bad(R"({"id":"x","version":"1","abi":1,"compiler":"msvc","crt":"ucrt","arch":"x64"})");
    expect_bad(R"({"id":"x","version":"1","abi":1,"compiler":"mingw-w64","crt":"msvcrt","arch":"x64"})");
    expect_bad(R"({"id":"x","version":"1","abi":1,"compiler":"mingw-w64","crt":"ucrt","arch":"x86"})");
    expect_bad(R"({"id":"x","version":"1","abi":1,"compiler":"mingw-w64","crt":"ucrt","arch":"x64","dll":"../x.dll"})");
    expect_bad(R"({"id":"x","version":"1","abi":1,"compiler":"mingw-w64","crt":"ucrt","arch":"x64","dll":"x"})");
    expect_bad(R"({"id":"x","version":"1","abi":1,"compiler":"mingw-w64","crt":"ucrt","arch":"x64","entry":"1bad"})");
    expect_bad(R"({"id":"x","version":"1","abi":1,"compiler":"mingw-w64","crt":"ucrt","arch":"x64","extra":1})");
    expect_bad(R"({"id":"x","version":"1","abi":1,"compiler":"mingw-w64","crt":"ucrt","arch":"x64","enabled":"yes"})");
    expect_bad(R"({"id":"x","version":"","abi":1,"compiler":"mingw-w64","crt":"ucrt","arch":"x64"})");
    expect_bad(R"({"id":"x","version":"1","abi":1,"compiler":"mingw-w64","crt":"ucrt","arch":"x64","name":""})");
    expect_bad(R"({"id":"x","version":"1","abi":1,"compiler":"mingw-w64","crt":"ucrt","arch":"x64","dll":"HELLO.EXE"})");

    // sha256 + requires
    const char* deps = R"({
        "id": "x",
        "version": "1.2.3",
        "abi": 1,
        "compiler": "mingw-w64",
        "crt": "ucrt",
        "arch": "x64",
        "sha256": "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD",
        "requires": [
            {"id": "base", "min_version": "2.0"},
            {"id": "util"}
        ]
    })";
    CHECK(sn2::parse_manifest(deps, manifest, error));
    CHECK(manifest.sha256 == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(manifest.requires_plugins.size() == 2);
    CHECK(manifest.requires_plugins[0].id == "base");
    CHECK(manifest.requires_plugins[0].min_version == "2.0");
    CHECK(manifest.requires_plugins[1].id == "util");
    CHECK(manifest.requires_plugins[1].min_version.empty());

    expect_bad(R"({"id":"x","version":"1","abi":1,"compiler":"mingw-w64","crt":"ucrt","arch":"x64","sha256":"abc"})");
    expect_bad(R"({"id":"x","version":"1","abi":1,"compiler":"mingw-w64","crt":"ucrt","arch":"x64","sha256":"zz7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"})");
    expect_bad(R"({"id":"x","version":"1","abi":1,"compiler":"mingw-w64","crt":"ucrt","arch":"x64","requires":"base"})");
    expect_bad(R"({"id":"x","version":"1","abi":1,"compiler":"mingw-w64","crt":"ucrt","arch":"x64","requires":[{"min_version":"1"}]})");
    expect_bad(R"({"id":"x","version":"1","abi":1,"compiler":"mingw-w64","crt":"ucrt","arch":"x64","requires":[{"id":"Bad"}]})");
    expect_bad(R"({"id":"x","version":"1","abi":1,"compiler":"mingw-w64","crt":"ucrt","arch":"x64","requires":[{"id":"a","extra":1}]})");

    CHECK(sn2::compare_versions("1.2.3", "1.2.3") == 0);
    CHECK(sn2::compare_versions("1.2.3", "1.2") > 0);
    CHECK(sn2::compare_versions("1.2", "1.10") < 0);
    CHECK(sn2::compare_versions("2", "10") < 0);
    CHECK(sn2::compare_versions("1.0.0.1", "1.0.0") > 0);

    expect_bad("[]");
    expect_bad("{not json}");

    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    return 0;
}
