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
#include "belle-sip/object.h"
#include "belle_sip_internal.h"
#include "belle_sip_tester.h"

#include "register_tester.h"

#ifndef _WIN32
#include <inttypes.h>
#include <sys/types.h>
#endif

#define INT_TO_VOIDPTR(i) ((void *)(intptr_t)(i))
#define VOIDPTR_TO_INT(p) ((int)(intptr_t)(p))

static int foreach_called = 0;
static int destroy_called = 0;
static int clone_called = 0;

static void test_object_data_string_destroy(void *data) {
	belle_sip_free(data);
	destroy_called++;
}

static void *test_object_data_string_clone(const char *name, void *data) {
	clone_called++;
	if (strcmp(name, "test_str") == 0) return belle_sip_strdup(data);
	return data;
}

static void test_object_data_foreach_cb(const char *name, void *data, void *udata) {
	(void)name;
	(void)data;
	(void)udata;
	foreach_called++;
}

static void test_object_data(void) {
	belle_sip_object_t *obj = belle_sip_object_new(belle_sip_object_t);
	belle_sip_object_t *cloned = belle_sip_object_new(belle_sip_object_t);
	int i = 123;
	const char *str = "toto", *str2 = "titi";

	/* normal insertion with no destroy callback */

	// should return 0
	BC_ASSERT_EQUAL(belle_sip_object_data_set(obj, "test_i", INT_TO_VOIDPTR(i), NULL), 0, int, "%d");
	// should return the value we put in it
	BC_ASSERT_EQUAL(VOIDPTR_TO_INT(belle_sip_object_data_get(obj, "test_i")), i, int, "%d");

	/*
	 * Overwriting insertion
	 */

	// overwrite data: should return 1 when set()
	i = 124;
	BC_ASSERT_EQUAL(belle_sip_object_data_set(obj, "test_i", INT_TO_VOIDPTR(i), NULL), 1, int, "%d");
	// should return the new value we put in it
	BC_ASSERT_EQUAL(VOIDPTR_TO_INT(belle_sip_object_data_get(obj, "test_i")), i, int, "%d");

	/*
	 * normal insertion with destroy callback
	 */

	BC_ASSERT_EQUAL(
	    belle_sip_object_data_set(obj, "test_str", (void *)belle_sip_strdup(str), test_object_data_string_destroy), 0,
	    int, "%d");

	// we should get back the same string
	BC_ASSERT_STRING_EQUAL((const char *)belle_sip_object_data_get(obj, "test_str"), str);

	BC_ASSERT_EQUAL(belle_sip_object_data_remove(obj, "test_str"), 0, int, "%d");
	// we expect the destroy() function to be called on removal
	BC_ASSERT_EQUAL(destroy_called, 1, int, "%d");
	destroy_called = 0;

	/*
	 * string insertion and replace
	 */
	belle_sip_object_data_set(obj, "test_str", (void *)belle_sip_strdup(str), test_object_data_string_destroy);
	belle_sip_object_data_set(obj, "test_str", (void *)belle_sip_strdup(str2), test_object_data_string_destroy);
	BC_ASSERT_EQUAL(destroy_called, 1, int, "%d"); // we expect the dtor to have been called to free the first string

	/*
	 * Get non-existent key
	 */
	BC_ASSERT_PTR_NULL(belle_sip_object_data_get(obj, "non-exist"));

	/*
	 * test cloning the dictionary
	 */
	belle_sip_object_data_clone(obj, cloned, test_object_data_string_clone);
	BC_ASSERT_EQUAL(clone_called, 2, int,
	                "%d"); // we expect the clone function to be called for "test_i" and "test_st, int, "%d"r"

	// the values should be equal
	BC_ASSERT_EQUAL(VOIDPTR_TO_INT(belle_sip_object_data_get(obj, "test_i")),
	                VOIDPTR_TO_INT(belle_sip_object_data_get(cloned, "test_i")), int, "%d");

	BC_ASSERT_STRING_EQUAL((const char *)belle_sip_object_data_get(obj, "test_str"),
	                       (const char *)belle_sip_object_data_get(cloned, "test_str"));
	// but the pointers should be different
	BC_ASSERT_PTR_NOT_EQUAL(belle_sip_object_data_get(obj, "test_str"), belle_sip_object_data_get(cloned, "test_str"));

	/*
	 * Foreach test
	 */
	belle_sip_object_data_foreach(obj, test_object_data_foreach_cb, NULL);
	BC_ASSERT_EQUAL(foreach_called, 2, int, "%d");

	belle_sip_object_unref(obj);
	belle_sip_object_unref(cloned);
}

static const char *parts_id[] = {"6h-Yqv3@sip.linphonecyberattack.fr", "Azgwg6Q@sip.linphonecyberattack.fr",
                                 "0NKY7am@sip.linphonecyberattack.fr", "p8AxOjL@sip.linphonecyberattack.fr",
                                 "HqquRnL@sip.linphonecyberattack.fr", "ftVeEXj@sip.linphonecyberattack.fr",
                                 "3OQQ~t4@sip.linphonecyberattack.fr"};
static const char *parts_content[] = {
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\" ?>\n"
    "<list xmlns=\"urn:ietf:params:xml:ns:rlmi\" fullState=\"false\" uri=\"sip:rls@sip.linphonecyberattack.fr\" "
    "version=\"1\">\n"
    "  <resource uri=\"sip:francois@sip.linphonecyberattack.fr\">\n"
    "    <instance cid=\"Azgwg6Q@sip.linphonecyberattack.fr\" id=\"1\" state=\"active\"/>\n"
    "  </resource>\n"
    "  <resource uri=\"sip:simon@sip.linphonecyberattack.fr\">\n"
    "    <instance cid=\"0NKY7am@sip.linphonecyberattack.fr\" id=\"1\" state=\"active\"/>\n"
    "  </resource>\n"
    "  <resource uri=\"sip:gautier@sip.linphonecyberattack.fr\">\n"
    "    <instance cid=\"p8AxOjL@sip.linphonecyberattack.fr\" id=\"1\" state=\"active\"/>\n"
    "  </resource>\n"
    "  <resource uri=\"sip:margaux@sip.linphonecyberattack.fr\">\n"
    "    <instance cid=\"HqquRnL@sip.linphonecyberattack.fr\" id=\"1\" state=\"active\"/>\n"
    "  </resource>\n"
    "  <resource uri=\"sip:marielle@sip.linphonecyberattack.fr\">\n"
    "    <instance cid=\"ftVeEXj@sip.linphonecyberattack.fr\" id=\"1\" state=\"active\"/>\n"
    "  </resource>\n"
    "  <resource uri=\"sip:sylvain@sip.linphonecyberattack.fr\">\n"
    "    <instance cid=\"3OQQ~t4@sip.linphonecyberattack.fr\" id=\"1\" state=\"active\"/>\n"
    "  </resource>\n"
    "</list>\n",
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\" ?>\n"
    "<presence xmlns=\"urn:ietf:params:xml:ns:pidf\" entity=\"sip:francois@sip.linphonecyberattack.fr\">\n"
    "  <tuple id=\"pfaa79\">\n"
    "    <status>\n"
    "      <basic>open</basic>\n"
    "    </status>\n"
    "    <contact>sip:francois@sip.linphonecyberattack.fr</contact>\n"
    "    <timestamp>2016-06-13T16:12:48</timestamp>\n"
    "  </tuple>\n"
    "</presence>",
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\" ?>\n"
    "<presence xmlns=\"urn:ietf:params:xml:ns:pidf\" entity=\"sip:simon@sip.linphonecyberattack.fr\">\n"
    "  <tuple id=\"d-0p-1\">\n"
    "    <status>\n"
    "      <basic>open</basic>\n"
    "    </status>\n"
    "    <contact>sip:simon@sip.linphonecyberattack.fr</contact>\n"
    "    <timestamp>2016-06-13T16:12:48</timestamp>\n"
    "  </tuple>\n"
    "</presence>",
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\" ?>\n"
    "<presence xmlns=\"urn:ietf:params:xml:ns:pidf\" entity=\"sip:gautier@sip.linphonecyberattack.fr\">\n"
    "  <tuple id=\"fz3ywt\">\n"
    "    <status>\n"
    "      <basic>open</basic>\n"
    "    </status>\n"
    "    <contact>sip:gautier@sip.linphonecyberattack.fr</contact>\n"
    "    <timestamp>2016-06-13T16:12:48</timestamp>\n"
    "  </tuple>\n"
    "</presence>",
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\" ?>\n"
    "<presence xmlns=\"urn:ietf:params:xml:ns:pidf\" entity=\"sip:margaux@sip.linphonecyberattack.fr\">\n"
    "  <tuple id=\"_p7ttd\">\n"
    "    <status>\n"
    "      <basic>open</basic>\n"
    "    </status>\n"
    "    <contact>sip:margaux@sip.linphonecyberattack.fr</contact>\n"
    "    <timestamp>2016-06-13T16:12:48</timestamp>\n"
    "  </tuple>\n"
    "</presence>",
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\" ?>\n"
    "<presence xmlns=\"urn:ietf:params:xml:ns:pidf\" entity=\"sip:marielle@sip.linphonecyberattack.fr\">\n"
    "  <tuple id=\"bro6yr\">\n"
    "    <status>\n"
    "      <basic>open</basic>\n"
    "    </status>\n"
    "    <contact>sip:marielle@sip.linphonecyberattack.fr</contact>\n"
    "    <timestamp>2016-06-13T16:12:48</timestamp>\n"
    "  </tuple>\n"
    "</presence>",
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\" ?>\n"
    "<presence xmlns=\"urn:ietf:params:xml:ns:pidf\" entity=\"sip:sylvain@sip.linphonecyberattack.fr\">\n"
    "  <tuple id=\"bhpk9z\">\n"
    "    <status>\n"
    "      <basic>open</basic>\n"
    "    </status>\n"
    "    <contact>sip:sylvain@sip.linphonecyberattack.fr</contact>\n"
    "    <timestamp>2016-06-13T16:12:48</timestamp>\n"
    "  </tuple>\n"
    "</presence>"};

static void test_presence_marshal(void) {
	char *desc;
	unsigned int i;

	belle_sip_memory_body_handler_t *mbh;
	belle_sip_multipart_body_handler_t *mpbh =
	    belle_sip_multipart_body_handler_new(NULL, NULL, NULL, MULTIPART_BOUNDARY);
	belle_sip_object_ref(mpbh);
	for (i = 0; i < 7; i++) {
		belle_sip_header_t *content_transfer_encoding = belle_sip_header_create("Content-Transfer-Encoding", "binary");
		belle_sip_header_t *content_id = belle_sip_header_create("Content-Id", parts_id[i]);
		belle_sip_header_t *content_type;
		if (i == 0) {
			content_type =
			    BELLE_SIP_HEADER(belle_sip_header_content_type_create("application", "rlmi+xml; charset=\"UTF-8\""));
		} else {
			content_type =
			    BELLE_SIP_HEADER(belle_sip_header_content_type_create("application", "pidf+xml; charset=\"UTF-8\""));
		}
		mbh = belle_sip_memory_body_handler_new_copy_from_buffer((void *)parts_content[i], strlen(parts_content[i]),
		                                                         NULL, NULL);
		belle_sip_body_handler_add_header(BELLE_SIP_BODY_HANDLER(mbh), content_transfer_encoding);
		belle_sip_body_handler_add_header(BELLE_SIP_BODY_HANDLER(mbh), content_id);
		belle_sip_body_handler_add_header(BELLE_SIP_BODY_HANDLER(mbh), content_type);
		belle_sip_multipart_body_handler_add_part(mpbh, BELLE_SIP_BODY_HANDLER(mbh));
	}
	desc = belle_sip_object_to_string(mpbh);
	BC_ASSERT_PTR_NOT_NULL(desc);

	if (desc != NULL) {
		BC_ASSERT_EQUAL((unsigned int)strlen(desc), 4688, unsigned int, "%u");
		belle_sip_message("Body is [%s]", desc);
	}
	belle_sip_multipart_body_handler_t *memory_mpbh = belle_sip_multipart_body_handler_new_from_buffer(
	    desc, strlen(desc), belle_sip_multipart_body_handler_get_boundary(mpbh));

	const bctbx_list_t *parts = belle_sip_multipart_body_handler_get_parts(memory_mpbh);
	for (i = 0; i < 7; i++) {
		belle_sip_body_handler_t *part = (belle_sip_body_handler_t *)parts->data;
		BC_ASSERT_EQUAL((int)belle_sip_body_handler_get_size(part), (int)strlen(parts_content[i]), int, "%i");
		parts = parts->next;
	}

	belle_sip_object_unref(mpbh);
	belle_sip_object_unref(memory_mpbh);
	belle_sip_free(desc);
}

static void test_compressed_body(const char *encoding) {
	belle_sip_memory_body_handler_t *mbh = belle_sip_memory_body_handler_new_copy_from_buffer(
	    (void *)parts_content[0], strlen(parts_content[0]), NULL, NULL);
	belle_sip_memory_body_handler_apply_encoding(mbh, encoding);
	BC_ASSERT_EQUAL(belle_sip_memory_body_handler_unapply_encoding(mbh, encoding), 0, int, "%i");
	belle_sip_object_unref(mbh);
}

static void test_compressed_body_deflate(void) {
	test_compressed_body("deflate");
}

static void test_compressed_body_gzip(void) {
	test_compressed_body("gzip");
}

static void test_truncated_compressed_body(const char *encoding) {
	belle_sip_memory_body_handler_t *mbh = belle_sip_memory_body_handler_new_copy_from_buffer(
	    (void *)parts_content[0], strlen(parts_content[0]), NULL, NULL);
	belle_sip_memory_body_handler_apply_encoding(mbh, encoding);
	/* Truncate the body */
	belle_sip_body_handler_set_size(BELLE_SIP_BODY_HANDLER(mbh),
	                                belle_sip_body_handler_get_size(BELLE_SIP_BODY_HANDLER(mbh)) - 5);
	BC_ASSERT_EQUAL(belle_sip_memory_body_handler_unapply_encoding(mbh, encoding), -1, int, "%i");
	belle_sip_object_unref(mbh);
}

static void test_truncated_compressed_body_deflate(void) {
	test_truncated_compressed_body("deflate");
}

static void test_truncated_compressed_body_gzip(void) {
	test_truncated_compressed_body("gzip");
}

static belle_sip_multipart_body_handler_t *
create_test_multipart(const char *const *bodies, size_t count, const char *boundary) {
	belle_sip_multipart_body_handler_t *mpbh = belle_sip_multipart_body_handler_new(NULL, NULL, NULL, boundary);
	belle_sip_object_ref(mpbh);
	for (size_t i = 0; i < count; i++) {
		belle_sip_header_t *content_type =
		    BELLE_SIP_HEADER(belle_sip_header_content_type_create("text", "plain; charset=\"UTF-8\""));
		belle_sip_memory_body_handler_t *mbh =
		    belle_sip_memory_body_handler_new_copy_from_buffer((const void *)bodies[i], strlen(bodies[i]), NULL, NULL);
		belle_sip_body_handler_add_header(BELLE_SIP_BODY_HANDLER(mbh), content_type);
		belle_sip_multipart_body_handler_add_part(mpbh, BELLE_SIP_BODY_HANDLER(mbh));
	}
	return mpbh;
}

static void test_multipart_marshal_small_buffers(void) {
	static const char *bodies[] = {"First part payload with some data", "Second part payload", "Third part payload!"};
	const size_t canary_len = 64;
	const uint8_t canary_byte = 0xAA;
	belle_sip_multipart_body_handler_t *mpbh = create_test_multipart(bodies, 3, NULL);
	size_t expected_size = belle_sip_body_handler_get_size(BELLE_SIP_BODY_HANDLER(mpbh));
	char *buf = (char *)belle_sip_malloc(expected_size + 16 + canary_len);

	/* Exhaustively test every buffer size from 0 up to expected_size + 10,
	 * hitting every boundary condition including remaining < boundary_len + 8. */
	for (size_t buf_size = 0; buf_size <= expected_size + 10; buf_size++) {
		size_t offset = 0;
		memset(buf, 0x55, buf_size);
		memset(buf + buf_size, canary_byte, canary_len);

		belle_sip_error_code err = belle_sip_object_marshal(BELLE_SIP_OBJECT(mpbh), buf, buf_size, &offset);
		if (buf_size < expected_size) {
			BC_ASSERT_EQUAL(err, BELLE_SIP_BUFFER_OVERFLOW, int, "%i");
			BC_ASSERT_LOWER_STRICT(offset, buf_size + 1, size_t, "%zu");
		} else {
			BC_ASSERT_EQUAL(err, BELLE_SIP_OK, int, "%i");
			BC_ASSERT_EQUAL(offset, expected_size, size_t, "%zu");
		}

		/* Ensure no byte was written past buf_size */
		for (size_t c = 0; c < canary_len; c++) {
			if ((uint8_t)buf[buf_size + c] != canary_byte) {
				BC_FAIL("Buffer overflow detected past buf_size during multipart marshal");
				break;
			}
		}
	}

	/* Verify final marshaled buffer parses back cleanly */
	{
		size_t offset = 0;
		belle_sip_error_code err = belle_sip_object_marshal(BELLE_SIP_OBJECT(mpbh), buf, expected_size, &offset);
		BC_ASSERT_EQUAL(err, BELLE_SIP_OK, int, "%i");
		BC_ASSERT_EQUAL(offset, expected_size, size_t, "%zu");
		buf[offset] = '\0';

		belle_sip_multipart_body_handler_t *parsed = belle_sip_multipart_body_handler_new_from_buffer(
		    buf, offset, belle_sip_multipart_body_handler_get_boundary(mpbh));
		const bctbx_list_t *parts = belle_sip_multipart_body_handler_get_parts(parsed);
		BC_ASSERT_EQUAL((int)bctbx_list_size(parts), 3, int, "%i");
		for (size_t i = 0; i < 3 && parts != NULL; i++, parts = parts->next) {
			belle_sip_body_handler_t *part = (belle_sip_body_handler_t *)parts->data;
			BC_ASSERT_EQUAL(belle_sip_body_handler_get_size(part), strlen(bodies[i]), size_t, "%zu");
			BC_ASSERT_STRING_EQUAL(
			    (const char *)belle_sip_memory_body_handler_get_buffer(BELLE_SIP_MEMORY_BODY_HANDLER(part)), bodies[i]);
		}
		belle_sip_object_unref(parsed);
	}

	belle_sip_free(buf);
	belle_sip_object_unref(mpbh);
}

static void test_multipart_marshal_large_multi_parts(void) {
	const size_t part_count = 50;
	const size_t part_size = 1200;
	char *payload = (char *)belle_sip_malloc(part_size + 1);
	memset(payload, 'A', part_size);
	payload[part_size] = '\0';

	belle_sip_multipart_body_handler_t *mpbh = belle_sip_multipart_body_handler_new(NULL, NULL, NULL, NULL);
	belle_sip_object_ref(mpbh);
	/* Force small initial hint to exercise multiple buffer doublings in belle_sip_object_to_string */
	BELLE_SIP_OBJECT(mpbh)->vptr->tostring_bufsize_hint = 128;

	for (size_t i = 0; i < part_count; i++) {
		belle_sip_header_t *content_type =
		    BELLE_SIP_HEADER(belle_sip_header_content_type_create("application", "octet-stream"));
		belle_sip_memory_body_handler_t *mbh =
		    belle_sip_memory_body_handler_new_copy_from_buffer(payload, part_size, NULL, NULL);
		belle_sip_body_handler_add_header(BELLE_SIP_BODY_HANDLER(mbh), content_type);
		belle_sip_multipart_body_handler_add_part(mpbh, BELLE_SIP_BODY_HANDLER(mbh));
	}

	char *desc = belle_sip_object_to_string(mpbh);
	BC_ASSERT_PTR_NOT_NULL(desc);
	if (desc != NULL) {
		size_t expected_size = belle_sip_body_handler_get_size(BELLE_SIP_BODY_HANDLER(mpbh));
		BC_ASSERT_EQUAL(strlen(desc), expected_size, size_t, "%zu");

		belle_sip_multipart_body_handler_t *parsed = belle_sip_multipart_body_handler_new_from_buffer(
		    desc, strlen(desc), belle_sip_multipart_body_handler_get_boundary(mpbh));
		const bctbx_list_t *parts = belle_sip_multipart_body_handler_get_parts(parsed);
		BC_ASSERT_EQUAL(bctbx_list_size(parts), part_count, size_t, "%zu");
		for (size_t i = 0; i < part_count && parts != NULL; i++, parts = parts->next) {
			belle_sip_body_handler_t *part = (belle_sip_body_handler_t *)parts->data;
			BC_ASSERT_EQUAL(belle_sip_body_handler_get_size(part), part_size, size_t, "%zu");
		}
		belle_sip_object_unref(parsed);
		belle_sip_free(desc);
	}

	belle_sip_free(payload);
	belle_sip_object_unref(mpbh);
}

static void test_multipart_marshal_empty_part(void) {
	static const char *cases[][3] = {
	    {"First part", "", NULL},
	    {"", "Second part", NULL},
	    {"First part", "", "Third part"},
	    {"", NULL, NULL},
	};
	static const size_t counts[] = {2, 2, 3, 1};

	for (size_t c = 0; c < sizeof(counts) / sizeof(counts[0]); c++) {
		belle_sip_multipart_body_handler_t *mpbh = create_test_multipart(cases[c], counts[c], NULL);
		size_t expected_size = belle_sip_body_handler_get_size(BELLE_SIP_BODY_HANDLER(mpbh));
		char *desc = belle_sip_object_to_string(mpbh);
		BC_ASSERT_PTR_NOT_NULL(desc);
		if (desc != NULL) {
			BC_ASSERT_EQUAL(strlen(desc), expected_size, size_t, "%zu");
			belle_sip_multipart_body_handler_t *parsed = belle_sip_multipart_body_handler_new_from_buffer(
			    desc, strlen(desc), belle_sip_multipart_body_handler_get_boundary(mpbh));
			const bctbx_list_t *parts = belle_sip_multipart_body_handler_get_parts(parsed);
			BC_ASSERT_EQUAL(bctbx_list_size(parts), counts[c], size_t, "%zu");
			for (size_t i = 0; i < counts[c] && parts != NULL; i++, parts = parts->next) {
				belle_sip_body_handler_t *part = (belle_sip_body_handler_t *)parts->data;
				BC_ASSERT_EQUAL(belle_sip_body_handler_get_size(part), strlen(cases[c][i]), size_t, "%zu");
			}
			belle_sip_object_unref(parsed);
			belle_sip_free(desc);
		}
		belle_sip_object_unref(mpbh);
	}
}

static void test_multipart_send_chunk_overflow_preserves_state(void) {
	static const char *bodies[] = {"Hello world", "Second chunk"};
	belle_sip_multipart_body_handler_t *mpbh = create_test_multipart(bodies, 2, NULL);
	belle_sip_body_handler_t *bh = BELLE_SIP_BODY_HANDLER(mpbh);
	size_t expected_size = belle_sip_body_handler_get_size(bh);
	uint8_t *out = (uint8_t *)belle_sip_malloc(expected_size + 1);

	belle_sip_body_handler_begin_send_transfer(bh);

	/* 1. Chunk smaller than boundary_len + 8 must return BELLE_SIP_BUFFER_OVERFLOW and preserve transfered=0 */
	size_t chunk_size = 10;
	belle_sip_error_code ret = belle_sip_body_handler_send_chunk(bh, NULL, out, &chunk_size);
	BC_ASSERT_EQUAL(ret, BELLE_SIP_BUFFER_OVERFLOW, int, "%i");
	BC_ASSERT_EQUAL(belle_sip_body_handler_get_transfered_size(bh), 0, size_t, "%zu");

	/* 2. Chunk larger than boundary_len + 8 but smaller than headers + separator + 1 */
	chunk_size = strlen(belle_sip_multipart_body_handler_get_boundary(mpbh)) + 12;
	ret = belle_sip_body_handler_send_chunk(bh, NULL, out, &chunk_size);
	BC_ASSERT_EQUAL(ret, BELLE_SIP_BUFFER_OVERFLOW, int, "%i");
	BC_ASSERT_EQUAL(belle_sip_body_handler_get_transfered_size(bh), 0, size_t, "%zu");

	/* 3. Subsequent send_chunk calls with sufficient buffer must complete cleanly (EOF: BELLE_SIP_OK + size == 0) */
	size_t total = 0;
	do {
		chunk_size = expected_size - total;
		ret = belle_sip_body_handler_send_chunk(bh, NULL, out + total, &chunk_size);
		BC_ASSERT_EQUAL(ret, BELLE_SIP_OK, int, "%i");
		if (ret != BELLE_SIP_OK) break;
		total += chunk_size;
	} while (chunk_size > 0);

	BC_ASSERT_EQUAL(ret, BELLE_SIP_OK, int, "%i");
	BC_ASSERT_EQUAL(total, expected_size, size_t, "%zu");
	belle_sip_body_handler_end_transfer(bh);

	belle_sip_free(out);
	belle_sip_object_unref(mpbh);
}

typedef struct {
	int call_count;
	const char *chunk;
} user_bh_stop_ctx_t;

static int user_bh_early_stop_send_cb(belle_sip_user_body_handler_t *obj,
                                      belle_sip_message_t *msg,
                                      void *user_data,
                                      size_t offset,
                                      uint8_t *buffer,
                                      size_t *size) {
	user_bh_stop_ctx_t *ctx = (user_bh_stop_ctx_t *)user_data;
	size_t len = strlen(ctx->chunk);
	ctx->call_count++;
	if (*size < len) len = *size;
	memcpy(buffer, ctx->chunk, len);
	*size = len;
	return BELLE_SIP_STOP;
}

static void test_user_body_handler_early_stop(void) {
	user_bh_stop_ctx_t ctx = {0, "partial"};
	/* Declare expected_size larger than what send_cb will provide before returning BELLE_SIP_STOP */
	belle_sip_user_body_handler_t *ubh =
	    belle_sip_user_body_handler_new(100, NULL, NULL, NULL, user_bh_early_stop_send_cb, NULL, &ctx);
	belle_sip_object_ref(ubh);

	char *str = belle_sip_object_to_string(ubh);
	BC_ASSERT_PTR_NOT_NULL(str);
	if (str != NULL) {
		BC_ASSERT_STRING_EQUAL(str, "partial");
		belle_sip_free(str);
	}
	/* send_cb must have been called only once despite returning BELLE_SIP_STOP before expected_size */
	BC_ASSERT_EQUAL(ctx.call_count, 1, int, "%i");

	belle_sip_object_unref(ubh);
}

static test_t core_tests[] = {
    TEST_NO_TAG("Object Data", test_object_data),
    TEST_NO_TAG("Presence marshal", test_presence_marshal),
    TEST_NO_TAG("Compressed body (deflate)", test_compressed_body_deflate),
    TEST_NO_TAG("Compressed body (gzip)", test_compressed_body_gzip),
    TEST_NO_TAG("Truncated compressed body (deflate)", test_truncated_compressed_body_deflate),
    TEST_NO_TAG("Truncated compressed body (gzip)", test_truncated_compressed_body_gzip),
    TEST_NO_TAG("Multipart marshal small buffers", test_multipart_marshal_small_buffers),
    TEST_NO_TAG("Multipart marshal large multi parts", test_multipart_marshal_large_multi_parts),
    TEST_NO_TAG("Multipart marshal empty part", test_multipart_marshal_empty_part),
    TEST_NO_TAG("Multipart send_chunk overflow preserves state", test_multipart_send_chunk_overflow_preserves_state),
    TEST_NO_TAG("User body handler early stop", test_user_body_handler_early_stop),
};

test_suite_t core_test_suite = {"Core",
                                NULL,
                                NULL,
                                belle_sip_tester_before_each,
                                belle_sip_tester_after_each,
                                sizeof(core_tests) / sizeof(core_tests[0]),
                                core_tests,
                                0,
                                0};
