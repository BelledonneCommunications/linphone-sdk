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

#include <set>

#ifndef _WIN32
#ifdef HAVE_XERCESC
#include <xercesc/util/PlatformUtils.hpp>
#include <xercesc/util/XMLNetAccessor.hpp>
#endif // HAVE_XERCESC
#endif // _WIN32

#include "bctoolbox/utils.hh"

#include "address/address.h"
#include "belle_sip_tester_utils.h"
#include "conference/conference-id.h"
#include "liblinphone_tester.h"
#include "linphone/utils/utils.h"
#include "nat/ice-service.h"
#include "tester_utils.h"
#include "utils/if-addrs.h"
#include "utils/payload-type-handler.h"
#ifndef _WIN32
#ifdef HAVE_XERCESC
#include "xml/resource-lists.h"
#endif // HAVE_XERCESC
#endif // _WIN32

// =============================================================================

using namespace std;

using namespace LinphonePrivate;
using namespace LinphonePrivate::Utils;

static void split() {
	string emptyString;
	vector<string> result = bctoolbox::Utils::split(emptyString, ",");
	BC_ASSERT_EQUAL((int)result.size(), 1, int, "%d");
	BC_ASSERT_STRING_EQUAL(result.at(0).c_str(), "");
	string contentDisposition("positive-delivery, negative-delivery, display");
	result = bctoolbox::Utils::split(contentDisposition, ", ");
	BC_ASSERT_EQUAL((int)result.size(), 3, int, "%d");
	BC_ASSERT_STRING_EQUAL(result.at(0).c_str(), "positive-delivery");
	BC_ASSERT_STRING_EQUAL(result.at(1).c_str(), "negative-delivery");
	BC_ASSERT_STRING_EQUAL(result.at(2).c_str(), "display");
	result = bctoolbox::Utils::split(contentDisposition, ",");
	BC_ASSERT_EQUAL((int)result.size(), 3, int, "%d");
	BC_ASSERT_STRING_EQUAL(result.at(0).c_str(), "positive-delivery");
	BC_ASSERT_STRING_EQUAL(result.at(1).c_str(), " negative-delivery");
	BC_ASSERT_STRING_EQUAL(result.at(2).c_str(), " display");
	result = bctoolbox::Utils::split(contentDisposition, ',');
	BC_ASSERT_EQUAL((int)result.size(), 3, int, "%d");
	BC_ASSERT_STRING_EQUAL(result.at(0).c_str(), "positive-delivery");
	BC_ASSERT_STRING_EQUAL(result.at(1).c_str(), " negative-delivery");
	BC_ASSERT_STRING_EQUAL(result.at(2).c_str(), " display");
	result = bctoolbox::Utils::split(contentDisposition, "|");
	BC_ASSERT_EQUAL((int)result.size(), 1, int, "%d");
	BC_ASSERT_STRING_EQUAL(result.at(0).c_str(), contentDisposition.c_str());
}

static void trim() {
	string emptyString;
	string result = Utils::trim(emptyString);
	BC_ASSERT_STRING_EQUAL(result.c_str(), "");
	string stringWithLeadingSpace(" hello");
	result = Utils::trim(stringWithLeadingSpace);
	BC_ASSERT_STRING_EQUAL(result.c_str(), "hello");
	string stringWithTailingSpace("hello ");
	result = Utils::trim(stringWithTailingSpace);
	BC_ASSERT_STRING_EQUAL(result.c_str(), "hello");
	string stringWithSpaces("   hello  ");
	result = Utils::trim(stringWithSpaces);
	BC_ASSERT_STRING_EQUAL(result.c_str(), "hello");
	string stringContainingSpaces(" hello world!    ");
	result = Utils::trim(stringContainingSpaces);
	BC_ASSERT_STRING_EQUAL(result.c_str(), "hello world!");
}

static void payload_type_handler(void) {
	LinphoneCoreManager *manager = linphone_core_manager_create("marie_rc");

	OrtpPayloadType *pt0 = nullptr;
	OrtpPayloadType *pt1 = nullptr;
	int number = 96;
	for (const char *type : {"VP8", "AV1", "H264", "H265"}) {
		OrtpPayloadType *pt = linphone_core_find_payload_type(manager->lc, type, 90000, 1);
		if (pt) {
			payload_type_set_number(pt, number);
			if (!pt0) {
				pt0 = payload_type_clone(pt);
			} else if (!pt1) {
				pt1 = payload_type_clone(pt);
			}
			number++;
		}
	}

	if (pt0 && pt1) {
		PayloadTypeHandler pth(L_GET_CPP_PTR_FROM_C_OBJECT(manager->lc));
		payload_type_set_flag(pt0, PAYLOAD_TYPE_FROZEN_NUMBER);
		payload_type_set_number(pt0, payload_type_get_number(pt1));
		const std::list<OrtpPayloadType *> previousList{pt0};
		auto videoCodecs = pth.makeCodecsList(SalVideo, 0, -1, previousList, true);
		std::set<int> payloadNumbers;
		for (const auto &codec : videoCodecs) {
			auto [it, add] = payloadNumbers.insert(payload_type_get_number(codec));
			BC_ASSERT_TRUE(add);
		}
		payload_type_destroy(pt0);
		payload_type_destroy(pt1);
		for (const auto &codec : videoCodecs) {
			payload_type_destroy(codec);
		}
	} else {
		ms_error("Core has less than two video payloads availables.");
		BC_PASS("Core has less than two video payloads availables.");
	}
	linphone_core_manager_destroy(manager);
}

static void version_comparisons(void) {
	BC_ASSERT_TRUE(Version(1, 0) == Version(1, 0));
	BC_ASSERT_TRUE(Version(2, 0) > Version(1, 0));
	BC_ASSERT_TRUE(Version(1, 1) > Version(1, 0));
	BC_ASSERT_TRUE(Version(1, 1) >= Version(1, 1));
	BC_ASSERT_TRUE(Version("1.2") == Version(1, 2));
	BC_ASSERT_TRUE(Version("1.2.4") == Version(1, 2, 4));
	BC_ASSERT_TRUE(Version(1, 1) < Version(1, 4));
	BC_ASSERT_TRUE(Version("1.0.0-alpha") < Version("1.0.0-alpha.1"));
	BC_ASSERT_TRUE(Version("1.0.0-alpha.12") < Version("1.0.0-alpha.13"));
	BC_ASSERT_TRUE(Version("1.0.0-alpha.17+aaaaaaa") < Version("1.0.0-alpha.17+baaaaaa"));
	BC_ASSERT_TRUE(Version("1.0.0-alpha.34") < Version("1.0.0-beta"));
	BC_ASSERT_TRUE(Version("1.0.0-beta.26") < Version("1.0.0"));
	BC_ASSERT_TRUE(Version("1.0.0") < Version("1.0.1-pre.1"));
}

static void timestamp_pruning(void) {
	// UTC
	// No fractional part
	std::string utcTimestamp = "2024-10-23T14:02:13,000000Z";
	long long expectedUtcTimestamp = 1729692133;
	auto convertedUtcTimestamp = Utils::iso8601ToTime(utcTimestamp);
	BC_ASSERT_EQUAL((long long)convertedUtcTimestamp, expectedUtcTimestamp, long long, "%lld");
	auto backConvertedUtcTimestamp = Utils::timeToIso8601(convertedUtcTimestamp);
	std::string utcTimestampBackConvertion =
#ifdef __APPLE__
	    "2024-10-23T14:02:13Z";
#else
	    "2024-10-23T14:02:13+0000";
#endif // __APPLE__
	BC_ASSERT_STRING_EQUAL(backConvertedUtcTimestamp.c_str(), utcTimestampBackConvertion.c_str());

	// With fractional part
	std::string utcCommaTimestamp = "2024-10-23T14:02:13,000000Z";
	auto convertedUtcCommaTimestamp = Utils::iso8601ToTime(utcCommaTimestamp);
	BC_ASSERT_EQUAL((long long)convertedUtcCommaTimestamp, expectedUtcTimestamp, long long, "%lld");
	auto backConvertedFractionalUtcTimestamp = Utils::timeToIso8601(convertedUtcCommaTimestamp);
	BC_ASSERT_STRING_EQUAL(backConvertedFractionalUtcTimestamp.c_str(), utcTimestampBackConvertion.c_str());

	std::string utcDotTimestamp = "2024-10-23T14:02:13.000000Z";
	auto convertedUtcDotTimestamp = Utils::iso8601ToTime(utcDotTimestamp);
	BC_ASSERT_EQUAL((long long)convertedUtcDotTimestamp, expectedUtcTimestamp, long long, "%lld");

	// Positive offset
	std::string offsetPlusCommaTimestamp = "2024-10-23T14:02:13,000000+0100";
	long long expectedOffsetPlusTimestamp = 1729688533;
	auto convertedOffsetPlusCommaTimestamp = Utils::iso8601ToTime(offsetPlusCommaTimestamp);
	BC_ASSERT_EQUAL((long long)convertedOffsetPlusCommaTimestamp, expectedOffsetPlusTimestamp, long long, "%lld");
	auto backConvertedOffsetPlusTimestamp = Utils::timeToIso8601(convertedOffsetPlusCommaTimestamp);
	std::string offsetPlusTimestampBackConvertion =
#ifdef __APPLE__
	    "2024-10-23T13:02:13Z";
#else
	    "2024-10-23T13:02:13+0000";
#endif // __APPLE__
	BC_ASSERT_STRING_EQUAL(backConvertedOffsetPlusTimestamp.c_str(), offsetPlusTimestampBackConvertion.c_str());

	std::string offsetPlusDotTimestamp = "2024-10-23T14:02:13.000000+01";
	auto convertedOffsetPlusDotTimestamp = Utils::iso8601ToTime(offsetPlusDotTimestamp);
	BC_ASSERT_EQUAL((long long)convertedOffsetPlusDotTimestamp, expectedOffsetPlusTimestamp, long long, "%lld");

	// Negative offset
	std::string offsetMinusCommaTimestamp = "2024-10-23T14:02:13,000000-0100";
	long long expectedOffsetMinusTimestamp = 1729695733;
	auto convertedOffsetMinusCommaTimestamp = Utils::iso8601ToTime(offsetMinusCommaTimestamp);
	BC_ASSERT_EQUAL((long long)convertedOffsetMinusCommaTimestamp, expectedOffsetMinusTimestamp, long long, "%lld");
	auto backConvertedOffsetMinusTimestamp = Utils::timeToIso8601(convertedOffsetMinusCommaTimestamp);
	std::string offsetMinusTimestampBackConvertion =
#ifdef __APPLE__
	    "2024-10-23T15:02:13Z";
#else
	    "2024-10-23T15:02:13+0000";
#endif // __APPLE__
	BC_ASSERT_STRING_EQUAL(backConvertedOffsetMinusTimestamp.c_str(), offsetMinusTimestampBackConvertion.c_str());

	std::string offsetMinusDotTimestamp = "2024-10-23T14:02:13.000000-01";
	auto convertedOffsetMinusDotTimestamp = Utils::iso8601ToTime(offsetMinusDotTimestamp);
	BC_ASSERT_EQUAL((long long)convertedOffsetMinusDotTimestamp, expectedOffsetMinusTimestamp, long long, "%lld");
}

static void address_comparisons() {
	Address a1("sip:toto@sip.example.org;a=dada;b=dede;c=didi;d=dodo");
	BC_ASSERT_TRUE(a1.isValid());
	Address a2("sip:toto@sip.example.org;b=dede;a=dada;d=dodo;c=didi");
	BC_ASSERT_TRUE(a2.isValid());
	Address a3("sip:toto@sip.example.org;d=dodo;c=didi;b=dede");
	BC_ASSERT_TRUE(a3.isValid());
	Address a4("sip:hihi@sip.example.org;d=dodo;c=didi;b=dede");
	BC_ASSERT_TRUE(a4.isValid());
	BC_ASSERT_TRUE(a3 == a2);
	BC_ASSERT_TRUE(a1 == a2);
	BC_ASSERT_FALSE(a1 == a4);
	BC_ASSERT_TRUE(a1.toStringUriOnlyOrdered() == a2.toStringUriOnlyOrdered());
	BC_ASSERT_FALSE(a1.toStringUriOnlyOrdered() == a3.toStringUriOnlyOrdered());
	BC_ASSERT_FALSE(a3.toStringUriOnlyOrdered() == a4.toStringUriOnlyOrdered());
	BC_ASSERT_TRUE(a3.weakEqual(a2));
	BC_ASSERT_TRUE(a3.weakEqual(a1));
	BC_ASSERT_FALSE(a3.weakEqual(a4));
}

static void address_serialization() {
	Address a("sip:toto@sip.example.org;b=dede;a=dada;d=dodo;c=didi");
	Address b("<sip:toto@sip.example.org;b=dede;a=dada;d=dodo;c=didi>");
	Address c("<sip:toto@sip.example.org;b=dede;a=dada;d=dodo;c=didi>;f=dudu;e=caca");
	Address d("sip:09 264 47 47@sip.example.org");

	string result = a.toStringUriOnlyOrdered();
	BC_ASSERT_STRING_EQUAL(result.c_str(), "sip:toto@sip.example.org;a=dada;b=dede;c=didi;d=dodo");
	result = b.toStringUriOnlyOrdered();
	BC_ASSERT_STRING_EQUAL(result.c_str(), "sip:toto@sip.example.org;a=dada;b=dede;c=didi;d=dodo");
	result = c.toStringUriOnlyOrdered();
	BC_ASSERT_STRING_EQUAL(result.c_str(), "sip:toto@sip.example.org;a=dada;b=dede;c=didi;d=dodo");
	result = d.toStringUriOnlyOrdered();
	BC_ASSERT_STRING_EQUAL(result.c_str(), ":");
}

static void conferenceId_comparisons() {
	std::shared_ptr<Address> a1 = Address::create("sip:toto@sip.example.org;a=dada;b=dede;c=didi;d=dodo");
	std::shared_ptr<Address> a2 = Address::create("sip:toto@sip.example.org;b=dede;a=dada;d=dodo;c=didi");
	std::shared_ptr<Address> a3 = Address::create("sip:toto@sip.example.org;d=dodo;c=didi;b=dede");
	std::shared_ptr<Address> a4 = Address::create("sip:hihi@sip.example.org;d=dodo;c=didi;b=dede");

	std::shared_ptr<Address> b1 = Address::create("sip:popo@sip.example.org;a=dada;b=dede;c=didi;d=dodo");
	std::shared_ptr<Address> b2 = Address::create("sip:popo@sip.example.org;b=dede;a=dada;d=dodo;c=didi");
	std::shared_ptr<Address> b3 = Address::create("sip:popo@sip.example.org;d=dodo;c=didi;b=dede");
	std::shared_ptr<Address> b4 = Address::create("sip:popo@sip.example.org;d=tutu;c=didi;b=dede");

	ConferenceIdParams conferenceIdParams;
	conferenceIdParams.enableExtractUri(false);
	conferenceIdParams.setKeepGruu(false);
	ConferenceId c1(a1, b1, conferenceIdParams);
	ConferenceId c2(a2, b2, conferenceIdParams);
	ConferenceId c3(a1, b3, conferenceIdParams);
	ConferenceId c4(a3, b2, conferenceIdParams);
	ConferenceId c5(a3, b3, conferenceIdParams);
	ConferenceId c6(a4, b3, conferenceIdParams);
	ConferenceId c7(a3, b4, conferenceIdParams);
	BC_ASSERT_TRUE(c1 == c2);
	BC_ASSERT_TRUE(c3 == c2);
	BC_ASSERT_TRUE(c1 == c4);
	BC_ASSERT_TRUE(c1 == c5);
	BC_ASSERT_FALSE(c6 == c5);
	BC_ASSERT_FALSE(c7 == c5);
}

#ifndef _WIN32
#ifdef HAVE_XERCESC
static const char *empty_resource_list = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\" ?>\n\
				    <p1:resource-lists xmlns:p1=\"urn:ietf:params:xml:ns:resource-lists\">\n\
<p1:list>\n\
  <p1:entry uri=\"\"/>\n\
</p1:list>\n\
</p1:resource-lists>";

static const char *resource_list = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\" ?>\n\
				    <p1:resource-lists xmlns:p1=\"urn:ietf:params:xml:ns:resource-lists\">\n\
<p1:list>\n\
  <p1:entry uri=\"sip:laure@sip.example.org\"/>\n\
  <p1:entry uri=\"sip:michelle@sip.example.org\"/>\n\
  <p1:entry uri=\"sip:pauline@sip.example.org\"/>\n\
</p1:list>\n\
</p1:resource-lists>";

static void parse_resource_list(void) {
	ContentType contentType = LinphonePrivate::ContentType::ResourceLists;

	xercesc::XMLPlatformUtils::Initialize();

	Content content1;
	content1.setBodyFromLocale(empty_resource_list);
	content1.setContentType(contentType);
	content1.setContentDisposition(ContentDisposition::RecipientList);
	auto list1 = Utils::parseResourceLists(content1);
	BC_ASSERT_TRUE(list1.empty());

	Content content2;
	content2.setBodyFromLocale(resource_list);
	content2.setContentType(contentType);
	content2.setContentDisposition(ContentDisposition::RecipientList);
	auto list2 = Utils::parseResourceLists(content2);
	BC_ASSERT_FALSE(list2.empty());
	BC_ASSERT_EQUAL(list2.size(), 3, size_t, "%0zu");

	xercesc::XMLPlatformUtils::Terminate();
}

static void parsing_xml_xxe_prevention() {
	bellesip::HttpServer httpServer;

	xercesc::XMLPlatformUtils::Initialize();
	if (xercesc::XMLPlatformUtils::fgNetAccessor) {
		delete xercesc::XMLPlatformUtils::fgNetAccessor;
		xercesc::XMLPlatformUtils::fgNetAccessor = 0;
	}

	int nbGet = 0;
	httpServer.Get("/resource-list", [&nbGet](BCTBX_UNUSED(const httplib::Request &req), httplib::Response &res) {
		res.status = 200;
		nbGet++;
	});

	std::string body = std::string("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\
<!DOCTYPE resource-lists [\n\
  <!ENTITY baz SYSTEM \"") +
	                   httpServer.mRootUrl + std::string("/resource-list\">\n\
]>\n\
<resource-lists xmlns=\"urn:ietf:params:xml:ns:resource-lists\">\n\
  <list>\n\
    <display-name>&baz;</display-name>\n\
    <entry uri=\"sip:foo@foodomain.org\"/>\n\
  </list>\n\
</resource-lists>");

	istringstream data(body);
	try {
		Xsd::ResourceLists::parseResourceLists(data, Xsd::XmlSchema::Flags::dont_validate);
	} catch (...) {
	}

	int counter = 0;
	do {
		counter++;
		ms_usleep(100000);
	} while ((counter < 30) && (nbGet == 0));

	BC_ASSERT_EQUAL(nbGet, 0, int, "%i");

	xercesc::XMLPlatformUtils::Terminate();
}

static void parsing_xml_blind_xxe_prevention() {
	bellesip::HttpServer httpServer;

	xercesc::XMLPlatformUtils::Initialize();
	if (xercesc::XMLPlatformUtils::fgNetAccessor) {
		delete xercesc::XMLPlatformUtils::fgNetAccessor;
		xercesc::XMLPlatformUtils::fgNetAccessor = 0;
	}

	int nbGet = 0;
	httpServer.Get("/resource-list", [&nbGet](BCTBX_UNUSED(const httplib::Request &req), httplib::Response &res) {
		res.status = 200;
		nbGet++;
	});

	std::string body = std::string("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n\
<!DOCTYPE resource-lists [\n\
  <!ENTITY % baz SYSTEM \"") +
	                   httpServer.mRootUrl + std::string("/resource-list\"> %baz;\n\
]>\n\
<resource-lists xmlns=\"urn:ietf:params:xml:ns:resource-lists\">\n\
  <list>\n\
    <display-name>quux</display-name>\n\
    <entry uri=\"sip:foo@foodomain.org\"/>\n\
  </list>\n\
</resource-lists>");

	istringstream data(body);
	try {
		Xsd::ResourceLists::parseResourceLists(data, Xsd::XmlSchema::Flags::dont_validate);
	} catch (...) {
	}

	int counter = 0;
	do {
		counter++;
		ms_usleep(100000);
	} while ((counter < 30) && (nbGet == 0));

	BC_ASSERT_EQUAL(nbGet, 0, int, "%i");

	xercesc::XMLPlatformUtils::Terminate();
}
#endif // HAVE_XERCESC
#endif // _WIN32

static void parse_capabilities(void) {
	auto caps = Utils::parseCapabilityDescriptor("groupchat,lime,ephemeral");
	BC_ASSERT_TRUE(caps.find("groupchat") != caps.end());
	BC_ASSERT_TRUE(caps.find("lime") != caps.end());
	BC_ASSERT_TRUE(caps.find("ephemeral") != caps.end());

	caps = Utils::parseCapabilityDescriptor("groupchat/1.3,lime/1.1,ephemeral");
	BC_ASSERT_TRUE(caps["lime"] == Version(1, 1));
	BC_ASSERT_TRUE(caps["groupchat"] == Version(1, 3));
	BC_ASSERT_TRUE(caps["ephemeral"] == Version(1, 0));
}

static void auth_domain_wildcard_matching() {
	// Exact match
	BC_ASSERT_TRUE(Utils::isDomainMatchingWildcard("linphone.org", "linphone.org"));
	BC_ASSERT_FALSE(Utils::isDomainMatchingWildcard("linphone.org", "sip.linphone.org"));

	// Wildcard matches subdomains
	BC_ASSERT_TRUE(Utils::isDomainMatchingWildcard("*.linphone.org", "sip.linphone.org"));
	BC_ASSERT_TRUE(Utils::isDomainMatchingWildcard("*.linphone.org", "a.b.linphone.org"));

	// Wildcard also matches the base domain (no subdomain)
	BC_ASSERT_TRUE(Utils::isDomainMatchingWildcard("*.linphone.org", "linphone.org"));

	// Case insensitivity
	BC_ASSERT_TRUE(Utils::isDomainMatchingWildcard("*.Linphone.org", "SIP.linphone.ORG"));
	BC_ASSERT_TRUE(Utils::isDomainMatchingWildcard("*.linphone.org", "LINPHONE.ORG"));

	// Malicious Domain must not match
	BC_ASSERT_FALSE(Utils::isDomainMatchingWildcard("*.linphone.org", "notlinphone.org"));

	// Different domain
	BC_ASSERT_FALSE(Utils::isDomainMatchingWildcard("*.linphone.org", "sip.example.org"));
	BC_ASSERT_FALSE(Utils::isDomainMatchingWildcard("linphone.org", "example.org"));

	// Empty string
	BC_ASSERT_FALSE(Utils::isDomainMatchingWildcard("*.linphone.org", ""));
	BC_ASSERT_FALSE(Utils::isDomainMatchingWildcard("", "linphone.org"));
	BC_ASSERT_TRUE(Utils::isDomainMatchingWildcard("", ""));
}

/*
 * VPN detection and ICE host candidate restriction. The decision functions are pure: these tests use simulated
 * interfaces and addresses from documentation ranges, they do not depend on the host network.
 */

static IfAddrs::InterfaceAddress
vpn_test_interface(const char *name, const char *ip, bool pointToPoint, bool cellular) {
	IfAddrs::InterfaceAddress ifAddr;
	ifAddr.name = name;
	ifAddr.pointToPoint = pointToPoint;
	ifAddr.cellular = cellular;
	BC_ASSERT_TRUE(IfAddrs::parseAddress(ip, ifAddr.address));
	return ifAddr;
}

static IfAddrs::InterfaceAddress vpn_test_tunnel(const char *ip) {
	return vpn_test_interface("utun4", ip, true, false);
}

static IfAddrs::InterfaceAddress vpn_test_lan(const char *name, const char *ip) {
	return vpn_test_interface(name, ip, false, false);
}

static IfAddrs::DefaultRouteAddresses vpn_test_routes(const char *ipv4, const char *ipv6) {
	IfAddrs::DefaultRouteAddresses routes;
	routes.ipv4 = ipv4;
	routes.ipv6 = ipv6;
	return routes;
}

static bool vpn_test_list_equals(const list<string> &got, const list<string> &expected) {
	if (got == expected) return true;
	string a, b;
	for (const auto &s : got)
		a += s + " ";
	for (const auto &s : expected)
		b += s + " ";
	ms_error("Got [ %s], expected [ %s]", a.c_str(), b.c_str());
	return false;
}

static void vpn_address_comparison(void) {
	BC_ASSERT_TRUE(IfAddrs::isSameAddress("192.0.2.1", "192.0.2.1"));
	BC_ASSERT_FALSE(IfAddrs::isSameAddress("192.0.2.1", "192.0.2.10"));
	BC_ASSERT_TRUE(IfAddrs::isSameAddress("::ffff:192.0.2.1", "192.0.2.1"));
	BC_ASSERT_TRUE(IfAddrs::isSameAddress("2001:db8::1", "2001:DB8:0:0:0:0:0:1"));
	BC_ASSERT_FALSE(IfAddrs::isSameAddress("2001:db8::1", "2001:db8::2"));
	BC_ASSERT_FALSE(IfAddrs::isSameAddress("192.0.2.1", "2001:db8::1"));
	BC_ASSERT_FALSE(IfAddrs::isSameAddress("not-an-address", "192.0.2.1"));
	BC_ASSERT_FALSE(IfAddrs::isSameAddress("", ""));
	BC_ASSERT_EQUAL(IfAddrs::getAddressFamily("192.0.2.1"), AF_INET, int, "%d");
	BC_ASSERT_EQUAL(IfAddrs::getAddressFamily("::ffff:192.0.2.1"), AF_INET6, int, "%d");
	BC_ASSERT_EQUAL(IfAddrs::getAddressFamily("2001:db8::1"), AF_INET6, int, "%d");
	BC_ASSERT_EQUAL(IfAddrs::getAddressFamily("example.org"), AF_UNSPEC, int, "%d");
}

static void vpn_route_detection(void) {
	const list<IfAddrs::InterfaceAddress> interfaces = {
	    vpn_test_tunnel("203.0.113.40"),
	    vpn_test_tunnel("2001:db8:ffff::2"),
	    vpn_test_lan("en0", "192.0.2.50"),
	    vpn_test_lan("en0", "2001:db8:1::50"),
	};

	/* Full tunnel IPv4, native IPv6: both IPv4 probes on the VPN interface. */
	auto routes = IfAddrs::findVpnRoutes(interfaces, vpn_test_routes("203.0.113.40", "2001:db8:1::50"),
	                                     vpn_test_routes("203.0.113.40", "2001:db8:1::50"));
	BC_ASSERT_EQUAL((int)routes.size(), 1, int, "%d");
	if (routes.size() == 1) {
		BC_ASSERT_EQUAL(routes.front().family, AF_INET, int, "%d");
		BC_ASSERT_STRING_EQUAL(routes.front().address.c_str(), "203.0.113.40");
		BC_ASSERT_STRING_EQUAL(routes.front().interfaceName.c_str(), "utun4");
	}

	/* Full tunnel for both families. */
	routes = IfAddrs::findVpnRoutes(interfaces, vpn_test_routes("203.0.113.40", "2001:db8:ffff::2"),
	                                vpn_test_routes("203.0.113.40", "2001:DB8:FFFF:0::2"));
	BC_ASSERT_EQUAL((int)routes.size(), 2, int, "%d");

	/* Split tunnel containing the first probe only: not a full tunnel. */
	routes = IfAddrs::findVpnRoutes(interfaces, vpn_test_routes("203.0.113.40", ""), vpn_test_routes("192.0.2.50", ""));
	BC_ASSERT_TRUE(routes.empty());

	/* No VPN, no default route, or default route address held by no interface. */
	BC_ASSERT_TRUE(IfAddrs::findVpnRoutes(interfaces, vpn_test_routes("192.0.2.50", "2001:db8:1::50"),
	                                      vpn_test_routes("192.0.2.50", "2001:db8:1::50"))
	                   .empty());
	BC_ASSERT_TRUE(
	    IfAddrs::findVpnRoutes(interfaces, IfAddrs::DefaultRouteAddresses(), IfAddrs::DefaultRouteAddresses()).empty());
	BC_ASSERT_TRUE(
	    IfAddrs::findVpnRoutes(interfaces, vpn_test_routes("198.51.100.7", ""), vpn_test_routes("198.51.100.7", ""))
	        .empty());

	/* The two probes on two different VPN interfaces. */
	const list<IfAddrs::InterfaceAddress> twoTunnels = {vpn_test_tunnel("203.0.113.40"),
	                                                    vpn_test_interface("utun5", "203.0.113.70", true, false)};
	BC_ASSERT_TRUE(
	    IfAddrs::findVpnRoutes(twoTunnels, vpn_test_routes("203.0.113.40", ""), vpn_test_routes("203.0.113.70", ""))
	        .empty());

	/* Cellular data interfaces are point-to-point on iOS (pdp_ip0) but are not VPNs. */
	const list<IfAddrs::InterfaceAddress> cellular = {vpn_test_interface("pdp_ip0", "203.0.113.12", true, true),
	                                                  vpn_test_lan("bridge100", "192.0.2.1")};
	BC_ASSERT_TRUE(
	    IfAddrs::findVpnRoutes(cellular, vpn_test_routes("203.0.113.12", ""), vpn_test_routes("203.0.113.12", ""))
	        .empty());

	/* PPP based VPNs (L2TP, PPTP) are point-to-point and not cellular. */
	const list<IfAddrs::InterfaceAddress> ppp = {vpn_test_interface("ppp0", "203.0.113.40", true, false)};
	BC_ASSERT_EQUAL(
	    (int)IfAddrs::findVpnRoutes(ppp, vpn_test_routes("203.0.113.40", ""), vpn_test_routes("203.0.113.40", ""))
	        .size(),
	    1, int, "%d");
}

static void vpn_host_candidates_restriction(void) {
	IfAddrs::VpnRoute ipv4Route;
	ipv4Route.family = AF_INET;
	ipv4Route.address = "203.0.113.40";
	ipv4Route.interfaceName = "utun4";

	/* Full tunnel IPv4 on a host with virtual bridges, native IPv6 untouched, order preserved. */
	list<string> addresses = {"203.0.113.40", "2001:db8:1::50", "192.0.2.50", "198.51.100.1", "198.51.100.17"};
	auto removed = IfAddrs::keepOnlyVpnAddresses(addresses, {ipv4Route});
	BC_ASSERT_TRUE(vpn_test_list_equals(addresses, {"203.0.113.40", "2001:db8:1::50"}));
	BC_ASSERT_TRUE(vpn_test_list_equals(removed, {"192.0.2.50", "198.51.100.1", "198.51.100.17"}));

	/* No VPN route: unchanged. */
	const list<string> original = {"192.0.2.50", "2001:db8:1::50", "198.51.100.1"};
	addresses = original;
	BC_ASSERT_TRUE(IfAddrs::keepOnlyVpnAddresses(addresses, {}).empty());
	BC_ASSERT_TRUE(vpn_test_list_equals(addresses, original));

	/* The VPN address is not in the list (network changed meanwhile): the family is left untouched. */
	addresses = original;
	BC_ASSERT_TRUE(IfAddrs::keepOnlyVpnAddresses(addresses, {ipv4Route}).empty());
	BC_ASSERT_TRUE(vpn_test_list_equals(addresses, original));

	/* Full tunnel IPv6. */
	IfAddrs::VpnRoute ipv6Route;
	ipv6Route.family = AF_INET6;
	ipv6Route.address = "2001:db8:ffff::2";
	ipv6Route.interfaceName = "utun4";
	addresses = {"192.0.2.50", "2001:DB8:FFFF::2", "2001:db8:1::50"};
	removed = IfAddrs::keepOnlyVpnAddresses(addresses, {ipv6Route});
	BC_ASSERT_TRUE(vpn_test_list_equals(addresses, {"192.0.2.50", "2001:DB8:FFFF::2"}));
	BC_ASSERT_TRUE(vpn_test_list_equals(removed, {"2001:db8:1::50"}));
}

static void vpn_local_network_permission_plan(void) {
	IfAddrs::NetworkSnapshot snapshot;
	snapshot.interfaces = {vpn_test_tunnel("203.0.113.40"), vpn_test_lan("en0", "192.0.2.50"),
	                       vpn_test_lan("en0", "2001:db8:1::50")};
	IfAddrs::VpnRoute ipv4Route;
	ipv4Route.family = AF_INET;
	ipv4Route.address = "203.0.113.40";
	ipv4Route.interfaceName = "utun4";

	/* No VPN: unchanged, first IPv4 then first IPv6 address (an empty one if there is none). */
	auto plan = IceService::planLocalNetworkPermissionCheck({"192.0.2.50", "2001:db8:1::50", "198.51.100.1"}, snapshot);
	BC_ASSERT_FALSE(plan.assumeGranted);
	BC_ASSERT_TRUE(vpn_test_list_equals(plan.addresses, {"192.0.2.50", "2001:db8:1::50"}));
	plan = IceService::planLocalNetworkPermissionCheck({"192.0.2.50"}, snapshot);
	BC_ASSERT_TRUE(vpn_test_list_equals(plan.addresses, {"192.0.2.50", ""}));

	snapshot.vpnRoutes = {ipv4Route};
	/* Full tunnel IPv4: the Wi-Fi address of the same family is checked instead of the VPN address. */
	plan = IceService::planLocalNetworkPermissionCheck({"203.0.113.40", "192.0.2.50"}, snapshot);
	BC_ASSERT_FALSE(plan.assumeGranted);
	BC_ASSERT_TRUE(vpn_test_list_equals(plan.addresses, {"192.0.2.50", ""}));
	/* Full tunnel IPv4, native IPv6. */
	plan = IceService::planLocalNetworkPermissionCheck({"203.0.113.40", "2001:db8:1::50", "192.0.2.50"}, snapshot);
	BC_ASSERT_TRUE(vpn_test_list_equals(plan.addresses, {"192.0.2.50", "2001:db8:1::50"}));
	/* Only the VPN address: nothing can be checked, the permission is assumed granted. */
	plan = IceService::planLocalNetworkPermissionCheck({"203.0.113.40"}, snapshot);
	BC_ASSERT_TRUE(plan.assumeGranted);
	BC_ASSERT_TRUE(plan.addresses.empty());

	/* Cellular addresses (here the 464XLAT one) never get the packet back either: listed first, they are skipped. */
	snapshot.interfaces.push_back(vpn_test_interface("pdp_ip0", "192.0.0.2", true, true));
	snapshot.interfaces.push_back(vpn_test_interface("pdp_ip0", "2001:db8:2::60", true, true));
	plan = IceService::planLocalNetworkPermissionCheck(
	    {"203.0.113.40", "192.0.0.2", "2001:db8:2::60", "192.0.2.50", "2001:db8:1::50"}, snapshot);
	BC_ASSERT_FALSE(plan.assumeGranted);
	BC_ASSERT_TRUE(vpn_test_list_equals(plan.addresses, {"192.0.2.50", "2001:db8:1::50"}));
	/* VPN and cellular only: nothing can be checked, the permission is assumed granted. */
	plan = IceService::planLocalNetworkPermissionCheck({"203.0.113.40", "192.0.0.2", "2001:db8:2::60"}, snapshot);
	BC_ASSERT_TRUE(plan.assumeGranted);
	BC_ASSERT_TRUE(plan.addresses.empty());
	/* No VPN: a cellular address listed first is skipped as well. */
	snapshot.vpnRoutes.clear();
	plan = IceService::planLocalNetworkPermissionCheck({"192.0.0.2", "2001:db8:2::60", "192.0.2.50"}, snapshot);
	BC_ASSERT_FALSE(plan.assumeGranted);
	BC_ASSERT_TRUE(vpn_test_list_equals(plan.addresses, {"192.0.2.50", ""}));
}

static void vpn_snapshot_matches_host(void) {
#ifndef _WIN32
	/* Every address of fetchLocalAddresses() must be found among the interface addresses. */
	const auto interfaces = IfAddrs::fetchInterfaceAddresses();
	const auto addresses = IfAddrs::fetchLocalAddresses();
	for (const auto &addr : addresses) {
		if (!IfAddrs::findInterface(interfaces, addr)) {
			ms_error("Local address %s not found among the interface addresses", addr.c_str());
			BC_FAIL("Local address not found among the interface addresses");
		}
	}
	/* The snapshot gives the same local addresses as fetchLocalAddresses(). */
	BC_ASSERT_TRUE(vpn_test_list_equals(IfAddrs::takeSnapshot().localAddresses, addresses));
#ifndef __APPLE__
	BC_ASSERT_TRUE(IfAddrs::takeSnapshot().vpnRoutes.empty());
#endif
#endif
}

// clang-format off
static test_t utils_tests[] = {
    TEST_NO_TAG("split", split),
    TEST_NO_TAG("trim", trim),
    TEST_NO_TAG("Payload type handler", payload_type_handler),
    TEST_NO_TAG("Timestamp pruning", timestamp_pruning),
    TEST_NO_TAG("Version comparisons", version_comparisons),
    TEST_NO_TAG("Address comparisons", address_comparisons),
    TEST_NO_TAG("Address serialization", address_serialization),
    TEST_NO_TAG("Conference ID comparisons", conferenceId_comparisons),
#ifndef _WIN32
#ifdef HAVE_XERCESC
    TEST_NO_TAG("Parse resource list", parse_resource_list),
    TEST_NO_TAG("parsing XML XXE prevention", parsing_xml_xxe_prevention),
    TEST_NO_TAG("parsing XML blind XXE prevention", parsing_xml_blind_xxe_prevention),
#endif // HAVE_XERCESC
#endif // _WIN32
    TEST_NO_TAG("Parse capabilities", parse_capabilities),
	TEST_NO_TAG("Domain wildcard matching", auth_domain_wildcard_matching),
    TEST_NO_TAG("VPN address comparison", vpn_address_comparison),
    TEST_NO_TAG("VPN route detection", vpn_route_detection),
    TEST_NO_TAG("VPN host candidates restriction", vpn_host_candidates_restriction),
    TEST_NO_TAG("VPN local network permission plan", vpn_local_network_permission_plan),
    TEST_NO_TAG("VPN snapshot matches host", vpn_snapshot_matches_host)
};
// clang-format on

test_suite_t utils_test_suite = {"Utils",
                                 NULL,
                                 NULL,
                                 liblinphone_tester_before_each,
                                 liblinphone_tester_after_each,
                                 sizeof(utils_tests) / sizeof(utils_tests[0]),
                                 utils_tests,
                                 0};
