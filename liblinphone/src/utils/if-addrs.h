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

#ifndef linphone_if_addrs_h
#define linphone_if_addrs_h

#include <list>
#include <string>

#include "bctoolbox/port.h"

#include "linphone/utils/general.h"

LINPHONE_BEGIN_NAMESPACE

class LINPHONE_PUBLIC IfAddrs {
public:
	/* An address of a network interface that is up and not a loopback, as reported by getifaddrs(). */
	struct InterfaceAddress {
		std::string name;
		bool pointToPoint = false; /* IFF_POINTOPOINT */
		bool cellular = false;     /* Cellular data link (point-to-point on Apple platforms, but not a VPN). */
		struct sockaddr_storage address = {};

		bool isVpn() const {
			return pointToPoint && !cellular;
		}
	};

	/* An address family whose default route goes through a VPN interface. */
	struct VpnRoute {
		int family = AF_UNSPEC;
		std::string address;       /* Local address of the default route, held by the VPN interface. */
		std::string interfaceName; /* Name of the VPN interface. */
	};

	/* Local addresses that have the default route, per family. Empty when the family has no default route. */
	struct DefaultRouteAddresses {
		std::string ipv4;
		std::string ipv6;
	};

	/* One consistent view of the network, taken once per ICE candidate gathering. */
	struct NetworkSnapshot {
		std::list<InterfaceAddress> interfaces;
		std::list<std::string> localAddresses; /* Same content as fetchLocalAddresses(). */
		std::list<VpnRoute> vpnRoutes;         /* Always empty on non-Apple platforms. */
	};

	static std::list<std::string> fetchLocalAddresses();

	/* Returns a snapshot of the network. VPN routes are only searched on Apple platforms. */
	static NetworkSnapshot takeSnapshot();
	/* Makes takeSnapshot() return the given snapshot instead of querying the system (nullptr to reset). Tests only. */
	static void setSnapshotForTesting(const NetworkSnapshot *snapshot);

	/* Address family (AF_INET, AF_INET6) of a numeric IP address, AF_UNSPEC if it cannot be parsed. */
	static int getAddressFamily(const std::string &ip);
	/* Parses a numeric IP address. Returns false if it cannot be parsed. */
	static bool parseAddress(const std::string &ip, struct sockaddr_storage &result);
	/* Returns true if both designate the same IP address. Ports are ignored, IPv4-mapped IPv6 matches IPv4. */
	static bool isSameAddress(const struct sockaddr *a, const struct sockaddr *b);
	static bool isSameAddress(const std::string &a, const std::string &b);
	/* Returns the interface address equal to ip, nullptr if none. */
	static const InterfaceAddress *findInterface(const std::list<InterfaceAddress> &interfaces, const std::string &ip);

	/*
	 * Returns the families whose default route goes through a VPN interface. The default route is looked up with two
	 * probes in disjoint halves of the address space; both must resolve to an address of the same VPN interface, so
	 * that a split tunnel that happens to contain one probe is not mistaken for a full tunnel. Pure function.
	 */
	static std::list<VpnRoute> findVpnRoutes(const std::list<InterfaceAddress> &interfaces,
	                                         const DefaultRouteAddresses &firstProbe,
	                                         const DefaultRouteAddresses &secondProbe);

	/*
	 * For each family of vpnRoutes whose VPN address is in addresses, removes every other address of that family.
	 * Returns the removed addresses. Pure function.
	 */
	static std::list<std::string> keepOnlyVpnAddresses(std::list<std::string> &addresses,
	                                                   const std::list<VpnRoute> &vpnRoutes);

	/* Pure function deriving the getifaddrs() part of fetchLocalAddresses() from interface addresses. */
	static std::list<std::string> getLocalAddresses(const std::list<InterfaceAddress> &interfaces);

	/* Enumerates the interface addresses with getifaddrs(). Empty list where getifaddrs() is not available. */
	static std::list<InterfaceAddress> fetchInterfaceAddresses();

private:
	static std::list<std::string> fetchWithGetIfAddrs();
	static std::list<std::string> fetchWithGetAdaptersAddresses();
	static DefaultRouteAddresses fetchDefaultRouteAddresses(const char *ipv4Destination, const char *ipv6Destination);
	static void putDefaultRouteAddressesFirst(std::list<std::string> &addresses,
	                                          const DefaultRouteAddresses &defaultRoutes);
};

LINPHONE_END_NAMESPACE

#endif
