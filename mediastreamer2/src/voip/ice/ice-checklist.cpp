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
#include <chrono>
#include <sstream>
#include <stdexcept>

#include "mediastreamer2/ice-checklist.h"

#include "mediastreamer2/ice-candidate-pair.h"
#include "mediastreamer2/ice-constants.h"
#include "mediastreamer2/ice-session.h"
#include "mediastreamer2/ice-utils.h"
#include "mediastreamer2/stun-address.h"
#include "mediastreamer2/stun-error.h"
#include "mediastreamer2/stun-message.h"
#include "mediastreamer2/stun-raw-message.h"
#include "mediastreamer2/turn-context.h"
#include "mediastreamer2/turn-transport.h"

namespace mediastreamer::nat {

IceCheckList::~IceCheckList() {
	destroyTurnContexts();
}

std::shared_ptr<IceCandidate> IceCheckList::addLocalCandidate(const IceCandidate::Type type,
                                                              const IceTransportAddress &transportAddress,
                                                              const ComponentId componentId,
                                                              const TurnTransport turnTransport,
                                                              const std::shared_ptr<IceCandidate> &base) {
	return addCandidate(type, transportAddress, componentId, turnTransport, mLocalCandidates, mLocalComponentIds,
	                    [base](const auto &candidate) {
		                    if (candidate->getBase() == nullptr) {
			                    candidate->setBase(base);
		                    }
	                    });
}

void IceCheckList::addLosingPair(const ComponentId componentId,
                                 const IceTransportAddress &localTransportAddress,
                                 const IceTransportAddress &remoteTransportAddress) {
	bool addedMissingRelayCandidate = false;
	std::shared_ptr<IceCandidate> localCandidate;
	std::shared_ptr<IceCandidatePair> candidatePair;
	const auto session = getSession();
	if (session == nullptr) {
		return;
	}

	// Search for the local candidate that matches componentId, localAddress, and localPort as they are provided in the
	// received remote-candidate attribute.
	const auto itLocalCandidate = std::find_if(mLocalCandidates.begin(), mLocalCandidates.end(),
	                                           [componentId, localTransportAddress](const auto &candidate) {
		                                           return (candidate->getComponentId() == componentId) &&
												          (candidate->getTransportAddress() == localTransportAddress);
	                                           });
	if (itLocalCandidate == mLocalCandidates.end()) {
		// Workaround to detect if the local candidate that has not been found has been added by the proxy server.
		// If that is the case, add it to the local candidates now.
		const auto itRemoteCandidate = std::find_if(
		    mRemoteCandidates.begin(), mRemoteCandidates.end(), [localTransportAddress](const auto &candidate) {
			    return candidate->getTransportAddress().getIp() == localTransportAddress.getIp();
		    });
		if (itRemoteCandidate != mRemoteCandidates.end()) {
			const auto itSrflxCandidate =
			    std::find_if(mRemoteCandidates.begin(), mRemoteCandidates.end(), [componentId](const auto &candidate) {
				    return (candidate->getComponentId() == componentId) &&
					       (candidate->getType() == IceCandidate::Type::ServerReflexive);
			    });
			if (itSrflxCandidate == mRemoteCandidates.end()) {
				BCTBX_SLOGW << "ice: Local candidate " << localTransportAddress.asString() << " should have been found";
				return;
			}
			BCTBX_SLOGM << "ice: Add missing local candidate " << localTransportAddress.asString() << ":relay";
			addedMissingRelayCandidate = true;
			localCandidate = addLocalCandidate(IceCandidate::Type::Relayed, localTransportAddress, componentId,
			                                   TurnTransport::Udp, *itSrflxCandidate);
			computeCandidateFoundation(localCandidate);
		}
	} else {
		localCandidate = *itLocalCandidate;
	}

	const auto itRemoteCandidate = std::find_if(mRemoteCandidates.begin(), mRemoteCandidates.end(),
	                                            [componentId, remoteTransportAddress](const auto &candidate) {
		                                            return (candidate->getComponentId() == componentId) &&
													       (candidate->getTransportAddress() == remoteTransportAddress);
	                                            });
	if (itRemoteCandidate == mRemoteCandidates.end()) {
		BCTBX_SLOGW << "ice: Remote candidate " << remoteTransportAddress.asString() << " should have been found";
		return;
	}
	const std::shared_ptr<IceCandidate> &remoteCandidate = *itRemoteCandidate;

	if (addedMissingRelayCandidate) {
		// If we just added a missing relay candidate, also add the candidate pair.
		candidatePair = IceCandidatePair::create(localCandidate, remoteCandidate, session->getRole());
		mPairs.push_back(candidatePair);
	}

	const auto itCandidatePair =
	    std::find_if(mPairs.begin(), mPairs.end(), [localCandidate, remoteCandidate](const auto &pair) {
		    return (pair->getLocalCandidate() == localCandidate) && (pair->getRemoteCandidate() == remoteCandidate);
	    });
	if (itCandidatePair == mPairs.end()) {
		if (addedMissingRelayCandidate) {
			return;
		}
		// Candidate pair has not been created but the candidates exist. It must be that the local candidate is a
		// reflexive or relayed candidate. Therefore create this pair and use it.
		candidatePair = IceCandidatePair::create(localCandidate, remoteCandidate, session->getRole());
		mPairs.push_back(candidatePair);
	} else {
		candidatePair = *itCandidatePair;
	}

	const auto itValidCandidatePair =
	    std::find_if(mValidList.begin(), mValidList.end(), [candidatePair](const auto &validCandidatePair) {
		    return validCandidatePair->getValid()->hasSameComponentIdAndTransportAddress(candidatePair);
	    });
	if (itValidCandidatePair == mValidList.end()) {
		// The pair has not been found in the valid list, therefore it is a losing pair.
		const auto losingRemoteCandidate = candidatePair->getRemoteCandidate();
		bool failedCandidates = false;
		bool inProgressCandidates = false;
		for (const auto &pair : mCheckList) {
			if (pair->getRemoteCandidate() == losingRemoteCandidate) {
				if (pair->getState() == IceCandidatePair::State::InProgress) {
					inProgressCandidates = true;
				} else if (pair->getState() == IceCandidatePair::State::Failed) {
					failedCandidates = true;
				}
			}
		}

		if (!inProgressCandidates && failedCandidates) {
			// A network failure, such as a network partition or serious packet loss has most likely occurred, restart
			// ICE after some delay.
			BCTBX_SLOGW << "ice: ICE restart is needed!";
			session->programEventSending(ORTP_EVENT_ICE_RESTART_NEEDED, std::chrono::milliseconds(1000));
		} else if (inProgressCandidates) {
			// Wait for the in progress checks to complete.
			BCTBX_SLOGM << "ice: Added losing pair, wait for InProgress checks to complete";
			if (std::find(mLosingPairs.begin(), mLosingPairs.end(), candidatePair) == mLosingPairs.end()) {
				mLosingPairs.push_back(candidatePair);
			}
		}
	} else {
		setSelectedValidCandidatePair(*itValidCandidatePair);
		BCTBX_SLOGM << "ice: Select losing valid pair: cl=" << this
		            << ", componentID=" << componentIdAsString(componentId)
		            << ", local_addr=" << localTransportAddress.getIp()
		            << ", local_port=" << localTransportAddress.getPort()
		            << ", remote_addr=" << remoteTransportAddress.getIp()
		            << ", remote_port=" << remoteTransportAddress.getPort();
	}
}

std::shared_ptr<IceCandidate> IceCheckList::addRemoteCandidate(const IceCandidate::Type type,
                                                               const IceTransportAddress &transportAddress,
                                                               const ComponentId componentId,
                                                               const uint32_t priority,
                                                               const std::string &foundation,
                                                               const bool isDefault) {
	return addCandidate(type, transportAddress, componentId, TurnTransport::Udp, mRemoteCandidates, mRemoteComponentIds,
	                    [priority, foundation, isDefault](const auto &candidate) {
		                    // If the priority is 0, compute it. It is used for debugging purpose in mediastream to set
		                    // priorities of remote candidates.
		                    if (priority != 0) {
			                    candidate->setPriority(priority);
		                    }
		                    candidate->setFoundation(foundation);
		                    candidate->setDefault(isDefault);
	                    });
}

void IceCheckList::checkCompleted() {
	if (mState == State::Completed) {
		return;
	}

	for (const auto &componentId : mLocalComponentIds) {
		const auto &validCandidatePair = getSelectedValidCandidatePair(componentId);
		if (validCandidatePair == nullptr) {
			// This component ID is not present in the valid list, no need to look further
			return;
		}
	}

	setPhase(Phase::Completed);
}

void IceCheckList::dumpCandidatePairs() const {
	unsigned int index = 1;
	BCTBX_SLOGM << "Candidate pairs:";
	for (const auto &pair : mPairs) {
		pair->dump(index++);
	}
}

void IceCheckList::dumpCandidatePairsFoundations() const {
	BCTBX_SLOGM << "Candidate pairs foundations:";
	for_each(mFoundations.begin(), mFoundations.end(), [](const auto &foundation) { foundation.dump(); });
}

void IceCheckList::dumpCandidates() const {
	BCTBX_SLOGM << "Local candidates:";
	for_each(mLocalCandidates.begin(), mLocalCandidates.end(), [](const auto &candidate) { candidate->dump("\t"); });
	BCTBX_SLOGM << "Remote candidates:";
	for_each(mRemoteCandidates.begin(), mRemoteCandidates.end(), [](const auto &candidate) { candidate->dump("\t"); });
}

void IceCheckList::dumpCheckList() const {
	unsigned int index = 1;
	BCTBX_SLOGM << "Check list:";
	for (const auto &pair : mCheckList) {
		pair->dump(index++);
	}
}

void IceCheckList::dumpComponentIds() const {
	BCTBX_SLOGM << "Component IDs:";
	for (const auto &componentId : mLocalComponentIds) {
		BCTBX_SLOGM << "\t" << componentIdAsString(componentId);
	}
}

void IceCheckList::dumpTriggeredChecksQueue() const {
	int index = 1;
	BCTBX_SLOGM << "Triggered checks queue:";
	for (const auto &pair : mTriggeredChecksQueue) {
		pair->dump(index++);
	}
}

void IceCheckList::dumpValidList() const {
	int index = 1;
	BCTBX_SLOGM << "Valid list:";
	for (const auto &validPair : mValidList) {
		validPair->dump(index++);
	}
}

std::optional<std::shared_ptr<IceCandidate>> IceCheckList::getDefaultLocalCandidateForRtcp() const {
	if (!hasLocalComponentId(ComponentId::Rtcp)) {
		return std::nullopt;
	}

	const auto it = std::find_if(mLocalCandidates.begin(), mLocalCandidates.end(), [](const auto &candidate) {
		return (candidate->getComponentId() == ComponentId::Rtcp) && candidate->isDefault();
	});
	if (it == mLocalCandidates.end()) {
		return nullptr;
	}
	return *it;
}

std::shared_ptr<IceCandidate> IceCheckList::getDefaultLocalCandidateForRtp() const {
	const auto it = std::find_if(mLocalCandidates.begin(), mLocalCandidates.end(), [](const auto &candidate) {
		return (candidate->getComponentId() == ComponentId::Rtp) && candidate->isDefault();
	});
	if (it == mLocalCandidates.end()) {
		return nullptr;
	}
	return *it;
}

const IceCredentials &IceCheckList::getLocalCredentials() const {
	return getSession()->getLocalCredentials();
}

const std::optional<IceCredentials> &IceCheckList::getRemoteCredentials() const {
	if (mRemoteCredentials) {
		return mRemoteCredentials;
	}
	return getSession()->getRemoteCredentials();
}

std::shared_ptr<TurnContext> IceCheckList::getTurnContext(const ComponentId componentId) const {
	try {
		return mTurnContexts.at(componentId);
	} catch (std::out_of_range &) {
		return nullptr;
	}
}

IceCandidate::Type IceCheckList::getSelectedValidCandidateType() const {
	const auto &validCandidatePair = getSelectedValidCandidatePair(ComponentId::Rtp);
	if ((validCandidatePair == nullptr) || (validCandidatePair->getValid()->getLocalCandidate()->isRelay())) {
		return IceCandidate::Type::Relayed;
	}

	const auto validPair = validCandidatePair->getValid();
	const auto type = validPair->getRemoteCandidate()->getType();
	// If the pair is reflexive, check if there is a pair with the same addresses and componentID that is of host type
	// to report host connection instead of reflexive connection. This might happen if the ICE checks discover
	// reflexives candidates before the signaling layer has communicated the host candidates to the other peer.
	if ((type == IceCandidate::Type::ServerReflexive) || (type == IceCandidate::Type::PeerReflexive)) {
		const auto it = std::find_if(mPairs.begin(), mPairs.end(), [validPair](const auto &pair) {
			return (pair->getRemoteCandidate()->getType() == IceCandidate::Type::Host) &&
			       pair->hasSameComponentIdAndTransportAddress(validPair);
		});
		if (it != mPairs.end()) {
			return IceCandidate::Type::Host;
		}
	}
	return type;
}

std::shared_ptr<IceCandidate> IceCheckList::getSelectedValidLocalBaseCandidateForRtcp() const {
	if (rtp_session_rtcp_mux_enabled(mRtpSession) == TRUE) {
		return getSelectedValidLocalBaseCandidateForRtp();
	}
	return getSelectedCandidate(ComponentId::Rtcp, [](const auto &validCandidatePair) {
		std::shared_ptr<IceCandidate> candidate = validCandidatePair->getGeneratedFrom()->getLocalCandidate();
		if (candidate == nullptr) {
			candidate = validCandidatePair->getValid()->getLocalCandidate();
		}
		return candidate;
	});
}

std::shared_ptr<IceCandidate> IceCheckList::getSelectedValidLocalBaseCandidateForRtp() const {
	return getSelectedCandidate(ComponentId::Rtp, [](const auto &validCandidatePair) {
		std::shared_ptr<IceCandidate> candidate = validCandidatePair->getGeneratedFrom()->getLocalCandidate();
		if (candidate == nullptr) {
			candidate = validCandidatePair->getValid()->getLocalCandidate();
		}
		return candidate;
	});
}

std::optional<std::shared_ptr<IceCandidate>> IceCheckList::getSelectedValidLocalCandidateForRtcp() const {
	if (!hasLocalComponentId(ComponentId::Rtcp)) {
		return std::nullopt;
	}
	return getSelectedCandidate(ComponentId::Rtcp, [](const auto &validCandidatePair) {
		return validCandidatePair->getValid()->getLocalCandidate();
	});
}

std::shared_ptr<IceCandidate> IceCheckList::getSelectedValidLocalCandidateForRtp() const {
	return getSelectedCandidate(
	    ComponentId::Rtp,
	    [](const auto &validCandidatePair) { return validCandidatePair->getValid()->getLocalCandidate(); },
	    "No selected valid RTP local candidate.");
}

std::optional<std::shared_ptr<IceCandidate>> IceCheckList::getSelectedValidRemoteCandidateForRtcp() const {
	if (!hasLocalComponentId(ComponentId::Rtcp)) {
		return std::nullopt;
	}
	if (rtp_session_rtcp_mux_enabled(mRtpSession) == TRUE) {
		return std::nullopt;
	}
	return getSelectedCandidate(
	    ComponentId::Rtcp,
	    [](const auto &validCandidatePair) { return validCandidatePair->getValid()->getRemoteCandidate(); },
	    "Rtcp-mux is not used but there is no selected valid RTCP remote candidate.");
}

std::shared_ptr<IceCandidate> IceCheckList::getSelectedValidRemoteCandidateForRtp() const {
	return getSelectedCandidate(
	    ComponentId::Rtp,
	    [](const auto &validCandidatePair) { return validCandidatePair->getValid()->getRemoteCandidate(); },
	    "There are no selected valid remote candidates for RTP.");
}

const std::string &IceCheckList::getStateStr() const {
	static const std::array<std::string, 3> stateStrs = {
	    "running",
	    "completed",
	    "failed",
	};
	return stateStrs[static_cast<size_t>(mState)];
}

void IceCheckList::handleStunPacket(RtpSession *rtpSession, const OrtpEventData *eventData) {
	if (getSession() == nullptr) {
		return;
	}

	const mblk_t *mp = eventData->packet;
	const auto msg =
	    StunMessage::parse(reinterpret_cast<const char *>(mp->b_rptr), static_cast<ssize_t>(mp->b_wptr - mp->b_rptr));
	if (msg == nullptr) {
		BCTBX_SLOGW << "ice: Received an invalid STUN packet";
		return;
	}

	const auto turnTransport = TurnContext::getTurnTransportFromMsg(mp);
	const auto transactionId = msg->getTransactionId();
	const auto transactionIdStr = transactionId.asString();
	const auto recvAddress = SockAddr(&eventData->packet->recv_addr).ipv6toIpv4();
	const auto recvAddressStr = recvAddress.asString();
	const auto sourceAddress =
	    SockAddr(reinterpret_cast<const struct sockaddr *>(&eventData->source_addr), eventData->source_addrlen)
	        .ipv6toIpv4();
	const auto sourceAddressStr = sourceAddress.asString();
	const auto sourceStunAddress = StunAddress(sourceAddress);

	if (msg->isRequest()) {
		BCTBX_SLOGM << "ice: Recv binding request: " << turnTransportAsString(turnTransport) << " " << recvAddressStr
		            << " <-- " << sourceAddressStr << " [" << transactionIdStr << "]"
		            << (msg->getUseCandidate() ? " (use-candidate)" : "");
		handleReceivedBindingRequest(rtpSession, eventData, msg, sourceStunAddress);
	} else if (msg->isSuccessResponse()) {
		setTransactionResponseTime(transactionId, eventData->ts);
		switch (msg->getMethod()) {
			case StunMessage::Method::Binding:
				BCTBX_SLOGM << "ice: Recv binding response: " << turnTransportAsString(turnTransport) << " "
				            << recvAddressStr << " <-- " << sourceAddressStr << " [" << transactionIdStr << "]";
				handleReceivedBindingResponse(rtpSession, eventData, msg, sourceStunAddress);
				break;
			case StunMessage::Method::TurnAllocate:
				BCTBX_SLOGM << "ice: Recv TURN allocate success response: " << turnTransportAsString(turnTransport)
				            << " " << recvAddressStr << " <-- " << sourceAddressStr << " [" << transactionIdStr << "]";
				handleReceivedTurnAllocateSuccessResponse(rtpSession, eventData, msg, sourceStunAddress);
				break;
			case StunMessage::Method::TurnCreatePermission:
				BCTBX_SLOGM << "ice: Recv TURN create permission success response: "
				            << turnTransportAsString(turnTransport) << " " << recvAddressStr << " <-- "
				            << sourceAddressStr << " [" << transactionIdStr << "]";
				handleReceivedTurnCreatePermissionSuccessResponse(eventData, msg);
				break;
			case StunMessage::Method::TurnRefresh:
				BCTBX_SLOGM << "ice: Recv TURN refresh success response: " << turnTransportAsString(turnTransport)
				            << " " << recvAddressStr << " <-- " << sourceAddressStr << " [" << transactionIdStr << "]";
				handleReceivedTurnRefreshSuccessResponse(eventData, msg);
				break;
			case StunMessage::Method::TurnChannelBind:
				BCTBX_SLOGM << "ice: Recv TURN channel bind success response: " << turnTransportAsString(turnTransport)
				            << " " << recvAddressStr << " <-- " << sourceAddressStr << " [" << transactionIdStr << "]";
				handleReceivedTurnChannelBindSuccessResponse(eventData, msg);
				break;
			default:
				BCTBX_SLOGW << "ice: Recv unknown STUN success response: " << turnTransportAsString(turnTransport)
				            << " " << recvAddressStr << " <-- " << sourceAddressStr << " [" << transactionIdStr << "]";
				break;
		}
	} else if (msg->isErrorResponse()) {
		setTransactionResponseTime(transactionId, eventData->ts);
		BCTBX_SLOGM << "ice: Recv error response: " << turnTransportAsString(turnTransport) << " " << recvAddressStr
		            << " <-- " << sourceAddressStr << " [" << transactionIdStr << "]";
		handleReceivedErrorResponse(rtpSession, eventData, msg);
	} else if (msg->isIndication()) {
		BCTBX_SLOGM << "ice: Recv indication: " << turnTransportAsString(turnTransport) << " " << recvAddressStr
		            << " <-- " << sourceAddressStr << " [" << transactionIdStr << "]";
	} else {
		BCTBX_SLOGW << "ice: STUN message type not handled";
	}
}

void IceCheckList::printRoute(const std::string &message) const {
	if (mState != State::Completed) {
		return;
	}

	std::string rtpTurnTransport;
	std::string rtcpTurnTransport;
	std::string localRtpTransportAddress;
	std::string localRtcpTransportAddress;
	std::string remoteRtpTransportAddress;
	std::string remoteRtcpTransportAddress;
	for (const auto &validPair : getValidPairs()) {
		if (validPair->getLocalCandidate()->getComponentId() == ComponentId::Rtp) {
			rtpTurnTransport = turnTransportAsString(validPair->getLocalCandidate()->getTurnTransport());
			localRtpTransportAddress = validPair->getLocalCandidate()->getTransportAddress().asString();
			remoteRtpTransportAddress = validPair->getRemoteCandidate()->getTransportAddress().asString();
		} else if (validPair->getLocalCandidate()->getComponentId() == ComponentId::Rtcp) {
			rtcpTurnTransport = turnTransportAsString(validPair->getLocalCandidate()->getTurnTransport());
			localRtcpTransportAddress = validPair->getLocalCandidate()->getTransportAddress().asString();
			remoteRtcpTransportAddress = validPair->getRemoteCandidate()->getTransportAddress().asString();
		}
	}

	BCTBX_SLOGM << message;
	BCTBX_SLOGM << "\tRTP: " << rtpTurnTransport << " " << localRtpTransportAddress << " --> "
	            << remoteRtpTransportAddress;
	if (!localRtcpTransportAddress.empty() || !remoteRtcpTransportAddress.empty()) {
		BCTBX_SLOGM << "\tRTCP: " << rtcpTurnTransport << " " << localRtcpTransportAddress << " --> "
		            << remoteRtcpTransportAddress;
	}
}

// Schedule checks as defined in 5.8.
void IceCheckList::process(RtpSession *rtpSession) {
	const auto session = getSession();
	if (session == nullptr) {
		return;
	}

	const auto currentTime = std::chrono::steady_clock::now();

	// Check for gathering timeout
	if (mPhase == Phase::GatheringCandidates) {
		if (session->isTurnEnabled()) {
			checkTurnAllocateTimeout(currentTime);
		}
		if (checkGatheringTimeout(rtpSession, currentTime)) {
			BCTBX_SLOGM << "ice: Gathering timeout for checklist [" << this << "]";
		}
	}

	// Send STUN/TURN server requests (to gather candidates, create/refresh TURN permissions, refresh TURN allocations
	// or bind TURN channels).
	sendStunRequests();

	// Send event if needed.
	if (session->shouldSendEvent() && (currentTime >= session->getEventTime())) {
		session->stopEventSending();
		dispatchIceEvent(rtpSession, session->getEventType(), (mState == State::Completed));
	}

	if ((session->getState() == IceSession::State::Stopped) || (session->getState() == IceSession::State::Failed)) {
		return;
	}

	switch (mState) {
		case State::Completed:
			// Handle keepalives when check list has completed - long periods
			if ((currentTime - mKeepAliveTime) >= session->getKeepAliveTimeout()) {
				sendKeepAlivePackets(rtpSession);
				mKeepAliveTime = currentTime;
			}

			// Check if some retransmissions are needed.
			retransmitConnectivityChecks(currentTime, rtpSession);
			if ((currentTime - mTaTime) < session->getTa()) {
				return;
			}
			mTaTime = currentTime;

			// Send a triggered connectivity check if there is one.
			if (sendTriggeredCheck(rtpSession) != nullptr) {
				return;
			}
			break;
		case State::Running:
			// Handle keepalives when check list is running, sent only on succeeded pair, to keep them alive until we
			// conclude.
			sendKeepAlivePackets(rtpSession);

			// Check nomination delay.
			if (mNominationDelayStartTime &&
			    ((currentTime - mNominationDelayStartTime.value()) >= kIceNominationDelay)) {
				BCTBX_SLOGM << "ice: Nomination delay timeout, select the potential relayed candidate anyway";
				concludeProcessing(rtpSession, true);
				if (session->getState() == IceSession::State::Completed) {
					return;
				}
			}

			// Check if some retransmissions are needed.
			retransmitConnectivityChecks(currentTime, rtpSession);
			if ((currentTime - mTaTime) < session->getTa()) {
				return;
			}
			mTaTime = currentTime;
			// Send a triggered connectivity check if there is one.
			if (sendTriggeredCheck(rtpSession) != nullptr) {
				return;
			}

			// Send ordinary connectivity checks only when the check list is Running and active.
			if (isFrozen()) {
				// Begin processing on this check list.
				computePairsStates();
			} else {
				// Send an ordinary connectivity check for the pair in the Waiting state and with the highest priority
				// if there is one.
				const auto itWaiting =
				    std::find_if(mCheckList.begin(), mCheckList.end(), [](const auto &candidatePair) {
					    return candidatePair->getState() == IceCandidatePair::State::Waiting;
				    });
				if (itWaiting != mCheckList.end()) {
					sendBindingRequest(*itWaiting, rtpSession);
					return;
				}

				// Send an ordinary connectivity check for the pair in the Frozen state and with the highest priority if
				// there is one.
				const auto itFrozen = std::find_if(mCheckList.begin(), mCheckList.end(), [](const auto &candidatePair) {
					return candidatePair->getState() == IceCandidatePair::State::Frozen;
				});
				if (itFrozen != mCheckList.end()) {
					sendBindingRequest(*itFrozen, rtpSession);
					return;
				}

				// Check if there are some retransmissions pending.
				if (std::none_of(mCheckList.begin(), mCheckList.end(),
				                 [](const auto &candidatePair) { return candidatePair->isRetransmissionPending(); })) {
					BCTBX_SLOGM << "ice: There is no connectivity check left to be sent and no retransmissions "
					               "pending, concluding checklist ["
					            << this << "]";
					concludeProcessing(rtpSession, false);
				}
			}

			break;
		case State::Failed:
			// Nothing to be done.
			break;
	}
}

void IceCheckList::removeRtcpCandidates() {
	mLocalComponentIds.erase(ComponentId::Rtcp);
	mRemoteComponentIds.erase(ComponentId::Rtcp);

	// Remove pairs with rtcp component ID
	removeRtcpCandidatePairs();

	static const auto removeCandidates = [](auto &candidatesList) {
		for (auto it = candidatesList.begin(); it != candidatesList.end();) {
			if ((*it)->getComponentId() == ComponentId::Rtcp) {
				it = candidatesList.erase(it);
			} else {
				++it;
			}
		}
	};
	removeCandidates(mLocalCandidates);
	removeCandidates(mRemoteCandidates);
}

void IceCheckList::setState(const State state) {
	const auto session = getSession();
	if ((session == nullptr) || (mState == state)) {
		return;
	}

	mState = state;
	if (session->findCheckListFromState(State::Running) != nullptr) {
		return;
	}
	if (session->findCheckListFromState(State::Failed) != nullptr) {
		// Set the state of the session to Failed if at least one check list is in the Failed state.
		session->setState(IceSession::State::Failed);
	} else {
		// All the check lists are in the Completed state, set the state of the session to Completed.
		session->setState(IceSession::State::Completed);
	}
}

//------------------------------------------------------------------------------

void IceCheckList::addStunRequest(const std::shared_ptr<IceStunRequest> &request) {
	mStunRequests.push_back(request);
}

bool IceCheckList::checkGatheringTimeout(RtpSession *rtpSession,
                                         const std::chrono::steady_clock::time_point currentTime) const {
	bool timeout = false;
	const auto session = getSession();
	if (session == nullptr) {
		return timeout;
	}
	session->forEachValidCheckList([currentTime, &timeout](const auto &checklist) {
		if (checklist->isGatheringCandidates() &&
		    ((currentTime - checklist->getGatheringStartTime()) >= kIceGatheringCandidatesTimeout)) {
			timeout = true;
		}
	});
	if (timeout) {
		session->forEachValidCheckList([](const auto &checklist) { checklist->stopGathering(); });
		// Notify the application that the gathering process has timed out.
		dispatchIceEvent(rtpSession, ORTP_EVENT_ICE_GATHERING_FINISHED, false);
	}
	return timeout;
}

void IceCheckList::checkMismatch() {
	for (const auto componentId : mRemoteComponentIds) {
		const auto it =
		    std::find_if(mRemoteCandidates.begin(), mRemoteCandidates.end(), [componentId](const auto &candidate) {
			    return candidate->isDefault() && (candidate->getComponentId() == componentId);
		    });
		if (it == mRemoteCandidates.end()) {
			BCTBX_SLOGE << "ICE mismatch for checklist [" << this
			            << "], due to default remote candidate not found for component ID "
			            << componentIdAsString(componentId);
			mMismatch = true;
			mState = State::Failed;
		}
	}
}

// Check that the mandatory attributes of a connectivity check binding request are present.
bool IceCheckList::checkReceivedBindingRequestAttributes(const RtpSession *rtpSession,
                                                         const OrtpEventData *eventData,
                                                         const std::shared_ptr<StunMessage> &msg,
                                                         const StunAddress &remoteStunAddress) {
	if (!msg->hasMessageIntegrity()) {
		BCTBX_SLOGW << "ice: Received binding request missing MESSAGE-INTEGRITY attribute";
		sendErrorResponse(rtpSession, eventData, msg, remoteStunAddress,
		                  StunError(StunError::Code::StunBadRequest, "Missing MESSAGE-INTEGRITY attribute"));
		return false;
	}
	if (msg->getUsername() == std::nullopt) {
		BCTBX_SLOGW << "ice: Received binding request missing USERNAME attribute";
		sendErrorResponse(rtpSession, eventData, msg, remoteStunAddress,
		                  StunError(StunError::Code::StunBadRequest, "Missing USERNAME attribute"));
		return false;
	}
	if (!msg->hasFingerprint()) {
		BCTBX_SLOGW << "ice: Received binding request missing FINGERPRINT attribute";
		sendErrorResponse(rtpSession, eventData, msg, remoteStunAddress,
		                  StunError(StunError::Code::StunBadRequest, "Missing FINGERPRINT attribute"));
		return false;
	}
	if (msg->getPriority() == std::nullopt) {
		BCTBX_SLOGW << "ice: Received binding request missing PRIORITY attribute";
		sendErrorResponse(rtpSession, eventData, msg, remoteStunAddress,
		                  StunError(StunError::Code::StunBadRequest, "Missing PRIORITY attribute"));
		return false;
	}
	if ((msg->getIceControlling() == std::nullopt) && (msg->getIceControlled() == std::nullopt)) {
		BCTBX_SLOGW << "ice: Received binding request missing ICE-CONTROLLING or ICE-CONTROLLED attribute";
		sendErrorResponse(
		    rtpSession, eventData, msg, remoteStunAddress,
		    StunError(StunError::Code::StunBadRequest, "Missing ICE-CONTROLLING or ICE-CONTROLLED attribute"));
		return false;
	}
	return true;
}

bool IceCheckList::checkReceivedBindingRequestIntegrity(const RtpSession *rtpSession,
                                                        const OrtpEventData *eventData,
                                                        const std::shared_ptr<StunMessage> &msg,
                                                        const StunAddress &remoteStunAddress) {
	const auto session = getSession();
	if (session == nullptr) {
		return false;
	}
	const auto stunRawMessage = msg->getRawMessage();
	const auto messageIntegrity = msg->getMessageIntegrity();
	if (messageIntegrity &&
	    stunRawMessage->checkShortTermIntegrity(session->getLocalCredentials().getPwd(), messageIntegrity.value())) {
		return true;
	}

	BCTBX_SLOGE << "ice: Wrong MESSAGE-INTEGRITY in received binding request";
	if (!session->isMessageIntegrityCheckEnabled() && msg->hasDummyMessageIntegrity()) {
		BCTBX_SLOGM << "ice: skipping message integrity check for cl [" << this << "]";
		return true;
	}
	sendErrorResponse(rtpSession, eventData, msg, remoteStunAddress,
	                  StunError(StunError::Code::StunUnauthorized, "Wrong MESSAGE-INTEGRITY attribute"));
	return false;
}

bool IceCheckList::checkReceivedBindingRequestRoleConflict(const RtpSession *rtpSession,
                                                           const OrtpEventData *eventData,
                                                           const std::shared_ptr<StunMessage> &msg,
                                                           const StunAddress &remoteStunAddress) const {
	// Detect and repair role conflicts according to 7.2.1.1.
	const auto session = getSession();
	if (session == nullptr) {
		return false;
	}
	if ((session->getRole() == IceRole::Controlling) && msg->getIceControlling()) {
		BCTBX_SLOGW << "ice: Role conflict, both agents are CONTROLLING";
		if (session->getTieBreaker() >= msg->getIceControlling().value()) {
			sendErrorResponse(rtpSession, eventData, msg, remoteStunAddress,
			                  StunError(StunError::Code::IceRoleConflict, "Role Conflict"));
			return false;
		}
		BCTBX_SLOGM << "ice: Switch to the CONTROLLED role";
		session->setRole(IceRole::Controlled);
	} else if ((session->getRole() == IceRole::Controlled) && msg->getIceControlled()) {
		BCTBX_SLOGW << "ice: Role conflict, both agents are CONTROLLED";
		if (session->getTieBreaker() >= msg->getIceControlled().value()) {
			BCTBX_SLOGM << "ice: Switch to the CONTROLLING role";
			session->setRole(IceRole::Controlling);
		} else {
			sendErrorResponse(rtpSession, eventData, msg, remoteStunAddress,
			                  StunError(StunError::Code::IceRoleConflict, "Role Conflict"));
			return false;
		}
	}
	return true;
}

bool IceCheckList::checkReceivedBindingRequestUsername(const RtpSession *rtpSession,
                                                       const OrtpEventData *eventData,
                                                       const std::shared_ptr<StunMessage> &msg,
                                                       const StunAddress &remoteStunAddress) const {
	const auto session = getSession();
	if (session == nullptr) {
		return false;
	}
	const std::string username = msg->getUsername() ? msg->getUsername().value() : "";
	const auto colonPos = username.find(':');
	if ((colonPos == std::string::npos) ||
	    (username.substr(0, colonPos) != session->getLocalCredentials().getUfrag())) {
		BCTBX_SLOGE << "ice: Wrong USERNAME attribute";
		sendErrorResponse(rtpSession, eventData, msg, remoteStunAddress,
		                  StunError(StunError::Code::StunUnauthorized, "Wrong USERNAME attribute"));
		return false;
	}
	return true;
}

bool IceCheckList::checkReceivedBindingResponseAddresses(const OrtpEventData *eventData,
                                                         const std::shared_ptr<IceCandidatePair> &candidatePair,
                                                         const StunAddress &remoteStunAddress) {
	const auto pairRemoteStunAddress = candidatePair->getRemoteCandidate()->getTransportAddress().toStunAddress();
	const auto pairLocalStunAddress = candidatePair->getLocalCandidate()->getTransportAddress().toStunAddress();
	const auto recvStunAddress = StunAddress(SockAddr(&eventData->packet->recv_addr).ipv6toIpv4());
	if ((remoteStunAddress != pairRemoteStunAddress) || (recvStunAddress != pairLocalStunAddress)) {
		// Non-symmetric addresses, set the state of the pair to Failed as defined in 7.1.3.1.
		BCTBX_SLOGW << "ice: Non symmetric addresses, set state of pair " << candidatePair.get() << " to Failed";
		candidatePair->setState(IceCandidatePair::State::Failed);
		return false;
	}
	return true;
}

bool IceCheckList::checkReceivedBindingResponseAttributes(const std::shared_ptr<StunMessage> &msg) const {
	const auto session = getSession();
	if (session == nullptr) {
		return false;
	}
	if (!msg->hasMessageIntegrity()) {
		BCTBX_SLOGW << "ice: Received binding response missing MESSAGE-INTEGRITY attribute";
		if (session->isMessageIntegrityCheckEnabled()) {
			return false;
		}
	}
	if (!msg->hasFingerprint()) {
		BCTBX_SLOGW << "ice: Received binding response missing FINGERPRINT attribute";
		return false;
	}
	if (msg->getXorMappedAddress() == std::nullopt) {
		BCTBX_SLOGW << "ice: Received binding response missing XOR-MAPPED-ADDRESS attribute";
		return false;
	}
	return true;
}

void IceCheckList::checkTurnAllocateTimeout(std::chrono::steady_clock::time_point currentTime) const {
	const auto session = getSession();
	if (session == nullptr) {
		return;
	}

	for (const auto componentId : {ComponentId::Rtp, ComponentId::Rtcp}) {
		const auto turnContext = getTurnContext(componentId);
		if (turnContext == nullptr) {
			continue;
		}
		for (const auto turnTransport : session->getTurnTransports()) {
			auto *turnTransportContext = turnContext->getTransportContext(turnTransport);
			if (turnTransportContext == nullptr) {
				continue;
			}
			turnTransportContext->checkTurnAllocateTimeout(currentTime);
		}
	}
}

// Choose the default candidate for each componentID as defined in 4.1.4 of RFC5245.
void IceCheckList::chooseDefaultLocalCandidates() const {
	if (mState == State::Running) {
		const auto session = getSession();
		if (session == nullptr) {
			return;
		}
		for (const auto componentId : {ComponentId::Rtp, ComponentId::Rtcp}) {
			std::shared_ptr<IceCandidate> candidate = nullptr;

			const auto defaultRemoteCandidate = getDefaultRemoteCandidate(componentId);
			for (const auto type : session->getDefaultCandidatesTypes()) {
				if (defaultRemoteCandidate != nullptr) {
					// Choose a candidate with the same address family as the default remote candidate so that a default
					// candidate pair can be created
					candidate = findCandidate(mLocalCandidates, type, componentId,
					                          defaultRemoteCandidate->getTransportAddress().getFamily());
				} else {
					// Fallback to finding a candidate according to the preferred address family
					const auto inetCandidate = findCandidate(mLocalCandidates, type, componentId, AF_INET);
					const auto inet6Candidate = findCandidate(mLocalCandidates, type, componentId, AF_INET6);
					if ((inetCandidate != nullptr) &&
					    !((inet6Candidate != nullptr) && session->getDefaultCandidatesPreferIpv6())) {
						candidate = inetCandidate;
					} else {
						candidate = inet6Candidate;
					}
				}
				if (candidate != nullptr) {
					break;
				}
			}
			if (candidate != nullptr) {
				candidate->setDefault(true);
				if (session->isTurnEnabled()) {
					getTurnContext(componentId)
					    ->enableForcedRtpSendingViaRelay(candidate->getType() == IceCandidate::Type::Relayed);
				}
			}
		}
	}
}

void IceCheckList::collectGatheringRoundTripTimes() {
	mRtt = IceStunRequest::RoundTripTime();
	for (const auto &request : mStunRequests) {
		if (request->isGathering() && request->isResponded()) {
			for (const auto &rtt : request->getGatheringRoundTripTimes()) {
				mRtt << rtt;
			}
		}
	}
}

void IceCheckList::computeCandidateFoundation(const std::shared_ptr<IceCandidate> &candidate) {
	const auto it =
	    std::find_if(mLocalCandidates.begin(), mLocalCandidates.end(), [candidate](const auto &otherCandidate) {
		    return (candidate != otherCandidate) && candidate->getBase() && otherCandidate->getBase() &&
			       (candidate->getType() == otherCandidate->getType()) &&
			       (candidate->getTurnTransport() == otherCandidate->getTurnTransport()) &&
			       (candidate->getBase()->getTransportAddress().getIp() ==
			        otherCandidate->getBase()->getTransportAddress().getIp());
	    });
	if (it != mLocalCandidates.end()) {
		// We found a candidate that should have the same foundation, so copy it from this candidate.
		const auto &otherCandidate = *it;
		if (!otherCandidate->getFoundation().empty()) {
			candidate->setFoundation(otherCandidate->getFoundation());
			return;
		}
		// If the foundation of the other candidate is empty we need to assign a new one, so continue.
	}

	// No candidate that should have the same foundation has been found, assign a new one.
	std::ostringstream oss;
	oss << mFoundationGenerator;
	candidate->setFoundation(oss.str());
	mFoundationGenerator++;
}

void IceCheckList::computeCandidatesFoundations() {
	if (mState != State::Running) {
		return;
	}

	for (const auto &candidate : mLocalCandidates) {
		computeCandidateFoundation(candidate);
	}
}

void IceCheckList::computePairPriorities() {
	const auto session = getSession();
	if (session == nullptr) {
		return;
	}
	std::for_each(mPairs.begin(), mPairs.end(),
	              [session](const auto &pair) { pair->computePriority(session->getRole()); });
}

void IceCheckList::computePairsStates() const {
	// Compute pairs states according to 5.7.4 of RFC5245.
	for (const auto &foundation : mFoundations) {
		std::optional<ComponentId> componentId = std::nullopt;
		uint64_t priority = 0;
		std::shared_ptr<IceCandidatePair> foundPair = nullptr;
		for (const auto &pair : mCheckList) {
			if ((pair->getLocalCandidate()->getFoundation() == foundation.getLocal()) &&
			    (pair->getRemoteCandidate()->getFoundation() == foundation.getRemote()) &&
			    (!componentId ||
			     ((pair->getLocalCandidate()->getComponentId() < *componentId) && (pair->getPriority() > priority)))) {
				componentId = pair->getLocalCandidate()->getComponentId();
				priority = pair->getPriority();
				foundPair = pair;
			}
		}

		if (foundPair != nullptr) {
			foundPair->setState(IceCandidatePair::State::Waiting);
		}
	}
}

void IceCheckList::concludeWaitingFrozenAndInProgressPairs() {
	for (const auto &validCandidatePair : mValidList) {
		if (validCandidatePair->getValid()->isNominated()) {
			// Remove Waiting and Frozen pairs from mCheckList and mTriggeredChecksQueue
			for (auto it = mCheckList.begin(); it != mCheckList.end();) {
				const auto pair = *it;
				if (((pair->getState() == IceCandidatePair::State::Waiting) ||
				     (pair->getState() == IceCandidatePair::State::Frozen)) &&
				    (pair->getLocalCandidate()->getComponentId() ==
				     validCandidatePair->getValid()->getLocalCandidate()->getComponentId())) {
					it = mCheckList.erase(it);
				} else {
					++it;
				}
			}
			for (auto it = mTriggeredChecksQueue.begin(); it != mTriggeredChecksQueue.end();) {
				const auto pair = *it;
				if (((pair->getState() == IceCandidatePair::State::Waiting) ||
				     (pair->getState() == IceCandidatePair::State::Frozen)) &&
				    (pair->getLocalCandidate()->getComponentId() ==
				     validCandidatePair->getValid()->getLocalCandidate()->getComponentId())) {
					it = mTriggeredChecksQueue.erase(it);
				} else {
					++it;
				}
			}

			for (const auto &candidatePair : mCheckList) {
				if ((candidatePair->getState() == IceCandidatePair::State::InProgress) &&
				    (candidatePair->getLocalCandidate()->getComponentId() ==
				     validCandidatePair->getValid()->getLocalCandidate()->getComponentId()) &&
				    candidatePair->getPriority() < validCandidatePair->getValid()->getPriority()) {
					// Set the retransmission number to the max to stop retransmissions for this pair.
					candidatePair->mRetransmissions = kIceMaxRetransmissions;
				}
			}
		}
	}
}

// Conclude ICE processing as defined in 8.1 of RFC5245.
void IceCheckList::concludeProcessing(RtpSession *rtpSession, bool nominationDelayExpired) {
	const auto session = getSession();
	if ((session == nullptr) || (mState != State::Running)) {
		return;
	}

	if (session->getRole() == IceRole::Controlling) {
		performNominations(nominationDelayExpired);
	}

	concludeWaitingFrozenAndInProgressPairs();

	for (const auto componentId : mLocalComponentIds) {
		const auto it =
		    std::find_if(mValidList.begin(), mValidList.end(), [componentId](const auto &validCandidatePair) {
			    return validCandidatePair->getValid()->isNominated() &&
				       (validCandidatePair->getValid()->getLocalCandidate()->getComponentId() == componentId);
		    });
		if (it == mValidList.end()) {
			// This component ID is not present in the valid list, stop here.
			return;
		}
	}

	if ((mState == State::Completed) || (getNbLosingPairs() != 0)) {
		return;
	}

	setPhase(Phase::Completed);
	selectCandidates();
	BCTBX_SLOGM << "ice: Finished ICE check list [" << this << "] processing successfully!";
	dumpValidList();
	// Initialise keepalive time.
	mKeepAliveTime = std::chrono::steady_clock::now();
	// Stop all running transactions (since nomination is finished).
	stopRetransmissions();

	const auto rtpRemoteCandidate = getSelectedValidRemoteCandidateForRtp();
	const auto optionalRtcpRemoteCandidate = getSelectedValidRemoteCandidateForRtcp();
	if ((rtpRemoteCandidate == nullptr) || (optionalRtcpRemoteCandidate && (*optionalRtcpRemoteCandidate == nullptr))) {
		BCTBX_SLOGE << "Cannot get remote candidate for check list [" << this << "]";
	} else {
		// Switch the destination of the mediastream to the destination selected by ICE
		const std::shared_ptr<IceCandidate> rtcpRemoteCandidate =
		    optionalRtcpRemoteCandidate ? *optionalRtcpRemoteCandidate : rtpRemoteCandidate;
		rtp_session_set_remote_addr_full(rtpSession, rtpRemoteCandidate->getTransportAddress().getIp().c_str(),
		                                 rtpRemoteCandidate->getTransportAddress().getPort(),
		                                 rtcpRemoteCandidate->getTransportAddress().getIp().c_str(),
		                                 rtcpRemoteCandidate->getTransportAddress().getPort());
		auto rtpLocalCandidate = getSelectedValidLocalBaseCandidateForRtp();
		auto rtcpLocalCandidate = getSelectedValidLocalBaseCandidateForRtcp();
		if ((rtpLocalCandidate != nullptr) || (rtcpLocalCandidate != nullptr)) {
			// Switch the source of the mediastream to the source selected by ICE.
			rtp_session_use_local_addr(
			    rtpSession,
			    (rtpLocalCandidate == nullptr) ? "" : rtpLocalCandidate->getTransportAddress().getIp().c_str(),
			    (rtcpLocalCandidate == nullptr) ? "" : rtcpLocalCandidate->getTransportAddress().getIp().c_str(),
			    toOrtpTurnTransport((rtpLocalCandidate == nullptr) ? TurnTransport::Udp
				                                                   : rtpLocalCandidate->getTurnTransport()),
			    toOrtpTurnTransport((rtcpLocalCandidate == nullptr) ? TurnTransport::Udp
				                                                    : rtcpLocalCandidate->getTurnTransport()));
		}
		if (session->isTurnEnabled()) {
			rtpLocalCandidate = getSelectedValidLocalCandidateForRtp();
			if (rtpLocalCandidate != nullptr) {
				getTurnContext(ComponentId::Rtp)->enableForcedRtpSendingViaRelay(rtpLocalCandidate->isRelay());
				if (rtpLocalCandidate->isRelay()) {
					RtpTransport *rtpTransport = nullptr;
					rtp_session_get_transports(mRtpSession, &rtpTransport, nullptr);
					createTurnChannel(rtpTransport, rtpLocalCandidate->getTurnTransport(),
					                  getLocalSockAddr(mRtpSession, ComponentId::Rtp),
					                  rtpRemoteCandidate->getTransportAddress(), ComponentId::Rtp);
					deallocateUselessTurnCandidates(ComponentId::Rtp, rtpLocalCandidate->getTurnTransport());
				} else {
					deallocateTurnCandidates(ComponentId::Rtp);
				}
			}
			rtcpLocalCandidate = getSelectedValidLocalBaseCandidateForRtcp();
			if (rtcpLocalCandidate != nullptr) {
				getTurnContext(ComponentId::Rtcp)->enableForcedRtpSendingViaRelay(rtcpLocalCandidate->isRelay());
				if (rtcpLocalCandidate->isRelay() && optionalRtcpRemoteCandidate &&
				    (*optionalRtcpRemoteCandidate != nullptr)) {
					RtpTransport *rtpTransport = nullptr;
					rtp_session_get_transports(mRtpSession, nullptr, &rtpTransport);
					createTurnChannel(rtpTransport, rtcpLocalCandidate->getTurnTransport(),
					                  SockAddr(reinterpret_cast<struct sockaddr *>(&mRtpSession->rtcp.gs.loc_addr),
					                           mRtpSession->rtcp.gs.loc_addrlen),
					                  (*optionalRtcpRemoteCandidate)->getTransportAddress(), ComponentId::Rtcp);
					deallocateUselessTurnCandidates(ComponentId::Rtcp, rtcpLocalCandidate->getTurnTransport());
				} else {
					deallocateTurnCandidates(ComponentId::Rtcp);
					if (rtp_session_rtcp_mux_enabled(mRtpSession) != FALSE) {
						// If rtcp-mux is enabled, use the RTP turn context for the existing RTCP requests
						for (auto &request : mStunRequests) {
							if (request->getComponentId() == ComponentId::Rtcp) {
								request->setTurnContext(getTurnContext(ComponentId::Rtp));
							}
						}
					}
				}
			}
		}
	}

	// Notify the application of the successful processing.
	auto *event = ortp_event_new(ORTP_EVENT_ICE_CHECK_LIST_PROCESSING_FINISHED);
	ortp_event_get_data(event)->info.ice_processing_successful = TRUE;
	rtp_session_dispatch_event(rtpSession, event);
	session->notifyProcessingFinished();
}

// Construct a valid ICE candidate pair as defined in 7.1.3.2.2 of RFC5245.
std::shared_ptr<IceCandidatePair>
IceCheckList::constructValidPair(RtpSession *rtpSession,
                                 const std::shared_ptr<IceCandidate> &candidate,
                                 const std::shared_ptr<IceCandidatePair> &succeededPair) {
	const auto session = getSession();
	if (session == nullptr) {
		return nullptr;
	}
	std::shared_ptr<IceCandidatePair> candidatePair = nullptr;
	const auto itCandidatePair =
	    std::find_if(mCheckList.begin(), mCheckList.end(), [candidate, succeededPair](const auto &pair) {
		    return (*pair->getLocalCandidate() == *candidate) &&
			       (*pair->getRemoteCandidate() == *succeededPair->getRemoteCandidate());
	    });
	if (itCandidatePair == mCheckList.end()) {
		// The candidate pair is not a known candidate pair, compute its priority and add it to the valid list.
		candidatePair = IceCandidatePair::create(candidate, succeededPair->getRemoteCandidate(), session->getRole());
		mPairs.push_back(candidatePair);
	} else {
		// The candidate pair is already in the check list, add it to the valid list.
		candidatePair = *itCandidatePair;
	}

	const auto validCandidatePair = IceValidCandidatePair::create(candidatePair, succeededPair);
	const auto localAddressStr = candidatePair->getLocalCandidate()->getTransportAddress().asString();
	const auto remoteAddressStr = candidatePair->getRemoteCandidate()->getTransportAddress().asString();
	const auto itValidPair = std::find_if(mValidList.begin(), mValidList.end(), [validCandidatePair](const auto &pair) {
		return (*(pair->getValid()) == *(validCandidatePair->getValid())) &&
		       (*(pair->getGeneratedFrom()) == *(validCandidatePair->getGeneratedFrom()));
	});
	if (itValidPair == mValidList.end()) {
		if (candidatePair->isDefault()) {
			BCTBX_SLOGM << "ice: succeeded pair with the local default candidate.";
			// Notify the application that a pair using the default local candidate was verified, which is helpful to
			// know that stream should be now working.
			dispatchIceEvent(mRtpSession, ORTP_EVENT_ICE_CHECK_LIST_DEFAULT_CANDIDATE_VERIFIED);
		}
		mValidList.push_back(validCandidatePair);
		std::sort(mValidList.begin(), mValidList.end(), [](const auto &a, const auto &b) {
			return a->getValid()->getPriority() > b->getValid()->getPriority();
		});
		BCTBX_SLOGM << "ice: Added pair " << candidatePair.get() << " to the valid list: " << localAddressStr << ":"
		            << candidatePair->getLocalCandidate()->getTypeStr() << " --> " << remoteAddressStr << ":"
		            << candidatePair->getRemoteCandidate()->getTypeStr();
		const auto itLosingPair =
		    std::find_if(mLosingPairs.begin(), mLosingPairs.end(), [candidate, succeededPair](const auto &losingPair) {
			    return (losingPair->getLocalCandidate() == candidate) &&
				       (losingPair->getRemoteCandidate() == succeededPair->getRemoteCandidate());
		    });
		if (itLosingPair != mLosingPairs.end()) {
			mLosingPairs.erase(itLosingPair);
			// Select the losing pair that has just become a valid pair.
			setSelectedValidCandidatePair(validCandidatePair);
			if (session->getNbLosingPairs() == 0) {
				// Notify the application that the checks for losing pairs have completed. The answer can now be sent.
				setPhase(Phase::Completed);
				dispatchIceEvent(rtpSession, ORTP_EVENT_ICE_LOSING_PAIRS_COMPLETED, true);
			}
		}
		return candidatePair;
	}

	BCTBX_SLOGM << "ice: Pair already in the valid list: " << localAddressStr << ":"
	            << candidatePair->getLocalCandidate()->getTypeStr() << " --> " << remoteAddressStr << ":"
	            << candidatePair->getRemoteCandidate()->getTypeStr();
	return (*itValidPair)->getValid();
}

std::shared_ptr<IceTransaction> IceCheckList::createTransaction(const std::shared_ptr<IceCandidatePair> &candidatePair,
                                                                const StunTransactionId transactionId) {
	auto transaction = IceTransaction::create(candidatePair, transactionId);
	mTransactionList.push_front(transaction);
	return transaction;
}

void IceCheckList::createTurnChannel(RtpTransport *rtpTransport,
                                     const TurnTransport turnTransport,
                                     const SockAddr &localAddress,
                                     const IceTransportAddress &remoteTransportAddress,
                                     const ComponentId componentId) {
	const auto session = getSession();
	if ((session == nullptr) || !session->isTurnEnabled()) {
		return;
	}
	const auto turnContext = getTurnContext(componentId);
	auto *turnTransportContext = turnContext->getTransportContext(turnTransport);
	if (turnTransportContext == nullptr) {
		return;
	}
	const auto transportAddress = IceTransportAddress(localAddress);
	const auto request = IceStunRequest::create(componentId, turnContext, rtpTransport, turnTransport,
	                                            turnTransportContext->getServerSockAddr(), transportAddress,
	                                            StunMessage::Method::TurnChannelBind);
	if (request == nullptr) {
		return;
	}

	request->setPeerAddress(remoteTransportAddress.toStunAddress());
	request->setChannelNumber(StunMessage::kFirstChannelNumber | static_cast<uint16_t>(componentId));
	turnTransportContext->setChannelNumber(request->getChannelNumber());
	turnTransportContext->setState(TurnTransportContext::State::BindingChannel);
	request->programNextTransmission(std::chrono::steady_clock::now() + kIceDefaultRtoDuration);
	request->addTransaction(request->send());
	addStunRequest(request);
}

void IceCheckList::createTurnContexts() {
	mTurnContexts.try_emplace(ComponentId::Rtp, std::make_shared<TurnContext>(TurnContext::Type::Rtp, mRtpSession));
	mTurnContexts.try_emplace(ComponentId::Rtcp, std::make_shared<TurnContext>(TurnContext::Type::Rtcp, mRtpSession));
}

void IceCheckList::createTurnPermissions() {
	const auto session = getSession();
	if ((session == nullptr) || !session->isTurnEnabled()) {
		return;
	}

	for (const auto &remoteCandidate : mRemoteCandidates) {
		const auto localCandidate =
		    findCandidate(mLocalCandidates, IceCandidate::Type::Relayed, remoteCandidate->getComponentId(),
			              remoteCandidate->getTransportAddress().getFamily());
		if (localCandidate == nullptr) {
			BCTBX_SLOGM << "ice: No relay candidate to reach " << remoteCandidate->getTransportAddress().getIp()
			            << " for checklist [" << this << "]";
		} else {
			if (localCandidate->getBase() == nullptr) {
				BCTBX_SLOGE << "ice: Local relay candidate has no base!";
				continue;
			}

			RtpTransport *rtpTransport = getRtpTransport(mRtpSession, remoteCandidate->getComponentId());
			if (rtpTransport == nullptr) {
				BCTBX_SLOGE << "ice: No RTP transport";
				continue;
			}
			const auto turnTransport = localCandidate->getTurnTransport();
			auto turnContext = getTurnContext(remoteCandidate->getComponentId());
			const auto *turnTransportContext = turnContext->getTransportContext(turnTransport);
			if (turnTransportContext == nullptr) {
				continue;
			}

			StunAddress peerAddress = remoteCandidate->getTransportAddress().toStunAddress();
			peerAddress.setPort(0);
			auto request = IceStunRequest::create(remoteCandidate->getComponentId(), turnContext, rtpTransport,
			                                      turnTransport, turnTransportContext->getServerSockAddr(),
			                                      localCandidate->getBase()->getTransportAddress(),
			                                      StunMessage::Method::TurnCreatePermission);
			if (request == nullptr) {
				BCTBX_SLOGE << "ice: Could not build turn request for checklist [" << this << "]";
			} else {
				request->setPeerAddress(peerAddress);
				request->programNextTransmission(std::chrono::steady_clock::now() + kIceDefaultRtoDuration);
				request->addTransaction(request->send());
				addStunRequest(request);
			}
		}
	}
}

void IceCheckList::deallocateTurnCandidate(const ComponentId componentId, const TurnTransport turnTransport) {
	const auto session = getSession();
	if ((session == nullptr) || !session->isTurnEnabled()) {
		return;
	}
	const auto turnContext = getTurnContext(componentId);
	if (turnContext == nullptr) {
		return;
	}
	auto *turnTransportContext = turnContext->getTransportContext(turnTransport);
	if (turnTransportContext == nullptr) {
		return;
	}

	auto *rtpTransport = getRtpTransport(mRtpSession, componentId);
	if (rtpTransport == nullptr) {
		BCTBX_SLOGE << "ice: No RTP socket found for session [" << mRtpSession << "]";
		return;
	}

	if (turnTransportContext->getState() >= TurnTransportContext::State::AllocationCreated) {
		turnTransportContext->setLifetime(0);
		const auto transportAddress = IceTransportAddress(getLocalSockAddr(mRtpSession, componentId));
		BCTBX_SLOGM << "ice: Deallocate " << componentIdAsString(componentId) << " "
		            << turnTransportAsString(turnTransport) << " turn candidate";
		const auto request = IceStunRequest::create(componentId, turnContext, rtpTransport, turnTransport,
		                                            turnTransportContext->getServerSockAddr(), transportAddress,
		                                            StunMessage::Method::TurnRefresh);
		if (request != nullptr) {
			turnTransportContext->setState(TurnTransportContext::State::Deallocating);
			request->programNextTransmission(std::chrono::steady_clock::now() + kIceDefaultRtoDuration);
			request->addTransaction(request->send());
			addStunRequest(request);
		}
	}
}

void IceCheckList::deallocateTurnCandidates() {
	for (const auto componentId : {ComponentId::Rtp, ComponentId::Rtcp}) {
		deallocateTurnCandidates(componentId);
		auto *rtpTransport = getRtpTransport(mRtpSession, componentId);
		if (rtpTransport != nullptr) {
			meta_rtp_transport_set_endpoint(rtpTransport, nullptr); // Endpoint is later freed
		}
	}
}

void IceCheckList::deallocateTurnCandidates(ComponentId componentId) {
	const auto session = getSession();
	if (session == nullptr) {
		return;
	}

	const auto *rtpTransport = getRtpTransport(mRtpSession, componentId);
	if (rtpTransport == nullptr) {
		BCTBX_SLOGE << "ice: No " << componentIdAsString(componentId) << " socket found for session [" << mRtpSession
		            << "]";
		return;
	}

	for (const auto turnTransport : session->getTurnTransports()) {
		deallocateTurnCandidate(componentId, turnTransport);
	}
}

void IceCheckList::deallocateUselessTurnCandidates(ComponentId componentId, TurnTransport usedTurnTransport) {
	const auto session = getSession();
	if (session == nullptr) {
		return;
	}

	for (const auto turnTransport : session->getTurnTransports()) {
		if (turnTransport != usedTurnTransport) {
			deallocateTurnCandidate(componentId, turnTransport);
		}
	}
}

void IceCheckList::destroyTurnContexts() {
	deallocateTurnCandidates();
	for (auto it = mTurnContexts.begin(); it != mTurnContexts.end();) {
		it = mTurnContexts.erase(it);
	}
}

std::shared_ptr<IceCandidate>
IceCheckList::discoverPeerReflexiveCandidate(const std::shared_ptr<IceCandidatePair> &candidatePair,
                                             const std::shared_ptr<StunMessage> &msg) {
	const auto xorMappedAddress = msg->getXorMappedAddress().value();
	const auto transportAddress = IceTransportAddress(xorMappedAddress);
	std::shared_ptr<IceCandidate> candidate = nullptr;
	const auto itCandidate = std::find_if(mLocalCandidates.begin(), mLocalCandidates.end(),
	                                      [candidatePair, transportAddress](const auto &localCandidate) {
		                                      return (localCandidate->getComponentId() ==
											          candidatePair->getLocalCandidate()->getComponentId()) &&
											         (localCandidate->getTransportAddress() == transportAddress);
	                                      });
	if (itCandidate == mLocalCandidates.end()) {
		BCTBX_SLOGM << "ice: Discovered peer reflexive candidate " << transportAddress.asString() << " for componentID "
		            << static_cast<int>(candidatePair->getLocalCandidate()->getComponentId());
		// Add peer reflexive candidate to the local candidates list.
		candidate = addLocalCandidate(
		    IceCandidate::Type::PeerReflexive, transportAddress, candidatePair->getLocalCandidate()->getComponentId(),
		    candidatePair->getLocalCandidate()->getTurnTransport(), candidatePair->getLocalCandidate());
		computeCandidateFoundation(candidate);
	} else {
		candidate = *itCandidate;
	}
	return candidate;
}

void IceCheckList::eliminateRedundantCandidates() {
	if (mState != State::Running) {
		return;
	}

	std::set<std::shared_ptr<IceCandidate>> candidatesToRemove;

	for (const auto &candidate : mLocalCandidates) {
		const auto itOtherCandidate =
		    std::find_if(mLocalCandidates.begin(), mLocalCandidates.end(),
			             [candidate, &candidatesToRemove](const auto &otherCandidate) {
			                 return (std::find(candidatesToRemove.begin(), candidatesToRemove.end(), otherCandidate) ==
							         candidatesToRemove.end()) &&
							        (candidate != otherCandidate) &&
							        (candidate->getTransportAddress() == otherCandidate->getTransportAddress()) &&
							        (candidate->getBase() == otherCandidate->getBase());
		                 });
		if (itOtherCandidate != mLocalCandidates.end()) {
			const auto &otherCandidate = *itOtherCandidate;
			if (otherCandidate->getPriority() < candidate->getPriority()) {
				candidatesToRemove.insert(otherCandidate);
			} else {
				candidatesToRemove.insert(candidate);
			}
		}
	}

	for (const auto &candidate : candidatesToRemove) {
		mLocalCandidates.erase(std::find(mLocalCandidates.begin(), mLocalCandidates.end(), candidate));
	}
}

std::shared_ptr<IceTransaction> IceCheckList::findTransaction(const std::shared_ptr<IceCandidatePair> &candidatePair) {
	const auto it =
	    std::find_if(mTransactionList.begin(), mTransactionList.end(), [candidatePair](const auto &transaction) {
		    return (transaction->getPair() == candidatePair) && !transaction->isCanceled();
	    });
	if (it != mTransactionList.end()) {
		return *it;
	}
	return nullptr;
}

void IceCheckList::formCandidatePairs() {
	const auto session = getSession();
	if (session == nullptr) {
		return;
	}
	for (const auto &localCandidate : mLocalCandidates) {
		for (const auto &remoteCandidate : mRemoteCandidates) {
			if ((localCandidate->getComponentId() == remoteCandidate->getComponentId()) &&
			    (localCandidate->getTransportAddress().getFamily() ==
			     remoteCandidate->getTransportAddress().getFamily())) {
				const auto itCandidate =
				    std::find_if(mPairs.begin(), mPairs.end(), [localCandidate, remoteCandidate](const auto &pair) {
					    return (*pair->getLocalCandidate()->getEffectiveCandidate() == *localCandidate) &&
						       (*pair->getRemoteCandidate() == *remoteCandidate);
				    });
				if (itCandidate == mPairs.end()) {
					mPairs.push_back(IceCandidatePair::create(localCandidate, remoteCandidate, session->getRole(),
					                                          !session->isMessageIntegrityCheckEnabled()));
				}
			}
		}
	}
}

bool IceCheckList::gatherCandidates(size_t &checkListIndex) {
	if ((mRtpSession == nullptr) || !isGatheringNeeded()) {
		if (!isGatheringCandidates()) {
			BCTBX_SLOGM << "ice: candidate gathering skipped for rtp session [" << mRtpSession << "] with check list ["
			            << this << "] in state [" << getStateStr() << "]";
		}

		return isGatheringCandidates();
	}

	setPhase(Phase::GatheringCandidates);
	const auto currentTime = std::chrono::steady_clock::now();
	mGatheringStartTime = currentTime;

	gatherCandidates(ComponentId::Rtp,
	                 (checkListIndex == 0) ? (currentTime + kIceDefaultRtoDuration)
	                                       : (currentTime + std::chrono::duration_cast<std::chrono::milliseconds>(
	                                                            2 * checkListIndex * kIceDefaultTaDuration)),
	                 (checkListIndex == 0));
	if (isGatheringCandidates()) {
		gatherCandidates(ComponentId::Rtcp,
		                 currentTime + (2 * checkListIndex * kIceDefaultTaDuration) + kIceDefaultTaDuration);
	}

	checkListIndex++;

	return isGatheringCandidates();
}

void IceCheckList::gatherCandidates(const ComponentId componentId,
                                    const std::chrono::steady_clock::time_point nextTransmissionTime,
                                    bool sendRequest) {
	const auto session = getSession();
	auto *rtpTransport = getRtpTransport(mRtpSession, componentId);
	if ((componentId == ComponentId::Rtp) && (rtpTransport == nullptr)) {
		setPhase(Phase::Failed);
		return;
	}
	if ((componentId == ComponentId::Rtcp) &&
	    ((rtpTransport == nullptr) || (rtp_session_rtcp_mux_enabled(mRtpSession) == TRUE))) {
		BCTBX_SLOGM << "ice: No " << componentIdAsString(componentId) << " socket for session [" << mRtpSession << "]";
		return;
	}
	const auto turnContext = getTurnContext(componentId);
	if (session->isTurnEnabled()) {
		if (turnContext == nullptr) {
			setPhase(Phase::Failed);
			return;
		}

		// Define the RTP endpoint that will perform STUN encapsulation/decapsulation for TURN data
		meta_rtp_transport_set_endpoint(rtpTransport, turnContext->createEndpoint());

		// Start the TURN TCP/TLS client now if needed.
		// Candidates gathering is started on connection to the TURN server.
		turnContext->setServerAddresses(session->getStunServerSockAddrMap());
		turnContext->setTurnAllocateTimeout(session->getTurnAllocateTimeout());
		turnContext->simulateConnectionFailure(session->getNbSimulatedTurnServerConnectionFailures());
		turnContext->simulateLateAllocateResponse(session->getNbSimulatedLateTurnAllocateResponses());
		turnContext->connect([this, componentId, nextTransmissionTime, sendRequest](TurnTransport transport,
		                                                                            const SockAddr &serverSockAddr) {
			gatherCandidates(componentId, transport, serverSockAddr, nextTransmissionTime, sendRequest);
		});
	} else {
		// For STUN, start the gathering immediately.
		const auto optionalStunServer = session->getStunServerSockAddr(TurnTransport::Udp);
		if (optionalStunServer) {
			for (const auto transport : session->getTurnTransports()) {
				gatherCandidates(componentId, transport, optionalStunServer.value(), nextTransmissionTime, sendRequest);
			}
		}
	}
}

void IceCheckList::gatherCandidates(const ComponentId componentId,
                                    const TurnTransport turnTransport,
                                    const SockAddr &serverSockAddr,
                                    const std::chrono::steady_clock::time_point nextTransmissionTime,
                                    const bool sendRequest) {
	const auto session = getSession();
	const auto turnContext = getTurnContext(componentId);
	auto *rtpTransport = getRtpTransport(mRtpSession, componentId);

	const auto transportAddress = IceTransportAddress(getLocalSockAddr(mRtpSession, componentId));
	const auto request = IceStunRequest::create(
	    componentId, turnContext, rtpTransport, turnTransport, serverSockAddr, transportAddress,
	    session->isTurnEnabled() ? StunMessage::Method::TurnAllocate : StunMessage::Method::Binding);
	if (request == nullptr) {
		setPhase(Phase::Failed);
		return;
	}
	request->setGathering(true);
	request->programNextTransmission(nextTransmissionTime);
	if (session->isTurnEnabled()) {
		request->setRequestedAddressFamilies(session->getTurnRequestedAddressFamilies());
		TurnTransportContext *turnTransportContext = turnContext->getTransportContext(turnTransport);
		turnTransportContext->setState(TurnTransportContext::State::CreatingAllocation);
	}
	if (sendRequest) {
		request->addTransaction(request->send());
	}
	addStunRequest(request);
}

std::string IceCheckList::generateArbitraryFoundation() const {
	std::string foundation;
	std::list<std::shared_ptr<IceCandidate>>::const_iterator it;
	do {
		const uint64_t r =
		    (static_cast<uint64_t>(bctbx_random()) << 32) | (static_cast<uint64_t>(bctbx_random()) & 0xffffffff);
		std::ostringstream oss;
		oss << r;
		foundation = oss.str();
		it = std::find_if(mRemoteCandidates.begin(), mRemoteCandidates.end(),
		                  [foundation](const auto &candidate) { return (candidate->getFoundation() == foundation); });
	} while (it != mRemoteCandidates.end());
	return foundation;
}

std::shared_ptr<IceCandidate> IceCheckList::getDefaultRemoteCandidate(const ComponentId componentId) const {
	const auto it =
	    std::find_if(mRemoteCandidates.begin(), mRemoteCandidates.end(), [componentId](const auto &candidate) {
		    return (candidate->getComponentId() == componentId) && candidate->isDefault();
	    });
	if (it == mRemoteCandidates.end()) {
		return nullptr;
	}
	return *it;
}

std::shared_ptr<IceCandidate> IceCheckList::getSelectedCandidate(
    const ComponentId componentId,
    const std::function<std::shared_ptr<IceCandidate>(const std::shared_ptr<IceValidCandidatePair> &)>
        &getCandidateFromValidPair,
    const std::string &errorMessage) const {
	const auto &validCandidatePair = getSelectedValidCandidatePair(componentId);
	if (validCandidatePair == nullptr) {
		if (!errorMessage.empty()) {
			BCTBX_SLOGE << errorMessage;
		}
		return nullptr;
	}
	return getCandidateFromValidPair(validCandidatePair);
}

std::shared_ptr<IceValidCandidatePair>
IceCheckList::getSelectedValidCandidatePair(const ComponentId componentId) const {
	const auto it = std::find_if(mValidList.begin(), mValidList.end(), [componentId](const auto &validCandidatePair) {
		return (validCandidatePair->isSelected() &&
		        (validCandidatePair->getValid()->getLocalCandidate()->getComponentId() == componentId));
	});
	if (it == mValidList.end()) {
		return nullptr;
	}
	return *it;
}

std::shared_ptr<IceStunRequest> IceCheckList::getStunRequest(const StunTransactionId &transactionId) const {
	const auto it = std::find_if(mStunRequests.begin(), mStunRequests.end(), [transactionId](const auto &request) {
		return request->getTransaction(transactionId) != nullptr;
	});
	if (it == mStunRequests.end()) {
		return nullptr;
	}
	return *it;
}

[[nodiscard]] std::vector<std::shared_ptr<IceCandidatePair>> IceCheckList::getValidPairs() const {
	std::vector<std::shared_ptr<IceCandidatePair>> validPairs;

	for (const auto componentId : mLocalComponentIds) {
		const auto validPairsForComponentId = getValidPairs(componentId);
		validPairs.insert(validPairs.end(), validPairsForComponentId.begin(), validPairsForComponentId.end());
	}
	return validPairs;
}

[[nodiscard]] std::vector<std::shared_ptr<IceCandidatePair>>
IceCheckList::getValidPairs(const ComponentId componentId) const {
	std::vector<std::shared_ptr<IceCandidatePair>> validPairs;

	const auto it = std::find_if(mValidList.begin(), mValidList.end(), [componentId](const auto &validCandidatePair) {
		return validCandidatePair->getValid()->isNominated() &&
		       (validCandidatePair->getValid()->getLocalCandidate()->getComponentId() == componentId);
	});
	if (it != mValidList.end()) {
		const auto &validCandidatePair = *it;
		validPairs.push_back(validCandidatePair->getValid());
	}
	return validPairs;
}

void IceCheckList::giveUpUnusedGatheringConnections() const {
	const auto session = getSession();
	if (session == nullptr) {
		return;
	}

	for (const auto componentId : {ComponentId::Rtp, ComponentId::Rtcp}) {
		const auto turnContext = getTurnContext(componentId);
		if (turnContext == nullptr) {
			continue;
		}
		for (const auto turnTransport : session->getTurnTransports()) {
			auto *turnTransportContext = turnContext->getTransportContext(turnTransport);
			if (turnTransportContext == nullptr) {
				continue;
			}
			turnTransportContext->giveUpUnusedConnections();
		}
	}
}

void IceCheckList::handleReceivedBindingRequest(RtpSession *rtpSession,
                                                const OrtpEventData *eventData,
                                                const std::shared_ptr<StunMessage> &msg,
                                                const StunAddress &remoteAddress) {
	if (!checkReceivedBindingRequestAttributes(rtpSession, eventData, msg, remoteAddress) ||
	    !checkReceivedBindingRequestIntegrity(rtpSession, eventData, msg, remoteAddress) ||
	    !checkReceivedBindingRequestUsername(rtpSession, eventData, msg, remoteAddress) ||
	    !checkReceivedBindingRequestRoleConflict(rtpSession, eventData, msg, remoteAddress)) {
		return;
	}

	const auto transportAddress = IceTransportAddress(remoteAddress);
	auto peerReflexiveCandidate = learnPeerReflexiveCandidate(eventData, msg, transportAddress);
	auto candidatePair = triggerConnectivityCheckOnBindingRequest(eventData, peerReflexiveCandidate, transportAddress);
	if (candidatePair != nullptr) {
		updateNominatedFlagOnBindingRequest(msg, candidatePair);
	}
	sendBindingResponse(rtpSession, eventData, msg, remoteAddress);
	concludeProcessing(rtpSession, false);
}

void IceCheckList::handleReceivedBindingResponse(RtpSession *rtpSession,
                                                 const OrtpEventData *eventData,
                                                 const std::shared_ptr<StunMessage> &msg,
                                                 const StunAddress &remoteAddress) {
	if (isGatheringCandidates() &&
	    handleReceivedTurnAllocateSuccessResponse(rtpSession, eventData, msg, remoteAddress)) {
		return;
	}

	const auto transactionId = msg->getTransactionId();
	const auto transactionIdStr = transactionId.asString();
	const auto itTransaction =
	    std::find_if(mTransactionList.begin(), mTransactionList.end(),
		             [transactionId](const auto &transaction) { return transaction->getId() == transactionId; });
	if (itTransaction == mTransactionList.end()) {
		// We received an a binding response concerning an unknown binding request, ignore it...
		BCTBX_SLOGW << "ice: Received a binding response for an unknown transaction ID: " << transactionIdStr;
		return;
	}

	const auto &transaction = *itTransaction;
	if (transaction->isCanceled()) {
		// We received a binding response concerning a canceled binding request transaction
		BCTBX_SLOGM << "ice: Received a binding response for a canceled transaction ID: " << transactionIdStr;
		// It has to be processed anyway. According to 7.3.1.4 , cancelation just stops retransmission and do not
		// consider the lack of response as a failure.
	}

	const auto succeededPair = transaction->getPair();
	if (!checkReceivedBindingResponseAddresses(eventData, succeededPair, remoteAddress) ||
	    !checkReceivedBindingResponseAttributes(msg)) {
		return;
	}
	const auto candidate = discoverPeerReflexiveCandidate(succeededPair, msg);
	const auto validPair = constructValidPair(rtpSession, candidate, succeededPair);
	updatePairStatesOnBindingResponse(succeededPair);
	updateNominatedFlagOnBindingResponse(validPair, succeededPair);
	concludeProcessing(rtpSession, false);
}

void IceCheckList::handleReceivedErrorResponse(RtpSession *rtpSession,
                                               const OrtpEventData *eventData,
                                               const std::shared_ptr<StunMessage> &msg) {
	const auto session = getSession();
	if (session == nullptr) {
		return;
	}

	if (handleStunErrorResponse(eventData, msg)) {
		return;
	}

	const auto transactionId = msg->getTransactionId();
	const auto itTransaction =
	    std::find_if(mTransactionList.begin(), mTransactionList.end(),
		             [transactionId](const auto &transaction) { return transaction->getId() == transactionId; });
	if (itTransaction == mTransactionList.end()) {
		// We received an error response concerning an unknown binding request, ignore it...
		return;
	}

	const auto candidatePair = (*itTransaction)->getPair();
	const auto error = msg->getError();
	if (error && (error.value().getErrorCode() == StunError::Code::StunUnauthorized) &&
	    candidatePair->shouldRetryWithDummyMessageIntegrity()) {
		BCTBX_SLOGW << "ice pair [" << candidatePair.get()
		            << "], retry skipping message integrity for compatibility with older version";
		candidatePair->setRetryWithDummyMessageIntegrity(false);
		candidatePair->setUseDummyHmac(true);
		return;
	}

	candidatePair->setState(IceCandidatePair::State::Failed);
	BCTBX_SLOGM << "ice: Error response, set state to Failed for pair " << candidatePair.get() << ": "
	            << candidatePair->getLocalCandidate()->getTransportAddress().asString() << ":"
	            << candidatePair->getLocalCandidate()->getTypeStr() << " --> "
	            << candidatePair->getRemoteCandidate()->getTransportAddress().asString() << ":"
	            << candidatePair->getRemoteCandidate()->getTypeStr();

	if (error && (error.value().getErrorCode() == StunError::Code::IceRoleConflict)) {
		// Handle error 487 (Role Conflict) according to 7.1.3.1.
		switch (candidatePair->getRole()) {
			case IceRole::Controlling:
				BCTBX_SLOGM << "ice: Switch to the CONTROLLED role";
				session->setRole(IceRole::Controlled);
				break;
			case IceRole::Controlled:
				BCTBX_SLOGM << "ice: Switch to the CONTROLLING role";
				session->setRole(IceRole::Controlling);
				break;
		}

		// Set the state of the pair to Waiting and trigger a check.
		candidatePair->setState(IceCandidatePair::State::Waiting);
		queueTriggeredCheck(candidatePair);
	}

	concludeProcessing(rtpSession, false);
}

bool IceCheckList::handleReceivedTurnAllocateSuccessResponse(RtpSession *rtpSession,
                                                             const OrtpEventData *eventData,
                                                             const std::shared_ptr<StunMessage> &msg,
                                                             const StunAddress &remoteStunAddress) {
	const auto session = getSession();
	if (session == nullptr) {
		return false;
	}
	bool stunServerResponse = false;

	const auto transactionId = msg->getTransactionId();
	const auto request = getStunRequest(transactionId);
	if (request != nullptr) {
		const auto turnTransport = TurnContext::getTurnTransportFromMsg(eventData->packet);
		TurnTransportContext *turnTransportContext = nullptr;
		const auto optionalComponentId = getComponentIdFromEventData(eventData);
		if (!optionalComponentId) {
			return false;
		}
		const auto componentId = optionalComponentId.value();
		if (session->isTurnEnabled()) {
			const auto turnContext = getTurnContext(componentId);
			if (turnContext == nullptr) {
				return false;
			}
			turnTransportContext = turnContext->getTransportContext(turnTransport);
			if (turnTransportContext == nullptr) {
				return false;
			}
			const auto turnServerAddr =
			    turnTransportContext->findServerSockAddr([remoteStunAddress](const SockAddr &serverSockAddr) {
				    return remoteStunAddress == StunAddress(serverSockAddr.ipv6toIpv4());
			    });
			if (!turnServerAddr) {
				return false;
			}
		} else {
			if (remoteStunAddress != StunAddress(request->getServerSockAddr().ipv6toIpv4())) {
				return false;
			}
		}

		const auto [serverReflexiveStunAddress, relayStunAddresses] = parseStunResponse(msg);
		if (serverReflexiveStunAddress) {
			const auto recvAddr = SockAddr(&eventData->packet->recv_addr).ipv6toIpv4();
			const auto transportAddress = IceTransportAddress(recvAddr.asStructSockAddr(), recvAddr.getLen());
			auto itBaseCandidate = std::find_if(mLocalCandidates.begin(), mLocalCandidates.end(),
			                                    [componentId, transportAddress](const auto &candidate) {
				                                    return (candidate->getComponentId() == componentId) &&
													       (candidate->getTransportAddress() == transportAddress);
			                                    });
			if ((turnTransport == TurnTransport::Tcp) || (turnTransport == TurnTransport::Tls)) {
				// Fallback code for TCP/TLS, where recvAddr is not needed
				int family =
				    (serverReflexiveStunAddress.value().getFamily() == StunAddress::Family::IpV6) ? AF_INET6 : AF_INET;
				itBaseCandidate = std::find_if(mLocalCandidates.begin(), mLocalCandidates.end(),
				                               [componentId, family](const auto &candidate) {
					                               return (candidate->getType() == IceCandidate::Type::Host) &&
												          (candidate->getTurnTransport() == TurnTransport::Udp) &&
												          (candidate->getComponentId() == componentId) &&
												          (candidate->getTransportAddress().getFamily() == family);
				                               });
				if ((itBaseCandidate == mLocalCandidates.end()) && (family == AF_INET)) {
					// Handle NAT64 case where the local candidate is IPv6 but the reflexive candidate returned
					// by STUN is IPv4.
					itBaseCandidate = std::find_if(
					    mLocalCandidates.begin(), mLocalCandidates.end(), [componentId](const auto &candidate) {
						    return (candidate->getType() == IceCandidate::Type::Host) &&
							       (candidate->getTurnTransport() == TurnTransport::Udp) &&
							       (candidate->getComponentId() == componentId) &&
							       (candidate->getTransportAddress().getFamily() == AF_INET6);
					    });
				}
			}

			if (session->isTurnEnabled() &&
			    (turnTransportContext->getState() >= TurnTransportContext::State::AllocationCreated)) {
				// Allocation has already been created, probably with another TURN server.
				// Directly deallocate the new allocation.
				const auto deallocateTransportAddress = IceTransportAddress(getLocalSockAddr(mRtpSession, componentId));
				BCTBX_SLOGM << "ice: Deallocate useless " << componentIdAsString(componentId) << " "
				            << turnTransportAsString(turnTransport)
				            << " turn candidate, because we are already using an other one";
				const auto deallocateRequest = IceStunRequest::create(
				    componentId, getTurnContext(componentId), getRtpTransport(rtpSession, eventData), turnTransport,
				    request->getServerSockAddr(), deallocateTransportAddress, StunMessage::Method::TurnRefresh);
				if (deallocateRequest != nullptr) {
					deallocateRequest->setLifetime(0);
					deallocateRequest->addTransaction(deallocateRequest->send());
					addStunRequest(deallocateRequest);
				}
			} else {
				if (itBaseCandidate == mLocalCandidates.end()) {
					BCTBX_SLOGE << "Received allocate response through an unknown local interface.";
				} else {
					const auto &baseCandidate = *itBaseCandidate;
					const auto serverReflexiveTransportAddress =
					    IceTransportAddress(serverReflexiveStunAddress.value());
					if (serverReflexiveTransportAddress.getPort() != 0) {
						addLocalCandidate(IceCandidate::Type::ServerReflexive, serverReflexiveTransportAddress,
						                  componentId, turnTransport, baseCandidate);
						BCTBX_SLOGM << "ice: Add candidate obtained by STUN/TURN: "
						            << serverReflexiveTransportAddress.asString() << ":srflx";

						if (session->isTurnEnabled()) {
							request->getTurnContext()
							    ->getTransportContext(turnTransport)
							    ->mStatistics.nbSuccessfulAllocate++;
							scheduleTurnAllocationRefresh(componentId, turnTransport,
							                              msg->getLifetime() ? msg->getLifetime().value() : 0);
						}
						for (const auto &relayStunAddress : relayStunAddresses) {
							const auto relayTransportAddress = IceTransportAddress(relayStunAddress);
							if (relayTransportAddress.getPort() != 0) {
								if (session->isTurnEnabled()) {
									request->getTurnContext()
									    ->getTransportContext(turnTransport)
									    ->setAllocatedRelayAddress(relayStunAddress.getFamily(), relayStunAddress);
								}
								addLocalCandidate(IceCandidate::Type::Relayed, relayTransportAddress, componentId,
								                  turnTransport, baseCandidate);
								BCTBX_SLOGM
								    << "ice: Add candidate obtained by STUN/TURN: " << relayTransportAddress.asString()
								    << ":relay";
							}
						}
					}
				}
			}
			if (mPhase == Phase::GatheringCandidates) {
				request->setResponded(true);
			} else {
				removeStunRequest(request);
			}
			if (session->isTurnEnabled() &&
			    (turnTransportContext->getState() < TurnTransportContext::State::AllocationCreated)) {
				turnTransportContext->setState(TurnTransportContext::State::AllocationCreated);
				// We had a successful allocation with ServerSockAddr, so use this ServerSockAddr for the following
				// requests using this TURN transport context
				turnTransportContext->setServerSockAddr(request->getServerSockAddr());
				if (msg->getLifetime()) {
					turnTransportContext->setLifetime(msg->getLifetime().value());
				}
			}
		}
		stunServerResponse = true;
	}

	const auto hasGatheredCandidates = [this, session](ComponentId componentId) {
		const auto turnTransports = session->getTurnTransports();
		return std::all_of(
		    turnTransports.begin(), turnTransports.end(), [this, componentId](const auto &turnTransport) {
			    return std::any_of(mLocalCandidates.begin(), mLocalCandidates.end(),
				                   [componentId, turnTransport](const auto &candidate) {
				                       return (candidate->getComponentId() == componentId) &&
									          (candidate->getTurnTransport() == turnTransport) && !candidate->isHost();
			                       });
		    });
	};
	if (isGatheringCandidates() && hasGatheredCandidates(ComponentId::Rtp) &&
	    ((rtp_session_rtcp_mux_enabled(rtpSession) == TRUE) || hasGatheredCandidates(ComponentId::Rtcp))) {
		stopGathering();
		BCTBX_SLOGM << "ice: Finished candidates gathering for check list " << this;
		dumpCandidates();
		if (session->findCheckListGatheringCandidates() == nullptr) {
			session->setGatheringEndTs(eventData->ts);
			// Notify the application when there is no longer any check list gathering candidates.
			dispatchIceEvent(rtpSession, ORTP_EVENT_ICE_GATHERING_FINISHED, true);
		}
	}

	return stunServerResponse;
}

void IceCheckList::handleReceivedTurnChannelBindSuccessResponse(const OrtpEventData *eventData,
                                                                const std::shared_ptr<StunMessage> &msg) {
	const auto componentId = getComponentIdFromEventData(eventData);
	const auto transactionId = msg->getTransactionId();
	const auto request = getStunRequest(transactionId);
	if ((request == nullptr) || !componentId) {
		return;
	}

	const auto turnContext = getTurnContext(componentId.value());
	const auto turnTransport = TurnContext::getTurnTransportFromMsg(eventData->packet);
	auto *turnTransportContext = turnContext->getTransportContext(turnTransport);
	turnTransportContext->setState(TurnTransportContext::State::ChannelBound);
	removeStunRequest(request);
	scheduleTurnChannelBindRefresh(componentId.value(), turnTransport, request->getChannelNumber(),
	                               request->getPeerAddress());
}

void IceCheckList::handleReceivedTurnCreatePermissionSuccessResponse(const OrtpEventData *eventData,
                                                                     const std::shared_ptr<StunMessage> &msg) {
	const auto componentId = getComponentIdFromEventData(eventData);
	if (!componentId) {
		return;
	}
	const auto transactionId = msg->getTransactionId();
	const auto request = getStunRequest(transactionId);
	if (request == nullptr) {
		return;
	}

	const auto peerAddress = request->getPeerAddress();
	removeStunRequest(request);

	const auto turnTransport = TurnContext::getTurnTransportFromMsg(eventData->packet);
	const auto turnContext = getTurnContext(componentId.value());
	if (turnContext == nullptr) {
		BCTBX_SLOGW << "ice: no turn context while receiving refresh success response";
		return;
	}
	auto *turnTransportContext = turnContext->getTransportContext(turnTransport);
	turnTransportContext->allowPeerAddress(peerAddress);
	scheduleTurnPermissionRefresh(componentId.value(), turnTransport, peerAddress);
}

void IceCheckList::handleReceivedTurnRefreshSuccessResponse(const OrtpEventData *eventData,
                                                            const std::shared_ptr<StunMessage> &msg) {
	const auto componentId = getComponentIdFromEventData(eventData);
	if (!componentId) {
		return;
	}

	// First remove the now terminated STUN transaction
	const auto transactionId = msg->getTransactionId();
	const auto request = getStunRequest(transactionId);
	removeStunRequest(request);

	// Then Update related TURN context
	const auto turnContext = getTurnContext(componentId.value());
	if (turnContext == nullptr) {
		BCTBX_SLOGW << "ice: no turn context while receiving refresh success response";
		return;
	}

	const auto turnTransport = TurnContext::getTurnTransportFromMsg(eventData->packet);
	auto *turnTransportContext = turnContext->getTransportContext(turnTransport);
	if ((request != nullptr) && request->getLifetime() && (request->getLifetime() == 0)) {
		// TURN deallocation success for a TURN server that is not the one we chose to use.
		turnTransportContext->disconnectUnusedServer(request->getServerSockAddr());
		turnTransportContext->mStatistics.nbSuccessfulDeallocation++;
	} else if (turnTransportContext->getLifetime() == 0) {
		// TURN deallocation success
		turnTransportContext->setState(TurnTransportContext::State::Idle);
		turnTransportContext->mStatistics.nbSuccessfulDeallocation++;

		// Remove the RTP endpoint if it is no longer needed
		if (turnContext->allStatesAreIdle()) {
			auto *rtpTransport = getRtpTransport(mRtpSession, componentId.value());
			if (rtpTransport != nullptr) {
				meta_rtp_transport_set_endpoint(rtpTransport, nullptr); // Endpoint is later freed
			}
		}
	} else {
		scheduleTurnAllocationRefresh(componentId.value(), turnTransport,
		                              msg->getLifetime() ? msg->getLifetime().value() : 0);
		turnTransportContext->mStatistics.nbSuccessfulRefresh++;
	}
}

bool IceCheckList::handleStunErrorResponse(const OrtpEventData *eventData, const std::shared_ptr<StunMessage> &msg) {
	const auto session = getSession();
	if (session == nullptr) {
		return false;
	}

	const auto error = msg->getError();
	if (!error) {
		return false;
	}

	const auto transactionId = msg->getTransactionId();
	const auto request = getStunRequest(transactionId);
	if (request == nullptr) {
		return false;
	}

	const auto tryNextServer = [this, session, eventData, request]() {
		if (session->isTurnEnabled() && isGatheringCandidates()) {
			const auto componentId = getComponentIdFromEventData(eventData);
			if (componentId) {
				const auto turnContext = getTurnContext(componentId.value());
				if (turnContext != nullptr) {
					TurnTransportContext *turnTransportContext =
					    turnContext->getTransportContext(TurnContext::getTurnTransportFromMsg(eventData->packet));
					if (turnTransportContext != nullptr) {
						turnTransportContext->connectToNextServer();
					}
				}
			}
		}
		removeStunRequest(request);
	};

	switch (error->getErrorCode()) {
		case StunError::Code::StunUnauthorized:
			return handleStunUnauthorizedError(eventData, msg, session, request);
		case StunError::Code::StunStaleNonce:
			return handleStunStaleNonceError(eventData, msg, session, request);
		case StunError::Code::StunServerError:
		case StunError::Code::StunTryAlternate:
		case StunError::Code::TurnAllocationQuotaReached:
		case StunError::Code::TurnInsufficientCapacity:
		case StunError::Code::TurnForbidden:
			// On errors telling us the server won't be able to fulfill our needs, try immediately to connect to the
			// next available server
			tryNextServer();
			return true;
		case StunError::Code::TurnAddressFamilyNotSupported: {
			// RFC 8656 section 7.2 and 7.3:
			// If we requested multiple address families, the server MUST reply with 508 Insufficient Capacity if it
			// couldn't allocate any relay address, otherwise it replies with a Success response containing an
			// ADDRESS-ERROR-CODE attribute, which is not handled in this path.
			// If we requested a single address family, the server cannot fulfill our needs.
			// In any case, abandon the request, and try the next server.
			tryNextServer();
			return true;
		}
		default:
			return false;
	}
}

bool IceCheckList::handleStunUnauthorizedError(const OrtpEventData *eventData,
                                               const std::shared_ptr<StunMessage> &msg,
                                               const std::shared_ptr<IceSession> &session,
                                               const std::shared_ptr<IceStunRequest> &request) const {
	auto *stunAuthListener = session->getStunAuthListener();
	if (stunAuthListener == nullptr) {
		return false;
	}

	const auto componentId = getComponentIdFromEventData(eventData);
	if (!componentId) {
		return false;
	}

	const auto turnTransport = TurnContext::getTurnTransportFromMsg(eventData->packet);
	TurnTransportContext *turnTransportContext = nullptr;
	if (session->isTurnEnabled()) {
		const auto turnContext = getTurnContext(componentId.value());
		if (turnContext != nullptr) {
			turnTransportContext = turnContext->getTransportContext(turnTransport);
		}
	}

	const std::string realm = msg->getRealm() ? msg->getRealm().value() : "";
	const std::string nonce = msg->getNonce() ? msg->getNonce().value() : "";
	if ((turnTransportContext != nullptr) && turnTransportContext->getUsername() &&
	    turnTransportContext->getNonce(request->getServerSockAddr()) && !nonce.empty() &&
	    (turnTransportContext->getNonce(request->getServerSockAddr()).value() == nonce)) {
		// This is a 401 for a retransmitted unauthenticated request, the authenticated request has already been sent,
		// and sending another one with a new ID would get a 437 error.
		BCTBX_SLOGM << "ice: Ignoring duplicate 401 for TURN request";
		return false;
	}

	const auto authResponse = stunAuthListener->onStunAuthRequested(realm, nonce);
	if (authResponse.username.empty() || !session->isTurnEnabled()) {
		return false;
	}

	if (!realm.empty()) {
		turnTransportContext->setRealm(request->getServerSockAddr(), realm);
	}
	if (!nonce.empty()) {
		turnTransportContext->setNonce(request->getServerSockAddr(), nonce);
	}
	if (!authResponse.username.empty()) {
		turnTransportContext->setUsername(authResponse.username);
	}
	if (!authResponse.password.empty()) {
		turnTransportContext->setPassword(authResponse.password);
	}
	if (!authResponse.ha1.empty()) {
		turnTransportContext->setHa1(authResponse.ha1);
	}
	request->programNextTransmission(std::chrono::steady_clock::now() + kIceDefaultRtoDuration);
	request->addTransaction(request->sendTurnAllocateRequest());

	return true;
}

bool IceCheckList::handleStunStaleNonceError(const OrtpEventData *eventData,
                                             const std::shared_ptr<StunMessage> &msg,
                                             const std::shared_ptr<IceSession> &session,
                                             const std::shared_ptr<IceStunRequest> &request) const {
	const auto componentId = getComponentIdFromEventData(eventData);
	if (!componentId) {
		return false;
	}

	const auto turnTransport = TurnContext::getTurnTransportFromMsg(eventData->packet);
	TurnTransportContext *turnTransportContext = nullptr;
	if (session->isTurnEnabled()) {
		const auto turnContext = getTurnContext(componentId.value());
		if (turnContext != nullptr) {
			turnTransportContext = turnContext->getTransportContext(turnTransport);
		}
	}
	if (turnTransportContext == nullptr) {
		return false;
	}

	const auto nonce = msg->getNonce();
	if (!nonce) {
		return true;
	}
	BCTBX_SLOGM << "ice: TURN server sent 438 Stale Nonce, sending the request again with the new nonce";
	turnTransportContext->setNonce(request->getServerSockAddr(), nonce.value());
	const auto realm = msg->getRealm();
	if (realm) {
		turnTransportContext->setRealm(request->getServerSockAddr(), realm.value());
	}
	request->programNextTransmission(std::chrono::steady_clock::now() + kIceDefaultRtoDuration);
	request->addTransaction(request->send());
	return true;
}

bool IceCheckList::hasLocalComponentId(const ComponentId componentId) const {
	return std::find(mLocalComponentIds.begin(), mLocalComponentIds.end(), componentId) != mLocalComponentIds.end();
}

bool IceCheckList::isFrozen() const {
	return std::none_of(mCheckList.begin(), mCheckList.end(), [](const auto &candidatePair) {
		return (candidatePair->getState() != IceCandidatePair::State::Frozen);
	});
}

bool IceCheckList::isCandidatePairReferencedInValidList(const std::shared_ptr<IceCandidatePair> &candidatePair) const {
	return std::any_of(mValidList.begin(), mValidList.end(), [candidatePair](const auto &validCandidatePair) {
		return (validCandidatePair->getValid() == candidatePair) ||
		       (validCandidatePair->getGeneratedFrom() == candidatePair);
	});
}

std::shared_ptr<IceCandidate> IceCheckList::learnPeerReflexiveCandidate(const OrtpEventData *eventData,
                                                                        const std::shared_ptr<StunMessage> &msg,
                                                                        const IceTransportAddress &transportAddress) {
	const auto componentId = getComponentIdFromEventData(eventData);
	if (!componentId) {
		return nullptr;
	}

	const auto itRemoteCandidate = std::find_if(mRemoteCandidates.begin(), mRemoteCandidates.end(),
	                                            [componentId, transportAddress](const auto &candidate) {
		                                            return (candidate->getComponentId() == componentId) &&
													       (candidate->getTransportAddress() == transportAddress);
	                                            });
	if (itRemoteCandidate == mRemoteCandidates.end()) {
		BCTBX_SLOGM << "ice: Learned peer reflexive candidate " << transportAddress.getIp() << ":"
		            << transportAddress.getPort() << " for componentID " << componentIdAsString(componentId.value());
		// Add peer reflexive candidate to the remote candidates list.
		const auto foundation = generateArbitraryFoundation();
		return addRemoteCandidate(IceCandidate::Type::PeerReflexive, transportAddress, componentId.value(),
		                          msg->getPriority() ? msg->getPriority().value() : 0, foundation, false);
	}
	return nullptr;
}

std::shared_ptr<IceCandidatePair>
IceCheckList::lookupPossibleValidPair(const std::shared_ptr<IceCandidatePair> &candidatePair) const {
	for (const auto &validPair : mValidList) {
		if (validPair->getValid() == candidatePair) {
			return candidatePair;
		}
		if (validPair->getGeneratedFrom() == candidatePair) {
			BCTBX_SLOGM << "ice: Found the reflexive candidate corresponding to the candidate pair on which the "
			               "binding request was received.";
			return validPair->getValid();
		}
	}

	// Fallback: Match by transport address. Nomination semantics (RFC 8445 7.3.1.5) are about the address pair, not
	// about which candidatePair object represents it. This makes nomination robust if distinct pair objects ever
	// represent the same path.
	const auto doPairsMatchOnTransportAddresses = [](const auto &pair1, const auto &pair2) {
		return (pair1->getLocalCandidate()->getComponentId() == pair2->getLocalCandidate()->getComponentId()) &&
		       (pair1->getLocalCandidate()->getTransportAddress() ==
		        pair2->getLocalCandidate()->getTransportAddress()) &&
		       (pair1->getRemoteCandidate()->getComponentId() == pair2->getRemoteCandidate()->getComponentId()) &&
		       (pair1->getRemoteCandidate()->getTransportAddress() ==
		        pair2->getRemoteCandidate()->getTransportAddress());
	};
	for (const auto &validPair : mValidList) {
		if (doPairsMatchOnTransportAddresses(validPair->getValid(), candidatePair) ||
		    doPairsMatchOnTransportAddresses(validPair->getGeneratedFrom(), candidatePair)) {
			BCTBX_SLOGM << "ice: Matched valid pair for nomination by transport addresses.";
			return validPair->getValid();
		}
	}

	return nullptr;
}

void IceCheckList::nominate(const std::vector<std::shared_ptr<IceValidCandidatePair>> &bestValidCandidatePairs) {
	for (const auto &validCandidatePair : bestValidCandidatePairs) {
		if (!validCandidatePair->getGeneratedFrom()->hasUseCandidate()) {
			validCandidatePair->getGeneratedFrom()->setUseCandidate(true);
			queueTriggeredCheck(validCandidatePair->getGeneratedFrom());
		}
	}
	setPhase(Phase::Nominating);
}

void IceCheckList::pairCandidates() {
	if (mState != State::Running) {
		return;
	}

	setPhase(Phase::CheckingConnectivity);
	createTurnPermissions();
	BCTBX_SLOGM << "ice: connectivity checks are going to start for check list " << this;
	formCandidatePairs();
	pruneCandidatePairs();

	// Generate pair foundations list
	for (const auto &pair : mCheckList) {
		mFoundations.insert(
		    IcePairFoundation(pair->getLocalCandidate()->getFoundation(), pair->getRemoteCandidate()->getFoundation()));
	}
}

void IceCheckList::performNominations(const bool nominationDelayExpired) {
	if (mPhase == Phase::Nominating) {
		return;
	}

	std::vector<std::shared_ptr<IceValidCandidatePair>> bestValidCandidatePairs;
	bool concludable = true;
	bool needMoreTime = false;
	int nbNominationsToDo = 0;

	for (const auto componentId : mLocalComponentIds) {
		std::vector<std::shared_ptr<IceValidCandidatePair>> validCandidatePairs;
		std::copy_if(mValidList.begin(), mValidList.end(), std::back_inserter(validCandidatePairs),
		             [componentId](const auto &validCandidatePair) {
			             return validCandidatePair->getValid()->getLocalCandidate()->getComponentId() == componentId;
		             });
		if (validCandidatePairs.empty()) {
			BCTBX_SLOGM << "IceCheckList::performNominations(cl=" << this << "): no valid pairs yet for componentID "
			            << componentIdAsString(componentId);
			concludable = false;
			break;
		}
		std::sort(validCandidatePairs.begin(), validCandidatePairs.end(), [](const auto &a, const auto &b) {
			return a->getValid()->getPriority() > b->getValid()->getPriority();
		});
		// Normally the first element in the list is the best one to nominate. However if nomination is failing,
		// we'll nominate the next one and so one.
		std::shared_ptr<IceValidCandidatePair> validCandidatePair = nullptr;
		for (const auto &pair : validCandidatePairs) {
			validCandidatePair = pair;
			if (pair->getGeneratedFrom()->isNominationFailing()) {
				BCTBX_SLOGM << "IceCheckList::performNominations: a nominated pair is not responding";
			} else {
				break;
			}
		}
		if (validCandidatePair == nullptr) {
			BCTBX_SLOGW << "IceCheckList::performNominations(cl=" << this
			            << "): no more pair to nominate for componentID " << componentIdAsString(componentId);
		} else {
			if ((validCandidatePair->getGeneratedFrom()->getRemoteCandidate()->getType() ==
			     IceCandidate::Type::Relayed) ||
			    (validCandidatePair->getGeneratedFrom()->getLocalCandidate()->getType() ==
			     IceCandidate::Type::Relayed)) {
				needMoreTime = true;
			}
			bestValidCandidatePairs.push_back(validCandidatePair);
			if (!validCandidatePair->getGeneratedFrom()->hasUseCandidate()) {
				nbNominationsToDo++;
			}
		}
	}

	if (concludable && (nbNominationsToDo > 0)) {
		BCTBX_SLOGM << "IceCheckList::performNominations: check list is concludable";
		if (needMoreTime && !mNominationDelayStartTime) {
			BCTBX_SLOGM << "IceCheckList::performNominations(cl=" << this
			            << "): for a component, the best candidate is a relay one, let's wait a bit before performing "
			               "nomination";
			mNominationDelayStartTime = std::chrono::steady_clock::now();
		}
		if (nominationDelayExpired || !needMoreTime) {
			BCTBX_SLOGM << "IceCheckList::performNominations(cl=" << this
			            << "): nominating the best valid pair for each component";
			mNominationDelayStartTime = std::nullopt;
			nominate(bestValidCandidatePairs);
		}
	}
}

// Prune pairs according to 5.7.3 of RFC5245.
void IceCheckList::pruneCandidatePairs() {
	const auto session = getSession();
	if (session == nullptr) {
		return;
	}

	for_each(mPairs.begin(), mPairs.end(), [this](const auto &pair) {
		// Skip pairs referenced in the valid list.
		if (!isCandidatePairReferencedInValidList(pair)) {
			pair->replaceSrflxCandidateByBase();
		}
	});
	for (auto it = mPairs.begin(); it != mPairs.end();) {
		const auto pair = *it;
		if (isCandidatePairReferencedInValidList(pair)) {
			// Never prune a pair referenced in the valid list.
			++it;
		} else {
			const auto itOther = std::find_if(mPairs.begin(), mPairs.end(),
			                                  [pair](const auto &otherPair) { return *pair == *otherPair; });
			if (itOther == mPairs.end()) {
				++it;
			} else {
				const auto &otherPair = *itOther;
				if (otherPair->getPriority() > pair->getPriority()) {
					// Found duplicate with higher priority so prune current pair.
					it = mPairs.erase(it);
				} else {
					++it;
				}
			}
		}
	}

	// Create the check list
	mCheckList.clear();
	for_each(mPairs.begin(), mPairs.end(), [this](const auto &pair) { mCheckList.push_back(pair); });
	std::sort(mCheckList.begin(), mCheckList.end(),
	          [](const auto &a, const auto &b) { return a->getPriority() > b->getPriority(); });

	// Limit the number of connectivity checks
	const auto nbPairs = mCheckList.size();
	if (nbPairs > session->getMaxConnectivityChecks()) {
		mCheckList.resize(session->getMaxConnectivityChecks());
	}
}

void IceCheckList::queueTriggeredCheck(const std::shared_ptr<IceCandidatePair> &pair) {
	if (std::find(mTriggeredChecksQueue.begin(), mTriggeredChecksQueue.end(), pair) == mTriggeredChecksQueue.end()) {
		mTriggeredChecksQueue.push_back(pair);
	} else {
		// The pair is already in the triggered checks queue, do not add it again
	}
}

void IceCheckList::removeGatheringStunRequests() {
	for (auto it = mStunRequests.begin(); it != mStunRequests.end();) {
		const auto request = *it;
		if (request->isGathering() && request->isResponded()) {
			it = mStunRequests.erase(it);
		} else {
			++it;
		}
	}
}

void IceCheckList::removeRtcpCandidatePairs() {
	for (auto it = mPairs.begin(); it != mPairs.end();) {
		const auto pair = *it;
		if (pair->getLocalCandidate()->getComponentId() == ComponentId::Rtcp) {
			// Remove possible transaction using this pair
			removeTransactionUsingPair(pair);
			// Remove pair from triggered check queue
			const auto itTriggeredChecksQueue =
			    std::find(mTriggeredChecksQueue.begin(), mTriggeredChecksQueue.end(), pair);
			if (itTriggeredChecksQueue != mTriggeredChecksQueue.end()) {
				mTriggeredChecksQueue.erase(itTriggeredChecksQueue);
			}
			// Remove from losing pair
			const auto itLosingPair = std::find(mLosingPairs.begin(), mLosingPairs.end(), pair);
			if (itLosingPair != mLosingPairs.end()) {
				mLosingPairs.erase(itLosingPair);
			}
			it = mPairs.erase(it);
		} else {
			++it;
		}
	}
}

void IceCheckList::removeStunRequest(const std::shared_ptr<IceStunRequest> &request) {
	const auto it = std::find(mStunRequests.begin(), mStunRequests.end(), request);
	if (it != mStunRequests.end()) {
		mStunRequests.erase(it);
	}
}

void IceCheckList::removeTransactionUsingPair(const std::shared_ptr<IceCandidatePair> &pair) {
	for (auto it = mTransactionList.begin(); it != mTransactionList.end();) {
		if ((*it)->getPair() == pair) {
			it = mTransactionList.erase(it);
		} else {
			++it;
		}
	}
}

void IceCheckList::restart() {
	mRemoteCredentials = std::nullopt;
	rtp_session_use_local_addr(mRtpSession, "", "", toOrtpTurnTransport(TurnTransport::Udp),
	                           toOrtpTurnTransport(TurnTransport::Udp)); // Reset the sources of rtp_session
	mStunRequests.clear();
	mTransactionList.clear();
	mFoundations.clear();
	mRemoteComponentIds.clear();
	mValidList.clear();
	mCheckList.clear();
	mTriggeredChecksQueue.clear();
	mLosingPairs.clear();
	mPairs.clear();
	mRemoteCandidates.clear();
	mState = State::Running;
	mPhase = Phase::Initial;
	mMismatch = false;
	mTaTime = std::chrono::steady_clock::now();
	mKeepAliveTime = std::chrono::steady_clock::time_point();
	mGatheringStartTime = std::chrono::steady_clock::time_point();
	mNominationDelayStartTime = std::nullopt;
}

void IceCheckList::retransmitConnectivityChecks(const std::chrono::steady_clock::time_point currentTime,
                                                const RtpSession *rtpSession) {
	for (const auto &candidatePair : mCheckList) {
		if ((mPhase == Phase::Nominating) && !candidatePair->hasUseCandidate()) {
			// No need to retransmit anything during nomination
			return;
		}
		if ((candidatePair->getState() == IceCandidatePair::State::InProgress) &&
		    ((currentTime - candidatePair->getTransmissionTime()) >= candidatePair->getRto())) {
			sendBindingRequest(candidatePair, rtpSession);
		}
	}
}

void IceCheckList::scheduleTurnAllocationRefresh(const ComponentId componentId,
                                                 const TurnTransport turnTransport,
                                                 const uint32_t lifetime) {
	std::ignore = scheduleTurnRequest(componentId, turnTransport, StunMessage::Method::TurnRefresh,
	                                  std::chrono::milliseconds(static_cast<uint32_t>((lifetime * .9f) * 1000)),
	                                  std::chrono::seconds(7));
}

void IceCheckList::scheduleTurnChannelBindRefresh(const ComponentId componentId,
                                                  const TurnTransport turnTransport,
                                                  const uint16_t channelNumber,
                                                  const StunAddress &peerAddress) {
	// The shortTurnRefreshNextTransmission is specific to our unit tests and is empirical. This is not from any RFC.
	const auto request = scheduleTurnRequest(componentId, turnTransport, StunMessage::Method::TurnChannelBind,
	                                         std::chrono::minutes(9), std::chrono::seconds(7));
	if (request != nullptr) {
		request->setChannelNumber(channelNumber);
		request->setPeerAddress(peerAddress);
	}
}

void IceCheckList::scheduleTurnPermissionRefresh(const ComponentId componentId,
                                                 const TurnTransport turnTransport,
                                                 const StunAddress &peerAddress) {
	// The shortTurnRefreshNextTransmission is specific to our unit tests and is empirical. This is not from any RFC.
	const auto request = scheduleTurnRequest(componentId, turnTransport, StunMessage::Method::TurnCreatePermission,
	                                         std::chrono::minutes(4), std::chrono::seconds(7));
	if (request != nullptr) {
		request->setPeerAddress(peerAddress);
	}
}

std::shared_ptr<IceStunRequest>
IceCheckList::scheduleTurnRequest(const ComponentId componentId,
                                  const TurnTransport turnTransport,
                                  const StunMessage::Method method,
                                  const std::chrono::milliseconds nextTransmission,
                                  const std::chrono::milliseconds shortTurnRefreshNextTransmission) {
	const auto session = getSession();
	if (session == nullptr) {
		return nullptr;
	}
	const auto turnContext = getTurnContext(componentId);
	auto *rtpTransport = getRtpTransport(mRtpSession, componentId);
	const auto *stream = getOrtpStreamFromRtpSessionAndComponentId(mRtpSession, componentId);
	const auto *turnTransportContext = turnContext->getTransportContext(turnTransport);
	const auto transportAddress =
	    IceTransportAddress(reinterpret_cast<const struct sockaddr *>(&stream->loc_addr), stream->loc_addrlen);
	auto request = IceStunRequest::create(componentId, turnContext, rtpTransport, turnTransport,
	                                      turnTransportContext->getServerSockAddr(), transportAddress, method);
	if (request == nullptr) {
		return nullptr;
	}

	if (session->isShortTurnRefreshEnabled()) {
		request->programNextTransmission(std::chrono::steady_clock::now() + shortTurnRefreshNextTransmission);
	} else {
		request->programNextTransmission(std::chrono::steady_clock::now() + nextTransmission);
	}
	addStunRequest(request);
	return request;
}

void IceCheckList::selectCandidates() {
	if (mState != State::Completed) {
		return;
	}

	for_each(mValidList.begin(), mValidList.end(),
	         [](const auto &validCandidatePair) { validCandidatePair->setSelected(false); });
	for (const auto componentId : {ComponentId::Rtp, ComponentId::Rtcp}) {
		const auto it =
		    std::find_if(mValidList.begin(), mValidList.end(), [componentId](const auto &validCandidatePair) {
			    return validCandidatePair->getValid()->isNominated() &&
				       (validCandidatePair->getValid()->getLocalCandidate()->getComponentId() == componentId);
		    });
		if (it == mValidList.end()) {
			continue;
		}
		(*it)->setSelected(true);
	}
}

// Send a STUN binding request for ICE connectivity checks according to 7.1.2 of RFC5245.
void IceCheckList::sendBindingRequest(const std::shared_ptr<IceCandidatePair> &candidatePair,
                                      const RtpSession *rtpSession) {
	const auto session = getSession();
	if (session == nullptr) {
		return;
	}

	auto transaction = findTransaction(candidatePair);

	if (candidatePair->getState() == IceCandidatePair::State::InProgress) {
		if (transaction == nullptr) {
			BCTBX_SLOGE << "ice: No transaction found for InProgress pair";
			return;
		}
		// This is a retransmission: update the number of retransmissions, the retransmission timer value, and the
		// transmission time.
		candidatePair->incrementRetransmissions();
		if ((session->getRole() == IceRole::Controlling) && candidatePair->hasUseCandidate() &&
		    !candidatePair->isNominationFailing() &&
		    (candidatePair->getNbRetransmissions() > kIceMaxRetransmissionsForNominations)) {
			// The nomination process is abnormally long: possibly the nat association has been accidentally closed
			// by the media stream. Nominate an alternate pair if possible.
			candidatePair->setNomination(IceCandidatePair::Nomination::Failing);
			// Go back to the connectivity checking phase to force a new run of the nomination process
			setPhase(Phase::CheckingConnectivity);
			performNominations(false);
			// Despite we've started a new nomination, we continue the retransmissions for that pair, in case a
			// response is finally received.
		}

		if (candidatePair->getNbRetransmissions() > kIceMaxRetransmissions) {
			// Too much retransmissions, stop sending connectivity checks for this pair.
			candidatePair->setState(IceCandidatePair::State::Failed);
			return;
		}
		candidatePair->increaseRetransmissionTimer();
	}
	candidatePair->setTransmissionTime(std::chrono::steady_clock::now());

	auto *rtpTransport = getRtpTransport(rtpSession, candidatePair->getLocalCandidate()->getComponentId());
	const auto sourceStunAddress = candidatePair->getLocalCandidate()->getTransportAddress().toStunAddress();
	const auto destStunAddress = candidatePair->getRemoteCandidate()->getTransportAddress().toStunAddress();
	const auto msg = StunMessage::createStunBindingRequest();
	msg->setUsername((getRemoteCredentials() ? getRemoteCredentials()->getUfrag() : "") + ":" +
	                 getLocalCredentials().getUfrag());
	msg->setPassword(getRemoteCredentials() ? getRemoteCredentials()->getPwd().c_str() : "");
	msg->enableMessageIntegrity(true);
	msg->enableFingerprint(true);

	// Set the PRIORITY attribute as defined in 7.1.2.1 of RFC5245.
	msg->setPriority((candidatePair->getLocalCandidate()->getPriority() & 0x00ffffff) |
	                 (IceCandidate::getTypePreferenceValue(IceCandidate::Type::PeerReflexive) << 24));

	// Include the USE-CANDIDATE attribute if the pair is nominated and the agent has the controlling role, as
	// defined in 7.1.2.1 of RFC5245.
	if ((session->getRole() == IceRole::Controlling) && candidatePair->hasUseCandidate()) {
		msg->setUseCandidate(true);
	}

	// Include the ICE-CONTROLLING or ICE-CONTROLLED attribute depending on the role of the agent, as defined
	// in 7.1.2.2 of RFC5245.
	switch (session->getRole()) {
		case IceRole::Controlling:
			msg->setIceControlling(session->getTieBreaker());
			break;
		case IceRole::Controlled:
			msg->setIceControlled(session->getTieBreaker());
			break;
	}

	// Keep the same transaction ID for retransmission.
	if (candidatePair->getState() == IceCandidatePair::State::InProgress) {
		msg->setTransactionId(transaction->getId());
	} else {
		transaction = createTransaction(candidatePair, msg->getTransactionId());
	}

	// For backward compatibility
	msg->enableDummyMessageIntegrity(candidatePair->shouldUseDummyHmac());

	const auto stunRawMessage = msg->encode();
	const auto data = stunRawMessage->getData();
	if (!data.empty()) {
		const bool localIsRelay = candidatePair->getLocalCandidate()->getType() == IceCandidate::Type::Relayed;
		const bool remoteIsRelay = candidatePair->getRemoteCandidate()->getType() == IceCandidate::Type::Relayed;
		const bool notSendingBecauseOfForcedRelay = session->isForcedRelayEnabled() && !(localIsRelay || remoteIsRelay);
		std::ostringstream oss;
		if (candidatePair->getState() == IceCandidatePair::State::InProgress) {
			if (notSendingBecauseOfForcedRelay) {
				oss << "ice: Forced relay, do not retransmit (" << candidatePair->getNbRetransmissions() << ")";
			} else {
				oss << "ice: Retransmit (" << candidatePair->getNbRetransmissions() << ")";
			}
		} else {
			if (notSendingBecauseOfForcedRelay) {
				oss << "ice: Forced relay, do not send";
			} else {
				oss << "ice: Send";
			}
		}
		BCTBX_SLOGM << oss.str() << " binding request for " << candidatePair->getStateStr() << " pair "
		            << candidatePair.get() << ": "
		            << turnTransportAsString(candidatePair->getLocalCandidate()->getTurnTransport()) << " "
		            << candidatePair->getLocalCandidate()->getTransportAddress().asString() << ":"
		            << candidatePair->getLocalCandidate()->getTypeStr() << " --> "
		            << candidatePair->getRemoteCandidate()->getTransportAddress().asString() << ":"
		            << candidatePair->getRemoteCandidate()->getTypeStr() << " [" << transaction->getIdStr() << "]"
		            << (candidatePair->hasUseCandidate() ? " (use-candidate)" : "");

		if (!notSendingBecauseOfForcedRelay) {
			std::ignore = sendMessageToStunAddress(rtpTransport, candidatePair->getLocalCandidate()->getTurnTransport(),
			                                       reinterpret_cast<const char *>(data.data()), data.size(),
			                                       sourceStunAddress, destStunAddress);
		}

		if (candidatePair->getState() != IceCandidatePair::State::InProgress) {
			// First transmission of the request, initialize the retransmission timer.
			candidatePair->initializeRetransmissionTimer();
			// Save the role of the agent.
			candidatePair->setRole(session->getRole());
			// Change the state of the pair.
			candidatePair->setState(IceCandidatePair::State::InProgress);
		}
	}
}

void IceCheckList::sendBindingResponse(const RtpSession *rtpSession,
                                       const OrtpEventData *eventData,
                                       const std::shared_ptr<StunMessage> &msg,
                                       const StunAddress &remoteAddress) const {
	const auto session = getSession();
	if (session == nullptr) {
		return;
	}

	auto *const rtpTransport = getRtpTransport(rtpSession, eventData);
	if (rtpTransport == nullptr) {
		return;
	}

	const auto turnTransport = TurnContext::getTurnTransportFromMsg(eventData->packet);
	const auto transactionId = msg->getTransactionId();
	const auto optionalComponentId = getComponentIdFromEventData(eventData);
	if (!optionalComponentId) {
		return;
	}

	// Create the binding response, copying the transaction ID from the request.
	const auto response = StunMessage::createStunBindingSuccessResponse();
	response->setTransactionId(transactionId);
	response->enableMessageIntegrity(true);
	response->enableFingerprint(true);
	// For backward compatibility
	response->enableDummyMessageIntegrity(msg->hasDummyMessageIntegrity());

	// Add username for message integrity
	response->setUsername(session->getLocalCredentials().getUfrag() + ":" +
	                      (session->getRemoteCredentials() ? session->getRemoteCredentials()->getUfrag() : ""));
	if (msg->hasDummyMessageIntegrity() && !session->isMessageIntegrityCheckEnabled()) {
		// Legacy case, include username for backward compatibility
	} else {
		response->includeUsernameAttribute(false);
	}

	// Add password for message integrity
	response->setPassword(session->getLocalCredentials().getPwd());

	// Add the mapped address to the response.
	response->setXorMappedAddress(remoteAddress);

	const auto stunRawMessage = response->encode();
	const auto data = stunRawMessage->getData();
	if (!data.empty()) {
		const auto destAddress = remoteAddress.toSockAddr();
		const auto sourceAddress = SockAddr(&eventData->packet->recv_addr).ipv6toIpv4();
		BCTBX_SLOGM << "ice: Send binding response: " << sourceAddress.asString() << " --> " << destAddress.asString()
		            << " [" << transactionId.asString() << "]";
		std::ignore =
		    sendMessageToSocket(rtpTransport, turnTransport, reinterpret_cast<const char *>(data.data()), data.size(),
			                    sourceAddress.asStructSockAddr(), destAddress.asStructSockAddr(), destAddress.getLen());
	}
}

void IceCheckList::sendKeepAlivePackets(const RtpSession *rtpSession) const {
	if (mState == State::Completed) {
		for (const auto componentId : mLocalComponentIds) {
			const auto selectedValidCandidatePair = getSelectedValidCandidatePair(componentId);
			if (selectedValidCandidatePair != nullptr) {
				selectedValidCandidatePair->getValid()->sendIndication(rtpSession);
			}
		}
	} else if (mState == State::Running) {
		// Refresh pairs on the valid list, to keep them alive until conclusion
		const auto currentTime = std::chrono::steady_clock::now();
		for (const auto &validCandidatePair : mValidList) {
			validCandidatePair->checkKeepAlive(currentTime, rtpSession);
		}
	}
}

void IceCheckList::sendStunRequests() {
	const auto session = getSession();
	if (session == nullptr) {
		return;
	}

	for (auto it = mStunRequests.begin(); it != mStunRequests.end();) {
		const auto stunRequest = *it;
		const auto currentTime = std::chrono::steady_clock::now();
		if (stunRequest->isResponded() || (currentTime < stunRequest->getNextTransmissionTime())) {
			++it;
			continue;
		}
		if (((stunRequest->getTurnTransport() == TurnTransport::Tcp) ||
		     (stunRequest->getTurnTransport() == TurnTransport::Tls)) &&
		    (stunRequest->getNbTransactions() >= 1)) {
			// Perform retransmissions only for the UDP transport
			++it;
			continue;
		}
		if (stunRequest->getNbTransactions() < kIceMaxStunRequestRetransmissions) {
			std::shared_ptr<IceStunRequest::Transaction> transaction;
			stunRequest->programNextTransmission(currentTime + stunRequest->getRto());
			transaction = stunRequest->send();
			if (stunRequest->getNbTransactions() == 0) {
				// Add the transaction to the transaction list if it has not been done yet.
				// It will usually be the case the request is restarted.
				stunRequest->addTransaction(transaction);
			}
			if (transaction == nullptr) {
				it = mStunRequests.erase(it);
			} else {
				++it;
			}
		} else if (stunRequest->restartable()) {
			BCTBX_SLOGW << "ice: No answer from the TURN server after " << kIceMaxStunRequestRetransmissions
			            << " tries, starting the request again";
			stunRequest->restart();
			// Do not increment `it`, so that the new transaction for the request is sent immediately.
		} else {
			++it;
		}
	}
}

std::shared_ptr<IceCandidatePair> IceCheckList::sendTriggeredCheck(const RtpSession *rtpSession) {
	if (mTriggeredChecksQueue.empty()) {
		return nullptr;
	}

	auto candidatePair = mTriggeredChecksQueue.front();
	mTriggeredChecksQueue.pop_front();
	sendBindingRequest(candidatePair, rtpSession);
	return candidatePair;
}

void IceCheckList::setBaseForSrflxCandidates() {
	for_each(mLocalComponentIds.begin(), mLocalComponentIds.end(),
	         [this](const auto &componentId) { setBaseForSrflxCandidates(componentId); });
}

void IceCheckList::setBaseForSrflxCandidates(const ComponentId componentId) {
	for (const auto family : {AF_INET, AF_INET6}) {
		const auto it = std::find_if(mLocalCandidates.begin(), mLocalCandidates.end(),
		                             [componentId, family](const auto &candidate) {
			                             return (candidate->getType() == IceCandidate::Type::Host) &&
										        (candidate->getComponentId() == componentId) &&
										        (candidate->getTransportAddress().getFamily() == family);
		                             });
		if (it != mLocalCandidates.end()) {
			const auto &base = *it;
			for (const auto &candidate : mLocalCandidates) {
				if ((candidate->getType() == IceCandidate::Type::ServerReflexive) &&
				    (candidate->getBase() == nullptr) && (candidate->getComponentId() == base->getComponentId()) &&
				    (candidate->getTransportAddress().getFamily() == base->getTransportAddress().getFamily())) {
					candidate->setBase(base);
				}
			}
		}
	}
}

void IceCheckList::setPhase(Phase phase) {
	if (mPhase == phase) {
		return;
	}
	if (mPhase == Phase::Nominating) {
		// Stop nomination timeout when leaving the nominating phase
		mNominationDelayStartTime = std::nullopt;
	}

	mPhase = phase;
	switch (mPhase) {
		case Phase::Initial:
		case Phase::GatheringCandidates:
		case Phase::CandidatesGathered:
		case Phase::CheckingConnectivity:
		case Phase::Nominating:
			setState(State::Running);
			break;
		case Phase::Completed:
			setState(State::Completed);
			break;
		case Phase::Failed:
			setState(State::Failed);
			break;
	}
}

// This method sets the supplied validCandidatePair as selected, but insuring that the previously selected valid
// pair for that componentId is unselected.
void IceCheckList::setSelectedValidCandidatePair(
    const std::shared_ptr<IceValidCandidatePair> &validCandidatePair) const {
	for (const auto &pair : mValidList) {
		if (pair->isSelected() && (pair != validCandidatePair) &&
		    (pair->getValid()->getLocalCandidate()->getComponentId() ==
		     validCandidatePair->getValid()->getLocalCandidate()->getComponentId())) {
			pair->setSelected(false);
		}
	}
	validCandidatePair->setSelected(true);
}

void IceCheckList::setSession(const std::shared_ptr<IceSession> &session) {
	if (session == nullptr) {
		mSession.reset();
	} else {
		mSession = session;
	}
}

void IceCheckList::setTransactionResponseTime(const StunTransactionId &transactionId, const MSTimeSpec responseTime) {
	const auto it = std::find_if(mStunRequests.begin(), mStunRequests.end(), [&transactionId](const auto &request) {
		return request->getTransaction(transactionId) != nullptr;
	});
	if (it == mStunRequests.end()) {
		return;
	}
	(*it)->getTransaction(transactionId)->setResponseTime(responseTime);
}

void IceCheckList::stopGathering() {
	giveUpUnusedGatheringConnections();
	setPhase(Phase::CandidatesGathered);
	collectGatheringRoundTripTimes();
	removeGatheringStunRequests();
}

void IceCheckList::stopRetransmissions() {
	for (const auto &candidatePair : mCheckList) {
		if (candidatePair->getState() == IceCandidatePair::State::InProgress) {
			candidatePair->setState(IceCandidatePair::State::Failed);
			const auto it = std::find(mTriggeredChecksQueue.begin(), mTriggeredChecksQueue.end(), candidatePair);
			if (it != mTriggeredChecksQueue.end()) {
				mTriggeredChecksQueue.erase(it);
			}
		}
	}
}

// Trigger checks as defined in 7.2.1.4 of RFC5245.
std::shared_ptr<IceCandidatePair>
IceCheckList::triggerConnectivityCheckOnBindingRequest(const OrtpEventData *eventData,
                                                       const std::shared_ptr<IceCandidate> &peerReflexiveCandidate,
                                                       const IceTransportAddress &remoteTransportAddress) {
	const auto session = getSession();
	if (session == nullptr) {
		return nullptr;
	}

	const auto recvAddr = SockAddr(&eventData->packet->recv_addr).ipv6toIpv4();
	const auto localTransportAddress = IceTransportAddress(recvAddr.asStructSockAddr(), recvAddr.getLen());
	const auto itLocalCandidate =
	    std::find_if(mLocalCandidates.begin(), mLocalCandidates.end(), [localTransportAddress](const auto &candidate) {
		    return candidate->getTransportAddress() == localTransportAddress;
	    });
	if (itLocalCandidate == mLocalCandidates.end()) {
		BCTBX_SLOGE << "ice: Local candidate " << localTransportAddress.asString() << " not found!";
		return nullptr;
	}

	const auto &localCandidate = *itLocalCandidate;
	std::shared_ptr<IceCandidate> remoteCandidate = nullptr;
	if (peerReflexiveCandidate != nullptr) {
		remoteCandidate = peerReflexiveCandidate;
	} else {
		const auto itRemoteCandidate =
		    std::find_if(mRemoteCandidates.begin(), mRemoteCandidates.end(),
			             [remoteTransportAddress, localCandidate](const auto &candidate) {
			                 return (candidate->getComponentId() == localCandidate->getComponentId()) &&
							        (candidate->getTransportAddress() == remoteTransportAddress);
		                 });
		if (itRemoteCandidate == mRemoteCandidates.end()) {
			BCTBX_SLOGE << "ice: Remote candidate " << remoteTransportAddress.asString() << " not found!";
			return nullptr;
		}
		remoteCandidate = *itRemoteCandidate;
	}

	std::shared_ptr<IceCandidatePair> candidatePair = nullptr;
	auto itCandidatePair = std::find_if(mCheckList.begin(), mCheckList.end(),
	                                    [localCandidate, remoteCandidate](const auto &candidatePair) {
		                                    return (*candidatePair->getLocalCandidate() == *localCandidate) &&
											       (*candidatePair->getRemoteCandidate() == *remoteCandidate);
	                                    });
	if (itCandidatePair == mCheckList.end()) {
		// The pair is not in the check list yet.
		BCTBX_SLOGM << "ice: Add new candidate pair [" << localCandidate.get() << " - " << remoteCandidate.get()
		            << "] in the check list";
		// Check if the pair is in the list of pairs even if it is not in the check list.
		itCandidatePair =
		    std::find_if(mPairs.begin(), mPairs.end(), [localCandidate, remoteCandidate](const auto &candidatePair) {
			    return (*candidatePair->getLocalCandidate() == *localCandidate) &&
				       (*candidatePair->getRemoteCandidate() == *remoteCandidate);
		    });
		if (itCandidatePair == mPairs.end()) {
			candidatePair = IceCandidatePair::create(localCandidate, remoteCandidate, session->getRole());
			mPairs.push_back(candidatePair);
		} else {
			candidatePair = *itCandidatePair;
		}
		itCandidatePair = std::find(mCheckList.begin(), mCheckList.end(), candidatePair);
		if (itCandidatePair == mCheckList.end()) {
			mCheckList.push_back(candidatePair);
			std::sort(mCheckList.begin(), mCheckList.end(),
			          [](const auto &a, const auto &b) { return a->getPriority() > b->getPriority(); });
		}
		// Set the state of the pair to Waiting and trigger a check.
		candidatePair->setState(IceCandidatePair::State::Waiting);
		queueTriggeredCheck(candidatePair);
	} else {
		// The pair has been found in the check list.
		candidatePair = *itCandidatePair;
		switch (candidatePair->getState()) {
			case IceCandidatePair::State::Waiting:
			case IceCandidatePair::State::Frozen:
			case IceCandidatePair::State::Failed:
				candidatePair->setState(IceCandidatePair::State::Waiting);
				queueTriggeredCheck(candidatePair);
				break;
			case IceCandidatePair::State::InProgress:
				BCTBX_SLOGM << "ice: we are receiving a STUN request on pair " << candidatePair.get()
				            << ", for which an outgoing STUN transaction is running.";
				if (!candidatePair->hasCanceledTransaction()) {
					// Cancel the transaction, but this may happen only once
					const auto transaction = findTransaction(candidatePair);
					if (transaction != nullptr) {
						BCTBX_SLOGM << "ice: transaction is canceled, a new binding request sent.";
						transaction->cancel();
						// And queue a new triggered check
						candidatePair->setState(IceCandidatePair::State::Waiting);
						queueTriggeredCheck(candidatePair);
						candidatePair->setHasCanceledTransaction(true);
					}
				}
				break;
			case IceCandidatePair::State::Succeeded:
				// Nothing to be done.
				break;
		}
	}

	return candidatePair;
}

// Update the nominated flag of a candidate pair according to 7.2.1.5.
void IceCheckList::updateNominatedFlagOnBindingRequest(const std::shared_ptr<StunMessage> &msg,
                                                       const std::shared_ptr<IceCandidatePair> &candidatePair) const {
	const auto session = getSession();
	if (!msg->getUseCandidate() || (session == nullptr) || (session->getRole() == IceRole::Controlling)) {
		return;
	}

	const auto validPair = lookupPossibleValidPair(candidatePair);
	switch (candidatePair->getState()) {
		case IceCandidatePair::State::Succeeded:
			if (validPair == nullptr) {
				BCTBX_SLOGW << "ice: receiving a binding request with use-candidate flag on succeeded pair that is not "
				               "in the valid list.";
				candidatePair->setNomination(IceCandidatePair::Nomination::Nominated);
			} else {
				BCTBX_SLOGM << "ice: receiving a binding request with use-candidate flag on succeeded pair";
				validPair->setNomination(IceCandidatePair::Nomination::Nominated);
			}
			break;
		case IceCandidatePair::State::Waiting:
		case IceCandidatePair::State::Frozen:
		case IceCandidatePair::State::InProgress:
			// Normally valid should be null if go here
			BCTBX_SLOGM << "ice: receiving a binding request with nominated flag on non-succeeded pair";
			// We cannot accept the nomination immediately. We will wait for our pair to complete its bind requests,
			// and then the pair will be officially nominated
			candidatePair->setNomination(IceCandidatePair::Nomination::Pending);
			break;
		case IceCandidatePair::State::Failed:
			BCTBX_SLOGE
			    << "ice: receiving a binding request with nominated flag on failed pair. This should not happen.";
			break;
	}
}

// Update the nominated flag of a candidate pair according to 7.1.3.2.4.
void IceCheckList::updateNominatedFlagOnBindingResponse(const std::shared_ptr<IceCandidatePair> &validPair,
                                                        const std::shared_ptr<IceCandidatePair> &succeededPair) const {
	const auto session = getSession();
	if (session == nullptr) {
		return;
	}
	switch (session->getRole()) {
		case IceRole::Controlling:
			if (succeededPair->hasUseCandidate()) {
				validPair->setNomination(IceCandidatePair::Nomination::Nominated);
				// dumpValidList();
			}
			break;
		case IceRole::Controlled:
			if (succeededPair->isNominationPending()) {
				validPair->setNomination(IceCandidatePair::Nomination::Nominated);
			}
			break;
	}
}

// Update the pair states according to 7.1.3.2.3.
void IceCheckList::updatePairStatesOnBindingResponse(const std::shared_ptr<IceCandidatePair> &candidatePair) const {
	// Set the state of the pair that generated the check to Succeeded.
	candidatePair->setState(IceCandidatePair::State::Succeeded);

	// Change the state of all Frozen pairs with the same foundation to Waiting.
	for (const auto &pair : mCheckList) {
		if ((pair != candidatePair) && (pair->getState() == IceCandidatePair::State::Frozen) &&
		    (pair->getLocalCandidate()->getFoundation() == candidatePair->getLocalCandidate()->getFoundation()) &&
		    (pair->getRemoteCandidate()->getFoundation() == candidatePair->getRemoteCandidate()->getFoundation())) {
			BCTBX_SLOGM << "ice: Change state of pair " << pair.get() << " from Frozen to Waiting";
			pair->setState(IceCandidatePair::State::Waiting);
		}
	}
}

std::shared_ptr<IceCandidate> IceCheckList::addCandidate(
    const IceCandidate::Type type,
    const IceTransportAddress &transportAddress,
    const ComponentId componentId,
    const TurnTransport turnTransport,
    std::list<std::shared_ptr<IceCandidate>> &candidatesList,
    std::set<ComponentId> &componentIdsList,
    const std::function<void(const std::shared_ptr<IceCandidate> &)> &setIceCandidateProperties) {
	if (candidatesList.size() >= kIceMaxNbCandidates) {
		BCTBX_SLOGE << "ice: Candidate list limited to " << kIceMaxNbCandidates << " candidates";
		return nullptr;
	}

	auto candidate = IceCandidate::create(type, transportAddress, componentId, turnTransport);
	setIceCandidateProperties(candidate);

	const auto it = std::find_if(candidatesList.begin(), candidatesList.end(),
	                             [candidate](const auto &otherCandidate) { return *candidate == *otherCandidate; });
	if (it != candidatesList.end()) {
		// This candidate is already in the list, do not add it again
		return nullptr;
	}

	componentIdsList.insert(candidate->getComponentId());
	candidatesList.push_back(candidate);

	return candidate;
}

void IceCheckList::dispatchIceEvent(RtpSession *rtpSession,
                                    const OrtpEventType eventType,
                                    const std::optional<bool> iceProcessingSuccessful) {
	auto *event = ortp_event_new(eventType);
	if (iceProcessingSuccessful) {
		ortp_event_get_data(event)->info.ice_processing_successful = iceProcessingSuccessful ? TRUE : FALSE;
	}
	rtp_session_dispatch_event(rtpSession, event);
}

std::shared_ptr<IceCandidate> IceCheckList::findCandidate(const std::list<std::shared_ptr<IceCandidate>> &candidates,
                                                          const IceCandidate::Type type,
                                                          const ComponentId componentId,
                                                          int family) {
	const auto itInet =
	    std::find_if(candidates.begin(), candidates.end(), [type, componentId, family](const auto &candidate) {
		    return (candidate->getType() == type) && (candidate->getComponentId() == componentId) &&
			       (candidate->getTransportAddress().getFamily() == family);
	    });
	return (itInet == candidates.end()) ? nullptr : *itInet;
}

std::pair<std::optional<StunAddress>, std::set<StunAddress>>
IceCheckList::parseStunResponse(const std::shared_ptr<StunMessage> &msg) {
	std::pair<std::optional<StunAddress>, std::set<StunAddress>> result = {std::nullopt, {}};
	const auto addressError = msg->getAddressError();
	if (addressError) {
		BCTBX_SLOGW << "ice: TURN address error: " << stunAddressErrorAsString(*addressError) << " - "
		            << addressError->getReason();
	}
	result.first = msg->getXorMappedAddress();
	if (result.first == std::nullopt) {
		result.first = msg->getMappedAddress();
	}
	if (result.first == std::nullopt) {
		return result;
	}
	result.second = msg->getXorRelayedAddresses();
	return result;
}

} // namespace mediastreamer::nat
