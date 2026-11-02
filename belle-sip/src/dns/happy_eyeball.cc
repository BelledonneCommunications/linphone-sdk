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

#include "belle_sip_internal.h"

#include <algorithm>
#include <array>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

namespace bellesip {

class Policy {
public:
	Policy(std::string prefix, const int len, const int precedence, const int label)
	    : mPrefix(std::move(prefix)), mLen(len), mPrecedence(precedence), mLabel(label) {
	}
	~Policy() = default;

	std::string mPrefix;
	int mLen = 0;
	int mPrecedence = 0;
	int mLabel = 0;
};

// Default policy table from section 2.1 of RFC6724
static const std::array<Policy, 9> kDefaultPolicyTable = {
    Policy("::1", 128, 50, 0),   Policy("::", 0, 40, 1),      Policy("::ffff:0:0", 96, 35, 4),
    Policy("2002::", 16, 30, 2), Policy("2001::", 32, 5, 5),  Policy("fc00::", 7, 3, 13),
    Policy("::", 96, 1, 3),      Policy("fec0::", 10, 1, 11), Policy("3ffe::", 16, 1, 12),
};

/*
 * Scopes of the addresses, used in the happy eyeball mechanism, and described in section 3.1 of RFC6724.
 */
static constexpr int kLinkLocalScope = 0x2;
static constexpr int kSiteLocalScope = 0x5;
static constexpr int kGlobalScope = 0xe;
static constexpr int kMulticastScopeMask = 0xf;

/*
 * Effective address family of an addrinfo entry.
 * A records resolved with AI_V4MAPPED are stored in AF_INET6 addrinfo entries with a v4-mapped
 * (::ffff:x.x.x.x) address. Such entries must be classified as IPv4, so that they are properly
 * distinguished from native IPv6 entries by the happy eyeball sorting and interleaving algorithms.
 * Returns AF_INET6 for a native IPv6 address, and AF_INET for an IPv4 address, either stored as a
 * native AF_INET sockaddr or as a v4-mapped AF_INET6 sockaddr.
 */
static int getEffectiveFamily(const struct addrinfo *ai) {
	if (ai->ai_family == AF_INET6) {
		const auto *sin6 = reinterpret_cast<const struct sockaddr_in6 *>(ai->ai_addr);
		return IN6_IS_ADDR_V4MAPPED(&sin6->sin6_addr) ? AF_INET : AF_INET6;
	}
	return ai->ai_family;
}

class HappyEyeballEntry {
public:
	HappyEyeballEntry(struct addrinfo *ai,
	                  size_t idx,
	                  bool_t (*getSourceFunc)(const struct addrinfo *ai, struct in6_addr *src));
	~HappyEyeballEntry() = default;

	void getCommonPrefixLen();
	void getSource();

	static bool cmp(const HappyEyeballEntry &a, const HappyEyeballEntry &b);
	static bool_t defaultGetSource(const struct addrinfo *ai, struct in6_addr *src);
	static int getAddrScope(const struct in6_addr *a);
	static bool haveMatchingPrefixes(const struct in6_addr *a, const struct in6_addr *b, int len);
	static void lookupPolicy(const struct in6_addr *a, int *precedence, int *label);
	static bool saToV6(const struct sockaddr *sa, struct in6_addr *out);

	bool_t (*mGetSourceFunc)(const struct addrinfo *ai, struct in6_addr *src) = nullptr;
	struct addrinfo *mAi = nullptr;
	size_t mIdx = 0; // Original position in the addrinfo list, for rule 10
	bool mSourceAddressFound = false;
	struct in6_addr mDst{};
	struct in6_addr mSrc{};
	int mDstScope = 0;
	int mSrcScope = 0;
	int mDstLabel = 0;
	int mSrcLabel = 0;
	int mDstPrecedence = 0;
	int mCommonPrefixLen = 0;
};

HappyEyeballEntry::HappyEyeballEntry(struct addrinfo *ai,
                                     const size_t idx,
                                     bool_t (*getSourceFunc)(const struct addrinfo *ai, struct in6_addr *src))
    : mGetSourceFunc(getSourceFunc), mAi(ai), mIdx(idx) {

	if (!saToV6(mAi->ai_addr, &mDst)) {
		return;
	}
	getSource();
	if (!mSourceAddressFound) {
		return;
	}

	int unused_precedence;
	mDstScope = getAddrScope(&mDst);
	mSrcScope = getAddrScope(&mSrc);
	lookupPolicy(&mDst, &mDstPrecedence, &mDstLabel);
	lookupPolicy(&mSrc, &unused_precedence, &mSrcLabel);
	getCommonPrefixLen();
}

// Get the prefix length in bits that is common between the source and destination in6_addr.
void HappyEyeballEntry::getCommonPrefixLen() {
	mCommonPrefixLen = 0;
	for (int i = 0; i < 16; i++) {
		unsigned char x = mSrc.s6_addr[i] ^ mDst.s6_addr[i];
		if (x == 0) {
			mCommonPrefixLen += 8;
			continue;
		}
		while ((x & 0x80) == 0) {
			mCommonPrefixLen++;
			x <<= 1;
		}
		break;
	}
}

void HappyEyeballEntry::getSource() {
	mSourceAddressFound = (mGetSourceFunc(mAi, &mSrc) == TRUE);
}

// Implementation of the Destination Address Selection from section 6 of RFC6724.
bool HappyEyeballEntry::cmp(const HappyEyeballEntry &a, const HappyEyeballEntry &b) {
	// Rule 1: avoid unusable destinations
	if (a.mSourceAddressFound != b.mSourceAddressFound) {
		return (static_cast<int>(b.mSourceAddressFound) - static_cast<int>(a.mSourceAddressFound)) < 0;
	}
	if (a.mSourceAddressFound) {
		// Rule 2: prefer matching scope
		bool matchingA = (a.mDstScope == a.mSrcScope);
		bool matchingB = (b.mDstScope == b.mSrcScope);
		if (matchingA != matchingB) {
			return (static_cast<int>(matchingB) - static_cast<int>(matchingA)) < 0;
		}

		// Rule 3 (avoid deprecated source) and rule 4 (prefer home address) are not implemented

		// Rule 5: prefer matching label
		matchingA = (a.mDstLabel == a.mSrcLabel);
		matchingB = (b.mDstLabel == b.mSrcLabel);
		if (matchingA != matchingB) {
			return (static_cast<int>(matchingB) - static_cast<int>(matchingA)) < 0;
		}

		// Rule 6: prefer higher precedence
		if (a.mDstPrecedence != b.mDstPrecedence) {
			return (static_cast<int>(b.mDstPrecedence > a.mDstPrecedence) -
			        static_cast<int>(b.mDstPrecedence < a.mDstPrecedence)) < 0;
		}

		// Rule 7 (prefer native transport) is not implemented

		// Rule 8: prefer smaller scope
		if (a.mDstScope != b.mDstScope) {
			return (static_cast<int>(a.mDstScope > b.mDstScope) - static_cast<int>(a.mDstScope < b.mDstScope)) < 0;
		}

		// Rule 9: longest matching prefix (same family only)
		if ((getEffectiveFamily(a.mAi) == getEffectiveFamily(b.mAi)) && (a.mCommonPrefixLen != b.mCommonPrefixLen)) {
			return (static_cast<int>(b.mCommonPrefixLen > a.mCommonPrefixLen) -
			        static_cast<int>(b.mCommonPrefixLen < a.mCommonPrefixLen)) < 0;
		}
	}

	// Rule 10: leave the order unchanged
	return (static_cast<int>(a.mIdx > b.mIdx) - static_cast<int>(a.mIdx < b.mIdx)) < 0;
}

bool_t HappyEyeballEntry::defaultGetSource(const struct addrinfo *ai, struct in6_addr *src) {
	const struct sockaddr *connect_addr = ai->ai_addr;
	auto connect_addrlen = static_cast<socklen_t>(ai->ai_addrlen);
	struct sockaddr_in v4addr{};
	int socket_family = getEffectiveFamily(ai);

	if ((socket_family == AF_INET) && (ai->ai_family == AF_INET6)) {
		// The destination is an IPv4 address stored in an AF_INET6 addrinfo entry as a v4-mapped address. Connect() on
		// an AF_INET6 socket to such an address fails on platforms on which IPV6_V6ONLY is enabled by default, such as
		// Windows, therefore use a native AF_INET socket.
		const auto *sin6 = reinterpret_cast<const struct sockaddr_in6 *>(ai->ai_addr);
		memset(&v4addr, 0, sizeof v4addr);
		v4addr.sin_family = AF_INET;
		v4addr.sin_port = sin6->sin6_port;
		memcpy(&v4addr.sin_addr, &sin6->sin6_addr.s6_addr[12], sizeof v4addr.sin_addr);
		connect_addr = reinterpret_cast<const struct sockaddr *>(&v4addr);
		connect_addrlen = sizeof v4addr;
	}

	const bctbx_socket_t fd = bctbx_socket(socket_family, SOCK_DGRAM, 0);
	if (static_cast<int>(fd) < 0) {
		return FALSE;
	}

	struct sockaddr_storage ss{};
	socklen_t sl = sizeof(ss);
	const bool source_address_found = ((bctbx_connect(fd, connect_addr, connect_addrlen) == 0) &&
	                                   (bctbx_getsockname(fd, reinterpret_cast<struct sockaddr *>(&ss), &sl) == 0) &&
	                                   saToV6(reinterpret_cast<struct sockaddr *>(&ss), src));
	bctbx_socket_close(fd);
	return source_address_found ? TRUE : FALSE;
}

int HappyEyeballEntry::getAddrScope(const struct in6_addr *a) {
	if (IN6_IS_ADDR_V4MAPPED(a)) {
		const unsigned char *v4 = &a->s6_addr[12];
		if ((v4[0] == 127) || ((v4[0] == 169) && (v4[1] == 254))) {
			return kLinkLocalScope;
		}
		return kGlobalScope;
	}
	if (IN6_IS_ADDR_MULTICAST(a)) {
		return a->s6_addr[1] & kMulticastScopeMask;
	}
	if (IN6_IS_ADDR_LINKLOCAL(a) || IN6_IS_ADDR_LOOPBACK(a)) {
		return kLinkLocalScope;
	}
	if (IN6_IS_ADDR_SITELOCAL(a)) {
		return kSiteLocalScope;
	}
	return kGlobalScope;
}

bool HappyEyeballEntry::haveMatchingPrefixes(const struct in6_addr *a, const struct in6_addr *b, int len) {
	const int bytes = len / 8;
	const int bits = len % 8;
	if (memcmp(a, b, bytes) != 0) {
		return false;
	}
	if ((bits != 0) && (((a->s6_addr[bytes] ^ b->s6_addr[bytes]) >> (8 - bits)) != 0)) {
		return false;
	}
	return true;
}

void HappyEyeballEntry::lookupPolicy(const struct in6_addr *a, int *precedence, int *label) {
	int best = -1;
	for (const auto &i : kDefaultPolicyTable) {
		struct in6_addr p{};
		inet_pton(AF_INET6, i.mPrefix.c_str(), &p);
		if ((i.mLen > best) && (haveMatchingPrefixes(a, &p, i.mLen))) {
			best = i.mLen;
			*precedence = i.mPrecedence;
			*label = i.mLabel;
		}
	}
}

// Get an IPv6 address from a sockaddr.
// If the sockaddr contains an IPv6 address, it is just returned.
// If the sockaddr contains an IPv4 address, it is converted to a v4mapped address.
bool HappyEyeballEntry::saToV6(const struct sockaddr *sa, struct in6_addr *out) {
	if (sa->sa_family == AF_INET6) {
		*out = reinterpret_cast<const struct sockaddr_in6 *>(sa)->sin6_addr;
		return true;
	}
	if (sa->sa_family == AF_INET) {
		// Convert to v4mapped
		memset(out, 0, sizeof *out);
		out->s6_addr[10] = out->s6_addr[11] = 0xff;
		memcpy(&out->s6_addr[12], &reinterpret_cast<const struct sockaddr_in *>(sa)->sin_addr, 4);
		return true;
	}
	return false;
}

class HappyEyeballInterleaveQueue {
public:
	HappyEyeballInterleaveQueue() = default;
	~HappyEyeballInterleaveQueue() = default;

	void push(struct addrinfo *ai) {
		ai->ai_next = nullptr;
		*mTail = ai;
		mTail = &ai->ai_next;
	}

	struct addrinfo *pop() {
		struct addrinfo *ai = mHead;
		if (ai != nullptr) {
			mHead = ai->ai_next;
			if (mHead == nullptr) {
				mTail = &mHead;
			}
		}
		return ai;
	}

	static struct addrinfo *interleaveAddresses(struct addrinfo *head);

	struct addrinfo *mHead = nullptr;
	struct addrinfo **mTail = &mHead;
};

struct addrinfo *HappyEyeballInterleaveQueue::interleaveAddresses(struct addrinfo *head) {
	if ((head == nullptr) || (head->ai_next == nullptr)) {
		return head;
	}

	HappyEyeballInterleaveQueue headFamilyQueue;
	HappyEyeballInterleaveQueue otherFamilyQueue;
	HappyEyeballInterleaveQueue outQueue;

	const int firstFamily = getEffectiveFamily(head);
	struct addrinfo *next;
	for (struct addrinfo *ai = head; ai != nullptr; ai = next) {
		next = ai->ai_next; // HappyEyeballInterleaveQueue::push overwrites ai_next
		((getEffectiveFamily(ai) == firstFamily) ? headFamilyQueue : otherFamilyQueue).push(ai);
	}

	// Alternate between the two family queues; when one family runs out the other simply drains.
	while ((headFamilyQueue.mHead != nullptr) || (otherFamilyQueue.mHead != nullptr)) {
		if (headFamilyQueue.mHead != nullptr) {
			outQueue.push(headFamilyQueue.pop());
		}
		if (otherFamilyQueue.mHead != nullptr) {
			outQueue.push(otherFamilyQueue.pop());
		}
	}

	return outQueue.mHead;
}

} // namespace bellesip

using namespace bellesip;

extern "C" {
struct addrinfo *belle_sip_happy_eyeball_sort(struct addrinfo *head,
                                              bool_t (*get_source)(const struct addrinfo *ai, struct in6_addr *src)) {
	size_t nbAis = 0;
	for (const struct addrinfo *ai = head; ai != nullptr; ai = ai->ai_next) {
		nbAis++;
	}
	if (nbAis < 2) {
		return head;
	}

	std::vector<HappyEyeballEntry> entries;
	entries.reserve(nbAis);

	if (get_source == nullptr) {
		get_source = HappyEyeballEntry::defaultGetSource;
	}

	size_t i = 0;
	for (struct addrinfo *ai = head; ai != nullptr; ai = ai->ai_next, i++) {
		entries.emplace_back(ai, i, get_source);
	}

	std::sort(entries.begin(), entries.end(), HappyEyeballEntry::cmp);

	for (i = 0; (i + 1) < nbAis; i++) {
		entries[i].mAi->ai_next = entries[i + 1].mAi;
	}
	entries[nbAis - 1].mAi->ai_next = nullptr;
	head = entries[0].mAi;
	head = HappyEyeballInterleaveQueue::interleaveAddresses(head);
	return head;
}
}