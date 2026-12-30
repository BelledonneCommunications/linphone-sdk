# Changelog
All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

# Preamble

This changelog file keeps track of changes made to the linphone-sdk project.
Please refer to CHANGELOG.md files of subprojects (mainly: *liblinphone*, *mediastreamer2*, *ortp*) for the actual
changes made to these components until the 5.5 SDK release.
From the 5.6 SDK release, all changes are tracked in this changelog. Changelogs in each individual component will not be updated anymore.

## [Unreleased]

### Added
- Call recording: add opt-in `[sound]/recording_separate_channels` (default `0`) for local-left, remote-right WAV or stereo Opus in Matroska and SMFF for one-to-one calls. RTP negotiation is unchanged; incompatible recording destinations are rejected rather than overwritten.
- belle-sip: add SIP request interception hooks and proxy mode next-hop routing.
- Add stateful PRACK sending [RFC3262](https://www.rfc-editor.org/info/rfc3262)
- MainDb: An API to check tables and schemas in order to know if an upgrade is needed. Forbid to start the core if upgrade is not done.
- Swift package flavor built with the G729 codec, published to a separate repository for licensees.
- [sip]/call_accept_handles_replaces property so that is possible to disable the automatic termination of a replaces-pointed call upon accepting the INVITE.
- New methods linphone_core_add_dns_srv_entry(), linphone_core_add_dns_a_entry() and linphone_core_add_dns_aaaa_entry() to assign custom
  DNS entry overrides. These are intended for testing or workaround DNS server issues.
- Exponential retry backoff with jitter for REGISTER.
- New `linphone_conference_get_play_volume()`/`linphone_conference_get_record_volume()` to obtain volumes for local participant.
- Support of permanent activities in the presence. This enables the ability for the presence server to store
  activities permanently, even if the PUBLISH expires.
- `[chat]/conference_invite_new_devices`: Enable the conference server to send INVITE to new devices when they are registering.
- `linphone_core_create_subscribe_3()` to create an outgoing subscription from a `LinphoneAccount` instead of a `LinphoneProxyConfig`
- Handle multiple transports for TURN at the same time during ICE processing
- Implement TURN server address failover: try TURN allocations on all TURN servers returned by the DNS query, sorted by the Happy Eyeball algorithm.
- Add support for TURN IPv6 relayed address allocation
- `[net]/ice_rtcp_mux_assumption_enabled`: Add setting to omit RTCP ICE candidates when gathering ICE candidates, assuming rtcp-mux.

### Changed
- MagicSearch: improve UTF-8 contact matching and alphabetical sorting with locale-independent case folding, accent/diacritic normalization (Latin-1 Supplement, Latin Extended-A, ligatures, NFD combining marks), and Cyrillic support (including `Ё`/`ё` to `е`).
- Refactor ICE and STUN/TURN from C to C++
- iOS: network changes and the network type are now detected with Network.framework (nw_path_monitor) instead of the deprecated SCNetworkReachability API.
- Upgrade of Opus source code to version 1.5.2 to activate OSCE (deep PLC and LACE/noLACE).
- Update to MBedTls v3.6.7
- Updated Sqlite3 dependency to 3.54.0
- Updated decaf dependency to 1.0.5
- Updated SRTP library dependency to 2.8.1
- Improved refresher failover and channel retention on SRV targets with `reconnect_to_primary_asap`.
- Allow Baudot to be used in local conferences (each call keeps its baudot encoder and decoders)
- `linphone_chat_message_get_event_log()` now returns a non-const `LinphoneEventLog *` with an incremented reference count (`@tobefreed`). C callers must call `linphone_event_log_unref()` on the returned pointer when non-NULL.
- Use of `linphone_call_params_enable_sending_camera_stream()/linphone_call_params_sending_camera_stream_enabled()` instead of `linphone_call_params_enable_camera()/linphone_call_params_camera_enabled()`
- mediastreamer2: make `MSMediaStreamSessions` an opaque, reference-counted object shared between `MediaStream` and `MS2Stream`, removing `media_stream_reclaim_sessions()` and fixing a race-condition memory leak of auxiliary RTP sessions in RTP bundle mode.

### Fixed
- opus: download and extract the DNN model in the build directory instead of the source tree, with checked download status and bounded lock waits, so parallel or interrupted builds no longer corrupt the sources or block the cmake configure step indefinitely.
- mediastreamer2: fix Baudot/TTY detection without initial carrier preamble, support 1.5 stop bits, and synchronize character framing on start bits (improves iPhone Software TTY interoperability).
- Fix ICE getting stuck in progress if a re-INVITE is received during the connectivity checks.
- Fix use-after-free crash in `linphone_chat_message_get_event_log()` / `linphone_event_log_get_type()` when the `EventLog` was not kept alive in `MainDb`'s cache.
- Fix various TURN issues:
  * TURN request retransmissions now keep the same transaction ID as the initial request.
  * Handle the 438 Stale Nonce error from the TURN server.
  * Retry sending of TURN messages if the maximum number of retransmissions has been reached without response from the server.
    Also increase the time between each retransmission.
- Fixed refresher connection loss detection after a successful registration.
- Compensate ticker offset on MSRtpRecv, typically when merging calls to a local conference.
- Memory leak fixes.
- mediastreamer2: fix the video encoder being reconfigured every 2 seconds (with VP8: encoder restart and key frame) when the camera delivers fewer frames than the configured fps, and staying below that fps once the camera recovers; bitrate updates no longer undo the adjustment and device rotations no longer lower the target fps.
- Fix bug where authentication failed when receiving a call that has put the contact address in the "To" header, rather than the expected identity address. 
- SUBSCRIBE challenged with 401/407 while the OAuth2 bearer access token was expired: the subscription was not retried after the token refresh. The access token is now refreshed with the refresh token and the SUBSCRIBE is sent again with the new token.
- Android: the Bluetooth SCO stop requested by the AAudio sound card (or Oboe on AAudio) is deferred by 500 ms

### Removed
- `linphone_core_create_subscribe_2()`, replaced by `linphone_core_create_subscribe_3()`.


## [5.5.0] 2026-05-25

### Added
- [RNNoise](https://github.com/xiph/rnnoise) dependency for noise suppression feature.
- GCC 15 support
- New Swift wrapper test suite.
- [HIDAPI](https://github.com/libusb/hidapi) dependency for Jabra headsets support.

### Changes
- MAJOR CHANGE: most git submodules have been removed and incororated within the linphone-sdk git project.
  Only external dependencies remain as git submodule within the linphone-sdk project.
  The switch to release/5.5 branch requires manual removal of former submodules, because git is not able
  to this task automatically. For that reason, doing a fresh git clone of the linphone-sdk is the recommended solution.
- Upgrade of WebRTC source code (used for Acoustic Echo Cancellation and Voice Activity Dection)

### Removed
- Dependency to WebRTC's repository, replaced by a copy of need source code files for AEC3.
- WebRTC AECM for (Acoustic Echo Canceller for Mobile) is removed, superseed by AEC3
- ISAC and iLBC audio codecs.

### Fixed
- Decoding errors with msopenh264 plugin.

## [5.4.92] 2026-02-20

### Changed
- Ephemeral API: one-time activation/deactivation from new functions:
 * linphone_chat_params_activate_ephemeral()/linphone_chat_params_deactivate_ephemeral()
 * linphone_chat_room_activate_ephemeral()/linphone_chat_room_deactivate_ephemeral()


## [5.4.0] 2025-03-11

### Added
- Swift Package for MacOS and iOS.

### Changed
- Mac/iOS:
  * Ready for Xcode 16
  * Update macOS deployment target version to 10.15 and iOS deployment target version to iOS13
  * Removed deprecated bitcode compilation for iOS and Mac targets.
- Windows: requires Visual Studio 2022.
- Android: requires NDK 27.
- MbedTLS upgraded to 3.6.
- Swap values between LINPHONE_VIDEO_DISPLAY_NONE and LINPHONE_VIDEO_DISPLAY_AUTO to match with NULL value.
- LINPHONE_VIDEO_DISPLAY_AUTO is defined as default for native ids.

### Removed
- Cocoapods (no longer supported)


## [5.3.0] 2023-12-18

### Added
- dav1d and libaom dependencies for AV-1 codec

### Changed
- Improved CMake build scripts, so that they are faster and integrate smoothly with IDEs.
- Update ZLib to 1.2.13
- Enum relocations dictionnary is now automatically computed, causing an API change in C++, Swift & Java wrappers!
- Update macOS deployment target version to 10.14 and iOS deployment target version to iOS12
- Android 14 ready
- Update to mbdetls 3.3
- TLS Client certificate request authentication callback removed (due to mbedtls update).
  Application using TLS client certificate must provide it before any TLS connexion needing it.

# Removed
- Jazzy dependency (used to generate Swift documentation), replaced by docc (xcodebuild docbuild)


## [5.2.0] - 2022-11-14

### Added
- Upgrade of zxing-cpp library in order to support QR-code generation.
- OpenH264 compilation for UWP.
- Support for ARM64 GNU/Linux, XCode 14, Android NDK r25.
- New dependencies: Libyuv (image scaling/conversion) and liboqs (quantum-safe cryptographic algorithms).

### Changed
- Updated firebase messaging dependency for Android, now requires at least 23.0.6 (BoM 30.2.0)


## [5.1.0] 2022-02-14

### Added
- Support for Android NDK r23b
- Android device rotation is now handled by linphone's PlatformHelper, apps no longer need to do it.

### Changed
- Link Android build to OpenGLESv3 instead of OpenGLESv2


## [5.0.0] - 2021-07-08

### Added
- Native Windows 10 UWP platform support.
- OpenLDAP dependency - desktop platforms only.

## Changed
- Windows build now relying on MSYS2 (for parts not built with MSVC)


## [4.5.0] - 2021-03-29

### Added
- Windows Store compatibility

### Changed
- Android minimum compatibility has been increased to Android 6 (Android SDK 23).
- Most of changes are documented in liblinphone and mediastreamer2's CHANGELOG.md files.
- Python >= 3.6 is now required for build (was python 2.7 previously)

### Changed
- Update libvpx to 1.9.0

## [4.4.0] - 2020-06-16

### Added
- Windows Store compatibility

### Changed
- liblinphone is now placed into the *liblinphone* directory, naturally.
- Android min SDK version updated from 21 to 23.

