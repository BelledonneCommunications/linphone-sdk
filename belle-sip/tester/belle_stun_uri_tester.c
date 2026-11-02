/*
 * Copyright (c) 2012-2026 Belledonne Communications SARL.
 *
 * This file is part of belle-sip.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include "bctoolbox/tester.h"
#include "belle-sip/belle-sip.h"
#include "belle_sip_tester.h"

static void test_uri_without_scheme(void) {
	belle_stun_uri_t *source_uri = belle_stun_uri_parse("stun.example.org");
	char *source_uri_raw = belle_sip_object_to_string(source_uri);
	belle_stun_uri_t *first_uri = belle_stun_uri_parse(source_uri_raw);
	belle_stun_uri_t *uri = BELLE_STUN_URI(belle_sip_object_clone(BELLE_SIP_OBJECT(first_uri)));
	belle_sip_free(source_uri_raw);
	belle_sip_object_unref(source_uri);
	belle_sip_object_unref(first_uri);

	BC_ASSERT_PTR_NULL(belle_stun_uri_get_scheme(uri));
	BC_ASSERT_STRING_EQUAL(belle_stun_uri_get_host(uri), "stun.example.org");
	BC_ASSERT_EQUAL(belle_stun_uri_get_port(uri), 0, int, "%d");
	BC_ASSERT_PTR_NULL(belle_stun_uri_get_transport(uri));

	belle_sip_object_unref(uri);
}

static void test_uri_with_scheme(const char *uri_string, const char *scheme) {
	belle_stun_uri_t *source_uri = belle_stun_uri_parse(uri_string);
	char *source_uri_raw = belle_stun_uri_to_string(source_uri);
	belle_stun_uri_t *first_uri = belle_stun_uri_parse(source_uri_raw);
	belle_stun_uri_t *uri = BELLE_STUN_URI(belle_sip_object_clone(BELLE_SIP_OBJECT(first_uri)));
	belle_sip_free(source_uri_raw);
	belle_sip_object_unref(source_uri);
	belle_sip_object_unref(first_uri);

	BC_ASSERT_STRING_EQUAL(belle_stun_uri_get_scheme(uri), scheme);
	BC_ASSERT_STRING_EQUAL(belle_stun_uri_get_host(uri), "stun.example.org");
	BC_ASSERT_EQUAL(belle_stun_uri_get_port(uri), 0, int, "%d");
	BC_ASSERT_PTR_NULL(belle_stun_uri_get_transport(uri));

	belle_sip_object_unref(uri);
}

static void test_uri_with_stun_scheme(void) {
	test_uri_with_scheme("stun:stun.example.org", "stun");
}

static void test_uri_with_turn_scheme(void) {
	test_uri_with_scheme("turn:stun.example.org", "turn");
}

static void test_uri_with_turns_scheme(void) {
	test_uri_with_scheme("turns:stun.example.org", "turns");
}

static void test_uri_with_invalid_scheme(void) {
	belle_stun_uri_t *uri = belle_stun_uri_parse("http:stun.example.org");
	BC_ASSERT_PTR_NULL(uri);
}

static void test_uri_with_invalid_query(void) {
	belle_stun_uri_t *uri = belle_stun_uri_parse("turn:stun.example.org?via=localhost");
	BC_ASSERT_PTR_NULL(uri);
}

static void test_uri_with_invalid_transport(void) {
	belle_stun_uri_t *uri = belle_stun_uri_parse("turn:stun.example.org?transport=SCTP");
	BC_ASSERT_PTR_NULL(uri);
}

static void test_uri_with_port(void) {
	belle_stun_uri_t *source_uri = belle_stun_uri_parse("stun:stun.example.org:3478");
	char *source_uri_raw = belle_sip_object_to_string(source_uri);
	belle_stun_uri_t *first_uri = belle_stun_uri_parse(source_uri_raw);
	belle_stun_uri_t *uri = BELLE_STUN_URI(belle_sip_object_clone(BELLE_SIP_OBJECT(first_uri)));
	belle_sip_free(source_uri_raw);
	belle_sip_object_unref(source_uri);
	belle_sip_object_unref(first_uri);

	BC_ASSERT_STRING_EQUAL(belle_stun_uri_get_scheme(uri), "stun");
	BC_ASSERT_STRING_EQUAL(belle_stun_uri_get_host(uri), "stun.example.org");
	BC_ASSERT_EQUAL(belle_stun_uri_get_port(uri), 3478, int, "%d");
	BC_ASSERT_PTR_NULL(belle_stun_uri_get_transport(uri));

	belle_sip_object_unref(uri);
}

static void test_uri_with_transport(void) {
	belle_stun_uri_t *source_uri = belle_stun_uri_parse("turn:stun.example.org?transport=TCP");
	char *source_uri_raw = belle_sip_object_to_string(source_uri);
	belle_stun_uri_t *first_uri = belle_stun_uri_parse(source_uri_raw);
	belle_stun_uri_t *uri = BELLE_STUN_URI(belle_sip_object_clone(BELLE_SIP_OBJECT(first_uri)));
	belle_sip_free(source_uri_raw);
	belle_sip_object_unref(source_uri);
	belle_sip_object_unref(first_uri);

	BC_ASSERT_STRING_EQUAL(belle_stun_uri_get_scheme(uri), "turn");
	BC_ASSERT_STRING_EQUAL(belle_stun_uri_get_host(uri), "stun.example.org");
	BC_ASSERT_EQUAL(belle_stun_uri_get_port(uri), 0, int, "%d");
	BC_ASSERT_STRING_EQUAL(belle_stun_uri_get_transport(uri), "TCP");

	belle_sip_object_unref(uri);
}

static void test_uri_with_port_and_transport(void) {
	belle_stun_uri_t *source_uri = belle_stun_uri_parse("TURNS:stun.example.org:5349?transport=tcp");
	char *source_uri_raw = belle_sip_object_to_string(source_uri);
	belle_stun_uri_t *first_uri = belle_stun_uri_parse(source_uri_raw);
	belle_stun_uri_t *uri = BELLE_STUN_URI(belle_sip_object_clone(BELLE_SIP_OBJECT(first_uri)));
	belle_sip_free(source_uri_raw);
	belle_sip_object_unref(source_uri);
	belle_sip_object_unref(first_uri);

	BC_ASSERT_STRING_EQUAL(belle_stun_uri_get_scheme(uri), "TURNS");
	BC_ASSERT_STRING_EQUAL(belle_stun_uri_get_host(uri), "stun.example.org");
	BC_ASSERT_EQUAL(belle_stun_uri_get_port(uri), 5349, int, "%d");
	BC_ASSERT_STRING_EQUAL(belle_stun_uri_get_transport(uri), "tcp");

	belle_sip_object_unref(uri);
}

static test_t tests[] = {
    TEST_NO_TAG("URI without scheme", test_uri_without_scheme),
    TEST_NO_TAG("URI with stun scheme", test_uri_with_stun_scheme),
    TEST_NO_TAG("URI with turn scheme", test_uri_with_turn_scheme),
    TEST_NO_TAG("URI with turns scheme", test_uri_with_turns_scheme),
    TEST_NO_TAG("URI with invalid scheme", test_uri_with_invalid_scheme),
    TEST_NO_TAG("URI with invalid query", test_uri_with_invalid_query),
    TEST_NO_TAG("URI with invalid transport", test_uri_with_invalid_transport),
    TEST_NO_TAG("URI with port", test_uri_with_port),
    TEST_NO_TAG("URI with transport", test_uri_with_transport),
    TEST_NO_TAG("URI with port and transport", test_uri_with_port_and_transport),
};

test_suite_t stun_uri_test_suite = {"STUN/TURN URI",
                                    NULL,
                                    NULL,
                                    belle_sip_tester_before_each,
                                    belle_sip_tester_after_each,
                                    sizeof(tests) / sizeof(tests[0]),
                                    tests,
                                    0,
                                    0};
