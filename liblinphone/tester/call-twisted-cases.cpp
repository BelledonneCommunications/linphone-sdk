/*
 * Copyright (c) 2010-2022 Belledonne Communications SARL.
 *
 * This file is part of Liblinphone
 * (see https://gitlab.linphone.org/BC/public/liblinphone).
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

#include <atomic>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>

#include "bctoolbox/defs.h"

#include "belle_sip_tester_utils.h"

#include "linphone/api/c-types.h"
#include "mediastreamer2/msutils.h"
#include "mediastreamer2/msvolume.h"

#include "liblinphone_tester++.h"
#include "liblinphone_tester.h"
#include "linphone/api/c-account-params.h"
#include "linphone/api/c-account.h"
#include "linphone/api/c-address.h"
#include "linphone/api/c-auth-info.h"
#include "linphone/api/c-call-log.h"
#include "linphone/api/c-content.h"
#include "linphone/core.h"
#include "linphone/lpconfig.h"
#include "shared_tester_functions.h"
#include "tester_utils.h"

static void _call_early_media_followed_by_ringing(bool_t notify_all_ringings) {
	LinphoneCoreManager *marie = linphone_core_manager_new("empty_rc");
	bellesip::QuickSipAgent agent("sip.example.org", "tcp");
	LinphoneCall *call;
	linphone_core_enable_video_capture(marie->lc, FALSE);
	linphone_core_enable_video_display(marie->lc, FALSE);

	if (notify_all_ringings)
		linphone_config_set_int(linphone_core_get_config(marie->lc), "sip", "notify_all_ringings", 1);

	agent.setRequestHandler([](bellesip::QuickSipAgent &ag, const belle_sip_request_event_t *ev) -> bool {
		belle_sip_response_t *resp =
		    belle_sip_response_create_from_request(belle_sip_request_event_get_request(ev), 183);
		belle_sip_server_transaction_t *tr =
		    belle_sip_provider_create_server_transaction(ag.getProv(), belle_sip_request_event_get_request(ev));
		const std::string sdp = "v=0\r\n"
		                        "o=jehan-mac 2463217870 2463217870 IN IP4 192.168.0.18\r\n"
		                        "s=Talk\r\n"
		                        "c=IN IP4 192.168.0.18\r\n"
		                        "t=0 0\r\n"
		                        "m=audio 1023 RTP/AVP 0\r\n"
		                        "a=recvonly\r\n";
		belle_sip_message_add_header(BELLE_SIP_MESSAGE(resp),
		                             BELLE_SIP_HEADER(belle_sip_header_content_type_create("application", "sdp")));
		belle_sip_message_set_body(BELLE_SIP_MESSAGE(resp), sdp.c_str(), sdp.size());
		belle_sip_server_transaction_send_response(tr, resp);
		ag.doLater(
		    "send 180",
		    [tr, sdp]() {
			    belle_sip_response_t *resp = belle_sip_response_create_from_request(
			        belle_sip_transaction_get_request(BELLE_SIP_TRANSACTION(tr)), 180);
			    belle_sip_server_transaction_send_response(tr, resp);
		    },
		    1000);

		ag.doLater(
		    "accept call",
		    [tr, sdp]() {
			    belle_sip_response_t *resp = belle_sip_response_create_from_request(
			        belle_sip_transaction_get_request(BELLE_SIP_TRANSACTION(tr)), 200);
			    belle_sip_header_contact_t *ct = belle_sip_header_contact_new();
			    belle_sip_header_contact_set_automatic(ct, TRUE);
			    belle_sip_message_add_header(BELLE_SIP_MESSAGE(resp), BELLE_SIP_HEADER(ct));
			    belle_sip_message_add_header(
			        BELLE_SIP_MESSAGE(resp),
			        BELLE_SIP_HEADER(belle_sip_header_content_type_create("application", "sdp")));
			    belle_sip_message_set_body(BELLE_SIP_MESSAGE(resp), sdp.c_str(), sdp.size());
			    belle_sip_server_transaction_send_response(tr, resp);
		    },
		    2000);
		return false;
	});

	call = linphone_core_invite(marie->lc, agent.getListeningUriAsString().c_str());

	BC_ASSERT_TRUE(wait_for(marie->lc, NULL, &marie->stat.number_of_LinphoneCallOutgoingEarlyMedia, 1));
	BC_ASSERT_EQUAL(marie->stat.number_of_LinphoneCallOutgoingRinging, 0, int, "%i");
	/* check the audio stream is started */
	MediaStream *ms = linphone_call_get_stream(call, LinphoneStreamTypeAudio);
	if (BC_ASSERT_PTR_NOT_NULL(ms)) {
		BC_ASSERT_TRUE(media_stream_get_state(ms) == MSStreamStarted);
	}

	if (notify_all_ringings) {
		BC_ASSERT_TRUE(wait_for(marie->lc, NULL, &marie->stat.number_of_LinphoneCallOutgoingRinging, 1));
		MediaStream *ms = linphone_call_get_stream(call, LinphoneStreamTypeAudio);
		if (BC_ASSERT_PTR_NOT_NULL(ms)) {
			BC_ASSERT_TRUE(media_stream_get_state(ms) == MSStreamInitialized);
		}
	}

	agent.setRequestHandler([](bellesip::BasicSipAgent &ag, const belle_sip_request_event_t *ev) -> bool {
		(void)ag;
		belle_sip_request_t *req = belle_sip_request_event_get_request(ev);
		if (strcmp(belle_sip_request_get_method(req), "BYE") != 0) return false;
		belle_sip_response_t *resp =
		    belle_sip_response_create_from_request(belle_sip_request_event_get_request(ev), 200);
		belle_sip_provider_send_response(ag.getProv(), resp);
		return false;
	});
	BC_ASSERT_TRUE(wait_for(marie->lc, NULL, &marie->stat.number_of_LinphoneCallStreamsRunning, 1));

	if (!notify_all_ringings) {
		/* Make sure that we never get back to ringing state */
		BC_ASSERT_EQUAL(marie->stat.number_of_LinphoneCallOutgoingRinging, 0, int, "%i");
	}

	linphone_call_terminate(call);

	BC_ASSERT_TRUE(wait_for(marie->lc, NULL, &marie->stat.number_of_LinphoneCallEnd, 1));
	BC_ASSERT_TRUE(wait_for(marie->lc, NULL, &marie->stat.number_of_LinphoneCallReleased, 1));

	linphone_core_manager_destroy(marie);
}

static void call_early_media_followed_by_ringing(void) {
	_call_early_media_followed_by_ringing(FALSE);
}

static void call_early_media_followed_by_ringing_alternate_behavior(void) {
	_call_early_media_followed_by_ringing(TRUE);
}

static void call_challenged_after_180_base(bool_t with_account) {
	LinphoneCoreManager *marie = linphone_core_manager_new("empty_rc");
	bellesip::QuickSipAgent agent("sip.example.org", "tcp");
	LinphoneCall *call;

	LinphoneAuthInfo *ai =

	    linphone_factory_create_auth_info(linphone_factory_get(), "bob", NULL, "secret", NULL, "sip.example.org",
	                                      !!with_account ? "sip.example.org" : NULL);
	linphone_core_enable_video_capture(marie->lc, FALSE);
	linphone_core_enable_video_display(marie->lc, FALSE);
	linphone_core_add_auth_info(marie->lc, ai);

	LinphoneAddress *server_address = NULL;
	LinphoneAddress *identity_address = NULL;

	if (!!with_account) {
		const char *auth_username = linphone_auth_info_get_username(ai);
		const char *auth_domain = linphone_auth_info_get_domain(ai);
		char identity[256];
		snprintf(identity, sizeof(identity), "sip:%s@%s", auth_username, auth_domain);
		identity_address = linphone_address_new(identity);
		const char *realm = linphone_auth_info_get_realm(ai);

		LinphoneAccountParams *account_params = linphone_account_params_new(marie->lc, TRUE);
		char *agent_listening_uri = ms_strdup(agent.getListeningUriAsString().c_str());
		server_address = linphone_address_new(agent_listening_uri);
		linphone_account_params_set_server_address(account_params, server_address);
		bctbx_list_t *routes = bctbx_list_new(server_address);
		ms_message("Adding route %s to the default account", agent_listening_uri);
		linphone_account_params_set_routes_addresses(account_params, routes);
		bctbx_list_free(routes);

		ms_free(agent_listening_uri);
		linphone_account_params_set_register_enabled(account_params, FALSE);
		linphone_account_params_set_identity_address(account_params, identity_address);
		linphone_account_params_set_realm(account_params, realm);
		LinphoneAccount *account = linphone_account_new(marie->lc, account_params);
		linphone_account_params_unref(account_params);
		linphone_core_add_account(marie->lc, account);
		linphone_core_set_default_account(marie->lc, account);
		linphone_account_unref(account);
	}

	linphone_auth_info_unref(ai);

	linphone_core_set_label(marie->lc, "liblinphone");
	linphone_core_set_primary_contact(marie->lc, "sip:bob@localhost");

	agent.setRequestHandler([](bellesip::QuickSipAgent &ag, const belle_sip_request_event_t *ev) -> bool {
		belle_sip_response_t *resp =
		    belle_sip_response_create_from_request(belle_sip_request_event_get_request(ev), 180);
		belle_sip_server_transaction_t *tr =
		    belle_sip_provider_create_server_transaction(ag.getProv(), belle_sip_request_event_get_request(ev));
		belle_sip_server_transaction_send_response(tr, resp);
		ag.doLater(
		    "send 401",
		    [tr]() {
			    belle_sip_response_t *resp = belle_sip_response_create_from_request(
			        belle_sip_transaction_get_request(BELLE_SIP_TRANSACTION(tr)), 401);
			    belle_sip_header_www_authenticate_t *auth = belle_sip_header_www_authenticate_new();
			    belle_sip_header_www_authenticate_set_scheme(BELLE_SIP_HEADER_WWW_AUTHENTICATE(auth), "Digest");
			    belle_sip_header_www_authenticate_set_realm(BELLE_SIP_HEADER_WWW_AUTHENTICATE(auth), "sip.example.org");
			    belle_sip_header_www_authenticate_set_algorithm(BELLE_SIP_HEADER_WWW_AUTHENTICATE(auth), "MD5");
			    belle_sip_header_www_authenticate_set_nonce(BELLE_SIP_HEADER_WWW_AUTHENTICATE(auth),
			                                                "abcdefghijklmnopqrstuvwxyz");
			    belle_sip_message_add_header(BELLE_SIP_MESSAGE(resp), BELLE_SIP_HEADER(auth));
			    belle_sip_server_transaction_send_response(tr, resp);
		    },
		    1000);
		return false;
	});

	LinphoneCallParams *call_params = linphone_core_create_call_params(marie->lc, NULL);
	LinphoneAccount *default_account = linphone_core_get_default_account(marie->lc);
	linphone_call_params_set_account(call_params, default_account);
	call = linphone_core_invite_with_params(marie->lc, agent.getListeningUriAsString().c_str(), call_params);
	linphone_call_params_unref(call_params);

	BC_ASSERT_TRUE(wait_for(marie->lc, NULL, &marie->stat.number_of_LinphoneCallOutgoingRinging, 1));
	/* we shall receive a new INVITE with Authorization, this time answer it with 200 OK */

	agent.setRequestHandler([](bellesip::QuickSipAgent &ag, const belle_sip_request_event_t *ev) -> bool {
		belle_sip_request_t *req = belle_sip_request_event_get_request(ev);

		if (strcmp(belle_sip_request_get_method(req), "INVITE") == 0) {
			belle_sip_object_ref(req);
			ag.doLater(
			    "answer call",
			    [&ag, req]() {
				    auto tr = belle_sip_provider_create_server_transaction(ag.getProv(), req);
				    const std::string sdp = "v=0\r\n"
				                            "o=jehan-mac 2463217870 2463217870 IN IP4 192.168.0.18\r\n"
				                            "s=Talk\r\n"
				                            "c=IN IP4 192.168.0.18\r\n"
				                            "t=0 0\r\n"
				                            "m=audio 7078 RTP/AVP 0\r\n"
				                            "a=inactive\r\n";
				    belle_sip_response_t *resp = belle_sip_response_create_from_request(
				        belle_sip_transaction_get_request(BELLE_SIP_TRANSACTION(tr)), 200);
				    belle_sip_header_contact_t *ct = belle_sip_header_contact_new();
				    belle_sip_header_contact_set_automatic(ct, TRUE);
				    belle_sip_message_add_header(BELLE_SIP_MESSAGE(resp), BELLE_SIP_HEADER(ct));
				    belle_sip_message_add_header(
				        BELLE_SIP_MESSAGE(resp),
				        BELLE_SIP_HEADER(belle_sip_header_content_type_create("application", "sdp")));
				    belle_sip_message_set_body(BELLE_SIP_MESSAGE(resp), sdp.c_str(), sdp.size());
				    belle_sip_server_transaction_send_response(tr, resp);
				    belle_sip_object_unref(req);
			    },
			    1000);
		}
		return false;
	});

	/* it goes to PausedByRemote because no streams are active */
	BC_ASSERT_TRUE(wait_for(marie->lc, NULL, &marie->stat.number_of_LinphoneCallPausedByRemote, 1));

	agent.setRequestHandler([](bellesip::BasicSipAgent &ag, const belle_sip_request_event_t *ev) -> bool {
		(void)ag;
		belle_sip_request_t *req = belle_sip_request_event_get_request(ev);
		if (strcmp(belle_sip_request_get_method(req), "BYE") != 0) return false;
		belle_sip_response_t *resp =
		    belle_sip_response_create_from_request(belle_sip_request_event_get_request(ev), 200);
		belle_sip_provider_send_response(ag.getProv(), resp);
		return false;
	});

	linphone_call_terminate(call);

	BC_ASSERT_TRUE(wait_for(marie->lc, NULL, &marie->stat.number_of_LinphoneCallEnd, 1));
	BC_ASSERT_TRUE(wait_for(marie->lc, NULL, &marie->stat.number_of_LinphoneCallReleased, 1));
	linphone_core_manager_destroy(marie);
	if (identity_address) linphone_address_unref(identity_address);
	if (server_address) linphone_address_unref(server_address);
}

static void call_challenged_after_180(void) {
	call_challenged_after_180_base(FALSE);
}

static void call_challenged_after_180_with_account(void) {
	call_challenged_after_180_base(TRUE);
}

/* The agent accepts the REGISTER, challenges a REFER without credentials and accepts an authenticated one. */
static void set_ipbx_request_handler(bellesip::QuickSipAgent &agent,
                                     std::atomic<int> &challengedReferCount,
                                     std::atomic<int> &authenticatedReferCount) {
	agent.setRequestHandler([&challengedReferCount, &authenticatedReferCount](
	                            bellesip::QuickSipAgent &ag, const belle_sip_request_event_t *ev) -> bool {
		belle_sip_request_t *req = belle_sip_request_event_get_request(ev);
		const std::string method = belle_sip_request_get_method(req);
		if (method == "ACK") return false;
		int code = 200;
		if (method == "REFER") {
			if (belle_sip_message_get_header(BELLE_SIP_MESSAGE(req), BELLE_SIP_AUTHORIZATION) ||
			    belle_sip_message_get_header(BELLE_SIP_MESSAGE(req), BELLE_SIP_PROXY_AUTHORIZATION)) {
				authenticatedReferCount++;
				code = 202;
			} else {
				challengedReferCount++;
				code = 401;
			}
		}
		belle_sip_server_transaction_t *tr = belle_sip_provider_create_server_transaction(ag.getProv(), req);
		belle_sip_response_t *resp = belle_sip_response_create_from_request(req, code);
		if (code == 401) {
			belle_sip_header_www_authenticate_t *auth = belle_sip_header_www_authenticate_new();
			belle_sip_header_www_authenticate_set_scheme(auth, "Digest");
			belle_sip_header_www_authenticate_set_realm(auth, "sip.example.org");
			belle_sip_header_www_authenticate_set_algorithm(auth, "MD5");
			belle_sip_header_www_authenticate_set_nonce(auth, "abcdefghijklmnopqrstuvwxyz");
			belle_sip_message_add_header(BELLE_SIP_MESSAGE(resp), BELLE_SIP_HEADER(auth));
		}
		if (method == "REGISTER") {
			/* As a registrar must, the agent returns the binding it saved: the account takes its contact address
			 * from it. */
			belle_sip_header_contact_t *contact = belle_sip_message_get_header_by_type(req, belle_sip_header_contact_t);
			belle_sip_header_expires_t *expires = belle_sip_message_get_header_by_type(req, belle_sip_header_expires_t);
			bool unregister = (expires && belle_sip_header_expires_get_expires(expires) == 0) ||
			                  (contact && belle_sip_header_contact_get_expires(contact) == 0);
			if (contact && !unregister) {
				belle_sip_message_add_header(BELLE_SIP_MESSAGE(resp),
				                             BELLE_SIP_HEADER(belle_sip_object_clone(BELLE_SIP_OBJECT(contact))));
			}
		}
		belle_sip_server_transaction_send_response(tr, resp);
		return false;
	});
}

/*
 * The contact address is both the request URI and the To of the INVITE. The To is parsed rather than created, because
 * belle_sip_header_to_create() would remove the port of the contact address. A port is not allowed in the To by
 * RFC 3261, so a client transaction would refuse to send the INVITE: it is sent statelessly.
 */
static void send_invite_to_contact_address(bellesip::QuickSipAgent &agent, const std::string &contactUri) {
	belle_sip_main_loop_cpp_do_later(belle_sip_stack_get_main_loop(agent.getStack()), [&agent, contactUri]() {
		belle_sip_provider_t *prov = agent.getProv();
		const std::string toHeader = "To: <" + contactUri + ">";
		belle_sip_request_t *invite = belle_sip_request_create(
		    belle_sip_uri_parse(contactUri.c_str()), "INVITE", belle_sip_provider_create_call_id(prov),
		    belle_sip_header_cseq_create(20, "INVITE"),
		    belle_sip_header_from_create2("sip:alice@sip.example.org", BELLE_SIP_RANDOM_TAG),
		    belle_sip_header_to_parse(toHeader.c_str()), belle_sip_header_via_new(), 70);
		belle_sip_header_contact_t *inviteContact = belle_sip_header_contact_new();
		belle_sip_header_address_set_uri(BELLE_SIP_HEADER_ADDRESS(inviteContact), belle_sip_uri_new());
		belle_sip_uri_set_user(belle_sip_header_address_get_uri(BELLE_SIP_HEADER_ADDRESS(inviteContact)), "alice");
		belle_sip_header_contact_set_automatic(inviteContact, TRUE);
		belle_sip_message_add_header(BELLE_SIP_MESSAGE(invite), BELLE_SIP_HEADER(inviteContact));
		const std::string sdp = "v=0\r\n"
		                        "o=alice 2463217870 2463217870 IN IP4 127.0.0.1\r\n"
		                        "s=Talk\r\n"
		                        "c=IN IP4 127.0.0.1\r\n"
		                        "t=0 0\r\n"
		                        "m=audio 7078 RTP/AVP 0\r\n"
		                        "a=inactive\r\n";
		belle_sip_message_add_header(BELLE_SIP_MESSAGE(invite),
		                             BELLE_SIP_HEADER(belle_sip_header_content_type_create("application", "sdp")));
		belle_sip_message_set_body(BELLE_SIP_MESSAGE(invite), sdp.c_str(), sdp.size());
		belle_sip_provider_send_request(prov, invite);
	});
}

/*
 * Acknowledges the 200 OK that an account sends for the INVITE of send_invite_to_contact_address(). This INVITE has no
 * client transaction, so belle-sip builds no ACK, and only gives the 200 OK, which matches no transaction, to the
 * listeners of the provider: the modules of the agent never see it. Without an ACK, the account retransmits the 200 OK,
 * then ends the call with a BYE. The provider belongs to the thread of the agent: the listener is added and removed in
 * this thread.
 */
class AckListener {
public:
	AckListener() {
		belle_sip_listener_callbacks_t callbacks = {};
		callbacks.process_response_event = onResponse;
		mListener = belle_sip_listener_create_from_callbacks(&callbacks, this);
	}
	~AckListener() {
		belle_sip_object_unref(mListener);
	}
	AckListener(const AckListener &) = delete;
	AckListener &operator=(const AckListener &) = delete;

	void addTo(bellesip::QuickSipAgent &agent) {
		mProvider = agent.getProv();
		belle_sip_main_loop_cpp_do_later(belle_sip_stack_get_main_loop(agent.getStack()),
		                                 [this] { belle_sip_provider_add_sip_listener(mProvider, mListener); });
	}

	void removeFrom(bellesip::QuickSipAgent &agent, Linphone::Tester::BcAssert &asserter) {
		belle_sip_main_loop_cpp_do_later(belle_sip_stack_get_main_loop(agent.getStack()), [this] {
			belle_sip_provider_remove_sip_listener(mProvider, mListener);
			mRemoved = true;
		});
		BC_ASSERT_TRUE(asserter.wait([this] { return mRemoved.load(); }));
	}

	bool ackSent() const {
		return mAckSent;
	}

private:
	/* Builds the ACK as a UAC must (RFC 3261, 13.2.2.4), and sends it without a transaction too. */
	static void onResponse(void *userCtx, const belle_sip_response_event_t *event) {
		auto self = static_cast<AckListener *>(userCtx);
		belle_sip_response_t *response = belle_sip_response_event_get_response(event);
		belle_sip_message_t *message = BELLE_SIP_MESSAGE(response);
		belle_sip_header_cseq_t *cseq = belle_sip_message_get_header_by_type(message, belle_sip_header_cseq_t);
		belle_sip_header_contact_t *contact = belle_sip_message_get_header_by_type(message, belle_sip_header_contact_t);
		if (!cseq || !contact || belle_sip_response_get_status_code(response) != 200 ||
		    strcmp(belle_sip_header_cseq_get_method(cseq), "INVITE") != 0)
			return;
		belle_sip_uri_t *contactUri = belle_sip_header_address_get_uri(BELLE_SIP_HEADER_ADDRESS(contact));
		belle_sip_object_t *callId =
		    BELLE_SIP_OBJECT(belle_sip_message_get_header_by_type(message, belle_sip_header_call_id_t));
		belle_sip_object_t *from =
		    BELLE_SIP_OBJECT(belle_sip_message_get_header_by_type(message, belle_sip_header_from_t));
		belle_sip_object_t *to = BELLE_SIP_OBJECT(belle_sip_message_get_header_by_type(message, belle_sip_header_to_t));
		belle_sip_request_t *ack =
		    belle_sip_request_create(BELLE_SIP_URI(belle_sip_object_clone(BELLE_SIP_OBJECT(contactUri))), "ACK",
		                             BELLE_SIP_HEADER_CALL_ID(belle_sip_object_clone(callId)),
		                             belle_sip_header_cseq_create(belle_sip_header_cseq_get_seq_number(cseq), "ACK"),
		                             BELLE_SIP_HEADER_FROM(belle_sip_object_clone(from)),
		                             BELLE_SIP_HEADER_TO(belle_sip_object_clone(to)), belle_sip_header_via_new(), 70);
		belle_sip_provider_send_request(self->mProvider, ack);
		self->mAckSent = true;
	}

	belle_sip_listener_t *mListener = nullptr;
	belle_sip_provider_t *mProvider = nullptr;
	/* Written by the thread of the agent. */
	std::atomic<bool> mAckSent{false};
	std::atomic<bool> mRemoved{false};
};

/*
 * An IPBX may send an incoming call to the contact address an account registered, and put this contact address in the
 * To header instead of the identity of the account. The requests sent in the dialog of this call then have the contact
 * address as From. When the IPBX challenges the REFER of a call transfer, the REFER must be authenticated with the
 * credentials of the account, whose domain is the one of its identity.
 * The variant with a contact address shared by two accounts enables account strict matching, so that the account is not
 * guessed from the username of the To: it must be found by its contact address. The call is assigned to the first
 * account added to the core.
 */
static void call_transfer_challenged_in_call_to_contact_address_base(bool_t strictMatching,
                                                                     bool_t contactAddressShared) {
	/* Written by the thread of the agent: declared before it, so that they outlive it. */
	std::atomic<int> challengedReferCount{0};
	std::atomic<int> authenticatedReferCount{0};
	AckListener ackListener;
	LinphoneCoreManager *marie = linphone_core_manager_new("empty_rc");
	bellesip::QuickSipAgent agent("sip.example.org");
	Linphone::Tester::BcAssert asserter;
	asserter.addCustomIterate([marie] { linphone_core_iterate(marie->lc); });

	linphone_core_enable_video_capture(marie->lc, FALSE);
	linphone_core_enable_video_display(marie->lc, FALSE);
	linphone_core_enable_account_strict_matching(marie->lc, strictMatching);
	/* The agent sends the call to the contact address: the core must listen on a port. */
	LinphoneTransports *transports = linphone_core_get_transports(marie->lc);
	linphone_transports_set_udp_port(transports, LC_SIP_TRANSPORT_RANDOM);
	linphone_core_set_transports(marie->lc, transports);
	linphone_transports_unref(transports);

	LinphoneAuthInfo *ai = linphone_factory_create_auth_info(linphone_factory_get(), "bob", NULL, "secret", NULL,
	                                                         "sip.example.org", "sip.example.org");
	linphone_core_add_auth_info(marie->lc, ai);
	linphone_auth_info_unref(ai);

	LinphoneAddress *identityAddress = linphone_address_new("sip:bob@sip.example.org");
	LinphoneAddress *serverAddress = linphone_address_new(agent.getListeningUriAsString().c_str());
	LinphoneAccountParams *accountParams = linphone_account_params_new(marie->lc, TRUE);
	linphone_account_params_set_identity_address(accountParams, identityAddress);
	linphone_account_params_set_server_address(accountParams, serverAddress);
	linphone_account_params_set_realm(accountParams, "sip.example.org");
	linphone_account_params_enable_register(accountParams, TRUE);
	LinphoneAccount *account = linphone_account_new(marie->lc, accountParams);
	/* An account with the same username and transport registers the same contact address. */
	LinphoneAccount *otherAccount = NULL;
	if (contactAddressShared) {
		LinphoneAccountParams *otherAccountParams = linphone_account_params_clone(accountParams);
		LinphoneAddress *otherIdentityAddress = linphone_address_new("sip:bob@other.example.org");
		linphone_account_params_set_identity_address(otherAccountParams, otherIdentityAddress);
		linphone_address_unref(otherIdentityAddress);
		otherAccount = linphone_account_new(marie->lc, otherAccountParams);
		linphone_account_params_unref(otherAccountParams);
	}
	linphone_account_params_unref(accountParams);
	linphone_address_unref(serverAddress);

	set_ipbx_request_handler(agent, challengedReferCount, authenticatedReferCount);
	linphone_core_add_account(marie->lc, account);
	if (otherAccount) linphone_core_add_account(marie->lc, otherAccount);
	BC_ASSERT_TRUE(wait_for(marie->lc, NULL, &marie->stat.number_of_LinphoneRegistrationOk, otherAccount ? 2 : 1));

	const LinphoneAddress *contactAddress = linphone_account_get_contact_address(account);
	if (BC_ASSERT_PTR_NOT_NULL(contactAddress)) {
		if (otherAccount) {
			const LinphoneAddress *otherContactAddress = linphone_account_get_contact_address(otherAccount);
			if (BC_ASSERT_PTR_NOT_NULL(otherContactAddress)) {
				BC_ASSERT_TRUE(linphone_address_weak_equal(otherContactAddress, contactAddress));
			}
		}
		char *contact = linphone_address_as_string_uri_only(contactAddress);
		const std::string contactUri(contact);
		bctbx_free(contact);

		ackListener.addTo(agent);
		send_invite_to_contact_address(agent, contactUri);

		BC_ASSERT_TRUE(wait_for(marie->lc, NULL, &marie->stat.number_of_LinphoneCallIncomingReceived, 1));
		const bctbx_list_t *calls = linphone_core_get_calls(marie->lc);
		LinphoneCall *call = calls ? (LinphoneCall *)calls->data : NULL;
		if (BC_ASSERT_PTR_NOT_NULL(call)) {
			/* The account of the call is found by its contact address, the first one added when it is shared, and the
			 * call is reported for its identity. */
			BC_ASSERT_PTR_EQUAL(linphone_call_params_get_account(linphone_call_get_current_params(call)), account);
			BC_ASSERT_TRUE(linphone_address_weak_equal(
			    linphone_call_log_get_to_address(linphone_call_get_call_log(call)), identityAddress));

			linphone_call_accept(call);
			BC_ASSERT_TRUE(asserter.wait([&ackListener] { return ackListener.ackSent(); }));

			LinphoneAddress *referToAddress = linphone_address_new("sip:carol@sip.example.org");
			BC_ASSERT_EQUAL(linphone_call_transfer_to(call, referToAddress), 0, int, "%d");
			linphone_address_unref(referToAddress);
			/* The REFER is challenged once, then sent again with the credentials of the account, without asking the
			 * application for them. */
			BC_ASSERT_TRUE(asserter.wait([&authenticatedReferCount] { return authenticatedReferCount.load() == 1; }));
			BC_ASSERT_EQUAL(challengedReferCount.load(), 1, int, "%d");
			BC_ASSERT_EQUAL(marie->stat.number_of_authentication_info_requested, 0, int, "%d");

			linphone_call_terminate(call);
			BC_ASSERT_TRUE(wait_for(marie->lc, NULL, &marie->stat.number_of_LinphoneCallEnd, 1));
			BC_ASSERT_TRUE(wait_for(marie->lc, NULL, &marie->stat.number_of_LinphoneCallReleased, 1));
		}

		ackListener.removeFrom(agent, asserter);
	}

	if (otherAccount) linphone_account_unref(otherAccount);
	linphone_account_unref(account);
	linphone_address_unref(identityAddress);
	linphone_core_manager_destroy(marie);
}

static void call_transfer_challenged_in_call_to_contact_address(void) {
	call_transfer_challenged_in_call_to_contact_address_base(FALSE, FALSE);
}

static void call_transfer_challenged_in_call_to_shared_contact_address_strict_matching(void) {
	call_transfer_challenged_in_call_to_contact_address_base(TRUE, TRUE);
}

static test_t call_twisted_cases_tests[] = {
    {"Call being answered with 183 then 180", call_early_media_followed_by_ringing},
    {"Call being answered with 183 then 180 - alternate behavior",
     call_early_media_followed_by_ringing_alternate_behavior},
    {"Call challenged after 180", call_challenged_after_180},
    {"Call challenged after 180 with account", call_challenged_after_180_with_account},
    {"Call transfer challenged in a call to the contact address", call_transfer_challenged_in_call_to_contact_address},
    {"Call transfer challenged in a call to a contact address shared by two accounts with strict matching",
     call_transfer_challenged_in_call_to_shared_contact_address_strict_matching}};

test_suite_t call_twisted_cases_suite = {"Call twisted cases",
                                         NULL,
                                         NULL,
                                         liblinphone_tester_before_each,
                                         liblinphone_tester_after_each,
                                         sizeof(call_twisted_cases_tests) / sizeof(call_twisted_cases_tests[0]),
                                         call_twisted_cases_tests,
                                         10 /*average time*/};
