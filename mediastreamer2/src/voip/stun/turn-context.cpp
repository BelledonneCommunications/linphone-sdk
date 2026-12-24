/*
 * Copyright (c) 2010-2026 Belledonne Communications SARL.
 *
 * This file is part of mediastreamer2
 * (see https://gitlab.linphone.org/BC/public/mediastreamer2).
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

#include <algorithm>
#include <array>
#include <chrono>
#include <optional>
#include <stdexcept>

#include "mediastreamer2/turn-context.h"

#include "mediastreamer2/stun-message.h"
#include "mediastreamer2/stun-raw-message.h"
#include "mediastreamer2/turn-client.h"
#include "mediastreamer2/turn-transport.h"

namespace mediastreamer::nat {

void TurnTransportContext::allowPeerAddress(const StunAddress &address) {
	if (isPeerAddressAllowed(address)) {
		return;
	}
	mAllowedPeerAddresses.push_back(address);
	mStatistics.nbSuccessfulCreatePermission++;
}

void TurnTransportContext::checkTurnAllocateTimeout(std::chrono::steady_clock::time_point currentTime) {
	const auto currentClient = getClient(mServerSockAddr);
	if ((currentClient != nullptr) && currentClient->isConnectionFailed()) {
		connectToNextServer();
	}

	// When we get connected to a server, execute the "onConnect" action
	for (const auto &entry : mTurnClients) {
		const auto sockAddr = entry.first;
		const auto &client = entry.second;
		if (client->connected() && (mContext->mOnConnect != nullptr) && !mOnConnectExecuted[sockAddr]) {
			mContext->mOnConnect(mTransport, sockAddr);
			mOnConnectExecuted[sockAddr] = true;
		}
	}

	if (!mTurnConnectAndAllocateStartTime) {
		// No more TURN server to try
		return;
	}

	if ((mContext->mTurnAllocateTimeout.count() != 0) &&
	    (currentTime > (mTurnConnectAndAllocateStartTime.value() + mContext->mTurnAllocateTimeout))) {
		connectToNextServer();
	}
}

void TurnTransportContext::connect() {
	switch (mTransport) {
		case TurnTransport::Udp:
		default:
			mTurnClients[mServerSockAddr] = std::make_shared<TurnUdpClient>(mContext);
			break;
		case TurnTransport::Tcp:
			mTurnClients[mServerSockAddr] = std::make_shared<TurnTcpClient>(mContext, mServerSockAddr);
			break;
		case TurnTransport::Tls:
			mTurnClients[mServerSockAddr] = std::make_shared<TurnTlsClient>(mContext, mServerSockAddr);
			break;
	}
	mTurnClients[mServerSockAddr]->connect();
	mTurnConnectAndAllocateStartTime = std::chrono::steady_clock::now();
}

void TurnTransportContext::disconnectUnusedServer(const SockAddr &serverSockAddr) {
	if (serverSockAddr != mServerSockAddr) {
		mTurnClients.erase(serverSockAddr);
	}
}

std::optional<SockAddr>
TurnTransportContext::findServerSockAddr(const std::function<bool(const SockAddr &serverSockAddr)> &checkFunc) const {
	for (const auto &[sockAddr, _client] : mTurnClients) {
		if (checkFunc(sockAddr)) {
			return sockAddr;
		}
	}
	return std::nullopt;
}

std::optional<std::string> TurnTransportContext::getNonce(const SockAddr &serverSockAddr) const {
	try {
		return mNonces.at(serverSockAddr);
	} catch (std::out_of_range &) {
		return std::nullopt;
	}
}

std::optional<std::string> TurnTransportContext::getRealm(const SockAddr &serverSockAddr) const {
	try {
		return mRealms.at(serverSockAddr);
	} catch (std::out_of_range &) {
		return std::nullopt;
	}
}

void TurnTransportContext::giveUpUnusedConnections() {
	// Check if some connections failed, or are not connected yet, in which cases, remove the corresponding TURN clients
	for (auto it = mTurnClients.begin(); it != mTurnClients.end();) {
		const auto &[sockAddr, client] = *it;
		if (!client->running() || !client->connected()) {
			mTurnClients.erase(it++);
			mStatistics.nbConnectionFailure++;
		} else {
			++it;
		}
	}
}

void TurnTransportContext::setNonce(const SockAddr &serverSockAddr, const std::string &nonce) {
	mNonces[serverSockAddr] = nonce;
}

void TurnTransportContext::setRealm(const SockAddr &serverSockAddr, const std::string &realm) {
	mRealms[serverSockAddr] = realm;
}

void TurnTransportContext::setState(const State state) {
	mState = state;
	BCTBX_SLOGM << "TurnTransportContext::setState: context=" << mContext << ", type=" << mContext->getTypeStr()
	            << ", transport=" << turnTransportAsString(mTransport) << ", state=" << getStateStr();
	if (state == State::AllocationCreated) {
		// Stop iteration over all the possible stun server addresses
		mTurnConnectAndAllocateStartTime = std::nullopt;
		mStatistics.nbSuccessfulAllocate++;
	} else if (state == State::ChannelBound) {
		mStatistics.nbSuccessfulChannelBind++;
	}
}

void TurnTransportContext::connectToNextServer() {
	// Try to connect to the next server
	if (useNextServerSockAddr()) {
		connect();
	} else {
		// Stop trying as there is no server sockaddr left
		mTurnConnectAndAllocateStartTime = std::nullopt;
	}
}

std::shared_ptr<TurnClient> TurnTransportContext::getClient(const SockAddr &serverSockAddr) const {
	try {
		return mTurnClients.at(serverSockAddr);
	} catch (std::out_of_range &) {
		return nullptr;
	}
}

std::string TurnTransportContext::getStateStr() const {
	static const std::array<std::string, 8> stateStrs = {
	    "Idle",         "CreatingAllocation", "AllocationCreated", "CreatingPermissions", "PermissionsCreated",
	    "Deallocating", "BindingChannel",     "ChannelBound",
	};
	return stateStrs[static_cast<size_t>(mState)];
}

bool TurnTransportContext::isPeerAddressAllowed(const StunAddress &address) const {
	return std::any_of(mAllowedPeerAddresses.begin(), mAllowedPeerAddresses.end(),
	                   [address](const auto &stunAddress) { return address == stunAddress; });
}

bool TurnTransportContext::useNextServerSockAddr() {
	if (mServerSockAddrList.empty()) {
		return false;
	}
	mServerSockAddr = mServerSockAddrList.front();
	mServerSockAddrList.pop_front();
	return true;
}

TurnContext::TurnContext(const Type type, RtpSession *rtpSession) : mRtpSession(rtpSession), mType(type) {
}

TurnContext::~TurnContext() {
	if (mEndpoint != nullptr) {
		delete mEndpoint;
		mEndpoint = nullptr;
	}
}

bool TurnContext::allStatesAreIdle() const {
	return std::none_of(mTransportContextMap.begin(), mTransportContextMap.end(),
	                    [](const auto &transportContextEntry) {
		                    return transportContextEntry.second.getState() != TurnTransportContext::State::Idle;
	                    });
}

void TurnContext::connect(
    const std::function<void(TurnTransport transport, const SockAddr &serverSockAddr)> &onConnect) {
	mOnConnect = onConnect;
	for (auto &[_transport, transportContext] : mTransportContextMap) {
		transportContext.connect();
	}
	if (mNbSimulatedConnectionFailures > 0) {
		mNbSimulatedConnectionFailures--;
	}
}

RtpTransport *TurnContext::createEndpoint() {
	if (mEndpoint == nullptr) {
		mEndpoint = new RtpTransport();
		mEndpoint->data = this;
		mEndpoint->t_recvfrom = rtpEndpointRecvfrom;
		mEndpoint->t_sendto = rtpEndpointSendto;
		mEndpoint->t_close = rtpEndpointClose;
		mEndpoint->t_destroy = rtpEndpointDestroy;
	}
	return mEndpoint;
}

TurnTransportContext *TurnContext::getTransportContext(const TurnTransport transport) const {
	try {
		return const_cast<TurnTransportContext *>(&mTransportContextMap.at(transport));
	} catch (std::out_of_range &) {
		return nullptr;
	}
}

void TurnContext::setServerAddresses(const std::map<TurnTransport, std::list<SockAddr>> &serverSockAddrMap) {
	for (const auto transport : {TurnTransport::Udp, TurnTransport::Tcp, TurnTransport::Tls}) {
		const auto it = serverSockAddrMap.find(transport);
		if (it == serverSockAddrMap.end()) {
			mTransportContextMap.erase(transport);
			continue;
		}

		auto *transportContext = getTransportContext(transport);
		if (transportContext == nullptr) {
			mTransportContextMap.emplace(transport, TurnTransportContext(transport, this));
			transportContext = getTransportContext(transport);
		}
		// The media sockets are bound in IPv6 so convert the TURN server destination address to IPv6 so that we do not
		// get errors on MacOS
		transportContext->mServerSockAddrList.clear();
		const auto &sockAddrList = serverSockAddrMap.at(transport);
		for (const auto &sockAddr : sockAddrList) {
			if ((sockAddr.getFamily() == AF_INET) && (mRtpSession->rtp.gs.sockfamily == AF_INET6)) {
				transportContext->mServerSockAddrList.push_back(sockAddr.ipv4ToIpv6());
			} else {
				transportContext->mServerSockAddrList.push_back(sockAddr);
			}
		}
		std::ignore = transportContext->useNextServerSockAddr();
	}
}

std::shared_ptr<TurnClient> TurnContext::getTurnClient(TurnTransport transport) const {
	const auto *turnTransportContext = getTransportContext(transport);
	if (turnTransportContext == nullptr) {
		return nullptr;
	}
	return getTurnClient(transport, turnTransportContext->mServerSockAddr);
}

std::shared_ptr<TurnClient> TurnContext::getTurnClient(TurnTransport transport, const SockAddr &toAddr) const {
	const auto *turnTransportContext = getTransportContext(transport);
	if (turnTransportContext == nullptr) {
		return nullptr;
	}
	try {
		return turnTransportContext->mTurnClients.at(toAddr);
	} catch (std::out_of_range &) {
		return nullptr;
	}
}

std::vector<std::shared_ptr<TurnClient>> TurnContext::getTurnClients(TurnTransport transport) const {
	std::vector<std::shared_ptr<TurnClient>> clients;
	const auto *turnTransportContext = getTransportContext(transport);
	if (turnTransportContext == nullptr) {
		return clients;
	}
	for (const auto &[_sockaddr, client] : turnTransportContext->mTurnClients) {
		clients.push_back(client);
	}
	return clients;
}

std::string TurnContext::getTypeStr() const {
	static const std::array<std::string, 2> typeStrs = {
	    "RTP",
	    "RTCP",
	};
	return typeStrs[static_cast<size_t>(mType)];
}

bool TurnContext::rtpEndpointShouldBeSentToTurnServer(const SockAddr &toAddr, const TurnTransport transport) const {
	const auto *transportContext = getTransportContext(transport);
	if (transportContext == nullptr) {
		return false;
	}
	return std::any_of(transportContext->mTurnClients.begin(), transportContext->mTurnClients.end(),
	                   [toAddr](const auto &p) { return p.first == toAddr; });
}

/**
 * This method checks whether the specified source address requires to go through the TURN relay.
 * The convention is that when source address is the relay address of the TURN server, then it has to go through
 * TURN. One exception: if the address is INADDR_ANY or has family AF_UNSPEC, which means that the source address
 * wasn't specified by the originator of the packet, then the default policy of the context in
 * mForcedRtpSendingViaRelay is used. The code is a bit complex because we have to take into account that the source
 * address is a V4 mapped address.
 */
bool TurnContext::rtpEndpointShouldSendViaTurnRelay(const TurnTransport transport, const SockAddr &fromAddr) const {
	const auto *transportContext = getTransportContext(transport);
	if (transportContext == nullptr) {
		return false;
	}

	// Handle the case of a V4 mapped address.
	const auto normalizedFromAddr = (fromAddr.getFamily() == AF_INET6) ? fromAddr.removeV4Mapping() : fromAddr;
	if ((normalizedFromAddr.getFamily() == AF_UNSPEC) || (normalizedFromAddr.getLen() == 0)) {
		return mForcedRtpSendingViaRelay;
	}
	const auto fromFamily =
	    (normalizedFromAddr.getFamily() == AF_INET) ? StunAddress::Family::IpV4 : StunAddress::Family::IpV6;

	// With a dual allocation, the packet may come through the IPv4 or the IPv6 relayed transport address: compare it
	// with the relay address of the same family as the source address.
	const auto relayAddress = transportContext->getRelayAddress(fromFamily);
	if (!relayAddress) {
		// We do not have a relay address of the same family as the source address: it cannot match.
		return false;
	}
	const auto relayAddr = relayAddress->toSockAddr();
	if (relayAddr.getFamily() == AF_INET) {
		const auto *relaySaIn = reinterpret_cast<const struct sockaddr_in *>(relayAddr.asStructSockAddr());
		const auto *fromSaIn = reinterpret_cast<const struct sockaddr_in *>(normalizedFromAddr.asStructSockAddr());
		return (relaySaIn->sin_addr.s_addr == fromSaIn->sin_addr.s_addr) ||
		       (mForcedRtpSendingViaRelay && (fromSaIn->sin_addr.s_addr == 0));
	}
	if (relayAddr.getFamily() == AF_INET6) {
		const auto *relaySaIn6 = reinterpret_cast<const struct sockaddr_in6 *>(relayAddr.asStructSockAddr());
		const auto *fromSaIn6 = reinterpret_cast<const struct sockaddr_in6 *>(normalizedFromAddr.asStructSockAddr());
		return (memcmp(&relaySaIn6->sin6_addr, &fromSaIn6->sin6_addr, sizeof(fromSaIn6->sin6_addr)) == 0) ||
		       (mForcedRtpSendingViaRelay &&
		        (memcmp(&fromSaIn6->sin6_addr, &in6addr_any, sizeof(fromSaIn6->sin6_addr)) == 0));
	}
	return false;
}

int TurnContext::recvFromTurnClients(
    const TurnTransport transport, mblk_t *msg, int flags, struct sockaddr *from, socklen_t *fromLen) const {
	const auto clients = getTurnClients(transport);
	int msgsize = 0;
	for (const auto &client : clients) {
		msgsize = client->recvfrom(msg, flags, from, fromLen);
		if (msgsize != 0) {
			return msgsize;
		}
	}
	return msgsize;
}

int TurnContext::recvFromTurnClients(mblk_t *msg, int flags, struct sockaddr *from, socklen_t *fromLen) const {
	int msgsize = recvFromTurnClients(TurnTransport::Tls, msg, flags, from, fromLen);
	if (msgsize == 0) {
		msgsize = recvFromTurnClients(TurnTransport::Tcp, msg, flags, from, fromLen);
	}
	if (msgsize == 0) {
		msgsize = recvFromTurnClients(TurnTransport::Udp, msg, flags, from, fromLen);
	}
	return msgsize;
}

int TurnContext::recvFrom(mblk_t *msg, int flags, struct sockaddr *from, socklen_t *fromLen) const {
	// Check first if we received a message from the TURN clients (with the priority: TLS - TCP - UDP)
	int msgsize = recvFromTurnClients(msg, flags, from, fromLen);

	// If not use the common way
	if (msgsize == 0) {
		msgsize = rtp_session_recvfrom(mRtpSession, (mType == Type::Rtp) ? TRUE : FALSE, msg, flags, from, fromLen);
	}

	if ((msgsize < RTP_FIXED_HEADER_SIZE) || (rtp_get_version(msg) == 2)) {
		return msgsize;
	}

	const auto transport = getTurnTransportFromMsg(msg);
	auto *transportContext = getTransportContext(transport);
	if (transportContext == nullptr) {
		return msgsize;
	}

	// This is not a RTP packet, try to see if it is a TURN ChannelData message
	if ((transportContext->getState() >= TurnTransportContext::State::BindingChannel) &&
	    static_cast<bool>(*msg->b_rptr & 0x40)) {
		const uint16_t channel = ntohs(*(reinterpret_cast<uint16_t *>(msg->b_rptr)));
		const uint16_t dataSize = ntohs(*(reinterpret_cast<uint16_t *>(msg->b_rptr) + 1));

		if ((channel == transportContext->getChannelNumber()) && (msgsize >= (dataSize + 4))) {
			msg->b_rptr += 4; // Unpack the TURN ChannelData message
			transportContext->mStatistics.nbReceivedChannelMsg++;
		}
	} else {
		// This is not a RTP packet and not a TURN ChannelData message, try to see if it is a STUN one
		const uint16_t stunLen = ntohs(*(reinterpret_cast<uint16_t *>(msg->b_rptr + sizeof(uint16_t))));
		if (msgsize != (stunLen + 20)) {
			return msgsize;
		}

		// It seems to be a STUN packet
		const auto stunMessage = StunMessage::parse(reinterpret_cast<const char *>(msg->b_rptr), msgsize);
		if (stunMessage == nullptr) {
			return msgsize;
		}
		const auto data = stunMessage->getData();
		if (!stunMessage->isIndication() || !data || (data->empty())) {
			return msgsize;
		}

		// This is TURN data indication
		const auto peerAddress = stunMessage->getXorPeerAddress();
		if (!peerAddress) {
			return msgsize;
		}

		auto permissionAddress = peerAddress.value();
		permissionAddress.setPort(0);
		if (!transportContext->isPeerAddressAllowed(permissionAddress)) {
			return msgsize;
		}

		// Copy the data of the TURN data indication in the mblk_t so that it contains the unpacked data
		msgsize = static_cast<int>(data->size());
		memcpy(msg->b_rptr, data->data(), data->size());
		// Overwrite the ortp_recv_addr of the mblk_t so that ICE source address is correct. With a dual allocation,
		// use the relayed transport address of the same family as the peer address.
		const auto relayAddress = transportContext->getRelayAddress(peerAddress->getFamily());
		if (relayAddress) {
			const auto relaySockAddr = relayAddress->toSockAddr();
			const auto *const relaySa = relaySockAddr.asStructSockAddr();
			msg->recv_addr.family = relaySa->sa_family;
			if (relaySa->sa_family == AF_INET) {
				msg->recv_addr.addr.ipi_addr = (reinterpret_cast<const struct sockaddr_in *>(relaySa))->sin_addr;
				msg->recv_addr.port = (reinterpret_cast<const struct sockaddr_in *>(relaySa))->sin_port;
			} else if (relaySa->sa_family == AF_INET6) {
				memcpy(&msg->recv_addr.addr.ipi6_addr,
				       &(reinterpret_cast<const struct sockaddr_in6 *>(relaySa))->sin6_addr, sizeof(struct in6_addr));
				msg->recv_addr.port = (reinterpret_cast<const struct sockaddr_in6 *>(relaySa))->sin6_port;
			} else {
				BCTBX_SLOGW << "turn: Unknown address family in relay address";
				msgsize = 0;
			}
		} else {
			BCTBX_SLOGW << "turn: No relay address allocated for the peer address family";
			msgsize = 0;
		}
		// Overwrite the source address of the packet so that it uses the peer address instead of the TURN server
		// one
		const auto peerSockAddr = peerAddress->toSockAddr();
		*fromLen = peerSockAddr.getLen();
		memcpy(from, peerSockAddr.asStructSockAddr(), *fromLen);
		if (msgsize > 0) {
			transportContext->mStatistics.nbDataIndication++;
		}
	}
	return msgsize;
}

int TurnContext::sendTo(mblk_t *msg, int flags, const struct sockaddr *to, socklen_t toLen) const {
	auto toAddr = SockAddr(to, toLen);
	const auto sourceAddr = SockAddr(&msg->recv_addr);
	// msg->recv_addr is internally set to the TURN server for RTP/RTCP packets that need to go through the TURN
	// server. However, this does not mean that the socket needs to use this address (which makes no sense). Hence,
	// reset the recv_addr so that it is not taken into account by the transport layer.
	memset(&msg->recv_addr, 0, sizeof(msg->recv_addr));
	auto transport = getTurnTransportFromMsg(msg);
	auto *transportContext = getTransportContext(transport);

	// If a new mblk_t is forged, it will have to be destroyed at the end of this function.
	// 'msg' itself is freed by the caller.
	mblk_t *newMsg = nullptr;
	const int ret = static_cast<int>(msgdsize(msg));
	std::shared_ptr<TurnClient> turnClient;
	if (rtpEndpointShouldBeSentToTurnServer(toAddr, transport)) {
		turnClient = getTurnClient(transport, toAddr);
	} else if (rtpEndpointShouldSendViaTurnRelay(transport, sourceAddr)) {
		if (transportContext->getState() >= TurnTransportContext::State::ChannelBound) {
			// Use a TURN ChannelData message
			mblk_t *header = allocb(4, 0);
			*(reinterpret_cast<uint16_t *>(header->b_wptr)) = htons(transportContext->getChannelNumber().value());
			header->b_wptr += 2;
			*(reinterpret_cast<uint16_t *>(header->b_wptr)) = htons(static_cast<uint16_t>(ret));
			header->b_wptr += 2;
			concatb(header, dupmsg(msg));
			newMsg = msg = header;
			transportContext->mStatistics.nbSentChannelMsg++;
		} else {
			// Use a TURN send indication to encapsulate the data to be sent
			msgpullup(msg, -1);
			const auto stunMessage = StunMessage::createTurnSendIndication(StunAddress(toAddr.ipv6toIpv4()));
			stunMessage->setData(reinterpret_cast<const char *>(msg->b_rptr),
			                     static_cast<size_t>(msg->b_wptr - msg->b_rptr));
			const auto stunRawMessage = stunMessage->encode();
			const auto data = stunRawMessage->getData();
			auto *buf = static_cast<uint8_t *>(ms_malloc(data.size()));
			memcpy(buf, data.data(), data.size());

			// Allocate a new mblk_t englobing the STUN encoded message.
			newMsg = msg = esballoc(buf, data.size(), 0, ms_free);
			msg->b_wptr += data.size();
			transportContext->mStatistics.nbSendIndication++;
		}

		toAddr = transportContext->getServerSockAddr();
	} else {
		transport = TurnTransport::Udp;
	}

	int subRet;
	if (turnClient == nullptr) {
		turnClient = getTurnClient(transport);
	}
	if (turnClient != nullptr) {
		subRet = turnClient->sendto(msg, flags, toAddr.asStructSockAddr(), toAddr.getLen());
	} else {
		subRet = rtp_session_sendto(mRtpSession, (mType == Type::Rtp) ? TRUE : FALSE, msg, flags,
		                            toAddr.asStructSockAddr(), toAddr.getLen());
	}

	if (newMsg != nullptr) {
		freemsg(newMsg);
	}
	// The sendto() function shall not return more or less than requested. The same amount, otherwise an error.
	return subRet > 0 ? ret : subRet;
}

TurnTransport TurnContext::getTurnTransportFromMsg(const mblk_t *msg) {
	return fromOrtpTurnTransport(msg->turn_transport);
}

void TurnContext::setTurnTransportInMsg(mblk_t *msg, const TurnTransport turnTransport) {
	msg->turn_transport = toOrtpTurnTransport(turnTransport);
}

int TurnContext::rtpEndpointRecvfrom(
    RtpTransport *rtpTransport, mblk_t *msg, int flags, struct sockaddr *from, socklen_t *fromLen) {
	auto *context = static_cast<TurnContext *>(rtpTransport->data);
	if ((context == nullptr) || (context->mRtpSession == nullptr)) {
		return 0;
	}
	return context->recvFrom(msg, flags, from, fromLen);
}

int TurnContext::rtpEndpointSendto(
    RtpTransport *rtpTransport, mblk_t *msg, int flags, const struct sockaddr *to, socklen_t toLen) {
	const auto *context = static_cast<TurnContext *>(rtpTransport->data);
	if ((context == nullptr) || (context->mRtpSession == nullptr)) {
		return 0;
	}
	return context->sendTo(msg, flags, to, toLen);
}

void TurnContext::rtpEndpointClose(RtpTransport *rtpTransport) {
	auto *context = static_cast<TurnContext *>(rtpTransport->data);
	if (context != nullptr) {
		context->mRtpSession = nullptr;
	}
}

void TurnContext::rtpEndpointDestroy(RtpTransport *rtpTransport) {
	static_cast<TurnContext *>(rtpTransport->data)->mEndpoint = nullptr;
	delete rtpTransport;
}

} // namespace mediastreamer::nat
