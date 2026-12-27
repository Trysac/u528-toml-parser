# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project
adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added

- Added a TOML 1.0 parser and writer (`toml::parse`, `toml::write`, `to_tagged_json`) with exact error positions, depth and size limits, typed access and a toml-test conformance tier.
- Initial project structure from the factory utility template.
