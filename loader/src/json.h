#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace sn2 {

class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Json() = default;

    static Json make_bool(bool value);
    static Json make_number(double value);
    static Json make_string(std::string value);
    static Json make_array(std::vector<Json> value);
    static Json make_object(std::map<std::string, Json> value);

    Type type() const { return type_; }
    bool is_null() const { return type_ == Type::Null; }
    bool as_bool(bool fallback = false) const;
    double as_number(double fallback = 0.0) const;
    const std::string& as_string() const;
    const std::vector<Json>& as_array() const;
    const std::map<std::string, Json>& as_object() const;
    const Json* find(std::string_view key) const;

private:
    Type type_ = Type::Null;
    bool bool_ = false;
    double number_ = 0.0;
    std::string string_;
    std::vector<Json> array_;
    std::map<std::string, Json> object_;
};

bool parse_json(std::string_view text, Json& out, std::string& error);

}  // namespace sn2
