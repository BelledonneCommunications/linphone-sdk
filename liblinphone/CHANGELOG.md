# Changelog
All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.0.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

# Preamble

This changelog file was started on October 2019. Previous changes were more or less tracked in the *NEWS* file.
It has been updated until the 5.5 SDK release. Please refer to the changelog at root of the linphone-sdk project for changes from the 5.6 SDK release onwards.

## [Latest]
### Added
- `linphone_chat_message_get_custom_header_field_values()`/`linphone_event_get_custom_header_field_values()`/`linphone_call_params_get_custom_header_field_values()` to get multiple values on multiple custom headers.

### Fixed
- Chat : a message queued in an encrypted chat room is now always sent after the waiting delay expires.

### Removed
- `linphone_chat_message_get_custom_header()` replaced by `linphone_chat_message_get_custom_header_field_values()`.
- `linphone_event_get_custom_header()` replaced by `linphone_event_get_custom_header_field_values()`.
- `linphone_call_params_get_custom_header()` replaced by `linphone_call_params_get_custom_header_field_values()`.

## [5.5.50] - 2026-12-16
### Added
- `linphone_core_create_subscribe_3()` to create an outgoing subscription from a `LinphoneAccount` instead of a `LinphoneProxyConfig`
- Notify the application that it must take care of refreshing the Bearer token. This occurs when the refresh token or the authorisation server is not set
- `linphone_chat_message_get_custom_header_field_values()`/`linphone_event_get_custom_header_field_values()`/`linphone_call_params_get_custom_header_field_values()` to get multiple values on multiple custom headers.

### Fixed
- SUBSCRIBE challenged with 401/407 while the OAuth2 bearer access token was expired: the subscription was not retried after the token refresh. The access token is now refreshed with the refresh token and the SUBSCRIBE is sent again with the new token.
- Chat: also delete attached files when a message is retracted (delete for everyone) and `chat/delete_contents` is enabled.
- Chat message C API: fix leak of the cached contents list in `linphone_chat_message_get_contents()` when called several times on the same message.
- Strip the unsafe URI headers of a received REFER `Refer-To` URI before creating the referred call (RFC 3261 19.1.5).
- SDP: ignore `pcfg`/`acfg` configuration lines whose capability index is not a valid number instead of aborting the process.

### Removed
- `linphone_core_create_subscribe_2()`, replaced by `linphone_core_create_subscribe_3()`.
- `linphone_chat_message_get_custom_header()` replaced by `linphone_chat_message_get_custom_header_field_values()`.
- `linphone_event_get_custom_header()` replaced by `linphone_event_get_custom_header_field_values()`.
- `linphone_call_params_get_custom_header()` replaced by `linphone_call_params_get_custom_header_field_values()`.

## [5.5.48] - 2026-12-11

### Added
- API to get authenticated method with `linphone_auth_info_get_requested_method`

### Changed
- MagicSearch: improve UTF-8 contact matching and alphabetical sorting with locale-independent case folding, accent/diacritic normalization (Latin-1 Supplement, Latin Extended-A, ligatures, NFD combining marks), and Cyrillic support (including `Ё`/`ё` to `е`).
- Use of ldaps now permitted (was previously connecting without TLS). Ldap with STARTTLS remains unchanged.

### Fixed
- TLS Handshake failure caused by MBEDTLS_DEBUG_C conditional code when connecting to Active Directory.
- Fix bug where authentication failed when receiving a call that has put the contact address in the "To" header, rather than the expected identity address.
- Workaround for SIP servers enforcing a "one active call at time" policy for client. When [sip]/wait_paused_state_for_new_call property is set to 1, liblinphone waits for
  Paused state to be reached before engaging a new call (Pausing state otherwise)

### Changed
- Use of ldaps now permitted (was previously connecting without TLS). Ldap with STARTTLS remains unchanged.

### Fixed
- TLS Handshake failure caused by MBEDTLS_DEBUG_C conditional code when connecting to Active Directory.


## [5.5.42] - 2026-11-24

### Changed
- `linphone_chat_message_get_event_log()` now returns a non-const `LinphoneEventLog *` with an incremented reference count (`@tobefreed`). C callers must call `linphone_event_log_unref()` on the returned pointer when non-NULL.

### Fixed
- Fix use-after-free crash in `linphone_chat_message_get_event_log()` / `linphone_event_log_get_type()` when the `EventLog` was not kept alive in `MainDb`'s cache.

## [5.5.41] - 2026-11-08
### Added
- add API to get the `Replaces` header's serialized value: linphone_call_get_replaces()

### Fixed
- Keep using the StaticImage camera after reloading video devices

## [5.5.40] - 2026-11-05

### Added
- [sip]/call_accept_handles_replaces property so that is possible to disable the automatic termination of a replaces-pointed call upon accepting the INVITE.
- Manual backup of the list of group chat rooms of each account on an HTTP backup server: linphone_core_post_http_backup(), with the server of each account set by linphone_account_params_set_backup_server_url(), whose default value is set by linphone_core_set_backup_server_url().

### Fixed
- During attended transfer, allow using the remote AOR uri rather than contact URI to forge the Refer-to header, when [sip]/refer_to_uses_aor is set to 1
- Unexpected video direction change from recvonly to sendrecv, resulting in camera activation, when an application accepts a video stream as recvonly and subsequently receives a ICE re-INVITE.
- macOS: fix no audio on local network calls when the Local Network privacy permission is denied (macOS 15+): the permission is now checked with Network.framework and ICE is disabled when it is not granted.
- Support VCard3 and VCard4 without configuration and centralize API under `linphone_friend_list_import_friends_from_vcard_file`/`linphone_friend_list_import_friends_from_vcard_buffer`
- VCard3 PREF is taken into account

### Removed
- Deprecated configuration: [misc]use_vcard_3.0

## [5.5.39] - 2026-10-26

### Fixed
- Remove provisioning configuration keys parsing if generation of documentation has not been requested.
- Fix potential crash when accessing messages and eventlogs after a core restart

## [5.5.36] 2026-10-20

### Added
- Add linphone_core_enable_hid() and corresponding linphonerc option ([hid]/enabled) so that HID support can be disabled to resolve conflits with other softphones running on the system, which happens with old USB headsets.

### Fixed
- Fix handling of [sound]/hold_music property, that was never taken int account.

## [5.5.35] 2026-10-19

### Added
- Added `[sip]/register_retry_base_delay_ms` and `[sip]/register_retry_max_delay_ms` configuration keys to enable exponential retry backoff with jitter for registrations.

### Fixed
- Fixed an issue where the refresher was reconnecting to primary server for nothing - just because of IPv4/IPv6 order changed in DNS.

## [5.5.34] 2026-10-15

### Added
- Swift package flavor built with the G729 codec, published to a separate repository for licensees.

### Fixed
- Use the information in the NOTIFY message XML body to set the subject of a conference instead of looking at the INVITE message's Subject header

## [5.5.33] 2026-10-13

### Fixed
- Reinitialize encryption contexts when the encryption keys or the origin address put down in the SDP changes

## [5.5.32] 2026-10-08

### Fixed
- Fix bug on iOS that could lead the SDK to wrongfully identify a cellular network as a Wifi network
- CSharp Wrapper: Separate getter/setter deprecation and set minimal version on C# for property obsolete features (8.0).

## [5.5.29] 2026-09-30

### Fixed
- iOS : fix possible audio route bug when switching audio device during call

## [5.5.27] 2026-09-30

### Fixed
- Since the 30th November 2024, Benin's phone number plan moves to ten digits in format EZABPQMCDU https://www.itu.int/dms_pub/itu-t/oth/02/02/T02020000170002PDFE.pdf

## [5.5.26] 2026-09-29

### Added
- Grouping of chatroom SUBSCRIBEs per focus URI
- Support to unify all chatroom addresses under the pattern focus@domain;conf-id=XXXX (applicable when the core is used as a conference servers)
- Support of permanent activities in the presence. This enables the ability for the presence server to store
  activities permanently, even if the PUBLISH expires.
- Allow multiple cores to work with a common chatroom database.
- Core-level API to control rtcp-mux [RFC 5761](https://datatracker.ietf.org/doc/html/rfc5761): `linphone_core_enable_rtcp_mux()` to propose it in outgoing offers, and
  `linphone_core_enable_accept_rtcp_mux()` to accept it in incoming offers even when it is not enabled locally.
  Corresponding linphonerc keys are `[rtp]/rtcp_mux` (default 0) and `[rtp]/accept_rtcp_mux` (default 1).

### Changes
- Optimize contact importation by performing the vcards parsing asynchronously in a background thread, and by optimizing the parser and the database storage.
- Default UDP, TCP, TLS listening ports are set to DONTBIND (-2) for all platforms, in order to prevent any listening socket to be created by default. Users that expect a listening socket on port 5060 should make it explicit programmatically using linphone_core_set_sip_transports() or by setting the sip_port, sip_tcp_port and sip_tls_port configuration keys from the [sip] section of the linphonerc file.
- rtcp-mux is now accepted by default when proposed in an incoming offer, even if it is not enabled locally. Before, it
    was only used in answers if enabled locally, or if RTP bundle mode or DTLS-SRTP was in use. To get the previous behavior,
    disable this with `linphone_core_enable_accept_rtcp_mux(core, FALSE)` or `[rtp]/accept_rtcp_mux=0` (`rtcp_mux` being disabled, which is its default).

## [5.5.20] 2026-08-29

### Changed
- Noise suppression using RNNoise disabled for all platforms

## [5.5.16] 2026-08-18

### Fixed
- Fix an issue where the LinphoneEvent goes indefinitely stuck in LinphoneSubscriptionOutgoingProgress state when the SUBSCRIBE is not answered.
  This issue was causing random loss of ChatRoom event notification until software restart.
- LinphoneSubscriptionError state is notifed to application upon getting an error while sending a SUBSCRIBE. If the error is not recoverable/retryable,
  the LinphoneEvent immediately enters the LinphoneSubscriptionTerminated state.
- Change linphone_core_subscribe() and linphone_core_publish() returned LinphoneEvent object ownership policy: a reference is now given to the caller,
  making it consistent with linphone_core_create_subscribe() and linphone_core_create_publish().
  This change impacts only direct users of the C API.

## [5.5.7] - 2026-06-23

### Security
- An authenticated XXE injection allowed a user to read arbitrary files from the server
  filesystem via a crafted XML body.
  See [GHSA-9vqh-gj4f-3mhc](https://github.com/BelledonneCommunications/flexisip/security/advisories/GHSA-9vqh-gj4f-3mhc).


## [5.5.0] 2026-05-25

### Added
- Feature to edit/retract a chat message for both sender and receiver.
- Noise suppressor capability (see linphone_core_enable_noise_suppression(). It is enabled by default on desktop platforms,
  where efficiently complements the acoustic echo canceller.
- New LinphoneEphemeralChatMessagePolicy to support several policies for how to handle the expiration of ephemeral
  chat messages.
- Feature to suppress an Account and all its associated data: call logs, chatrooms, conferences
  see linphone_core_remove_account_with_data() for details.
- New methods for leaving a chatroom:
  * linphone_chat_room_nominate_admin_and_leave() to nominate a new admin and leave (useful when an admin wants to leave)
  * linphone_chat_room_close() to request the conference server to definitely close the chatroom.
- Documentation of internal configuration key/values used for remote provisioning (work in progres).
- Support of Jabra headsets (currently for the Engage 55 & Evolve 2 55 models).

### Changed
- Acoustic Echo Canceller upgraded to the AEC3 from a recent version of WebRTC.
- Voice Activity Detection updated to a recent version of WebRTC with minor changes.
- ServerConference is now able to manage anonymous participants.
- Improved management of streams in SDP offer/answer, to improve compatibility with WebRTC SDP offers.
- Refactored LDAP and CardDav integration: the new LinphoneRemoteContactDirectory object unifies both methods.
  LinphoneLdap object is deprecated.
- Improved reliability of chat - pending messages are now immediately stored.
- Simplification of the mechanism for queuing messages in encrypted chats while waiting for the initial NOTIFY.
  Messages are now sent as soon as the NOTIFY notification is received, or when the timeout specified by
  linphone_core_get_message_sending_delay() expires, whichever comes first.
- Deprecate linphone_core_enable_send_message_after_notify() and linphone_core_send_message_after_notify_enabled():
  linphone_core_set_message_sending_delay() is now the only setting needed to control this behavior.

### Fixed
- race conditions leading to crashes when liblinphone is used in a multi-threaded application.
  Warning: the "one thread for one LinphoneCore at a time" rule remains valid.
- Do not transform password into ha1 for LinphoneAuthInfo objects that have no algorithm specified and are not used for digest
  This change is to permit the use of HTTPs basic authentication, still used by services such as CardDav.


### Removed
- AECM for mobile echo cancellation is removed and replaced by the new AEC.
- removed ISAC and iLBC audio codecs.

## [5.4.123] - 2026-06-23

### Security
- An authenticated XXE injection allowed a user to read arbitrary files from the server
  filesystem via a crafted XML body.
  See [GHSA-9vqh-gj4f-3mhc](https://github.com/BelledonneCommunications/flexisip/security/advisories/GHSA-9vqh-gj4f-3mhc).

## [5.4.0] 2025-03-11

### Added
- Forward Error Correction to video stream, based on FlexFEC RFC8627
- Java wrapper for Linux and Windows (see *java-sdk-linux* and *java-sdk-windows* linphone-sdk cmake presets)
- Python wrapper for Linux (use -DENABLE_PYTHON_WRAPPER=ON)
- Screensharing.
- Creation of conferences through CCMP protocol (RFC6503) via ConferenceScheduler object.
- VCARD version 3 compatibility (in addition to version 4).
- Bearer authentication for SIP and http utilities (remote provisioning, file transfer...).
- Post-Quantum IM end-to-end encryption (see lime/CHANGELOG.md)
- Added LinphoneAccountManagerServices class to encapsulate various account management features provided by Flexisip Account Manager
- LinphoneMagicSearch can now perform contact searches through CardDav protocol.
- Search text in IM message feature.
- IM capability within video conferences
- Message Waiting Indication client support (RFC3842): see LinphoneMessageWaitingIndication object.
- Add Simple Media File Format support for recording of calls (house-made audio/video file container that supports opus, AV1, H264, H265, VP8 codecs).
- linphone_participant_device_get_thumbnail_stream_capability() returns the direction of the thumbnail stream of a participant device.
- new linphone_video_activation_policy_set_automatically_accept_direction() to help apps handle asymmetric video activation during calls.
- LinphoneFriendDevice object, to present user's device and associated security levels.
- Automatic retry of pending outgoing IMs in case of timeout or network disconnection.
- BETA features:
  - SFU-based audio and video conferencing
  - End to end encryption for audio/video conferences, using double SRTP encryption RFC8723 and RFC8870 (EKT)

### Changed
- ConferenceScheduler object doesn't allow anymore create dialout conference. Use linphone_conference_invite_participants() instead.
- Unifies ChatRoom and Conferences internal classes
- Allow IMDNs to be sent only to message sender (see linphone_core_set_imdn_to_everybody_threshold() )
- Echo Canceller Calibrator improvements
- LinphoneRecorderFileFormat enum has been renamed into LinphoneMediaFileFormat.
- Participant devices now deal separately with the main video stream and the thumbnail stream
  linphone_participant_device_get_ssrc() for the video stream now returns the SSRC of the main stream. The SSRC of the thumbnail stream is now returned by linphone_participant_device_get_thumbnail_ssrc() 
  linphone_participant_device_get_stream_availability() for the video stream now returns the overall video availability of a participant device. Function linphone_participant_device_get_thumbnail_stream_availability() now return whether a participant is sending its video stream or not
- The participant device callbacks follows changes made on the participant device API
  LinphoneParticipantDeviceCbsStreamAvailabilityChangedCb for the video stream is trigged by an change on the overall video availability. LinphoneParticipantDeviceCbsThumbnailStreamAvailabilityChangedCb is now called when a participant device toggle its camera setting
- linphone_core_get_video_activation_policy() now returns a const object. Use linphone_video_activation_policy_clone() or create a new one
  if you want to make changes before calling linphone_core_set_video_activation_policy().
- LinphoneFriendList revision field is now a string instead of an int. If there was a revision value > 0, it is kept but as string, otherwise newly created friend list will have a revision set to empty string.
- Improve ZRTP security and alert against security level regressions during calls.
- Improve reliability of push notification handling on Android (avoid process suspension using wake locks)
- CPU usage optimisations while using a large number of Account objects (typically in server applications)
- internal refactoring of C code into C++.
- AccountCreator object is deprecated (use LinphoneAccountManagerServices as a replacement)
- Allow LinphoneCoreCbs' s authentication_requested() callack to be invoked during remote provisioning.
- Disable peer to peer presence by default (linphone_friend_subscribes_enabled() is FALSE, and linphone_friend_get_inc_subscribe_policy() returns LinphoneSPDeny).
- Swap values between LINPHONE_VIDEO_DISPLAY_NONE and LINPHONE_VIDEO_DISPLAY_AUTO to match with NULL value.
- LINPHONE_VIDEO_DISPLAY_AUTO is defined as default for native ids.

### Fixed
- Added _utf8() getter and setters for subject of conference and chatrooms.
  Avoid useless conversions when the utf8 variants of the getter/setters are used.
- t= lines in the SDP no longer changed in the answer
- DNS resolution of stun server for ICE is now made asynchronously at the beginning of calls.
- UTF-8 issues with C# wrapper

### Removed
- Removed old & deprecated VideoPolicy object.
- ISAC and iLBC audio codecs are deprecated and will be removed in a future release.

## [5.3.115.0] - 2026-06-23

### Security
- An authenticated XXE injection allowed a user to read arbitrary files from the server
  filesystem via a crafted XML body.
  See [GHSA-9vqh-gj4f-3mhc](https://github.com/BelledonneCommunications/flexisip/security/advisories/GHSA-9vqh-gj4f-3mhc).

## [5.3.55] 2024-05-31

### Fixed
- Fix a design issue complicating audio route selection on iOS. This version introcuces for iOS
  a new LinphoneAudioDevice instance with a specific "follows system routing" capability
  (see linphone_audio_device_get_follows_system_routing_policy()).
  This LinphoneAudioDevice becomes the default one when upgrading, and simply follows the system routing policy
  when handling calls. Indeed, it is not possible to know prior to a call whether a bluetooth device is available, so 
  the best approach is to let the system device.
  Application can of course later override the audio route by setting other LinphoneAudioDevice representing speaker or bluetooth outputs.

## [5.3.0] 2023-12-18

### Added
- Added notion of roles for conferences, so that there can be speakers and listeners.
- Reactions with IM conversations
- New video codec policy, so that hardware-accelerated codecs are prioritized in offer/answer. See LinphoneCodecPriorityPolicyAuto .
- AV-1 codec
- New LinphoneAlert object used to report various QoS alerts during calls.
- SRTP AEAD_AES_128_GCM and AEAD_AES_256_GCM crypto suites.

### Changed
- Enum relocations dictionnary is now automatically computed, which fixes some enum that were not
  scoped where there have to be. For example, in Swift linphonesw.ConferenceSchedulerState becomes linphonesw.ConferenceScheduler.State.
  This is an API change for C++, Swift and Java, requiring application code to be adapated.
- TLS Client certificate request authentication callback removed (due to mbedtls update).
  Application using TLS client certificate must provide it before any TLS connexion needing it.
- Refactoring of LinphoneAddress object implementation, leading to greater internal simplicity and performance.
- C to C++ internal refactoring for LinphoneEvent, LinphonePayloadType, LinphoneContent

### Fixed
- Documentation issues in C++, Swift and C# wrappers
- Memory leaks

### Removed
- SRTP AES_CM_128_HMAC_SHA1_32 and AES_CM_256_HMAC_SHA1_32 crypto suites, considered unsecure because of SHA1.


## [5.2.0] 2022-11-14

### Added
- Video conferencing feature with "mosaic" and "active speaker + thumbnails" layouts. This feature requires a
  compatible SIP video conferencing server such as the Flexisip conference server. Only VP8 codec is supported for now.
- Added conferencing scheduling API (LinphoneConferenceScheduler), generating ICS invitations sent throug IM.
- Support for post-quantum robust encryption for ZRTP calls by combining Cristals-Kyber algorithm with classic (EC)DH.
- Rtp bundle can be enabled per LinphoneAccount, superseeding the setting at LinphoneCore level.
- New APIs on Friend object to be able to set more info such as a Picture, Organization, Native ID & Starred
- QRCode image generation.

### Changed
- Licence becomes AGPLv3.
- Auto schedule of core.iterate() method now uses a higher delay for timer if app is in background
- Foreground & background delays for core.iterate() scheduling can be configured in linphonerc & using API
- Optimisations for group chat with LIME (end to end encryption).

### Fixed
- Chatrooms erroneously left in case of aborted INVITE transaction (bad network conditions)
- RTP bundle mode performance.
- Improve overall robustness of notification of chatroom events.

## [5.1.0] 2022-02-14

### Added
- LinphoneRecorder API added to record voice messages, that can later be sent in a LinphoneChatMessage.
- A recommended video definitions list that filter the supported video definitions list.
- 1080p is added to the list of supported definitions for Android and iOS targets.
- Android device rotation is now handled by PlatformHelper, apps no longer need to do it.
- LDAP connectivity into LinphoneMagicSearch API (to lookup contacts by number or name).

### Changed
- Java wrapper no longer catches app exceptions that happen in listeners.
- linphone_core_enable_mic() is changed to be persistent accross calls and conference. It no longer
  resets after each call or conference. An AND operation with enablement given by linphone_call_set_microphone_muted() and 
  linphone_conference_set_microphone_muted() is made to determine the actual microphone state.

### Security fixes
- To protect against "SIP digest leak", MD5 and digestion without qop=auth can be disabled by configuration
  See linphone_core_set_digest_authentication_policy() in reference documentation for more details.
  Alternatively the following properties can be added in linphonerc configuration file:
    [digest_authentication_policy]
    allow_md5=0
    allow_no_qop=0
  To preserve maximum interoperability with available SIP services, default values for both options are 1 (true).
  Using a robust password is anyway highly recommended to avoid brute force attacks.


## [5.0.0] 2021-07-08

### Added
- Native support of Windows 10 UWP platform
- CoreService class for Android can make the device vibrate while incoming call is ringing.
- Support of Capability Negociation framework - RFC5939 - limited to media encryption choice (None, SRTP, DTLS-SRTP, ZRTP)
- Automatic handling of push notifications for iOS and Android. 
  * A new state LinphoneCallPushIncomingReceived is added to the LinphoneCall's state machine.
  * New LinphonePushNotificationConfig object added to the API.
- New API to manage SIP accounts: LinphoneAccount and LinphoneAccountParams, replacing LinphoneProxyConfig which is now deprecated.
  LinphoneProxyConfig remains fully usable for backward compatibility with previous version.
- New implementation of LinphoneAccountCreator relying on http REST API. Previous implementation based on XML-RPC remains the default one,
  but will be deprecated in a future release.
- Added LDAP contact provider API integrated with LinphoneMagicSearch (desktop platforms ONLY)
- Added asynchronous API to the LinphoneMagicSearch API (for contact searching).

### Changed
- Java wrapper now creates a separated managed object for const native pointers and print an error log when trying to use a non-const method on it.
- Java & C# wrapper now takes a strong reference on listeners, allowing to use inner classes & lambda expressions even without keeping parent object around.
- Deprecated methods for more than two years have been removed from wrappers (e.g. every setListener() on some objects).
- Automatic BYEing of orphan dialogs - this task no longer needs to be done by the proxy, conforming to RFC3261.
- Generation of C# API documentation now with DocFX.

### Removed
- Legacy Java wrapper for Android

### Fixed
- Erroneous ICE ufrag and passwd parameters sent in reINVITE while ICE was refused previously.
- Swift and C# wrappers corner-case usage issues.
- See git log for full list of other minor bugfixes.


## [4.5.0] 2021-03-29

### Added
- Audio conference API improved: distribution of participant list over RFC4575 SUBSCRIBE/NOTIFY.
- Automatic handling of some mobile OS behaviours
  * enterForeground() and enterBackground() automatically called (iOS and Android).
  * auto acquire and release of audio focus for Android.
  * Core.iterate() is being called automatically internally for Android & iOS, it is no longer needed to create a timer in the application to call it.
- New audio routes API to choose which device use to capture & play audio (Android & iOS). The application can manage
  audio route changes (bluetooth, speaker, earpiece) throug liblinphone's API.
- Added API to play user's ringtone instead of default ringtone for Android.
- Added callback to notify a message is about to be sent.
- iOS: added linphone_core_configure_audio_session() to be called when used with Callkit
  see specific documentation here: https://wiki.linphone.org/xwiki/wiki/public/view/Lib/Getting%20started/iOS/#HCallKitintegration
- client-based video conference in active speaker switching mode (beta feature).

### Changed
- Warning: some function parameters have been renamed for consistency, which modified the Swift API (where parameter names are part of the ABI).
  As a result, adjustements in applications are expected when migrating a swift app based on liblinphone from 4.4 to 4.5.
- Improved Android network manager.
- To make it consistent with other liblinphone's object, linphone_core_create_subscribe(), linphone_core_create_subscribe2(),
  linphone_core_create_publish() now give ownership of the returned LinphoneEvent, which means that it is no longer need to call
  linphone_event_ref() after calling these functions. As a consequence, an application not using linphone_event_ref() should now
  use linphone_event_unref() when the LinphoneEvent is no longer used, otherwise it will create a memory leak.
- Real time text related function linphone_chat_message_get_char() now will always return the new line character,
  which wasn't the case before if the get_char() was done after the composing callback was triggered for this character.
- linphone_core_interpret_url() will unescape characters first if possible if only a username is given as input parameter.
- linphone_chat_message_cancel_file_transfer() no longer deletes the file for outgoing messages.
- magic search result created from filter now applies the international prefix of the default proxy config if possible.
- To improve performance file transfer progress callback will be at most notified 100 times.
- Deprecate linphone_core_audio_route_changed() that was introduced in 4.4, to fix audio issues
  when switching audio to some low sample rate Bluetooth devices. It is now handled internally.

### Fixed
- Internal refactoring of management of locally played tones, in order to fix race conditions.
- Magic search bar not looking in all friends lists.
- Error IMDN in LIME chat rooms not properly sent.
- Chat message lost during attachment auto download if Core stopped during the process.
- Windows tests.
- Name of MediaCodec encoder and decoder filters in H264Helper Java class.
- Both FileContent and FileTransferContent being present in linphone_chat_message_get_contents() list until upload is finished.

## [4.4.0] 2020-06-16
    
### Added
- Simplified integration with CallKit, see https://wiki.linphone.org/xwiki/wiki/public/view/Lib/Getting%20started/iOS/#HCallKitIntegration
- Specific additions to take into account new iOS 13 constraints, see https://wiki.linphone.org/xwiki/wiki/public/view/Lib/Getting%20started/iOS/iOS13%20Migration%20guide/
  * compatibility for inclusion within an app extension
  * helper functions to create a LinphoneCore that can be shared between an app and its extension
  * helper functions to process remote push notifications announcing IM messages 
- RTP bundle mode feature according to https://tools.ietf.org/html/draft-ietf-mmusic-sdp-bundle-negotiation-54, providing
  increased interoperability with WebRTC.
- TURN over TCP or TLS
- Ephemeral IM - let user program automatic destruction of IM messages.
- SIP Session-Timers (RFC4028)
- New method linphone_core_stop_async(), to ensure clean shutdown can be done without blocking main thread.

### Changed
- Big internal refactoring of how streams are managed within offer/answer exchanges, in order to facilitate bundle mode
  implementation, as well as development of new features.
- ICE now uses all IP addresses detected on the host (except IPv6 temporary ones)
- Better handling of parameter changes in streams during the session, which avoids unecessary restarts.
- Do not notify phone number being too short in account manager anymore, our dial plan isn't precise enough to garanty phone number is invalid in this case
- Swift wrapper is no longer compiled due to its limited binary compatibility. It is instead exported as source code to be compiled with
  the application making use of it.

### Fixed
- Internal refactoring of management of locally played tones, in order to fix race conditions.
- Issues when handling SDP offer with only text stream.
- Random file transfer issues when used with LIME.


## [4.3.0] - 2019-10-14

### Added
- New cmake options to make "small" builds of liblinphone, by excluding adavanced IM and DB storage.

### Changed
- Optimisations in chatrooms loading from Sqlite DB, improving startup time.
- License changed to GNU GPLv3.
