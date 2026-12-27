#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "trysac/toml_parser/toml.hpp"

namespace tp = trysac::toml_parser;
namespace fs = std::filesystem;

namespace {

struct Json {
  enum class Kind : std::uint8_t { kObject, kArray, kString };
  Kind kind = Kind::kString;
  std::string text;
  std::vector<std::string> keys;
  std::vector<Json> items;
};

class JsonReader {
 public:
  explicit JsonReader(std::string s) : s_(std::move(s)) {}

  // Iterative parser: containers still open are kept on an explicit stack.
  Json read() {
    std::vector<Json> open;
    while (true) {
      skip();
      Json done;
      const char c = s_.at(p_);
      if (c == '{' || c == '[') {
        Json node;
        node.kind = c == '{' ? Json::Kind::kObject : Json::Kind::kArray;
        ++p_;
        skip();
        if (s_.at(p_) == (c == '{' ? '}' : ']')) {
          ++p_;
          done = std::move(node);
        } else {
          open.push_back(std::move(node));
          if (c == '{') {
            read_key(open.back());
          }
          continue;
        }
      } else {
        done.text = string();
      }
      while (true) {
        if (open.empty()) {
          return done;
        }
        open.back().items.push_back(std::move(done));
        skip();
        if (s_.at(p_) == ',') {
          ++p_;
          if (open.back().kind == Json::Kind::kObject) {
            read_key(open.back());
          }
          break;
        }
        ++p_;
        done = std::move(open.back());
        open.pop_back();
      }
    }
  }

 private:
  std::string s_;
  std::size_t p_ = 0;

  void read_key(Json& object) {
    skip();
    object.keys.push_back(string());
    skip();
    ++p_;
  }

  void skip() {
    while (p_ < s_.size() && (s_.at(p_) == ' ' || s_.at(p_) == '\n' || s_.at(p_) == '\t' || s_.at(p_) == '\r')) {
      ++p_;
    }
  }

  static void utf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) {
      out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
      out.push_back(static_cast<char>(0xC0U | (cp >> 6U)));
      out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else if (cp < 0x10000) {
      out.push_back(static_cast<char>(0xE0U | (cp >> 12U)));
      out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
      out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else {
      out.push_back(static_cast<char>(0xF0U | (cp >> 18U)));
      out.push_back(static_cast<char>(0x80U | ((cp >> 12U) & 0x3FU)));
      out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
      out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    }
  }

  std::uint32_t hex4() {
    const auto v = static_cast<std::uint32_t>(std::stoul(s_.substr(p_, 4), nullptr, 16));
    p_ += 4;
    return v;
  }

  std::string string() {
    std::string out;
    ++p_;
    while (s_.at(p_) != '"') {
      char c = s_.at(p_++);
      if (c != '\\') {
        out.push_back(c);
        continue;
      }
      c = s_.at(p_++);
      switch (c) {
        case 'b':
          out.push_back('\b');
          break;
        case 'f':
          out.push_back('\f');
          break;
        case 'n':
          out.push_back('\n');
          break;
        case 'r':
          out.push_back('\r');
          break;
        case 't':
          out.push_back('\t');
          break;
        case 'u': {
          std::uint32_t cp = hex4();
          if (cp >= 0xD800 && cp < 0xDC00 && s_.substr(p_, 2) == "\\u") {
            p_ += 2;
            cp = 0x10000 + ((cp - 0xD800) << 10U) + (hex4() - 0xDC00);
          }
          utf8(out, cp);
          break;
        }
        default:
          out.push_back(c);
      }
    }
    ++p_;
    return out;
  }
};

const Json* member(const Json& j, const std::string& key) {
  for (std::size_t i = 0; i < j.keys.size(); ++i) {
    if (j.keys.at(i) == key) {
      return &j.items.at(i);
    }
  }
  return nullptr;
}

bool is_leaf(const Json& j) {
  const Json* type = member(j, "type");
  const Json* value = member(j, "value");
  return j.kind == Json::Kind::kObject && j.keys.size() == 2 && type != nullptr && value != nullptr &&
         type->kind == Json::Kind::kString && value->kind == Json::Kind::kString;
}

std::string upper(std::string s) {
  for (char& c : s) {
    if (c >= 'a' && c <= 'z') {
      c = static_cast<char>(c - 'a' + 'A');
    }
  }
  return s;
}

// Trailing zeros in a fractional second carry no meaning (".6" equals ".600"), so they are dropped.
std::string canonical_time(const std::string& text) {
  std::string out = upper(text);
  const std::size_t dot = out.find('.');
  if (dot == std::string::npos) {
    return out;
  }
  std::size_t end = dot + 1;
  while (end < out.size() && out.at(end) >= '0' && out.at(end) <= '9') {
    ++end;
  }
  std::size_t kept = end;
  while (kept > dot + 1 && out.at(kept - 1) == '0') {
    --kept;
  }
  if (kept == dot + 1) {
    kept = dot;
  }
  out.erase(kept, end - kept);
  return out;
}

// Iterative structural comparison: pending pairs live on an explicit stack.
bool same_json(const Json& a0, const Json& b0) {
  std::vector<std::pair<const Json*, const Json*>> pending{{&a0, &b0}};
  while (!pending.empty()) {
    const auto [a, b] = pending.back();
    pending.pop_back();
    if (a->kind != b->kind) {
      return false;
    }
    if (a->kind == Json::Kind::kString) {
      if (a->text != b->text) {
        return false;
      }
      continue;
    }
    if (a->kind == Json::Kind::kArray) {
      if (a->items.size() != b->items.size()) {
        return false;
      }
      for (std::size_t i = 0; i < a->items.size(); ++i) {
        pending.emplace_back(&a->items.at(i), &b->items.at(i));
      }
      continue;
    }
    if (is_leaf(*a) && is_leaf(*b)) {
      const std::string& type = member(*a, "type")->text;
      const std::string& va = member(*a, "value")->text;
      const std::string& vb = member(*b, "value")->text;
      if (type != member(*b, "type")->text) {
        return false;
      }
      if (type == "float") {
        if (va == vb) {
          continue;
        }
        const bool special = va.find_first_of("in") != std::string::npos || vb.find_first_of("in") != std::string::npos;
        if (special || std::stod(va) != std::stod(vb)) {
          return false;
        }
        continue;
      }
      if (type.starts_with("date") || type.starts_with("time")) {
        if (canonical_time(va) != canonical_time(vb)) {
          return false;
        }
        continue;
      }
      if (va != vb) {
        return false;
      }
      continue;
    }
    if (a->keys.size() != b->keys.size()) {
      return false;
    }
    for (std::size_t i = 0; i < a->keys.size(); ++i) {
      const Json* other = member(*b, a->keys.at(i));
      if (other == nullptr) {
        return false;
      }
      pending.emplace_back(&a->items.at(i), other);
    }
  }
  return true;
}

std::string slurp(const fs::path& p) {
  const std::ifstream in(p, std::ios::binary);
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

}  // namespace

TEST_CASE("toml-test v2.2.0 suite for TOML 1.0.0", "[conformance]") {
  const fs::path suite = fs::path("build") / "conformance" / "toml-test";
  if (!fs::is_directory(suite / "tests") || !fs::exists(suite / "tests" / "files-toml-1.0.0")) {
    SKIP("toml-test suite absent at build/conformance/toml-test; run ci/conformance-setup.sh first");
  }
  const fs::path root = suite / "tests";
  std::ifstream list(root / "files-toml-1.0.0");
  std::string line;
  std::size_t valid = 0;
  std::size_t invalid = 0;
  while (std::getline(list, line)) {
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    if (line.size() < 5 || line.substr(line.size() - 5) != ".toml") {
      continue;
    }
    INFO(line);
    const std::string text = slurp(root / line);
    if (line.starts_with("valid/")) {
      ++valid;
      const std::string expected = slurp(root / (line.substr(0, line.size() - 5) + ".json"));
      try {
        const std::string produced = tp::to_tagged_json(tp::parse(text));
        const Json got = JsonReader(produced).read();
        const Json want = JsonReader(expected).read();
        CHECK(same_json(got, want));
      } catch (const std::exception& e) {
        FAIL_CHECK("valid file failed: " << e.what());
      }
    } else if (line.starts_with("invalid/")) {
      ++invalid;
      CHECK_THROWS_AS(tp::parse(text), tp::ParseError);
    }
  }
  CHECK(valid > 0);
  CHECK(invalid > 0);
}
