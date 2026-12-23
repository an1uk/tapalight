// A JSON reader and writer for editing other programs' settings files: what is read is written back
// with the same values, in the same order. Input that cannot be kept that way is refused.
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tl {

struct Json {
    enum class Kind { Null, Bool, Number, String, Array, Object };

    Kind kind = Kind::Null;
    bool boolean = false;
    std::string text;  // a string's decoded value, or a number as it was written
    std::vector<Json> items;
    std::vector<std::pair<std::string, Json>> members;

    // The member of an object with that name, or nullptr.
    Json *find(std::string_view name);
};

// Strict JSON in UTF-8 without a byte order mark. Gives nothing for comments, trailing commas, repeated
// names, unpaired surrogates or more than maxDepth arrays and objects inside one another.
std::optional<Json> parseJson(std::string_view input, int maxDepth = 64);

// Indented by two spaces, with no newline at the end.
std::string writeJson(const Json &value, std::string_view newline);

// For the program's own files, which hold bytes as strings of hex digits.
Json jsonString(std::string text);
Json jsonArray();
bool isArray(const Json *value, size_t size);
std::string toHex(const uint8_t *data, size_t size);
// False unless the value is a string of exactly 2 * size hex digits.
bool fromHex(const Json &value, uint8_t *data, size_t size);

}  // namespace tl
