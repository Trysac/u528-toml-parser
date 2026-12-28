#include "trysac/toml_parser/toml.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace trysac::toml_parser {

ParseError::ParseError(const std::string& message, std::size_t line, std::size_t column)
    : std::invalid_argument(message + " (line " + std::to_string(line) + ", column " + std::to_string(column) + ")"),
      line_(line),
      column_(column) {}
std::size_t ParseError::line() const noexcept { return line_; }
std::size_t ParseError::column() const noexcept { return column_; }
std::string_view ParseError::code() noexcept { return "toml.parse_error"; }

WriteError::WriteError(const std::string& message) : std::invalid_argument(message) {}
std::string_view WriteError::code() noexcept { return "toml.write_error"; }

std::size_t Table::size() const noexcept { return keys_.size(); }
bool Table::empty() const noexcept { return keys_.empty(); }
bool Table::contains(std::string_view key) const { return find(key) != nullptr; }

const Value* Table::find(std::string_view key) const {
  const auto it = index_.find(std::string(key));
  return it == index_.end() ? nullptr : &values_.at(it->second);
}

Value* Table::find(std::string_view key) {
  const auto it = index_.find(std::string(key));
  return it == index_.end() ? nullptr : &values_.at(it->second);
}

namespace {
const Value& missing_value() {
  static const Value kMissing{};
  return kMissing;
}
}  // namespace

const Value& Table::at_path(std::string_view path) const {
  const Table* current = this;
  while (true) {
    const auto dot = path.find('.');
    const Value* v = current->find(path.substr(0, dot));
    if (v == nullptr) {
      return missing_value();
    }
    if (dot == std::string_view::npos) {
      return *v;
    }
    current = v->as_table();
    if (current == nullptr) {
      return missing_value();
    }
    path.remove_prefix(dot + 1);
  }
}

namespace {
// Deepest container nesting a value may have. Bounds recursion in the implicit destructors and in equality.
constexpr std::size_t kMaxNesting = 512;
std::size_t checked_depth(std::size_t depth) {
  if (depth > kMaxNesting) {
    throw std::length_error("toml value nests deeper than 512 levels");
  }
  return depth;
}
}  // namespace

void Table::set(std::string key, Value value) {
  depth_ = std::max(depth_, checked_depth(value.depth_ + 1));
  const auto it = index_.find(key);
  if (it != index_.end()) {
    values_.at(it->second) = std::move(value);
    return;
  }
  index_.emplace(key, keys_.size());
  keys_.push_back(std::move(key));
  values_.push_back(std::move(value));
}

const std::vector<std::string>& Table::keys() const noexcept { return keys_; }
const Value& Table::value_at(std::size_t index) const { return values_.at(index); }

bool Table::operator==(const Table& other) const {
  if (keys_.size() != other.keys_.size()) {
    return false;
  }
  for (std::size_t i = 0; i < keys_.size(); ++i) {
    const Value* o = other.find(keys_.at(i));
    if (o == nullptr || !Value::equal_tree(values_.at(i), *o)) {
      return false;
    }
  }
  return true;
}

Value::Value(std::string v) : data_(std::in_place_type<std::string>, std::move(v)) {}
Value::Value(const char* v) : data_(std::in_place_type<std::string>, v) {}
Value::Value(std::int64_t v) : data_(std::in_place_type<std::int64_t>, v) {}
Value::Value(int v) : data_(std::in_place_type<std::int64_t>, static_cast<std::int64_t>(v)) {}
Value::Value(double v) : data_(std::in_place_type<double>, v) {}
Value::Value(bool v) : data_(std::in_place_type<bool>, v) {}
Value::Value(LocalDate v) : data_(std::in_place_type<LocalDate>, v) {}
Value::Value(LocalTime v) : data_(std::in_place_type<LocalTime>, v) {}
Value::Value(LocalDateTime v) : data_(std::in_place_type<LocalDateTime>, v) {}
Value::Value(OffsetDateTime v) : data_(std::in_place_type<OffsetDateTime>, v) {}
Value::Value(Array v) : data_(std::in_place_type<Array>, std::move(v)) {
  std::size_t deepest = 0;
  for (const Value& child : std::get<Array>(data_)) {
    deepest = std::max(deepest, child.depth_);
  }
  depth_ = checked_depth(deepest + 1);
}
Value::Value(Table v)
    : data_(std::in_place_type<Table>, std::move(v)), depth_(checked_depth(std::get<Table>(data_).depth_)) {}

Value::Value(const Value& other) : data_(std::monostate{}) { copy_tree(*this, other); }

Value& Value::operator=(const Value& other) {
  if (this != &other) {
    Value copy(other);
    data_ = std::move(copy.data_);
    depth_ = copy.depth_;
  }
  return *this;
}

void Value::copy_tree(Value& dst, const Value& src) {
  std::vector<std::pair<const Value*, Value*>> stack{{&src, &dst}};
  while (!stack.empty()) {
    const auto [from, to] = stack.back();
    stack.pop_back();
    to->depth_ = from->depth_;
    if (const auto* array = std::get_if<Array>(&from->data_)) {
      auto& out = to->data_.emplace<Array>(array->size());
      for (std::size_t i = 0; i < array->size(); ++i) {
        stack.emplace_back(&array->at(i), &out.at(i));
      }
    } else if (const auto* table = std::get_if<Table>(&from->data_)) {
      auto& out = to->data_.emplace<Table>();
      out.keys_ = table->keys_;
      out.index_ = table->index_;
      out.values_.resize(table->values_.size());
      for (std::size_t i = 0; i < table->values_.size(); ++i) {
        stack.emplace_back(&table->values_.at(i), &out.values_.at(i));
      }
    } else {
      // Scalars only: Array and Table are handled above, so no Value copy is instantiated here.
      std::visit(
          [to](const auto& alt) {
            using Alt = std::decay_t<decltype(alt)>;
            if constexpr (!std::is_same_v<Alt, Array> && !std::is_same_v<Alt, Table>) {
              to->data_.template emplace<Alt>(alt);
            }
          },
          from->data_);
    }
  }
}

namespace {
bool same(double a, double b) {
  if (std::isnan(a) && std::isnan(b)) {
    return true;
  }
  return a == b && std::signbit(a) == std::signbit(b);
}
template <class T>
bool same(const T& a, const T& b) {
  return a == b;
}
}  // namespace

bool Value::operator==(const Value& other) const { return equal_tree(*this, other); }

bool Value::equal_tree(const Value& a, const Value& b) {
  std::vector<std::pair<const Value*, const Value*>> stack{{&a, &b}};
  while (!stack.empty()) {
    const auto [x, y] = stack.back();
    stack.pop_back();
    if (x->data_.index() != y->data_.index()) {
      return false;
    }
    if (const auto* xa = std::get_if<Array>(&x->data_)) {
      const auto& ya = std::get<Array>(y->data_);
      if (xa->size() != ya.size()) {
        return false;
      }
      for (std::size_t i = 0; i < xa->size(); ++i) {
        stack.emplace_back(&xa->at(i), &ya.at(i));
      }
    } else if (const auto* xt = std::get_if<Table>(&x->data_)) {
      const auto& yt = std::get<Table>(y->data_);
      if (xt->keys_.size() != yt.keys_.size()) {
        return false;
      }
      for (std::size_t i = 0; i < xt->keys_.size(); ++i) {
        const Value* o = yt.find(xt->keys_.at(i));
        if (o == nullptr) {
          return false;
        }
        stack.emplace_back(&xt->values_.at(i), o);
      }
    } else if (!std::visit(
                   [](const auto& l, const auto& r) -> bool {
                     using L = std::decay_t<decltype(l)>;
                     using R = std::decay_t<decltype(r)>;
                     if constexpr (std::is_same_v<L, R>) {
                       return same(l, r);
                     } else {
                       return false;
                     }
                   },
                   x->data_, y->data_)) {
      return false;
    }
  }
  return true;
}

namespace {

constexpr std::size_t kMaxWriteDepth = 512;
constexpr std::size_t kMaxQuotedKey = 60;

bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_hex(char c) { return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
bool is_oct(char c) { return c >= '0' && c <= '7'; }
bool is_bin(char c) { return c == '0' || c == '1'; }
bool is_bare(char c) { return is_digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '-'; }
bool is_token(char c) { return is_bare(c) || c == '+' || c == '.' || c == ':'; }

std::string quoted(std::string_view key) {
  std::string out = "`";
  out.append(key.substr(0, kMaxQuotedKey));
  if (key.size() > kMaxQuotedKey) {
    out += "...";
  }
  out += '`';
  return out;
}

std::size_t first_invalid_utf8(std::string_view s) {
  std::size_t i = 0;
  while (i < s.size()) {
    const auto c = static_cast<unsigned char>(s.at(i));
    if (c < 0x80) {
      ++i;
      continue;
    }
    std::size_t len = 0;
    std::uint32_t cp = 0;
    if (c >= 0xC2 && c <= 0xDF) {
      len = 2;
      cp = c & 0x1FU;
    } else if (c >= 0xE0 && c <= 0xEF) {
      len = 3;
      cp = c & 0x0FU;
    } else if (c >= 0xF0 && c <= 0xF4) {
      len = 4;
      cp = c & 0x07U;
    } else {
      return i;
    }
    if (i + len > s.size()) {
      return i;
    }
    for (std::size_t k = 1; k < len; ++k) {
      const auto cc = static_cast<unsigned char>(s.at(i + k));
      if ((cc & 0xC0U) != 0x80U) {
        return i;
      }
      cp = (cp << 6U) | (cc & 0x3FU);
    }
    if ((len == 3 && cp < 0x800) || (len == 4 && cp < 0x10000) || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
      return i;
    }
    i += len;
  }
  return std::string_view::npos;
}

void append_utf8(std::string& out, std::uint32_t cp) {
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

// Digits with single underscores between digits; appends the digits without underscores.
bool clean_digits(std::string_view d, bool (*pred)(char), std::string& out) {
  if (d.empty()) {
    return false;
  }
  for (std::size_t i = 0; i < d.size(); ++i) {
    const char c = d.at(i);
    if (pred(c)) {
      out.push_back(c);
    } else if (c == '_') {
      if (i == 0 || i + 1 == d.size() || !pred(d.at(i - 1)) || !pred(d.at(i + 1))) {
        return false;
      }
    } else {
      return false;
    }
  }
  return true;
}

int days_in_month(int year, int month) {
  static constexpr std::array<int, 12> kDays{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (month == 2 && ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0)) {
    return 29;
  }
  return kDays.at(static_cast<std::size_t>(month - 1));
}

bool read_int(std::string_view t, std::size_t pos, std::size_t len, int& out) {
  if (pos + len > t.size()) {
    return false;
  }
  int v = 0;
  for (std::size_t i = 0; i < len; ++i) {
    const char c = t.at(pos + i);
    if (!is_digit(c)) {
      return false;
    }
    v = (v * 10) + (c - '0');
  }
  out = v;
  return true;
}

// Reads HH:MM:SS[.frac]; returns the number of characters used, or 0 when invalid.
std::size_t time_prefix(std::string_view t, LocalTime& out) {
  int h = 0;
  int m = 0;
  int s = 0;
  if (t.size() < 8 || t.at(2) != ':' || t.at(5) != ':' || !read_int(t, 0, 2, h) || !read_int(t, 3, 2, m) ||
      !read_int(t, 6, 2, s)) {
    return 0;
  }
  if (h > 23 || m > 59 || s > 60) {
    return 0;
  }
  std::size_t i = 8;
  std::uint32_t ns = 0;
  if (i < t.size() && t.at(i) == '.') {
    ++i;
    std::size_t digits = 0;
    while (i < t.size() && is_digit(t.at(i))) {
      if (digits < 9) {
        ns = (ns * 10) + static_cast<std::uint32_t>(t.at(i) - '0');
      }
      ++digits;
      ++i;
    }
    if (digits == 0) {
      return 0;
    }
    for (std::size_t d = digits; d < 9; ++d) {
      ns *= 10;
    }
  }
  out = LocalTime{.hour = h, .minute = m, .second = s, .nanosecond = ns};
  return i;
}

struct Node {
  enum class Kind : std::uint8_t { kScalar, kArray, kTableArray, kTable };
  Node(Kind k, std::size_t l) : kind(k), line(l) {}
  Node(const Node&) = delete;
  Node& operator=(const Node&) = delete;
  Node(Node&&) = delete;
  Node& operator=(Node&&) = delete;
  ~Node() = default;
  Kind kind;
  std::size_t line;
  Value scalar;
  std::vector<std::unique_ptr<Node>> items;
  std::vector<std::string> keys;
  std::vector<std::unique_ptr<Node>> kids;
  std::unordered_map<std::string, std::size_t> index;
  bool closed = false;
  bool header_defined = false;
  bool dotted = false;

  [[nodiscard]] Node* child(const std::string& k) const {
    const auto it = index.find(k);
    return it == index.end() ? nullptr : kids.at(it->second).get();
  }
  Node* add(std::string k, std::unique_ptr<Node> n) {
    index.emplace(k, kids.size());
    keys.push_back(std::move(k));
    kids.push_back(std::move(n));
    return kids.back().get();
  }
};
using NodePtr = std::unique_ptr<Node>;

// Converts a node tree bottom-up with an explicit stack (post-order), so depth is not limited by the call stack.
Value to_value(const Node& root) {
  struct Frame {
    const Node* node;
    std::size_t next;
  };
  std::vector<Frame> frames{{.node = &root, .next = 0}};
  std::vector<Value> results;
  while (!frames.empty()) {
    const std::size_t top = frames.size() - 1;
    const Node& n = *frames.at(top).node;
    if (n.kind == Node::Kind::kScalar) {
      results.push_back(n.scalar);
      frames.pop_back();
      continue;
    }
    const bool is_array = n.kind != Node::Kind::kTable;
    const std::size_t count = is_array ? n.items.size() : n.kids.size();
    if (frames.at(top).next < count) {
      const Node* child = is_array ? n.items.at(frames.at(top).next).get() : n.kids.at(frames.at(top).next).get();
      ++frames.at(top).next;
      frames.push_back({.node = child, .next = 0});
      continue;
    }
    std::vector<Value> children;
    children.reserve(count);
    for (std::size_t i = results.size() - count; i < results.size(); ++i) {
      children.push_back(std::move(results.at(i)));
    }
    results.resize(results.size() - count);
    if (is_array) {
      Array a;
      a.reserve(count);
      for (Value& child : children) {
        a.push_back(std::move(child));
      }
      results.emplace_back(std::move(a));
    } else {
      Table t;
      for (std::size_t i = 0; i < count; ++i) {
        t.set(n.keys.at(i), std::move(children.at(i)));
      }
      results.emplace_back(std::move(t));
    }
    frames.pop_back();
  }
  return std::move(results.back());
}

class Parser {
 public:
  Parser(std::string_view text, const ParseOptions& options) : s_(text), opt_(options) {}

  Table run() {
    if (s_.size() > opt_.max_input_bytes) {
      fail(0, "input exceeds max_input_bytes");
    }
    validate();
    if (s_.starts_with("\xEF\xBB\xBF")) {
      pos_ = 3;
    }
    root_ = std::make_unique<Node>(Node::Kind::kTable, 1);
    current_ = root_.get();
    while (true) {
      skip_ws();
      if (pos_ >= s_.size()) {
        break;
      }
      const char c = s_.at(pos_);
      if (c == '\n' || c == '\r') {
        ++pos_;
        continue;
      }
      if (c == '#') {
        skip_comment();
        continue;
      }
      if (c == '[') {
        header();
      } else {
        const KeyHead head = keyval_head(current_, depth_);
        NodePtr v = value_tree(head.value_depth);
        head.parent->add(head.last, std::move(v));
      }
      end_statement();
    }
    Table out;
    for (std::size_t i = 0; i < root_->keys.size(); ++i) {
      out.set(root_->keys.at(i), to_value(*root_->kids.at(i)));
    }
    return out;
  }

 private:
  std::string_view s_;
  ParseOptions opt_;
  std::size_t pos_ = 0;
  std::size_t depth_ = 0;
  NodePtr root_;
  Node* current_ = nullptr;
  std::vector<std::size_t> line_starts_;

  [[noreturn]] void fail(std::size_t pos, const std::string& message) const {
    pos = std::min(pos, s_.size());
    std::size_t line = 1;
    std::size_t start = 0;
    for (std::size_t i = 0; i < pos; ++i) {
      if (s_.at(i) == '\n') {
        ++line;
        start = i + 1;
      }
    }
    std::size_t column = 1;
    for (std::size_t i = start; i < pos; ++i) {
      if ((static_cast<unsigned char>(s_.at(i)) & 0xC0U) != 0x80U) {
        ++column;
      }
    }
    throw ParseError(message, line, column);
  }

  [[nodiscard]] std::size_t line_of(std::size_t pos) const {
    return static_cast<std::size_t>(std::ranges::upper_bound(line_starts_, pos) - line_starts_.begin());
  }

  void validate() {
    line_starts_.assign(1, 0);
    const std::size_t bad = first_invalid_utf8(s_);
    const std::size_t limit = bad == std::string_view::npos ? s_.size() : bad;
    for (std::size_t i = 0; i < limit; ++i) {
      const auto c = static_cast<unsigned char>(s_.at(i));
      if (c == '\n') {
        line_starts_.push_back(i + 1);
      } else if (c == '\r') {
        if (i + 1 >= s_.size() || s_.at(i + 1) != '\n') {
          fail(i, "bare carriage return");
        }
      } else if ((c < 0x20 && c != '\t') || c == 0x7F) {
        fail(i, "control character is not allowed");
      }
    }
    if (bad != std::string_view::npos) {
      fail(bad, "invalid UTF-8");
    }
  }

  [[nodiscard]] char at(std::size_t i) const { return pos_ + i < s_.size() ? s_.at(pos_ + i) : '\0'; }
  [[nodiscard]] char cur() const { return at(0); }
  [[nodiscard]] bool looking_at(std::string_view w) const { return s_.substr(pos_, w.size()) == w; }

  void skip_ws() {
    while (cur() == ' ' || cur() == '\t') {
      ++pos_;
    }
  }
  void skip_comment() {
    while (pos_ < s_.size() && s_.at(pos_) != '\n' && s_.at(pos_) != '\r') {
      ++pos_;
    }
  }
  void skip_space_comments() {
    while (true) {
      const char c = cur();
      if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
        ++pos_;
      } else if (c == '#') {
        skip_comment();
      } else {
        return;
      }
    }
  }
  void end_statement() {
    skip_ws();
    if (cur() == '#') {
      skip_comment();
    }
    if (pos_ < s_.size() && cur() != '\n' && cur() != '\r') {
      fail(pos_, "expected end of line");
    }
  }

  [[nodiscard]] NodePtr scalar(Value v, std::size_t start) const {
    auto n = std::make_unique<Node>(Node::Kind::kScalar, line_of(start));
    n->scalar = std::move(v);
    return n;
  }

  std::string key_part() {
    const char c = cur();
    if (c == '"') {
      return basic_string();
    }
    if (c == '\'') {
      return literal_string();
    }
    const std::size_t start = pos_;
    while (is_bare(cur())) {
      ++pos_;
    }
    if (pos_ == start) {
      fail(start, "expected a key");
    }
    return std::string(s_.substr(start, pos_ - start));
  }

  std::vector<std::string> key() {
    std::vector<std::string> parts;
    while (true) {
      skip_ws();
      parts.push_back(key_part());
      skip_ws();
      if (cur() == '.') {
        ++pos_;
        continue;
      }
      return parts;
    }
  }

  Node* descend_header(Node* t, const std::string& k, std::size_t pos) {
    Node* c = t->child(k);
    if (c == nullptr) {
      return t->add(k, std::make_unique<Node>(Node::Kind::kTable, line_of(pos)));
    }
    if (c->kind == Node::Kind::kTable) {
      if (c->closed) {
        fail(pos, "cannot extend inline table " + quoted(k) + " defined on line " + std::to_string(c->line));
      }
      return c;
    }
    if (c->kind == Node::Kind::kTableArray) {
      return c->items.back().get();
    }
    fail(pos, "key " + quoted(k) + " is not a table (first defined on line " + std::to_string(c->line) + ")");
  }

  Node* final_header(Node* t, const std::string& k, std::size_t pos, bool array) {
    Node* c = t->child(k);
    if (!array) {
      if (c == nullptr) {
        auto n = std::make_unique<Node>(Node::Kind::kTable, line_of(pos));
        n->header_defined = true;
        return t->add(k, std::move(n));
      }
      if (c->kind == Node::Kind::kTable && !c->closed && !c->header_defined && !c->dotted) {
        c->header_defined = true;
        return c;
      }
      fail(pos, "table " + quoted(k) + " is already defined (first defined on line " + std::to_string(c->line) + ")");
    }
    if (c == nullptr) {
      c = t->add(k, std::make_unique<Node>(Node::Kind::kTableArray, line_of(pos)));
    } else if (c->kind != Node::Kind::kTableArray) {
      fail(pos,
           "key " + quoted(k) + " is not an array of tables (first defined on line " + std::to_string(c->line) + ")");
    }
    auto item = std::make_unique<Node>(Node::Kind::kTable, line_of(pos));
    item->header_defined = true;
    c->items.push_back(std::move(item));
    return c->items.back().get();
  }

  Node* descend_dotted(Node* t, const std::string& k, std::size_t pos) {
    Node* c = t->child(k);
    if (c == nullptr) {
      auto n = std::make_unique<Node>(Node::Kind::kTable, line_of(pos));
      n->dotted = true;
      return t->add(k, std::move(n));
    }
    if (c->kind == Node::Kind::kTable && c->dotted && !c->closed) {
      return c;
    }
    fail(pos,
         "cannot extend " + quoted(k) + " with dotted keys (first defined on line " + std::to_string(c->line) + ")");
  }

  void header() {
    const std::size_t start = pos_;
    ++pos_;
    bool array = false;
    if (cur() == '[') {
      array = true;
      ++pos_;
    }
    const std::vector<std::string> keys = key();
    if (cur() != ']') {
      fail(pos_, "expected ']'");
    }
    ++pos_;
    if (array) {
      if (cur() != ']') {
        fail(pos_, "expected ']]'");
      }
      ++pos_;
    }
    if (keys.size() > opt_.max_depth) {
      fail(start, "nesting exceeds max_depth");
    }
    Node* t = root_.get();
    for (std::size_t i = 0; i + 1 < keys.size(); ++i) {
      t = descend_header(t, keys.at(i), start);
    }
    current_ = final_header(t, keys.back(), start, array);
    depth_ = keys.size();
  }

  // Where a key/value pair goes: the table that receives it, its key, and the depth of its value.
  struct KeyHead {
    Node* parent;
    std::string last;
    std::size_t value_depth;
  };

  // Parses `key = ` up to the value (checks depth, descends dotted keys, rejects duplicates).
  KeyHead keyval_head(Node* t, std::size_t base_depth) {
    const std::size_t start = pos_;
    std::vector<std::string> keys = key();
    if (keys.size() + base_depth > opt_.max_depth) {
      fail(start, "nesting exceeds max_depth");
    }
    if (cur() != '=') {
      fail(pos_, "expected '=' after key");
    }
    ++pos_;
    skip_ws();
    Node* parent = t;
    for (std::size_t i = 0; i + 1 < keys.size(); ++i) {
      parent = descend_dotted(parent, keys.at(i), start);
    }
    std::string last = keys.back();
    if (const Node* existing = parent->child(last)) {
      fail(start, "duplicate key " + quoted(last) + ", first defined on line " + std::to_string(existing->line));
    }
    return KeyHead{.parent = parent, .last = std::move(last), .value_depth = base_depth + keys.size()};
  }

  // Container being filled. Arrays hold items; inline tables hold key/value pairs.
  struct Frame {
    Node* node;
    std::size_t depth;
    bool is_array;
    bool after_item;  // An item or pair was started; a separator or the closing bracket must follow.
  };

  // Parses the value at pos_. Scalars are returned complete; a container is returned with its
  // Frame pushed so the caller's loop fills it.
  NodePtr start_value(std::size_t depth, std::vector<Frame>& frames) {
    const std::size_t start = pos_;
    const char c = cur();
    if (c == '"') {
      if (looking_at(R"(""")")) {
        return scalar(Value(ml_basic()), start);
      }
      return scalar(Value(basic_string()), start);
    }
    if (c == '\'') {
      if (looking_at("'''")) {
        return scalar(Value(ml_literal()), start);
      }
      return scalar(Value(literal_string()), start);
    }
    if (c == '[') {
      if (depth > opt_.max_depth) {
        fail(pos_, "nesting exceeds max_depth");
      }
      auto n = std::make_unique<Node>(Node::Kind::kArray, line_of(pos_));
      ++pos_;
      frames.push_back(Frame{.node = n.get(), .depth = depth, .is_array = true, .after_item = false});
      return n;
    }
    if (c == '{') {
      if (depth > opt_.max_depth) {
        fail(pos_, "nesting exceeds max_depth");
      }
      auto n = std::make_unique<Node>(Node::Kind::kTable, line_of(pos_));
      ++pos_;
      skip_ws();
      if (cur() == '}') {
        ++pos_;
        n->closed = true;
        return n;
      }
      frames.push_back(Frame{.node = n.get(), .depth = depth, .is_array = false, .after_item = false});
      return n;
    }
    return scalar(token_value(), start);
  }

  // Parses one value with an explicit stack of open containers.
  NodePtr value_tree(std::size_t depth) {
    std::vector<Frame> frames;
    NodePtr root = start_value(depth, frames);
    while (!frames.empty()) {
      const std::size_t top = frames.size() - 1;
      const Frame f = frames.at(top);
      if (f.is_array) {
        skip_space_comments();
        if (f.after_item) {
          if (cur() == ',') {
            ++pos_;
            frames.at(top).after_item = false;
            continue;
          }
          if (cur() == ']') {
            ++pos_;
            frames.pop_back();
            continue;
          }
          fail(pos_, "expected ',' or ']' in array");
        }
        if (cur() == ']') {
          ++pos_;
          frames.pop_back();
          continue;
        }
        frames.at(top).after_item = true;
        NodePtr item = start_value(f.depth + 1, frames);
        f.node->items.push_back(std::move(item));
        continue;
      }
      skip_ws();
      if (f.after_item) {
        if (cur() == ',') {
          ++pos_;
          frames.at(top).after_item = false;
          continue;
        }
        if (cur() == '}') {
          ++pos_;
          f.node->closed = true;
          frames.pop_back();
          continue;
        }
        fail(pos_, "expected ',' or '}' in inline table");
      }
      const KeyHead head = keyval_head(f.node, f.depth);
      frames.at(top).after_item = true;
      NodePtr pair = start_value(head.value_depth, frames);
      head.parent->add(head.last, std::move(pair));
    }
    return root;
  }

  std::string literal_string() {
    const std::size_t start = pos_;
    ++pos_;
    const auto end = s_.find('\'', pos_);
    if (end == std::string_view::npos) {
      fail(start, "unterminated string");
    }
    std::string r(s_.substr(pos_, end - pos_));
    if (r.find_first_of("\r\n") != std::string::npos) {
      fail(start, "newline in single-line string");
    }
    pos_ = end + 1;
    return r;
  }

  std::string ml_literal() {
    const std::size_t start = pos_;
    pos_ += 3;
    skip_first_newline();
    std::string out;
    while (true) {
      if (pos_ >= s_.size()) {
        fail(start, "unterminated multi-line string");
      }
      if (s_.at(pos_) == '\'') {
        std::size_t run = 0;
        while (cur() == '\'') {
          ++run;
          ++pos_;
        }
        if (run >= 3) {
          if (run > 5) {
            fail(pos_ - run, "too many quotes");
          }
          out.append(run - 3, '\'');
          return out;
        }
        out.append(run, '\'');
        continue;
      }
      out.push_back(s_.at(pos_));
      ++pos_;
    }
  }

  void skip_first_newline() {
    if (cur() == '\n') {
      ++pos_;
    } else if (cur() == '\r' && at(1) == '\n') {
      pos_ += 2;
    }
  }

  std::string basic_string() {
    const std::size_t start = pos_;
    ++pos_;
    std::string out;
    while (true) {
      if (pos_ >= s_.size()) {
        fail(start, "unterminated string");
      }
      const char c = s_.at(pos_);
      if (c == '"') {
        ++pos_;
        return out;
      }
      if (c == '\n' || c == '\r') {
        fail(pos_, "newline in single-line string");
      }
      if (c == '\\') {
        escape(out);
        continue;
      }
      out.push_back(c);
      ++pos_;
    }
  }

  std::string ml_basic() {
    const std::size_t start = pos_;
    pos_ += 3;
    skip_first_newline();
    std::string out;
    while (true) {
      if (pos_ >= s_.size()) {
        fail(start, "unterminated multi-line string");
      }
      const char c = s_.at(pos_);
      if (c == '"') {
        std::size_t run = 0;
        while (cur() == '"') {
          ++run;
          ++pos_;
        }
        if (run >= 3) {
          if (run > 5) {
            fail(pos_ - run, "too many quotes");
          }
          out.append(run - 3, '"');
          return out;
        }
        out.append(run, '"');
        continue;
      }
      if (c == '\\') {
        std::size_t q = pos_ + 1;
        while (q < s_.size() && (s_.at(q) == ' ' || s_.at(q) == '\t')) {
          ++q;
        }
        if (q < s_.size() && (s_.at(q) == '\n' || s_.at(q) == '\r')) {
          pos_ = q;
          while (pos_ < s_.size() &&
                 (s_.at(pos_) == ' ' || s_.at(pos_) == '\t' || s_.at(pos_) == '\n' || s_.at(pos_) == '\r')) {
            ++pos_;
          }
          continue;
        }
        escape(out);
        continue;
      }
      out.push_back(c);
      ++pos_;
    }
  }

  void escape(std::string& out) {
    const std::size_t at_pos = pos_;
    ++pos_;
    const char e = cur();
    ++pos_;
    switch (e) {
      case 'b':
        out.push_back('\b');
        return;
      case 't':
        out.push_back('\t');
        return;
      case 'n':
        out.push_back('\n');
        return;
      case 'f':
        out.push_back('\f');
        return;
      case 'r':
        out.push_back('\r');
        return;
      case '"':
        out.push_back('"');
        return;
      case '\\':
        out.push_back('\\');
        return;
      case 'u':
        unicode_escape(out, 4, at_pos);
        return;
      case 'U':
        unicode_escape(out, 8, at_pos);
        return;
      default:
        fail(at_pos, "invalid escape sequence");
    }
  }

  void unicode_escape(std::string& out, std::size_t digits, std::size_t at_pos) {
    std::uint32_t cp = 0;
    for (std::size_t i = 0; i < digits; ++i) {
      const char c = cur();
      if (!is_hex(c)) {
        fail(at_pos, "invalid unicode escape");
      }
      const auto uc = static_cast<std::uint32_t>(static_cast<unsigned char>(c));
      const std::uint32_t d = (c >= '0' && c <= '9') ? uc - static_cast<std::uint32_t>('0')
                                                     : ((uc | 0x20U) - static_cast<std::uint32_t>('a')) + 10U;
      cp = (cp << 4U) | d;
      ++pos_;
    }
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
      fail(at_pos, "escape is not a unicode scalar value");
    }
    append_utf8(out, cp);
  }

  Value token_value() {
    const std::size_t start = pos_;
    while (is_token(cur())) {
      ++pos_;
    }
    if (pos_ - start == 10 && cur() == ' ' && is_digit(at(1)) && is_digit(at(2)) && at(3) == ':') {
      ++pos_;
      while (is_token(cur())) {
        ++pos_;
      }
    }
    const std::string_view t = s_.substr(start, pos_ - start);
    if (t.empty()) {
      fail(start, "expected a value");
    }
    if (t == "true") {
      return Value(true);
    }
    if (t == "false") {
      return Value(false);
    }
    if (t.size() >= 8 && t.at(2) == ':') {
      return datetime(t, start);
    }
    if (t.size() >= 10 && is_digit(t.at(0)) && is_digit(t.at(3)) && t.at(4) == '-' && t.at(7) == '-') {
      return datetime(t, start);
    }
    return number(t, start);
  }

  Value datetime(std::string_view t, std::size_t start) {
    std::size_t i = 0;
    LocalDate date;
    bool has_date = false;
    if (t.size() >= 10 && t.at(4) == '-') {
      if (!read_int(t, 0, 4, date.year) || t.at(4) != '-' || !read_int(t, 5, 2, date.month) || t.at(7) != '-' ||
          !read_int(t, 8, 2, date.day) || date.month < 1 || date.month > 12 || date.day < 1 ||
          date.day > days_in_month(date.year, date.month)) {
        fail(start, "invalid date");
      }
      has_date = true;
      i = 10;
      if (i == t.size()) {
        return Value(date);
      }
      if (t.at(i) != 'T' && t.at(i) != 't' && t.at(i) != ' ') {
        fail(start, "invalid date-time");
      }
      ++i;
    }
    LocalTime tm;
    const std::size_t used = time_prefix(t.substr(i), tm);
    if (used == 0) {
      fail(start, "invalid time");
    }
    i += used;
    if (!has_date) {
      if (i != t.size()) {
        fail(start, "invalid time");
      }
      return Value(tm);
    }
    const LocalDateTime local{.date = date, .time = tm};
    if (i == t.size()) {
      return Value(local);
    }
    if (t.at(i) == 'Z' || t.at(i) == 'z') {
      if (i + 1 != t.size()) {
        fail(start, "invalid offset");
      }
      return Value(OffsetDateTime{.local = local, .offset_minutes = 0});
    }
    int hh = 0;
    int mm = 0;
    if ((t.at(i) == '+' || t.at(i) == '-') && t.size() - i == 6 && t.at(i + 3) == ':' && read_int(t, i + 1, 2, hh) &&
        read_int(t, i + 4, 2, mm) && hh <= 23 && mm <= 59) {
      const int minutes = (hh * 60) + mm;
      return Value(OffsetDateTime{.local = local, .offset_minutes = t.at(i) == '-' ? -minutes : minutes});
    }
    fail(start, "invalid offset");
  }

  Value radix(std::string_view digits, int base, bool (*pred)(char), std::size_t start) {
    std::string clean;
    if (!clean_digits(digits, pred, clean)) {
      fail(start, "invalid integer");
    }
    std::uint64_t v = 0;
    const char* end = std::to_address(clean.end());
    const auto r = std::from_chars(clean.data(), end, v, base);
    if (r.ec != std::errc{} || r.ptr != end ||
        v > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
      fail(start, "integer out of 64-bit range");
    }
    return Value(static_cast<std::int64_t>(v));
  }

  Value number(std::string_view t, std::size_t start) {
    std::string_view body = t;
    bool has_sign = false;
    bool negative = false;
    if (body.front() == '+' || body.front() == '-') {
      has_sign = true;
      negative = body.front() == '-';
      body.remove_prefix(1);
    }
    if (body == "inf") {
      return Value(negative ? -std::numeric_limits<double>::infinity() : std::numeric_limits<double>::infinity());
    }
    if (body == "nan") {
      const double nan = std::numeric_limits<double>::quiet_NaN();
      return Value(negative ? -nan : nan);
    }
    if (!has_sign && body.size() > 2 && body.at(0) == '0') {
      if (body.at(1) == 'x') {
        return radix(body.substr(2), 16, is_hex, start);
      }
      if (body.at(1) == 'o') {
        return radix(body.substr(2), 8, is_oct, start);
      }
      if (body.at(1) == 'b') {
        return radix(body.substr(2), 2, is_bin, start);
      }
    }
    const auto j = body.find_first_of(".eE");
    std::string int_part;
    if (!clean_digits(body.substr(0, j), is_digit, int_part)) {
      fail(start, "invalid number");
    }
    if (int_part.size() > 1 && int_part.at(0) == '0') {
      fail(start, "leading zeros are not allowed");
    }
    std::string text = negative ? "-" : "";
    text += int_part;
    if (j == std::string_view::npos) {
      std::int64_t v = 0;
      const char* end = std::to_address(text.end());
      const auto r = std::from_chars(text.data(), end, v);
      if (r.ec != std::errc{} || r.ptr != end) {
        fail(start, "integer out of 64-bit range");
      }
      return Value(v);
    }
    std::string_view rest = body.substr(j);
    if (rest.front() == '.') {
      rest.remove_prefix(1);
      const auto e = rest.find_first_of("eE");
      std::string frac;
      if (!clean_digits(rest.substr(0, e), is_digit, frac)) {
        fail(start, "invalid float");
      }
      text += '.';
      text += frac;
      rest = e == std::string_view::npos ? std::string_view{} : rest.substr(e);
    }
    if (!rest.empty()) {
      rest.remove_prefix(1);
      std::string sign;
      if (!rest.empty() && (rest.front() == '+' || rest.front() == '-')) {
        sign.push_back(rest.front());
        rest.remove_prefix(1);
      }
      std::string exp;
      if (!clean_digits(rest, is_digit, exp)) {
        fail(start, "invalid float exponent");
      }
      text += 'e';
      text += sign;
      text += exp;
    }
    double d = 0;
    const char* end = std::to_address(text.end());
    const auto r = std::from_chars(text.data(), end, d);
    if (r.ec != std::errc{} || r.ptr != end) {
      fail(start, "float out of range");
    }
    return Value(d);
  }
};

std::string pad(long long v, std::size_t width) {
  std::string s = std::to_string(v);
  if (s.size() < width) {
    s.insert(0, width - s.size(), '0');
  }
  return s;
}

std::string format_date(const LocalDate& d) { return pad(d.year, 4) + "-" + pad(d.month, 2) + "-" + pad(d.day, 2); }

std::string format_time(const LocalTime& t) {
  std::string s = pad(t.hour, 2) + ":" + pad(t.minute, 2) + ":" + pad(t.second, 2);
  if (t.nanosecond != 0) {
    std::string f = pad(t.nanosecond, 9);
    while (f.back() == '0') {
      f.pop_back();
    }
    s += "." + f;
  }
  return s;
}

std::string format_local_datetime(const LocalDateTime& d) { return format_date(d.date) + "T" + format_time(d.time); }

std::string format_offset_datetime(const OffsetDateTime& d) {
  const std::string s = format_local_datetime(d.local);
  if (d.offset_minutes == 0) {
    return s + "Z";
  }
  const int m = d.offset_minutes < 0 ? -d.offset_minutes : d.offset_minutes;
  return s + (d.offset_minutes < 0 ? "-" : "+") + pad(m / 60, 2) + ":" + pad(m % 60, 2);
}

std::string format_float(double v) {
  if (std::isnan(v)) {
    return "nan";
  }
  if (std::isinf(v)) {
    return v < 0 ? "-inf" : "inf";
  }
  std::array<char, 64> buf{};
  const auto r = std::to_chars(buf.data(), std::to_address(buf.end()), v);
  std::string s(buf.data(), r.ptr);
  if (s.find_first_of(".eE") == std::string::npos) {
    s += ".0";
  }
  return s;
}

// A double-quoted string whose escapes are valid both in TOML and in JSON.
void append_quoted(std::string& out, std::string_view s) {
  out += '"';
  for (const char c : s) {
    const auto u = static_cast<unsigned char>(c);
    switch (c) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\b':
        out += "\\b";
        break;
      case '\t':
        out += "\\t";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\f':
        out += "\\f";
        break;
      case '\r':
        out += "\\r";
        break;
      default:
        if (u < 0x20 || u == 0x7F) {
          constexpr std::string_view kHex = "0123456789ABCDEF";
          out += "\\u00";
          const auto uu = static_cast<unsigned int>(static_cast<unsigned char>(u));
          out += kHex.at((uu >> 4U) & 0xFU);
          out += kHex.at(uu & 0xFU);
        } else {
          out += c;
        }
    }
  }
  out += '"';
}

std::string key_text(std::string_view k) {
  const bool bare = !k.empty() && std::ranges::all_of(k, is_bare);
  if (bare) {
    return std::string(k);
  }
  std::string out;
  append_quoted(out, k);
  return out;
}

void check_depth(std::size_t depth) {
  if (depth > kMaxWriteDepth) {
    throw WriteError("value is nested too deeply");
  }
}

enum class Mode : std::uint8_t { Toml, Json };

// One pending piece of output: a literal text, a value, or a table.
struct Step {
  const Value* value = nullptr;
  const Table* table = nullptr;
  std::size_t depth = 0;
  std::string text;
};

Step text_step(std::string text) {
  Step s;
  s.text = std::move(text);
  return s;
}

Step value_step(const Value& v, std::size_t depth) {
  Step s;
  s.value = &v;
  s.depth = depth;
  return s;
}

Step table_step(const Table& t, std::size_t depth) {
  Step s;
  s.table = &t;
  s.depth = depth;
  return s;
}

void tag(std::string& out, std::string_view type, const std::string& value) {
  out += R"({"type":")";
  out += type;
  out += R"(","value":)";
  append_quoted(out, value);
  out += '}';
}

void append_scalar(std::string& out, const Value& v, Mode mode) {
  const bool json = mode == Mode::Json;
  std::visit(
      [&out, json](const auto& a) {
        using T = std::decay_t<decltype(a)>;
        if constexpr (std::is_same_v<T, std::monostate>) {
          throw WriteError("cannot write a missing value");
        } else if constexpr (std::is_same_v<T, std::string>) {
          if (json) {
            tag(out, "string", a);
          } else {
            append_quoted(out, a);
          }
        } else if constexpr (std::is_same_v<T, std::int64_t>) {
          if (json) {
            tag(out, "integer", std::to_string(a));
          } else {
            out += std::to_string(a);
          }
        } else if constexpr (std::is_same_v<T, double>) {
          if (json) {
            tag(out, "float", format_float(a));
          } else {
            out += format_float(a);
          }
        } else if constexpr (std::is_same_v<T, bool>) {
          const std::string word = a ? "true" : "false";
          if (json) {
            tag(out, "bool", word);
          } else {
            out += word;
          }
        } else if constexpr (std::is_same_v<T, LocalDate>) {
          if (json) {
            tag(out, "date-local", format_date(a));
          } else {
            out += format_date(a);
          }
        } else if constexpr (std::is_same_v<T, LocalTime>) {
          if (json) {
            tag(out, "time-local", format_time(a));
          } else {
            out += format_time(a);
          }
        } else if constexpr (std::is_same_v<T, LocalDateTime>) {
          if (json) {
            tag(out, "datetime-local", format_local_datetime(a));
          } else {
            out += format_local_datetime(a);
          }
        } else if constexpr (std::is_same_v<T, OffsetDateTime>) {
          if (json) {
            tag(out, "datetime", format_offset_datetime(a));
          } else {
            out += format_offset_datetime(a);
          }
        }
        // Array and Table are expanded by emit_inline, never here.
      },
      v.variant());
}

// Expands one inline table into its ordered output pieces.
std::vector<Step> table_pieces(const Table& t, std::size_t depth, Mode mode) {
  check_depth(depth);
  std::vector<Step> pieces;
  if (mode == Mode::Toml) {
    if (t.empty()) {
      pieces.push_back(text_step("{}"));
      return pieces;
    }
    pieces.push_back(text_step("{ "));
    for (std::size_t i = 0; i < t.size(); ++i) {
      if (i != 0) {
        pieces.push_back(text_step(", "));
      }
      pieces.push_back(text_step(key_text(t.keys().at(i)) + " = "));
      pieces.push_back(value_step(t.value_at(i), depth + 1));
    }
    pieces.push_back(text_step(" }"));
    return pieces;
  }
  pieces.push_back(text_step("{"));
  for (std::size_t i = 0; i < t.size(); ++i) {
    if (i != 0) {
      pieces.push_back(text_step(","));
    }
    std::string key;
    append_quoted(key, t.keys().at(i));
    pieces.push_back(text_step(key + ":"));
    pieces.push_back(value_step(t.value_at(i), depth + 1));
  }
  pieces.push_back(text_step("}"));
  return pieces;
}

// Expands one array into its ordered output pieces.
std::vector<Step> array_pieces(const Array& a, std::size_t depth, Mode mode) {
  check_depth(depth);
  std::vector<Step> pieces;
  pieces.push_back(text_step("["));
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (i != 0) {
      pieces.push_back(text_step(mode == Mode::Toml ? ", " : ","));
    }
    pieces.push_back(value_step(a.at(i), depth + 1));
  }
  pieces.push_back(text_step("]"));
  return pieces;
}

// Writes a value (or table) with an explicit stack; no recursion.
void emit_inline(std::string& out, Step root, Mode mode) {
  std::vector<Step> stack;
  stack.push_back(std::move(root));
  while (!stack.empty()) {
    const Step step = std::move(stack.back());
    stack.pop_back();
    if (step.value == nullptr && step.table == nullptr) {
      out += step.text;
      continue;
    }
    std::vector<Step> pieces;
    if (step.table != nullptr) {
      pieces = table_pieces(*step.table, step.depth, mode);
    } else if (const Array* a = step.value->as_array()) {
      pieces = array_pieces(*a, step.depth, mode);
    } else if (const Table* t = step.value->as_table()) {
      pieces = table_pieces(*t, step.depth, mode);
    } else {
      append_scalar(out, *step.value, mode);
      continue;
    }
    for (auto& piece : std::views::reverse(pieces)) {
      stack.push_back(std::move(piece));
    }
  }
}

bool is_table_array(const Value& v) {
  const Array* a = v.as_array();
  if (a == nullptr || a->empty()) {
    return false;
  }
  return std::ranges::all_of(*a, [](const Value& e) { return e.as_table() != nullptr; });
}

std::string header_text(const std::vector<std::string>& path, bool array) {
  std::string s = array ? "[[" : "[";
  for (std::size_t i = 0; i < path.size(); ++i) {
    if (i != 0) {
      s += '.';
    }
    s += key_text(path.at(i));
  }
  s += array ? "]]\n" : "]\n";
  return s;
}

enum class Head : std::uint8_t { None, Table, ArrayEntry };

// A table still to be written, with its header path and nesting depth.
struct TableTask {
  const Table* table = nullptr;
  std::vector<std::string> path;
  std::size_t depth = 0;
  Head head = Head::None;
};

// TOML writer with an explicit stack; tables keep their document order.
void write_tables(std::string& out, const Table& root) {
  std::vector<TableTask> stack;
  stack.push_back(TableTask{.table = &root, .path = {}, .depth = 0, .head = Head::None});
  while (!stack.empty()) {
    const TableTask task = std::move(stack.back());
    stack.pop_back();
    if (task.head != Head::None) {
      if (!out.empty()) {
        out += '\n';
      }
      out += header_text(task.path, task.head == Head::ArrayEntry);
    }
    const Table& t = *task.table;
    check_depth(task.depth);
    for (std::size_t i = 0; i < t.size(); ++i) {
      const Value& v = t.value_at(i);
      if (v.as_table() != nullptr || is_table_array(v)) {
        continue;
      }
      out += key_text(t.keys().at(i));
      out += " = ";
      emit_inline(out, value_step(v, task.depth + 1), Mode::Toml);
      out += '\n';
    }
    std::vector<TableTask> children;
    for (std::size_t i = 0; i < t.size(); ++i) {
      const Value& v = t.value_at(i);
      std::vector<std::string> path = task.path;
      path.push_back(t.keys().at(i));
      if (const Table* sub = v.as_table()) {
        children.push_back(TableTask{.table = sub, .path = path, .depth = task.depth + 1, .head = Head::Table});
      } else if (is_table_array(v)) {
        for (const Value& element : *v.as_array()) {
          if (const Table* entry = element.as_table()) {
            children.push_back(
                TableTask{.table = entry, .path = path, .depth = task.depth + 1, .head = Head::ArrayEntry});
          }
        }
      }
    }
    for (auto& child : std::views::reverse(children)) {
      stack.push_back(std::move(child));
    }
  }
}

}  // namespace

Table parse(std::string_view text, const ParseOptions& options) {
  ParseOptions capped = options;
  // The root table is one value level, so parser depth (table/array keys) may reach kMaxNesting - 1.
  capped.max_depth = std::min(capped.max_depth, kMaxNesting - 1);
  return Parser(text, capped).run();
}

std::string write(const Table& table) {
  std::string out;
  write_tables(out, table);
  return out;
}

std::string to_tagged_json(const Table& table) {
  std::string out;
  emit_inline(out, table_step(table, 0), Mode::Json);
  return out;
}

}  // namespace trysac::toml_parser
