/// @file
/// @brief TOML 1.0 parser and writer.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

/// @brief The public API of this library.
namespace trysac::toml_parser {

/// @brief Raised for invalid TOML; carries the 1-based position of the problem (columns count code points).
class ParseError : public std::invalid_argument {
 public:
  /// @brief Creates the error.
  /// @param message What is wrong (never more than a truncated excerpt of the input).
  /// @param line 1-based line.
  /// @param column 1-based column.
  ParseError(const std::string& message, std::size_t line, std::size_t column);
  /// @brief The 1-based line of the problem.
  /// @return The line.
  [[nodiscard]] std::size_t line() const noexcept;
  /// @brief The 1-based column (in code points) of the problem.
  /// @return The column.
  [[nodiscard]] std::size_t column() const noexcept;
  /// @brief The stable machine-readable code.
  /// @return `toml.parse_error`.
  [[nodiscard]] static std::string_view code() noexcept;

 private:
  std::size_t line_;    ///< Line of the problem.
  std::size_t column_;  ///< Column of the problem.
};

/// @brief Raised when a table cannot be written (a missing value or nesting that is too deep).
class WriteError : public std::invalid_argument {
 public:
  /// @brief Creates the error.
  /// @param message The reason.
  explicit WriteError(const std::string& message);
  /// @brief The stable machine-readable code.
  /// @return `toml.write_error`.
  [[nodiscard]] static std::string_view code() noexcept;
};

/// @brief Limits applied by `parse`.
struct ParseOptions {
  std::size_t max_depth = 128;  ///< Maximum nesting of tables and arrays (root table excluded), capped at 511.
  std::size_t max_input_bytes = std::size_t{16} * 1024 * 1024;  ///< Maximum size of the input in bytes.
};

/// @brief A calendar date without time zone.
struct LocalDate {
  int year = 0;   ///< Year.
  int month = 1;  ///< Month, 1 to 12.
  int day = 1;    ///< Day of the month.
  /// @brief Member-wise equality.
  /// @param other The other date.
  /// @return True when equal.
  bool operator==(const LocalDate& other) const = default;
};

/// @brief A time of day without date or zone.
struct LocalTime {
  int hour = 0;                  ///< Hour, 0 to 23.
  int minute = 0;                ///< Minute, 0 to 59.
  int second = 0;                ///< Second, 0 to 60.
  std::uint32_t nanosecond = 0;  ///< Fraction of a second in nanoseconds.
  /// @brief Member-wise equality.
  /// @param other The other time.
  /// @return True when equal.
  bool operator==(const LocalTime& other) const = default;
};

/// @brief A date and time without zone.
struct LocalDateTime {
  LocalDate date;  ///< The date.
  LocalTime time;  ///< The time.
  /// @brief Member-wise equality.
  /// @param other The other value.
  /// @return True when equal.
  bool operator==(const LocalDateTime& other) const = default;
};

/// @brief A date and time with an offset from UTC.
struct OffsetDateTime {
  LocalDateTime local;     ///< The local date and time.
  int offset_minutes = 0;  ///< Offset from UTC in minutes.
  /// @brief Member-wise equality.
  /// @param other The other value.
  /// @return True when equal.
  bool operator==(const OffsetDateTime& other) const = default;
};

class Value;

/// @brief A TOML array.
using Array = std::vector<Value>;

/// @brief An insertion-ordered TOML table. Equality ignores the order of keys.
class Table {
 public:
  /// @brief Creates an empty table.
  Table() = default;
  /// @brief Number of entries.
  /// @return The count.
  [[nodiscard]] std::size_t size() const noexcept;
  /// @brief Whether the table has no entries.
  /// @return True when empty.
  [[nodiscard]] bool empty() const noexcept;
  /// @brief Whether a key exists.
  /// @param key The key.
  /// @return True when present.
  [[nodiscard]] bool contains(std::string_view key) const;
  /// @brief Finds a value.
  /// @param key The key.
  /// @return The value or nullptr.
  [[nodiscard]] const Value* find(std::string_view key) const;
  /// @brief Finds a value for modification.
  /// @param key The key.
  /// @return The value or nullptr.
  [[nodiscard]] Value* find(std::string_view key);
  /// @brief Looks up a dotted path such as `server.port` (keys containing dots are not reachable).
  /// @param path Keys separated by dots, through tables only.
  /// @return The value, or a missing value (`is_missing()`) when the path does not exist.
  [[nodiscard]] const Value& at_path(std::string_view path) const;
  /// @brief Adds a key or replaces its value (keeping the original position).
  /// @param key The key.
  /// @param value The value.
  void set(std::string key, Value value);
  /// @brief The keys in insertion order.
  /// @return The keys.
  [[nodiscard]] const std::vector<std::string>& keys() const noexcept;
  /// @brief The value at a position in insertion order.
  /// @param index Position.
  /// @return The value.
  /// @throws std::out_of_range when the index is too large.
  [[nodiscard]] const Value& value_at(std::size_t index) const;
  /// @brief Deep equality, ignoring the order of keys.
  /// @param other The other table.
  /// @return True when equal.
  [[nodiscard]] bool operator==(const Table& other) const;

 private:
  friend class Value;
  std::vector<std::string> keys_;                       ///< Keys in order.
  std::vector<Value> values_;                           ///< Values, parallel to keys.
  std::unordered_map<std::string, std::size_t> index_;  ///< Key to position.
  std::size_t depth_ = 1;  ///< Upper bound on container levels below and including this table.
};

/// @brief Any TOML value. The default value is "missing" and is what `Table::at_path` returns for absent paths.
///
/// Nesting is limited to 512 container levels: constructing or setting a deeper value throws std::length_error.
class Value {
 public:
  /// @brief The alternatives a value can hold.
  using Variant = std::variant<std::monostate, std::string, std::int64_t, double, bool, LocalDate, LocalTime,
                               LocalDateTime, OffsetDateTime, Array, Table>;
  /// @brief Creates a missing value.
  Value() = default;
  /// @brief Deep copy. Iterative: safe for any nesting depth.
  /// @param other The value to copy.
  Value(const Value& other);
  /// @brief Moves the value; never copies or recurses.
  /// @param other The value to move from.
  Value(Value&& other) noexcept = default;
  /// @brief Deep copy assignment. Iterative: safe for any nesting depth.
  /// @param other The value to copy.
  /// @return This value.
  Value& operator=(const Value& other);
  /// @brief Move assignment.
  /// @param other The value to move from.
  /// @return This value.
  Value& operator=(Value&& other) noexcept = default;
  /// @brief Destroys the value. Not recursive: nesting is capped at 512 levels.
  ~Value() = default;
  /// @brief Creates a string value.
  /// @param v The text.
  explicit Value(std::string v);
  /// @brief Creates a string value.
  /// @param v The text.
  explicit Value(const char* v);
  /// @brief Creates an integer value.
  /// @param v The number.
  explicit Value(std::int64_t v);
  /// @brief Creates an integer value.
  /// @param v The number.
  explicit Value(int v);
  /// @brief Creates a float value.
  /// @param v The number.
  explicit Value(double v);
  /// @brief Creates a boolean value.
  /// @param v The flag.
  explicit Value(bool v);
  /// @brief Creates a local date value.
  /// @param v The date.
  explicit Value(LocalDate v);
  /// @brief Creates a local time value.
  /// @param v The time.
  explicit Value(LocalTime v);
  /// @brief Creates a local date-time value.
  /// @param v The date-time.
  explicit Value(LocalDateTime v);
  /// @brief Creates an offset date-time value.
  /// @param v The date-time.
  explicit Value(OffsetDateTime v);
  /// @brief Creates an array value.
  /// @param v The array.
  explicit Value(Array v);
  /// @brief Creates a table value.
  /// @param v The table.
  explicit Value(Table v);

  /// @brief Whether this is the missing value.
  /// @return True when missing.
  [[nodiscard]] bool is_missing() const noexcept { return std::holds_alternative<std::monostate>(data_); }
  /// @brief The string, when this is one.
  /// @return The text or nullopt.
  [[nodiscard]] std::optional<std::string> as_string() const { return copy_of<std::string>(); }
  /// @brief The integer, when this is one.
  /// @return The number or nullopt.
  [[nodiscard]] std::optional<std::int64_t> as_int() const { return copy_of<std::int64_t>(); }
  /// @brief The float, when this is one.
  /// @return The number or nullopt.
  [[nodiscard]] std::optional<double> as_float() const { return copy_of<double>(); }
  /// @brief The boolean, when this is one.
  /// @return The flag or nullopt.
  [[nodiscard]] std::optional<bool> as_bool() const { return copy_of<bool>(); }
  /// @brief The local date, when this is one.
  /// @return The date or nullopt.
  [[nodiscard]] std::optional<LocalDate> as_local_date() const { return copy_of<LocalDate>(); }
  /// @brief The local time, when this is one.
  /// @return The time or nullopt.
  [[nodiscard]] std::optional<LocalTime> as_local_time() const { return copy_of<LocalTime>(); }
  /// @brief The local date-time, when this is one.
  /// @return The date-time or nullopt.
  [[nodiscard]] std::optional<LocalDateTime> as_local_datetime() const { return copy_of<LocalDateTime>(); }
  /// @brief The offset date-time, when this is one.
  /// @return The date-time or nullopt.
  [[nodiscard]] std::optional<OffsetDateTime> as_offset_datetime() const { return copy_of<OffsetDateTime>(); }
  /// @brief The array, when this is one.
  /// @return A pointer into this value or nullptr.
  [[nodiscard]] const Array* as_array() const noexcept { return std::get_if<Array>(&data_); }
  /// @brief The table, when this is one.
  /// @return A pointer into this value or nullptr.
  [[nodiscard]] const Table* as_table() const noexcept { return std::get_if<Table>(&data_); }
  /// @brief The underlying variant.
  /// @return The variant.
  [[nodiscard]] const Variant& variant() const noexcept { return data_; }
  /// @brief Deep equality; NaN equals NaN and -0.0 differs from 0.0.
  /// @param other The other value.
  /// @return True when equal.
  [[nodiscard]] bool operator==(const Value& other) const;

 private:
  friend class Table;
  /// @brief Builds a deep copy of src into dst without recursion.
  static void copy_tree(Value& dst, const Value& src);
  /// @brief Deep equality without recursion.
  static bool equal_tree(const Value& a, const Value& b);
  /// @brief Copies the held alternative when it has type T.
  template <class T>
  [[nodiscard]] std::optional<T> copy_of() const {
    if (const T* p = std::get_if<T>(&data_)) {
      return *p;
    }
    return std::nullopt;
  }

  Variant data_;           ///< The held alternative.
  std::size_t depth_ = 0;  ///< Container levels: 0 for scalars, 1 + deepest child for containers.
};

/// @brief Parses a TOML 1.0 document.
/// @param text The document (UTF-8).
/// @param options Size and depth limits.
/// @return The root table.
/// @throws ParseError on any violation of the standard or of the limits.
[[nodiscard]] Table parse(std::string_view text, const ParseOptions& options = {});

/// @brief Serializes a table to TOML text that `parse` reads back as an equal table.
/// @param table The table.
/// @return The text; keys keep their order within plain values and within tables, and are quoted only when needed.
/// @throws WriteError for missing values or nesting deeper than 512 levels.
[[nodiscard]] std::string write(const Table& table);

/// @brief Serializes a table in the tagged JSON format of toml-test.
/// @param table The table.
/// @return Compact JSON such as `{"a":{"type":"integer","value":"1"}}`.
/// @throws WriteError for missing values or nesting deeper than 512 levels.
[[nodiscard]] std::string to_tagged_json(const Table& table);

}  // namespace trysac::toml_parser

/// @brief Short alias of the library namespace.
namespace toml = trysac::toml_parser;
