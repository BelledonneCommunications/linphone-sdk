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

#include "belle-sip/stun-uri.h"
#include "belle_sip_internal.h"
#include "sip/sip_parser.hh"

struct _belle_stun_uri {
	belle_sip_object_t base;
	char *scheme;
	char *host;
	int port;
	char *transport;
};

static void belle_stun_uri_destroy(const belle_stun_uri_t *uri) {
	DESTROY_STRING(uri, scheme)
	DESTROY_STRING(uri, host)
	DESTROY_STRING(uri, transport)
}

static void belle_stun_uri_clone(belle_stun_uri_t *uri, const belle_stun_uri_t *orig) {
	CLONE_STRING(belle_stun_uri, scheme, uri, orig)
	CLONE_STRING(belle_stun_uri, host, uri, orig)
	uri->port = orig->port;
	CLONE_STRING(belle_stun_uri, transport, uri, orig)
}

belle_sip_error_code belle_stun_uri_marshal(const belle_stun_uri_t *uri, char *buff, size_t buff_size, size_t *offset) {
	belle_sip_error_code error = BELLE_SIP_OK;

	if (uri->scheme != nullptr) {
		error = belle_sip_snprintf(buff, buff_size, offset, "%s:", uri->scheme);
		if (error != BELLE_SIP_OK) {
			return error;
		}
	}

	if (uri->host != nullptr) {
		if (strchr(uri->host, ':') != nullptr) { /*ipv6*/
			error = belle_sip_snprintf(buff, buff_size, offset, "[%s]", uri->host);
		} else {
			error = belle_sip_snprintf(buff, buff_size, offset, "%s", uri->host);
		}
		if (error != BELLE_SIP_OK) {
			return error;
		}
	}

	if (uri->port > 0) {
		error = belle_sip_snprintf(buff, buff_size, offset, ":%i", uri->port);
		if (error != BELLE_SIP_OK) {
			return error;
		}
	}

	if (uri->transport != nullptr) {
		error = belle_sip_snprintf(buff, buff_size, offset, "?transport=%s", uri->transport);
		if (error != BELLE_SIP_OK) {
			return error;
		}
	}

	return BELLE_SIP_OK;
}

GET_SET_STRING(belle_stun_uri, scheme);
GET_SET_STRING(belle_stun_uri, host);
GET_SET_STRING(belle_stun_uri, transport);
GET_SET_INT(belle_stun_uri, port, int)
BELLE_PARSE(belle_, stun_uri, true)

BELLE_SIP_DECLARE_NO_IMPLEMENTED_INTERFACES(belle_stun_uri_t);
BELLE_SIP_INSTANCIATE_VPTR(
    belle_stun_uri_t, belle_sip_object_t, belle_stun_uri_destroy, belle_stun_uri_clone, belle_stun_uri_marshal, FALSE);

belle_stun_uri_t *belle_stun_uri_new(void) {
	auto *obj = belle_sip_object_new(belle_stun_uri_t);
	obj->scheme = nullptr;
	obj->host = nullptr;
	obj->port = 0;
	obj->transport = nullptr;
	return obj;
}

char *belle_stun_uri_to_string(const belle_stun_uri_t *uri) {
	return belle_sip_object_to_string(uri);
}
