# toml-parser

TOML 1.0 parser and writer in C++20 with exact error positions, typed access and round trips that keep the order of keys.

Configuration errors such as a repeated key should name the line, and many small parsers accept files that the standard forbids. This library follows the TOML 1.0.0 rules for redefinition (inline tables and dotted-key tables are closed) and reports the line and column of every error.

## Install

The package is not published. Use it from the repository with CMake:

```cmake
add_subdirectory(u528-toml-parser)
target_link_libraries(my_app PRIVATE trysac::toml_parser)
```

It needs a C++20 compiler and has no runtime dependencies.

## Usage

```cpp
#include <iostream>
#include "trysac/toml_parser/toml.hpp"

int main() {
  const auto table = toml::parse("[server]\nport = 8080");
  std::cout << table.at_path("server.port").as_int().value() << '\n';
  std::cout << toml::write(table);
}
```

## Public API

Namespace `trysac::toml_parser`, alias `toml`.

- `parse(text, options)` returns a `Table`. Keys keep their order.
- `write(table)` returns TOML text. Plain values are written first, then sub-tables; keys keep their order inside each group and are quoted only when needed. `parse(write(t)) == t`.
- `to_tagged_json(table)` returns the tagged JSON format of toml-test, for example `{"a":{"type":"integer","value":"1"}}`.
- `Table::at_path("a.b")` returns a `Value`. Paths are split on dots and go through tables only; an absent path gives a missing value. `as_int()` and the other typed accessors return `std::optional`.
- Table equality ignores key order.
- `ParseError` (derived from `std::invalid_argument`): `line()`, `column()` (counted in code points), `code()` returning `toml.parse_error`. Raised for invalid UTF-8, control characters, bare carriage returns, invalid escapes, duplicate keys, redefinitions of inline or dotted-key tables, malformed values, integers outside 64 bits, and input or nesting beyond the limits below.
- `WriteError` (derived from `std::invalid_argument`): `code()` returning `toml.write_error`. Raised when a value is nested deeper than 512 levels or a missing value is written.
- `ParseOptions`: `max_depth` (default 128) bounds nesting of arrays, inline tables, table headers and dotted keys; `max_input_bytes` (default 16 MiB) bounds the input size. Both are checked before any value is built.
- Comments are not kept by the parser or the writer.

## Conformance

The toml-test suite (v2.2.0) is run only by tests tagged `[conformance]` in CI, from an archive pinned by SHA-256 (`ci/conformance-setup.sh`). It was not run for this version; no conformance result is claimed. A few hand-written cases always run with the unit tests.

## How to verify

```sh
cmake -P scripts/configure.cmake
cmake -P scripts/check.cmake
```

CI additionally runs `bash ci/conformance-setup.sh` and the tests with `FABRICA_CI=1`.

Security notes are in [docs/SECURITY.md](docs/SECURITY.md).

## License

MIT.
