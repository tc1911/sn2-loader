#include "shell.h"

#include <utility>

namespace sn2 {

Shell::Shell(Executor executor) : executor_(std::move(executor)) {}

void Shell::feed(char c) {
    if (c == '\r' || c == '\n') {
        submit();
        return;
    }
    if (c == '\b') {
        if (!input_.empty()) {
            input_.pop_back();
        }
        return;
    }
    if (c == 0x15) {  // Ctrl+U
        input_.clear();
        return;
    }
    if (c >= 32 && c < 127 && input_.size() < kMaxInput) {
        input_.push_back(c);
    }
}

void Shell::insert(const std::string& text) {
    for (const char c : text) {
        if (c < 32 || c >= 127) {
            continue;
        }
        if (input_.size() >= kMaxInput) {
            break;
        }
        input_.push_back(c);
    }
}

bool Shell::submit() {
    if (input_.empty()) {
        return false;
    }
    const std::string line = input_;
    input_.clear();

    if (history_.empty() || history_.back() != line) {
        history_.push_back(line);
    }
    history_index_ = history_.size();

    if (executor_) {
        print(executor_(line));
    }
    return true;
}

void Shell::print(const std::string& text) {
    if (text.empty()) {
        return;
    }

    std::string current;
    for (char c : text) {
        if (c == '\n') {
            lines_.push_back(current);
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    if (!current.empty()) {
        lines_.push_back(current);
    }

    while (lines_.size() > kMaxLines) {
        lines_.erase(lines_.begin());
    }
}

void Shell::clear() {
    lines_.clear();
}

const std::string& Shell::input() const {
    return input_;
}

const std::vector<std::string>& Shell::lines() const {
    return lines_;
}

std::vector<std::string> Shell::visible(std::size_t max) const {
    if (max >= lines_.size()) {
        return lines_;
    }
    return std::vector<std::string>(lines_.end() - static_cast<std::ptrdiff_t>(max),
                                    lines_.end());
}

void Shell::history_previous() {
    if (history_.empty()) {
        return;
    }
    if (history_index_ > 0) {
        --history_index_;
    }
    input_ = history_[history_index_];
}

void Shell::history_next() {
    if (history_.empty()) {
        return;
    }
    if (history_index_ + 1 < history_.size()) {
        ++history_index_;
        input_ = history_[history_index_];
    } else {
        history_index_ = history_.size();
        input_.clear();
    }
}

}  // namespace sn2
