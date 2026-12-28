#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "trysac/toml_parser/toml.hpp"

namespace tp = trysac::toml_parser;

namespace {

void check_invalid(const std::string& text) {
  INFO(text);
  CHECK_THROWS_AS(tp::parse(text), tp::ParseError);
}

tp::ParseError error_of(const std::string& text) {
  try {
    static_cast<void>(tp::parse(text));
  } catch (const tp::ParseError& e) {
    return e;
  }
  FAIL("expected a ParseError");
  return {"", 0, 0};
}

}  // namespace

TEST_CASE("parse returns typed access", "[parse]") {
  const tp::Table t = tp::parse("a = 1");
  REQUIRE(t.at_path("a").as_int().has_value());
  CHECK(t.at_path("a").as_int() == 1);
  const tp::Table s = tp::parse("[server]\nport = 8080\nhost = \"x\"");
  const std::optional<std::int64_t> port = s.at_path("server.port").as_int();
  CHECK(port == 8080);
  CHECK(s.at_path("server.nope").is_missing());
  CHECK(s.at_path("server.port.x").is_missing());
  CHECK(s.at_path("nope.x").is_missing());
  CHECK(!s.at_path("server.host").as_int().has_value());
  CHECK(s.at_path("server.host").as_string() == "x");
  CHECK(!s.at_path("server").as_string().has_value());
}

TEST_CASE("strings in four forms", "[parse]") {
  const tp::Table t = tp::parse(
      "s1 = \"basic \\\"q\\\" \\u00e9 \\U0001F600 \\t\\b\\f\\r\\n\\\\\"\n"
      "s2 = 'lit\\n'\n"
      "s3 = \"\"\"\nline1\nline2\"\"\"\n"
      "s4 = '''\nraw\\\n'''\n"
      "s5 = \"\"\"The quick \\\n   brown\"\"\"\n"
      "s6 = \"\"\"x\"\"\"\"\n"
      "s7 = '''y'''''\n"
      "s8 = \"\"\"a\"b\"\"c\"\"\"\n"
      "s9 = '''\r\nz'''\r\n");
  CHECK(t.at_path("s1").as_string() == "basic \"q\" \xC3\xA9 \xF0\x9F\x98\x80 \t\b\f\r\n\\");
  CHECK(t.at_path("s2").as_string() == "lit\\n");
  CHECK(t.at_path("s3").as_string() == "line1\nline2");
  CHECK(t.at_path("s4").as_string() == "raw\\\n");
  CHECK(t.at_path("s5").as_string() == "The quick brown");
  CHECK(t.at_path("s6").as_string() == "x\"");
  CHECK(t.at_path("s7").as_string() == "y''");
  CHECK(t.at_path("s8").as_string() == "a\"b\"\"c");
  CHECK(t.at_path("s9").as_string() == "z");
}

TEST_CASE("integers", "[parse]") {
  const tp::Table t = tp::parse(
      "a = 0xDEADBEEF\nb = 0o755\nc = 0b1101\nd = 1_000\ne = +17\nf = -0\ng = 9223372036854775807\n"
      "h = -9223372036854775808\ni = 0xdead_beef\nj = 0");
  CHECK(t.at_path("a").as_int() == 0xDEADBEEF);
  CHECK(t.at_path("b").as_int() == 493);
  CHECK(t.at_path("c").as_int() == 13);
  CHECK(t.at_path("d").as_int() == 1000);
  CHECK(t.at_path("e").as_int() == 17);
  CHECK(t.at_path("f").as_int() == 0);
  CHECK(t.at_path("g").as_int() == std::numeric_limits<std::int64_t>::max());
  CHECK(t.at_path("h").as_int() == std::numeric_limits<std::int64_t>::min());
  CHECK(t.at_path("i").as_int() == 0xDEADBEEF);
  CHECK(t.at_path("j").as_int() == 0);
}

TEST_CASE("floats, booleans and special values", "[parse]") {
  const tp::Table t = tp::parse(
      "a = 3.14\nb = 1e6\nc = 6.626e-34\nd = 224_617.445_991_228\ne = inf\nf = +inf\ng = -inf\nh = nan\n"
      "i = -0.0\nj = 5E+2\nk = true\nl = false\nm = -nan");
  CHECK(t.at_path("a").as_float() == 3.14);
  CHECK(t.at_path("b").as_float() == 1e6);
  CHECK(t.at_path("c").as_float() == 6.626e-34);
  CHECK(t.at_path("d").as_float() == 224617.445991228);
  CHECK(std::isinf(t.at_path("e").as_float().value_or(0.0)));
  CHECK(t.at_path("f").as_float().value_or(0.0) > 0);
  CHECK(t.at_path("g").as_float().value_or(0.0) < 0);
  CHECK(std::isnan(t.at_path("h").as_float().value_or(0.0)));
  CHECK(std::signbit(t.at_path("i").as_float().value_or(0.0)));
  CHECK(t.at_path("j").as_float() == 500.0);
  CHECK(t.at_path("k").as_bool() == true);
  CHECK(t.at_path("l").as_bool() == false);
  CHECK(std::isnan(t.at_path("m").as_float().value_or(0.0)));
}

TEST_CASE("date and time types", "[parse]") {
  const tp::Table t = tp::parse(
      "a = 1979-05-27T07:32:00Z\nb = 1979-05-27T00:32:00.999999-07:00\nc = 1979-05-27T07:32:00\n"
      "d = 1979-05-27\ne = 07:32:00\nf = 1979-05-27 07:32:00\ng = 00:32:00.5\nh = 1979-05-27t07:32:00z\n"
      "i = 2024-02-29\nj = 1979-05-27T07:32:60+05:30");
  CHECK(t.at_path("a").as_offset_datetime() == tp::OffsetDateTime{{{1979, 5, 27}, {7, 32, 0, 0}}, 0});
  CHECK(t.at_path("b").as_offset_datetime() == tp::OffsetDateTime{{{1979, 5, 27}, {0, 32, 0, 999999000}}, -420});
  CHECK(t.at_path("c").as_local_datetime() == tp::LocalDateTime{{1979, 5, 27}, {7, 32, 0, 0}});
  CHECK(t.at_path("d").as_local_date() == tp::LocalDate{1979, 5, 27});
  CHECK(t.at_path("e").as_local_time() == tp::LocalTime{7, 32, 0, 0});
  CHECK(t.at_path("f").as_local_datetime() == tp::LocalDateTime{{1979, 5, 27}, {7, 32, 0, 0}});
  CHECK(t.at_path("g").as_local_time() == tp::LocalTime{0, 32, 0, 500000000});
  CHECK(t.at_path("h").as_offset_datetime().has_value());
  CHECK(t.at_path("i").as_local_date() == tp::LocalDate{2024, 2, 29});
  CHECK(t.at_path("j").as_offset_datetime().value_or(tp::OffsetDateTime{}).offset_minutes == 330);
}

TEST_CASE("arrays, tables and keys", "[parse]") {
  const tp::Table t = tp::parse(
      "a = [1, 2.5, \"x\", [true], {k = 1}]\n"
      "b = [\n  1, # comment\n  2,\n]\n"
      "c = []\n"
      "d = {}\n"
      "e = { x = 1, y.z = 2 }\n"
      "\"quoted key\" = 1\n"
      "'lit key' = 2\n"
      "\"\" = 3\n"
      "f . g = 4\n"
      "h.i = 5\nh.j = 6\n"
      "[x.y]\nz = 1\n[x]\nw = 2\n"
      "[[arr]]\nn = 1\n[[arr]]\nn = 2\n[arr.sub]\nm = 3\n"
      "[fruit]\napple.color = \"red\"\n[fruit.apple.texture]\nsmooth = true\n");
  REQUIRE(t.at_path("a").as_array() != nullptr);
  CHECK(t.at_path("a").as_array()->size() == 5);
  CHECK(t.at_path("b").as_array()->size() == 2);
  CHECK(t.at_path("c").as_array()->empty());
  CHECK(t.at_path("d").as_table()->empty());
  CHECK(t.at_path("e.y.z").as_int() == 2);
  CHECK(t.at_path("quoted key").as_int() == 1);
  CHECK(t.at_path("lit key").as_int() == 2);
  CHECK(t.find("")->as_int() == 3);
  CHECK(t.at_path("f.g").as_int() == 4);
  CHECK(t.at_path("h.j").as_int() == 6);
  CHECK(t.at_path("x.y.z").as_int() == 1);
  CHECK(t.at_path("x.w").as_int() == 2);
  const tp::Array* arr = t.at_path("arr").as_array();
  REQUIRE(arr != nullptr);
  REQUIRE(arr->size() == 2);
  CHECK(arr->at(1).as_table()->at_path("sub.m").as_int() == 3);
  CHECK(t.at_path("fruit.apple.texture.smooth").as_bool() == true);
  CHECK(t.keys().front() == "a");
}

TEST_CASE("BOM, comments and line endings", "[parse]") {
  CHECK(tp::parse("\xEF\xBB\xBF"
                  "a = 1")
            .at_path("a")
            .as_int() == 1);
  CHECK(tp::parse("# c\r\na = 1 # c\r\n\r\n[t] # c\r\nb = 2\r\n").at_path("t.b").as_int() == 2);
  CHECK(tp::parse("").empty());
}

TEST_CASE("duplicate key reports position and first line", "[errors]") {
  const tp::ParseError e = error_of("a = 1\na = 2");
  CHECK(e.line() == 2);
  CHECK(e.column() == 1);
  CHECK(e.code() == "toml.parse_error");
  const std::string message = e.what();
  CHECK(message.find("`a`") != std::string::npos);
  CHECK(message.find("line 1") != std::string::npos);
  const tp::ParseError dotted = error_of("x = 1\n\nb.c = 1\n  b.c = 2");
  CHECK(dotted.line() == 4);
  CHECK(dotted.column() == 3);
}

TEST_CASE("inline tables and dotted tables are closed", "[errors]") {
  const tp::ParseError e = error_of("a = {b = 1}\na.c = 2");
  CHECK(e.line() == 2);
  check_invalid("a = {b = 1}\n[a]");
  check_invalid("a = {b = 1}\n[a.c]");
  check_invalid("a = {b = 1, b = 2}");
  check_invalid("a.b = 1\n[a]");
  check_invalid("a.b = 1\n[a.b]");
  check_invalid("[fruit]\napple.color = \"red\"\n[fruit.apple]");
  check_invalid("[a.b.c]\nz = 9\n[a]\nb.c.t = 1");
  check_invalid("a = 1\na.b = 2");
  check_invalid("a = [1]\na = [2]");
  check_invalid("\"a\" = 1\na = 2");
  check_invalid("a = {b.c = 1}\n[a.b]");
}

TEST_CASE("table header rules", "[errors]") {
  check_invalid("[a]\n[a]");
  check_invalid("[a]\nb = 1\n[a.b]");
  check_invalid("[[a]]\n[a]");
  check_invalid("a = [1]\n[[a]]");
  check_invalid("a = 1\n[a.b]");
  check_invalid("[a]\n[[a]]");
  CHECK_NOTHROW(tp::parse("[a.b]\n[a]"));
  CHECK_NOTHROW(tp::parse("[[a]]\n[a.b]\n[[a]]\n[a.b]"));
  CHECK(tp::parse("[[a]]\nx = 1\n[[a]]\nx = 2").at_path("a").as_array()->size() == 2);
}

TEST_CASE("numbers that are errors", "[errors]") {
  for (const char* v : {
           "9223372036854775808",
           "-9223372036854775809",
           "01",
           "1__0",
           ".5",
           "5.",
           "1_",
           "_1",
           "0x",
           "0xg",
           "0b2",
           "0o8",
           "+0x1",
           "1e",
           "1e400",
           "1.e3",
           "1.5.5",
           "+",
           "-",
           "inf1",
           "0xFFFFFFFFFFFFFFFF",
           "00",
           "1e1_",
           "0x_1",
           "1._5",
           "tru",
           "+nan1",
       }) {
    check_invalid(std::string("a = ") + v);
  }
}

TEST_CASE("date and time errors", "[errors]") {
  for (const char* v : {
           "1979-02-30",
           "24:00:00",
           "1979-05-27T25:00:00",
           "07:32",
           "1979-13-01",
           "1979-00-01",
           "1979-05-27T07:32:00+25:00",
           "1979-05-27T07:32:00.",
           "1979-05-27T07:32:00Zx",
           "1979-05-27X07:32:00",
           "1979-05-27T07:32:00+0530",
           "07:32:00x",
           "1979-05-27T07:60:00",
           "1979-5-27",
           "1979-05-27T",
       }) {
    check_invalid(std::string("a = ") + v);
  }
}

TEST_CASE("invalid UTF-8, control characters and escapes carry positions", "[errors]") {
  const tp::ParseError utf = error_of("a = \"\xff\"");
  CHECK(utf.line() == 1);
  CHECK(utf.column() == 6);
  const tp::ParseError ctl = error_of("a = \"\x01\"");
  CHECK(ctl.column() == 6);
  const tp::ParseError esc = error_of(R"(a = "\ud800")");
  CHECK(esc.line() == 1);
  CHECK(esc.column() == 6);
  const tp::ParseError second = error_of(R"(x = 1
y = "\ud800")");
  CHECK(second.line() == 2);
  CHECK(second.column() == 6);
  const tp::ParseError multi = error_of("\xC3\xA9 = 1\nb = \xC3\xA9\xC3\xA9 \xff");
  CHECK(multi.line() == 2);
  CHECK(multi.column() == 8);
  check_invalid(R"(a = "\U00110000")");
  check_invalid(R"(a = "\q")");
  check_invalid(R"(a = "\u12")");
  check_invalid(R"(a = "\)");
  check_invalid(std::string("a = \"") + "\x7f" + "\"");
  check_invalid("a = 1\r");
  check_invalid("a = 1\rb = 2");
  check_invalid("# \x01\na = 1");
  check_invalid("a = \"\xC0\xAF\"");
  check_invalid("a = \"\xED\xA0\x80\"");
  check_invalid("a = \"\xF4\x90\x80\x80\"");
  check_invalid("a = \"\xE2\x82\"");
  check_invalid("a = \"\xE2\x28\xA1\"");
  check_invalid("a = \"\xF8\"");
}

TEST_CASE("syntax errors", "[errors]") {
  for (const char* doc : {
           "a",
           "a =",
           "= 1",
           "a = 1 b = 2",
           "[a",
           "[[a]",
           "[a]]",
           "[]",
           "[ [a]]",
           "a = [1,,2]",
           "a = [1 2]",
           "a = {b = 1,}",
           "a = {b = 1\n}",
           "a = {b = 1 c = 2}",
           "a = \"abc",
           "a = 'abc",
           R"(a = """abc)",
           "a = '''abc",
           "a = \"a\nb\"",
           "a = 'a\nb'",
           R"(a = """a"""""")",
           "a = '''a''''''",
           "a =\n1",
           "a = [",
           "a = {",
           "a = @",
           "a.",
           ".a = 1",
           "a..b = 1",
           "[a.]",
           "a = 1 # ok\n= 2",
       }) {
    check_invalid(doc);
  }
}

TEST_CASE("depth and size limits", "[errors]") {
  check_invalid("a = " + std::string(10000, '['));
  check_invalid("a = " + std::string(129, '[') + std::string(129, ']'));
  CHECK_NOTHROW(tp::parse("a = " + std::string(128, '[') + std::string(128, ']')));
  std::string nested = "a = ";
  for (int i = 0; i < 200; ++i) {
    nested += "{a = ";
  }
  check_invalid(nested);
  std::string header = "[";
  for (int i = 0; i < 200; ++i) {
    header += "a.";
  }
  check_invalid(header + "a]");
  std::string dotted;
  for (int i = 0; i < 200; ++i) {
    dotted += "a.";
  }
  check_invalid(dotted + "a = 1");
  tp::ParseOptions o;
  o.max_depth = 2;
  CHECK_NOTHROW(tp::parse("a = [[1]]", o));
  CHECK_THROWS_AS(tp::parse("a = [[[1]]]", o), tp::ParseError);
  CHECK_THROWS_AS(tp::parse("[a.b.c]", o), tp::ParseError);
  tp::ParseOptions small;
  small.max_input_bytes = 4;
  CHECK_THROWS_AS(tp::parse("a = 1", small), tp::ParseError);
  CHECK_NOTHROW(tp::parse("a=1", small));
}

TEST_CASE("error messages stay short", "[errors]") {
  const std::string key(500, 'k');
  const tp::ParseError e = error_of(key + " = 1\n" + key + " = 2");
  CHECK(std::string(e.what()).size() < 200);
}

TEST_CASE("write keeps order and quotes only when needed", "[write]") {
  const tp::Table t = tp::parse("b = 1\na = \"x\"\n[t]\nc = true");
  CHECK(tp::write(t) == "b = 1\na = \"x\"\n\n[t]\nc = true\n");
  CHECK(tp::write(tp::parse("\"with space\" = 1\na-b_c = 2\n\"\" = 3\n\"d.e\" = 4")) ==
        "\"with space\" = 1\na-b_c = 2\n\"\" = 3\n\"d.e\" = 4\n");
  CHECK(tp::write(tp::parse("a = 1.0\nb = inf\nc = -inf\nd = nan\ne = 1e300\nf = -0.0")) ==
        "a = 1.0\nb = inf\nc = -inf\nd = nan\ne = 1e+300\nf = -0.0\n");
  CHECK(tp::write(tp::parse("a = 1979-05-27T07:32:00Z\nb = 1979-05-27T00:32:00.999999-07:00\nc = 07:32:00\n"
                            "d = 1979-05-27\ne = 1979-05-27T07:32:00\nf = 1979-05-27T07:32:00+05:30")) ==
        "a = 1979-05-27T07:32:00Z\nb = 1979-05-27T00:32:00.999999-07:00\nc = 07:32:00\nd = 1979-05-27\n"
        "e = 1979-05-27T07:32:00\nf = 1979-05-27T07:32:00+05:30\n");
  CHECK(tp::write(tp::parse("a = \"q\\\"\\\\\\b\\t\\n\\f\\r\\u0001\\u007f\"")) ==
        "a = \"q\\\"\\\\\\b\\t\\n\\f\\r\\u0001\\u007F\"\n");
}

TEST_CASE("write round-trips tables and arrays of tables", "[write]") {
  const std::string doc =
      "a = [1, [2, 3], { x = 1 }]\ne = []\ni = {}\n[t]\nk = 1\n[t.u]\nv = 2\n[[arr]]\nn = 1\n[arr.sub]\nm = 3\n"
      "[[arr]]\nn = 2\n[[arr]]\n[empty]\n";
  const tp::Table t = tp::parse(doc);
  const std::string text = tp::write(t);
  CHECK(tp::parse(text) == t);
  CHECK(text.find("[[arr]]") != std::string::npos);
  CHECK(text.find("[t.u]") != std::string::npos);
  CHECK(tp::write(tp::Table{}).empty());
}

TEST_CASE("write rejects missing values and deep nesting", "[write]") {
  tp::Table t;
  t.set("a", tp::Value());
  CHECK_THROWS_AS(tp::write(t), tp::WriteError);
  CHECK_THROWS_AS(tp::to_tagged_json(t), tp::WriteError);
  tp::Table arr;
  arr.set("a", tp::Value(tp::Array{tp::Value()}));
  CHECK_THROWS_AS(tp::write(arr), tp::WriteError);
  CHECK_THROWS_AS(tp::to_tagged_json(arr), tp::WriteError);
  tp::Table inl;
  inl.set("x", tp::Value());
  tp::Table holder;
  holder.set("a", tp::Value(tp::Array{tp::Value(inl)}));
  CHECK_THROWS_AS(tp::write(holder), tp::WriteError);
  const auto wrap = [](int levels) {
    tp::Table cur;
    for (int i = 0; i < levels; ++i) {
      tp::Table outer;
      outer.set("a", tp::Value(std::move(cur)));
      cur = std::move(outer);
    }
    return cur;
  };
  // Values nest at most 512 levels, so 600 wrappers are refused at construction.
  CHECK_THROWS_AS(wrap(600), std::length_error);
  CHECK_NOTHROW(tp::write(wrap(510)));
  const auto wrap_array = [](int levels) {
    tp::Value deep_array{tp::Array{}};
    for (int i = 0; i < levels; ++i) {
      deep_array = tp::Value(tp::Array{deep_array});
    }
    return deep_array;
  };
  CHECK_THROWS_AS(wrap_array(600), std::length_error);
  const auto wrap_inline = [](int levels) {
    tp::Value deep_inline{tp::Table{}};
    for (int i = 0; i < levels; ++i) {
      tp::Table w;
      w.set("a", deep_inline);
      deep_inline = tp::Value(std::move(w));
    }
    return deep_inline;
  };
  CHECK_THROWS_AS(wrap_inline(600), std::length_error);
  CHECK(tp::WriteError("x").code() == "toml.write_error");
}

TEST_CASE("tagged JSON follows toml-test", "[json]") {
  CHECK(tp::to_tagged_json(tp::parse("a = 1")) == "{\"a\":{\"type\":\"integer\",\"value\":\"1\"}}");
  CHECK(tp::to_tagged_json(tp::Table{}) == "{}");
  CHECK(tp::to_tagged_json(tp::parse("s = \"x\\\"y\"\nf = 1.5\nb = true\nn = nan\ni = -inf")) ==
        "{\"s\":{\"type\":\"string\",\"value\":\"x\\\"y\"},\"f\":{\"type\":\"float\",\"value\":\"1.5\"},"
        "\"b\":{\"type\":\"bool\",\"value\":\"true\"},\"n\":{\"type\":\"float\",\"value\":\"nan\"},"
        "\"i\":{\"type\":\"float\",\"value\":\"-inf\"}}");
  CHECK(tp::to_tagged_json(
            tp::parse("a = 1979-05-27T07:32:00Z\nb = 1979-05-27T07:32:00\nc = 1979-05-27\nd = 07:32:00")) ==
        "{\"a\":{\"type\":\"datetime\",\"value\":\"1979-05-27T07:32:00Z\"},"
        "\"b\":{\"type\":\"datetime-local\",\"value\":\"1979-05-27T07:32:00\"},"
        "\"c\":{\"type\":\"date-local\",\"value\":\"1979-05-27\"},\"d\":{\"type\":\"time-local\",\"value\":\"07:32:"
        "00\"}}");
  CHECK(tp::to_tagged_json(tp::parse("a = [1, 2]\n[t]\nb = []")) ==
        "{\"a\":[{\"type\":\"integer\",\"value\":\"1\"},{\"type\":\"integer\",\"value\":\"2\"}],"
        "\"t\":{\"b\":[]}}");
}

TEST_CASE("value and table api", "[api]") {
  CHECK(tp::Value(1).as_int() == 1);
  CHECK(tp::Value(std::int64_t{2}).as_int() == 2);
  CHECK(tp::Value(true).as_bool() == true);
  CHECK(tp::Value("s").as_string() == "s");
  CHECK(tp::Value(std::string("t")).as_string() == "t");
  CHECK(tp::Value(1.5).as_float() == 1.5);
  CHECK(tp::Value(tp::LocalDate{2000, 1, 1}).as_local_date().has_value());
  CHECK(tp::Value(tp::LocalTime{}).as_local_time().has_value());
  CHECK(tp::Value(tp::LocalDateTime{}).as_local_datetime().has_value());
  CHECK(tp::Value(tp::OffsetDateTime{}).as_offset_datetime().has_value());
  CHECK(tp::Value().is_missing());
  CHECK(!tp::Value(1).is_missing());
  CHECK(!tp::Value(1).as_string().has_value());
  CHECK(tp::Value(1).as_array() == nullptr);
  CHECK(tp::Value(1).as_table() == nullptr);
  CHECK(tp::Value(1) == tp::Value(1));
  CHECK(!(tp::Value(1) == tp::Value(2)));
  CHECK(!(tp::Value(1) == tp::Value(1.0)));
  const double nan = std::numeric_limits<double>::quiet_NaN();
  CHECK(tp::Value(nan) == tp::Value(nan));
  CHECK(!(tp::Value(0.0) == tp::Value(-0.0)));
  CHECK(tp::Value(tp::Array{tp::Value(1)}) == tp::Value(tp::Array{tp::Value(1)}));

  tp::Table t;
  t.set("b", tp::Value(1));
  t.set("a", tp::Value(2));
  t.set("b", tp::Value(3));
  CHECK(t.size() == 2);
  CHECK(!t.empty());
  CHECK(t.contains("a"));
  CHECK(!t.contains("z"));
  CHECK(t.keys() == std::vector<std::string>{"b", "a"});
  CHECK(t.value_at(0).as_int() == 3);
  CHECK_THROWS_AS(static_cast<void>(t.value_at(5)), std::out_of_range);
  tp::Value* v = t.find("a");
  REQUIRE(v != nullptr);
  *v = tp::Value(9);
  CHECK(t.at_path("a").as_int() == 9);
  CHECK(t.find("zz") == nullptr);

  tp::Table u;
  u.set("a", tp::Value(9));
  u.set("b", tp::Value(3));
  CHECK(t == u);
  u.set("b", tp::Value(4));
  CHECK(!(t == u));
  tp::Table w;
  w.set("a", tp::Value(9));
  w.set("c", tp::Value(3));
  CHECK(!(t == w));
  tp::Table x;
  x.set("a", tp::Value(9));
  CHECK(!(t == x));
  CHECK(tp::ParseError("m", 3, 4).line() == 3);
  CHECK(tp::ParseError("m", 3, 4).column() == 4);
  CHECK(toml::parse("a = 1").size() == 1);
}

TEST_CASE("hand-written conformance cases", "[parse]") {
  const tp::Table spec = tp::parse(
      "# This is a TOML document\ntitle = \"TOML Example\"\n\n[owner]\nname = \"Tom\"\ndob = "
      "1979-05-27T07:32:00-08:00\n\n"
      "[database]\nenabled = true\nports = [ 8000, 8001, 8002 ]\ndata = [ [\"delta\", \"phi\"], [3.14] ]\n"
      "temp_targets = { cpu = 79.5, case = 72.0 }\n\n[servers]\n\n[servers.alpha]\nip = \"10.0.0.1\"\n\n"
      "[[products]]\nname = \"Hammer\"\nsku = 738594937\n\n[[products]]\n\n[[products]]\nname = \"Nail\"\n");
  CHECK(spec.at_path("database.ports").as_array()->size() == 3);
  CHECK(spec.at_path("products").as_array()->size() == 3);
  CHECK(spec.at_path("servers.alpha.ip").as_string() == "10.0.0.1");
  CHECK(tp::parse(tp::write(spec)) == spec);
}

TEST_CASE("ParseOptions::max_depth defaults to 128", "[errors]") {
  const tp::ParseOptions defaults;
  CHECK(defaults.max_depth == 128);
  std::string deep;
  for (int i = 0; i < 200; ++i) {
    deep += '[';
  }
  CHECK_THROWS_AS(tp::parse("a = " + deep), tp::ParseError);
}

TEST_CASE("deep values copy and destroy without overflowing the stack", "[write]") {
  tp::Value deep{tp::Array{}};
  // 511 wrappers around the empty array: depth 512, the maximum accepted.
  for (int i = 0; i < 511; ++i) {
    tp::Array level;
    level.push_back(deep);
    deep = tp::Value(std::move(level));
  }
  tp::Value copy = deep;
  CHECK(copy == deep);

  // Assignment over a deep value, and self-assignment, keep the tree intact.
  tp::Value other{tp::Array{}};
  other = deep;
  CHECK(other == deep);
  const tp::Value& alias = other;
  other = alias;
  CHECK(other == deep);
}

TEST_CASE("copying a scalar value keeps its alternative", "[write]") {
  const tp::Value text{std::string{"x"}};
  tp::Value copy = text;
  CHECK(copy == text);
  copy = tp::Value{std::int64_t{7}};
  CHECK(copy != text);
  copy = text;
  CHECK(copy == text);
}

TEST_CASE("writer depth limit is 512 levels", "[write]") {
  const auto nested_table = [](std::size_t levels) {
    tp::Value v{tp::Table{}};
    for (std::size_t i = 0; i < levels; ++i) {
      tp::Table t;
      t.set("a", std::move(v));
      v = tp::Value(std::move(t));
    }
    return v;
  };
  // A root table counts as one level: 510 wrappers give 512 levels (accepted).
  // 511 wrappers would reach 513 levels, so the value API refuses them at set().
  tp::Table ok;
  ok.set("x", nested_table(510));
  CHECK_NOTHROW(tp::to_tagged_json(ok));
  tp::Table too_deep;
  CHECK_THROWS_AS(too_deep.set("x", nested_table(511)), std::length_error);
}

TEST_CASE("parse keeps the value tree within 512 levels", "[limits]") {
  // The root table is one level, so 511 nested arrays reach 512 levels and 512 arrays reach 513.
  const auto nested = [](std::size_t n) { return "a = " + std::string(n, '[') + std::string(n, ']'); };
  tp::ParseOptions at_limit;
  at_limit.max_depth = 512;
  CHECK_NOTHROW(tp::parse(nested(511), at_limit));
  CHECK_THROWS_AS(tp::parse(nested(512), at_limit), tp::ParseError);
  tp::ParseOptions above_limit;
  above_limit.max_depth = 100000;
  CHECK_THROWS_AS(tp::parse(nested(512), above_limit), tp::ParseError);
}

TEST_CASE("value API rejects nesting beyond 512 levels", "[limits]") {
  tp::Value v{tp::Array{}};
  for (int i = 0; i < 511; ++i) {
    tp::Array level;
    level.emplace_back(std::move(v));
    v = tp::Value(std::move(level));
  }
  tp::Array too_deep;
  too_deep.emplace_back(std::move(v));
  CHECK_THROWS_AS(tp::Value(std::move(too_deep)), std::length_error);
}
