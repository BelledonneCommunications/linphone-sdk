/*
 * Copyright (c) 2010-2022 Belledonne Communications SARL.
 *
 * This file is part of mediastreamer2
 * (see https://gitlab.linphone.org/BC/public/mediastreamer2).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as
 * published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include <bctoolbox/defs.h>
#include <math.h>
#include <stdio.h>

#include "mediastreamer2/dtmfgen.h"
#include "mediastreamer2/mediastream.h"
#include "mediastreamer2/msfileplayer.h"
#include "mediastreamer2/msfilerec.h"
#include "mediastreamer2/msitc.h"
#include "mediastreamer2/msrtp.h"
#include "mediastreamer2/mstonedetector.h"
#include "mediastreamer2/msutils.h"
#include "mediastreamer2/msvolume.h"
#include "mediastreamer2_tester.h"
#include "mediastreamer2_tester_private.h"

static RtpProfile rtp_profile;
static MSFactory *_factory = NULL;

static int tester_before_all(void) {
	// ms_init();
	_factory = ms_tester_factory_new();

	// ms_filter_enable_statistics(TRUE);
	ms_factory_enable_statistics(_factory, TRUE);
	ortp_init();
	rtp_profile_set_payload(&rtp_profile, 0, &payload_type_pcmu8000);
	rtp_profile_set_payload(&rtp_profile, OPUS_PAYLOAD_TYPE, &payload_type_opus);
	rtp_profile_set_payload(&rtp_profile, SPEEX16_PAYLOAD_TYPE, &payload_type_speex_wb);
	rtp_profile_set_payload(&rtp_profile, PCMA8_PAYLOAD_TYPE, &payload_type_pcma8000);
	return 0;
}

static int tester_after_all(void) {
	// ms_exit();

	ms_factory_destroy(_factory);
	rtp_profile_clear_all(&rtp_profile);
	return 0;
}

#define MARIELLE_RTP_PORT (base_port + 1)
#define MARIELLE_RTCP_PORT (base_port + 2)

#define MARGAUX_RTP_PORT (base_port + 3)
#define MARGAUX_RTCP_PORT (base_port + 4)

#define PAULINE_IN_RTP_PORT (base_port + 5)
#define PAULINE_IN_RTCP_PORT (base_port + 6)
#define PAULINE_OUT_RTP_PORT (base_port + 7)
#define PAULINE_OUT_RTCP_PORT (base_port + 8)

#define VOICE_8K_FILE "sounds/test_silence_voice_8000.wav"
#define HELLO_8K_1S_FILE "sounds/hello8000-1s.wav"
#define HELLO_8K_FILE "sounds/hello8000.wav"
#define ARPEGGIO_FILE "sounds/arpeggio_8000_mono.wav"
#define HELLO_16K_1S_FILE "sounds/hello16000-1s.wav"
#define RECORDED_8K_FILE "recorded_test_silence_voice_8000-"
#define RECORDED_8K_1S_FILE "recorded_hello8000-1s-"

typedef struct _stats_t {
	OrtpEvQueue *q;
	rtp_stats_t rtp;
	int number_of_EndOfFile;
	int number_of_TMMBR;
	int number_of_GOOG_REMB;
	int number_of_VoiceDetected;
	int number_of_VoiceEnded;
} stats_t;

static void reset_stats(stats_t *s) {
	memset(s, 0, sizeof(stats_t));
}

static void notify_cb(void *user_data, BCTBX_UNUSED(MSFilter *f), unsigned int event, BCTBX_UNUSED(void *eventdata)) {
	stats_t *stats = (stats_t *)user_data;
	switch (event) {
		case MS_FILE_PLAYER_EOF: {
			ms_message("EndOfFile received");
			stats->number_of_EndOfFile++;
			break;
		} break;
	}
}

static void
voice_detection_cb(void *user_data, BCTBX_UNUSED(MSFilter *f), unsigned int event, BCTBX_UNUSED(void *eventdata)) {
	stats_t *stats = (stats_t *)user_data;
	switch (event) {
		case MS_VAD_EVENT_VOICE_DETECTED:
			ms_message("Voice Activity detected");
			stats->number_of_VoiceDetected++;
			break;
		case MS_VAD_EVENT_VOICE_ENDED:
			ms_message("Voice Activity ended");
			stats->number_of_VoiceEnded++;
			break;
	}
}

static void event_queue_cb(BCTBX_UNUSED(MediaStream *ms), void *user_pointer) {
	stats_t *st = (stats_t *)user_pointer;
	OrtpEvent *ev = NULL;

	if (st->q != NULL) {
		while ((ev = ortp_ev_queue_get(st->q)) != NULL) {
			OrtpEventType evt = ortp_event_get_type(ev);
			OrtpEventData *d = ortp_event_get_data(ev);
			if (evt == ORTP_EVENT_RTCP_PACKET_RECEIVED) {
				RtcpParserContext ctx;
				const mblk_t *rtcp_packet = rtcp_parser_context_init(&ctx, d->packet);
				do {
					if (rtcp_is_RTPFB(rtcp_packet)) {
						switch (rtcp_RTPFB_get_type(rtcp_packet)) {
							case RTCP_RTPFB_TMMBR:
								st->number_of_TMMBR++;
								break;
							default:
								break;
						}
					} else if (rtcp_is_PSFB(rtcp_packet)) {
						switch (rtcp_PSFB_get_type(rtcp_packet)) {
							case RTCP_PSFB_AFB: {
								if (rtcp_PSFB_is_goog_remb(rtcp_packet)) st->number_of_GOOG_REMB++;
							} break;
							default:
								break;
						}
					}
				} while ((rtcp_packet = rtcp_parser_context_next_packet(&ctx)) != NULL);
				rtcp_parser_context_uninit(&ctx);
			}
			ortp_event_destroy(ev);
		}
	}
}

static void basic_audio_stream_base_2(const char *marielle_local_ip,
                                      const char *marielle_remote_ip,
                                      int marielle_local_rtp_port,
                                      int marielle_remote_rtp_port,
                                      int marielle_local_rtcp_port,
                                      int marielle_remote_rtcp_port,
                                      const char *margaux_local_ip,
                                      const char *margaux_remote_ip,
                                      int margaux_local_rtp_port,
                                      int margaux_remote_rtp_port,
                                      int margaux_local_rtcp_port,
                                      int margaux_remote_rtcp_port,
                                      int lost_percentage,
                                      bool_t voice_activity) {
	if (voice_activity) {
		MSFilterDesc *vad_desc = ms_factory_lookup_filter_by_name(_factory, "MSWebRtcVADDec");
		if (vad_desc == NULL) {
			BC_PASS("VAD not enabled");
			return;
		}
	}

	AudioStream *marielle =
	    audio_stream_new2(_factory, marielle_local_ip, marielle_local_rtp_port, marielle_local_rtcp_port);
	stats_t marielle_stats;
	AudioStream *margaux =
	    audio_stream_new2(_factory, margaux_local_ip, margaux_local_rtp_port, margaux_local_rtcp_port);

	if (voice_activity) {
		uint32_t features = audio_stream_get_features(marielle);
		features |= AUDIO_STREAM_FEATURE_VAD;
		audio_stream_set_features(marielle, features);
	}

	stats_t margaux_stats;
	RtpProfile *profile = rtp_profile_new("default profile");

	char *hello_file;
	char *random_filename;
	if (voice_activity) {
		hello_file = bc_tester_res(VOICE_8K_FILE);
		random_filename = ms_tester_get_random_filename(RECORDED_8K_FILE, ".wav");
	} else {
		hello_file = bc_tester_res(HELLO_8K_1S_FILE);
		random_filename = ms_tester_get_random_filename(RECORDED_8K_1S_FILE, ".wav");
	}

	char *recorded_file = bc_tester_file(random_filename);
	bctbx_free(random_filename);
	uint64_t marielle_rtp_sent = 0;
	int dummy = 0;

	rtp_session_set_multicast_loopback(ms_media_stream_sessions_get_rtp_session(marielle->ms.sessions), TRUE);
	rtp_session_set_multicast_loopback(ms_media_stream_sessions_get_rtp_session(margaux->ms.sessions), TRUE);
	rtp_session_set_rtcp_report_interval(ms_media_stream_sessions_get_rtp_session(marielle->ms.sessions), 1000);
	rtp_session_set_rtcp_report_interval(ms_media_stream_sessions_get_rtp_session(margaux->ms.sessions), 1000);

	reset_stats(&marielle_stats);
	reset_stats(&margaux_stats);

	rtp_profile_set_payload(profile, 0, &payload_type_pcmu8000);

	BC_ASSERT_EQUAL(audio_stream_start_full(
	                    margaux, profile, ms_is_multicast(margaux_local_ip) ? margaux_local_ip : margaux_remote_ip,
	                    ms_is_multicast(margaux_local_ip) ? margaux_local_rtp_port : margaux_remote_rtp_port,
	                    margaux_remote_ip, margaux_remote_rtcp_port, 0, 50, NULL, recorded_file, NULL, NULL, 0),
	                0, int, "%d");

	BC_ASSERT_EQUAL(audio_stream_start_full(marielle, profile, marielle_remote_ip, marielle_remote_rtp_port,
	                                        marielle_remote_ip, marielle_remote_rtcp_port, 0, 50, hello_file, NULL,
	                                        NULL, NULL, 0),
	                0, int, "%d");

	if (voice_activity) {
		BC_ASSERT_PTR_NOT_NULL(marielle->vad);
		if (marielle->vad) ms_filter_add_notify_callback(marielle->vad, voice_detection_cb, &marielle_stats, TRUE);
	}

	ms_filter_add_notify_callback(marielle->soundread, notify_cb, &marielle_stats, TRUE);

	if (voice_activity) {
		wait_for_until(&marielle->ms, &margaux->ms, &marielle_stats.number_of_EndOfFile, 1, 26000);
		BC_ASSERT_GREATER_STRICT(marielle_stats.number_of_VoiceDetected, 3, int, "%d");
		BC_ASSERT_GREATER_STRICT(marielle_stats.number_of_VoiceEnded, 3, int, "%d");
	} else {
		wait_for_until(&marielle->ms, &margaux->ms, &marielle_stats.number_of_EndOfFile, 1, 12000);
	}

	audio_stream_play(marielle, NULL);
	wait_for_until(&marielle->ms, &margaux->ms, &dummy, 1, 1500);

	audio_stream_get_local_rtp_stats(marielle, &marielle_stats.rtp);
	audio_stream_get_local_rtp_stats(margaux, &margaux_stats.rtp);
	marielle_rtp_sent = marielle_stats.rtp.sent;

	if (rtp_session_rtcp_enabled(ms_media_stream_sessions_get_rtp_session(marielle->ms.sessions)) &&
	    rtp_session_rtcp_enabled(ms_media_stream_sessions_get_rtp_session(margaux->ms.sessions))) {
		BC_ASSERT_GREATER_STRICT(
		    rtp_session_get_round_trip_propagation(ms_media_stream_sessions_get_rtp_session(marielle->ms.sessions)), 0,
		    float, "%f");
		BC_ASSERT_GREATER_STRICT(
		    rtp_session_get_stats(ms_media_stream_sessions_get_rtp_session(marielle->ms.sessions))->recv_rtcp_packets,
		    0, unsigned long long, "%llu");
	}

	audio_stream_stop(marielle);

	BC_ASSERT_TRUE(wait_for_until(&margaux->ms, NULL, (int *)&margaux_stats.rtp.hw_recv,
	                              (int)((marielle_rtp_sent * (100 - lost_percentage)) / 100), 2500));

	audio_stream_stop(margaux);

	unlink(recorded_file);
	free(recorded_file);
	free(hello_file);
	rtp_profile_destroy(profile);
}
static void basic_audio_stream_base(const char *marielle_local_ip,
                                    int marielle_local_rtp_port,
                                    int marielle_local_rtcp_port,
                                    const char *margaux_local_ip,
                                    int margaux_local_rtp_port,
                                    int margaux_local_rtcp_port) {
	basic_audio_stream_base_2(marielle_local_ip, margaux_local_ip, marielle_local_rtp_port, margaux_local_rtp_port,
	                          marielle_local_rtcp_port, margaux_local_rtcp_port, margaux_local_ip, marielle_local_ip,
	                          margaux_local_rtp_port, marielle_local_rtp_port, margaux_local_rtcp_port,
	                          marielle_local_rtcp_port, 0, FALSE);
}
static void basic_audio_stream(void) {
	basic_audio_stream_base(MARIELLE_IP, MARIELLE_RTP_PORT, MARIELLE_RTCP_PORT, MARGAUX_IP, MARGAUX_RTP_PORT,
	                        MARGAUX_RTCP_PORT);
}

static void multicast_audio_stream(void) {
	basic_audio_stream_base("0.0.0.0", MARIELLE_RTP_PORT, 0, MULTICAST_IP, MARGAUX_RTP_PORT, 0);
}

static void encrypted_audio_stream_base(bool_t change_ssrc,
                                        bool_t change_send_key_in_the_middle,
                                        bool_t set_both_send_recv_key,
                                        bool_t send_key_first,
                                        bool_t encryption_mandatory,
                                        MSCryptoSuite suite) {
	AudioStream *marielle = audio_stream_new(_factory, MARIELLE_RTP_PORT, MARIELLE_RTCP_PORT, FALSE);
	AudioStream *margaux = audio_stream_new(_factory, MARGAUX_RTP_PORT, MARGAUX_RTCP_PORT, FALSE);
	RtpProfile *profile = rtp_profile_new("default profile");
	char *hello_file = bc_tester_res(HELLO_8K_1S_FILE);
	char *random_filename = ms_tester_get_random_filename(RECORDED_8K_1S_FILE, ".wav");
	char *recorded_file = bc_tester_file(random_filename);
	bctbx_free(random_filename);
	stats_t marielle_stats;
	stats_t margaux_stats;
	int dummy = 0;
	uint64_t number_of_dropped_packets = 0;

	const MSAudioDiffParams audio_cmp_params = {10, 200};
	double similar = 0.0;
	const double threshold = 0.85;

	const char *aes_128_bits_send_key = "d0RmdmcmVCspeEc3QGZiNWpVLFJhQX1cfHAwJSoj";
	const char *aes_128_bits_send_key_2 = "eCYF4nYyCvmCpFWjUeDaxI2GWp2BzCRlIPfg52Te";
	const char *aes_128_bits_recv_key = "6jCLmtRkVW9E/BUuJtYj/R2z6+4iEe06/DWohQ9F";

	const char *aes_256_bits_send_key = "nJNTwiMkyAu8zs0MWUiSQbnBL4M+xkWTYgrVLR2eFwZyO+ca2UqBy2Uh9pVRbA==";
	const char *aes_256_bits_send_key_2 = "N3vq6TMfvtyYpqGaEi9vAHMCzgWJvaD1PIfwEYtdEgI2ACezZo2vpOdV2YWEcQ==";
	const char *aes_256_bits_recv_key = "UKg69sFLbrA7d0hEVKMtT83R3GR3sjhE0XMqNBbQ+axoDWMP5dQNfjNuSQQHbw==";

	const char *aes_gcm_128_bits_send_key = "bkTcxXe9N3/vHKKiqQAqmL0qJ+CSiWRat/Tadg==";
	const char *aes_gcm_128_bits_send_key_2 = "MPKEi1/zHMH9osL2FIxUH/r3BiPjgS/LWIiTPA==";
	const char *aes_gcm_128_bits_recv_key = "Ya+BvAxQUqPer3X/AF4gDJUT4pVjbYc6O+u1pg==";

	const char *aes_gcm_256_bits_send_key = "WpvA7zUhbhJ2i1ui2nOX43QjrOwCGBkaCPtjnphQKwv/L+GdscAKGQWzG/c=";
	const char *aes_gcm_256_bits_send_key_2 = "J74fLdR6tp6EwJVgWjtcGufB7GcR64kAHbIbZyGKVq62acCZmx4mNNLIkus=";
	const char *aes_gcm_256_bits_recv_key = "PtyD6l92cGR643om/5dEIGirCCxPeL9/LJF7PaFMoMocqMrz73CO0Fz7L20=";

	const char *send_key = NULL;
	const char *send_key_2 = NULL;
	const char *recv_key = NULL;

	ms_media_stream_sessions_set_encryption_mandatory(marielle->ms.sessions, encryption_mandatory);

	switch (suite) {
		case MS_AES_128_SHA1_32:
		case MS_AES_128_SHA1_80:
			send_key = aes_128_bits_send_key;
			send_key_2 = aes_128_bits_send_key_2;
			recv_key = aes_128_bits_recv_key;
			break;
		case MS_AES_256_SHA1_32:
		case MS_AES_256_SHA1_80:
		case MS_AES_CM_256_SHA1_80:
			send_key = aes_256_bits_send_key;
			send_key_2 = aes_256_bits_send_key_2;
			recv_key = aes_256_bits_recv_key;
			break;
		case MS_AEAD_AES_128_GCM:
			send_key = aes_gcm_128_bits_send_key;
			send_key_2 = aes_gcm_128_bits_send_key_2;
			recv_key = aes_gcm_128_bits_recv_key;
			break;
		case MS_AEAD_AES_256_GCM:
			send_key = aes_gcm_256_bits_send_key;
			send_key_2 = aes_gcm_256_bits_send_key_2;
			recv_key = aes_gcm_256_bits_recv_key;
			break;
		default:
			BC_FAIL("Unsupported suite");
			return;
	}

	if (ms_srtp_supported()) {
		reset_stats(&marielle_stats);
		reset_stats(&margaux_stats);

		rtp_profile_set_payload(profile, 0, &payload_type_pcmu8000);

		BC_ASSERT_EQUAL(audio_stream_start_full(margaux, profile, MARIELLE_IP, MARIELLE_RTP_PORT, MARIELLE_IP,
		                                        MARIELLE_RTCP_PORT, 0, 50, NULL, recorded_file, NULL, NULL, 0),
		                0, int, "%d");

		BC_ASSERT_EQUAL(audio_stream_start_full(marielle, profile, MARGAUX_IP, MARGAUX_RTP_PORT, MARGAUX_IP,
		                                        MARGAUX_RTCP_PORT, 0, 50, hello_file, NULL, NULL, NULL, 0),
		                0, int, "%d");

		if (encryption_mandatory) {
			/*wait a bit to make sure packets are discarded*/
			wait_for_until(&marielle->ms, &margaux->ms, &dummy, 1, 1500);
			audio_stream_get_local_rtp_stats(margaux, &margaux_stats.rtp);
			audio_stream_get_local_rtp_stats(marielle, &marielle_stats.rtp);
			BC_ASSERT_EQUAL(margaux_stats.rtp.recv, 0, unsigned long long, "%llu");
			number_of_dropped_packets = marielle_stats.rtp.packet_sent;
		}

		if (send_key_first) {
			BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_send_key_b64(marielle->ms.sessions, suite, send_key,
			                                                              MSSrtpKeySourceSDES) == 0);
			if (set_both_send_recv_key)
				BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_send_key_b64(margaux->ms.sessions, suite, recv_key,
				                                                              MSSrtpKeySourceSDES) == 0);

			BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_recv_key_b64(margaux->ms.sessions, suite, send_key,
			                                                              MSSrtpKeySourceSDES) == 0);
			if (set_both_send_recv_key)
				BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_recv_key_b64(marielle->ms.sessions, suite, recv_key,
				                                                              MSSrtpKeySourceSDES) == 0);

		} else {
			BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_recv_key_b64(margaux->ms.sessions, suite, send_key,
			                                                              MSSrtpKeySourceSDES) == 0);
			if (set_both_send_recv_key)
				BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_recv_key_b64(marielle->ms.sessions, suite, recv_key,
				                                                              MSSrtpKeySourceSDES) == 0);

			BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_send_key_b64(marielle->ms.sessions, suite, send_key,
			                                                              MSSrtpKeySourceSDES) == 0);
			if (set_both_send_recv_key)
				BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_send_key_b64(margaux->ms.sessions, suite, recv_key,
				                                                              MSSrtpKeySourceSDES) == 0);
		}

		if (set_both_send_recv_key) {
			wait_for_until(&marielle->ms, &margaux->ms, &dummy, 1, 1500);
			BC_ASSERT_TRUE(media_stream_secured((MediaStream *)marielle));
			BC_ASSERT_TRUE(media_stream_secured((MediaStream *)margaux));
			BC_ASSERT_TRUE(media_stream_get_srtp_key_source((MediaStream *)marielle, MediaStreamSendRecv, FALSE) ==
			               MSSrtpKeySourceSDES);
			BC_ASSERT_TRUE(media_stream_get_srtp_key_source((MediaStream *)margaux, MediaStreamSendRecv, FALSE) ==
			               MSSrtpKeySourceSDES);
			BC_ASSERT_TRUE(media_stream_get_srtp_crypto_suite((MediaStream *)marielle, MediaStreamSendRecv, FALSE) ==
			               suite);
			BC_ASSERT_TRUE(media_stream_get_srtp_crypto_suite((MediaStream *)margaux, MediaStreamSendRecv, FALSE) ==
			               suite);
		} else {
			BC_ASSERT_TRUE(media_stream_get_srtp_key_source((MediaStream *)marielle, MediaStreamSendOnly, FALSE) ==
			               MSSrtpKeySourceSDES);
			BC_ASSERT_TRUE(media_stream_get_srtp_key_source((MediaStream *)margaux, MediaStreamRecvOnly, FALSE) ==
			               MSSrtpKeySourceSDES);
			BC_ASSERT_TRUE(media_stream_get_srtp_crypto_suite((MediaStream *)marielle, MediaStreamSendOnly, FALSE) ==
			               suite);
			BC_ASSERT_TRUE(media_stream_get_srtp_crypto_suite((MediaStream *)margaux, MediaStreamRecvOnly, FALSE) ==
			               suite);
			/*so far, not possible to know audio stream direction*/
			BC_ASSERT_FALSE(media_stream_secured((MediaStream *)marielle));
			BC_ASSERT_FALSE(media_stream_secured((MediaStream *)margaux));
		}

		ms_filter_add_notify_callback(marielle->soundread, notify_cb, &marielle_stats, TRUE);
		if (change_send_key_in_the_middle) {
			wait_for_until(&marielle->ms, &margaux->ms, &dummy, 1, 2000);
			BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_send_key_b64(marielle->ms.sessions, suite, send_key_2,
			                                                              MSSrtpKeySourceSDES) == 0);
			BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_recv_key_b64(margaux->ms.sessions, suite, send_key_2,
			                                                              MSSrtpKeySourceSDES) == 0);
		}
		BC_ASSERT_TRUE(wait_for_until(&marielle->ms, &margaux->ms, &marielle_stats.number_of_EndOfFile, 1, 12000));
		audio_stream_play(marielle, NULL);

		/*make sure packets can cross from sender to receiver*/
		wait_for_until(&marielle->ms, &margaux->ms, &dummy, 1, 1500);

		audio_stream_get_local_rtp_stats(marielle, &marielle_stats.rtp);
		audio_stream_get_local_rtp_stats(margaux, &margaux_stats.rtp);

		/* No packet loss is assumed */
		if (change_send_key_in_the_middle) {
			/*we can accept one or 2 error in such case*/
			BC_ASSERT_TRUE(
			    (marielle_stats.rtp.packet_sent - margaux_stats.rtp.packet_recv - number_of_dropped_packets) < 3);
		} else
			BC_ASSERT_EQUAL(marielle_stats.rtp.packet_sent, margaux_stats.rtp.packet_recv + number_of_dropped_packets,
			                unsigned long long, "%llu");

		if (change_ssrc) {
			audio_stream_stop(marielle);
			marielle = audio_stream_new(_factory, MARIELLE_RTP_PORT, MARIELLE_RTCP_PORT, FALSE);
			BC_ASSERT_EQUAL(audio_stream_start_full(marielle, profile, MARGAUX_IP, MARGAUX_RTP_PORT, MARGAUX_IP,
			                                        MARGAUX_RTCP_PORT, 0, 50, hello_file, NULL, NULL, NULL, 0),
			                0, int, "%d");
			BC_ASSERT(ms_media_stream_sessions_set_srtp_send_key_b64(marielle->ms.sessions, suite, send_key,
			                                                         MSSrtpKeySourceSDES) == 0);

			ms_filter_add_notify_callback(marielle->soundread, notify_cb, &marielle_stats, TRUE);

			BC_ASSERT_TRUE(wait_for_until(&marielle->ms, &margaux->ms, &marielle_stats.number_of_EndOfFile, 2, 12000));
			audio_stream_play(marielle, NULL);

			/*make sure packets can cross from sender to receiver*/
			wait_for_until(&marielle->ms, &margaux->ms, &dummy, 1, 1500);

			audio_stream_get_local_rtp_stats(marielle, &marielle_stats.rtp);
			audio_stream_get_local_rtp_stats(margaux, &margaux_stats.rtp);

			/* No packet loss is assumed */
			BC_ASSERT_EQUAL(marielle_stats.rtp.sent * 2, margaux_stats.rtp.recv, unsigned long long, "%llu");
		}

	} else {
		ms_warning("srtp not available, skiping...");
	}
	audio_stream_stop(marielle);
	audio_stream_stop(margaux);
	rtp_profile_destroy(profile);

	if (!change_ssrc & !encryption_mandatory) {
		BC_ASSERT_EQUAL(ms_audio_diff(hello_file, recorded_file, &similar, &audio_cmp_params, NULL, NULL), 0, int,
		                "%d");
		BC_ASSERT_GREATER(similar, threshold, double, "%f");
		BC_ASSERT_LOWER(similar, 1.0, double, "%f");
	}

	unlink(recorded_file);
	free(recorded_file);
	free(hello_file);
}

static void encrypted_audio_stream(void) {
	encrypted_audio_stream_base(FALSE, FALSE, FALSE, TRUE, FALSE, MS_AES_128_SHA1_32);
	encrypted_audio_stream_base(FALSE, FALSE, FALSE, TRUE, FALSE, MS_AES_128_SHA1_80);
	encrypted_audio_stream_base(FALSE, FALSE, FALSE, TRUE, FALSE, MS_AES_256_SHA1_32);
	encrypted_audio_stream_base(FALSE, FALSE, FALSE, TRUE, FALSE, MS_AES_256_SHA1_80);
	encrypted_audio_stream_base(FALSE, FALSE, FALSE, TRUE, FALSE, MS_AEAD_AES_128_GCM);
	encrypted_audio_stream_base(FALSE, FALSE, FALSE, TRUE, FALSE, MS_AEAD_AES_256_GCM);
}

static void encrypted_audio_stream_with_2_srtp_stream(void) {
	encrypted_audio_stream_base(FALSE, FALSE, TRUE, TRUE, FALSE, MS_AES_128_SHA1_32);
	encrypted_audio_stream_base(FALSE, FALSE, TRUE, TRUE, FALSE, MS_AES_128_SHA1_80);
	encrypted_audio_stream_base(FALSE, FALSE, TRUE, TRUE, FALSE, MS_AES_256_SHA1_32);
	encrypted_audio_stream_base(FALSE, FALSE, TRUE, TRUE, FALSE, MS_AES_256_SHA1_80);
	encrypted_audio_stream_base(FALSE, FALSE, TRUE, TRUE, FALSE, MS_AEAD_AES_128_GCM);
	encrypted_audio_stream_base(FALSE, FALSE, TRUE, TRUE, FALSE, MS_AEAD_AES_256_GCM);
}

static void encrypted_audio_stream_with_2_srtp_stream_recv_first(void) {
	encrypted_audio_stream_base(FALSE, FALSE, TRUE, FALSE, FALSE, MS_AES_128_SHA1_32);
}

static void encrypted_audio_stream_with_key_change(void) {
	encrypted_audio_stream_base(FALSE, TRUE, FALSE, TRUE, FALSE, MS_AES_128_SHA1_32);
}

static void encrypted_audio_stream_with_ssrc_change(void) {
	encrypted_audio_stream_base(TRUE, FALSE, FALSE, TRUE, FALSE, MS_AES_128_SHA1_32);
}
static void encrypted_audio_stream_encryption_mandatory(void) {
	encrypted_audio_stream_base(FALSE, FALSE, TRUE, TRUE, TRUE, MS_AES_128_SHA1_32);
}

static void encrypted_audio_stream_with_key_change_encryption_mandatory(void) {
	encrypted_audio_stream_base(FALSE, TRUE, FALSE, TRUE, TRUE, MS_AES_128_SHA1_32);
}

static void codec_change_for_audio_stream(void) {
	AudioStream *marielle = audio_stream_new2(_factory, MARIELLE_IP, MARIELLE_RTP_PORT, MARIELLE_RTCP_PORT);
	stats_t marielle_stats;
	AudioStream *margaux = audio_stream_new2(_factory, MARGAUX_IP, MARGAUX_RTP_PORT, MARGAUX_RTCP_PORT);
	stats_t margaux_stats;
	RtpProfile *profile = rtp_profile_new("default profile");
	char *hello_file = bc_tester_res(HELLO_8K_1S_FILE);
	char *random_filename = ms_tester_get_random_filename(RECORDED_8K_1S_FILE, ".wav");
	char *recorded_file = bc_tester_file(random_filename);
	bctbx_free(random_filename);
	uint64_t marielle_rtp_sent = 0;
	int dummy = 0;

	reset_stats(&marielle_stats);
	reset_stats(&margaux_stats);

	rtp_profile_set_payload(profile, 0, &payload_type_pcmu8000);
	rtp_profile_set_payload(profile, 8, &payload_type_pcma8000);

	BC_ASSERT_EQUAL(audio_stream_start_full(margaux, profile, MARIELLE_IP, MARIELLE_RTP_PORT, MARIELLE_IP,
	                                        MARIELLE_RTCP_PORT, 0, 50, NULL, recorded_file, NULL, NULL, 0),
	                0, int, "%d");

	BC_ASSERT_EQUAL(audio_stream_start_full(marielle, profile, MARGAUX_IP, MARGAUX_RTP_PORT, MARGAUX_IP,
	                                        MARGAUX_RTCP_PORT, 0, 50, hello_file, NULL, NULL, NULL, 0),
	                0, int, "%d");

	ms_filter_add_notify_callback(marielle->soundread, notify_cb, &marielle_stats, TRUE);

	BC_ASSERT_TRUE(wait_for_until(&marielle->ms, &margaux->ms, &marielle_stats.number_of_EndOfFile, 1, 12000));
	audio_stream_play(marielle, NULL);

	/*make sure packets can cross from sender to receiver*/
	wait_for_until(&marielle->ms, &margaux->ms, &dummy, 1, 1500);

	audio_stream_get_local_rtp_stats(marielle, &marielle_stats.rtp);
	audio_stream_get_local_rtp_stats(margaux, &margaux_stats.rtp);

	/* No packet loss is assumed */
	BC_ASSERT_EQUAL(marielle_stats.rtp.sent, margaux_stats.rtp.recv, unsigned long long, "%llu");
	marielle_rtp_sent = marielle_stats.rtp.sent;

	audio_stream_stop(marielle);
	reset_stats(&marielle_stats);
	reset_stats(&margaux_stats);
	marielle = audio_stream_new2(_factory, MARIELLE_IP, MARIELLE_RTP_PORT, MARIELLE_RTCP_PORT);
	BC_ASSERT_EQUAL(audio_stream_start_full(marielle, profile, MARGAUX_IP, MARGAUX_RTP_PORT, MARGAUX_IP,
	                                        MARGAUX_RTCP_PORT, 8, 50, hello_file, NULL, NULL, NULL, 0),
	                0, int, "%d");

	ms_filter_add_notify_callback(marielle->soundread, notify_cb, &marielle_stats, TRUE);

	BC_ASSERT_TRUE(wait_for_until(&marielle->ms, &margaux->ms, &marielle_stats.number_of_EndOfFile, 1, 12000));
	audio_stream_play(marielle, NULL);

	/*make sure packets can cross from sender to receiver*/
	wait_for_until(&marielle->ms, &margaux->ms, &dummy, 1, 1500);

	audio_stream_get_local_rtp_stats(marielle, &marielle_stats.rtp);
	audio_stream_get_local_rtp_stats(margaux, &margaux_stats.rtp);

	/* No packet loss is assumed */
	BC_ASSERT_EQUAL(marielle_stats.rtp.sent + marielle_rtp_sent, margaux_stats.rtp.recv, unsigned long long, "%llu");
	BC_ASSERT_EQUAL(strcasecmp(margaux->ms.decoder->desc->enc_fmt, "pcma"), 0, int, "%d");
	audio_stream_stop(marielle);
	audio_stream_stop(margaux);

	unlink(recorded_file);
	free(recorded_file);
	free(hello_file);
	rtp_profile_destroy(profile);
}

static void bitrate_feedback_for_audio_stream(bool_t use_goog_remb) {
	AudioStream *marielle = audio_stream_new2(_factory, MARIELLE_IP, MARIELLE_RTP_PORT, MARIELLE_RTCP_PORT);
	stats_t marielle_stats;
	AudioStream *margaux = audio_stream_new2(_factory, MARGAUX_IP, MARGAUX_RTP_PORT, MARGAUX_RTCP_PORT);
	stats_t margaux_stats;
	RtpProfile *profile = rtp_profile_new("default profile");
	RtpSession *marielle_session;
	RtpSession *margaux_session;
	char *hello_file = bc_tester_res(HELLO_8K_1S_FILE);
	int dummy = 0;

	reset_stats(&marielle_stats);
	reset_stats(&margaux_stats);

	rtp_profile_set_payload(profile, 0, &payload_type_pcmu8000);

	/* Activate AVPF and TMBRR. */
	payload_type_set_flag(&payload_type_pcmu8000, PAYLOAD_TYPE_RTCP_FEEDBACK_ENABLED);
	marielle_session = audio_stream_get_rtp_session(marielle);

	if (use_goog_remb) {
		rtp_session_enable_avpf_feature(marielle_session, ORTP_AVPF_FEATURE_GOOG_REMB, TRUE);
	} else {
		rtp_session_enable_avpf_feature(marielle_session, ORTP_AVPF_FEATURE_TMMBR, TRUE);
	}

	marielle_stats.q = ortp_ev_queue_new();
	rtp_session_register_event_queue(ms_media_stream_sessions_get_rtp_session(marielle->ms.sessions), marielle_stats.q);
	margaux_session = audio_stream_get_rtp_session(margaux);

	if (use_goog_remb) {
		rtp_session_enable_avpf_feature(margaux_session, ORTP_AVPF_FEATURE_GOOG_REMB, TRUE);
	} else {
		rtp_session_enable_avpf_feature(margaux_session, ORTP_AVPF_FEATURE_TMMBR, TRUE);
	}

	margaux_stats.q = ortp_ev_queue_new();
	rtp_session_register_event_queue(ms_media_stream_sessions_get_rtp_session(margaux->ms.sessions), margaux_stats.q);

	BC_ASSERT_EQUAL(audio_stream_start_full(margaux, profile, MARIELLE_IP, MARIELLE_RTP_PORT, MARIELLE_IP,
	                                        MARIELLE_RTCP_PORT, 0, 50, hello_file, NULL, NULL, NULL, 0),
	                0, int, "%d");

	BC_ASSERT_EQUAL(audio_stream_start_full(marielle, profile, MARGAUX_IP, MARGAUX_RTP_PORT, MARGAUX_IP,
	                                        MARGAUX_RTCP_PORT, 0, 50, hello_file, NULL, NULL, NULL, 0),
	                0, int, "%d");

	ms_filter_add_notify_callback(margaux->soundread, notify_cb, &margaux_stats, TRUE);
	ms_filter_add_notify_callback(marielle->soundread, notify_cb, &marielle_stats, TRUE);

	/* Wait for 1s so that some RTP packets are exchanged before sending the TMMBR. */
	wait_for_until(&margaux->ms, &marielle->ms, &dummy, 1, 1500);

	if (use_goog_remb) {
		rtp_session_send_rtcp_fb_goog_remb(margaux_session, 100000);
		rtp_session_send_rtcp_fb_goog_remb(marielle_session, 200000);
	} else {
		rtp_session_send_rtcp_fb_tmmbr(margaux_session, 100000);
		rtp_session_send_rtcp_fb_tmmbr(marielle_session, 200000);
	}

	BC_ASSERT_TRUE(wait_for_until(&margaux->ms, &marielle->ms, &margaux_stats.number_of_EndOfFile, 1, 12000));
	BC_ASSERT_TRUE(wait_for_until(&marielle->ms, &margaux->ms, &marielle_stats.number_of_EndOfFile, 1, 12000));

	if (use_goog_remb) {
		BC_ASSERT_TRUE(wait_for_until_with_parse_events(&marielle->ms, &margaux->ms,
		                                                &marielle_stats.number_of_GOOG_REMB, 1, 100, event_queue_cb,
		                                                &marielle_stats, event_queue_cb, &margaux_stats));
		BC_ASSERT_TRUE(wait_for_until_with_parse_events(&margaux->ms, &marielle->ms, &margaux_stats.number_of_GOOG_REMB,
		                                                1, 100, event_queue_cb, &margaux_stats, event_queue_cb,
		                                                &marielle_stats));

		BC_ASSERT_EQUAL(marielle_stats.number_of_GOOG_REMB, 1, int, "%d");
		BC_ASSERT_EQUAL(margaux_stats.number_of_GOOG_REMB, 1, int, "%d");
	} else {
		BC_ASSERT_TRUE(wait_for_until_with_parse_events(&marielle->ms, &margaux->ms, &marielle_stats.number_of_TMMBR, 1,
		                                                100, event_queue_cb, &marielle_stats, event_queue_cb,
		                                                &margaux_stats));
		BC_ASSERT_TRUE(wait_for_until_with_parse_events(&margaux->ms, &marielle->ms, &margaux_stats.number_of_TMMBR, 1,
		                                                100, event_queue_cb, &margaux_stats, event_queue_cb,
		                                                &marielle_stats));

		BC_ASSERT_EQUAL(marielle_stats.number_of_TMMBR, 1, int, "%d");
		BC_ASSERT_EQUAL(margaux_stats.number_of_TMMBR, 1, int, "%d");
	}

	/*make sure packets can cross from sender to receiver*/
	wait_for_until(&marielle->ms, &margaux->ms, &dummy, 1, 1500);

	audio_stream_stop(marielle);
	audio_stream_stop(margaux);

	free(hello_file);
	ortp_ev_queue_destroy(marielle_stats.q);
	ortp_ev_queue_destroy(margaux_stats.q);
	rtp_profile_destroy(profile);
}

static void tmmbr_feedback_for_audio_stream(void) {
	bitrate_feedback_for_audio_stream(FALSE);
}

static void goog_remb_feedback_for_audio_stream(void) {
	bitrate_feedback_for_audio_stream(TRUE);
}

#if 0
static void audio_stream_dtmf(int codec_payload, int initial_bitrate,int target_bw, int max_recv_rtcp_packet) {
	stream_manager_t * marielle = stream_manager_new();
	stream_manager_t * margaux = stream_manager_new();
	int pause_time=0;

	OrtpNetworkSimulatorParams params={0};
	params.enabled=TRUE;
	params.loss_rate=0;
	params.max_bandwidth=target_bw;
	params.max_buffer_size=initial_bitrate;
	float recv_send_bw_ratio;
	int rtcp_interval = 1000;
	float marielle_send_bw;

	media_stream_enable_adaptive_bitrate_control(&marielle->stream->ms,TRUE);


	stream_manager_start(marielle,codec_payload, margaux->local_rtp,initial_bitrate,HELLO_16K_1S_FILE,NULL);
	ms_filter_call_method(marielle->stream->soundread,MS_FILE_PLAYER_LOOP,&pause_time);

	unlink("blibi.wav");
	stream_manager_start(margaux,codec_payload, marielle->local_rtp,-1,NULL,"blibi.wav");
	rtp_session_enable_network_simulation(margaux->stream->ms.session,&params);
	rtp_session_set_rtcp_report_interval(margaux->stream->ms.session, rtcp_interval);

	wait_for_until(&marielle->stream->ms,&margaux->stream->ms,&marielle->stats.number_of_EndOfFile,10,rtcp_interval*max_recv_rtcp_packet);

	marielle_send_bw=media_stream_get_up_bw(&marielle->stream->ms);
	recv_send_bw_ratio=params.max_bandwidth/marielle_send_bw;
	ms_message("marielle sent bw= [%f] , target was [%f] recv/send [%f]",marielle_send_bw,params.max_bandwidth,recv_send_bw_ratio);
	BC_ASSERT_TRUE(recv_send_bw_ratio>0.9);

	stream_manager_delete(marielle);
	stream_manager_delete(margaux);

}
#endif

static void symetric_rtp_with_wrong_addr(void) {
	basic_audio_stream_base_2(MARIELLE_IP, "10.10.10.10" /*dummy ip*/
	                          ,
	                          MARIELLE_RTP_PORT, MARGAUX_RTP_PORT, MARIELLE_RTCP_PORT, MARGAUX_RTCP_PORT

	                          ,
	                          MARGAUX_IP, MARIELLE_IP, MARGAUX_RTP_PORT, MARIELLE_RTP_PORT, MARGAUX_RTCP_PORT,
	                          MARIELLE_RTCP_PORT, 5, FALSE);
}

static void symetric_rtp_with_wrong_rtcp_port(void) {
	basic_audio_stream_base_2(MARIELLE_IP, MARGAUX_IP, MARIELLE_RTP_PORT, MARGAUX_RTP_PORT, MARIELLE_RTCP_PORT,
	                          MARGAUX_RTCP_PORT

	                          ,
	                          MARGAUX_IP, MARIELLE_IP, MARGAUX_RTP_PORT, MARIELLE_RTP_PORT, MARGAUX_RTCP_PORT,
	                          MARIELLE_RTCP_PORT + 10 /*dummy port*/
	                          ,
	                          5, FALSE);
}

static int
request_volumes(BCTBX_UNUSED(MSFilter *filter), rtp_audio_level_t **audio_levels, BCTBX_UNUSED(void *user_data)) {
	// Adding some test values
	*audio_levels = (rtp_audio_level_t *)ms_malloc0(20 * sizeof(rtp_audio_level_t));

	(*audio_levels)[0].csrc = 1;
	(*audio_levels)[0].dbov = -5;
	(*audio_levels)[1].csrc = 2;
	(*audio_levels)[1].dbov = -15;
	(*audio_levels)[2].csrc = 3;
	(*audio_levels)[2].dbov = -127;

	for (int i = 3; i < 20; i++) {
		(*audio_levels)[i].csrc = i + 1;
		(*audio_levels)[i].dbov = -5;
	}

	return 20;
}

static void participants_volumes_in_audio_stream(void) {
	AudioStream *marielle = audio_stream_new2(_factory, MARIELLE_IP, MARIELLE_RTP_PORT, MARIELLE_RTCP_PORT);
	stats_t marielle_stats;
	AudioStream *margaux = audio_stream_new2(_factory, MARGAUX_IP, MARGAUX_RTP_PORT, MARGAUX_RTCP_PORT);
	stats_t margaux_stats;
	RtpProfile *profile = rtp_profile_new("default profile");
	char *hello_file = bc_tester_res(HELLO_8K_1S_FILE);
	int dummy = 0;
	MSFilterRequestMixerToClientDataCb callback;

	reset_stats(&marielle_stats);
	reset_stats(&margaux_stats);

	rtp_profile_set_payload(profile, 0, &payload_type_pcmu8000);

	// Set callback and parameters for audio level indications
	audio_stream_set_mixer_to_client_extension_id(marielle, 3);
	audio_stream_set_mixer_to_client_extension_id(margaux, 3);
	callback.cb = request_volumes;
	callback.user_data = marielle;
	ms_filter_call_method(marielle->ms.rtpsend, MS_RTP_SEND_SET_MIXER_TO_CLIENT_DATA_REQUEST_CB, &callback);

	BC_ASSERT_EQUAL(audio_stream_start_full(margaux, profile, MARIELLE_IP, MARIELLE_RTP_PORT, MARIELLE_IP,
	                                        MARIELLE_RTCP_PORT, 0, 50, hello_file, NULL, NULL, NULL, 0),
	                0, int, "%d");

	BC_ASSERT_EQUAL(audio_stream_start_full(marielle, profile, MARGAUX_IP, MARGAUX_RTP_PORT, MARGAUX_IP,
	                                        MARGAUX_RTCP_PORT, 0, 50, hello_file, NULL, NULL, NULL, 0),
	                0, int, "%d");

	ms_filter_add_notify_callback(margaux->soundread, notify_cb, &margaux_stats, TRUE);
	ms_filter_add_notify_callback(marielle->soundread, notify_cb, &marielle_stats, TRUE);

	wait_for_until(&margaux->ms, &marielle->ms, &dummy, 1, 2000);

	BC_ASSERT_TRUE(wait_for_until(&margaux->ms, &marielle->ms, &margaux_stats.number_of_EndOfFile, 1, 12000));
	BC_ASSERT_TRUE(wait_for_until(&marielle->ms, &margaux->ms, &marielle_stats.number_of_EndOfFile, 1, 12000));

	/*make sure packets can cross from sender to receiver*/
	wait_for_until(&marielle->ms, &margaux->ms, &dummy, 1, 2000);

	// Check that mixer to client audio levels are received
	BC_ASSERT_EQUAL(audio_stream_get_participant_volume(margaux, 1), (int)ms_volume_dbov_to_dbm0(-5), int, "%d");
	BC_ASSERT_EQUAL(audio_stream_get_participant_volume(margaux, 2), (int)ms_volume_dbov_to_dbm0(-15), int, "%d");
	BC_ASSERT_EQUAL(audio_stream_get_participant_volume(margaux, 3), (int)ms_volume_dbov_to_dbm0(-127), int, "%d");
	BC_ASSERT_EQUAL(audio_stream_get_participant_volume(margaux, 50), AUDIOSTREAMVOLUMES_NOT_FOUND, int, "%d");

	BC_ASSERT_EQUAL(audio_stream_volumes_size(margaux->participants_volumes), 20, int, "%d");

	audio_stream_stop(marielle);
	audio_stream_stop(margaux);

	free(hello_file);
	rtp_profile_destroy(profile);
}

static void double_encrypted_audio_stream_base(bool_t set_both_send_recv_key,
                                               bool_t encryption_mandatory,
                                               bool_t participant_volume,
                                               MSCryptoSuite outer_suite,
                                               MSCryptoSuite inner_suite) {
	if (!ms_srtp_supported()) {
		ms_warning("srtp not available, skiping...");
		return;
	}

	AudioStream *marielle = audio_stream_new(_factory, MARIELLE_RTP_PORT, MARIELLE_RTCP_PORT, FALSE);
	AudioStream *margaux = audio_stream_new(_factory, MARGAUX_RTP_PORT, MARGAUX_RTCP_PORT, FALSE);
	RtpProfile *profile = rtp_profile_new("default profile");
	char *hello_file = bc_tester_res(HELLO_8K_1S_FILE);
	char *random_filename = ms_tester_get_random_filename(RECORDED_8K_1S_FILE, ".wav");
	char *recorded_file = bc_tester_file(random_filename);
	bctbx_free(random_filename);
	MSFilterRequestMixerToClientDataCb callback;
	stats_t marielle_stats;
	stats_t margaux_stats;
	int dummy = 0;
	uint64_t number_of_dropped_packets = 0;

	const MSAudioDiffParams audio_cmp_params = {10, 200};
	double similar = 0.0;
	const double threshold = 0.9;

	const char *aes_128_bits_marielle_outer_key = "d0RmdmcmVCspeEc3QGZiNWpVLFJhQX1cfHAwJSoj";
	const char *aes_128_bits_marielle_inner_key = "eCYF4nYyCvmCpFWjUeDaxI2GWp2BzCRlIPfg52Te";
	const char *aes_128_bits_margaux_outer_key = "6jCLmtRkVW9E/BUuJtYj/R2z6+4iEe06/DWohQ9F";
	const char *aes_128_bits_margaux_inner_key = "0JygkVbNRoV8wLWoRuhiCxGDB9pOXGdoLl0P5EgJ";

	const char *aes_256_bits_marielle_outer_key = "nJNTwiMkyAu8zs0MWUiSQbnBL4M+xkWTYgrVLR2eFwZyO+ca2UqBy2Uh9pVRbA==";
	const char *aes_256_bits_marielle_inner_key = "N3vq6TMfvtyYpqGaEi9vAHMCzgWJvaD1PIfwEYtdEgI2ACezZo2vpOdV2YWEcQ==";
	const char *aes_256_bits_margaux_outer_key = "UKg69sFLbrA7d0hEVKMtT83R3GR3sjhE0XMqNBbQ+axoDWMP5dQNfjNuSQQHbw==";
	const char *aes_256_bits_margaux_inner_key = "DC6KLSR24psh1zLjbA045mTnA7e7XHqST7Ob0oIUVp1ZeYsawaO1bbkkzrR+NQ==";

	const char *aes_gcm_128_bits_marielle_outer_key = "bkTcxXe9N3/vHKKiqQAqmL0qJ+CSiWRat/Tadg==";
	const char *aes_gcm_128_bits_marielle_inner_key = "MPKEi1/zHMH9osL2FIxUH/r3BiPjgS/LWIiTPA==";
	const char *aes_gcm_128_bits_margaux_outer_key = "Ya+BvAxQUqPer3X/AF4gDJUT4pVjbYc6O+u1pg==";
	const char *aes_gcm_128_bits_margaux_inner_key = "bkTcxXe9N3/vHKKiqQAqmL0qJ+CSiWRat/Tadg==";

	const char *aes_gcm_256_bits_marielle_outer_key = "WpvA7zUhbhJ2i1ui2nOX43QjrOwCGBkaCPtjnphQKwv/L+GdscAKGQWzG/c=";
	const char *aes_gcm_256_bits_marielle_inner_key = "J74fLdR6tp6EwJVgWjtcGufB7GcR64kAHbIbZyGKVq62acCZmx4mNNLIkus=";
	const char *aes_gcm_256_bits_margaux_outer_key = "PtyD6l92cGR643om/5dEIGirCCxPeL9/LJF7PaFMoMocqMrz73CO0Fz7L20=";
	const char *aes_gcm_256_bits_margaux_inner_key = "WpvA7zUhbhJ2i1ui2nOX43QjrOwCGBkaCPtjnphQKwv/L+GdscAKGQWzG/c=";

	const char *outer_send_key = NULL;
	const char *inner_send_key = NULL;
	const char *outer_recv_key = NULL;
	const char *inner_recv_key = NULL;

	ms_media_stream_sessions_set_encryption_mandatory(marielle->ms.sessions, encryption_mandatory);

	switch (outer_suite) {
		case MS_AES_128_SHA1_32:
		case MS_AES_128_SHA1_80:
			outer_send_key = aes_128_bits_marielle_outer_key;
			outer_recv_key = aes_128_bits_margaux_outer_key;
			break;
		case MS_AES_256_SHA1_32:
		case MS_AES_256_SHA1_80:
		case MS_AES_CM_256_SHA1_80:
			outer_send_key = aes_256_bits_marielle_outer_key;
			outer_recv_key = aes_256_bits_margaux_outer_key;
			break;
		case MS_AEAD_AES_128_GCM:
			outer_send_key = aes_gcm_128_bits_marielle_outer_key;
			outer_recv_key = aes_gcm_128_bits_margaux_outer_key;
			break;
		case MS_AEAD_AES_256_GCM:
			outer_send_key = aes_gcm_256_bits_marielle_outer_key;
			outer_recv_key = aes_gcm_256_bits_margaux_outer_key;
			break;
		default:
			BC_FAIL("Unsupported suite");
			return;
	}

	switch (inner_suite) {
		case MS_AES_128_SHA1_32:
		case MS_AES_128_SHA1_80:
			inner_send_key = aes_128_bits_marielle_inner_key;
			inner_recv_key = aes_128_bits_margaux_inner_key;
			break;
		case MS_AES_256_SHA1_32:
		case MS_AES_256_SHA1_80:
		case MS_AES_CM_256_SHA1_80:
			inner_send_key = aes_256_bits_marielle_inner_key;
			inner_recv_key = aes_256_bits_margaux_inner_key;
			break;
		case MS_AEAD_AES_128_GCM:
			inner_send_key = aes_gcm_128_bits_marielle_inner_key;
			inner_recv_key = aes_gcm_128_bits_margaux_inner_key;
			break;
		case MS_AEAD_AES_256_GCM:
			inner_send_key = aes_gcm_256_bits_marielle_inner_key;
			inner_recv_key = aes_gcm_256_bits_margaux_inner_key;
			break;
		default:
			BC_FAIL("Unsupported suite");
			return;
	}

	reset_stats(&marielle_stats);
	reset_stats(&margaux_stats);

	rtp_profile_set_payload(profile, 0, &payload_type_pcmu8000);

	// Set callback and parameters for audio level indications
	if (participant_volume) {
		audio_stream_set_mixer_to_client_extension_id(marielle, 3);
		audio_stream_set_mixer_to_client_extension_id(margaux, 3);
		callback.cb = request_volumes;
		callback.user_data = marielle;
		ms_filter_call_method(marielle->ms.rtpsend, MS_RTP_SEND_SET_MIXER_TO_CLIENT_DATA_REQUEST_CB, &callback);
	}

	BC_ASSERT_EQUAL(audio_stream_start_full(margaux, profile, MARIELLE_IP, MARIELLE_RTP_PORT, MARIELLE_IP,
	                                        MARIELLE_RTCP_PORT, 0, 50, NULL, recorded_file, NULL, NULL, 0),
	                0, int, "%d");

	BC_ASSERT_EQUAL(audio_stream_start_full(marielle, profile, MARGAUX_IP, MARGAUX_RTP_PORT, MARGAUX_IP,
	                                        MARGAUX_RTCP_PORT, 0, 50, hello_file, NULL, NULL, NULL, 0),
	                0, int, "%d");

	if (encryption_mandatory) {
		/*wait a bit to make sure packets are discarded*/
		wait_for_until(&marielle->ms, &margaux->ms, &dummy, 1, 1500);
		audio_stream_get_local_rtp_stats(margaux, &margaux_stats.rtp);
		audio_stream_get_local_rtp_stats(marielle, &marielle_stats.rtp);
		BC_ASSERT_EQUAL(margaux_stats.rtp.recv, 0, unsigned long long, "%llu");
		number_of_dropped_packets = marielle_stats.rtp.packet_sent;
	}

	/* for testing purpose, inner keys are set with source ZRTP, even if it does not reflects the reality */
	BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_send_key_b64(marielle->ms.sessions, outer_suite, outer_send_key,
	                                                              MSSrtpKeySourceSDES) == 0);
	BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_inner_send_key_b64(marielle->ms.sessions, inner_suite,
	                                                                    inner_send_key, MSSrtpKeySourceZRTP) == 0);
	if (set_both_send_recv_key) {
		BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_send_key_b64(margaux->ms.sessions, outer_suite, outer_recv_key,
		                                                              MSSrtpKeySourceSDES) == 0);
		BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_inner_send_key_b64(margaux->ms.sessions, inner_suite,
		                                                                    inner_recv_key, MSSrtpKeySourceZRTP) == 0);
	}

	BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_recv_key_b64(margaux->ms.sessions, outer_suite, outer_send_key,
	                                                              MSSrtpKeySourceSDES) == 0);
	BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_inner_recv_key_b64(
	                   margaux->ms.sessions, inner_suite, inner_send_key, MSSrtpKeySourceZRTP,
	                   ms_media_stream_sessions_get_rtp_session(marielle->ms.sessions)->snd.ssrc) == 0);
	if (set_both_send_recv_key) {
		BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_recv_key_b64(marielle->ms.sessions, outer_suite,
		                                                              outer_recv_key, MSSrtpKeySourceSDES) == 0);
		BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_inner_recv_key_b64(
		                   marielle->ms.sessions, inner_suite, inner_recv_key, MSSrtpKeySourceZRTP,
		                   ms_media_stream_sessions_get_rtp_session(margaux->ms.sessions)->snd.ssrc) == 0);
	}

	if (set_both_send_recv_key) {
		wait_for_until(&marielle->ms, &margaux->ms, &dummy, 1, 1500);
		BC_ASSERT_TRUE(media_stream_secured((MediaStream *)marielle));
		BC_ASSERT_TRUE(media_stream_secured((MediaStream *)margaux));
		BC_ASSERT_TRUE(media_stream_get_srtp_key_source((MediaStream *)marielle, MediaStreamSendRecv, FALSE) ==
		               MSSrtpKeySourceSDES);
		BC_ASSERT_TRUE(media_stream_get_srtp_key_source((MediaStream *)margaux, MediaStreamSendRecv, FALSE) ==
		               MSSrtpKeySourceSDES);
		BC_ASSERT_TRUE(media_stream_get_srtp_key_source((MediaStream *)marielle, MediaStreamSendRecv, TRUE) ==
		               MSSrtpKeySourceZRTP);
		BC_ASSERT_TRUE(media_stream_get_srtp_key_source((MediaStream *)margaux, MediaStreamSendRecv, TRUE) ==
		               MSSrtpKeySourceZRTP);
		BC_ASSERT_TRUE(media_stream_get_srtp_crypto_suite((MediaStream *)marielle, MediaStreamSendRecv, FALSE) ==
		               outer_suite);
		BC_ASSERT_TRUE(media_stream_get_srtp_crypto_suite((MediaStream *)margaux, MediaStreamSendRecv, FALSE) ==
		               outer_suite);
		BC_ASSERT_TRUE(media_stream_get_srtp_crypto_suite((MediaStream *)marielle, MediaStreamSendRecv, TRUE) ==
		               inner_suite);
		BC_ASSERT_TRUE(media_stream_get_srtp_crypto_suite((MediaStream *)margaux, MediaStreamSendRecv, TRUE) ==
		               inner_suite);
	} else {
		BC_ASSERT_TRUE(media_stream_get_srtp_key_source((MediaStream *)marielle, MediaStreamSendOnly, FALSE) ==
		               MSSrtpKeySourceSDES);
		BC_ASSERT_TRUE(media_stream_get_srtp_key_source((MediaStream *)margaux, MediaStreamRecvOnly, FALSE) ==
		               MSSrtpKeySourceSDES);
		BC_ASSERT_TRUE(media_stream_get_srtp_key_source((MediaStream *)marielle, MediaStreamSendOnly, TRUE) ==
		               MSSrtpKeySourceZRTP);
		BC_ASSERT_TRUE(media_stream_get_srtp_key_source((MediaStream *)margaux, MediaStreamRecvOnly, TRUE) ==
		               MSSrtpKeySourceZRTP);
		BC_ASSERT_TRUE(media_stream_get_srtp_crypto_suite((MediaStream *)marielle, MediaStreamSendOnly, FALSE) ==
		               outer_suite);
		BC_ASSERT_TRUE(media_stream_get_srtp_crypto_suite((MediaStream *)margaux, MediaStreamRecvOnly, FALSE) ==
		               outer_suite);
		BC_ASSERT_TRUE(media_stream_get_srtp_crypto_suite((MediaStream *)marielle, MediaStreamSendOnly, TRUE) ==
		               inner_suite);
		BC_ASSERT_TRUE(media_stream_get_srtp_crypto_suite((MediaStream *)margaux, MediaStreamRecvOnly, TRUE) ==
		               inner_suite);
		BC_ASSERT_FALSE(media_stream_secured((MediaStream *)marielle));
		BC_ASSERT_FALSE(media_stream_secured((MediaStream *)margaux));
	}

	ms_filter_add_notify_callback(marielle->soundread, notify_cb, &marielle_stats, TRUE);
	BC_ASSERT_TRUE(wait_for_until(&marielle->ms, &margaux->ms, &marielle_stats.number_of_EndOfFile, 1, 12000));
	audio_stream_play(marielle, NULL);

	/*make sure packets can cross from sender to receiver*/
	wait_for_until(&marielle->ms, &margaux->ms, &dummy, 1, 1500);

	if (participant_volume) {
		BC_ASSERT_EQUAL(audio_stream_get_participant_volume(margaux, 1), (int)ms_volume_dbov_to_dbm0(-5), int, "%d");
		BC_ASSERT_EQUAL(audio_stream_get_participant_volume(margaux, 2), (int)ms_volume_dbov_to_dbm0(-15), int, "%d");
		BC_ASSERT_EQUAL(audio_stream_get_participant_volume(margaux, 3), (int)ms_volume_dbov_to_dbm0(-127), int, "%d");
	}

	audio_stream_get_local_rtp_stats(marielle, &marielle_stats.rtp);
	audio_stream_get_local_rtp_stats(margaux, &margaux_stats.rtp);

	/* No packet loss is assumed */
	BC_ASSERT_EQUAL(marielle_stats.rtp.packet_sent, margaux_stats.rtp.packet_recv + number_of_dropped_packets,
	                unsigned long long, "%llu");

	/* cleaning */
	audio_stream_stop(marielle);
	audio_stream_stop(margaux);
	rtp_profile_destroy(profile);

	/* compare audio files (only when encryption is not mandatory as in this case we might miss part of the file)*/
	if (!encryption_mandatory) {
		BC_ASSERT_EQUAL(ms_audio_diff(hello_file, recorded_file, &similar, &audio_cmp_params, NULL, NULL), 0, int,
		                "%d");
		BC_ASSERT_GREATER(similar, threshold, double, "%f");
		BC_ASSERT_LOWER(similar, 1.0, double, "%f");
	}

	unlink(recorded_file);
	free(recorded_file);
	free(hello_file);
}

static void double_encrypted_audio_stream(void) {
	double_encrypted_audio_stream_base(FALSE, FALSE, FALSE, MS_AES_128_SHA1_32, MS_AES_128_SHA1_32);
	double_encrypted_audio_stream_base(FALSE, FALSE, FALSE, MS_AES_128_SHA1_80, MS_AEAD_AES_256_GCM);
}

static void double_encrypted_audio_stream_both_streams(void) {
	double_encrypted_audio_stream_base(TRUE, FALSE, FALSE, MS_AES_256_SHA1_32, MS_AES_128_SHA1_80);
	double_encrypted_audio_stream_base(TRUE, FALSE, FALSE, MS_AEAD_AES_256_GCM, MS_AEAD_AES_256_GCM);
}

static void double_encrypted_audio_stream_encryption_mandatory(void) {
	double_encrypted_audio_stream_base(FALSE, TRUE, FALSE, MS_AES_128_SHA1_32, MS_AES_128_SHA1_32);
	double_encrypted_audio_stream_base(FALSE, TRUE, FALSE, MS_AES_128_SHA1_80, MS_AEAD_AES_256_GCM);
}

static void double_encrypted_audio_stream_with_participants_volumes(void) {
	double_encrypted_audio_stream_base(FALSE, FALSE, TRUE, MS_AES_128_SHA1_32, MS_AES_128_SHA1_32);
	double_encrypted_audio_stream_base(FALSE, FALSE, TRUE, MS_AES_128_SHA1_80, MS_AEAD_AES_256_GCM);
}

/* Marielle and Pauline audiostream aimed at Margaux, on the same port -> they are automatically bundled in reception */
static void multiple_audiostreams_to_bundled_base(MSCryptoSuite outer_suite, BCTBX_UNUSED(MSCryptoSuite inner_suite)) {
	if (!ms_srtp_supported()) {
		ms_warning("srtp not available, skiping...");
		return;
	}

	AudioStream *marielle = audio_stream_new(_factory, MARIELLE_RTP_PORT, MARIELLE_RTCP_PORT, FALSE);
	AudioStream *pauline = audio_stream_new(_factory, PAULINE_IN_RTP_PORT, PAULINE_IN_RTCP_PORT, FALSE);
	AudioStream *margaux = audio_stream_new(_factory, MARGAUX_RTP_PORT, MARGAUX_RTCP_PORT, FALSE);
	media_stream_set_log_tag(&marielle->ms, "marielle");
	media_stream_set_log_tag(&pauline->ms, "pauline");
	media_stream_set_log_tag(&margaux->ms, "margaux");
	media_stream_set_direction(&marielle->ms, MediaStreamSendOnly);
	media_stream_set_direction(&pauline->ms, MediaStreamSendOnly);
	media_stream_set_direction(&margaux->ms, MediaStreamRecvOnly);
	rtp_session_enable_rtcp_mux(ms_media_stream_sessions_get_rtp_session(marielle->ms.sessions), TRUE);
	rtp_session_enable_rtcp_mux(ms_media_stream_sessions_get_rtp_session(pauline->ms.sessions), TRUE);
	rtp_session_enable_rtcp_mux(ms_media_stream_sessions_get_rtp_session(margaux->ms.sessions), TRUE);
	rtp_session_set_symmetric_rtp(ms_media_stream_sessions_get_rtp_session(marielle->ms.sessions), FALSE);
	rtp_session_set_symmetric_rtp(ms_media_stream_sessions_get_rtp_session(pauline->ms.sessions), FALSE);
	rtp_session_set_symmetric_rtp(ms_media_stream_sessions_get_rtp_session(margaux->ms.sessions), FALSE);

	media_stream_enable_conference_local_mix(&margaux->ms, TRUE);
	RtpProfile *profile = rtp_profile_new("default profile");
	char *hello_file = bc_tester_res(HELLO_8K_FILE);
	char *arpeggio_file = bc_tester_res(ARPEGGIO_FILE);
	char *random_filename = ms_tester_get_random_filename(RECORDED_8K_1S_FILE, ".wav");
	char *recorded_file = bc_tester_file(random_filename);
	bctbx_free(random_filename);
	stats_t marielle_stats;
	stats_t margaux_stats;
	stats_t pauline_stats;
	MSMediaStreamSessions *marielle_sessions = ms_media_stream_sessions_ref(marielle->ms.sessions);
	MSMediaStreamSessions *pauline_sessions = ms_media_stream_sessions_ref(pauline->ms.sessions);
	MSMediaStreamSessions *margaux_sessions = ms_media_stream_sessions_ref(margaux->ms.sessions);

	bctbx_list_t *audiostreams = bctbx_list_new(marielle);
	audiostreams = bctbx_list_append(audiostreams, pauline);
	audiostreams = bctbx_list_append(audiostreams, margaux);
	int dummy = 0;

	/* sessions are in a bundle (even if we have only one session) for each one
	 * they all use the same MID */
	RtpBundle *rtpBundle_margaux = rtp_bundle_new();
	rtp_bundle_add_session(rtpBundle_margaux, "as", ms_media_stream_sessions_get_rtp_session(margaux->ms.sessions));
	/* the sending ones are using a bundle just to insert the corred MID */
	RtpBundle *rtpBundle_marielle = rtp_bundle_new();
	rtp_bundle_add_session(rtpBundle_marielle, "as", ms_media_stream_sessions_get_rtp_session(marielle->ms.sessions));
	RtpBundle *rtpBundle_pauline = rtp_bundle_new();
	rtp_bundle_add_session(rtpBundle_pauline, "as", ms_media_stream_sessions_get_rtp_session(pauline->ms.sessions));

	ortp_message("margaux RtpBundle=%p", rtpBundle_margaux);
	ortp_message("pauline RtpBundle=%p", rtpBundle_pauline);
	ortp_message("marielle RtpBundle=%p", rtpBundle_marielle);

	const char *aes_128_bits_marielle_outer_key = "d0RmdmcmVCspeEc3QGZiNWpVLFJhQX1cfHAwJSoj";

	const char *aes_256_bits_marielle_outer_key = "nJNTwiMkyAu8zs0MWUiSQbnBL4M+xkWTYgrVLR2eFwZyO+ca2UqBy2Uh9pVRbA==";

	const char *aes_gcm_128_bits_marielle_outer_key = "bkTcxXe9N3/vHKKiqQAqmL0qJ+CSiWRat/Tadg==";

	const char *aes_gcm_256_bits_marielle_outer_key = "WpvA7zUhbhJ2i1ui2nOX43QjrOwCGBkaCPtjnphQKwv/L+GdscAKGQWzG/c=";

	const char *outer_send_key = NULL;

	switch (outer_suite) {
		case MS_AES_128_SHA1_32:
		case MS_AES_128_SHA1_80:
			outer_send_key = aes_128_bits_marielle_outer_key;
			break;
		case MS_AES_256_SHA1_32:
		case MS_AES_256_SHA1_80:
		case MS_AES_CM_256_SHA1_80:
			outer_send_key = aes_256_bits_marielle_outer_key;
			break;
		case MS_AEAD_AES_128_GCM:
			outer_send_key = aes_gcm_128_bits_marielle_outer_key;
			break;
		case MS_AEAD_AES_256_GCM:
			outer_send_key = aes_gcm_256_bits_marielle_outer_key;
			break;
		default:
			BC_FAIL("Unsupported suite");
			return;
	}

	reset_stats(&marielle_stats);
	reset_stats(&margaux_stats);
	reset_stats(&pauline_stats);

	rtp_profile_set_payload(profile, 0, &payload_type_pcmu8000);

	/* marielle and pauline use the SRTP key (but they do not share SSRC so stream are actually encrypted with different
	 * keys) */
	BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_send_key_b64(marielle->ms.sessions, outer_suite, outer_send_key,
	                                                              MSSrtpKeySourceSDES) == 0);
	BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_send_key_b64(pauline->ms.sessions, outer_suite, outer_send_key,
	                                                              MSSrtpKeySourceSDES) == 0);

	BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_recv_key_b64(margaux->ms.sessions, outer_suite, outer_send_key,
	                                                              MSSrtpKeySourceSDES) == 0);

	/* start all streams, margaux first as she is in recv only */

	BC_ASSERT_EQUAL(audio_stream_start_full(margaux, profile, PAULINE_IP, PAULINE_IN_RTP_PORT, PAULINE_IP,
	                                        PAULINE_IN_RTP_PORT, 0, 50, NULL, recorded_file, NULL, NULL, 0),
	                0, int, "%d");

	BC_ASSERT_EQUAL(audio_stream_start_full(marielle, profile, MARGAUX_IP, MARGAUX_RTP_PORT, MARGAUX_IP,
	                                        MARGAUX_RTP_PORT, 0, 50, hello_file, NULL, NULL, NULL, 0),
	                0, int, "%d");
	ms_usleep(500000);
	BC_ASSERT_EQUAL(audio_stream_start_full(pauline, profile, MARGAUX_IP, MARGAUX_RTP_PORT, MARGAUX_IP,
	                                        MARGAUX_RTP_PORT, 0, 50, arpeggio_file, NULL, NULL, NULL, 0),
	                0, int, "%d");

	ms_filter_add_notify_callback(marielle->soundread, notify_cb, &marielle_stats, TRUE);
	ms_filter_add_notify_callback(pauline->soundread, notify_cb, &pauline_stats, TRUE);

	/* check streams are encrypted */
	BC_ASSERT_TRUE(media_stream_get_srtp_key_source((MediaStream *)marielle, MediaStreamSendOnly, FALSE) ==
	               MSSrtpKeySourceSDES);
	BC_ASSERT_TRUE(media_stream_get_srtp_key_source((MediaStream *)pauline, MediaStreamSendOnly, FALSE) ==
	               MSSrtpKeySourceSDES);
	BC_ASSERT_TRUE(media_stream_get_srtp_key_source((MediaStream *)margaux, MediaStreamRecvOnly, FALSE) ==
	               MSSrtpKeySourceSDES);
	BC_ASSERT_TRUE(media_stream_get_srtp_crypto_suite((MediaStream *)marielle, MediaStreamSendOnly, FALSE) ==
	               outer_suite);
	BC_ASSERT_TRUE(media_stream_get_srtp_crypto_suite((MediaStream *)pauline, MediaStreamSendOnly, FALSE) ==
	               outer_suite);
	BC_ASSERT_TRUE(media_stream_get_srtp_crypto_suite((MediaStream *)margaux, MediaStreamRecvOnly, FALSE) ==
	               outer_suite);
	BC_ASSERT_TRUE(media_stream_secured((MediaStream *)marielle));
	BC_ASSERT_TRUE(media_stream_secured((MediaStream *)pauline));
	BC_ASSERT_TRUE(media_stream_secured((MediaStream *)margaux));

	/* Marielle audio file is longer, so pauline should end first -> not really a problem anyway */
	BC_ASSERT_TRUE(wait_for_list(audiostreams, &pauline_stats.number_of_EndOfFile, 1, 15000));
	audio_stream_play(pauline, NULL);
	BC_ASSERT_TRUE(wait_for_list(audiostreams, &marielle_stats.number_of_EndOfFile, 1, 15000));
	audio_stream_play(marielle, NULL);

	/*make sure packets can cross from sender to receiver*/
	wait_for_list(audiostreams, &dummy, 1, 1500);

	audio_stream_get_local_rtp_stats(marielle, &marielle_stats.rtp);
	audio_stream_get_local_rtp_stats(pauline, &pauline_stats.rtp);
	audio_stream_get_local_rtp_stats(margaux, &margaux_stats.rtp);

	ms_message("Stopping marielle");
	audio_stream_stop(marielle);
	ms_message("Stopping pauline");
	audio_stream_stop(pauline);
	ms_message("Stopping margaux");
	audio_stream_stop(margaux);

	/* No packet loss is assumed */
	/* sums packets received by margaux on the main session and the one added on discovery */
	uint64_t margaux_received_packets = margaux_stats.rtp.packet_recv; // main session
	uint64_t margaux_received_rtcp_packets = margaux_stats.rtp.recv_rtcp_packets;
	ms_message("Margaux primary session received RTCP packets: %i", (int)margaux_received_rtcp_packets);
	const bctbx_list_t *it;
	for (it = ms_media_stream_sessions_get_auxiliary_sessions(margaux_sessions); it != NULL; it = it->next) {
		RtpSession *s = (RtpSession *)it->data;
		margaux_received_packets += rtp_session_get_stats(s)->packet_recv;
	}
	BC_ASSERT_EQUAL(marielle_stats.rtp.packet_sent + pauline_stats.rtp.packet_sent, margaux_received_packets,
	                unsigned long long, "%llu");

	/*check RTCP too: margaux shall have received RTCP packets */
	for (it = ms_media_stream_sessions_get_auxiliary_sessions(margaux_sessions); it != NULL; it = it->next) {
		RtpSession *s = (RtpSession *)it->data;
		ms_message("Margaux auxillary session received RTCP packets: %i",
		           (int)rtp_session_get_stats(s)->recv_rtcp_packets);
		margaux_received_rtcp_packets += rtp_session_get_stats(s)->recv_rtcp_packets;
	}
	BC_ASSERT_GREATER_STRICT(margaux_received_rtcp_packets, 0, unsigned long long, "%llu");
	BC_ASSERT_GREATER_STRICT(marielle_stats.rtp.sent_rtcp_packets, 0, unsigned long long, "%llu");
	BC_ASSERT_GREATER_STRICT(pauline_stats.rtp.sent_rtcp_packets, 0, unsigned long long, "%llu");
	/* Both marielle and pauline are sending to margaux, however RTCP message can't be sent them back to both of them.
	 * This is the limitation of this test, such limitation being unexistant when packets are centralized
	 * through a SFU engine.
	 * As a result, Pauline receives RTCP packets from Margaux for the RTP stream it receives from by Marielle, which
	 * generates errors like "Rctp msg (201) ssrc=3404549401 does not correspond to any sessions" . Marielle does not
	 * receive any RTCP packets.
	 */
	// BC_ASSERT_GREATER_STRICT(marielle_stats.rtp.recv_rtcp_packets, 0, int, "%i");
	BC_ASSERT_GREATER_STRICT(pauline_stats.rtp.recv_rtcp_packets, 0, unsigned long long, "%llu");
	/* The RtpBundle cuts RTCP compound packets in several unitary RTCP packets (SR or RR + SDES).
	 * This the reason why Margaux receives twice more packets than Marielle and Pauline actually did send.
	 */
	BC_ASSERT_EQUAL(marielle_stats.rtp.sent_rtcp_packets + pauline_stats.rtp.sent_rtcp_packets,
	                margaux_received_rtcp_packets, unsigned long long, "%llu");

	ms_media_stream_sessions_unref(marielle_sessions);
	ms_media_stream_sessions_unref(margaux_sessions);
	ms_media_stream_sessions_unref(pauline_sessions);
	rtp_profile_destroy(profile);
	bctbx_list_free(audiostreams);

	/* cleaning */
	rtp_bundle_delete(rtpBundle_margaux);
	rtp_bundle_delete(rtpBundle_marielle);
	rtp_bundle_delete(rtpBundle_pauline);

	// unlink(recorded_file);
	free(recorded_file);
	free(hello_file);
	free(arpeggio_file);
}

static void multiple_audiostreams_auto_bundled(void) {
	multiple_audiostreams_to_bundled_base(MS_AES_128_SHA1_80, MS_AEAD_AES_256_GCM);
}

static void double_encrypted_rtp_relay_audio_stream_base(bool_t encryption_mandatory,
                                                         bool_t participant_volume,
                                                         bool_t use_ekt,
                                                         MSCryptoSuite outer_suite,
                                                         MSCryptoSuite inner_suite) {
	if (!ms_srtp_supported()) {
		ms_warning("srtp not available, skiping...");
		return;
	}

	AudioStream *marielle = audio_stream_new(_factory, MARIELLE_RTP_PORT, MARIELLE_RTCP_PORT, FALSE);
	AudioStream *margaux = audio_stream_new(_factory, MARGAUX_RTP_PORT, MARGAUX_RTCP_PORT, FALSE);

	RtpProfile *profile = rtp_profile_new("default profile");
	char *hello_file = bc_tester_res(HELLO_8K_1S_FILE);
	char *random_filename = ms_tester_get_random_filename(RECORDED_8K_1S_FILE, ".wav");
	char *recorded_file = bc_tester_file(random_filename);
	bctbx_free(random_filename);
	MSFilterRequestMixerToClientDataCb callback;
	stats_t marielle_stats;
	stats_t margaux_stats;
	int dummy = 0;
	uint64_t number_of_dropped_packets = 0;

	const MSAudioDiffParams audio_cmp_params = {10, 200};
	double similar = 0.0;
	const double threshold = 0.85;

	const char *aes_128_bits_marielle_outer_key = "d0RmdmcmVCspeEc3QGZiNWpVLFJhQX1cfHAwJSoj";
	const char *aes_128_bits_marielle_inner_key = "eCYF4nYyCvmCpFWjUeDaxI2GWp2BzCRlIPfg52Te";
	const char *aes_128_bits_pauline_outer_key = "6jCLmtRkVW9E/BUuJtYj/R2z6+4iEe06/DWohQ9F";

	const char *aes_256_bits_marielle_outer_key = "nJNTwiMkyAu8zs0MWUiSQbnBL4M+xkWTYgrVLR2eFwZyO+ca2UqBy2Uh9pVRbA==";
	const char *aes_256_bits_marielle_inner_key = "N3vq6TMfvtyYpqGaEi9vAHMCzgWJvaD1PIfwEYtdEgI2ACezZo2vpOdV2YWEcQ==";
	const char *aes_256_bits_pauline_outer_key = "UKg69sFLbrA7d0hEVKMtT83R3GR3sjhE0XMqNBbQ+axoDWMP5dQNfjNuSQQHbw==";

	const char *aes_gcm_128_bits_marielle_outer_key = "bkTcxXe9N3/vHKKiqQAqmL0qJ+CSiWRat/Tadg==";
	const char *aes_gcm_128_bits_marielle_inner_key = "MPKEi1/zHMH9osL2FIxUH/r3BiPjgS/LWIiTPA==";
	const char *aes_gcm_128_bits_pauline_outer_key = "Ya+BvAxQUqPer3X/AF4gDJUT4pVjbYc6O+u1pg==";

	const char *aes_gcm_256_bits_marielle_outer_key = "WpvA7zUhbhJ2i1ui2nOX43QjrOwCGBkaCPtjnphQKwv/L+GdscAKGQWzG/c=";
	const char *aes_gcm_256_bits_marielle_inner_key = "J74fLdR6tp6EwJVgWjtcGufB7GcR64kAHbIbZyGKVq62acCZmx4mNNLIkus=";
	const char *aes_gcm_256_bits_pauline_outer_key = "PtyD6l92cGR643om/5dEIGirCCxPeL9/LJF7PaFMoMocqMrz73CO0Fz7L20=";

	const char *outer_key = NULL;
	const char *outer_relay_key = NULL;
	const char *inner_key = NULL;

	ms_media_stream_sessions_set_encryption_mandatory(marielle->ms.sessions, encryption_mandatory);

	switch (outer_suite) {
		case MS_AES_128_SHA1_32:
		case MS_AES_128_SHA1_80:
			outer_key = aes_128_bits_marielle_outer_key;
			outer_relay_key = aes_128_bits_pauline_outer_key;
			break;
		case MS_AES_256_SHA1_32:
		case MS_AES_256_SHA1_80:
		case MS_AES_CM_256_SHA1_80:
			outer_key = aes_256_bits_marielle_outer_key;
			outer_relay_key = aes_256_bits_pauline_outer_key;
			break;
		case MS_AEAD_AES_128_GCM:
			outer_key = aes_gcm_128_bits_marielle_outer_key;
			outer_relay_key = aes_gcm_128_bits_pauline_outer_key;
			break;
		case MS_AEAD_AES_256_GCM:
			outer_key = aes_gcm_256_bits_marielle_outer_key;
			outer_relay_key = aes_gcm_256_bits_pauline_outer_key;
			break;
		default:
			BC_FAIL("Unsupported suite");
			return;
	}

	switch (inner_suite) {
		case MS_AES_128_SHA1_32:
		case MS_AES_128_SHA1_80:
			inner_key = aes_128_bits_marielle_inner_key;
			break;
		case MS_AES_256_SHA1_32:
		case MS_AES_256_SHA1_80:
		case MS_AES_CM_256_SHA1_80:
			inner_key = aes_256_bits_marielle_inner_key;
			break;
		case MS_AEAD_AES_128_GCM:
			inner_key = aes_gcm_128_bits_marielle_inner_key;
			break;
		case MS_AEAD_AES_256_GCM:
			inner_key = aes_gcm_256_bits_marielle_inner_key;
			break;
		default:
			BC_FAIL("Unsupported suite");
			return;
	}

	MSEKTParametersSet ekt_params;
	if (use_ekt) {
		uint8_t master_salt[14] = {
		    0x01, 0x10, 0x11, 0x04, 0x40, 0x44, 0x07,
		    0x70, 0x77, 0x0a, 0xa0, 0xaa, 0xf0, 0x0f}; // 14 bytes master salt even if we may end up using only 12 bytes
		// 32 bytes EKT key value even if we may endup using only 16
		uint8_t key_value[32] = {0x23, 0xd4, 0x19, 0x12, 0x7e, 0x85, 0xa3, 0x14, 0xa8, 0x47, 0x71,
		                         0x2d, 0x04, 0x3c, 0x31, 0x50, 0xad, 0x2d, 0x16, 0x97, 0xa1, 0x60,
		                         0x41, 0xe4, 0xc5, 0xec, 0x78, 0xc1, 0xdf, 0x99, 0xb8, 0xd9};
		MSEKTCipherType ekt_cipher = MS_EKT_CIPHERTYPE_AESKW128;
		if (inner_suite == MS_AES_256_SHA1_80 || inner_suite == MS_AES_256_SHA1_32 ||
		    inner_suite == MS_AEAD_AES_256_GCM) {
			ekt_cipher = MS_EKT_CIPHERTYPE_AESKW256;
		}
		ekt_params.ekt_cipher_type = ekt_cipher;
		ekt_params.ekt_srtp_crypto_suite = inner_suite;
		memcpy(ekt_params.ekt_key_value, key_value, 32);
		memcpy(ekt_params.ekt_master_salt, master_salt, 14);
		ekt_params.ekt_spi = 0x1234;
		ekt_params.ekt_ttl = 0; // do not use ttl
	}

	reset_stats(&marielle_stats);
	reset_stats(&margaux_stats);

	rtp_profile_set_payload(profile, 121, &payload_type_pcmu8000);
	rtp_profile_set_payload(profile, 122, &payload_type_pcmu8000);

	// Set callback and parameters for audio level indications
	if (participant_volume) {
		audio_stream_set_mixer_to_client_extension_id(marielle, 3);
		audio_stream_set_mixer_to_client_extension_id(margaux, 3);
		callback.cb = request_volumes;
		callback.user_data = marielle;
		ms_filter_call_method(marielle->ms.rtpsend, MS_RTP_SEND_SET_MIXER_TO_CLIENT_DATA_REQUEST_CB, &callback);
	}

	/* Margaux is the final recipient, store received audio in he recorded_file, remote ip/port is useless */
	BC_ASSERT_EQUAL(audio_stream_start_full(margaux, profile, PAULINE_IP, PAULINE_OUT_RTP_PORT, PAULINE_IP,
	                                        PAULINE_OUT_RTCP_PORT, 122, 50, NULL, recorded_file, NULL, NULL, 0),
	                0, int, "%d");

	// create leg A rtp session - marielle - pauline
	RtpSession *rtpSession_legA = ms_create_duplex_rtp_session(PAULINE_IP, PAULINE_IN_RTP_PORT, PAULINE_IN_RTCP_PORT,
	                                                           ms_factory_get_mtu(_factory));
	rtp_session_set_profile(rtpSession_legA, profile);
	rtp_session_set_remote_addr_and_port(rtpSession_legA, MARIELLE_IP, MARIELLE_RTP_PORT, MARIELLE_RTCP_PORT);
	rtp_session_set_payload_type(rtpSession_legA, 121);
	rtp_session_enable_transfer_mode(rtpSession_legA, TRUE);
	rtp_session_enable_rtcp(rtpSession_legA, FALSE);
	MSMediaStreamSessions *sessions_legA = ms_media_stream_sessions_new();
	ms_media_stream_sessions_set_rtp_session(sessions_legA, rtpSession_legA);
	ms_media_stream_sessions_set_ticker(sessions_legA, ms_ticker_new());
	if (use_ekt) {
		ms_media_stream_sessions_set_ekt_mode(sessions_legA, MS_EKT_TRANSFER);
	} else {
		ms_media_stream_sessions_set_ekt_mode(sessions_legA, MS_EKT_DISABLED_WITH_TRANSFER);
	}

	MSFilter *rtpsend_legA = NULL;
	ms_tester_create_filter(&rtpsend_legA, MS_RTP_SEND_ID, _factory);
	MSFilter *rtprecv_legA = NULL;
	ms_tester_create_filter(&rtprecv_legA, MS_RTP_RECV_ID, _factory);
	ms_filter_call_method(rtpsend_legA, MS_RTP_SEND_SET_SESSION, rtpSession_legA);
	bool_t trueBool = TRUE;
	bool_t falseBool = FALSE;
	ms_filter_call_method(rtpsend_legA, MS_RTP_SEND_ENABLE_RTP_TRANSFER_MODE, &trueBool);
	ms_filter_call_method(rtpsend_legA, MS_RTP_SEND_ENABLE_STUN, &falseBool);
	ms_filter_call_method(rtprecv_legA, MS_RTP_RECV_SET_SESSION, rtpSession_legA);
	ms_filter_call_method(rtprecv_legA, MS_RTP_RECV_ENABLE_RTP_TRANSFER_MODE, &trueBool);

	// create leg B rtp session - marielle - pauline
	RtpSession *rtpSession_legB = ms_create_duplex_rtp_session(PAULINE_IP, PAULINE_OUT_RTP_PORT, PAULINE_OUT_RTCP_PORT,
	                                                           ms_factory_get_mtu(_factory));
	rtp_session_set_profile(rtpSession_legB, profile);
	rtp_session_set_remote_addr_and_port(rtpSession_legB, MARGAUX_IP, MARGAUX_RTP_PORT, MARGAUX_RTCP_PORT);
	rtp_session_set_payload_type(rtpSession_legB, 122);
	rtp_session_enable_transfer_mode(rtpSession_legB, TRUE);
	rtp_session_enable_rtcp(rtpSession_legB, FALSE);
	MSMediaStreamSessions *sessions_legB = ms_media_stream_sessions_new();
	ms_media_stream_sessions_set_rtp_session(sessions_legB, rtpSession_legB);
	ms_media_stream_sessions_set_ticker(sessions_legB, ms_ticker_new());
	if (use_ekt) {
		ms_media_stream_sessions_set_ekt_mode(sessions_legB, MS_EKT_TRANSFER);
	} else {
		ms_media_stream_sessions_set_ekt_mode(sessions_legB, MS_EKT_DISABLED_WITH_TRANSFER);
	}

	MSFilter *rtpsend_legB = NULL;
	ms_tester_create_filter(&rtpsend_legB, MS_RTP_SEND_ID, _factory);
	MSFilter *rtprecv_legB = NULL;
	ms_tester_create_filter(&rtprecv_legB, MS_RTP_RECV_ID, _factory);
	ms_filter_call_method(rtpsend_legB, MS_RTP_SEND_SET_SESSION, rtpSession_legB);
	ms_filter_call_method(rtpsend_legB, MS_RTP_SEND_ENABLE_RTP_TRANSFER_MODE, &trueBool);
	ms_filter_call_method(rtpsend_legB, MS_RTP_SEND_ENABLE_STUN, &falseBool);
	ms_filter_call_method(rtprecv_legB, MS_RTP_RECV_SET_SESSION, rtpSession_legB);
	ms_filter_call_method(rtprecv_legB, MS_RTP_RECV_ENABLE_RTP_TRANSFER_MODE, &trueBool);

	// plug filters
	ms_filter_link(rtprecv_legA, 0, rtpsend_legB, 0);
	ms_filter_link(rtprecv_legB, 0, rtpsend_legA, 0);

	ms_ticker_attach(ms_media_stream_sessions_get_ticker(sessions_legA), rtprecv_legA);
	ms_ticker_attach(ms_media_stream_sessions_get_ticker(sessions_legB), rtprecv_legB);

	/* Marielle is the original source, she send audio stream to Pauline, gets her source from hello_file */
	BC_ASSERT_EQUAL(audio_stream_start_full(marielle, profile, PAULINE_IP, PAULINE_IN_RTP_PORT, PAULINE_IP,
	                                        PAULINE_IN_RTCP_PORT, 121, 50, hello_file, NULL, NULL, NULL, 0),
	                0, int, "%d");

	if (encryption_mandatory) {
		/*wait a bit to make sure packets are discarded*/
		wait_for_until(&marielle->ms, &margaux->ms, &dummy, 1, 1500);
		audio_stream_get_local_rtp_stats(margaux, &margaux_stats.rtp);
		audio_stream_get_local_rtp_stats(marielle, &marielle_stats.rtp);
		BC_ASSERT_EQUAL(margaux_stats.rtp.recv, 0, unsigned long long, "%llu");
		number_of_dropped_packets = marielle_stats.rtp.packet_sent;
	}

	/* set marielle outer key outer */
	BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_send_key_b64(marielle->ms.sessions, outer_suite, outer_key,
	                                                              MSSrtpKeySourceSDES) == 0);

	/* set pauline keys: receive from marielle (outer key) and send using her own key (outer_relay_key)*/
	BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_recv_key_b64(sessions_legA, outer_suite, outer_key,
	                                                              MSSrtpKeySourceSDES) == 0);
	BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_send_key_b64(sessions_legB, outer_suite, outer_relay_key,
	                                                              MSSrtpKeySourceDTLS) == 0);

	/* set margaux recv keys: inner and outer */
	BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_recv_key_b64(margaux->ms.sessions, outer_suite, outer_relay_key,
	                                                              MSSrtpKeySourceSDES) == 0);

	/* set inner keys */
	if (use_ekt) {
		BC_ASSERT_TRUE(ms_media_stream_sessions_set_ekt(marielle->ms.sessions, &ekt_params) == 0);
		BC_ASSERT_TRUE(ms_media_stream_sessions_set_ekt(margaux->ms.sessions, &ekt_params) == 0);
	} else {
		BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_inner_recv_key_b64(
		                   margaux->ms.sessions, inner_suite, inner_key, MSSrtpKeySourceDTLS,
		                   ms_media_stream_sessions_get_rtp_session(marielle->ms.sessions)->snd.ssrc) == 0);
		BC_ASSERT_TRUE(ms_media_stream_sessions_set_srtp_inner_send_key_b64(marielle->ms.sessions, inner_suite,
		                                                                    inner_key, MSSrtpKeySourceDTLS) == 0);
	}

	ms_filter_add_notify_callback(marielle->soundread, notify_cb, &marielle_stats, TRUE);
	BC_ASSERT_TRUE(wait_for_until(&marielle->ms, &margaux->ms, &marielle_stats.number_of_EndOfFile, 1, 12000));
	audio_stream_play(marielle, NULL);

	/*make sure packets can cross from sender to receiver*/
	wait_for_until(&marielle->ms, &margaux->ms, &dummy, 1, 1500);

	if (participant_volume) {
		BC_ASSERT_EQUAL(audio_stream_get_participant_volume(margaux, 1), (int)ms_volume_dbov_to_dbm0(-5), int, "%d");
		BC_ASSERT_EQUAL(audio_stream_get_participant_volume(margaux, 2), (int)ms_volume_dbov_to_dbm0(-15), int, "%d");
		BC_ASSERT_EQUAL(audio_stream_get_participant_volume(margaux, 3), (int)ms_volume_dbov_to_dbm0(-127), int, "%d");
	}

	/* check SRTP stats */
	BC_ASSERT_TRUE(media_stream_get_srtp_key_source((MediaStream *)marielle, MediaStreamSendOnly, FALSE) ==
	               MSSrtpKeySourceSDES);
	BC_ASSERT_TRUE(media_stream_get_srtp_key_source((MediaStream *)margaux, MediaStreamRecvOnly, FALSE) ==
	               MSSrtpKeySourceSDES);
	BC_ASSERT_TRUE(media_stream_get_srtp_crypto_suite((MediaStream *)marielle, MediaStreamSendOnly, FALSE) ==
	               outer_suite);
	BC_ASSERT_TRUE(media_stream_get_srtp_crypto_suite((MediaStream *)margaux, MediaStreamRecvOnly, FALSE) ==
	               outer_suite);
	if (use_ekt) {
		BC_ASSERT_TRUE(media_stream_get_srtp_key_source((MediaStream *)marielle, MediaStreamSendOnly, TRUE) ==
		               MSSrtpKeySourceEKT);
		BC_ASSERT_TRUE(media_stream_get_srtp_key_source((MediaStream *)margaux, MediaStreamRecvOnly, TRUE) ==
		               MSSrtpKeySourceEKT);
	} else {
		BC_ASSERT_TRUE(media_stream_get_srtp_key_source((MediaStream *)marielle, MediaStreamSendOnly, TRUE) ==
		               MSSrtpKeySourceDTLS);
		BC_ASSERT_TRUE(media_stream_get_srtp_key_source((MediaStream *)margaux, MediaStreamRecvOnly, TRUE) ==
		               MSSrtpKeySourceDTLS);
	}
	BC_ASSERT_TRUE(media_stream_get_srtp_crypto_suite((MediaStream *)marielle, MediaStreamSendOnly, TRUE) ==
	               inner_suite);
	BC_ASSERT_TRUE(media_stream_get_srtp_crypto_suite((MediaStream *)margaux, MediaStreamRecvOnly, TRUE) ==
	               inner_suite);
	BC_ASSERT_FALSE(media_stream_secured((MediaStream *)marielle));
	BC_ASSERT_FALSE(media_stream_secured((MediaStream *)margaux));

	audio_stream_get_local_rtp_stats(marielle, &marielle_stats.rtp);
	audio_stream_get_local_rtp_stats(margaux, &margaux_stats.rtp);

	/* No packet loss is assumed */
	BC_ASSERT_EQUAL(marielle_stats.rtp.packet_sent, margaux_stats.rtp.packet_recv + number_of_dropped_packets,
	                unsigned long long, "%llu");

	/* cleaning */
	ms_ticker_detach(ms_media_stream_sessions_get_ticker(sessions_legA), rtprecv_legA);
	ms_ticker_detach(ms_media_stream_sessions_get_ticker(sessions_legB), rtprecv_legB);
	ms_filter_unlink(rtprecv_legA, 0, rtpsend_legB, 0);
	ms_filter_unlink(rtprecv_legB, 0, rtpsend_legA, 0);
	ms_tester_destroy_filter(&rtpsend_legA);
	ms_tester_destroy_filter(&rtpsend_legB);
	ms_tester_destroy_filter(&rtprecv_legA);
	ms_tester_destroy_filter(&rtprecv_legB);
	audio_stream_stop(marielle);
	ms_media_stream_sessions_unref(sessions_legA);
	ms_media_stream_sessions_unref(sessions_legB);
	audio_stream_stop(margaux);
	rtp_profile_destroy(profile);

	/* compare audio files (only when encryption is not mandatory as in this case we might miss part of the file)*/
	if (!encryption_mandatory) {
		BC_ASSERT_EQUAL(ms_audio_diff(hello_file, recorded_file, &similar, &audio_cmp_params, NULL, NULL), 0, int,
		                "%d");
		BC_ASSERT_GREATER(similar, threshold, double, "%f");
		BC_ASSERT_LOWER(similar, 1.0, double, "%f");
	}

	unlink(recorded_file);
	free(recorded_file);
	free(hello_file);
}

static void double_encrypted_relayed_audio_stream(void) {
	double_encrypted_rtp_relay_audio_stream_base(FALSE, FALSE, FALSE, MS_AES_128_SHA1_32, MS_AES_128_SHA1_32);
	double_encrypted_rtp_relay_audio_stream_base(FALSE, FALSE, FALSE, MS_AES_128_SHA1_80, MS_AEAD_AES_256_GCM);
}

static void double_encrypted_relayed_audio_stream_encryption_mandatory(void) {
	double_encrypted_rtp_relay_audio_stream_base(TRUE, FALSE, FALSE, MS_AES_128_SHA1_32, MS_AES_128_SHA1_32);
	double_encrypted_rtp_relay_audio_stream_base(TRUE, FALSE, FALSE, MS_AES_128_SHA1_80, MS_AEAD_AES_256_GCM);
}

static void double_encrypted_relayed_audio_stream_with_participants_volumes(void) {
	double_encrypted_rtp_relay_audio_stream_base(FALSE, TRUE, FALSE, MS_AES_128_SHA1_32, MS_AES_128_SHA1_32);
	double_encrypted_rtp_relay_audio_stream_base(FALSE, TRUE, FALSE, MS_AES_128_SHA1_80, MS_AEAD_AES_256_GCM);
}

static void double_encrypted_relayed_audio_stream_use_ekt(void) {
	double_encrypted_rtp_relay_audio_stream_base(FALSE, FALSE, TRUE, MS_AES_128_SHA1_32, MS_AES_128_SHA1_32);
	double_encrypted_rtp_relay_audio_stream_base(FALSE, FALSE, TRUE, MS_AES_128_SHA1_80, MS_AEAD_AES_256_GCM);
}

static void double_encrypted_relayed_audio_stream_with_participants_volumes_use_ekt(void) {
	double_encrypted_rtp_relay_audio_stream_base(FALSE, TRUE, TRUE, MS_AES_128_SHA1_32, MS_AES_128_SHA1_32);
	double_encrypted_rtp_relay_audio_stream_base(FALSE, TRUE, TRUE, MS_AES_128_SHA1_80, MS_AEAD_AES_256_GCM);
}

static void voice_activity_detection(void) {
	basic_audio_stream_base_2(MARIELLE_IP, MARGAUX_IP, MARIELLE_RTP_PORT, MARGAUX_RTP_PORT, MARIELLE_RTCP_PORT,
	                          MARGAUX_RTCP_PORT, MARGAUX_IP, MARIELLE_IP, MARGAUX_RTP_PORT, MARIELLE_RTP_PORT,
	                          MARGAUX_RTCP_PORT, MARIELLE_RTCP_PORT, 0, TRUE);
}

/* Generate deterministic, different mono sources without requiring a sound card. */
static bool_t write_recording_test_tone(const char *path, int frequency) {
	const int sample_rate = 8000, frames = 8000 * 16;
	unsigned char header[44] = {
	    'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ',
	    16, 0, 0, 0, 1, 0, 1, 0, 0x40, 0x1f, 0, 0, 0x80, 0x3e, 0, 0,
	    2, 0, 16, 0, 'd', 'a', 't', 'a', 0, 0, 0, 0};
	unsigned int data_size = frames * 2;
	FILE *file = fopen(path, "wb");
	bool_t ok = TRUE;
	if (!BC_ASSERT_PTR_NOT_NULL(file)) return FALSE;
	for (unsigned int i = 0; i < 4; ++i) {
		header[4 + i] = (unsigned char)((data_size + 36) >> (8 * i));
		header[40 + i] = (unsigned char)(data_size >> (8 * i));
	}
	ok = fwrite(header, 1, sizeof(header), file) == sizeof(header);
	for (int i = 0; i < frames && ok; ++i) {
		int16_t sample = (int16_t)(8000 * sin(6.283185307179586 * frequency * i / sample_rate));
		unsigned char pcm[2] = {(unsigned char)sample, (unsigned char)((uint16_t)sample >> 8)};
		ok = fwrite(pcm, 1, sizeof(pcm), file) == sizeof(pcm);
	}
	ok = fclose(file) == 0 && ok;
	BC_ASSERT_TRUE(ok);
	return ok;
}

typedef struct RecordingSpectrum {
	double power[2][2]; /* channel, source frequency */
	size_t frames;
} RecordingSpectrum;

static void measure_recording_block(RecordingSpectrum *spectrum, mblk_t *block, int rate, int channels) {
	const int frequencies[] = {400, 900};
	size_t frames = msgdsize(block) / (channels * sizeof(int16_t));
	double real[2][2] = {{0}}, imaginary[2][2] = {{0}};
	msgpullup(block, -1);
	for (size_t i = 0; i < frames; ++i) {
		for (int channel = 0; channel < channels; ++channel) {
			int16_t sample;
			memcpy(&sample, block->b_rptr + (i * channels + channel) * sizeof(sample), sizeof(sample));
			for (int tone = 0; tone < 2; ++tone) {
				double phase = 6.283185307179586 * frequencies[tone] * i / rate;
				real[channel][tone] += sample * cos(phase);
				imaginary[channel][tone] += sample * sin(phase);
			}
		}
	}
	for (int channel = 0; channel < channels; ++channel) {
		for (int tone = 0; tone < 2; ++tone) {
			spectrum->power[channel][tone] += real[channel][tone] * real[channel][tone] +
			                                  imaginary[channel][tone] * imaginary[channel][tone];
		}
	}
	spectrum->frames += frames;
}

static uint32_t recording_test_read_le32(const unsigned char *bytes) {
	return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) | ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

static void check_recording_wav_header(const char *path) {
	unsigned char header[44];
	FILE *file = fopen(path, "rb");
	if (!BC_ASSERT_PTR_NOT_NULL(file)) return;

	if (BC_ASSERT_TRUE(fread(header, 1, sizeof(header), file) == sizeof(header)) &&
	    BC_ASSERT_TRUE(fseek(file, 0, SEEK_END) == 0)) {
		const long file_size = ftell(file);
		BC_ASSERT_TRUE(memcmp(header, "RIFF", 4) == 0);
		BC_ASSERT_TRUE(memcmp(header + 8, "WAVEfmt ", 8) == 0);
		BC_ASSERT_TRUE(memcmp(header + 36, "data", 4) == 0);
		if (BC_ASSERT_TRUE(file_size > (long)sizeof(header))) {
			BC_ASSERT_TRUE(recording_test_read_le32(header + 4) == (uint64_t)file_size - 8);
			BC_ASSERT_TRUE(recording_test_read_le32(header + 40) == (uint64_t)file_size - sizeof(header));
		}
	}
	fclose(file);
}

static void check_recording_channels(const char *path, MSFilterId player_id, bool_t separate, bool_t with_video) {
	MSFilter *player = ms_factory_create_filter(_factory, player_id);
	MSFilter *decoder = NULL;
	MSFilter *video_decoder = NULL, *video_sink = NULL;
	unsigned decoded_video_frames = 0;
	MSFilter *sink = ms_factory_create_filter(_factory, MS_VOID_SINK_ID);
	MSTicker ticker = {0};
	MSPinFormat audio_format = {0};
	RecordingSpectrum spectrum = {{{0}}, 0};
	int channels = separate ? 2 : 1, rate = 8000;
	int duration = 0;
	bool_t compressed = player_id != MS_FILE_PLAYER_ID;
	bool_t linked = FALSE;
	bool_t preprocessed = FALSE;
	ticker.interval = 10;
	audio_format.pin = compressed ? 1 : 0;

	if (!BC_ASSERT_PTR_NOT_NULL(player) || !BC_ASSERT_PTR_NOT_NULL(sink)) goto cleanup;
	if (!BC_ASSERT_TRUE(ms_filter_call_method(player, MS_PLAYER_OPEN, (void *)path) == 0)) goto cleanup;
	if (!BC_ASSERT_TRUE(ms_filter_call_method(player, MS_FILTER_GET_OUTPUT_FMT, &audio_format) == 0) ||
	    !BC_ASSERT_PTR_NOT_NULL(audio_format.fmt)) goto cleanup;
	if (!BC_ASSERT_TRUE(audio_format.fmt->nchannels == channels)) goto cleanup;
	if (with_video) {
		MSPinFormat video_format = {0};
		BC_ASSERT_TRUE(ms_filter_call_method(player, MS_FILTER_GET_OUTPUT_FMT, &video_format) == 0);
		if (BC_ASSERT_PTR_NOT_NULL(video_format.fmt)) {
			BC_ASSERT_EQUAL(video_format.fmt->type, MSVideo, int, "%d");
			BC_ASSERT_TRUE(strcasecmp(video_format.fmt->encoding, "vp8") == 0);
			video_decoder = ms_factory_create_decoder(_factory, video_format.fmt->encoding);
			video_sink = ms_factory_create_filter(_factory, MS_VOID_SINK_ID);
			if (!BC_ASSERT_PTR_NOT_NULL(video_decoder) || !BC_ASSERT_PTR_NOT_NULL(video_sink)) goto cleanup;
			ms_filter_link(player, 0, video_decoder, 0);
			ms_filter_link(video_decoder, 0, video_sink, 0);
		}
	}
	if (compressed) {
		BC_ASSERT_STRING_EQUAL(audio_format.fmt->encoding, "opus");
		BC_ASSERT_EQUAL(audio_format.fmt->rate, 48000, int, "%d");
		rate = 48000;
		decoder = ms_factory_create_filter(_factory, MS_OPUS_DEC_ID);
		if (!BC_ASSERT_PTR_NOT_NULL(decoder)) goto cleanup;
		ms_filter_call_method(decoder, MS_FILTER_SET_SAMPLE_RATE, &rate);
		ms_filter_call_method(decoder, MS_FILTER_SET_NCHANNELS, &channels);
		ms_filter_call_method(decoder, MS_FILTER_ADD_FMTP, "plc=0");
		ms_filter_link(player, audio_format.pin, decoder, 0);
		ms_filter_link(decoder, 0, sink, 0);
	} else {
		rate = audio_format.fmt->rate;
		ms_filter_link(player, 0, sink, 0);
	}
	linked = TRUE;
	ms_filter_preprocess(player, &ticker);
	if (decoder) ms_filter_preprocess(decoder, &ticker);
	if (video_decoder) ms_filter_preprocess(video_decoder, &ticker);
	preprocessed = TRUE;
	ms_filter_call_method(player, MS_PLAYER_GET_DURATION, &duration);
	/* Recording was stopped and resumed; both segments must have survived. */
	BC_ASSERT_GREATER_STRICT(duration, 1800, int, "%d");
	if (!BC_ASSERT_TRUE(ms_filter_call_method_noarg(player, MS_PLAYER_START) == 0)) goto cleanup;
	for (int i = 0; i < MAX(500, duration / (int)ticker.interval + 100); ++i) {
		MSPlayerState state;
		mblk_t *block;
		ticker.time += ticker.interval;
		ms_filter_process(player);
		if (decoder) ms_filter_process(decoder);
		if (video_decoder) {
			ms_filter_process(video_decoder);
			while ((block = ms_queue_get(video_sink->inputs[0])) != NULL) {
				++decoded_video_frames;
				freemsg(block);
			}
		}
		while ((block = ms_queue_get(sink->inputs[0])) != NULL) {
			measure_recording_block(&spectrum, block, rate, channels);
			freemsg(block);
		}
		ms_filter_call_method(player, MS_PLAYER_GET_STATE, &state);
		if (state != MSPlayerPlaying) break;
		/* The WAV player's asynchronous reader must get CPU time. */
		if (!compressed) ms_usleep(10000);
	}
	if (with_video) BC_ASSERT_GREATER_STRICT(decoded_video_frames, 0u, unsigned, "%u");
	BC_ASSERT_GREATER_STRICT(spectrum.frames, (size_t)rate, size_t, "%zu");
	BC_ASSERT_GREATER_STRICT(spectrum.power[0][0], 1e9, double, "%f");
	if (separate) {
		BC_ASSERT_GREATER_STRICT(spectrum.power[1][1], 1e9, double, "%f");
		/* At least 10 dB discrimination, allowing for lossy Opus coding. */
		BC_ASSERT_GREATER_STRICT(spectrum.power[0][0], 10.0 * spectrum.power[0][1], double, "%f");
		BC_ASSERT_GREATER_STRICT(spectrum.power[1][1], 10.0 * spectrum.power[1][0], double, "%f");
	} else {
		BC_ASSERT_GREATER_STRICT(spectrum.power[0][1], 1e9, double, "%f");
	}

cleanup:
	if (player) ms_filter_call_method_noarg(player, MS_PLAYER_CLOSE);
	if (preprocessed) {
		ms_filter_postprocess(player);
		if (decoder) ms_filter_postprocess(decoder);
		if (video_decoder) ms_filter_postprocess(video_decoder);
	}
	if (video_decoder && video_sink && video_decoder->inputs[0]) {
		ms_filter_unlink(player, 0, video_decoder, 0);
		ms_filter_unlink(video_decoder, 0, video_sink, 0);
	}
	if (video_decoder) ms_filter_destroy(video_decoder);
	if (video_sink) ms_filter_destroy(video_sink);
	if (linked) {
		if (decoder) {
			ms_filter_unlink(player, audio_format.pin, decoder, 0);
			ms_filter_unlink(decoder, 0, sink, 0);
		} else ms_filter_unlink(player, 0, sink, 0);
	}
	if (decoder) ms_filter_destroy(decoder);
	if (player) ms_filter_destroy(player);
	if (sink) ms_filter_destroy(sink);
}

static bool_t recording_file_digest(const char *path, uint64_t *digest);

#ifdef VIDEO_ENABLED
static void check_incompatible_video_append(AudioStream *stream, VideoStream *video, const char *path) {
	MSFilter *sink = video->recorder_output;
	MSPinFormat original = {0};
	MSPinFormat incompatible = {0};
	MSFmtDescriptor wrong_rate;
	uint64_t before = 0, after = 0;
	if (!BC_ASSERT_TRUE(recording_file_digest(path, &before))) return;
	if (!BC_ASSERT_TRUE(ms_filter_call_method(stream->av_recorder.video_input, MS_FILTER_GET_OUTPUT_FMT, &original) == 0) ||
	    !BC_ASSERT_PTR_NOT_NULL(original.fmt)) return;

	/* Announce a different video codec without requiring another RTP encoder. */
	incompatible.fmt = ms_factory_get_video_format(_factory, "H264", original.fmt->vsize, original.fmt->fps, NULL);
	if (BC_ASSERT_TRUE(ms_filter_call_method(sink, MS_FILTER_SET_INPUT_FMT, &incompatible) == 0)) {
		BC_ASSERT_EQUAL(audio_stream_mixed_record_start(stream), -1, int, "%d");
		BC_ASSERT_TRUE(recording_file_digest(path, &after));
		BC_ASSERT_TRUE(before == after);
	}
	wrong_rate = *original.fmt;
	wrong_rate.rate /= 2;
	incompatible.fmt = ms_factory_get_format(_factory, &wrong_rate);
	if (BC_ASSERT_TRUE(ms_filter_call_method(sink, MS_FILTER_SET_INPUT_FMT, &incompatible) == 0)) {
		BC_ASSERT_EQUAL(audio_stream_mixed_record_start(stream), -1, int, "%d");
		BC_ASSERT_TRUE(recording_file_digest(path, &after));
		BC_ASSERT_TRUE(before == after);
	}
	BC_ASSERT_EQUAL(ms_filter_call_method(sink, MS_FILTER_SET_INPUT_FMT, &original), 0, int, "%d");
}
static void check_live_video_format_change(AudioStream *local, AudioStream *remote, VideoStream *video,
                                           VideoStream *remote_video, const char *path) {
	MSPinFormat original = {0}, changed = {0};
	int dummy = 0;
	uint64_t before = 0, after = 0;
	if (!BC_ASSERT_TRUE(ms_filter_call_method(local->av_recorder.video_input, MS_FILTER_GET_OUTPUT_FMT, &original) == 0) ||
	    !BC_ASSERT_PTR_NOT_NULL(original.fmt)) return;
	if (!BC_ASSERT_TRUE(audio_stream_mixed_record_start(local) == 0)) return;
	video_stream_send_vfu(remote_video);
	wait_for_until(&local->ms, &remote->ms, &dummy, 1, 1200);
	BC_ASSERT_TRUE(audio_stream_mixed_record_is_running(local));
	/* Announce a different codec on the real recording ITC sink, while
	 * the existing video packets are still being produced. */
	changed.fmt = ms_factory_get_video_format(_factory, "H264", original.fmt->vsize, original.fmt->fps, NULL);
	BC_ASSERT_EQUAL(ms_filter_call_method(video->recorder_output, MS_FILTER_SET_INPUT_FMT, &changed), 0, int, "%d");
	audio_stream_iterate(local);
	BC_ASSERT_FALSE(audio_stream_mixed_record_is_running(local));
	BC_ASSERT_TRUE(recording_file_digest(path, &before));
	BC_ASSERT_EQUAL(audio_stream_mixed_record_start(local), -1, int, "%d");
	BC_ASSERT_TRUE(recording_file_digest(path, &after));
	BC_ASSERT_TRUE(before == after);
	BC_ASSERT_EQUAL(ms_filter_call_method(video->recorder_output, MS_FILTER_SET_INPUT_FMT, &original), 0, int, "%d");
}
#endif

static void check_late_recording_format(AudioStream *local, AudioStream *remote, bool_t smff) {
	const char *extensions[] = {".wav", smff ? ".smff" : ".mka", smff ? ".mkv" : ".smff"};
	MSFilterId players[] = {MS_FILE_PLAYER_ID, smff ? MS_SMFF_PLAYER_ID : MS_MKV_PLAYER_ID, MS_FILE_PLAYER_ID};
	int dummy = 0;
	for (int i = 0; i < 3; ++i) {
		char *name = ms_tester_get_random_filename("recording-format-change-", extensions[i]);
		char *path = bc_tester_file(name);
		BC_ASSERT_EQUAL(audio_stream_set_mixed_record_file(local, path), 0, int, "%d");
		if (i == 2) {
			uint64_t digest = 0;
			BC_ASSERT_EQUAL(audio_stream_mixed_record_start(local), -1, int, "%d");
			BC_ASSERT_FALSE(recording_file_digest(path, &digest));
		} else if (BC_ASSERT_TRUE(audio_stream_mixed_record_start(local) == 0)) {
			MSFilter *player = ms_factory_create_filter(_factory, players[i]);
			MSPinFormat audio = {0};
			MSFilter *recorder = i == 0 ? local->recorder : local->av_recorder.recorder;
			MSRecorderState state = MSRecorderClosed;
			/* Reapplying the same path must not stop an active recording. */
			BC_ASSERT_EQUAL(audio_stream_set_mixed_record_file(local, path), 0, int, "%d");
			BC_ASSERT_EQUAL(ms_filter_call_method(recorder, MS_RECORDER_GET_STATE, &state), 0, int, "%d");
			BC_ASSERT_EQUAL(state, MSRecorderRunning, int, "%d");
			wait_for_until(&local->ms, &remote->ms, &dummy, 1, 700);
			/* Changing the destination closes the recorder and finalizes the file. */
			BC_ASSERT_EQUAL(audio_stream_set_mixed_record_file(local, NULL), 0, int, "%d");
			BC_ASSERT_EQUAL(ms_filter_call_method(recorder, MS_RECORDER_GET_STATE, &state), 0, int, "%d");
			BC_ASSERT_EQUAL(state, MSRecorderClosed, int, "%d");
			if (BC_ASSERT_PTR_NOT_NULL(player)) {
				audio.pin = i == 0 ? 0 : 1;
				if (BC_ASSERT_TRUE(ms_filter_call_method(player, MS_PLAYER_OPEN, path) == 0)) {
					BC_ASSERT_EQUAL(ms_filter_call_method(player, MS_FILTER_GET_OUTPUT_FMT, &audio), 0, int, "%d");
					if (BC_ASSERT_PTR_NOT_NULL(audio.fmt)) BC_ASSERT_EQUAL(audio.fmt->nchannels, 2, int, "%d");
					ms_filter_call_method_noarg(player, MS_PLAYER_CLOSE);
				}
				ms_filter_destroy(player);
			}
		}
		audio_stream_set_mixed_record_file(local, NULL);
		unlink(path);
		bctbx_free(path);
		bctbx_free(name);
	}
}

static void mixed_recording_channels(const char *extension, MSFilterId player_id, bool_t separate, bool_t with_video,
                                     bool_t add_video_during_recording, bool_t use_rtcp_feedback, bool_t no_video_packets) {
	AudioStream *local = NULL, *remote = NULL;
#ifdef VIDEO_ENABLED
	VideoStream *local_video = NULL, *remote_video = NULL;
	bool_t video_linked = FALSE;
#endif
	RtpProfile *profile = NULL;
	char *local_name = ms_tester_get_random_filename("recording-local-", ".wav");
	char *remote_name = ms_tester_get_random_filename("recording-remote-", ".wav");
	char *record_name = ms_tester_get_random_filename("recording-channels-", extension);
	char *local_file = bc_tester_file(local_name);
	char *remote_file = bc_tester_file(remote_name);
	char *record_file = bc_tester_file(record_name);
	int dummy = 0;
	bool_t recorded = FALSE;
	MSFilter *player_probe = ms_factory_create_filter(_factory, player_id);
	if (!player_probe || (player_id != MS_FILE_PLAYER_ID && !ms_factory_codec_supported(_factory, "opus"))) {
		BC_PASS("Recording format or Opus unavailable in this build");
		goto cleanup;
	}
	if (with_video) {
#ifdef VIDEO_ENABLED
		if (!ms_factory_codec_supported(_factory, "vp8")) {
			BC_PASS("VP8 unavailable in this build");
			goto cleanup;
		}
#else
		BC_PASS("Video unavailable in this build");
		goto cleanup;
#endif
	}
	if (!write_recording_test_tone(local_file, 400) || !write_recording_test_tone(remote_file, 900)) goto cleanup;
	local = audio_stream_new2(_factory, "127.0.0.1", MARIELLE_RTP_PORT, MARIELLE_RTCP_PORT);
	remote = audio_stream_new2(_factory, "127.0.0.1", MARGAUX_RTP_PORT, MARGAUX_RTCP_PORT);
	profile = rtp_profile_new("recording channel test");
	rtp_profile_set_payload(profile, 0, &payload_type_pcmu8000);
	audio_stream_set_features(local, AUDIO_STREAM_FEATURE_MIXED_RECORDING);
	audio_stream_set_features(remote, 0);
	if (separate) BC_ASSERT_EQUAL(audio_stream_enable_separate_recording_channels(local, TRUE), 0, int, "%d");
	BC_ASSERT_EQUAL(audio_stream_set_mixed_record_file(local, record_file), 0, int, "%d");
	if (!BC_ASSERT_TRUE(audio_stream_start_with_files(remote, profile, "127.0.0.1", MARIELLE_RTP_PORT,
	                                                  MARIELLE_RTCP_PORT, 0, 50, remote_file, NULL) == 0))
		goto cleanup;
	if (!BC_ASSERT_TRUE(audio_stream_start_with_files(local, profile, "127.0.0.1", MARGAUX_RTP_PORT,
	                                                  MARGAUX_RTCP_PORT, 0, 50, local_file, NULL) == 0))
		goto cleanup;
	BC_ASSERT_EQUAL(audio_stream_enable_separate_recording_channels(local, !separate), -1, int, "%d");
#ifdef VIDEO_ENABLED
	if (with_video) {
		MSWebCam *camera = mediastreamer2_tester_get_mire(_factory);
		if (!BC_ASSERT_PTR_NOT_NULL(camera)) goto cleanup;
		PayloadType *vp8 = payload_type_clone(&payload_type_vp8);
		if (use_rtcp_feedback) {
			PayloadTypeAvpfParams avpf = {0};
			avpf.features = PAYLOAD_TYPE_AVPF_FIR | PAYLOAD_TYPE_AVPF_PLI;
			payload_type_set_flag(vp8, PAYLOAD_TYPE_RTCP_FEEDBACK_ENABLED);
			payload_type_set_avpf_params(vp8, avpf);
		}
		rtp_profile_set_payload(profile, VP8_PAYLOAD_TYPE, vp8);
		local_video = video_stream_new2(_factory, "127.0.0.1", base_port + 9, base_port + 10);
		remote_video = video_stream_new2(_factory, "127.0.0.1", base_port + 11, base_port + 12);
		video_stream_set_display_filter_name(local_video, "MSVoidSink");
		video_stream_set_display_filter_name(remote_video, "MSVoidSink");
		if (!BC_ASSERT_TRUE(video_stream_start(local_video, profile, "127.0.0.1", base_port + 11,
		                                       "127.0.0.1", base_port + 12, VP8_PAYLOAD_TYPE, 50, camera) == 0)) goto cleanup;
		/* For the missing-key-frame scenario the peer sends no video packets. */
		if (!no_video_packets &&
		    !BC_ASSERT_TRUE(video_stream_start(remote_video, profile, "127.0.0.1", base_port + 9,
		                                       "127.0.0.1", base_port + 10, VP8_PAYLOAD_TYPE, 50, camera) == 0)) goto cleanup;
		if (!add_video_during_recording) {
			audio_stream_link_video(local, local_video);
			video_linked = TRUE;
		}
	}
#endif
	wait_for_until(&local->ms, &remote->ms, &dummy, 1, 300);
	for (int i = 0; i < 2; ++i) {
		if (!BC_ASSERT_TRUE(audio_stream_mixed_record_start(local) == 0)) goto cleanup;
#ifdef VIDEO_ENABLED
		/* The recorder waits for an intra frame after each start. The test
		 * does not negotiate RTCP feedback, so request one directly from the
		 * remote encoder instead of relying on its periodic key frames. */
		if (video_linked && !use_rtcp_feedback && !no_video_packets) video_stream_send_vfu(remote_video);
		if (video_linked && use_rtcp_feedback) {
			int fir_before = remote_video->ms_video_stat.counter_rcvd_fir;
			/* Iterate both video sessions so the actual RTCP FIR reaches the encoder. */
			for (int tick = 0; tick < 350; ++tick) {
				video_stream_iterate(local_video);
				video_stream_iterate(remote_video);
				audio_stream_iterate(local);
				audio_stream_iterate(remote);
				ms_usleep(10000);
			}
			BC_ASSERT_GREATER_STRICT(remote_video->ms_video_stat.counter_rcvd_fir, fir_before, int, "%d");
		} else
#endif
		wait_for_until(&local->ms, &remote->ms, &dummy, 1, with_video ? 2300 : 1300);
#ifdef VIDEO_ENABLED
		if (add_video_during_recording) {
			MSRecorderState state = MSRecorderRunning;
			uint64_t before = 0, after = 0;
			BC_ASSERT_EQUAL(audio_stream_link_video_with_status(local, local_video), -1, int, "%d");
			video_linked = TRUE;
			BC_ASSERT_EQUAL(ms_filter_call_method(local->av_recorder.recorder, MS_RECORDER_GET_STATE, &state), 0,
			                int, "%d");
			BC_ASSERT_EQUAL(state, MSRecorderClosed, int, "%d");
			BC_ASSERT_TRUE(recording_file_digest(record_file, &before));
			BC_ASSERT_EQUAL(audio_stream_mixed_record_start(local), -1, int, "%d");
			BC_ASSERT_TRUE(recording_file_digest(record_file, &after));
			BC_ASSERT_TRUE(before == after);
			break;
		}
#endif
		BC_ASSERT_EQUAL(audio_stream_mixed_record_stop(local), 0, int, "%d");
#ifdef VIDEO_ENABLED
		if (no_video_packets) {
			uint64_t before = 0, after = 0;
			/* The audio is retained even though no video key frame arrived. */
			BC_ASSERT_TRUE(recording_file_digest(record_file, &before));
			BC_ASSERT_EQUAL(audio_stream_mixed_record_start(local), -1, int, "%d");
			BC_ASSERT_TRUE(recording_file_digest(record_file, &after));
			BC_ASSERT_TRUE(before == after);
			break;
		}
#endif
		wait_for_until(&local->ms, &remote->ms, &dummy, 1, 300);
	}
#ifdef VIDEO_ENABLED
	if (with_video && !add_video_during_recording && !no_video_packets) {
		check_incompatible_video_append(local, local_video, record_file);
		check_live_video_format_change(local, remote, local_video, remote_video, record_file);
	}
#endif
	recorded = TRUE;
	if (!with_video && separate && player_id != MS_FILE_PLAYER_ID) {
		check_late_recording_format(local, remote, player_id == MS_SMFF_PLAYER_ID);
	}
	if (!separate && player_id != MS_FILE_PLAYER_ID) {
		uint64_t before = 0, after = 0;
		audio_stream_stop(local);
		local = NULL;
		if (!BC_ASSERT_TRUE(recording_file_digest(record_file, &before))) goto cleanup;
		local = audio_stream_new2(_factory, "127.0.0.1", MARIELLE_RTP_PORT, MARIELLE_RTCP_PORT);
		audio_stream_set_features(local, AUDIO_STREAM_FEATURE_MIXED_RECORDING);
		BC_ASSERT_EQUAL(audio_stream_enable_separate_recording_channels(local, TRUE), 0, int, "%d");
		BC_ASSERT_EQUAL(audio_stream_set_mixed_record_file(local, record_file), 0, int, "%d");
		if (!BC_ASSERT_TRUE(audio_stream_start_with_files(local, profile, "127.0.0.1", MARGAUX_RTP_PORT,
		                                                  MARGAUX_RTCP_PORT, 0, 50, local_file, NULL) == 0))
			goto cleanup;
		BC_ASSERT_EQUAL(audio_stream_mixed_record_start(local), -1, int, "%d");
		BC_ASSERT_TRUE(recording_file_digest(record_file, &after));
		BC_ASSERT_TRUE(before == after);
	}

cleanup:
#ifdef VIDEO_ENABLED
	if (video_linked) audio_stream_unlink_video(local, local_video);
	if (local_video) video_stream_stop(local_video);
	if (remote_video) video_stream_stop(remote_video);
#endif
	if (local) audio_stream_stop(local);
	if (remote) audio_stream_stop(remote);
	if (profile) rtp_profile_destroy(profile);
	if (recorded && player_id == MS_FILE_PLAYER_ID) check_recording_wav_header(record_file);
	if (recorded) check_recording_channels(record_file, player_id, separate,
	                                       with_video && !add_video_during_recording && !no_video_packets);
	if (player_probe) ms_filter_destroy(player_probe);
	unlink(local_file);
	unlink(remote_file);
	unlink(record_file);
	bctbx_free(local_file);
	bctbx_free(remote_file);
	bctbx_free(record_file);
	bctbx_free(local_name);
	bctbx_free(remote_name);
	bctbx_free(record_name);
}

static void mixed_recording_default_mono(void) {
	mixed_recording_channels(".wav", MS_FILE_PLAYER_ID, FALSE, FALSE, FALSE, FALSE, FALSE);
}

static void separate_recording_reject_mono_mkv(void) {
	mixed_recording_channels(".mkv", MS_MKV_PLAYER_ID, FALSE, FALSE, FALSE, FALSE, FALSE);
}

static void separate_recording_reject_mono_smff(void) {
	mixed_recording_channels(".smff", MS_SMFF_PLAYER_ID, FALSE, FALSE, FALSE, FALSE, FALSE);
}

static void separate_recording_wav(void) {
	mixed_recording_channels(".wav", MS_FILE_PLAYER_ID, TRUE, FALSE, FALSE, FALSE, FALSE);
}

static void separate_recording_mkv(void) {
	mixed_recording_channels(".mkv", MS_MKV_PLAYER_ID, TRUE, FALSE, FALSE, FALSE, FALSE);
}

static void separate_recording_smff(void) {
	mixed_recording_channels(".smff", MS_SMFF_PLAYER_ID, TRUE, FALSE, FALSE, FALSE, FALSE);
}

#ifdef VIDEO_ENABLED
static void separate_recording_video_mkv(void) {
	mixed_recording_channels(".mkv", MS_MKV_PLAYER_ID, TRUE, TRUE, FALSE, FALSE, FALSE);
}

static void separate_recording_video_mkv_rtcp(void) {
	mixed_recording_channels(".mkv", MS_MKV_PLAYER_ID, TRUE, TRUE, FALSE, TRUE, FALSE);
}

static void separate_recording_mkv_missing_key_frame(void) {
	mixed_recording_channels(".mkv", MS_MKV_PLAYER_ID, TRUE, TRUE, FALSE, FALSE, TRUE);
}

static void separate_recording_mkv_add_video(void) {
	mixed_recording_channels(".mkv", MS_MKV_PLAYER_ID, TRUE, TRUE, TRUE, FALSE, FALSE);
}

static void separate_recording_video_smff(void) {
	mixed_recording_channels(".smff", MS_SMFF_PLAYER_ID, TRUE, TRUE, FALSE, FALSE, FALSE);
}
#endif

static bool_t recording_file_digest(const char *path, uint64_t *digest) {
	FILE *file = fopen(path, "rb");
	unsigned char buffer[4096];
	size_t count;
	if (!file) return FALSE;
	*digest = UINT64_C(14695981039346656037);
	while ((count = fread(buffer, 1, sizeof(buffer), file)) > 0) {
		for (size_t i = 0; i < count; ++i) {
			*digest ^= buffer[i];
			*digest *= UINT64_C(1099511628211);
		}
	}
	bool_t ok = !ferror(file);
	fclose(file);
	return ok;
}

static void recording_test_write_le32(unsigned char *p, uint32_t value) {
	for (unsigned i = 0; i < 4; ++i) p[i] = (unsigned char)(value >> (i * 8));
}

static bool_t write_incompatible_stereo_wav(const char *path, int rate, int variant) {
	/* 24-bit PCM, IEEE float, a JUNK chunk, or a truncated PCM16 payload.
	 * All advertise the same stereo channel count and sample rate. */
	unsigned char header[56] = {
	    'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ',
	    16, 0, 0, 0, 1, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0,
	    4, 0, 16, 0, 'd', 'a', 't', 'a', 0, 0, 0, 0};
	unsigned char data[48] = {0};
	unsigned header_size = 44, data_size = sizeof(data), align = 4;
	FILE *file;
	bool_t ok;
	if (variant == 0) {
		header[34] = 24;
		align = 6;
	} else if (variant == 1) {
		header[20] = 3;
		header[34] = 32;
		align = 8;
	} else if (variant == 2) {
		memcpy(header + 36, "JUNK", 4);
		recording_test_write_le32(header + 40, 4);
		memcpy(header + 48, "data", 4);
		header_size = 56;
	} else {
		data_size += 4; /* Advertise more PCM than is present. */
	}
	header[32] = (unsigned char)align;
	recording_test_write_le32(header + 24, (uint32_t)rate);
	recording_test_write_le32(header + 28, (uint32_t)rate * align);
	recording_test_write_le32(header + 4, header_size - 8 + data_size);
	recording_test_write_le32(header + header_size - 4, data_size);
	file = fopen(path, "wb");
	if (!BC_ASSERT_PTR_NOT_NULL(file)) return FALSE;
	ok = fwrite(header, 1, header_size, file) == header_size &&
	     fwrite(data, 1, sizeof(data), file) == sizeof(data);
	ok = fclose(file) == 0 && ok;
	return BC_ASSERT_TRUE(ok);
}

static void separate_recording_reject_incompatible_file(void) {
	char *name = ms_tester_get_random_filename("recording-incompatible-", ".wav");
	char *path = bc_tester_file(name);
	char *raw_name = ms_tester_get_random_filename("recording-unsupported-", ".raw");
	char *raw_path = bc_tester_file(raw_name);
	RtpProfile *profile = rtp_profile_new("recording rejection test");
	AudioStream *stream = audio_stream_new2(_factory, "127.0.0.1", MARIELLE_RTP_PORT, MARIELLE_RTCP_PORT);
	uint64_t before = 0, after = 0;

	if (!write_recording_test_tone(path, 400) || !BC_ASSERT_TRUE(recording_file_digest(path, &before))) goto cleanup;
	rtp_profile_set_payload(profile, 0, &payload_type_pcmu8000);
	audio_stream_set_features(stream, AUDIO_STREAM_FEATURE_MIXED_RECORDING);
	BC_ASSERT_EQUAL(audio_stream_enable_separate_recording_channels(stream, TRUE), 0, int, "%d");
	BC_ASSERT_EQUAL(audio_stream_set_mixed_record_file(stream, path), 0, int, "%d");
	if (!BC_ASSERT_TRUE(audio_stream_start_with_files(stream, profile, "127.0.0.1", MARGAUX_RTP_PORT,
	                                                  MARGAUX_RTCP_PORT, 0, 50, NULL, NULL) == 0))
		goto cleanup;
	BC_ASSERT_EQUAL(audio_stream_mixed_record_start(stream), -1, int, "%d");
	BC_ASSERT_TRUE(recording_file_digest(path, &after));
	BC_ASSERT_TRUE(before == after);
	{
		int rate = 0;
		if (BC_ASSERT_TRUE(ms_filter_call_method(stream->recorder, MS_FILTER_GET_SAMPLE_RATE, &rate) == 0)) {
			for (int variant = 0; variant < 4; ++variant) {
				if (!write_incompatible_stereo_wav(path, rate, variant)) goto cleanup;
				if (!BC_ASSERT_TRUE(recording_file_digest(path, &before))) goto cleanup;
				if (!BC_ASSERT_TRUE(audio_stream_mixed_record_start(stream) == -1)) {
					audio_stream_mixed_record_stop(stream);
					goto cleanup;
				}
				BC_ASSERT_TRUE(recording_file_digest(path, &after));
				BC_ASSERT_TRUE(before == after);
			}
		}
	}
	BC_ASSERT_EQUAL(audio_stream_set_mixed_record_file(stream, raw_path), 0, int, "%d");
	BC_ASSERT_EQUAL(audio_stream_mixed_record_start(stream), -1, int, "%d");
	BC_ASSERT_FALSE(recording_file_digest(raw_path, &after));

cleanup:
	audio_stream_stop(stream);
	rtp_profile_destroy(profile);
	unlink(path);
	unlink(raw_path);
	bctbx_free(name);
	bctbx_free(path);
	bctbx_free(raw_name);
	bctbx_free(raw_path);
}

static test_t tests[] = {
    TEST_NO_TAG("Reject incompatible separate recording destination", separate_recording_reject_incompatible_file),
#ifdef VIDEO_ENABLED
    TEST_NO_TAG("Separate audio channels with MKV video", separate_recording_video_mkv),
    TEST_NO_TAG("Separate MKV video recording with RTCP feedback", separate_recording_video_mkv_rtcp),
    TEST_NO_TAG("Preserve MKV audio when no video key frame arrives", separate_recording_mkv_missing_key_frame),
    TEST_NO_TAG("Reject adding video to active separate MKV audio recording", separate_recording_mkv_add_video),
    TEST_NO_TAG("Separate audio channels with SMFF video", separate_recording_video_smff),
#endif
    TEST_NO_TAG("Mixed recording defaults to mono", mixed_recording_default_mono),
    TEST_NO_TAG("Reject mono MKV append in separate recording", separate_recording_reject_mono_mkv),
    TEST_NO_TAG("Reject mono SMFF append in separate recording", separate_recording_reject_mono_smff),
    TEST_NO_TAG("Separate recording channels WAV", separate_recording_wav),
    TEST_NO_TAG("Separate recording channels MKV", separate_recording_mkv),
    TEST_NO_TAG("Separate recording channels SMFF", separate_recording_smff),
    TEST_NO_TAG("Basic audio stream", basic_audio_stream),
    TEST_NO_TAG("Multicast audio stream", multicast_audio_stream),
    TEST_NO_TAG("Encrypted audio stream", encrypted_audio_stream),
    TEST_NO_TAG("Encrypted audio stream with 2 srtp context", encrypted_audio_stream_with_2_srtp_stream),
    TEST_NO_TAG("Encrypted audio stream with 2 srtp context, recv first",
                encrypted_audio_stream_with_2_srtp_stream_recv_first),
    TEST_NO_TAG("Encrypted audio stream with ssrc changes", encrypted_audio_stream_with_ssrc_change),
    TEST_NO_TAG("Encrypted audio stream with key change", encrypted_audio_stream_with_key_change),
    TEST_NO_TAG("Encrypted audio stream, encryption mandatory", encrypted_audio_stream_encryption_mandatory),
    TEST_NO_TAG("Encrypted audio stream with key change + encryption mandatory",
                encrypted_audio_stream_with_key_change_encryption_mandatory),
    TEST_NO_TAG("Double Encrypted audio stream", double_encrypted_audio_stream),
    TEST_NO_TAG("Double Encrypted audio stream with 2 srtp context", double_encrypted_audio_stream_both_streams),
    TEST_NO_TAG("Double Encrypted audio stream, encryption mandatory",
                double_encrypted_audio_stream_encryption_mandatory),
    TEST_NO_TAG("Double Encrypted audio stream with participants volumes",
                double_encrypted_audio_stream_with_participants_volumes),
    TEST_NO_TAG("Double Encrypted relayed audio stream", double_encrypted_relayed_audio_stream),
    TEST_NO_TAG("Double Encrypted relayed audio stream, encryption mandatory",
                double_encrypted_relayed_audio_stream_encryption_mandatory),
    TEST_NO_TAG("Double Encrypted relayed audio stream with participants volumes",
                double_encrypted_relayed_audio_stream_with_participants_volumes),
    TEST_NO_TAG("Double Encrypted relayed audio stream using ekt", double_encrypted_relayed_audio_stream_use_ekt),
    TEST_NO_TAG("Double Encrypted relayed audio stream with participants volumes using ekt",
                double_encrypted_relayed_audio_stream_with_participants_volumes_use_ekt),
    TEST_NO_TAG("Codec change for audio stream", codec_change_for_audio_stream),
    TEST_NO_TAG("TMMBR feedback for audio stream", tmmbr_feedback_for_audio_stream),
    TEST_NO_TAG("Goog REMB feedback for audio stream", goog_remb_feedback_for_audio_stream),
    TEST_NO_TAG("Symetric rtp with wrong address", symetric_rtp_with_wrong_addr),
    TEST_NO_TAG("Symetric rtp with wrong rtcp port", symetric_rtp_with_wrong_rtcp_port),
    TEST_NO_TAG("Participants volumes in audio stream", participants_volumes_in_audio_stream),
    TEST_NO_TAG("Voice activity detection", voice_activity_detection),
    TEST_NO_TAG("Auto bundle multiple audiostream in reception", multiple_audiostreams_auto_bundled),
};

test_suite_t audio_stream_test_suite = {
    "AudioStream", tester_before_all, tester_after_all, NULL, NULL, sizeof(tests) / sizeof(tests[0]), tests, 0};
