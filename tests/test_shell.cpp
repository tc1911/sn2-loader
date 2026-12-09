#include "shell.h"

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
    using namespace sn2;

    std::string last;
    Shell shell([&last](const std::string& line) {
        last = line;
        return line == "help" ? std::string("one\ntwo\n") : std::string();
    });

    for (char c : std::string("helpx")) {
        shell.feed(c);
    }
    CHECK(shell.input() == "helpx");
    shell.feed('\b');
    CHECK(shell.input() == "help");
    CHECK(shell.submit());
    CHECK(last == "help");
    CHECK(shell.input().empty());
    CHECK(shell.lines().size() == 2);
    CHECK(shell.lines()[0] == "one");
    CHECK(shell.lines()[1] == "two");

    shell.feed('a');
    shell.feed('b');
    shell.feed(0x15);
    CHECK(shell.input().empty());
    shell.feed('x');
    shell.feed('\r');
    CHECK(last == "x");

    shell.feed('n');
    shell.feed('e');
    shell.feed('w');
    shell.feed('\n');
    CHECK(last == "new");

    shell.history_previous();
    CHECK(shell.input() == "new");
    shell.history_previous();
    CHECK(shell.input() == "x");
    shell.history_previous();
    CHECK(shell.input() == "help");
    shell.history_next();
    CHECK(shell.input() == "x");
    shell.history_next();
    CHECK(shell.input() == "new");
    shell.history_next();
    CHECK(shell.input().empty());

    shell.clear();
    CHECK(shell.lines().empty());

    // Paste: control characters and newlines are dropped, input is capped.
    shell.feed('a');
    shell.insert("bc\r\ndef\t");
    CHECK(shell.input() == "abcdef");
    shell.insert(std::string(600, 'x'));
    CHECK(shell.input().size() == 512);
    for (int i = 0; i < 1200; ++i) {
        shell.print(std::to_string(i) + "\n");
    }
    CHECK(shell.lines().size() == 1000);
    CHECK(shell.lines().front() == "200");
    CHECK(shell.lines().back() == "1199");

    const std::vector<std::string> tail = shell.visible(3);
    CHECK(tail.size() == 3);
    CHECK(tail[0] == "1197");
    CHECK(tail[2] == "1199");

    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    return 0;
}
