# Project record

## Objective

TOML 1.0 parser and writer in C++20 with exact error positions, typed access and round trips that keep the order of keys.

## Scope

- In scope: the TOML 1.0 types (strings in four forms, integers in decimal, hexadecimal, octal and binary with `_`, floats with `inf` and `nan`, booleans, the four date and time types, arrays and tables); parse errors with line and column; the writer; the tagged JSON output of toml-test; the public API documented in [README.md](../README.md).
- Out of scope: keeping comments, TOML 1.1, mapping to structs, and anything that needs dependencies or I/O without an accepted ADR.

## Timeline

| Date | Event                                                 |
| ---- | ----------------------------------------------------- |
| 2026 | Repository created from the factory utility template. |

## Effort metrics

Measured values only; a value that has not been measured stays "pending measurement".

| Metric                  | Value               |
| ----------------------- | ------------------- |
| Tokens (input / output) | 1101873 / 141467    |
| Hours (human)           | pending measurement |
| Cost (USD)              | 3.0716              |
