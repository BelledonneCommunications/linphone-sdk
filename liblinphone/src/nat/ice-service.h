/*
 * Copyright (c) 2010-2026 Belledonne Communications SARL.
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

#pragma once

#include <memory>

#include "mediastreamer2/ice-session.h"

#include "conference/session/call-session.h"
#include "conference/session/media-description-renderer.h"
#include "nat/nat-policy.h"
#include "utils/if-addrs.h"

LINPHONE_BEGIN_NAMESPACE

class StreamsGroup;
class MediaSessionPrivate;
class IceServiceListener;

class IceService : public MediaDescriptionRenderer {
public:
	enum class GatheringStatus {
		InProgress, // STUN gathering is started
		Done,  // No STUN gathering is started, but it's ok to proceed with ICE anyway (with local candidates only or
		       // because STUN gathering was already done before)
		Error, // No gathering started and something went wrong with local candidates. There is no way to start the ICE
		       // session.
	};

	explicit IceService(StreamsGroup &sg);
	~IceService() override;

	[[nodiscard]] bool isActive() const;

	/* Returns true if ICE has completed successfully. */
	[[nodiscard]] bool hasCompleted() const;

	/* Returns true if ICE is running. */
	[[nodiscard]] bool isRunning() const;

	/* Returns true if ICE has finished with the checklists processing, even if it has failed for some of the
	 * checklist.*/
	[[nodiscard]] bool hasCompletedCheckList() const;

	[[nodiscard]] bool isControlling() const;

	/* The ICE restart procedure as in RFC */
	void restartSession(mediastreamer::nat::IceRole role) const;

	/* Called after a network connectivity change, to restart ICE from the beginning.*/
	void resetSession() const;

	/* Returns true if the incoming offer requires a defered response, due to check-list(s) not yet completed.*/
	[[nodiscard]] bool reinviteNeedsDeferedResponse(const std::shared_ptr<SalMediaDescription> &remoteMd) const;

	void createStreams(const OfferAnswerContext &params);
	/**
	 * Called by the StreamsGroup when the local media description must be filled with ICE parameters.
	 *
	 */
	void fillLocalMediaDescription(OfferAnswerContext &ctx) override;
	/*
	 * Prepare to run.
	 * Returns true if operation is in progress, in which case StreamsGroup::finishPrepare() is to be called
	 * when operation has finally completed.
	 * Returns false is the prepare step is synchronously done.
	 */
	bool prepare() override;
	/*
	 * Prepare stage is finishing.
	 * Called by StreamsGroup's own finishPrepare() method.
	 *
	 */
	void finishPrepare() override;
	/*
	 * Render the streams according to offer answer context.
	 */
	void render(const OfferAnswerContext &ctx, CallSession::State targetState) override;
	/*
	 * Called to notify that the session is confirmed (corresponding to SIP ACK).
	 */
	void sessionConfirmed(const OfferAnswerContext &ctx) override;
	/*
	 * Stop rendering streams.
	 */
	void stop() override;
	/*
	 * Release engine's resource, pending object destruction.
	 */
	void finish() override;

	/*
	 * Set the listener to get notified of major ICE events. Used by the MediaSession to perform required signaling
	 * operations.
	 */
	void setListener(IceServiceListener *listener);

	/*
	 * Called by streams (who receive oRTP events) to notify ICE related events to the IceService.
	 * Ideally the IceService should place its own listener to these ortp events, but well oRTP is C and has to be
	 * simple.
	 */
	void handleIceEvent(const OrtpEvent *ev);

	/**
	 * used by non-regression tests only.
	 */
	[[nodiscard]] const std::shared_ptr<mediastreamer::nat::IceSession> &getSession() const {
		return mIceSession;
	}
	/**
	 * Check that the host has the "local network permission".
	 * This is useful for iOS. If not, ICE cannot be used because the socket API will refuse to send packets to a local
	 * address. In addition the source address specification (with sendmsg()/recvmsg() and control data block) does not
	 * work.
	 */
	[[nodiscard]] static bool hasLocalNetworkPermission(const std::list<std::string> &localAddrs);
	[[nodiscard]] static bool hasLocalNetworkPermission(const std::list<std::string> &localAddrs,
	                                                    const IfAddrs::NetworkSnapshot &snapshot);
	[[nodiscard]] static bool hasLocalNetworkPermission();

	struct LocalNetworkPermissionCheckPlan {
		bool assumeGranted = false;       /* Do not run the self-test, assume the permission is granted. */
		std::list<std::string> addresses; /* Addresses to run the self-test with, in order. */
	};
	/**
	 * Decides which local addresses the iOS local network permission self-test uses: the first IPv4 then the first
	 * IPv6 address, as before, except that for a family whose default route goes through a VPN interface the first
	 * address of that family that is not on a VPN interface is used instead, since sending to the VPN address does
	 * not come back whatever the permission. The permission is assumed granted only when no address can be checked.
	 * Pure function.
	 */
	[[nodiscard]] LINPHONE_PUBLIC static LocalNetworkPermissionCheckPlan
	planLocalNetworkPermissionCheck(const std::list<std::string> &localAddrs, const IfAddrs::NetworkSnapshot &snapshot);

private:
	[[nodiscard]] static bool checkLocalNetworkPermission(const std::string &localAddr);
	static void restrictHostCandidatesToVpn(std::list<std::string> &localAddrs,
	                                        const std::list<IfAddrs::VpnRoute> &vpnRoutes,
	                                        const std::string &mediaLocalIp);
	[[nodiscard]] static bool iceFoundInMediaDescription(const std::shared_ptr<SalMediaDescription> &md);
	[[nodiscard]] static bool hasRelayCandidates(const SalMediaDescription &md);
	static void getIceDefaultAddrAndPort(uint16_t componentID,
	                                     const std::shared_ptr<SalMediaDescription> &md,
	                                     const SalStreamDescription &stream,
	                                     std::string &addr,
	                                     int &port);
	[[nodiscard]] static const struct addrinfo *getIcePreferredStunServerAddrinfo(const struct addrinfo *ai);

	[[nodiscard]] std::map<mediastreamer::nat::TurnTransport, std::list<mediastreamer::nat::SockAddr>>
	getStunServerSockAddrMap(const std::map<mediastreamer::nat::TurnTransport, const struct addrinfo *> &aiMap) const;
	[[nodiscard]] MediaSessionPrivate &getMediaSessionPrivate() const;
	[[nodiscard]] LinphoneCore *getCCore() const;
	void updateLocalMediaDescriptionFromIce(std::shared_ptr<SalMediaDescription> &desc) const;
	void clearUnusedIceCandidates(const std::shared_ptr<SalMediaDescription> &localDesc,
	                              const std::shared_ptr<SalMediaDescription> &remoteDesc,
	                              bool localIsOfferer) const;
	[[nodiscard]] bool checkForIceRestartAndSetRemoteCredentials(const std::shared_ptr<SalMediaDescription> &md,
	                                                             bool isOffer) const;
	void createIceCheckListsAndParseIceAttributes(const std::shared_ptr<SalMediaDescription> &md,
	                                              bool iceRestarted) const;
	void updateFromRemoteMediaDescription(const std::shared_ptr<SalMediaDescription> &localDesc,
	                                      const std::shared_ptr<SalMediaDescription> &remoteDesc,
	                                      bool isOffer);
	bool needIceGathering();
	void gatheringFinished();
	void deleteSession();
	void checkSession(mediastreamer::nat::IceRole role, bool preferIpv6DefaultCandidates);
	[[nodiscard]] GatheringStatus gatherIceCandidates();
	[[nodiscard]] GatheringStatus gatherSflrxIceCandidates(
	    const std::map<mediastreamer::nat::TurnTransport, const struct addrinfo *> &stunServerAiMap);
	[[nodiscard]] int gatherLocalCandidates() const;
	void addPredefinedSflrxCandidates(const std::shared_ptr<NatPolicy> &natPolicy) const;
	void chooseDefaultCandidates(const OfferAnswerContext &ctx) const;
	void notifyEndOfPrepare();

	StreamsGroup &mStreamsGroup;
	std::shared_ptr<mediastreamer::nat::IceSession> mIceSession;
	IceServiceListener *mListener = nullptr;
	NatPolicy::AsyncHandle mAsyncStunResolverHandle{};
	GatheringStatus mSflrxGatheringStatus = GatheringStatus::Done;
	bool mGatheringFinished = false;
	bool mAllowLateIce = false;
	bool mDontDefaultToStunCandidates = false;
	bool mRestrictHostCandidatesToVpn = true;
	bool mEnableIntegrityCheck = true;
	bool mIceWasDisabled = false; // Remember that at some point ICE was disabled by an incoming offer or answer.
	bool mInsideGatherIceCandidates{};
};

class LINPHONE_INTERNAL_PUBLIC IceServiceListener {
public:
	virtual void onGatheringFinished(IceService &service) = 0;
	virtual void onIceCompleted(IceService &service) = 0;
	virtual void onLosingPairsCompleted(IceService &service) = 0;
	virtual void onIceRestartNeeded(IceService &service) = 0;
	virtual ~IceServiceListener() = default;
};

LINPHONE_END_NAMESPACE
