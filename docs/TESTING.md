# Testing

## Running

```sh
cmake -P scripts/check.cmake -- tests   # Catch2 tests under llvm-cov
cmake -P scripts/check.cmake            # every gate, as CI and the factory run it
```

## Policy

- Line coverage of the library (`include/` and `src/`, measured by llvm-cov) must stay at or above 80 %; the gate fails below it.
- Tests exercise the public API and assert returned values, thrown exceptions (`CHECK_THROWS_MATCHES`) and their messages.
- Property tests use a SplitMix64 generator with fixed seeds, so every run checks the same inputs.
- Each bug fix starts with a failing test that reproduces it.
- Tests are deterministic: no network, no wall clock, no dependence on test order.

## Tests that exist

- `tests/properties_test.cpp`: test `round_trip` writes 1,000 random tables generated from seeds 424242 onward, parses each text, and checks that the result equals the table and that writing it again gives the same text. Test `parse never crashes on mutated input` applies 1 to 3 random byte edits to a fixed document 500 times and requires each attempt to either parse or throw `ParseError`.
- `tests/toml_conformance_test.cpp`: tests tagged `[conformance]`. They read the toml-test v2.2.0 suite for TOML 1.0.0: each valid case must match its expected JSON, and each invalid case must be refused. They skip with a message when the suite folder is missing.
- `tests/toml_test.cpp`: unit tests of the public API.

## Tiers

- Local tier (every gate run, coverage measured here): unit and property tests, plus the small hand-written conformance cases.
- CI tier: the `[conformance]` tests that need the external suite. The local run filters the tag out (`~[conformance]`) unless `FABRICA_CI=1`; the lint gate always compiles them. The CI `conformance` job sets `FABRICA_CI=1` and runs the full suite. The suite is installed by the optional `ci/conformance-setup.sh` (bash, CI only), which verifies the download against a pinned SHA-256.

## Layout

Tests live in `tests/`, one `*_test.cpp` file per area, all linked into one Catch2 executable. Fixtures and golden files go in `tests/fixtures/` (never compiled); tests open them relative to the repository root, the working directory of the test run.
