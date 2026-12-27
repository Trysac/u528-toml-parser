# Security notes

## Threat model

`toml-parser` is a pure library without I/O: it parses and writes strings that the caller supplies.

### Defended

- **Hostile input size and nesting**: `ParseOptions::max_input_bytes` (16 MiB) and `ParseOptions::max_depth` (128) reject oversized or deeply nested input with `ParseError`. Values and writers refuse nesting beyond 512 levels, and all tree walks use explicit stacks, so nesting does not overflow the call stack.
- **Malformed text**: invalid UTF-8, control characters, bare carriage returns, invalid escapes, and escapes that are not Unicode scalar values are rejected with the line and column of the error.
- **Table redefinition**: inline tables and dotted-key tables are closed as the TOML 1.0 rules require, so a later definition cannot extend them.
- **Error messages**: keys in messages are cut to 60 characters.
- **Supply chain**: a compromised dependency, vcpkg port or CI action. Mitigation: standard library only, every vcpkg port pinned by `vcpkg.json`'s `builtin-baseline` and each direct dependency by an exact override, OSV advisories over the upstream release of every installed port and OSV-Scanner over the repository in the gates, Dependabot weekly updates, actions pinned by commit SHA, minimal workflow permissions.
- **Leaked secrets**: tokens committed by mistake. Mitigation: `gitleaks` runs in the local gates and in CI; `.env` files are git-ignored.
- **Memory and injection bugs**: buffer overflows, format strings, command injection. Mitigation: clang-tidy (bugprone, cert, clang-analyzer and cppcoreguidelines checks) and the compiler with warnings as errors, and the factory's Semgrep rules (`.semgrep/factory-rules.yml`, `nosemgrep` ignored): no `system`/`popen`, no unbounded `strcpy`/`sprintf`, no non-literal format strings.

### Not defended

- Resource use inside the limits is not bounded beyond the two limits: an input of 16 MiB with many keys or many values still allocates memory proportional to its content. There is no time limit.
- The library does not validate the meaning of values (for example, that a path or port makes sense to the application).
- The library does not read files and does not sandbox parsing; the caller is responsible for the trust of the text it passes in.
- Writing does not escape text for any consumer other than TOML and the toml-test JSON format.

## Publishing

Releases are git tags. Publishing to a vcpkg registry or ConanCenter needs a maintainer account and a reviewed port, which are never stored in the repository.

To report a vulnerability, see [SECURITY.md](../SECURITY.md).
