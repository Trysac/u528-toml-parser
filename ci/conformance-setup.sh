#!/usr/bin/env bash
# Downloads the public toml-test v2.2.0 suite (toml-lang/toml-test) for the conformance tier.
# The archive is verified against a pinned SHA-256 before it is unpacked. The suite is unpacked to
# build/conformance/toml-test, which the conformance test reads relative to the repository root.
set -euo pipefail

commit="ce08da1ddb075d1c7596d663c7fcba9a2ae02c5c"
sha256="0c911f284b19e80300e8905fd4bbb332729a41120b2da79ff206bf5c47809240"
url="https://codeload.github.com/toml-lang/toml-test/tar.gz/${commit}"
repo="$(cd "$(dirname "$0")/.." && pwd)"
dest="${repo}/build/conformance/toml-test"
archive="${repo}/build/conformance/toml-test.tar.gz"

rm -rf "${dest}"
mkdir -p "$(dirname "${archive}")"
curl --fail --silent --show-error --location "${url}" --output "${archive}"

if ! echo "${sha256}  ${archive}" | sha256sum --check --status; then
  echo "toml-test archive checksum mismatch" >&2
  rm -f "${archive}"
  exit 1
fi

mkdir -p "${dest}"
tar -xzf "${archive}" -C "${dest}" --strip-components=1
rm -f "${archive}"

if [ ! -f "${dest}/tests/files-toml-1.0.0" ]; then
  echo "files-toml-1.0.0 not found in the unpacked suite" >&2
  exit 1
fi

echo "toml-test suite unpacked to ${dest}"
