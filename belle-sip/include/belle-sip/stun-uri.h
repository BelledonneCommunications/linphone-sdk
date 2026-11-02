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

#ifndef BELLE_STUN_URI_H_
#define BELLE_STUN_URI_H_

#include "belle-sip/defs.h"
#include "belle-sip/types.h"
#include "belle-sip/utils.h"

BELLE_SIP_BEGIN_DECLS

/**
 * Creates a STUN/TURN uri object.
 */
BELLESIP_EXPORT belle_stun_uri_t *belle_stun_uri_new(void);

/**
 * Parses a STUN/TURN uri.
 */
BELLESIP_EXPORT belle_stun_uri_t *belle_stun_uri_parse(const char *uri);

/*
 * Returns the host part of the uri.
 */
BELLESIP_EXPORT const char *belle_stun_uri_get_host(const belle_stun_uri_t *uri);

/**
 * Returns the port of the uri, if not specified in the uri returns 0.
 */
BELLESIP_EXPORT int belle_stun_uri_get_port(const belle_stun_uri_t *uri);

/**
 * Returns the scheme of the uri.
 */
BELLESIP_EXPORT const char *belle_stun_uri_get_scheme(const belle_stun_uri_t *uri);

/**
 * Returns the transport of the uri.
 */
BELLESIP_EXPORT const char *belle_stun_uri_get_transport(const belle_stun_uri_t *uri);

/**
 * Set the host part of this uri to the newly supplied host parameter.
 */
BELLESIP_EXPORT void belle_stun_uri_set_host(belle_stun_uri_t *uri, const char *host);

/**
 * Set the port part of this uri to the newly supplied port parameter.
 */
BELLESIP_EXPORT void belle_stun_uri_set_port(belle_stun_uri_t *uri, int port);

/**
 * Sets the scheme of this URI .
 */
BELLESIP_EXPORT void belle_stun_uri_set_scheme(belle_stun_uri_t *uri, const char *scheme);

/**
 * Sets the transport of this URI .
 */
BELLESIP_EXPORT void belle_stun_uri_set_transport(belle_stun_uri_t *uri, const char *transport);

/**
 * This method returns the URI as a string.
 */
BELLESIP_EXPORT char *belle_stun_uri_to_string(const belle_stun_uri_t *uri);

BELLESIP_EXPORT belle_sip_error_code belle_stun_uri_marshal(const belle_stun_uri_t *uri,
                                                            char *buff,
                                                            size_t buff_size,
                                                            size_t *offset);

#define BELLE_STUN_URI(obj) BELLE_SIP_CAST(obj, belle_stun_uri_t)

BELLE_SIP_END_DECLS

#endif /* BELLE_STUN_URI_H_ */
