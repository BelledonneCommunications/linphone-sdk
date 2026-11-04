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

#ifndef _L_LOCAL_CONFERENCE_H_
#define _L_LOCAL_CONFERENCE_H_

#include <list>

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "conference/conference.h"
#include "conference/session/media-session.h"

// =============================================================================

LINPHONE_BEGIN_NAMESPACE

class ServerConferenceEventHandler;
class EventSubscribe;
class EventPublish;

class LINPHONE_PUBLIC ServerConference : public Conference, public CoreListener {
	friend ServerChatRoom;

public:
	static constexpr int kConfIdLength = 32;

	ServerConference(const std::shared_ptr<Core> &core,
	                 std::shared_ptr<CallSessionListener> listener,
	                 const std::shared_ptr<ConferenceParams> params);
	virtual ~ServerConference();

	std::optional<std::reference_wrapper<const std::shared_ptr<Address>>>
	getLocalAddress(const std::shared_ptr<Address> &peer) const override;

	int inviteAddresses(const std::list<std::shared_ptr<Address>> &addresses,
	                    const MediaSessionParams *params) override;
	bool dialoutAddresses(const std::list<std::shared_ptr<Address>> &addressList) override;
	bool dialoutAddresses(const std::list<std::shared_ptr<Address>> &addressList,
	                      const std::shared_ptr<CallSession> &referer);
	void inviteDevice(const std::shared_ptr<ParticipantDevice> &device);
	void byeDevice(const std::shared_ptr<ParticipantDevice> &device);
	void byeDevices(const std::list<std::shared_ptr<ParticipantDevice>> &devices);

	std::shared_ptr<Participant> addParticipantToList(const std::shared_ptr<Address> &participantAddress);
	void resumeParticipant(const std::shared_ptr<Participant> &participant);

	int getParticipantCount() const override;

	bool addParticipants(const std::list<std::shared_ptr<Call>> &call) override;
	bool addParticipants(const std::list<std::shared_ptr<Address>> &addresses) override;
	bool addParticipant(const std::shared_ptr<Call> call) override;
	bool addParticipant(const std::shared_ptr<ParticipantInfo> &info) override;
	bool addParticipant(const std::shared_ptr<Address> &participantAddress) override;
	bool addParticipant(const std::shared_ptr<ParticipantInfo> &info, const std::shared_ptr<CallSession> &referer);
	void handleRefer(SalReferOp *op,
	                 const std::shared_ptr<CallSession> &referer,
	                 const std::shared_ptr<LinphonePrivate::Address> &referAddr,
	                 const std::string &method) override;
	bool finalizeParticipantAddition(std::shared_ptr<Call> call) override;
	std::shared_ptr<ParticipantDevice> createParticipantDevice(std::shared_ptr<Participant> &participant,
	                                                           const std::shared_ptr<Call> &call) override;

	int removeParticipant(const std::shared_ptr<CallSession> &session, bool preserveSession) override;
	int removeParticipant(const std::shared_ptr<Address> &addr) override;
	bool removeParticipant(const std::shared_ptr<Participant> &participant) override;

	void removeParticipantDevice(const std::shared_ptr<Participant> &participant,
	                             const std::shared_ptr<Address> &deviceAddress) override;
	int removeParticipantDevice(const std::shared_ptr<CallSession> &session) override;

	void setLocalParticipantStreamCapability(const LinphoneMediaDirection &direction,
	                                         const LinphoneStreamType type) override;

	AudioControlInterface *getAudioControlInterface() const override;
	VideoControlInterface *getVideoControlInterface() const override;
	AudioStream *getAudioStream() override;

	void publishReceived(std::shared_ptr<EventPublish> event);
	void publishStateChanged(std::shared_ptr<EventPublish> event, LinphonePublishState state);

	void subscribeReceived(const std::shared_ptr<EventSubscribe> &event);
	void subscriptionStateChanged(std::shared_ptr<EventSubscribe> event, LinphoneSubscriptionState state);

	void reload() override;
	void initFromDb(const std::shared_ptr<Participant> &me,
	                const ConferenceId &conferenceId,
	                const unsigned int lastNotifyId,
	                bool hasBeenLeft) override;
	void init(SalCallOp *op = nullptr, ConferenceListener *confListener = nullptr) override;
	bool update(const ConferenceParamsInterface &params) override;
	int terminate(const LinphoneReason reason = LinphoneReasonNone) override;
	void finalizeCreation() override;
	void onConferenceTerminated(const std::shared_ptr<Address> &addr) override;
	void onFirstNotifyReceived(const std::shared_ptr<Address> &addr) override;

	const std::shared_ptr<Address> &getOrganizer() const override;

	int enter() override;
	void join(const std::shared_ptr<Address> &participantAddress) override;
	void leave(const LinphoneReason reason = LinphoneReasonNone) override;
	LinphoneStatus nominateAdminAndLeave(const std::shared_ptr<const Address> &newAdmin) override;
	bool isIn() const override;

	std::shared_ptr<ConferenceParticipantEvent> notifyParticipantAdded(
	    time_t creationTime, bool isFullState, const std::shared_ptr<Participant> &participant) override;
	std::shared_ptr<ConferenceParticipantEvent> notifyParticipantRemoved(
	    time_t creationTime, bool isFullState, const std::shared_ptr<Participant> &participant) override;
	std::shared_ptr<ConferenceParticipantEvent> notifyParticipantSetAdmin(
	    time_t creationTime, bool isFullState, const std::shared_ptr<Participant> &participant, bool isAdmin) override;
	std::shared_ptr<ConferenceSubjectEvent>
	notifySubjectChanged(time_t creationTime, bool isFullState, const std::string subject) override;
	std::shared_ptr<ConferenceEphemeralMessageEvent>
	notifyEphemeralModeChanged(time_t creationTime, bool isFullState, const EventLog::Type type) override;
	std::shared_ptr<ConferenceEphemeralMessageEvent>
	notifyEphemeralMessageEnabled(time_t creationTime, bool isFullState, bool enable) override;
	std::shared_ptr<ConferenceEphemeralMessageEvent> notifyEphemeralLifetimeChanged(
	    time_t creationTime, bool isFullState, const long lifetime, const long notReadLifetime) override;

	std::shared_ptr<ConferenceParticipantDeviceEvent>
	notifyParticipantDeviceJoiningRequest(time_t creationTime,
	                                      bool isFullState,
	                                      const std::shared_ptr<Participant> &participant,
	                                      const std::shared_ptr<ParticipantDevice> &participantDevice) override;

	std::shared_ptr<ConferenceParticipantDeviceEvent>
	notifyParticipantDeviceAdded(time_t creationTime,
	                             bool isFullState,
	                             const std::shared_ptr<Participant> &participant,
	                             const std::shared_ptr<ParticipantDevice> &participantDevice) override;
	std::shared_ptr<ConferenceParticipantDeviceEvent>
	notifyParticipantDeviceRemoved(time_t creationTime,
	                               bool isFullState,
	                               const std::shared_ptr<Participant> &participant,
	                               const std::shared_ptr<ParticipantDevice> &participantDevice) override;
	std::shared_ptr<ConferenceParticipantDeviceEvent>
	notifyParticipantDeviceStateChanged(time_t creationTime,
	                                    bool isFullState,
	                                    const std::shared_ptr<Participant> &participant,
	                                    const std::shared_ptr<ParticipantDevice> &participantDevice) override;

	std::shared_ptr<ConferenceAvailableMediaEvent>
	notifyAvailableMediaChanged(time_t creationTime,
	                            bool isFullState,
	                            const std::map<ConferenceMediaCapabilities, bool> mediaCapabilities) override;
	std::shared_ptr<ConferenceParticipantDeviceEvent>
	notifyParticipantDeviceMediaCapabilityChanged(time_t creationTime,
	                                              bool isFullState,
	                                              const std::shared_ptr<Participant> &participant,
	                                              const std::shared_ptr<ParticipantDevice> &participantDevice) override;
	std::shared_ptr<ConferenceParticipantDeviceEvent>
	notifyParticipantDeviceScreenSharingChanged(time_t creationTime,
	                                            bool isFullState,
	                                            const std::shared_ptr<Participant> &participant,
	                                            const std::shared_ptr<ParticipantDevice> &participantDevice) override;
	std::shared_ptr<ConferenceAlternativeAddressEvent> notifyAlternativeAddressChanged(
	    time_t creationTime, bool isFullState, const std::shared_ptr<Address> &address) override;

	void confirmCreation();
	void updateConferenceParams(SalCallOp *op);
	bool updateConferenceInformation(SalCallOp *op);
	std::shared_ptr<Call> getCall() const override;

	int startRecording(const std::string &path) override;

	int participantDeviceMediaCapabilityChanged(const std::shared_ptr<CallSession> &session) override;
	int participantDeviceMediaCapabilityChanged(const std::shared_ptr<Address> &addr) override;
	int participantDeviceMediaCapabilityChanged(const std::shared_ptr<Participant> &participant,
	                                            const std::shared_ptr<ParticipantDevice> &device) override;
	int participantDeviceSsrcChanged(const std::shared_ptr<CallSession> &session,
	                                 const LinphoneStreamType type,
	                                 uint32_t ssrc) override;
	int participantDeviceSsrcChanged(const std::shared_ptr<CallSession> &session,
	                                 uint32_t audioSsrc,
	                                 uint32_t videoSsrc) override;

	int participantDeviceAlerting(const std::shared_ptr<CallSession> &session) override;
	int participantDeviceAlerting(const std::shared_ptr<Participant> &participant,
	                              const std::shared_ptr<ParticipantDevice> &device) override;
	int participantDeviceJoined(const std::shared_ptr<CallSession> &session) override;
	int participantDeviceJoined(const std::shared_ptr<Participant> &participant,
	                            const std::shared_ptr<ParticipantDevice> &device) override;
	int participantDeviceLeft(const std::shared_ptr<CallSession> &session) override;
	int participantDeviceLeft(const std::shared_ptr<Participant> &participant,
	                          const std::shared_ptr<ParticipantDevice> &device) override;

	int getParticipantDeviceVolume(const std::shared_ptr<ParticipantDevice> &device) override;

	LinphoneStatus setParticipantAdminStatus(const std::shared_ptr<Participant> &participant, bool isAdmin) override;

	void moveDeviceToPresent(const std::shared_ptr<CallSession> &session);
	void moveDeviceToPresent(const std::shared_ptr<ParticipantDevice> &device);
	void setParticipantDeviceState(const std::shared_ptr<ParticipantDevice> &device,
	                               ParticipantDevice::State state,
	                               bool notify = true);
	void updateParticipantDevicesSession(const std::list<std::shared_ptr<ParticipantDevice>> devices,
	                                     bool freshlyRegistered = false);

	static bool allDevicesLeft(const std::shared_ptr<Participant> &participant);

	void updateParticipantDevices(const std::shared_ptr<Address> &addr,
	                              const std::list<std::shared_ptr<ParticipantDeviceIdentity>> &devices);
	void setParticipantDevicesAtCreation(const std::shared_ptr<Address> &addr,
	                                     const std::list<std::shared_ptr<ParticipantDeviceIdentity>> &devices);
	void setParticipantDevices(const std::shared_ptr<Address> &addr,
	                           const std::list<std::shared_ptr<ParticipantDeviceIdentity>> &devices);
	void updateParticipantsSessions();
	void conclude();
	void requestDeletion();

	void declineSession(const std::shared_ptr<CallSession> &session, LinphoneReason reason);
	void acceptSession(const std::shared_ptr<CallSession> &session);

	std::shared_ptr<Player> getPlayer() const override;

	std::pair<bool, LinphoneMediaDirection> getMainStreamVideoDirection(const std::shared_ptr<CallSession> &session,
	                                                                    bool localIsOfferer,
	                                                                    bool useLocalParams) const override;

	void onGlobalStateChanged(LinphoneGlobalState state) override;

	void confirmJoining(SalCallOp *op);
	void handleSubjectChange(SalCallOp *op);
	void setUtf8Subject(const std::string &subject) override;

	LinphoneMediaDirection verifyVideoDirection(const std::shared_ptr<CallSession> &session,
	                                            const LinphoneMediaDirection suggestedVideoDirection) const override;

	virtual bool unifyConferenceAddress() override;
	virtual void scheduleAddressUnification() override;

protected:
	void onCallSessionStateChanged(const std::shared_ptr<CallSession> &session,
	                               CallSession::State state,
	                               const std::string &message) override;
	void onCallSessionEarlyFailed(const std::shared_ptr<CallSession> &session, LinphoneErrorInfo *ei) override;

	void onAckReceived(const std::shared_ptr<CallSession> &session, LinphoneHeaders *headers) override;

	void onAccountRegistrationStateChanged(std::shared_ptr<Account> account,
	                                       LinphoneRegistrationState state,
	                                       BCTBX_UNUSED(const std::string &message)) override;

	bool addParticipantDevice(const std::shared_ptr<Call> &call) override;

private:
	L_DISABLE_COPY(ServerConference);

#if defined(HAVE_ADVANCED_IM) && defined(HAVE_XERCESC)
	std::shared_ptr<ServerConferenceEventHandler> mEventHandler;
#endif // defined(HAVE_ADVANCED_IM) && defined(HAVE_XERCESC)
	std::unique_ptr<MixerSession> mMixerSession;
	bool mIsIn = false;
	bool mUnifyAddress = false;

	bool initializeParticipants(const std::shared_ptr<Participant> &initiator, SalCallOp *op);
	void addParticipantDevice(const std::shared_ptr<Participant> &participant,
	                          const std::shared_ptr<ParticipantDeviceIdentity> &deviceInfo) override;
	bool addParticipantAndDevice(std::shared_ptr<Call> call);
	bool validateNewParameters(const ConferenceParams &newConfParams) const;
	std::shared_ptr<CallSession> makeSession(const std::shared_ptr<ParticipantDevice> &device,
	                                         const MediaSessionParams *csp);
	void chooseAnotherAdminIfNoneInConference(const std::shared_ptr<Participant> &exceptParticipant);
	void checkIfTerminated();
	std::list<std::shared_ptr<const Address>> getAllowedAddresses() const;
	virtual std::pair<bool, std::shared_ptr<Address>> configure(SalCallOp *op) override;
	void enableScreenSharing(const std::shared_ptr<LinphonePrivate::CallSession> &session, bool notify);
	MediaSessionParams *createParameterForParticipantRemoval(const std::shared_ptr<MediaSession> &session);
	void terminateConferenceWithReason(std::shared_ptr<MediaSession> &session,
	                                   LinphoneReason reason,
	                                   int code,
	                                   const std::string &errorMessage);
	int checkServerConfiguration(std::shared_ptr<LinphonePrivate::MediaSession> &session);

	void addLocalEndpoint();
	void removeLocalEndpoint();

	MediaSessionParams createDefaultMediaParams(const std::shared_ptr<MediaSession> &session = nullptr) override;
	void modifyCallParamsForConference(MediaSessionParams &params) const;

	std::shared_ptr<ConferenceInfo> createConferenceInfo() const override;
	bool tryAddMeDevice();

	void createEventHandler(ConferenceListener *confListener = nullptr, bool addToListEventHandler = false) override;

	bool hasAdminLeft() const;

	void updateConferenceInformation();
	void checkConferenceParams();
	bool supportsVideoCapabilities() const;
	bool supportsChatCapabilities() const;

	void cleanup();

	void onParticipantDeviceLeft(const std::shared_ptr<ParticipantDevice> &device);

	bool checkClientCompatibility(const std::shared_ptr<Call> &call,
	                              const std::shared_ptr<Address> &remoteContactAddress,
	                              bool incomingReceived) const;

	// It returns a boolean stating whether the conference address has yet to be migrated to the pattern
	// <focus>;conf-id=<random-string>
	bool canBeMigrated() const;

	bool sessionParamsAllowThumbnails() const override;
	void setConferenceTimes(time_t startTime, time_t endTime);
	std::shared_ptr<Address> prepareConferenceAddress(const std::shared_ptr<Account> &account) const;
};

LINPHONE_END_NAMESPACE

#endif // ifndef _L_LOCAL_CONFERENCE_H_
