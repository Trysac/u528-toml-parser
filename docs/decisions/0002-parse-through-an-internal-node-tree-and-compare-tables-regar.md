# Parse through an internal node tree and compare tables regardless of key order

Status: accepted (generated, pending human review)

## Context

TOML 1.0 forbids reopening tables made by dotted keys or inline tables, and errors must name exact positions and first definitions. The public Table keeps insertion order, but a writer that must emit valid TOML has to put plain values before sub-tables.

## Decision

The parser builds a private node tree that records how every table was created (header, dotted keys, inline) and the line of every definition, then converts it into the public immutable-style Table. Table equality ignores key order so that parse(write(t)) == t holds, while parse results and the writer keep key order within plain values and within tables.

## Consequences

Redefinition rules are enforced in one place with precise messages, and the public types stay free of parser state. The cost is a second tree during parsing and the fact that the writer may reorder plain values relative to sub-tables.
