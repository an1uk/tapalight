#include "core/json.h"

#include <set>
#include <stdexcept>

#include "core/text.h"

namespace tl {

namespace {

constexpr std::string_view kDigits = "0123456789ABCDEF";

// Each reading function starts at the next unread byte and returns false on anything unexpected.
// The input is known to be valid UTF-8, so bytes above 0x7F pass through strings unexamined.
struct Parser {
    std::string_view input;
    int maxDepth;
    size_t at = 0;

    // The next byte, or 0 at the end; a real 0 byte is not valid anywhere it would be asked about.
    char peek() const { return at < input.size() ? input[at] : '\0'; }

    bool take(char c) {
        if (peek() != c) return false;
        ++at;
        return true;
    }

    bool word(std::string_view expected) {
        if (input.substr(at, expected.size()) != expected) return false;
        at += expected.size();
        return true;
    }

    void space() {
        while (peek() == ' ' || peek() == '\t' || peek() == '\r' || peek() == '\n') ++at;
    }

    bool value(Json &out, int depth) {
        switch (peek()) {
            case '{': return depth < maxDepth && object(out, depth + 1);
            case '[': return depth < maxDepth && array(out, depth + 1);
            case '"': out.kind = Json::Kind::String; return string(out.text);
            case 't': out.kind = Json::Kind::Bool; out.boolean = true; return word("true");
            case 'f': out.kind = Json::Kind::Bool; return word("false");
            case 'n': return word("null");
            default: out.kind = Json::Kind::Number; return number(out.text);
        }
    }

    bool object(Json &out, int depth) {
        out.kind = Json::Kind::Object;
        ++at;  // {
        space();
        if (take('}')) return true;
        std::set<std::string> names;
        do {
            space();
            std::string name;
            if (peek() != '"' || !string(name) || !names.insert(name).second) return false;
            space();
            if (!take(':')) return false;
            space();
            Json member;
            if (!value(member, depth)) return false;
            out.members.emplace_back(std::move(name), std::move(member));
            space();
        } while (take(','));
        return take('}');
    }

    bool array(Json &out, int depth) {
        out.kind = Json::Kind::Array;
        ++at;  // [
        space();
        if (take(']')) return true;
        do {
            space();
            if (!value(out.items.emplace_back(), depth)) return false;
            space();
        } while (take(','));
        return take(']');
    }

    bool digits() {
        const size_t start = at;
        while (peek() >= '0' && peek() <= '9') ++at;
        return at > start;
    }

    bool number(std::string &out) {
        const size_t start = at;
        take('-');
        if (!take('0') && !digits()) return false;
        if (take('.') && !digits()) return false;
        if (take('e') || take('E')) {
            if (!take('+')) take('-');
            if (!digits()) return false;
        }
        out = input.substr(start, at - start);
        return true;
    }

    // The four hex digits of a \u escape.
    bool unit(unsigned &out) {
        out = 0;
        for (int i = 0; i < 4; ++i, ++at) {
            const char c = peek();
            if (c >= '0' && c <= '9') out = out * 16 + static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') out = out * 16 + static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') out = out * 16 + static_cast<unsigned>(c - 'A' + 10);
            else return false;
        }
        return true;
    }

    // What follows \u: one UTF-16 unit, or two that make a surrogate pair.
    bool unicode(std::string &out) {
        unsigned first = 0, second = 0;
        if (!unit(first)) return false;
        wchar_t units[2] = {static_cast<wchar_t>(first)};
        size_t count = 1;
        if (first >= 0xD800 && first <= 0xDFFF) {
            // A surrogate on its own cannot be written as UTF-8, so it could not be kept.
            if (first > 0xDBFF || !word("\\u") || !unit(second) || second < 0xDC00 || second > 0xDFFF) return false;
            units[count++] = static_cast<wchar_t>(second);
        }
        out += utf8({units, count});
        return true;
    }

    bool string(std::string &out) {
        ++at;  // "
        while (at < input.size()) {
            const char c = input[at++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c != '\\') {
                out += c;
                continue;
            }
            const char escape = peek();
            ++at;
            switch (escape) {
                case '"': case '\\': case '/': out += escape; break;
                case 'b': out += '\b'; break;
                case 't': out += '\t'; break;
                case 'n': out += '\n'; break;
                case 'f': out += '\f'; break;
                case 'r': out += '\r'; break;
                case 'u':
                    if (!unicode(out)) return false;
                    break;
                default: return false;
            }
        }
        return false;
    }
};

void writeString(std::string &out, std::string_view text) {
    out += '"';
    for (const char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\t': out += "\\t"; break;
            case '\n': out += "\\n"; break;
            case '\f': out += "\\f"; break;
            case '\r': out += "\\r"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    out += "\\u00";
                    out += "0123456789ABCDEF"[c >> 4];
                    out += "0123456789ABCDEF"[c & 15];
                } else {
                    out += c;
                }
        }
    }
    out += '"';
}

void write(std::string &out, const Json &value, std::string_view newline, size_t depth) {
    const auto line = [&](size_t level) {
        out += newline;
        out.append(level * 2, ' ');
    };
    switch (value.kind) {
        case Json::Kind::Null: out += "null"; break;
        case Json::Kind::Bool: out += value.boolean ? "true" : "false"; break;
        case Json::Kind::Number: out += value.text; break;
        case Json::Kind::String: writeString(out, value.text); break;
        case Json::Kind::Array:
            out += '[';
            for (size_t i = 0; i < value.items.size(); ++i) {
                if (i) out += ',';
                line(depth + 1);
                write(out, value.items[i], newline, depth + 1);
            }
            if (!value.items.empty()) line(depth);
            out += ']';
            break;
        case Json::Kind::Object:
            out += '{';
            for (size_t i = 0; i < value.members.size(); ++i) {
                if (i) out += ',';
                line(depth + 1);
                writeString(out, value.members[i].first);
                out += ": ";
                write(out, value.members[i].second, newline, depth + 1);
            }
            if (!value.members.empty()) line(depth);
            out += '}';
            break;
    }
}

}  // namespace

Json *Json::find(std::string_view name) {
    for (auto &[key, value] : members)
        if (key == name) return &value;
    return nullptr;
}

std::optional<Json> parseJson(std::string_view input, int maxDepth) {
    try {
        wide(input);  // for the check alone
    } catch (const std::invalid_argument &) {
        return std::nullopt;
    }
    Parser parser{input, maxDepth};
    Json result;
    parser.space();
    if (!parser.value(result, 0)) return std::nullopt;
    parser.space();
    if (parser.at != input.size()) return std::nullopt;
    return result;
}

std::string writeJson(const Json &value, std::string_view newline) {
    std::string out;
    write(out, value, newline, 0);
    return out;
}

Json jsonString(std::string text) {
    Json value;
    value.kind = Json::Kind::String;
    value.text = std::move(text);
    return value;
}

Json jsonArray() {
    Json value;
    value.kind = Json::Kind::Array;
    return value;
}

std::string toHex(const uint8_t *data, size_t size) {
    std::string out;
    for (size_t i = 0; i < size; i++) {
        out += kDigits[data[i] >> 4];
        out += kDigits[data[i] & 15];
    }
    return out;
}

bool fromHex(const Json &value, uint8_t *data, size_t size) {
    if (value.kind != Json::Kind::String || value.text.size() != 2 * size) return false;
    for (size_t i = 0; i < value.text.size(); i++) {
        char c = value.text[i];
        if (c >= 'a' && c <= 'f') c = static_cast<char>(c - 'a' + 'A');
        const size_t digit = kDigits.find(c);
        if (digit == std::string_view::npos) return false;
        data[i / 2] = static_cast<uint8_t>(data[i / 2] << 4 | digit);
    }
    return true;
}

bool isArray(const Json *value, size_t size) {
    return value && value->kind == Json::Kind::Array && value->items.size() == size;
}

}  // namespace tl
