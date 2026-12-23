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

#include "c-wrapper/internal/c-tools.h"
#include "private.h"
#include "tester_utils.h"

#ifdef HAVE_GETIFADDRS
#include <ifaddrs.h>
#include <net/if.h>
#include <sys/types.h>
#ifdef __APPLE__
#include <net/if_types.h>
#include <net/if_var.h>
#endif
#endif
#if defined(_WIN32) || defined(_WIN32_WCE)
#include <iphlpapi.h>
#include <iptypes.h>
#include <winsock2.h>
#endif

#include "if-addrs.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <set>

using namespace std;

LINPHONE_BEGIN_NAMESPACE

#ifdef HAVE_GETIFADDRS
list<string> IfAddrs::fetchWithGetIfAddrs() {
	lInfo() << "Fetching current local IP addresses using getifaddrs().";
	return getLocalAddresses(fetchInterfaceAddresses());
}
#else
#if defined(_WIN32) || defined(_WIN32_WCE)
class AddressData {
public:
	AddressData() {
	}
	AddressData(const std::string &addr,
	            const bool &isIpv6 = false,
	            const bool &isRandom = false,
	            const ULONG &preferredLifetime = 0)
	    : mAddress(addr), mIsIpv6(isIpv6), mIsRandom(isRandom), mPreferredLifetime(preferredLifetime) {
	}
	AddressData(const AddressData &data)
	    : mAddress(data.mAddress), mIsIpv6(data.mIsIpv6), mIsRandom(data.mIsRandom),
	      mPreferredLifetime(data.mPreferredLifetime) {
	}
	std::string mAddress;
	bool mIsIpv6 = false;
	bool mIsRandom = false;
	ULONG mPreferredLifetime = 0;

	static std::list<std::string> toStringList(const std::list<AddressData> &addresses) {
		std::list<std::string> addressesStr;
		for (auto itAddr = addresses.begin(); itAddr != addresses.end(); ++itAddr) {
			if (!itAddr->mIsIpv6) addressesStr.push_back(itAddr->mAddress);
			else {
				// Return only the first IPV6
				if (!itAddr->mIsRandom) { // The first IPV6 is not a random : check if there is a second and pick it if
					                      // exists : a temporary address have less time life
					auto nextIt = itAddr;
					++nextIt;
					if (nextIt != addresses.end()) addressesStr.push_back(nextIt->mAddress);
					else // there is no other addresses
						addressesStr.push_back(itAddr->mAddress);
				} else addressesStr.push_back(itAddr->mAddress);
				return addressesStr;
			}
		}
		return addressesStr;
	}
};

static void getAddress(IP_ADAPTER_UNICAST_ADDRESS *unicastAddress, std::list<AddressData> *pList) {
	SOCKET_ADDRESS *pAddr = &unicastAddress->Address;
	char szAddr[INET6_ADDRSTRLEN];
	DWORD dwSize = INET6_ADDRSTRLEN;

	if (pAddr->lpSockaddr->sa_family == AF_INET) {
		dwSize = INET_ADDRSTRLEN;
		memset(szAddr, 0, INET_ADDRSTRLEN);
		if (WSAAddressToStringA(pAddr->lpSockaddr, pAddr->iSockaddrLength, nullptr, szAddr, &dwSize) == SOCKET_ERROR) {
			lInfo() << "ICE on fetchLocalAddresses cannot read IPV4 : " << WSAGetLastError();
			return;
		}
		if (string(szAddr) != string("127.0.0.1")) {
			pList->push_back(AddressData(szAddr));
		}
	} else if (pAddr->lpSockaddr->sa_family == AF_INET6 &&
	           !IN6_IS_ADDR_LINKLOCAL(&((struct sockaddr_in6 *)pAddr->lpSockaddr)->sin6_addr) &&
	           !IN6_IS_ADDR_LOOPBACK(&((struct sockaddr_in6 *)pAddr->lpSockaddr)->sin6_addr)) {
		memset(szAddr, 0, INET6_ADDRSTRLEN);
		if (WSAAddressToStringA(pAddr->lpSockaddr, pAddr->iSockaddrLength, nullptr, szAddr, &dwSize) == SOCKET_ERROR) {
			lInfo() << "ICE on fetchLocalAddresses cannot read IPV6 : " << WSAGetLastError();
			return;
		}
		pList->push_back(AddressData(szAddr, true, unicastAddress->SuffixOrigin == IpSuffixOriginRandom,
		                             unicastAddress->PreferredLifetime));
	}
}

list<string> IfAddrs::fetchWithGetAdaptersAddresses() {
	list<string> ret;
	ULONG flags = GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_SKIP_FRIENDLY_NAME | GAA_FLAG_SKIP_MULTICAST |
	              GAA_FLAG_SKIP_ANYCAST; // Remove anycast and multicast from the search
	DWORD dwSize = 0;
	DWORD dwRetVal = 0;
	LPVOID lpMsgBuf = nullptr;
	ULONG outBufLen = INET6_ADDRSTRLEN * 64;
	PIP_ADAPTER_ADDRESSES pAddresses = (IP_ADAPTER_ADDRESSES *)bctbx_malloc(outBufLen);
	ULONG Iterations = 0;
	PIP_ADAPTER_ADDRESSES pCurrAdapters = nullptr;
	PIP_ADAPTER_UNICAST_ADDRESS pUnicast = nullptr;
	// PIP_ADAPTER_ANYCAST_ADDRESS pAnycast = nullptr;	// Commented just in case we need it
	// PIP_ADAPTER_MULTICAST_ADDRESS pMulticast = nullptr;

	dwRetVal = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, pAddresses, &outBufLen);
	if (dwRetVal == ERROR_BUFFER_OVERFLOW) { // There is not enough space in address buffer. We need to get bigger and
		                                     // the size is given by outBufLen
		bctbx_free(pAddresses);
		pAddresses = (IP_ADAPTER_ADDRESSES *)bctbx_malloc(outBufLen);
		dwRetVal = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, pAddresses, &outBufLen);
	}
	if (dwRetVal == NO_ERROR) {
		pCurrAdapters = pAddresses;
		while (pCurrAdapters) {
			if (pCurrAdapters->OperStatus == IfOperStatusUp) {
				std::list<AddressData> addresses;
				for (pUnicast = pCurrAdapters->FirstUnicastAddress; pUnicast != nullptr; pUnicast = pUnicast->Next) {
					getAddress(pUnicast, &addresses);
				}
				// Sort list : IPV4 first, then IPV6, Random, PreferredLifeTime
				addresses.sort([](const AddressData &a, const AddressData &b) {
					return !a.mIsIpv6 || (b.mIsIpv6 && ((a.mIsRandom && !b.mIsRandom) ||
					                                    ((a.mIsRandom || !a.mIsRandom && !b.mIsRandom) &&
					                                     (a.mPreferredLifetime > b.mPreferredLifetime))));
				});
				ret.splice(ret.end(), AddressData::toStringList(addresses));
			}
			pCurrAdapters = pCurrAdapters->Next;
		}
	}
	bctbx_free(pAddresses);
	return ret;
}
#endif
#endif

list<IfAddrs::InterfaceAddress> IfAddrs::fetchInterfaceAddresses() {
	list<InterfaceAddress> ret;
#ifdef HAVE_GETIFADDRS
	struct ifaddrs *ifap = nullptr;

	if (getifaddrs(&ifap) != 0) {
		lError() << "getifaddrs(): " << strerror(errno);
		return ret;
	}
#ifdef __APPLE__
	/* Cellular data interfaces (pdp_ip) are point-to-point on Apple platforms: tell them from VPNs. */
	set<string> cellularInterfaces;
	for (struct ifaddrs *ifaddr = ifap; ifaddr != nullptr; ifaddr = ifaddr->ifa_next) {
		if (!ifaddr->ifa_addr || ifaddr->ifa_addr->sa_family != AF_LINK || !ifaddr->ifa_data) continue;
		if (static_cast<const struct if_data *>(ifaddr->ifa_data)->ifi_type == IFT_CELLULAR)
			cellularInterfaces.insert(ifaddr->ifa_name);
	}
#endif
	for (struct ifaddrs *ifaddr = ifap; ifaddr != nullptr; ifaddr = ifaddr->ifa_next) {
		if (ifaddr->ifa_flags & IFF_LOOPBACK) continue;
		if (!(ifaddr->ifa_flags & IFF_UP)) continue;
		const struct sockaddr *saddr = ifaddr->ifa_addr;
		if (!saddr) {
			lError() << "NULL sockaddr returned by getifaddrs().";
			continue;
		}
		if (saddr->sa_family != AF_INET && saddr->sa_family != AF_INET6) continue;
		InterfaceAddress ifAddr;
		ifAddr.name = ifaddr->ifa_name;
		ifAddr.pointToPoint = (ifaddr->ifa_flags & IFF_POINTOPOINT) != 0;
#ifdef __APPLE__
		ifAddr.cellular = cellularInterfaces.count(ifAddr.name) != 0 || ifAddr.name.rfind("pdp_ip", 0) == 0;
#endif
		memcpy(&ifAddr.address, saddr,
		       saddr->sa_family == AF_INET6 ? sizeof(struct sockaddr_in6) : sizeof(struct sockaddr_in));
		ret.push_back(ifAddr);
	}
	freeifaddrs(ifap);
#endif
	return ret;
}

list<string> IfAddrs::getLocalAddresses(const list<InterfaceAddress> &interfaces) {
	list<string> ret;
	set<string> ipv6Interfaces;

	for (const auto &ifAddr : interfaces) {
		char addr[INET6_ADDRSTRLEN] = {0};
		switch (ifAddr.address.ss_family) {
			case AF_INET:
				if (inet_ntop(AF_INET, &((const struct sockaddr_in *)&ifAddr.address)->sin_addr, addr, sizeof(addr)) !=
				    nullptr) {
					ret.push_back(addr);
				} else {
					lError() << "inet_ntop() failed with AF_INET: " << strerror(errno);
				}
				break;
			case AF_INET6:
				if (IN6_IS_ADDR_LINKLOCAL(&((const struct sockaddr_in6 *)&ifAddr.address)->sin6_addr)) {
					// Skip link local addresses for now, they are painful to manage with ICE.
					continue;
				}
				if (inet_ntop(AF_INET6, &((const struct sockaddr_in6 *)&ifAddr.address)->sin6_addr, addr,
				              sizeof(addr)) != nullptr) {
					/* Limit to one ipv6 address per interface, to filter out temporaries.
					 * I would have prefer to find a way with getifaddrs() to know
					 * whether an ipv6 address is a temporary or not, but unfortunately this doesn't seem
					 * possible.
					 */
					if (ipv6Interfaces.find(ifAddr.name) == ipv6Interfaces.end()) {
						ret.push_back(addr);
						ipv6Interfaces.insert(ifAddr.name);
					}
				} else {
					lError() << "inet_ntop() failed with AF_INET6: " << strerror(errno);
				}
				break;
			default:
				// ignored.
				break;
		}
	}
	return ret;
}

IfAddrs::DefaultRouteAddresses IfAddrs::fetchDefaultRouteAddresses(const char *ipv4Destination,
                                                                   const char *ipv6Destination) {
	DefaultRouteAddresses ret;
	char localAddr[LINPHONE_IPADDR_SIZE];

	if (linphone_core_get_local_ip_for(AF_INET6, ipv6Destination, localAddr) == 0) ret.ipv6 = localAddr;
	if (linphone_core_get_local_ip_for(AF_INET, ipv4Destination, localAddr) == 0) ret.ipv4 = localAddr;
	return ret;
}

void IfAddrs::putDefaultRouteAddressesFirst(list<string> &addresses, const DefaultRouteAddresses &defaultRoutes) {
	if (!defaultRoutes.ipv6.empty()) {
		addresses.remove(defaultRoutes.ipv6);
		addresses.push_front(defaultRoutes.ipv6);
	} else {
		lInfo() << "IceService::fetchLocalAddresses(): Fail to get default IPv6";
	}

	if (!defaultRoutes.ipv4.empty()) {
		addresses.remove(defaultRoutes.ipv4);
		addresses.push_front(defaultRoutes.ipv4);
	} else {
		lInfo() << "IceService::fetchLocalAddresses(): Fail to get default IPv4";
	}
}

list<string> IfAddrs::fetchLocalAddresses() {
	list<string> ret;

#ifdef HAVE_GETIFADDRS
	ret = fetchWithGetIfAddrs();
#else
#if defined(_WIN32) || defined(_WIN32_WCE)
	ret = fetchWithGetAdaptersAddresses();
#endif
#endif
	/*
	 * Finally ensure that addresses provided by linphone_core_get_local_ip(), that uses the
	 * socket/connect/getsockname method to get the local ip address that has the route to public internet,
	 * are also added to the list, which may not be the case if the system has dozens of IPv6 addresses per interface.
	 * In this case it is hard to guess the one that will be used, but the address returned by this raw method
	 * has a good probability to be the good one.
	 * Ensure that the addresses that have the default route are present first in the list, this is important
	 * for the local network permission check (iOS specific).
	 */
	lInfo() << "Fetching local ip addresses using the connect() method.";
	putDefaultRouteAddressesFirst(ret, fetchDefaultRouteAddresses(nullptr, nullptr));
	return ret;
}

// -----------------------------------------------------------------------------
// VPN detection, used on Apple platforms only.
// -----------------------------------------------------------------------------

static std::unique_ptr<IfAddrs::NetworkSnapshot> testSnapshot;

void IfAddrs::setSnapshotForTesting(const NetworkSnapshot *snapshot) {
	testSnapshot.reset(snapshot ? new NetworkSnapshot(*snapshot) : nullptr);
}

IfAddrs::NetworkSnapshot IfAddrs::takeSnapshot() {
	if (testSnapshot) return *testSnapshot;
	NetworkSnapshot snapshot;
#ifdef HAVE_GETIFADDRS
	lInfo() << "Fetching current local IP addresses using getifaddrs().";
	snapshot.interfaces = fetchInterfaceAddresses();
	snapshot.localAddresses = getLocalAddresses(snapshot.interfaces);
	lInfo() << "Fetching local ip addresses using the connect() method.";
	/* The first probe uses the default destinations of linphone_core_get_local_ip_for(), as fetchLocalAddresses(). */
	const auto firstProbe = fetchDefaultRouteAddresses(nullptr, nullptr);
	putDefaultRouteAddressesFirst(snapshot.localAddresses, firstProbe);
#ifdef __APPLE__
	/* Second probe in the other half of the address space (128.0.0.0/1 and 8000::/1). No packet is sent. */
	const auto secondProbe = fetchDefaultRouteAddresses("198.51.100.1", "c000::1");
	snapshot.vpnRoutes = findVpnRoutes(snapshot.interfaces, firstProbe, secondProbe);
#endif
#else
	snapshot.localAddresses = fetchLocalAddresses();
#endif
	return snapshot;
}

int IfAddrs::getAddressFamily(const string &ip) {
	struct sockaddr_storage ss;
	return parseAddress(ip, ss) ? ss.ss_family : AF_UNSPEC;
}

bool IfAddrs::parseAddress(const string &ip, struct sockaddr_storage &result) {
	memset(&result, 0, sizeof(result));
	struct sockaddr_in *sin = reinterpret_cast<struct sockaddr_in *>(&result);
	struct sockaddr_in6 *sin6 = reinterpret_cast<struct sockaddr_in6 *>(&result);
	if (inet_pton(AF_INET, ip.c_str(), &sin->sin_addr) == 1) {
		sin->sin_family = AF_INET;
		return true;
	}
	if (inet_pton(AF_INET6, ip.c_str(), &sin6->sin6_addr) == 1) {
		sin6->sin6_family = AF_INET6;
		return true;
	}
	memset(&result, 0, sizeof(result));
	return false;
}

bool IfAddrs::isSameAddress(const struct sockaddr *a, const struct sockaddr *b) {
	if (!a || !b) return false;
	struct sockaddr_storage sa, sb;
	socklen_t saLen = sizeof(sa), sbLen = sizeof(sb);
	bctbx_sockaddr_remove_v4_mapping(a, (struct sockaddr *)&sa, &saLen);
	bctbx_sockaddr_remove_v4_mapping(b, (struct sockaddr *)&sb, &sbLen);
	if (sa.ss_family != sb.ss_family) return false;
	if (sa.ss_family == AF_INET) {
		return ((struct sockaddr_in *)&sa)->sin_addr.s_addr == ((struct sockaddr_in *)&sb)->sin_addr.s_addr;
	}
	if (sa.ss_family == AF_INET6) {
		return memcmp(&((struct sockaddr_in6 *)&sa)->sin6_addr, &((struct sockaddr_in6 *)&sb)->sin6_addr,
		              sizeof(struct in6_addr)) == 0;
	}
	return false;
}

bool IfAddrs::isSameAddress(const string &a, const string &b) {
	struct sockaddr_storage sa, sb;
	if (!parseAddress(a, sa) || !parseAddress(b, sb)) return false;
	return isSameAddress((struct sockaddr *)&sa, (struct sockaddr *)&sb);
}

const IfAddrs::InterfaceAddress *IfAddrs::findInterface(const list<InterfaceAddress> &interfaces, const string &ip) {
	struct sockaddr_storage ss;
	if (!parseAddress(ip, ss)) return nullptr;
	for (const auto &ifAddr : interfaces) {
		if (isSameAddress((const struct sockaddr *)&ss, (const struct sockaddr *)&ifAddr.address)) return &ifAddr;
	}
	return nullptr;
}

list<IfAddrs::VpnRoute> IfAddrs::findVpnRoutes(const list<InterfaceAddress> &interfaces,
                                               const DefaultRouteAddresses &firstProbe,
                                               const DefaultRouteAddresses &secondProbe) {
	list<VpnRoute> ret;
	const struct {
		int family;
		const string &first;
		const string &second;
	} probes[] = {{AF_INET, firstProbe.ipv4, secondProbe.ipv4}, {AF_INET6, firstProbe.ipv6, secondProbe.ipv6}};

	for (const auto &probe : probes) {
		if (getAddressFamily(probe.first) != probe.family || getAddressFamily(probe.second) != probe.family) continue;
		const InterfaceAddress *first = findInterface(interfaces, probe.first);
		const InterfaceAddress *second = findInterface(interfaces, probe.second);
		if (!first || !second || !first->isVpn() || first->name != second->name) continue;
		VpnRoute route;
		route.family = probe.family;
		route.address = probe.first;
		route.interfaceName = first->name;
		ret.push_back(route);
	}
	return ret;
}

list<string> IfAddrs::keepOnlyVpnAddresses(list<string> &addresses, const list<VpnRoute> &vpnRoutes) {
	list<string> removed;
	for (const auto &route : vpnRoutes) {
		const bool vpnAddressPresent = std::any_of(addresses.cbegin(), addresses.cend(), [&route](const string &addr) {
			return isSameAddress(addr, route.address);
		});
		/* Never leave a family without any address, e.g. if the network changed while the snapshot was taken. */
		if (!vpnAddressPresent) continue;
		addresses.remove_if([&route, &removed](const string &addr) {
			if (getAddressFamily(addr) != route.family || isSameAddress(addr, route.address)) return false;
			removed.push_back(addr);
			return true;
		});
	}
	return removed;
}

LINPHONE_END_NAMESPACE

bctbx_list_t *linphone_fetch_local_addresses(void) {
	return LinphonePrivate::Wrapper::getCListFromCppList(LinphonePrivate::IfAddrs::fetchLocalAddresses());
}
