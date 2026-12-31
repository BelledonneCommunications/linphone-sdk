/*
 * Copyright (c) 2010-2026 Belledonne Communications SARL.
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

#include "bctoolbox/defs.h"

#include "linphone/core.h"
#include "linphone/logging.h"

#include "tester_utils.h"

#include "liblinphone_tester.h"
#include "shared_tester_functions.h"

#ifdef __APPLE__
#include "TargetConditionals.h"
#endif

static FILE *log_file = NULL;

static const char *liblinphone_helper =
    "\t\t\t--dns-server <hostname or ip address> (specify the DNS server of the flexisip-tester infrastructure used "
    "for the test)\n"
    "\t\t\t--keep-recorded-files\n"
    "\t\t\t--disable-leak-detector\n"
    "\t\t\t--disable-tls-support\n"
    "\t\t\t--no-ipv6 (turn off IPv6 in LinphoneCore, tests requiring IPv6 will be skipped)\n"
    "\t\t\t--ipv6-probing-address IPv6 addr used to probe connectivity, default is 2a01:e00::2)\n"
    "\t\t\t--show-account-manager-logs (show temporary test account creation logs)\n"
    "\t\t\t--no-account-creator (use file database flexisip for account creation)\n"
    "\t\t\t--file-transfer-server-url <url> - override the default "
    "https://transfer.example.org:9444/http-file-transfer-server/hft.php\n"
    "\t\t\t--domain <test sip domain>	(deprecated)\n"
    "\t\t\t--auth-domain <test auth domain>	(deprecated)\n"
    "\t\t\t--dns-hosts </etc/hosts -like file to used to override DNS names or 'none' for no overriding (default: "
    "tester_hosts)> (deprecated)\n"
    "\t\t\t--max-failed  max number of failed tests until program exit with return code 1. Current default is 2\n"
    "\t\t\t--max-cpucount max number of cpu declared at mediastremaer2 level Current default is 2";

typedef struct _MireData {
	MSVideoSize vsize;
	MSPicture pict;
	int index;
	uint64_t starttime;
	float fps;
	mblk_t *pic;
	bool_t keep_fps;
} MireData;

/*
 * Returns the list of ip address for the supplied host name using libc's dns resolver.
 * They are returned as a bctx_list_t of char*, to be freed with bctbx_list_free_with_data(list, bctbx_free).
 */
bctbx_list_t *liblinphone_tester_resolve_name_to_ip_address(const char *name) {
	struct addrinfo *ai, *ai_it;
	struct addrinfo hints;
	bctbx_list_t *ret = NULL;
	int err;

	memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_DGRAM;

	err = getaddrinfo(name, NULL, &hints, &ai);
	if (err != 0) {
		return NULL;
	}
	for (ai_it = ai; ai_it != NULL; ai_it = ai_it->ai_next) {
		char ipaddress[NI_MAXHOST] = {0};
		err = getnameinfo(ai_it->ai_addr, (socklen_t)ai_it->ai_addrlen, ipaddress, sizeof(ipaddress), NULL, 0,
		                  NI_NUMERICHOST | NI_NUMERICSERV);
		if (err != 0) {
			ms_error("liblinphone_tester_resolve_name_to_ip_address(): getnameinfo() error : %s", gai_strerror(err));
			continue;
		}
		ret = bctbx_list_append(ret, bctbx_strdup(ipaddress));
	}
	freeaddrinfo(ai);
	return ret;
}

bctbx_list_t *liblinphone_tester_remove_v6_addr(bctbx_list_t *l) {
	bctbx_list_t *it;
	for (it = l; it != NULL;) {
		char *ip = (char *)l->data;
		if (strchr(ip, ':')) {
			l = bctbx_list_erase_link(l, it);
			bctbx_free(ip);
			it = l;
		} else it = it->next;
	}
	return l;
}

static int liblinphone_tester_start(int argc, char *argv[]) {
	int i;
	int ret;
	int liblinphone_max_failed_tests_threshold = 0;

#ifdef __linux__
	/* Hack to tell mediastreamer2 alsa plugin to not detect direct driver interface ('sysdefault' card), because
	 * it makes ioctls to the driver that hang the system a few seconds on some platforms (observed on Mac+Parallels).
	 * This doesn't prevent alsa to be used during tests, it will be the case with 'default' card.
	 */
	setenv("MS_ALSA_USE_HW", "0", 0);
#endif
	liblinphone_tester_init(NULL);
	linphone_core_set_log_level(ORTP_ERROR);

#ifdef HAVE_CONFIG_H
	// If the tester is not installed we configure it, so it can be launched without installing
	if (!liblinphone_tester_is_executable_installed(argv[0], "rcfiles/marie_rc")) {
		bc_tester_set_resource_dir_prefix(LIBLINPHONE_LOCAL_RESOURCE_LOCATION);
		printf("Resource dir set to %s\n", LIBLINPHONE_LOCAL_RESOURCE_LOCATION);

		liblinphone_tester_add_grammar_loader_path(VCARD_LOCAL_GRAMMAR_LOCATION);
		liblinphone_tester_add_grammar_loader_path(SDP_LOCAL_GRAMMAR_LOCATION);
		liblinphone_tester_add_grammar_loader_path(SIP_LOCAL_GRAMMAR_LOCATION);
		liblinphone_tester_add_grammar_loader_path(LIBLINPHONE_LOCAL_GRAMMARS_LOCATION);

#ifdef HAVE_SOCI
		liblinphone_tester_add_soci_search_path(SOCI_LOCAL_PLUGINS_LOCATION);
#endif
	}
#endif

	for (i = 1; i < argc; ++i) {
		if (strcmp(argv[i], "--domain") == 0) {
			CHECK_ARG("--domain", ++i, argc);
			test_domain = argv[i];
		} else if (strcmp(argv[i], "--auth-domain") == 0) {
			CHECK_ARG("--auth-domain", ++i, argc);
			auth_domain = argv[i];
		} else if (strcmp(argv[i], "--dns-hosts") == 0) {
			CHECK_ARG("--dns-hosts", ++i, argc);
			userhostsfile = argv[i];
			flexisip_tester_dns_server = NULL; /* host file is provided, do not use dns server.*/
		} else if (strcmp(argv[i], "--file-transfer-server-url") == 0) {
			CHECK_ARG("--file-transfer-server-url", ++i, argc);
			file_transfer_url = argv[i];
		} else if (strcmp(argv[i], "--dns-server") == 0) {
			CHECK_ARG("--dns-server", ++i, argc);
			flexisip_tester_dns_server = argv[i];
		} else if (strcmp(argv[i], "--keep-recorded-files") == 0) {
			liblinphone_tester_keep_recorded_files(TRUE);
		} else if (strcmp(argv[i], "--disable-leak-detector") == 0) {
			liblinphone_tester_disable_leak_detector(TRUE);
		} else if (strcmp(argv[i], "--disable-tls-support") == 0) {
			liblinphone_tester_tls_support_disabled = TRUE;
		} else if (strcmp(argv[i], "--no-ipv6") == 0) {
			liblinphonetester_ipv6 = FALSE;
		} else if (strcmp(argv[i], "--ipv6-probing-address") == 0) {
			CHECK_ARG("--ipv6-probing-address", ++i, argc);
			liblinphone_tester_ipv6_probing_address = argv[i];
		} else if (strcmp(argv[i], "--show-account-manager-logs") == 0) {
			liblinphonetester_show_account_manager_logs = TRUE;
		} else if (strcmp(argv[i], "--no-account-creator") == 0) {
			liblinphonetester_no_account_creator = TRUE;
		} else if (strcmp(argv[i], "--max-failed") == 0) {
			CHECK_ARG("--max-failed", ++i, argc);
			liblinphone_max_failed_tests_threshold = atoi(argv[i]);
		} else if (strcmp(argv[i], "--max-cpucount") == 0) {
			CHECK_ARG("--max-cpucount", ++i, argc);
			liblinphone_tester_max_cpu_count = atoi(argv[i]);
		} else {
			int bret = bc_tester_parse_args(argc, argv, i);
			if (bret > 0) {
				i += bret - 1;
				continue;
			} else if (bret < 0) {
				bc_tester_helper(argv[0], liblinphone_helper);
			}
			return bret;
		}
	}

	bc_tester_set_max_failed_tests_threshold(liblinphone_max_failed_tests_threshold);

	if (flexisip_tester_dns_server != NULL) {
		/*
		 * We have to remove ipv6 addresses because flexisip-tester internally uses a dnsmasq configuration that does
		 * not listen on ipv6.
		 */
		flexisip_tester_dns_ip_addresses = liblinphone_tester_remove_v6_addr(
		    liblinphone_tester_resolve_name_to_ip_address(flexisip_tester_dns_server));
		if (flexisip_tester_dns_ip_addresses == NULL) {
			ms_error("Cannot resolve the flexisip-tester's dns server name '%s'.", flexisip_tester_dns_server);
			return -1;
		}
	}
	ret = bc_tester_start(argv[0]);
	if (flexisip_tester_dns_ip_addresses) {
		bctbx_list_free_with_data(flexisip_tester_dns_ip_addresses, bctbx_free);
		flexisip_tester_dns_ip_addresses = NULL;
	}
	return ret;
}

static void liblinphone_tester_stop(void) {
	liblinphone_tester_uninit();
}

#ifdef __ANDROID__

#include <android/log.h>
#include <jni.h>
#define CALLBACK_BUFFER_SIZE 1024

static JNIEnv *current_env = NULL;
static jobject current_obj = 0;
jobject system_context = 0; // Application context
static const char *LogDomain = "liblinphone_tester";

int main(int argc, char **argv);

static jstring get_jstring_from_char(JNIEnv *env, const char *cString) {
	int len;
	jmethodID constructorString;
	jbyteArray bytesArray = NULL;
	jstring javaString = NULL;
	jclass classString = (*env)->FindClass(env, "java/lang/String");
	if (classString == NULL) {
		bctbx_error("Cannot find java.lang.String class.\n");
		goto error;
	}

	constructorString = (*env)->GetMethodID(env, classString, "<init>", "([BLjava/lang/String;)V");
	if (constructorString == NULL) {
		bctbx_error("Cannot find String <init> method.\n");
		goto error;
	}

	len = (int)strlen(cString);
	bytesArray = (*env)->NewByteArray(env, len);

	if (bytesArray) {
		(*env)->SetByteArrayRegion(env, bytesArray, 0, len, (jbyte *)cString);
		jstring UTF8 = (*env)->NewStringUTF(env, "UTF8");
		javaString = (jstring)(*env)->NewObject(env, classString, constructorString, bytesArray, UTF8);
		(*env)->DeleteLocalRef(env, bytesArray);
		(*env)->DeleteLocalRef(env, UTF8);
	}

error:
	if (classString) (*env)->DeleteLocalRef(env, classString);

	return javaString;
}

void liblinphone_android_log_handler(int prio, const char *fmt, va_list args) {
	char str[4096];
	char *current;
	char *next;

	vsnprintf(str, sizeof(str) - 1, fmt, args);
	str[sizeof(str) - 1] = '\0';
	if (strlen(str) < 512) {
		__android_log_write(prio, LogDomain, str);
	} else {
		current = str;
		while ((next = strchr(current, '\n')) != NULL) {
			*next = '\0';
			__android_log_write(prio, LogDomain, current);
			current = next + 1;
		}
		__android_log_write(prio, LogDomain, current);
	}
}

static void liblinphone_android_ortp_log_handler(BCTBX_UNUSED(const char *domain),
                                                 OrtpLogLevel lev,
                                                 const char *fmt,
                                                 va_list args) {
	int prio;
	switch (lev) {
		case ORTP_DEBUG:
			prio = ANDROID_LOG_DEBUG;
			break;
		case ORTP_MESSAGE:
			prio = ANDROID_LOG_INFO;
			break;
		case ORTP_WARNING:
			prio = ANDROID_LOG_WARN;
			break;
		case ORTP_ERROR:
			prio = ANDROID_LOG_ERROR;
			break;
		case ORTP_FATAL:
			prio = ANDROID_LOG_FATAL;
			break;
		default:
			prio = ANDROID_LOG_DEFAULT;
			break;
	}
	liblinphone_android_log_handler(prio, fmt, args);
}

static void liblinphone_android_bctbx_log_handler(BCTBX_UNUSED(const char *domain),
                                                  BctbxLogLevel lev,
                                                  const char *fmt,
                                                  va_list args) {
	int prio;
	switch (lev) {
		case BCTBX_LOG_DEBUG:
			prio = ANDROID_LOG_DEBUG;
			break;
		case BCTBX_LOG_MESSAGE:
			prio = ANDROID_LOG_INFO;
			break;
		case BCTBX_LOG_WARNING:
			prio = ANDROID_LOG_WARN;
			break;
		case BCTBX_LOG_ERROR:
			prio = ANDROID_LOG_ERROR;
			break;
		case BCTBX_LOG_FATAL:
			prio = ANDROID_LOG_FATAL;
			break;
		default:
			prio = ANDROID_LOG_DEFAULT;
			break;
	}
	liblinphone_android_log_handler(prio, fmt, args);
}

void bcunit_android_trace_handler(int level, const char *fmt, va_list args) {
	char buffer[CALLBACK_BUFFER_SIZE];
	jstring javaString;
	jclass cls;
	jmethodID method;
	jint javaLevel = level;
	JNIEnv *env = current_env;
	if (env == NULL) return;
	vsnprintf(buffer, CALLBACK_BUFFER_SIZE, fmt, args);
	javaString = (*env)->NewStringUTF(env, buffer);
	cls = (*env)->GetObjectClass(env, current_obj);
	method = (*env)->GetMethodID(env, cls, "printLog", "(ILjava/lang/String;)V");
	(*env)->CallVoidMethod(env, current_obj, method, javaLevel, javaString);
	(*env)->DeleteLocalRef(env, javaString);
	(*env)->DeleteLocalRef(env, cls);
}

JNIEXPORT void JNICALL Java_org_linphone_tester_Tester_setApplicationContext(JNIEnv *env,
                                                                             BCTBX_UNUSED(jclass obj),
                                                                             jobject context) {
	system_context = (jobject)(*env)->NewGlobalRef(env, context);
}

JNIEXPORT void JNICALL Java_org_linphone_tester_Tester_removeApplicationContext(JNIEnv *env, BCTBX_UNUSED(jclass obj)) {
	if (system_context) {
		(*env)->DeleteGlobalRef(env, system_context);
		system_context = 0;
	}
}

JNIEXPORT jint JNICALL Java_org_linphone_tester_Tester_run(JNIEnv *env, jobject obj, jobjectArray stringArray) {
	int i, ret;
	int argc = (*env)->GetArrayLength(env, stringArray);
	char **argv = (char **)malloc(sizeof(char *) * argc);

	for (i = 0; i < argc; i++) {
		jstring string = (jstring)(*env)->GetObjectArrayElement(env, stringArray, i);
		const char *rawString = (const char *)(*env)->GetStringUTFChars(env, string, 0);
		argv[i] = strdup(rawString);
		(*env)->ReleaseStringUTFChars(env, string, rawString);
	}
	current_env = env;
	current_obj = obj;
	bc_set_trace_handler(bcunit_android_trace_handler);
	ret = main(argc, argv);
	current_env = NULL;
	bc_set_trace_handler(NULL);
	for (i = 0; i < argc; i++) {
		free(argv[i]);
	}
	free(argv);
	return ret;
}

JNIEXPORT jstring JNICALL Java_org_linphone_tester_Tester_run2(JNIEnv *env, jobject obj, jobjectArray stringArray) {
	int i, ret;
	int argc = (*env)->GetArrayLength(env, stringArray);
	char **argv = (char **)malloc(sizeof(char *) * argc);

	for (i = 0; i < argc; i++) {
		jstring string = (jstring)(*env)->GetObjectArrayElement(env, stringArray, i);
		const char *rawString = (const char *)(*env)->GetStringUTFChars(env, string, 0);
		argv[i] = strdup(rawString);
		(*env)->ReleaseStringUTFChars(env, string, rawString);
	}
	current_env = env;
	current_obj = obj;
	bc_set_trace_handler(bcunit_android_trace_handler);
	ret = liblinphone_tester_start(argc, argv);

	jstring failedAsserts = NULL;
	if (ret != 0) {
		char *failed_asserts = bc_tester_get_failed_asserts();
		failedAsserts = get_jstring_from_char(env, failed_asserts);
		free(failed_asserts);
	}

	liblinphone_tester_stop();
	current_env = NULL;
	bc_set_trace_handler(NULL);
	for (i = 0; i < argc; i++) {
		free(argv[i]);
	}
	free(argv);
	return failedAsserts;
}

JNIEXPORT void JNICALL Java_org_linphone_tester_Tester_keepAccounts(BCTBX_UNUSED(JNIEnv *env),
                                                                    BCTBX_UNUSED(jclass c),
                                                                    jboolean keep) {
	liblinphone_tester_keep_accounts((int)keep);
}

JNIEXPORT void JNICALL Java_org_linphone_tester_Tester_clearAccounts(BCTBX_UNUSED(JNIEnv *env),
                                                                     BCTBX_UNUSED(jclass c)) {
	liblinphone_tester_clear_accounts();
}
#endif /* __ANDROID__ */

static void log_handler(int lev, const char *fmt, va_list args) {
#ifdef _WIN32
	vfprintf(lev == ORTP_ERROR ? stderr : stdout, fmt, args);
	fprintf(lev == ORTP_ERROR ? stderr : stdout, "\n");
#else
	va_list cap;
	va_copy(cap, args);
#ifdef __ANDROID__
	/* IMPORTANT: needed by liblinphone tester to retrieve suite list...*/
	bcunit_android_trace_handler(lev == ORTP_ERROR, fmt, cap);
#else
	/* Otherwise, we must use stdio to avoid log formatting (for autocompletion etc.) */
	vfprintf(lev == ORTP_ERROR ? stderr : stdout, fmt, cap);
	fprintf(lev == ORTP_ERROR ? stderr : stdout, "\n");
#endif
	va_end(cap);
#endif
	bctbx_logv(BCTBX_LOG_DOMAIN, lev, fmt, args);
}

int silent_arg_func(BCTBX_UNUSED(const char *arg)) {
	linphone_core_set_log_level(ORTP_FATAL);
	return 0;
}

int verbose_arg_func(BCTBX_UNUSED(const char *arg)) {
#ifdef DEBUG_LOGS
	linphone_core_set_log_level(ORTP_DEBUG);
#else
	linphone_core_set_log_level(ORTP_MESSAGE);
#endif
	return 0;
}

int logfile_arg_func(const char *arg) {
	if (liblinphone_tester_set_log_file(arg) < 0) return -2;
	return 0;
}

// Set the specific average time if it was not set by the suite.
void liblinphone_tester_add_suite_with_default_time(test_suite_t *suite, int average_time) {
	if (suite->average_time == 0) suite->average_time = average_time;
	bc_tester_add_suite(suite);
}

void liblinphone_tester_add_suites(void) {
	liblinphone_tester_add_suite_with_default_time(&setup_test_suite, 9);
	liblinphone_tester_add_suite_with_default_time(&log_file_test_suite, 5);
	liblinphone_tester_add_suite_with_default_time(&register_test_suite, 313);
	liblinphone_tester_add_suite_with_default_time(&friends_test_suite, 127);
#ifdef HAVE_ADVANCED_IM
	liblinphone_tester_add_suite_with_default_time(&group_chat_test_suite, 216);
	liblinphone_tester_add_suite_with_default_time(&group_chat2_test_suite, 306);
	liblinphone_tester_add_suite_with_default_time(&group_chat3_test_suite, 96);
	liblinphone_tester_add_suite_with_default_time(&group_chat4_test_suite, 224);
	liblinphone_tester_add_suite_with_default_time(&cpim_test_suite, 3);
	liblinphone_tester_add_suite_with_default_time(&ics_test_suite, 23);
#ifdef HAVE_LIME_X3DH
	/* When post-quantum lime is available, these suites run their scenarios on post-quantum curves instead of the
	 * classic ones, which makes them much slower: they get their own average time. */
	const bool_t lime_pq = liblinphone_tester_is_lime_PQ_available();
	liblinphone_tester_add_suite_with_default_time(&lime_db_test_suite, 11);
	liblinphone_tester_add_suite_with_default_time(&secure_group_chat_test_suite, lime_pq ? 262 : 158);
	liblinphone_tester_add_suite_with_default_time(&secure_group_chat2_test_suite, lime_pq ? 442 : 291);
	liblinphone_tester_add_suite_with_default_time(&secure_group_chat_exhume_test_suite, lime_pq ? 153 : 92);
	liblinphone_tester_add_suite_with_default_time(&secure_message_test_suite, lime_pq ? 597 : 391);
	liblinphone_tester_add_suite_with_default_time(&secure_message2_test_suite, lime_pq ? 245 : 151);
	if (lime_pq) {
		liblinphone_tester_add_suite_with_default_time(&secure_group_chat_migration_test_suite, 130);
		liblinphone_tester_add_suite_with_default_time(&secure_group_chat_multialgos_test_suite, 72);
	}
	liblinphone_tester_add_suite_with_default_time(&lime_server_auth_test_suite, lime_pq ? 426 : 173);
	liblinphone_tester_add_suite_with_default_time(&ephemeral_group_chat_test_suite, 395);
	liblinphone_tester_add_suite_with_default_time(&ephemeral_group_chat_basic_test_suite, 273);
#endif // HAVE_LIME_X3DH
	liblinphone_tester_add_suite_with_default_time(&local_conference_test_suite_conference_edition, 164);
	liblinphone_tester_add_suite_with_default_time(&local_conference_test_suite_scheduled_conference_basic, 652);
	liblinphone_tester_add_suite_with_default_time(&local_conference_test_suite_scheduled_conference_media_problem,
	                                               125);
	liblinphone_tester_add_suite_with_default_time(&local_conference_test_suite_scheduled_conference_advanced, 657);
	liblinphone_tester_add_suite_with_default_time(
	    &local_conference_test_suite_scheduled_conference_audio_only_participant, 356);
	liblinphone_tester_add_suite_with_default_time(
	    &local_conference_test_suite_scheduled_conference_with_screen_sharing, 440);
	liblinphone_tester_add_suite_with_default_time(&local_conference_test_suite_scheduled_conference_with_chat, 603);
	liblinphone_tester_add_suite_with_default_time(
	    &local_conference_test_suite_scheduled_conference_with_anonymous_participants, 474);
	liblinphone_tester_add_suite_with_default_time(&local_conference_test_suite_scheduled_ice_conference, 390);
	liblinphone_tester_add_suite_with_default_time(&local_conference_test_suite_impromptu_conference, 664);
	liblinphone_tester_add_suite_with_default_time(&local_conference_test_suite_encrypted_impromptu_conference, 43);
	liblinphone_tester_add_suite_with_default_time(&local_conference_test_suite_impromptu_mismatch_conference, 202);
	liblinphone_tester_add_suite_with_default_time(&local_conference_test_suite_chat_basic, 863);
	liblinphone_tester_add_suite_with_default_time(&local_conference_test_suite_chat_advanced, 237);
	liblinphone_tester_add_suite_with_default_time(&local_conference_test_suite_chat_error, 628);
	liblinphone_tester_add_suite_with_default_time(&local_conference_test_suite_chat_imdn, 369);
	liblinphone_tester_add_suite_with_default_time(&local_conference_test_suite_ephemeral_chat, 169);
	liblinphone_tester_add_suite_with_default_time(&local_conference_test_suite_secure_chat, 592);
	liblinphone_tester_add_suite_with_default_time(&local_conference_test_suite_secure_chat_error, 455);
	liblinphone_tester_add_suite_with_default_time(&local_conference_test_suite_secure_one_on_one_chat, 199);
	liblinphone_tester_add_suite_with_default_time(&local_conference_test_suite_transferred_conference_basic, 86);
#endif // HAVE_ADVANCED_IM
	liblinphone_tester_add_suite_with_default_time(&tunnel_test_suite, 0);
	liblinphone_tester_add_suite_with_default_time(&offeranswer_test_suite, 196);
	liblinphone_tester_add_suite_with_default_time(&call_test_suite, 577);
	liblinphone_tester_add_suite_with_default_time(&call2_test_suite, 345);
	liblinphone_tester_add_suite_with_default_time(&call_not_established_test_suite, 230);
	liblinphone_tester_add_suite_with_default_time(&push_incoming_call_test_suite, 52);
	liblinphone_tester_add_suite_with_default_time(&call_recovery_test_suite, 322);
	liblinphone_tester_add_suite_with_default_time(&call_with_ice_test_suite, 415);
	liblinphone_tester_add_suite_with_default_time(&call_secure_test_suite, 455);
	liblinphone_tester_add_suite_with_default_time(&call_secure2_test_suite, 341);
	liblinphone_tester_add_suite_with_default_time(&capability_negotiation_test_suite, 342);
	liblinphone_tester_add_suite_with_default_time(&capability_negotiation_parameters_test_suite, 182);
	liblinphone_tester_add_suite_with_default_time(&capability_negotiation_no_sdp_test_suite, 201);
	liblinphone_tester_add_suite_with_default_time(&srtp_capability_negotiation_basic_test_suite, 279);
	liblinphone_tester_add_suite_with_default_time(&srtp_capability_negotiation_test_suite, 373);
	liblinphone_tester_add_suite_with_default_time(&zrtp_capability_negotiation_basic_test_suite, 261);
	liblinphone_tester_add_suite_with_default_time(&zrtp_capability_negotiation_test_suite, 303);
	liblinphone_tester_add_suite_with_default_time(&dtls_srtp_capability_negotiation_basic_test_suite, 180);
	liblinphone_tester_add_suite_with_default_time(&dtls_srtp_capability_negotiation_test_suite, 216);
	liblinphone_tester_add_suite_with_default_time(&ice_capability_negotiation_test_suite, 12);
	liblinphone_tester_add_suite_with_default_time(&srtp_ice_capability_negotiation_test_suite, 110);
	liblinphone_tester_add_suite_with_default_time(&zrtp_ice_capability_negotiation_test_suite, 95);
	liblinphone_tester_add_suite_with_default_time(&dtls_srtp_ice_capability_negotiation_test_suite, 110);
#ifdef VIDEO_ENABLED
	liblinphone_tester_add_suite_with_default_time(&video_test_suite, 28);
#if defined(__ANDROID__) || TARGET_OS_IPHONE
	liblinphone_tester_add_suite_with_default_time(&call_video_test_suite, 620);
#else
	liblinphone_tester_add_suite_with_default_time(&call_video_msogl_test_suite,
	                                               543); // Conditionals are defined in suite
#endif
	liblinphone_tester_add_suite_with_default_time(&call_video_advanced_scenarios_test_suite, 176);
	liblinphone_tester_add_suite_with_default_time(&call_video_quality_test_suite, 402);
	liblinphone_tester_add_suite_with_default_time(&alerts_test_suite, 90);
	liblinphone_tester_add_suite_with_default_time(&call_flexfec_suite, 225);
#endif // ifdef VIDEO_ENABLED
	liblinphone_tester_add_suite_with_default_time(&audio_bypass_suite, 36);
	liblinphone_tester_add_suite_with_default_time(&audio_routes_test_suite, 370);
	liblinphone_tester_add_suite_with_default_time(&audio_quality_test_suite, 819);
	liblinphone_tester_add_suite_with_default_time(&audio_video_conference_basic_test_suite, 402);
	liblinphone_tester_add_suite_with_default_time(&audio_video_conference_basic2_test_suite, 218);
	liblinphone_tester_add_suite_with_default_time(&audio_conference_test_suite, 296);
	liblinphone_tester_add_suite_with_default_time(&audio_conference_local_participant_test_suite, 112);
	liblinphone_tester_add_suite_with_default_time(&audio_conference_remote_participant_test_suite, 139);
	liblinphone_tester_add_suite_with_default_time(&video_conference_test_suite, 378);
	liblinphone_tester_add_suite_with_default_time(&video_conference_layout_test_suite, 253);
	liblinphone_tester_add_suite_with_default_time(&ice_conference_test_suite, 154);
	liblinphone_tester_add_suite_with_default_time(&multi_call_test_suite, 126);
	liblinphone_tester_add_suite_with_default_time(&message_test_suite, 491);
	// liblinphone_tester_add_suite_with_default_time(&lime_message_test_suite, 27);
	liblinphone_tester_add_suite_with_default_time(&rtt_message_test_suite, 95);
#ifdef HAVE_BAUDOT
	liblinphone_tester_add_suite_with_default_time(&baudot_message_test_suite, 60);
#endif /* HAVE_BAUDOT */
	liblinphone_tester_add_suite_with_default_time(&session_timers_test_suite, 104);
	liblinphone_tester_add_suite_with_default_time(&presence_test_suite, 72);
	liblinphone_tester_add_suite_with_default_time(&presence_server_test_suite, 359);
	// liblinphone_tester_add_suite_with_default_time(&account_creator_xmlrpc_test_suite, 140);
	liblinphone_tester_add_suite_with_default_time(&account_manager_services_test_suite, 5);
	liblinphone_tester_add_suite_with_default_time(&account_creator_local_test_suite, 5);
#ifdef HAVE_FLEXIAPI
	liblinphone_tester_add_suite_with_default_time(&flexiapiclient_suite, 4);
#endif
	liblinphone_tester_add_suite_with_default_time(&stun_test_suite, 263);
	liblinphone_tester_add_suite_with_default_time(&event_test_suite, 87);
#if defined(HAVE_ADVANCED_IM) && defined(HAVE_XERCESC)
	liblinphone_tester_add_suite_with_default_time(&conference_event_test_suite, 28);
#endif // defined(HAVE_ADVANCED_IM) && defined(HAVE_XERCESC)
	liblinphone_tester_add_suite_with_default_time(&contents_test_suite, 0);
	liblinphone_tester_add_suite_with_default_time(&flexisip_test_suite, 495);
	liblinphone_tester_add_suite_with_default_time(&remote_provisioning_test_suite, 61);
	liblinphone_tester_add_suite_with_default_time(&quality_reporting_test_suite, 65);
	liblinphone_tester_add_suite_with_default_time(&log_collection_test_suite, 12);
	liblinphone_tester_add_suite_with_default_time(&player_test_suite, 91);
	liblinphone_tester_add_suite_with_default_time(&recorder_test_suite, 44);
	liblinphone_tester_add_suite_with_default_time(&multipart_test_suite, 13);
#ifdef HAVE_EKT_SERVER_PLUGIN
	liblinphone_tester_add_suite_with_default_time(
	    &local_conference_test_suite_end_to_end_encryption_scheduled_conference, 378);
	liblinphone_tester_add_suite_with_default_time(
	    &local_conference_test_suite_end_to_end_encryption_scheduled_conference2, 370);
	liblinphone_tester_add_suite_with_default_time(
	    &local_conference_test_suite_end_to_end_encryption_scheduled_conference_audio_only_participant, 226);
	liblinphone_tester_add_suite_with_default_time(
	    &local_conference_test_suite_end_to_end_encryption_impromptu_conference, 203);
	liblinphone_tester_add_suite_with_default_time(
	    &local_conference_test_suite_end_to_end_encryption_scheduled_conference_with_chat, 509);
	liblinphone_tester_add_suite_with_default_time(
	    &local_conference_test_suite_end_to_end_encryption_scheduled_conference_with_chat2, 406);
#endif // HAVE_EKT_SERVER_PLUGIN
	liblinphone_tester_add_suite_with_default_time(&clonable_object_test_suite, 0);
#ifdef HAVE_DB_STORAGE
	liblinphone_tester_add_suite_with_default_time(&main_db_test_suite, 16);
	liblinphone_tester_add_suite_with_default_time(&conference_info_tester, 2);
#endif
	liblinphone_tester_add_suite_with_default_time(&property_container_test_suite, 0);
	liblinphone_tester_add_suite_with_default_time(&multicast_call_test_suite, 45);
	liblinphone_tester_add_suite_with_default_time(&proxy_config_test_suite, 36);
	liblinphone_tester_add_suite_with_default_time(&account_test_suite, 87);
#if HAVE_SIPP
	liblinphone_tester_add_suite_with_default_time(&complex_sip_call_test_suite, 0);
#endif
#ifdef VCARD_ENABLED
	liblinphone_tester_add_suite_with_default_time(&vcard_test_suite, 42);
#endif
	liblinphone_tester_add_suite_with_default_time(&utils_test_suite, 6);
	liblinphone_tester_add_suite_with_default_time(&call_with_rtp_bundle_test_suite, 146);
	liblinphone_tester_add_suite_with_default_time(&shared_core_test_suite, 41);
	liblinphone_tester_add_suite_with_default_time(&vfs_encryption_test_suite, 51);
	liblinphone_tester_add_suite_with_default_time(&external_domain_test_suite, 107);
	liblinphone_tester_add_suite_with_default_time(&potential_configuration_graph_test_suite, 0);
	liblinphone_tester_add_suite_with_default_time(&call_race_conditions_suite, 24);
#ifdef CXX_WRAPPER_ENABLED
	liblinphone_tester_add_suite_with_default_time(&wrapper_cpp_test_suite, 14);
#endif
	liblinphone_tester_add_suite_with_default_time(&mwi_test_suite, 11);
	liblinphone_tester_add_suite_with_default_time(&refer_test_suite, 0);
	liblinphone_tester_add_suite_with_default_time(&sync_test_suite, 19);
	liblinphone_tester_add_suite_with_default_time(&auth_info_test_suite, 0);
	liblinphone_tester_add_suite_with_default_time(&bearer_auth_test_suite, 10);
	liblinphone_tester_add_suite_with_default_time(&call_twisted_cases_suite, 11);
	liblinphone_tester_add_suite_with_default_time(&http_client_test_suite, 5);
	liblinphone_tester_add_suite_with_default_time(&turn_server_test_suite, 20);
	liblinphone_tester_add_suite_with_default_time(&dtmf_test_suite, 28);
}

void liblinphone_tester_init(void (*ftester_printf)(int level, const char *fmt, va_list args)) {
	bctbx_init_logger(FALSE);
	if (!log_file) {
#if defined(__ANDROID__)
		linphone_core_set_log_handler(liblinphone_android_ortp_log_handler);
		bctbx_set_log_handler(liblinphone_android_bctbx_log_handler);
#endif
	}

	if (ftester_printf == NULL) ftester_printf = log_handler;
	bc_tester_set_silent_func(silent_arg_func);
	bc_tester_set_verbose_func(verbose_arg_func);
	bc_tester_set_logfile_func(logfile_arg_func);
	bc_tester_init(ftester_printf, ORTP_MESSAGE, ORTP_ERROR, "rcfiles");
	liblinphone_tester_add_suites();
	bc_tester_set_max_parallel_suites(
	    liblinphone_tester_max_parallel_suites); /* empiricaly defined as sustainable for our lab 12 threads machine.*/
	bc_tester_set_global_timeout(38 * 60 * 32 /
	                             liblinphone_tester_max_parallel_suites); /* 36 mn max for 32 processes */
}

int liblinphone_tester_set_log_file(const char *filename) {
	if (log_file) {
		fclose(log_file);
	}
	log_file = fopen(filename, "w");
	if (!log_file) {
		ms_error("Cannot open file [%s] for writing logs because [%s]", filename, strerror(errno));
		return -1;
	}
	ms_message("Redirecting traces to file [%s]", filename);
	linphone_core_set_log_file(log_file);
	return 0;
}

// if defunct : Set fps to 0 and keep it on updates. if false : remove fps protection.
void liblinphone_tester_simulate_mire_defunct(MSFilter *filter, bool_t defunct, float fps) {
	if (BC_ASSERT_PTR_NOT_NULL(filter) && BC_ASSERT_PTR_NOT_NULL(filter->data)) {
		if (defunct) {
			ms_filter_call_method(filter, MS_FILTER_SET_FPS, &fps);
		}
		((MireData *)filter->data)->keep_fps = defunct;
	}
}

void liblinphone_tester_set_dns_engine_by_default(LinphoneCore *lc) {
	belle_sip_stack_set_dns_engine(
	    sal_get_stack_impl(linphone_core_get_sal(lc)),
	    BELLE_SIP_DNS_DNS_C); // Make sure we are not using Apple DNS Service during liblinphone tests
}

#if !TARGET_OS_IPHONE && !(defined(LINPHONE_WINDOWS_PHONE) || defined(LINPHONE_WINDOWS_UNIVERSAL))
#if defined(__APPLE__)
int apple_main(int argc, char *argv[])
#else
int main(int argc, char *argv[])
#endif
{
	int ret = liblinphone_tester_start(argc, argv);
	liblinphone_tester_stop();
	return ret;
}
#endif

float liblinphone_tester_get_cpu_bogomips(void) {
	float ret = 0;
#if defined(__linux__)
	char buffer[256] = {0};
	FILE *f = fopen("/proc/cpuinfo", "r");
	if (!f) return ret;
	while (fgets(buffer, sizeof(buffer) - 1, f)) {
		const char *bogomips = "bogomips";
		if (strncasecmp(buffer, bogomips, strlen(bogomips)) == 0) {
			char *semicolon = strchr(buffer, ':');
			if (semicolon) {
				ret = (float)atof(semicolon + 1);
				break;
			}
		}
	}
	fclose(f);
#endif
	return ret;
}

int liblinphone_tester_audio_device_name_match(const LinphoneAudioDevice *audio_device, const char *name) {
	return strcmp(linphone_audio_device_get_device_name(audio_device), name);
}

int liblinphone_tester_audio_device_match(const LinphoneAudioDevice *a, LinphoneAudioDevice *b) {
	return strcmp(linphone_audio_device_get_id(a), linphone_audio_device_get_id(b));
}

bctbx_list_t *liblinphone_tester_find_changing_devices(bctbx_list_t *a, bctbx_list_t *b, bool_t *is_new) {
	bctbx_list_t *devices_changed = NULL;
	bctbx_list_t *device_it = a;
	bctbx_list_t *dev_found = NULL;
	if (!a && !b) return NULL;
	// Check for disconnected device
	while (device_it) {
		LinphoneAudioDevice *device = (LinphoneAudioDevice *)bctbx_list_get_data(device_it);
		dev_found = bctbx_list_find_custom(b, (bctbx_compare_func)liblinphone_tester_audio_device_match, device);
		device_it = bctbx_list_next(device_it);
		if (!dev_found) {
			devices_changed = bctbx_list_append(devices_changed, device);
			linphone_audio_device_ref(device);
			*is_new = FALSE;
		}
	}
	// Check for connected device
	if (!devices_changed) {
		device_it = b;
		while (device_it) {
			LinphoneAudioDevice *device = (LinphoneAudioDevice *)bctbx_list_get_data(device_it);
			dev_found = bctbx_list_find_custom(a, (bctbx_compare_func)liblinphone_tester_audio_device_match, device);
			device_it = bctbx_list_next(device_it);
			if (!dev_found) {
				devices_changed = bctbx_list_append(devices_changed, device);
				linphone_audio_device_ref(device);
				*is_new = TRUE;
			}
		}
	}

	return devices_changed;
}

int liblinphone_tester_sound_detection(LinphoneCoreManager *a,
                                       LinphoneCoreManager *b,
                                       int timeout_ms,
                                       const char *log_tag) {
	int have_sound_count = 0;
	const float silence_threshold = -20.f;

	LinphoneCall *calls[2] = {linphone_core_get_current_call(a->lc), linphone_core_get_current_call(b->lc)};
	MSTimeSpec start;

	liblinphone_tester_clock_start(&start);
	while (have_sound_count < 2 && !liblinphone_tester_clock_elapsed(&start, timeout_ms)) {
		// We want to avoid potential sound spikes while disconnection.
		float record_levels[2] = {linphone_call_get_record_volume(calls[0]), linphone_call_get_record_volume(calls[1])};
		float playback_levels[2] = {linphone_call_get_play_volume(calls[0]), linphone_call_get_play_volume(calls[1])};
		bool_t have_sounds[2] = {record_levels[1] > silence_threshold && playback_levels[0] > silence_threshold,
		                         record_levels[0] > silence_threshold && playback_levels[1] > silence_threshold};

		// Note: Sounds are send from Pauline to Marie without passing by the capture device (send from file)
		// The test must check for Marie => Pauline, because the sound comes directly from the capture device.
		// At this point, playback device cannot be tested without complex code (device monitoring).
		if (have_sounds[0] && have_sounds[1]) ++have_sound_count;
		else have_sound_count = 0;
		if (log_tag)
			ms_message("%s Record => Playback levels: %f => %f, %f => %f", log_tag, record_levels[0],
			           playback_levels[1], record_levels[1], playback_levels[0]);
		wait_for_until(a->lc, b->lc, NULL, 0, 100);
	}
	return have_sound_count >= 2 ? 0 : -1;
}

void liblinphone_tester_create_conference(bctbx_list_t *allCoreManagers,
                                          bool_t useCCMP,
                                          LinphoneCoreManager *organizer,
                                          bctbx_list_t *initialParticipants,
                                          LinphoneAddress **conferenceAddress,
                                          bctbx_list_t **participantInfos,
                                          const char *subject,
                                          const char *description,
                                          const time_t startTime,
                                          const int duration,
                                          LinphoneConferenceSecurityLevel securityLevel

) {
	char *uid = NULL;
	bctbx_list_t *allCores = linphone_core_manager_get_cores(allCoreManagers);
	bctbx_list_t *itCoreManagers = initialParticipants;
	// Get Speaker and listener from initialParticipants
	if (itCoreManagers && (LinphoneCoreManager *)bctbx_list_get_data(itCoreManagers) == organizer)
		itCoreManagers = bctbx_list_next(itCoreManagers);
	LinphoneCoreManager *speaker = itCoreManagers ? (LinphoneCoreManager *)bctbx_list_get_data(itCoreManagers) : NULL;
	itCoreManagers = bctbx_list_next(itCoreManagers);
	if (itCoreManagers && (LinphoneCoreManager *)bctbx_list_get_data(itCoreManagers) == organizer)
		itCoreManagers = bctbx_list_next(itCoreManagers);
	LinphoneCoreManager *listener = itCoreManagers ? (LinphoneCoreManager *)bctbx_list_get_data(itCoreManagers) : NULL;

	LinphoneAccount *organizer_account = linphone_core_get_default_account(organizer->lc);
	BC_ASSERT_PTR_NOT_NULL(organizer_account);
	const LinphoneAccountParams *organizer_account_params =
	    organizer_account ? linphone_account_get_params(organizer_account) : NULL;
	BC_ASSERT_PTR_NOT_NULL(organizer_account_params);
	LinphoneAddress *organizer_identity = NULL;
	if (organizer_account_params) {
		organizer_identity = linphone_address_clone(
		    organizer_account_params ? linphone_account_params_get_identity_address(organizer_account_params)
		                             : organizer->identity);
		LinphoneAccountParams *account_params = linphone_account_params_clone(organizer_account_params);
		linphone_account_params_set_ccmp_server_url(account_params, ccmp_server_url);
		linphone_account_set_params(organizer_account, account_params);
		linphone_account_params_unref(account_params);
	}

	// The organizer creates a conference scheduler
	LinphoneConferenceScheduler *conference_scheduler =
	    useCCMP ? linphone_core_create_ccmp_conference_scheduler(organizer->lc, organizer_account)
	            : linphone_core_create_sip_conference_scheduler(organizer->lc, organizer_account);
	LinphoneConferenceSchedulerCbs *cbs = linphone_factory_create_conference_scheduler_cbs(linphone_factory_get());
	linphone_conference_scheduler_cbs_set_state_changed(cbs, conference_scheduler_state_changed);
	linphone_conference_scheduler_cbs_set_invitations_sent(cbs, conference_scheduler_invitations_sent);
	linphone_conference_scheduler_add_callbacks(conference_scheduler, cbs);
	linphone_conference_scheduler_cbs_unref(cbs);

	LinphoneConferenceInfo *conf_info = linphone_conference_info_new();
	linphone_conference_info_set_organizer(conf_info, organizer_identity);
	if (speaker) add_participant_info_to_list(participantInfos, speaker->identity, LinphoneParticipantRoleSpeaker, -1);
	if (listener)
		add_participant_info_to_list(participantInfos, listener->identity, LinphoneParticipantRoleListener, -1);
	linphone_conference_info_set_participant_infos(conf_info, *participantInfos);
	linphone_conference_info_set_duration(conf_info, duration);
	linphone_conference_info_set_date_time(conf_info, startTime);
	linphone_conference_info_set_subject(conf_info, subject);
	linphone_conference_info_set_description(conf_info, description);
	linphone_conference_info_set_security_level(conf_info, securityLevel);

	linphone_conference_scheduler_set_info(conference_scheduler, conf_info);
	linphone_conference_info_unref(conf_info);

	BC_ASSERT_TRUE(wait_for_list(allCores, &organizer->stat.number_of_ConferenceSchedulerStateReady, 1,
	                             liblinphone_tester_sip_timeout));

	const LinphoneConferenceInfo *updated_conf_info = linphone_conference_scheduler_get_info(conference_scheduler);
	BC_ASSERT_PTR_NOT_NULL(updated_conf_info);
	const LinphoneAddress *conference_uri = linphone_conference_info_get_uri(updated_conf_info);
	BC_ASSERT_PTR_NOT_NULL(conference_uri);
	if (!conference_uri) {
		goto end;
	}
	*conferenceAddress = linphone_address_clone(conference_uri);
	BC_ASSERT_PTR_NOT_NULL(*conferenceAddress);

	check_conference_info_in_db(organizer, NULL, *conferenceAddress, organizer->identity, *participantInfos, startTime,
	                            duration, subject, description, 0, LinphoneConferenceInfoStateNew, securityLevel, TRUE,
	                            TRUE, TRUE, FALSE);

	LinphoneChatRoomParams *chat_room_params = linphone_core_create_default_chat_room_params(organizer->lc);
	linphone_chat_room_params_set_backend(chat_room_params, LinphoneChatRoomBackendBasic);
	linphone_conference_scheduler_send_invitations(conference_scheduler, chat_room_params);
	linphone_chat_room_params_unref(chat_room_params);
	BC_ASSERT_TRUE(wait_for_list(allCores, &organizer->stat.number_of_ConferenceSchedulerInvitationsSent, 1,
	                             liblinphone_tester_sip_timeout));

	LinphoneConferenceInfo *info =
	    linphone_core_find_conference_information_from_uri(organizer->lc, *conferenceAddress);
	if (BC_ASSERT_PTR_NOT_NULL(info)) {
		uid = ms_strdup(linphone_conference_info_get_ics_uid(info));
		BC_ASSERT_PTR_NOT_NULL(uid);
		for (bctbx_list_t *it = initialParticipants; it; it = bctbx_list_next(it)) {
			LinphoneCoreManager *mgr = (LinphoneCoreManager *)bctbx_list_get_data(it);
			if (mgr != organizer) {
				linphone_conference_info_check_participant(info, mgr->identity, 0);
			}
		}
		if (useCCMP) {
			const bctbx_list_t *participant_infos = linphone_conference_info_get_participant_infos(info);
			for (const bctbx_list_t *it = participant_infos; it; it = bctbx_list_next(it)) {
				LinphoneParticipantInfo *participant_info = (LinphoneParticipantInfo *)bctbx_list_get_data(it);
				BC_ASSERT_PTR_NOT_NULL(linphone_participant_info_get_ccmp_uri(participant_info));
			}
			const LinphoneParticipantInfo *organizer_info = linphone_conference_info_get_organizer_info(info);
			BC_ASSERT_PTR_NOT_NULL(organizer_info);
			if (organizer_info) {
				const char *organizer_ccmp_uri = linphone_participant_info_get_ccmp_uri(organizer_info);
				BC_ASSERT_PTR_NOT_NULL(organizer_ccmp_uri);
				if (organizer_ccmp_uri) {
					organizer_account_params =
					    organizer_account ? linphone_account_get_params(organizer_account) : NULL;
					BC_ASSERT_STRING_EQUAL(organizer_ccmp_uri,
					                       linphone_account_params_get_ccmp_user_id(organizer_account_params));
				}
			}
		}
		linphone_conference_info_unref(info);
	}

	for (bctbx_list_t *it = initialParticipants; it; it = bctbx_list_next(it)) {
		LinphoneCoreManager *mgr = (LinphoneCoreManager *)bctbx_list_get_data(it);
		bool is_organizer = (mgr == organizer);

		// chat room in created state
		BC_ASSERT_TRUE(wait_for_list(allCores, &mgr->stat.number_of_LinphoneChatRoomStateCreated,
		                             (is_organizer) ? 2 : 1, liblinphone_tester_sip_timeout));
		if (is_organizer) {
			BC_ASSERT_TRUE(
			    wait_for_list(allCores, &mgr->stat.number_of_LinphoneMessageSent, 2, liblinphone_tester_sip_timeout));
		} else {
			BC_ASSERT_TRUE(wait_for_list(allCores, &mgr->stat.number_of_LinphoneMessageReceived, 1,
			                             liblinphone_tester_sip_timeout));
			if (!linphone_core_conference_ics_in_message_body_enabled(organizer->lc)) {
				BC_ASSERT_TRUE(wait_for_list(allCores, &mgr->stat.number_of_LinphoneMessageReceivedWithFile, 1,
				                             liblinphone_tester_sip_timeout));
			}

			BC_ASSERT_PTR_NOT_NULL(mgr->stat.last_received_chat_message);
			if (mgr->stat.last_received_chat_message != NULL) {
				BC_ASSERT_STRING_EQUAL(linphone_chat_message_get_content_type(mgr->stat.last_received_chat_message),
				                       "text/calendar;conference-event=yes");
			}

			bctbx_list_t *chat_room_participants = bctbx_list_append(NULL, mgr->identity);
			LinphoneChatRoom *cr =
			    linphone_core_search_chat_room(organizer->lc, NULL, organizer->identity, NULL, chat_room_participants);
			bctbx_list_free(chat_room_participants);
			BC_ASSERT_PTR_NOT_NULL(cr);
			if (cr) {
				LinphoneChatMessage *msg = linphone_chat_room_get_last_message_in_history(cr);
				BC_ASSERT_PTR_NOT_NULL(msg);

				if (msg) {
					const bctbx_list_t *original_contents = linphone_chat_message_get_contents(msg);
					BC_ASSERT_EQUAL(bctbx_list_size(original_contents), 1, size_t, "%zu");
					LinphoneContent *original_content = (LinphoneContent *)bctbx_list_get_data(original_contents);
					BC_ASSERT_PTR_NOT_NULL(original_content);

					LinphoneConferenceInfo *conf_info_in_db =
					    linphone_core_find_conference_information_from_uri(mgr->lc, *conferenceAddress);
					if (BC_ASSERT_PTR_NOT_NULL(conf_info_in_db)) {
						check_conference_info_members(conf_info_in_db, uid, *conferenceAddress, organizer_identity,
						                              *participantInfos, startTime, duration, subject, description, 0,
						                              LinphoneConferenceInfoStateNew,
						                              LinphoneConferenceSecurityLevelNone, TRUE, TRUE, TRUE, FALSE);

						LinphoneConferenceInfo *conf_info_from_original_content =
						    linphone_factory_create_conference_info_from_icalendar_content(linphone_factory_get(),
						                                                                   original_content);
						if (BC_ASSERT_PTR_NOT_NULL(conf_info_from_original_content)) {
							compare_conference_infos(conf_info_from_original_content, conf_info_in_db, FALSE);
							linphone_conference_info_unref(conf_info_from_original_content);
						}
						linphone_conference_info_unref(conf_info_in_db);
					}
					linphone_chat_message_unref(msg);
				}
			}
		}
	}
end:
	if (uid) ms_free(uid);
	if (organizer_identity) linphone_address_unref(organizer_identity);
	if (conference_scheduler) linphone_conference_scheduler_unref(conference_scheduler);
	if (allCores) bctbx_list_free(allCores);
}

// Members created from create_mgr_for_conference and init_core_for_conference.
void liblinphone_tester_update_conference_info(bctbx_list_t *allCoreManagers,
                                               bool_t useCCMP,
                                               bctbx_list_t *initialParticipants,
                                               bctbx_list_t *addedParticipants,
                                               LinphoneAddress *conferenceAddress,
                                               bctbx_list_t **participantsInfo,
                                               const char *subject,
                                               const char *description,
                                               const time_t startTime,
                                               const int duration,
                                               LinphoneConferenceSecurityLevel securityLevel) {
	const char *subjectToSet = (subject ? subject : "Updated CCMP conference");
	const char *descriptionToSet = (description ? description : "my first CCMP conference");
	bctbx_list_t *allCores = linphone_core_manager_get_cores(allCoreManagers);
	bctbx_list_t *itCoreManagers = initialParticipants;
	LinphoneCoreManager *organizer =
	    linphone_core_manager_find_organizer(allCoreManagers, initialParticipants, conferenceAddress);
	;
	LinphoneConferenceInfo *info = linphone_core_find_conference_information_from_uri(organizer->lc, conferenceAddress);
	char *uid = NULL;
	if (BC_ASSERT_PTR_NOT_NULL(info)) {
		uid = ms_strdup(linphone_conference_info_get_ics_uid(info));
		BC_ASSERT_PTR_NOT_NULL(uid);
		linphone_conference_info_unref(info);
	}

	bctbx_list_t *allParticipantManagers = bctbx_list_copy(initialParticipants);
	int participantCount = (int)bctbx_list_size(initialParticipants);
	for (itCoreManagers = addedParticipants; itCoreManagers; itCoreManagers = bctbx_list_next(itCoreManagers)) {
		allParticipantManagers = bctbx_list_append(allParticipantManagers, bctbx_list_get_data(itCoreManagers));
		++participantCount;
	}

	LinphoneAccount *organizer_account = linphone_core_get_default_account(organizer->lc);

	// The organizer creates a conference scheduler and updates the conference
	LinphoneConferenceScheduler *update_conference_scheduler =
	    useCCMP ? linphone_core_create_ccmp_conference_scheduler(organizer->lc, organizer_account)
	            : linphone_core_create_sip_conference_scheduler(organizer->lc, organizer_account);
	LinphoneConferenceSchedulerCbs *cbs = linphone_factory_create_conference_scheduler_cbs(linphone_factory_get());
	linphone_conference_scheduler_cbs_set_state_changed(cbs, conference_scheduler_state_changed);
	linphone_conference_scheduler_cbs_set_invitations_sent(cbs, conference_scheduler_invitations_sent);
	linphone_conference_scheduler_add_callbacks(update_conference_scheduler, cbs);
	linphone_conference_scheduler_cbs_unref(cbs);

	LinphoneConferenceInfo *updated_conf_info =
	    linphone_core_find_conference_information_from_uri(organizer->lc, conferenceAddress);
	for (itCoreManagers = addedParticipants; itCoreManagers; itCoreManagers = bctbx_list_next(itCoreManagers)) {
		LinphoneCoreManager *manager = (LinphoneCoreManager *)bctbx_list_get_data(itCoreManagers);
		LinphoneParticipantInfo *participant_info = linphone_participant_info_new(manager->identity);
		linphone_participant_info_set_role(participant_info, LinphoneParticipantRoleSpeaker); // TODO: Change role
		linphone_conference_info_add_participant_2(updated_conf_info, participant_info);
		linphone_participant_info_unref(participant_info);
		add_participant_info_to_list(participantsInfo, manager->identity, LinphoneParticipantRoleSpeaker, -1);
	}
	if (subject) linphone_conference_info_set_subject(updated_conf_info, subjectToSet);
	if (description) linphone_conference_info_set_description(updated_conf_info, descriptionToSet);
	linphone_conference_scheduler_set_info(update_conference_scheduler, updated_conf_info);
	LinphoneAddress *organizer_identity =
	    linphone_address_clone(linphone_conference_info_get_organizer(updated_conf_info));
	linphone_conference_info_unref(updated_conf_info);

	BC_ASSERT_TRUE(wait_for_list(allCores, &organizer->stat.number_of_ConferenceSchedulerStateUpdating, 1,
	                             liblinphone_tester_sip_timeout));
	BC_ASSERT_TRUE(wait_for_list(allCores, &organizer->stat.number_of_ConferenceSchedulerStateReady, 2,
	                             liblinphone_tester_sip_timeout));

	check_conference_info_in_db(organizer, NULL, conferenceAddress, organizer->identity, *participantsInfo, startTime,
	                            duration, subjectToSet, descriptionToSet, 1, LinphoneConferenceInfoStateUpdated,
	                            securityLevel, TRUE, TRUE, TRUE, FALSE);

	LinphoneChatRoomParams *chat_room_params = linphone_core_create_default_chat_room_params(organizer->lc);
	linphone_chat_room_params_set_backend(chat_room_params, LinphoneChatRoomBackendBasic);
	linphone_conference_scheduler_send_invitations(update_conference_scheduler, chat_room_params);
	linphone_chat_room_params_unref(chat_room_params);
	BC_ASSERT_TRUE(wait_for_list(allCores, &organizer->stat.number_of_ConferenceSchedulerInvitationsSent, 2,
	                             liblinphone_tester_sip_timeout));
	linphone_conference_scheduler_unref(update_conference_scheduler);

	char *uid2 = NULL;
	info = linphone_core_find_conference_information_from_uri(organizer->lc, conferenceAddress);
	if (BC_ASSERT_PTR_NOT_NULL(info)) {
		uid2 = ms_strdup(linphone_conference_info_get_ics_uid(info));
		BC_ASSERT_PTR_NOT_NULL(uid2);
		for (bctbx_list_t *it = allParticipantManagers; it; it = bctbx_list_next(it)) {
			LinphoneCoreManager *mgr = (LinphoneCoreManager *)bctbx_list_get_data(it);
			bool is_new_participant = !!bctbx_list_find_custom(
			    addedParticipants, (bctbx_compare_func)linphone_core_manager_core_match, mgr->lc);
			if (mgr != organizer) {
				linphone_conference_info_check_participant(info, mgr->identity, is_new_participant ? 0 : 1);
			}
		}
		linphone_conference_info_unref(info);
	}

	BC_ASSERT_STRING_EQUAL(uid, uid2);

	for (bctbx_list_t *it = allParticipantManagers; it; it = bctbx_list_next(it)) {
		LinphoneCoreManager *mgr = (LinphoneCoreManager *)bctbx_list_get_data(it);
		bool is_organizer = (mgr == organizer);
		bool is_new_participant =
		    !!bctbx_list_find_custom(addedParticipants, (bctbx_compare_func)linphone_core_manager_core_match, mgr->lc);

		// chat room in created state
		BC_ASSERT_TRUE(wait_for_list(allCores, &mgr->stat.number_of_LinphoneChatRoomStateCreated,
		                             (is_organizer) ? participantCount - 1 : 1, liblinphone_tester_sip_timeout));
		if (is_organizer) {
			BC_ASSERT_TRUE(wait_for_list(allCores, &mgr->stat.number_of_LinphoneMessageSent, participantCount + 1,
			                             liblinphone_tester_sip_timeout));
			ms_message("TOTO");
		} else {
			const int msg_received = (is_new_participant) ? 1 : 2;
			BC_ASSERT_TRUE(wait_for_list(allCores, &mgr->stat.number_of_LinphoneMessageReceived, msg_received,
			                             liblinphone_tester_sip_timeout));
			if (!linphone_core_conference_ics_in_message_body_enabled(organizer->lc)) {
				BC_ASSERT_TRUE(wait_for_list(allCores, &mgr->stat.number_of_LinphoneMessageReceivedWithFile,
				                             msg_received, liblinphone_tester_sip_timeout));
			}

			BC_ASSERT_PTR_NOT_NULL(mgr->stat.last_received_chat_message);
			if (mgr->stat.last_received_chat_message != NULL) {
				BC_ASSERT_STRING_EQUAL(linphone_chat_message_get_content_type(mgr->stat.last_received_chat_message),
				                       "text/calendar;conference-event=yes");
			}

			bctbx_list_t *chat_room_participants = bctbx_list_append(NULL, mgr->identity);
			LinphoneChatRoom *cr =
			    linphone_core_search_chat_room(organizer->lc, NULL, organizer->identity, NULL, chat_room_participants);
			bctbx_list_free(chat_room_participants);
			BC_ASSERT_PTR_NOT_NULL(cr);
			if (cr) {
				LinphoneChatMessage *msg = linphone_chat_room_get_last_message_in_history(cr);
				BC_ASSERT_PTR_NOT_NULL(msg);

				if (msg) {
					const bctbx_list_t *original_contents = linphone_chat_message_get_contents(msg);
					BC_ASSERT_EQUAL(bctbx_list_size(original_contents), 1, size_t, "%zu");
					LinphoneContent *original_content = (LinphoneContent *)bctbx_list_get_data(original_contents);
					BC_ASSERT_PTR_NOT_NULL(original_content);

					LinphoneConferenceInfo *conf_info_in_db =
					    linphone_core_find_conference_information_from_uri(mgr->lc, conferenceAddress);
					if (BC_ASSERT_PTR_NOT_NULL(conf_info_in_db)) {
						LinphoneConferenceInfoState exp_state = LinphoneConferenceInfoStateNew;
						if (is_new_participant) {
							exp_state = LinphoneConferenceInfoStateNew;
						} else {
							exp_state = LinphoneConferenceInfoStateUpdated;
						}

						check_conference_info_members(conf_info_in_db, uid2, conferenceAddress, organizer_identity,
						                              *participantsInfo, startTime, duration, subject, descriptionToSet,
						                              is_new_participant ? 0 : 1, exp_state,
						                              LinphoneConferenceSecurityLevelNone, TRUE, TRUE, TRUE, FALSE);

						LinphoneConferenceInfo *conf_info_from_original_content =
						    linphone_factory_create_conference_info_from_icalendar_content(linphone_factory_get(),
						                                                                   original_content);
						if (BC_ASSERT_PTR_NOT_NULL(conf_info_from_original_content)) {
							compare_conference_infos(conf_info_from_original_content, conf_info_in_db, FALSE);
							linphone_conference_info_unref(conf_info_from_original_content);
						}
						linphone_conference_info_unref(conf_info_in_db);
					}
					linphone_chat_message_unref(msg);
				}
			}
		}
	}
	if (organizer_identity) linphone_address_unref(organizer_identity);
	if (uid2) ms_free(uid2);
	if (uid) ms_free(uid);
	bctbx_list_free(allParticipantManagers);
	if (allCores) bctbx_list_free(allCores);
}

void liblinphone_tester_cancel_conference(bctbx_list_t *allCoreManagers,
                                          bool_t useCCMP,
                                          bctbx_list_t *participantManagers,
                                          LinphoneAddress *conferenceAddress) {

	LinphoneCoreManager *organizerCoreManager =
	    linphone_core_manager_find_organizer(allCoreManagers, participantManagers, conferenceAddress);

	bctbx_list_t *allCores = linphone_core_manager_get_cores(allCoreManagers);
	LinphoneConferenceInfo *mainInfo =
	    linphone_core_find_conference_information_from_uri(organizerCoreManager->lc, conferenceAddress);
	const LinphoneAddress *organizerAddress = NULL;
	const char *subject = NULL;
	const char *description = NULL;
	time_t startTime = -1;
	int duration = 600;
	int participantCount = (int)bctbx_list_size(participantManagers);
	size_t coreCount = bctbx_list_size(allCoreManagers);
	char *uid = NULL;
	if (BC_ASSERT_PTR_NOT_NULL(mainInfo)) {
		uid = ms_strdup(linphone_conference_info_get_ics_uid(mainInfo));
		BC_ASSERT_PTR_NOT_NULL(uid);
		organizerAddress = linphone_conference_info_get_organizer(mainInfo);
		startTime = linphone_conference_info_get_date_time(mainInfo);
		subject = linphone_conference_info_get_subject(mainInfo);
		description = linphone_conference_info_get_description(mainInfo);
		duration = linphone_conference_info_get_duration(mainInfo);
	}
	LinphoneAccount *organizer_account = linphone_core_get_default_account(organizerCoreManager->lc);
	stats *allStats = ms_new0(stats, coreCount);
	unsigned int *allIcs = ms_new0(unsigned int, coreCount);
	int participantIndex = 0;
	for (bctbx_list_t *itStats = allCoreManagers; itStats; itStats = bctbx_list_next(itStats), ++participantIndex) {
		LinphoneCoreManager *manager = ((LinphoneCoreManager *)bctbx_list_get_data(itStats));
		LinphoneConferenceInfo *info =
		    linphone_core_find_conference_information_from_uri(manager->lc, conferenceAddress);
		allIcs[participantIndex] = info ? linphone_conference_info_get_ics_sequence(info) : 0;
		allStats[participantIndex] = ((LinphoneCoreManager *)bctbx_list_get_data(itStats))->stat;
		if (info) linphone_conference_info_unref(info);
	}
	stats main_stats = organizerCoreManager->stat;
	// The organizer creates a conference scheduler and cancels the conference
	LinphoneConferenceScheduler *cancel_conference_scheduler =
	    useCCMP ? linphone_core_create_ccmp_conference_scheduler(organizerCoreManager->lc, organizer_account)
	            : linphone_core_create_sip_conference_scheduler(organizerCoreManager->lc, organizer_account);
	LinphoneConferenceSchedulerCbs *cbs = linphone_factory_create_conference_scheduler_cbs(linphone_factory_get());
	linphone_conference_scheduler_cbs_set_state_changed(cbs, conference_scheduler_state_changed);
	linphone_conference_scheduler_cbs_set_invitations_sent(cbs, conference_scheduler_invitations_sent);
	linphone_conference_scheduler_add_callbacks(cancel_conference_scheduler, cbs);
	linphone_conference_scheduler_cbs_unref(cbs);

	LinphoneConferenceInfo *cancel_conf_info =
	    linphone_core_find_conference_information_from_uri(organizerCoreManager->lc, conferenceAddress);
	linphone_conference_scheduler_cancel_conference(cancel_conference_scheduler, cancel_conf_info);
	linphone_conference_info_unref(cancel_conf_info);

	BC_ASSERT_TRUE(wait_for_list(allCores, &organizerCoreManager->stat.number_of_ConferenceSchedulerStateUpdating,
	                             main_stats.number_of_ConferenceSchedulerStateUpdating + 1,
	                             liblinphone_tester_sip_timeout));
	BC_ASSERT_TRUE(wait_for_list(allCores, &organizerCoreManager->stat.number_of_ConferenceSchedulerStateReady,
	                             main_stats.number_of_ConferenceSchedulerStateReady + 1,
	                             liblinphone_tester_sip_timeout));

	LinphoneChatRoomParams *chat_room_params = linphone_core_create_default_chat_room_params(organizerCoreManager->lc);
	linphone_chat_room_params_set_backend(chat_room_params, LinphoneChatRoomBackendBasic);
	linphone_conference_scheduler_send_invitations(cancel_conference_scheduler, chat_room_params);
	linphone_chat_room_params_unref(chat_room_params);
	BC_ASSERT_TRUE(wait_for_list(allCores, &organizerCoreManager->stat.number_of_ConferenceSchedulerInvitationsSent,
	                             main_stats.number_of_ConferenceSchedulerInvitationsSent + 1,
	                             liblinphone_tester_sip_timeout));
	linphone_conference_scheduler_unref(cancel_conference_scheduler);

	char *uid2 = NULL;
	LinphoneConferenceInfo *info =
	    linphone_core_find_conference_information_from_uri(organizerCoreManager->lc, conferenceAddress);
	if (BC_ASSERT_PTR_NOT_NULL(info)) {
		uid2 = ms_strdup(linphone_conference_info_get_ics_uid(info));
		linphone_conference_info_unref(info);
	}
	BC_ASSERT_STRING_EQUAL(uid, uid2);
	participantIndex = 0;
	for (bctbx_list_t *it = allCoreManagers; it; it = bctbx_list_next(it), ++participantIndex) {
		LinphoneCoreManager *mgr = (LinphoneCoreManager *)bctbx_list_get_data(it);
		bool is_marie = (mgr == organizerCoreManager);
		bool is_participant = !!bctbx_list_find_custom(participantManagers,
		                                               (bctbx_compare_func)linphone_core_manager_core_match, mgr->lc);

		int chat_room_count = is_marie ? participantCount - 1 : is_participant ? 1 : 0;
		// chat room in created state
		BC_ASSERT_TRUE(wait_for_list(allCores, &mgr->stat.number_of_LinphoneChatRoomStateCreated, chat_room_count,
		                             liblinphone_tester_sip_timeout));
		if (is_marie) {
			BC_ASSERT_TRUE(wait_for_list(allCores, &mgr->stat.number_of_LinphoneMessageSent,
			                             main_stats.number_of_LinphoneMessageSent + 2, liblinphone_tester_sip_timeout));
		} else {
			BC_ASSERT_TRUE(
			    wait_for_list(allCores, &mgr->stat.number_of_LinphoneMessageReceived,
			                  allStats[participantIndex].number_of_LinphoneMessageReceived + (is_participant ? 1 : 0),
			                  liblinphone_tester_sip_timeout));
			if (!linphone_core_conference_ics_in_message_body_enabled(organizerCoreManager->lc)) {
				BC_ASSERT_TRUE(wait_for_list(allCores, &mgr->stat.number_of_LinphoneMessageReceivedWithFile,
				                             allStats[participantIndex].number_of_LinphoneMessageReceivedWithFile + 2,
				                             liblinphone_tester_sip_timeout));
			}
			if (is_participant) {
				BC_ASSERT_PTR_NOT_NULL(mgr->stat.last_received_chat_message);
				if (mgr->stat.last_received_chat_message != NULL) {
					BC_ASSERT_STRING_EQUAL(linphone_chat_message_get_content_type(mgr->stat.last_received_chat_message),
					                       "text/calendar;conference-event=yes");
				}
			}

			bctbx_list_t *chat_room_participants = bctbx_list_append(NULL, mgr->identity);
			LinphoneChatRoom *cr = linphone_core_search_chat_room(
			    organizerCoreManager->lc, NULL, organizerCoreManager->identity, NULL, chat_room_participants);
			bctbx_list_free(chat_room_participants);
			if (is_participant) BC_ASSERT_PTR_NOT_NULL(cr);
			else BC_ASSERT_PTR_NULL(cr);
			if (cr) {
				LinphoneChatMessage *msg = linphone_chat_room_get_last_message_in_history(cr);
				BC_ASSERT_PTR_NOT_NULL(msg);

				if (msg) {
					const bctbx_list_t *original_contents = linphone_chat_message_get_contents(msg);
					BC_ASSERT_EQUAL(bctbx_list_size(original_contents), 1, size_t, "%zu");
					LinphoneContent *original_content = (LinphoneContent *)bctbx_list_get_data(original_contents);
					BC_ASSERT_PTR_NOT_NULL(original_content);

					LinphoneConferenceInfo *conf_info_in_db =
					    linphone_core_find_conference_information_from_uri(mgr->lc, conferenceAddress);
					if (BC_ASSERT_PTR_NOT_NULL(conf_info_in_db)) {
						LinphoneConferenceInfoState exp_state = LinphoneConferenceInfoStateCancelled;
						unsigned int ics_sequence = allIcs[participantIndex] + (is_participant ? 1 : 0);
						check_conference_info_members(conf_info_in_db, uid2, conferenceAddress, organizerAddress, NULL,
						                              startTime, duration, subject, description, ics_sequence,
						                              exp_state, LinphoneConferenceSecurityLevelNone, TRUE, TRUE, TRUE,
						                              FALSE);

						LinphoneConferenceInfo *conf_info_from_original_content =
						    linphone_factory_create_conference_info_from_icalendar_content(linphone_factory_get(),
						                                                                   original_content);
						if (BC_ASSERT_PTR_NOT_NULL(conf_info_from_original_content)) {
							compare_conference_infos(conf_info_from_original_content, conf_info_in_db, FALSE);
							linphone_conference_info_unref(conf_info_from_original_content);
						}
						linphone_conference_info_unref(conf_info_in_db);
					}
					linphone_chat_message_unref(msg);
				}
			}
		}
	}

	bctbx_list_free(allCores);
	ms_free(allStats);
	ms_free(allIcs);
	if (uid2) ms_free(uid2);
	if (uid) ms_free(uid);
	if (mainInfo) linphone_conference_info_unref(mainInfo);
}

void liblinphone_tester_enter_conference(bctbx_list_t *allCoreManagers,
                                         bctbx_list_t *participantManagers,
                                         LinphoneAddress *conferenceAddress) {
	bctbx_list_t *allCores = linphone_core_manager_get_cores(allCoreManagers);
	char *conferenceAddressStr =
	    (conferenceAddress) ? linphone_address_as_string(conferenceAddress) : ms_strdup("sip:");
	for (bctbx_list_t *it = participantManagers; it; it = bctbx_list_next(it)) {
		LinphoneCoreManager *mgr = (LinphoneCoreManager *)bctbx_list_get_data(it);
		stats mgr_stats = mgr->stat;
		ms_message("%s is entering conference %s", linphone_core_get_identity(mgr->lc), conferenceAddressStr);
		LinphoneCallParams *new_params = linphone_core_create_call_params(mgr->lc, NULL);
		linphone_core_invite_address_with_params_2(mgr->lc, conferenceAddress, new_params, NULL, NULL);
		linphone_call_params_unref(new_params);

		BC_ASSERT_TRUE(wait_for_list(allCores, &mgr->stat.number_of_LinphoneCallOutgoingProgress,
		                             mgr_stats.number_of_LinphoneCallOutgoingProgress + 1,
		                             liblinphone_tester_sip_timeout));
		BC_ASSERT_TRUE(wait_for_list(allCores, &mgr->stat.number_of_LinphoneCallStreamsRunning,
		                             mgr_stats.number_of_LinphoneCallStreamsRunning + 1,
		                             liblinphone_tester_sip_timeout));
		BC_ASSERT_TRUE(wait_for_list(allCores, &mgr->stat.number_of_LinphoneConferenceStateCreated,
		                             mgr_stats.number_of_LinphoneConferenceStateCreated + 1,
		                             liblinphone_tester_sip_timeout));
		BC_ASSERT_TRUE(wait_for_list(allCores, &mgr->stat.number_of_LinphoneSubscriptionOutgoingProgress,
		                             mgr_stats.number_of_LinphoneSubscriptionOutgoingProgress + 1,
		                             liblinphone_tester_sip_timeout));
		BC_ASSERT_TRUE(wait_for_list(allCores, &mgr->stat.number_of_LinphoneSubscriptionActive,
		                             mgr_stats.number_of_LinphoneSubscriptionActive + 1,
		                             liblinphone_tester_sip_timeout));
		LinphoneCall *currentCall = linphone_core_get_current_call(mgr->lc);
		BC_ASSERT_PTR_NOT_NULL(currentCall);
		LinphoneConference *pconference =
		    linphone_core_search_conference(mgr->lc, NULL, mgr->identity, conferenceAddress, NULL);
		BC_ASSERT_PTR_NOT_NULL(pconference);
		if (currentCall && pconference) {
			BC_ASSERT_PTR_EQUAL(linphone_call_get_conference(currentCall), pconference);
		}
		BC_ASSERT_TRUE(wait_for_list(allCores, &mgr->stat.number_of_NotifyFullStateReceived,
		                             mgr_stats.number_of_NotifyFullStateReceived + 1, liblinphone_tester_sip_timeout));
		BC_ASSERT_TRUE(wait_for_list(allCores, &mgr->stat.number_of_LinphoneCallUpdating,
		                             mgr_stats.number_of_LinphoneCallUpdating + 1, liblinphone_tester_sip_timeout));
		BC_ASSERT_TRUE(wait_for_list(allCores, &mgr->stat.number_of_LinphoneCallStreamsRunning,
		                             mgr_stats.number_of_LinphoneCallStreamsRunning + 2,
		                             liblinphone_tester_sip_timeout));
	}

	ms_free(conferenceAddressStr);
	bctbx_list_free(allCores);
}