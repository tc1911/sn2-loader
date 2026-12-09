#include "json.h"

#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <utility>

namespace sn2 {
namespace {

constexpr int kMaxDepth = 64;

void append_utf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7F) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {}

    bool parse(Json& out, std::string& error) {
        skip_bom();
        skip_ws();
        if (!parse_value(out, 0)) {
            error = error_.empty() ? "invalid JSON" : error_;
            return false;
        }
        skip_ws();
        if (pos_ != text_.size()) {
            fail("trailing characters");
            error = error_;
            return false;
        }
        return true;
    }

private:
    void fail(const char* message) {
        if (!error_.empty()) {
            return;
        }
        std::size_t line = 1;
        std::size_t column = 1;
        for (std::size_t i = 0; i < pos_ && i < text_.size(); ++i) {
            if (text_[i] == '\n') {
                ++line;
                column = 1;
            } else {
                ++column;
            }
        }
        error_ = std::string(message) + " at line " + std::to_string(line) +
                 " column " + std::to_string(column);
    }

    void skip_bom() {
        if (text_.size() >= 3 &&
            static_cast<unsigned char>(text_[0]) == 0xEF &&
            static_cast<unsigned char>(text_[1]) == 0xBB &&
            static_cast<unsigned char>(text_[2]) == 0xBF) {
            pos_ = 3;
        }
    }

    void skip_ws() {
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool parse_value(Json& out, int depth) {
        if (depth > kMaxDepth) {
            fail("nesting too deep");
            return false;
        }
        skip_ws();
        if (pos_ >= text_.size()) {
            fail("unexpected end of input");
            return false;
        }
        const char c = text_[pos_];
        switch (c) {
            case '{':
                return parse_object(out, depth + 1);
            case '[':
                return parse_array(out, depth + 1);
            case '"': {
                std::string value;
                if (!parse_string(value)) {
                    return false;
                }
                out = Json::make_string(std::move(value));
                return true;
            }
            case 't':
                return parse_literal("true", Json::make_bool(true), out);
            case 'f':
                return parse_literal("false", Json::make_bool(false), out);
            case 'n':
                return parse_literal("null", Json(), out);
            default:
                if (c == '-' || (c >= '0' && c <= '9')) {
                    return parse_number(out);
                }
                fail("unexpected character");
                return false;
        }
    }

    bool parse_literal(std::string_view literal, Json value, Json& out) {
        if (text_.substr(pos_, literal.size()) != literal) {
            fail("invalid literal");
            return false;
        }
        pos_ += literal.size();
        out = std::move(value);
        return true;
    }

    bool parse_object(Json& out, int depth) {
        ++pos_;  // '{'
        std::map<std::string, Json> values;
        skip_ws();
        if (pos_ < text_.size() && text_[pos_] == '}') {
            ++pos_;
            out = Json::make_object(std::move(values));
            return true;
        }
        for (;;) {
            skip_ws();
            if (pos_ >= text_.size() || text_[pos_] != '"') {
                fail("expected object key");
                return false;
            }
            std::string key;
            if (!parse_string(key)) {
                return false;
            }
            skip_ws();
            if (pos_ >= text_.size() || text_[pos_] != ':') {
                fail("expected ':'");
                return false;
            }
            ++pos_;
            Json value;
            if (!parse_value(value, depth)) {
                return false;
            }
            if (!values.emplace(std::move(key), std::move(value)).second) {
                fail("duplicate key");
                return false;
            }
            skip_ws();
            if (pos_ >= text_.size()) {
                fail("unexpected end of object");
                return false;
            }
            if (text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (text_[pos_] == '}') {
                ++pos_;
                break;
            }
            fail("expected ',' or '}'");
            return false;
        }
        out = Json::make_object(std::move(values));
        return true;
    }

    bool parse_array(Json& out, int depth) {
        ++pos_;  // '['
        std::vector<Json> values;
        skip_ws();
        if (pos_ < text_.size() && text_[pos_] == ']') {
            ++pos_;
            out = Json::make_array(std::move(values));
            return true;
        }
        for (;;) {
            Json value;
            if (!parse_value(value, depth)) {
                return false;
            }
            values.push_back(std::move(value));
            skip_ws();
            if (pos_ >= text_.size()) {
                fail("unexpected end of array");
                return false;
            }
            if (text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (text_[pos_] == ']') {
                ++pos_;
                break;
            }
            fail("expected ',' or ']'");
            return false;
        }
        out = Json::make_array(std::move(values));
        return true;
    }

    bool parse_hex4(uint32_t& out) {
        if (pos_ + 4 > text_.size()) {
            fail("truncated \\u escape");
            return false;
        }
        uint32_t value = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = text_[pos_++];
            value <<= 4;
            if (c >= '0' && c <= '9') {
                value |= static_cast<uint32_t>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                value |= static_cast<uint32_t>(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                value |= static_cast<uint32_t>(c - 'A' + 10);
            } else {
                fail("invalid \\u escape");
                return false;
            }
        }
        out = value;
        return true;
    }

    bool parse_string(std::string& out) {
        if (pos_ >= text_.size() || text_[pos_] != '"') {
            fail("expected string");
            return false;
        }
        ++pos_;
        std::string result;
        while (pos_ < text_.size()) {
            const unsigned char c = static_cast<unsigned char>(text_[pos_]);
            if (c == '"') {
                ++pos_;
                out = std::move(result);
                return true;
            }
            if (c == '\\') {
                ++pos_;
                if (pos_ >= text_.size()) {
                    fail("unterminated escape");
                    return false;
                }
                const char escape = text_[pos_++];
                switch (escape) {
                    case '"':
                        result.push_back('"');
                        break;
                    case '\\':
                        result.push_back('\\');
                        break;
                    case '/':
                        result.push_back('/');
                        break;
                    case 'b':
                        result.push_back('\b');
                        break;
                    case 'f':
                        result.push_back('\f');
                        break;
                    case 'n':
                        result.push_back('\n');
                        break;
                    case 'r':
                        result.push_back('\r');
                        break;
                    case 't':
                        result.push_back('\t');
                        break;
                    case 'u': {
                        uint32_t cp = 0;
                        if (!parse_hex4(cp)) {
                            return false;
                        }
                        if (cp >= 0xD800 && cp <= 0xDFFF) {
                            fail("surrogate escapes are not supported");
                            return false;
                        }
                        append_utf8(result, cp);
                        break;
                    }
                    default:
                        fail("invalid escape");
                        return false;
                }
            } else if (c < 0x20) {
                fail("control character in string");
                return false;
            } else {
                result.push_back(static_cast<char>(c));
                ++pos_;
            }
        }
        fail("unterminated string");
        return false;
    }

    bool parse_number(Json& out) {
        const std::size_t start = pos_;
        if (pos_ < text_.size() && text_[pos_] == '-') {
            ++pos_;
        }
        if (pos_ >= text_.size()) {
            fail("invalid number");
            return false;
        }
        if (text_[pos_] == '0') {
            ++pos_;
        } else if (text_[pos_] >= '1' && text_[pos_] <= '9') {
            while (pos_ < text_.size() &&
                   std::isdigit(static_cast<unsigned char>(text_[pos_]))) {
                ++pos_;
            }
        } else {
            fail("invalid number");
            return false;
        }
        if (pos_ < text_.size() && text_[pos_] == '.') {
            ++pos_;
            if (pos_ >= text_.size() ||
                !std::isdigit(static_cast<unsigned char>(text_[pos_]))) {
                fail("invalid number");
                return false;
            }
            while (pos_ < text_.size() &&
                   std::isdigit(static_cast<unsigned char>(text_[pos_]))) {
                ++pos_;
            }
        }
        if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-')) {
                ++pos_;
            }
            if (pos_ >= text_.size() ||
                !std::isdigit(static_cast<unsigned char>(text_[pos_]))) {
                fail("invalid number");
                return false;
            }
            while (pos_ < text_.size() &&
                   std::isdigit(static_cast<unsigned char>(text_[pos_]))) {
                ++pos_;
            }
        }
        const std::string token(text_.substr(start, pos_ - start));
        char* end = nullptr;
        const double value = std::strtod(token.c_str(), &end);
        if (end == token.c_str() || *end != '\0') {
            fail("invalid number");
            return false;
        }
        out = Json::make_number(value);
        return true;
    }

    std::string_view text_;
    std::size_t pos_ = 0;
    std::string error_;
};

}  // namespace

Json Json::make_bool(bool value) {
    Json json;
    json.type_ = Type::Bool;
    json.bool_ = value;
    return json;
}

Json Json::make_number(double value) {
    Json json;
    json.type_ = Type::Number;
    json.number_ = value;
    return json;
}

Json Json::make_string(std::string value) {
    Json json;
    json.type_ = Type::String;
    json.string_ = std::move(value);
    return json;
}

Json Json::make_array(std::vector<Json> value) {
    Json json;
    json.type_ = Type::Array;
    json.array_ = std::move(value);
    return json;
}

Json Json::make_object(std::map<std::string, Json> value) {
    Json json;
    json.type_ = Type::Object;
    json.object_ = std::move(value);
    return json;
}

bool Json::as_bool(bool fallback) const {
    return type_ == Type::Bool ? bool_ : fallback;
}

double Json::as_number(double fallback) const {
    return type_ == Type::Number ? number_ : fallback;
}

const std::string& Json::as_string() const {
    static const std::string empty;
    return type_ == Type::String ? string_ : empty;
}

const std::vector<Json>& Json::as_array() const {
    static const std::vector<Json> empty;
    return type_ == Type::Array ? array_ : empty;
}

const std::map<std::string, Json>& Json::as_object() const {
    static const std::map<std::string, Json> empty;
    return type_ == Type::Object ? object_ : empty;
}

const Json* Json::find(std::string_view key) const {
    if (type_ != Type::Object) {
        return nullptr;
    }
    const auto it = object_.find(std::string(key));
    return it == object_.end() ? nullptr : &it->second;
}

bool parse_json(std::string_view text, Json& out, std::string& error) {
    error.clear();
    Parser parser(text);
    return parser.parse(out, error);
}

}  // namespace sn2
