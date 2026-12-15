# Changelog
All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

# Preamble

It has been updated until the 5.5 SDK release. Please refer to the changelog at root of the linphone-sdk project for changes from the 5.6 SDK release onwards.

## [5.5.7] - 2026-06-23

### Security
- A heap buffer overflow in bZRTP during the reassembly of fragmented ZRTP packets could have led to a
  crash or potentially remote code execution.
  See [GHSA-7gjm-4676-rhrj](https://github.com/BelledonneCommunications/linphone-sdk/security/advisories/GHSA-7gjm-4676-rhrj)

## [5.4.123] - 2026-06-23

### Security
- A heap buffer overflow in bZRTP during the reassembly of fragmented ZRTP packets could have led to a
  crash or potentially remote code execution.
  See [GHSA-7gjm-4676-rhrj](https://github.com/BelledonneCommunications/linphone-sdk/security/advisories/GHSA-7gjm-4676-rhrj)

## [5.3.115] - 2026-06-23

### Security
- A heap buffer overflow in bZRTP during the reassembly of fragmented ZRTP packets could have led to a
  crash or potentially remote code execution.
  See [GHSA-7gjm-4676-rhrj](https://github.com/BelledonneCommunications/linphone-sdk/security/advisories/GHSA-7gjm-4676-rhrj)

## [5.2.0] - 2022-11-03
### Added
- Support for GoClear/ClearACK messages
- KEM version and support for Hybrid PostQuantum key agreement algorithms
### Changed
- Version number now follows linphone-sdk's versionning


## [1.0.0] - 2015-03-15
### Added
- Initial release.

### Changed

### Removed



