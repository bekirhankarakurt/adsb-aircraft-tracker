# Changelog

All notable changes to this project are documented in this file.
The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added
- Surface position decoding (type codes 5-8): movement, ground track, on-ground state and surface CPR.
- DF18 extended squitters: CF 0/1 ADS-B, CF 2/3 fine TIS-B, CF 6 ADS-R, with ICAO and non-ICAO addresses kept separate.
- `on_ground`, `source` and `non_icao` in JSON, plus matching table and HTML map fields.
- `adsb-sim --surface`.
- Gillham (Gray-coded) 100 ft altitude decoding.
- DF4 altitude, DF5 identity (squawk) and DF11 all-call decoding from IQ and 56-bit hex input,
  accepted only for aircraft confirmed by a frame with plain parity in the last 60 s.
- `squawk` in the JSON snapshot, the HTML list and, once known, the table.
- Binary Beast input (`-f beast`, `*.beast`) from files and pipes, and `adsb-sim --format beast`.
- `adsb-sim --surveillance` and `samples/surveillance.hex`.

### Changed
- Hex lines whose length does not match their downlink format are rejected.

### Fixed
- `--live` refreshes the table and the JSON/HTML files while reading hex input, not only at the end.

## [1.0.0] - 2026-11-04

### Added
- Streaming 2 Msps PPM demodulator for 8-bit RTL-SDR IQ (files and stdin pipes).
- CRC-24 verification with single-bit error correction.
- DF17 decoding: identification, airborne position, ground speed and airspeed, vertical rate.
- CPR global (even/odd) and local (reference position) position decoding.
- Aircraft tracker with terminal table, JSON snapshot and self-contained HTML map output.
- Hex input in `*HEX;`, `@TIMESTAMPHEX;` and bare formats.
- `adsb-sim` scenario generator and bundled sample captures for hardware-free use.
- Unit, end-to-end CLI tests and CI on GCC, Clang and ASan/UBSan.
- Static analysis (cppcheck, clang-tidy), CodeQL, coverage report and Doxygen API docs.

[Unreleased]: https://github.com/bekirhankarakurt/adsb-aircraft-tracker/compare/v1.0.0...HEAD
[1.0.0]: https://github.com/bekirhankarakurt/adsb-aircraft-tracker/releases/tag/v1.0.0
