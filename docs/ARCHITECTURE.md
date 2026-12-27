# Architecture

`toml-parser` is a single C++20 library with no dependencies beyond the standard library.

## Components

- `include/trysac/toml_parser/toml.hpp`: public API (`Table`, `Value`, the local date and time types, `ParseOptions`, `ParseError`, `WriteError`, `parse`, `write`, `to_tagged_json`).
- `src/toml.cpp`: the implementation.
  - A validation pass rejects invalid UTF-8, control characters and bare carriage returns, reporting the position of each error.
  - The parser reads key/value pairs and headers into an internal node tree. Each table node records whether it was created by a header, by dotted keys, or is a closed inline table. These flags implement the TOML 1.0 redefinition rules.
  - Values are parsed with an explicit stack of open arrays and inline tables, and the node tree is converted to the public `Table` with an explicit post-order stack.
  - The writer emits plain values first, then `[table]` and `[[array]]` sections. The tagged JSON emitter follows the toml-test format. Both use explicit stacks.

## Limits

- `ParseOptions::max_input_bytes` (default 16 MiB) bounds the input. `ParseOptions::max_depth` (default 128) bounds nesting, so deep input is an error and not a stack overflow. The parser caps `max_depth` at 511.
- `Value` and `Table` refuse nesting deeper than 512 levels with `std::length_error`.
- The writer and the JSON emitter refuse nesting deeper than 512 with `WriteError`.
- Error messages quote at most 60 characters of a key.

## Decisions

- Table equality ignores key order, because the writer groups plain values before sub-tables. Order is kept in parse results and within each group of the writer output.
- Columns count code points; lines count `\n`.
- Paths in `at_path` are split on dots and go through tables only.
