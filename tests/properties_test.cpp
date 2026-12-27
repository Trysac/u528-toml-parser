#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "trysac/toml_parser/toml.hpp"

namespace tp = trysac::toml_parser;

namespace {

// SplitMix64: a small deterministic generator, identical on every platform.
class Rng {
 public:
  explicit Rng(std::uint64_t seed) : state_(seed) {}
  std::uint64_t next() {
    state_ += 0x9E3779B97F4A7C15ULL;
    std::uint64_t z = state_;
    z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31U);
  }
  std::size_t below(std::size_t n) { return static_cast<std::size_t>(next() % n); }
  int small(std::size_t n) { return static_cast<int>(below(n)); }

 private:
  std::uint64_t state_;
};

const std::vector<std::string>& key_pool() {
  static const std::vector<std::string> pool{
      "a", "b", "c-d", "with space", "dot.ted", "", "q\"uote", "\xC3\xA9", "1", "back\\slash",
  };
  return pool;
}

const std::vector<std::string>& fragment_pool() {
  static const std::vector<std::string> pool{
      "",     "hello", " sp ",     "q\"uote",          "back\\slash", "tab\t",
      "nl\n", "\x01",  "\xC3\xA9", "\xF0\x9F\x98\x80", "\x7f",        "'single'",
  };
  return pool;
}

tp::LocalDate random_date(Rng& r) {
  return tp::LocalDate{
      .year = 1 + r.small(9999),
      .month = 1 + r.small(12),
      .day = 1 + r.small(28),
  };
}

tp::LocalTime random_time(Rng& r) {
  return tp::LocalTime{
      .hour = r.small(24),
      .minute = r.small(60),
      .second = r.small(60),
      .nanosecond = static_cast<std::uint32_t>(r.below(1000000000)),
  };
}

tp::Value random_scalar(Rng& r) {
  switch (r.below(8)) {
    case 0: {
      std::string s;
      const std::size_t n = r.below(4);
      for (std::size_t i = 0; i < n; ++i) {
        s += fragment_pool().at(r.below(fragment_pool().size()));
      }
      return tp::Value(std::move(s));
    }
    case 1:
      return tp::Value(static_cast<std::int64_t>(r.next()));
    case 2: {
      switch (r.below(7)) {
        case 0:
          return tp::Value(std::numeric_limits<double>::infinity());
        case 1:
          return tp::Value(-std::numeric_limits<double>::infinity());
        case 2:
          return tp::Value(std::numeric_limits<double>::quiet_NaN());
        case 3:
          return tp::Value(-0.0);
        case 4:
          return tp::Value(1e300);
        case 5:
          return tp::Value(0.1);
        default:
          return tp::Value(static_cast<double>(static_cast<std::int64_t>(r.below(2000001)) - 1000000) / 8.0);
      }
    }
    case 3:
      return tp::Value(r.below(2) == 0);
    case 4:
      return tp::Value(random_date(r));
    case 5:
      return tp::Value(random_time(r));
    case 6:
      return tp::Value(tp::LocalDateTime{
          .date = random_date(r),
          .time = random_time(r),
      });
    default:
      return tp::Value(tp::OffsetDateTime{
          .local =
              tp::LocalDateTime{
                  .date = random_date(r),
                  .time = random_time(r),
              },
          .offset_minutes = (r.small(48) - 24) * 30,
      });
  }
}

// A container under construction. Random trees are built with an explicit stack instead of
// recursion, so generation cost and stack use do not depend on the tree shape.
struct Frame {
  enum class Mode : std::uint8_t { kTable, kArray, kArrayOfTables };
  Mode mode = Mode::kTable;
  int child_depth = 0;        // depth passed to each child value
  std::size_t remaining = 0;  // children still to create
  std::string key;            // key for the child being built (tables only)
  tp::Table table;
  tp::Array array;
};

Frame open_frame(Frame::Mode mode, int child_depth, std::size_t count) {
  Frame f;
  f.mode = mode;
  f.child_depth = child_depth;
  f.remaining = count;
  return f;
}

void attach(Frame& parent, tp::Value child) {
  if (parent.mode == Frame::Mode::kTable) {
    parent.table.set(parent.key, std::move(child));
  } else {
    parent.array.emplace_back(std::move(child));
  }
}

tp::Table random_table(Rng& r, int root_depth) {
  std::vector<Frame> stack;
  stack.push_back(open_frame(Frame::Mode::kTable, root_depth, r.below(5)));
  while (true) {
    if (stack.back().remaining == 0) {
      Frame done = std::move(stack.back());
      stack.pop_back();
      if (stack.empty()) {
        return std::move(done.table);
      }
      if (done.mode == Frame::Mode::kTable) {
        attach(stack.back(), tp::Value(std::move(done.table)));
      } else {
        attach(stack.back(), tp::Value(std::move(done.array)));
      }
      continue;
    }
    Frame& top = stack.back();
    --top.remaining;
    if (top.mode == Frame::Mode::kArrayOfTables) {
      stack.push_back(open_frame(Frame::Mode::kTable, top.child_depth + 1, r.below(5)));
      continue;
    }
    if (top.mode == Frame::Mode::kTable) {
      top.key = key_pool().at(r.below(key_pool().size()));
    }
    const int d = top.child_depth;
    const std::size_t kind = d >= 3 ? 0 : r.below(10);
    if (kind < 6) {
      attach(top, random_scalar(r));
    } else if (kind == 6) {
      stack.push_back(open_frame(Frame::Mode::kArray, d + 1, r.below(4)));
    } else if (kind == 7) {
      stack.push_back(open_frame(Frame::Mode::kArrayOfTables, d + 1, 1 + r.below(3)));
    } else {
      stack.push_back(open_frame(Frame::Mode::kTable, d + 1, r.below(5)));
    }
  }
}

}  // namespace

TEST_CASE("round_trip", "[property]") {
  for (std::uint64_t seed = 0; seed < 1000; ++seed) {
    Rng rng(seed + 424242);
    const tp::Table table = random_table(rng, 0);
    const std::string text = tp::write(table);
    INFO("seed " << seed << "\n" << text);
    const tp::Table back = tp::parse(text);
    REQUIRE(back == table);
    REQUIRE(tp::write(back) == text);
  }
}

TEST_CASE("parse never crashes on mutated input", "[property]") {
  const std::string base = "a = [1, {b = \"x\"}]\n[t.u]\nk = 1979-05-27T07:32:00Z\n[[arr]]\nn = 0x1F\n";
  Rng rng(7);
  std::size_t accepted = 0;
  std::size_t rejected = 0;
  for (int i = 0; i < 500; ++i) {
    std::string s = base;
    const std::size_t edits = 1 + rng.below(3);
    for (std::size_t e = 0; e < edits; ++e) {
      s.at(rng.below(s.size())) = static_cast<char>(rng.below(256));
    }
    try {
      static_cast<void>(tp::parse(s));
      ++accepted;
    } catch (const tp::ParseError&) {
      ++rejected;  // Rejected input is expected; any other exception fails the test.
    }
  }
  CHECK(accepted + rejected == 500);
  CHECK(rejected > 0);
}
