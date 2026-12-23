#include <initializer_list>
#include <stdexcept>
#include <string>

#include "check.h"
#include "core/json.h"
#include "core/text.h"

using namespace tl;

namespace {

// What parsing then writing gives, or "(refused)".
std::string again(std::string_view input) {
    const auto json = parseJson(input);
    return json ? writeJson(*json, "\n") : "(refused)";
}

}  // namespace

TEST(numbers_keep_their_text) {
    auto j = parseJson("[1.50,1e3,-0,123456789012345678901234567890]");
    REQUIRE(j); CHECK(writeJson(*j, "\n") == "[\n  1.50,\n  1e3,\n  -0,\n  123456789012345678901234567890\n]");
}

TEST(strict_input_is_required) {
    for (auto bad : {"{\"a\":1,\"a\":2}", "{\"a\":1,\"\\u0061\":2}", "{}//x", "[1,]", "{} x", "\"\xff\"", ""}) CHECK(!parseJson(bad));
}

TEST(user_text_is_written_unescaped) {
    auto j = parseJson("\"\\u00e9\\ud83d\\ude00 <&>\"");
    REQUIRE(j); CHECK(writeJson(*j, "\n") == "\"é😀 <&>\"");
}

TEST(empty_containers_and_order) {
    auto j = parseJson("{\"b\":{},\"a\":[]}");
    REQUIRE(j); CHECK(writeJson(*j, "\r\n") == "{\r\n  \"b\": {},\r\n  \"a\": []\r\n}");
}

TEST(depth_is_limited) {
    CHECK(!parseJson(std::string(65, '[') + std::string(65, ']')));
    CHECK(parseJson(std::string(64, '[') + std::string(64, ']')));
    std::string objects;
    for (int i = 0; i < 65; ++i) objects += "{\"a\":";
    CHECK(!parseJson(objects + "1" + std::string(65, '}')));
    CHECK(!parseJson("[[]]", 1));
    CHECK(!parseJson(std::string(1'000'000, '[')));
}

TEST(names_repeat_freely_in_different_objects) {
    CHECK(parseJson("{\"a\":{\"a\":1},\"b\":[{\"a\":2},{\"a\":3}]}"));
}

TEST(malformed_input_is_refused) {
    for (auto bad : {
             " ", "{", "[", "\"a", "{\"a\"}", "{\"a\":}", "{\"a\" 1}", "{\"a\":1,}", "{a:1}", "{1:2}", "{'a':1}", "[1 2]",
             "[,1]", "[1}", "{\"a\":1]", "01", "-01", "+1", ".5", "1.", "1e", "1e+", "-", "0x1", "NaN", "Infinity",
             "tru", "True", "nulls", "/**/{}", "{}{}", "\"\\x\"", "\"\\'\"", "\"\\u12\"", "\"\\u12g4\"", "\"\\",
             "\"a\nb\"", "\"a\tb\"", "\"\x01\"", "\f{}", "\xef\xbb\xbf{}", "\"\xc0\xaf\"", "\"\xed\xa0\x80\"", "\"\xc3\"",
         })
        CHECK(!parseJson(bad));
    CHECK(!parseJson(std::string_view("{}\0", 3)));
}

TEST(unpaired_surrogates_are_refused) {
    for (auto bad : {"\"\\ud800\"", "\"\\udc00\"", "\"\\ud800x\"", "\"\\ud800\\u0041\"", "\"\\ud800\\ud800\"",
                     "{\"\\udfff\":1}"})
        CHECK(!parseJson(bad));
}

TEST(literals_and_whitespace) {
    CHECK(again(" \t\r\n[ true , false , null , 0.5E-7 ] \r\n") == "[\n  true,\n  false,\n  null,\n  0.5E-7\n]");
    CHECK(again("{ \"a\" : { \"b\" : [ 1 , { } ] } }") ==
          "{\n  \"a\": {\n    \"b\": [\n      1,\n      {}\n    ]\n  }\n}");
}

TEST(escapes_are_decoded_and_written_only_where_needed) {
    auto j = parseJson("\"\\\" \\\\ \\/ \\b\\t\\n\\f\\r \\u0000 \\u001F \\u007f \\u2028 \\uFFFF\"");
    REQUIRE(j);
    CHECK(j->kind == Json::Kind::String);
    CHECK(j->text == std::string("\" \\ / \b\t\n\f\r \0 \x1f \x7f \xe2\x80\xa8 \xef\xbf\xbf", 25));
    CHECK(writeJson(*j, "\n") == "\"\\\" \\\\ / \\b\\t\\n\\f\\r \\u0000 \\u001F \x7f \xe2\x80\xa8 \xef\xbf\xbf\"");
    CHECK(again("{\"a\\n\\\"\":\"C:\\\\x\"}") == "{\n  \"a\\n\\\"\": \"C:\\\\x\"\n}");
}

TEST(every_character_survives_a_round_trip) {
    std::string escaped = "\"";
    for (int c = 0; c < 0x80; ++c) {
        const char hex[] = "0123456789abcdef";
        escaped += std::string("\\u00") + hex[c >> 4] + hex[c & 15];
    }
    const auto first = parseJson(escaped + "é€😀\"");
    REQUIRE(first);
    const auto second = parseJson(writeJson(*first, "\n"));
    REQUIRE(second);
    CHECK(second->text == first->text);
    CHECK(first->text.size() == 0x80 + 2 + 3 + 4);
}

TEST(members_can_be_found_and_changed) {
    auto j = parseJson("{\"a\":1,\"b\":true,\"\":\"e\"}");
    REQUIRE(j);
    REQUIRE(j->find("b"));
    CHECK(j->find("b")->kind == Json::Kind::Bool && j->find("b")->boolean);
    REQUIRE(j->find(""));
    CHECK(j->find("")->text == "e");
    CHECK(!j->find("c"));
    REQUIRE(j->find("a"));
    CHECK(j->find("a")->text == "1");
    j->find("a")->text = "2";
    CHECK(writeJson(*j, "\n") == "{\n  \"a\": 2,\n  \"b\": true,\n  \"\": \"e\"\n}");
    CHECK(!parseJson("[1]")->find("a"));
}

TEST(text_converts_both_ways) {
    CHECK(wide("é€😀") == L"é€😀");
    CHECK(utf8(L"é€😀") == "é€😀");
    CHECK(wide("").empty());
    CHECK(utf8(L"").empty());
    CHECK(wide(std::string_view("a\0b", 3)) == std::wstring_view(L"a\0b", 3));
    CHECK(utf8(std::wstring_view(L"a\0b", 3)) == std::string_view("a\0b", 3));
}

TEST(invalid_utf8_is_not_converted) {
    for (auto bad : {"\xff", "\xc3", "a\x80", "\xc0\xaf", "\xed\xa0\x80", "\xf4\x90\x80\x80"})
        CHECK_THROWS(wide(bad), std::invalid_argument);
    CHECK(utf8(std::wstring(1, static_cast<wchar_t>(0xd800))) == "\xef\xbf\xbd");
}
