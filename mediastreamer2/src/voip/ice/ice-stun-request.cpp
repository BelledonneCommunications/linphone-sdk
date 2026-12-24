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

#include "mediastreamer2/ice-stun-request.h"

#include "mediastreamer2/ice-constants.h"
#include "mediastreamer2/ice-utils.h"
#include "mediastreamer2/stun-message.h"
#include "mediastreamer2/stun-raw-message.h"
#include "mediastreamer2/turn-transport.h"

namespace mediastreamer::nat {

std::string IceStunRequest::Transaction::getIdStr() const {
	return mId.asString();
}

std::optional<std::chrono::milliseconds> IceStunRequest::Transaction::getRoundTripTime() const {
	if (!mResponseTime) {
		return std::nullopt;
	}
	return std::chrono::duration_cast<std::chrono::milliseconds>(*mResponseTime - mRequestTime);
}

void IceStunRequest::Transaction::setResponseTime(const MSTimeSpec &responseTime) {
	const auto duration = std::chrono::seconds(responseTime.tv_sec) + std::chrono::nanoseconds(responseTime.tv_nsec);
	mResponseTime = std::chrono::steady_clock::time_point{
	    std::chrono::duration_cast<std::chrono::steady_clock::duration>(duration)};
}

IceStunRequest::~IceStunRequest() {
	if (mSourceAddrInfo != nullptr) {
		bctbx_freeaddrinfo(mSourceAddrInfo);
	}
}

std::shared_ptr<IceStunRequest> IceStunRequest::create(const ComponentId componentId,
                                                       const std::shared_ptr<TurnContext> &turnContext,
                                                       RtpTransport *rtpTransport,
                                                       const TurnTransport turnTransport,
                                                       const SockAddr serverSockAddr,
                                                       const IceTransportAddress &transportAddress,
                                                       const StunMessage::Method stunMethod) {
	auto request = std::shared_ptr<IceStunRequest>(new IceStunRequest(
	    componentId, turnContext, rtpTransport, turnTransport, serverSockAddr, transportAddress, stunMethod));
	if (request->getSourceAddrInfo() == nullptr) {
		BCTBX_SLOGE << "IceStunServerRequest::create(): source address not defined";
		return nullptr;
	}
	return request;
}

//------------------------------------------------------------------------------

IceStunRequest::IceStunRequest(const ComponentId componentId,
                               const std::shared_ptr<TurnContext> &turnContext,
                               RtpTransport *rtpTransport,
                               const TurnTransport turnTransport,
                               const SockAddr serverSockAddr,
                               const IceTransportAddress &transportAddress,
                               const StunMessage::Method stunMethod)
    : mComponentId(componentId), mRtpTransport(rtpTransport), mTurnContext(turnContext), mStunMethod(stunMethod),
      mTurnTransport(turnTransport), mServerSockAddr(serverSockAddr) {
	mSourceAddrInfo = bctbx_ip_address_to_addrinfo(transportAddress.getFamily(), SOCK_DGRAM,
	                                               transportAddress.getIp().c_str(), transportAddress.getPort());
}

void IceStunRequest::addTransaction(const std::shared_ptr<Transaction> &transaction) {
	mTransactions.push_back(transaction);
}

void IceStunRequest::fillStunMessageAuthenticationFromTurnContext(const std::shared_ptr<StunMessage> &msg) const {
	const auto *turnTransportContext = mTurnContext->getTransportContext(mTurnTransport);
	if (turnTransportContext->getRealm(mServerSockAddr)) {
		msg->setRealm(turnTransportContext->getRealm(mServerSockAddr).value());
	}
	if (turnTransportContext->getNonce(mServerSockAddr)) {
		msg->setNonce(turnTransportContext->getNonce(mServerSockAddr).value());
	}
	if (turnTransportContext->getUsername()) {
		msg->setUsername(turnTransportContext->getUsername().value());
	}
	if (turnTransportContext->getPassword()) {
		msg->setPassword(turnTransportContext->getPassword().value());
	}
	if (turnTransportContext->getHa1()) {
		msg->setHa1(turnTransportContext->getHa1().value());
	}
	if (turnTransportContext->getPassword() || turnTransportContext->getHa1()) {
		msg->enableMessageIntegrity(true);
	}
}

std::vector<IceStunRequest::RoundTripTime> IceStunRequest::getGatheringRoundTripTimes() const {
	std::vector<IceStunRequest::RoundTripTime> roundTripTimes;
	if (mGathering) {
		for (const auto &transaction : mTransactions) {
			const auto rtt = transaction->getRoundTripTime();
			if (rtt) {
				roundTripTimes.emplace_back(*rtt);
			}
		}
	}
	return roundTripTimes;
}

// Requests made during a call (TURN refresh, permission, channel bind) are not limited by the gathering timeout, so
// they back off like RFC 5389 instead of giving up after 1.4s. Gathering requests keep the short fixed interval.
std::chrono::milliseconds IceStunRequest::getRto() const {
	auto rto = kIceDefaultRtoDuration;
	if (mGathering) {
		return rto;
	}
	auto sent = getNbTransactions();
	while ((sent-- > 0) && (rto < std::chrono::milliseconds(6400))) {
		rto *= 2;
	}
	return rto;
}

std::shared_ptr<IceStunRequest::Transaction>
IceStunRequest::getTransaction(const StunTransactionId &transactionId) const {
	const auto it = std::find_if(mTransactions.begin(), mTransactions.end(), [transactionId](const auto &transaction) {
		return transaction->getId() == transactionId;
	});
	if (it == mTransactions.end()) {
		return nullptr;
	}
	return *it;
}

// RFC 5389 section 7.2.1: a retransmitted request keeps its transaction ID.
void IceStunRequest::keepTransactionIdForRetransmission(const std::shared_ptr<StunMessage> &msg) const {
	if (mTransactions.empty()) {
		return;
	}
	msg->setTransactionId(mTransactions.back()->getId());
}

bool IceStunRequest::needRetransmission() const {
	return std::chrono::steady_clock::now() >= mNextTransmissionTime;
}

void IceStunRequest::restart() {
	mTransactions.clear();
	// Send as soon as possible, with a new transaction ID.
	programNextTransmission(std::chrono::steady_clock::now());
}

// A refresh, permission or channel bind that got no answer at all must not end the chain of refreshes, or the relay
// dies a few minutes later. A deallocation is not worth repeating.
bool IceStunRequest::restartable() const {
	const auto turnContext = getTurnContext();
	if (mGathering || (turnContext == nullptr)) {
		return false;
	}
	const auto *turnTransportContext = turnContext->getTransportContext(getTurnTransport());
	if (turnTransportContext == nullptr) {
		return false;
	}
	if ((mStunMethod == StunMessage::Method::TurnRefresh) &&
	    ((turnTransportContext->getLifetime() == 0) || (mLifetime.has_value() && (mLifetime.value() == 0)))) {
		return false;
	}
	return (mStunMethod == StunMessage::Method::TurnRefresh) ||
	       (mStunMethod == StunMessage::Method::TurnCreatePermission) ||
	       (mStunMethod == StunMessage::Method::TurnChannelBind);
}

std::shared_ptr<IceStunRequest::Transaction> IceStunRequest::send() {
	std::shared_ptr<IceStunRequest::Transaction> transaction = nullptr;
	switch (mStunMethod) {
		case StunMessage::Method::Binding:
			transaction = sendStunBindingRequest();
			break;
		case StunMessage::Method::TurnAllocate:
			transaction = sendTurnAllocateRequest();
			break;
		case StunMessage::Method::TurnCreatePermission:
			transaction = sendTurnCreatePermissionRequest();
			break;
		case StunMessage::Method::TurnRefresh:
			transaction = sendTurnRefreshRequest();
			break;
		case StunMessage::Method::TurnChannelBind:
			transaction = sendTurnChannelBindRequest();
			break;
		default:
			break;
	}
	return transaction;
}

std::shared_ptr<IceStunRequest::Transaction> IceStunRequest::send(const std::shared_ptr<StunMessage> &msg,
                                                                  const std::string &requestType) const {
	std::shared_ptr<IceStunRequest::Transaction> transaction = nullptr;
	const auto stunRawMessage = msg->encode();
	const auto data = stunRawMessage->getData();
	if (!data.empty()) {
		transaction = std::make_shared<IceStunRequest::Transaction>(msg->getTransactionId());
		const auto destAddress = mServerSockAddr.ipv6toIpv4();
		const auto sourceAddress =
		    SockAddr(mSourceAddrInfo->ai_addr, static_cast<socklen_t>(mSourceAddrInfo->ai_addrlen));
		BCTBX_SLOGM << "ice: Send " << requestType << ": " << turnTransportAsString(mTurnTransport) << " "
		            << sourceAddress.asString() << " --> " << destAddress.asString() << " [" << transaction->getIdStr()
		            << "]";
		std::ignore =
		    sendMessageToSocket(mRtpTransport, mTurnTransport, reinterpret_cast<const char *>(data.data()), data.size(),
		                        sourceAddress.asStructSockAddr(), destAddress.asStructSockAddr(), destAddress.getLen());
	} else {
		BCTBX_SLOGE << "ice: encoding " << requestType << " failed";
	}
	return transaction;
}

std::shared_ptr<IceStunRequest::Transaction> IceStunRequest::sendStunBindingRequest() const {
	const auto msg = StunMessage::createStunBindingRequest();
	keepTransactionIdForRetransmission(msg);
	return send(StunMessage::createStunBindingRequest(), "STUN binding request");
}

std::shared_ptr<IceStunRequest::Transaction> IceStunRequest::sendTurnAllocateRequest() {
	const auto msg = StunMessage::createTurnAllocateRequest();
	mStunMethod = msg->getMethod();
	msg->setRequestedAddressFamilies(mRequestedAddressFamilies);
	keepTransactionIdForRetransmission(msg);
	fillStunMessageAuthenticationFromTurnContext(msg);
	return send(msg,
	            ((msg->getUsername() == std::nullopt) ? "TURN allocate request" : "TURN allocate request with auth"));
}

std::shared_ptr<IceStunRequest::Transaction> IceStunRequest::sendTurnChannelBindRequest() {
	const auto msg = StunMessage::createTurnChannelBindRequest(mPeerAddress, mChannelNumber);
	mStunMethod = msg->getMethod();
	keepTransactionIdForRetransmission(msg);
	fillStunMessageAuthenticationFromTurnContext(msg);
	return send(msg, "TURN channel bind request");
}

std::shared_ptr<IceStunRequest::Transaction> IceStunRequest::sendTurnCreatePermissionRequest() {
	const auto msg = StunMessage::createTurnCreatePermissionRequest(mPeerAddress);
	mStunMethod = msg->getMethod();
	keepTransactionIdForRetransmission(msg);
	fillStunMessageAuthenticationFromTurnContext(msg);
	return send(msg, "TURN create permission request");
}

std::shared_ptr<IceStunRequest::Transaction> IceStunRequest::sendTurnRefreshRequest() {
	const auto *turnTransportContext = mTurnContext->getTransportContext(mTurnTransport);
	if (turnTransportContext->getState() != TurnTransportContext::State::Idle) {
		uint32_t lifetime = 0;
		if (mLifetime) {
			lifetime = mLifetime.value();
		} else if (turnTransportContext->getLifetime()) {
			lifetime = turnTransportContext->getLifetime().value();
		}
		const auto msg = StunMessage::createTurnRefreshRequest(lifetime);
		mStunMethod = msg->getMethod();
		keepTransactionIdForRetransmission(msg);
		fillStunMessageAuthenticationFromTurnContext(msg);
		return send(msg, "TURN refresh request");
	}
	return nullptr;
}

} // namespace mediastreamer::nat
