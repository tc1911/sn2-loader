#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace sn2 {

class Shell {
public:
    using Executor = std::function<std::string(const std::string&)>;

    explicit Shell(Executor executor);

    void feed(char c);
    // Appends pasted text: control characters and newlines are dropped, the
    // rest is clipped to the input limit.
    void insert(const std::string& text);
    bool submit();

    void print(const std::string& text);
    void clear();

    const std::string& input() const;
    const std::vector<std::string>& lines() const;
    std::vector<std::string> visible(std::size_t max) const;

    void history_previous();
    void history_next();

private:
    static constexpr std::size_t kMaxLines = 1000;
    static constexpr std::size_t kMaxInput = 512;

    Executor executor_;
    std::string input_;
    std::vector<std::string> lines_;
    std::vector<std::string> history_;
    std::size_t history_index_ = 0;
};

}  // namespace sn2
