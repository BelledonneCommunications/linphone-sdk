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

#include <iterator>

#include "bctoolbox/defs.h"

#include "linphone/utils/algorithm.h"

#include "address/address.h"
#include "chat/chat-message/chat-message-p.h"
#include "chat/chat-message/chat-message.h"
#include "chat/chat-room/abstract-chat-room.h"
#include "chat/chat-room/basic-chat-room.h"
#include "chat/chat-room/chat-room.h"
#include "conference/client-conference.h"
#include "conference/conference-context.h"
#include "conference/participant-info.h"
#include "conference/participant.h"
#include "conference/server-conference.h"
#include "core-p.h"
#include "factory/factory.h"
#include "linphone/api/c-account-params.h"
#include "linphone/api/c-account.h"
#include "linphone/api/c-chat-message-cbs.h"
#include "linphone/api/c-chat-message.h"
#include "linphone/api/c-chat-room.h"
#include "logger/logger.h"

#ifdef HAVE_ADVANCED_IM
#include "chat/chat-room/client-chat-room.h"
#ifdef HAVE_XERCESC
#include "conference/handlers/client-conference-list-event-handler.h"
#endif // HAVE_XERCESC
#endif // HAVE_ADVANCED_IM

// TODO: Remove me later.
#include "c-wrapper/c-wrapper.h"

// =============================================================================

using namespace std;

LINPHONE_BEGIN_NAMESPACE

// -----------------------------------------------------------------------------
// Helpers.
// -----------------------------------------------------------------------------

/*
 * Returns the best local address to talk with peer address.
 * If peerAddress is not defined, returns the local address of the default proxy config.
 * If withGruu is true, returns the local address with its gruu parameter. FlexisipChat kind of chatroom (also referred
 * as ClientChatRoom) require a local address with gruu, unlike basic chatrooms.
 */
std::shared_ptr<const Address> CorePrivate::getDefaultLocalAddress(const std::shared_ptr<const Address> peerAddress,
                                                                   bool withGruu) const {
	L_Q();
	std::shared_ptr<Account> account = nullptr;

	if (peerAddress) {
		account = q->lookupKnownAccount(peerAddress, true);
	}

	if (!account) {
		account = q->getDefaultAccount();
	}

	std::shared_ptr<const Address> localAddress = nullptr;
	if (account) {
		localAddress = (withGruu && account->getContactAddress()) ? account->getContactAddress()
		                                                          : account->getAccountParams()->getIdentityAddress();
	} else {
		LinphoneCore *cCore = getCCore();
		localAddress = Address::create(linphone_core_get_primary_contact(cCore));
	}
	return localAddress;
}

std::shared_ptr<const Address>
CorePrivate::getIdentityAddressWithGruu(const std::shared_ptr<const Address> &identityAddress) const {
	L_Q();
	std::shared_ptr<const Address> identityAddressWithGruu;

	if (identityAddress && identityAddress->isValid()) {
		const auto &account = q->lookupKnownAccount(identityAddress, true);
		if (account) {
			identityAddressWithGruu = account->getContactAddress();
		}
	}

	return identityAddressWithGruu;
}

// -----------------------------------------------------------------------------

#ifndef _MSC_VER
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif // _MSC_VER
// Base server group chat room creator
shared_ptr<AbstractChatRoom>
CorePrivate::createServerChatRoom(BCTBX_UNUSED(const std::shared_ptr<const Address> &conferenceFactoryUri),
                                  SalCallOp *op,
                                  const std::shared_ptr<ConferenceParams> &params) {
#ifdef HAVE_ADVANCED_IM
	L_Q();
	if (!params || !params->isValid()) {
		lWarning() << "Invalid chat room parameters given for server group chat room creation";
		if (op) {
			op->decline(SalReasonNotAcceptable);
		}
		return nullptr;
	}

	LinphoneCore *cCore = getCCore();
	auto chatRoomParameters = params->clone()->toSharedPtr();
	chatRoomParameters->enableChat(true);
	if (params->audioEnabled() || params->videoEnabled()) {
		lWarning() << "Trying to create a server chat room with audio video capabilities; removing them";
		chatRoomParameters->enableAudio(false);
		chatRoomParameters->enableVideo(false);
	}
	const auto localAddr = Address::create(op->getTo());
	if (!chatRoomParameters->getAccount() && localAddr && localAddr->isValid()) {
		LinphoneAccount *account = linphone_core_lookup_known_account(cCore, localAddr->toC());
		if (account) {
			chatRoomParameters->setAccount(Account::toCpp(account)->getSharedFromThis());
		}
	}

	auto conference = dynamic_pointer_cast<ServerConference>(
	    (new ServerConference(q->getSharedFromThis(), nullptr, chatRoomParameters))->toSharedPtr());
	conference->init(op, conference.get());
	return conference->getChatRoom();
#else
	lWarning() << "Advanced IM such as group chat is disabled!";
	return nullptr;
#endif
}
#ifndef _MSC_VER
#pragma GCC diagnostic pop
#endif // _MSC_VER

#ifndef _MSC_VER
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif // _MSC_VER
// Base client group chat room creator
shared_ptr<AbstractChatRoom>
CorePrivate::createClientChatRoom(const std::shared_ptr<const Address> &conferenceFactoryUri,
                                  const ConferenceId &conferenceId,
                                  SalCallOp *op,
                                  const std::shared_ptr<ConferenceParams> &params) {
#ifdef HAVE_ADVANCED_IM
	L_Q();
	if (!params || !params->isValid()) {
		lWarning() << "Invalid chat room parameters given for client group chat room creation";
		if (op) {
			op->decline(SalReasonNotAcceptable);
		}
		return nullptr;
	}
	auto conference = dynamic_pointer_cast<ClientConference>(
	    (new ClientConference(q->getSharedFromThis(), nullptr, params))->toSharedPtr());
	conference->initWithFocus(conferenceFactoryUri, nullptr, op, conference.get());
	if (conferenceId.isValid()) {
		conference->setConferenceId(conferenceId, true);
	}
	lInfo() << *conference << " with id " << conferenceId
	        << " and chat only capabilities has been successfully created";
	return conference->getChatRoom();
#else
	lWarning() << "Advanced IM such as group chat is disabled!";
	return nullptr;
#endif
}
#ifndef _MSC_VER
#pragma GCC diagnostic pop
#endif // _MSC_VER

#ifndef _MSC_VER
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif // _MSC_VER
shared_ptr<AbstractChatRoom> CorePrivate::createClientChatRoom(const string &subject,
                                                               const ConferenceId &conferenceId,
                                                               SalCallOp *op,
                                                               const bool encrypted,
                                                               const AbstractChatRoom::EphemeralMode ephemeralMode,
                                                               const long ephemeralLifeTime,
                                                               const long ephemeralNotReadLifeTime) {
#ifdef HAVE_ADVANCED_IM
	L_Q();
	shared_ptr<ConferenceParams> params = ConferenceParams::create(q->getSharedFromThis());
	params->setChatDefaults();
	params->setUtf8Subject(subject);
	params->setSecurityLevel(encrypted ? ConferenceParams::SecurityLevel::EndToEnd
	                                   : ConferenceParams::SecurityLevel::None);
	params->setGroup(true);
	params->getChatParams()->setBackend(ChatParams::Backend::FlexisipChat);
	params->getChatParams()->setEphemeralMode(ephemeralMode);
	params->getChatParams()->enableEphemeral(ephemeralLifeTime, ephemeralNotReadLifeTime);
	return createClientChatRoom(conferenceId.getPeerAddress(), conferenceId, op, params);
#else
	lWarning() << "Advanced IM such as group chat is disabled!";
	return nullptr;
#endif
}
#ifndef _MSC_VER
#pragma GCC diagnostic pop
#endif // _MSC_VER

// From deprecated public API
shared_ptr<AbstractChatRoom> CorePrivate::createClientChatRoom(const string &subject, bool fallback, bool encrypted) {
	L_Q();

	auto defaultLocalAddress = getDefaultLocalAddress(nullptr, true);
	const auto &conferenceFactoryUri = Core::getConferenceFactoryAddress(q->getSharedFromThis(), defaultLocalAddress);
	shared_ptr<ConferenceParams> params = ConferenceParams::create(q->getSharedFromThis());
	params->setChatDefaults();
	params->setUtf8Subject(subject);
	params->setSecurityLevel(encrypted ? ConferenceParams::SecurityLevel::EndToEnd
	                                   : ConferenceParams::SecurityLevel::None);
	params->setGroup(!fallback);
	params->getChatParams()->setEphemeralMode(AbstractChatRoom::EphemeralMode::DeviceManaged);
	params->getChatParams()->setBackend(ChatParams::Backend::FlexisipChat);

	return createClientChatRoom(conferenceFactoryUri,
	                            ConferenceId(nullptr, defaultLocalAddress, q->createConferenceIdParams()), nullptr,
	                            params);
}

shared_ptr<AbstractChatRoom> CorePrivate::createBasicChatRoom(const ConferenceId &conferenceId,
                                                              const shared_ptr<ConferenceParams> &params) {
	L_Q();
	shared_ptr<AbstractChatRoom> chatRoom;
	shared_ptr<AbstractChatRoom> basicChatRoom =
	    (new BasicChatRoom(q->getSharedFromThis(), conferenceId, params))->toSharedPtr();
	chatRoom = basicChatRoom;
	chatRoom->setState(ConferenceInterface::State::Instantiated);
	chatRoom->setState(ConferenceInterface::State::Created);

	return chatRoom;
}

shared_ptr<AbstractChatRoom> CorePrivate::createChatRoom(const shared_ptr<ConferenceParams> &params,
                                                         const std::list<std::shared_ptr<Address>> &participants) {
	L_Q();
	if (!params) {
		lWarning() << "Unable to create chat room with null parameters";
		return nullptr;
	}
	if (!params->chatEnabled()) {
		lWarning() << "Unable to create a chat room when the chat capability is disabled in the conference parameters";
		return nullptr;
	}
	if (params->audioEnabled() || params->videoEnabled()) {
		lWarning() << "Trying to create a chat room with audio video capabilities; removing them";
	}
	if (params->getConferenceAddress()) {
		lWarning() << "Unable to create a chat room when its address " << *params->getConferenceAddress()
		           << " is already known";
		return nullptr;
	}
	if (!params->isValid()) {
		lWarning() << "Unable to create chat room with invalid parameters " << params->toString();
		return nullptr;
	}
	if (!linphone_factory_is_chatroom_backend_available(
	        linphone_factory_get(), static_cast<LinphoneChatRoomBackend>(params->getChatParams()->getBackend()))) {
		lWarning() << "Unable to create chat room with unavailable backend";
		return nullptr;
	}

	auto chatRoomParameters = params->clone()->toSharedPtr();
	chatRoomParameters->enableAudio(false);
	chatRoomParameters->enableVideo(false);
	chatRoomParameters->enableChat(true);
	auto account = chatRoomParameters->getAccount();
	if (!account) {
		account = q->getDefaultAccount();
		chatRoomParameters->setAccount(account);
	}

	const std::shared_ptr<const Address> localAddr =
	    account ? account->getAccountParams()->getIdentityAddress() : getDefaultLocalAddress(nullptr, false);

	shared_ptr<AbstractChatRoom> chatRoom;
	if (chatRoomParameters->getChatParams()->getBackend() == ChatParams::Backend::FlexisipChat) {
#ifdef HAVE_ADVANCED_IM
		const auto &conferenceFactoryUri = account->getAccountParams()->getConferenceFactoryAddress();
		if (!conferenceFactoryUri || !conferenceFactoryUri->isValid()) {
			lWarning() << "Not creating group chat room: no conference factory uri for local address [" << *localAddr
			           << "]";
			return nullptr;
		}

		if (!chatRoomParameters->isGroup() && participants.size() > 0) {
			chatRoom = q->searchChatRoom(chatRoomParameters, localAddr, nullptr, participants);
			if (chatRoom) {
				lWarning() << "Found already existing 1-1 chat room that matches the given parameters, using this one "
				           << *chatRoom;
				return chatRoom;
			}
		}
		if (chatRoomParameters->getChatParams()->getEphemeralMode() == AbstractChatRoom::EphemeralMode::AdminManaged)
			chatRoomParameters->getChatParams()->enableEphemeral(
			    chatRoomParameters->getChatParams()->getEphemeralLifetime(),
			    chatRoomParameters->getChatParams()->getEphemeralNotReadLifetime());
		else chatRoomParameters->getChatParams()->enableEphemeral(0, 0);

		ConferenceId conferenceId(nullptr, localAddr, q->createConferenceIdParams());
		chatRoom = createClientChatRoom(conferenceFactoryUri, conferenceId, nullptr, chatRoomParameters);
		if (!chatRoom) {
			lWarning() << "Cannot create createClientChatRoom with subject [" << chatRoomParameters->getSubject()
			           << "]";
			return nullptr;
		}

		if (chatRoom->getConference()->inviteAddresses(participants, nullptr) != 0) {
			lWarning() << "Couldn't add participants to newly created chat room, aborting";
			return nullptr;
		}
#else
		lWarning() << "Advanced IM such as group chat is disabled!";
		return nullptr;
#endif
	} else {
		if (participants.size() != 1) {
			lWarning() << "Trying to create BasicChatRoom with zero or more than one participant";
			return nullptr;
		}

		std::shared_ptr<const Address> remoteAddr = participants.front();
		chatRoom = q->searchChatRoom(chatRoomParameters, localAddr, remoteAddr, {});
		if (chatRoom == nullptr) {
			std::shared_ptr<const Address> remoteAddr = participants.front();
			chatRoom = createBasicChatRoom(ConferenceId(remoteAddr, localAddr, q->createConferenceIdParams()),
			                               chatRoomParameters);
			insertChatRoom(chatRoom);
			insertChatRoomWithDb(chatRoom);
		} else {
			lInfo() << "Found an existing BasicChatRoom with " << *remoteAddr
			        << ", using it instead of creating a new one";
		}
	}
	return chatRoom;
}

shared_ptr<AbstractChatRoom> CorePrivate::createChatRoom(const std::string &subject,
                                                         const std::list<std::shared_ptr<Address>> &participants) {
	L_Q();
	shared_ptr<ConferenceParams> params = ConferenceParams::create(q->getSharedFromThis());
	params->setChatDefaults();
	if (participants.size() > 1) {
		// Try to infer chat room type based on requested participants number
		params->getChatParams()->setBackend(ChatParams::Backend::FlexisipChat);
	} else {
		params->getChatParams()->setBackend(ChatParams::Backend::Basic);
	}
	params->setAccount(q->getDefaultAccount());
	params->setUtf8Subject(subject);
	return createChatRoom(params, participants);
}

shared_ptr<AbstractChatRoom> CorePrivate::createChatRoom(const shared_ptr<ConferenceParams> &params,
                                                         const std::shared_ptr<Address> &participant) {
	const std::list<std::shared_ptr<Address>> participants{participant};
	return createChatRoom(params, participants);
}

// Assume basic chat room creation
shared_ptr<AbstractChatRoom> CorePrivate::createChatRoom(const std::shared_ptr<Address> &participant) {
	return createChatRoom("", {participant});
}

void CorePrivate::insertChatRoom(const shared_ptr<AbstractChatRoom> &chatRoom) {
	L_Q();
	L_ASSERT(chatRoom);
	const auto &chatRoomParams = chatRoom->getCurrentParams();
	if (chatRoomParams->getChatParams()->getBackend() == LinphonePrivate::ChatParams::Backend::Basic) {
		const ConferenceId &conferenceId = chatRoom->getConferenceId();
		auto it = mBasicChatRoomsById.find(conferenceId);
		L_ASSERT(it == mBasicChatRoomsById.end() || it->second == chatRoom);
		bool addChatRoom = (it == mBasicChatRoomsById.end());
		if (addChatRoom) {
			// Remove chat room from workaround cache.
			if (linphone_core_get_global_state(getCCore()) != LinphoneGlobalStartup) {
				lInfo() << "Insert " << *chatRoom << " to core map";
			}
			mBasicChatRoomsById[conferenceId] = chatRoom;
		}
	} else {
		const auto &conference = chatRoom->getConference();
		q->insertConference(conference);
	}
}

void CorePrivate::insertChatRoomWithDb(const shared_ptr<AbstractChatRoom> &chatRoom,
                                       unsigned int notifyId,
                                       bool rewriteAllInformations) {
	const auto chatRoomState = chatRoom->getState();
	if (mainDb->isInitialized() && ((chatRoomState == ConferenceInterface::State::CreationPending) ||
	                                (chatRoomState == ConferenceInterface::State::Created))) {
		mainDb->insertChatRoom(chatRoom, notifyId, rewriteAllInformations);
	}
}

void CorePrivate::loadChatRooms() {
	L_Q();
	mBasicChatRoomsById.clear();
#if defined(HAVE_ADVANCED_IM) && defined(HAVE_XERCESC)
	if (clientListEventHandler) clientListEventHandler->clearHandlers();
#endif // defined(HAVE_ADVANCED_IM) && defined(HAVE_XERCESC)
	if (!mainDb->isInitialized()) return;
	lInfo() << "Beginning loadChatRooms";
	std::set<Address, Address::WeakLess> friendAddresses;
	std::list<pair<shared_ptr<Address>, string>> deviceAddressesAndNames;
	const auto isServer = q->conferenceServerEnabled();
	// Empirical tests show that a read chunk size equal to 100 allows servers to get the best performances.
	// For applications, the core will read all chatroom informations from the database in one go as their number is
	// small
	auto read_chunk_size = (isServer) ? 100 : -1;
	linphone_core_set_chat_room_load_chunk_size(q->getCCore(), read_chunk_size);
	bool unifyChatRoomAddress = q->chatRoomAddressUnificationEnabled();

	for (auto &chatRoom : isServer && !q->conferenceInviteNewDevicesEnabled()
	                          ? mainDb->selectJoiningParticipantChatRooms()
	                          : mainDb->getChatRooms()) {
		insertChatRoom(chatRoom);
		if (isServer) {
			if (unifyChatRoomAddress) {
				chatRoom->scheduleAddressUnification();
			}
		} else {
			// TODO FIXME: Remove later when devices for friends will be notified through presence
			for (const auto &p : chatRoom->getParticipants()) {
				const auto &pAddress = p->getAddress();
				auto [it, success] = friendAddresses.insert(*pAddress);
				if (success) {
					for (const auto &d : p->getDevices()) {
						auto gruu = d->getAddress();
						auto &name = d->getName();
						deviceAddressesAndNames.push_back(make_pair(gruu, name));
						// lDebug() << "[Friend] Inserting existing device of participant [" << *pAddress << "] with
						// name ["
						//          << name << "] and address [" << *gruu << "]";
					}
				}
			}
		}
	}
	lInfo() << "End loadChatRooms";
	if (!isServer) {
		if (!deviceAddressesAndNames.empty()) {
			mainDb->insertDevices(deviceAddressesAndNames);
		}
		sendDeliveryNotifications();
		sendQueuedMessages();
	}
	q->enableChatRoomAddressUnification(false);
}

void CorePrivate::handleEphemeralMessages(time_t currentTime) {
	if (!ephemeralMessages.empty()) {
		shared_ptr<ChatMessage> msg = ephemeralMessages.front();
		time_t expireTime = msg->getEphemeralExpireTime();
		if (currentTime > expireTime) {
			shared_ptr<LinphonePrivate::EventLog> event = msg->getEventLog();
			shared_ptr<AbstractChatRoom> chatRoom = msg->getChatRoom();
			if (chatRoom && event) {
				chatRoom->deleteMessageFromHistory(msg);
				lInfo() << "[Ephemeral] Message " << msg << " (call ID " << msg->getPrivate()->getCallId()
				        << ") deleted from database";

				// Notify ephemeral message deleted to message if exists.
				LinphoneChatMessage *message = L_GET_C_BACK_PTR(msg.get());
				if (message) {
					LinphoneChatMessageCbs *cbs = linphone_chat_message_get_callbacks(message);
					if (cbs && linphone_chat_message_cbs_get_ephemeral_message_deleted(cbs)) {
						linphone_chat_message_cbs_get_ephemeral_message_deleted(cbs)(message);
					}
					_linphone_chat_message_notify_ephemeral_message_deleted(message);
				}

				// Notify ephemeral message deleted to chat room & core.
				LinphoneChatRoom *cr = chatRoom->toC();
				_linphone_chat_room_notify_ephemeral_message_deleted(cr, L_GET_C_BACK_PTR(event));
				linphone_core_notify_chat_room_ephemeral_message_deleted(linphone_chat_room_get_core(cr), cr);
			}

			// Delete message from this list even when chatroom is gone.
			ephemeralMessages.pop_front();
			handleEphemeralMessages(currentTime);
		} else {
			startEphemeralMessageTimer(expireTime);
		}
	} else {
		initEphemeralMessages();
	}
}

void CorePrivate::initEphemeralMessages() {
	if (mainDb && mainDb->isInitialized()) {
		ephemeralMessages.clear();
		ephemeralMessages = mainDb->getEphemeralMessages();
		if (!ephemeralMessages.empty()) {
			lInfo() << "[Ephemeral] list initiated on core ";
			shared_ptr<ChatMessage> msg = ephemeralMessages.front();
			startEphemeralMessageTimer(msg->getEphemeralExpireTime());
		}
	}
}

void CorePrivate::updateEphemeralMessages(const shared_ptr<ChatMessage> &message) {
	if (ephemeralMessages.empty()) {
		// Can not determine this message will expire most quickly, so init this list.
		initEphemeralMessages();
	} else {
		shared_ptr<ChatMessage> lastmsg = ephemeralMessages.back();
		if (lastmsg->getEphemeralLifetime() < message->getEphemeralLifetime()) {
			// The last message of this list will expire more quickly than this message, can not determine this message
			// will expire most quickly in the remaining messages.
			return;
		}
		for (std::list<shared_ptr<ChatMessage>>::iterator it = ephemeralMessages.begin(); it != ephemeralMessages.end();
		     ++it) {
			shared_ptr<ChatMessage> msg = *it;
			if (msg->getEphemeralExpireTime() > message->getEphemeralExpireTime()) {
				// This message will expire more quickly than the last message of this list, add it.
				if (it == ephemeralMessages.begin()) {
					ephemeralMessages.push_front(message);
					startEphemeralMessageTimer(message->getEphemeralExpireTime());
				} else {
					it = --it;
					ephemeralMessages.insert(it, message);
				}
				return;
			}
		}
	}
}

void CorePrivate::sendDeliveryNotifications() {
	L_Q();
	lInfo() << "Sending outstanding delivery notifications";
	LinphoneImNotifPolicy *policy = linphone_core_get_im_notif_policy(q->getCCore());
	if (linphone_im_notif_policy_get_send_imdn_delivered(policy)) {
		auto chatMessages = mainDb->findChatMessagesToBeNotifiedAsDelivered();
		for (const auto &chatMessage : chatMessages) {
			auto chatRoom = chatMessage->getChatRoom();
			if (chatRoom) {
				const auto account = chatRoom->getAccount();
				if (account) {
					chatRoom->sendDeliveryNotifications(chatMessage);
				} else {
					// If the chatroom is not linked to an existing account, then invalidate the message IMDNs
					lInfo() << "Invalidate ChatMessage [" << chatMessage << "]'s IMDN because " << *chatRoom
					        << " has no account associated to";
					mainDb->invalidateChatMessageImdn(chatMessage);
				}
			}
		}
	}
}

void CorePrivate::sendQueuedMessages() {
	lInfo() << "Sending queued messages";
	if (mainDb) {
		auto chatMessages = mainDb->findQueuedChatMessages();
		for (const auto &chatMessage : chatMessages) {
			chatMessage->getChatRoom()->sendChatMessage(chatMessage);
		}
	}
}

#ifndef _MSC_VER
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif // _MSC_VER
shared_ptr<AbstractChatRoom>
CorePrivate::findExhumableOneOnOneChatRoom(const std::shared_ptr<Address> &localAddress,
                                           const std::shared_ptr<Address> &participantAddress,
                                           bool encrypted) const {
#ifdef HAVE_ADVANCED_IM
	lInfo() << "Looking for exhumable 1-1 chat room with local address [" << *localAddress << "] and participant ["
	        << *participantAddress << "]";
	for (const auto &[id, conference] : mConferenceById) {
		if (auto chatRoom = conference->getChatRoom()) {
			const std::shared_ptr<Address> &curLocalAddress = chatRoom->getLocalAddress();
			const auto &chatRoomParams = chatRoom->getCurrentParams();
			if ((chatRoomParams->getChatParams()->getBackend() == LinphonePrivate::ChatParams::Backend::FlexisipChat) &&
			    !chatRoomParams->isGroup() && (encrypted == chatRoomParams->getChatParams()->isEncrypted())) {
				if (chatRoom->getParticipants().size() > 0 && localAddress->weakEqual(*curLocalAddress) &&
				    participantAddress->weakEqual(*chatRoom->getParticipants().front()->getAddress())) {
					return chatRoom;
				}
			}
		}
	}

	lInfo() << "Unable to find exhumable 1-1 chat room with local address [" << *localAddress << "] and participant ["
	        << *participantAddress << "]";
#endif
	return nullptr;
}
#ifndef _MSC_VER
#pragma GCC diagnostic pop
#endif // _MSC_VER

#ifndef _MSC_VER
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif // _MSC_VER
shared_ptr<AbstractChatRoom>
CorePrivate::findExhumedChatRoomFromPreviousConferenceId(const ConferenceId &conferenceId) const {
#ifdef HAVE_ADVANCED_IM
	for (const auto &[id, conference] : mConferenceById) {
		if (auto chatRoom = conference->getChatRoom()) {
			const list<ConferenceId> &previousIds = chatRoom->getPreviousConferenceIds();
			auto prevIdIt = find(previousIds.begin(), previousIds.end(), conferenceId);
			if (prevIdIt != previousIds.cend()) {
				return chatRoom;
			}
		}
	}
#endif
	return nullptr;
}
#ifndef _MSC_VER
#pragma GCC diagnostic pop
#endif // _MSC_VER

#ifndef _MSC_VER
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif // _MSC_VER
void CorePrivate::updateChatRoomConferenceId(const shared_ptr<AbstractChatRoom> &chatRoom,
                                             const ConferenceId &oldConferenceId) {
#ifdef HAVE_ADVANCED_IM
	const ConferenceId &newConferenceId = chatRoom->getConferenceId();
	lInfo() << "Chat room [" << oldConferenceId << "] has been exhumed into [" << newConferenceId << "]";

	mConferenceById.erase(oldConferenceId);
	mConferenceById[newConferenceId] = chatRoom->getConference();

	mainDb->updateChatRoomConferenceId(oldConferenceId, newConferenceId);
#endif
}
#ifndef _MSC_VER
#pragma GCC diagnostic pop
#endif // _MSC_VER

// -----------------------------------------------------------------------------

static bool compare_chat_room(const shared_ptr<AbstractChatRoom> &first, const shared_ptr<AbstractChatRoom> &second) {
	return first->getLastUpdateTime() > second->getLastUpdateTime();
}

std::shared_ptr<const Address> Core::getConferenceFactoryAddress(const shared_ptr<Core> &core,
                                                                 const std::shared_ptr<const Address> &localAddress) {
	auto account = core->lookupKnownAccount(localAddress, true);
	if (!account) {
		// lWarning() << "No account found for local address: [" << *localAddress << "]";
		return nullptr;
	} else return getConferenceFactoryAddress(core, account);
}

std::shared_ptr<const Address> Core::getConferenceFactoryAddress(BCTBX_UNUSED(const shared_ptr<Core> &core),
                                                                 const std::shared_ptr<Account> &account) {
	const auto &params = account->getAccountParams();
	if (params) {
		const auto &uri = params->getConferenceFactoryAddress();
		if (uri) {
			return uri;
		}
	}
	return nullptr;
}

// -----------------------------------------------------------------------------
std::set<std::shared_ptr<AbstractChatRoom>> Core::getRawChatRoomList(bool includeBasic, bool includeConference) const {
	L_D();
	// Return an std::set because a single chatroom may be stored twice in the core RAM: once with the old conference id
	// and once with the new one. The first time round, the chatroom is inserted into the set but it won't be added
	// again on the second attempt linked to its second conference address.
	std::set<std::shared_ptr<AbstractChatRoom>> chatRooms;
	if (includeConference) {
		for (const auto &[id, conference] : d->mConferenceById) {
			const auto &chatRoom = conference->getChatRoom();
			if (chatRoom) {
				chatRooms.insert(chatRoom);
			}
		}
	}

	if (includeBasic) {
		for (const auto &[id, chatRoom] : d->mBasicChatRoomsById) {
			chatRooms.insert(chatRoom);
		}
	}
	return chatRooms;
}

void Core::updateChatRoomList() const {
	LinphoneCore *lc = getCCore();
	LinphoneConfig *config = linphone_core_get_config(lc);

	bool hideChatRoomsWithMedia = !!linphone_config_get_int(config, "chat", "hide_chat_rooms_with_media", 1);
	bool hideEmptyChatRooms = !!linphone_config_get_int(config, "misc", "hide_empty_chat_rooms", 1);

	bool hideChatRoomsFromRemovedProxyConfig =
	    !!linphone_config_get_int(config, "misc", "hide_chat_rooms_from_removed_proxies", 1);
	list<shared_ptr<const Address>> localAddresses;
	if (hideChatRoomsFromRemovedProxyConfig) {
		for (const auto &account : getAccounts()) {
			auto localAddress = account->getAccountParams()->getIdentityAddress();
			localAddresses.push_front(localAddress);
		}
	}

	list<shared_ptr<AbstractChatRoom>> rooms;

	for (const auto &chatRoom : getRawChatRoomList()) {
		const auto &chatRoomParams = chatRoom->getCurrentParams();

		if (hideChatRoomsWithMedia) {
			if (chatRoomParams->audioEnabled() || chatRoomParams->videoEnabled()) {
				continue;
			}
		}
		if (hideEmptyChatRooms) {
			if (chatRoom->isEmpty() && !chatRoomParams->isGroup()) {
				continue;
			}
		}

		if (hideChatRoomsFromRemovedProxyConfig) {
			auto chatRoomLocalAddress = chatRoom->getLocalAddress();
			const auto found = std::find_if(std::begin(localAddresses), std::end(localAddresses),
			                                [&](const auto &addr) { return addr->weakEqual(chatRoomLocalAddress); });
			if (found == std::end(localAddresses)) {
				continue;
			}
		}

		rooms.push_front(chatRoom);
	}

	rooms.sort(compare_chat_room);
	mChatRooms.mList = rooms;
}

list<shared_ptr<AbstractChatRoom>> &Core::getChatRooms() const {
	updateChatRoomList();
	return mChatRooms.mList;
}

const bctbx_list_t *Core::getChatRoomsCList() const {
	updateChatRoomList();
	return mChatRooms.getCList();
}

std::shared_ptr<AbstractChatRoom> Core::searchChatRoom(const std::shared_ptr<ConferenceParams> &params,
                                                       const std::shared_ptr<const Address> &localAddress,
                                                       const std::shared_ptr<const Address> &remoteAddress,
                                                       const std::list<std::shared_ptr<Address>> &participants) const {
	const auto &conference = searchConference(params, localAddress, remoteAddress, participants);
	if (conference) {
		if (auto chatRoom = conference->getChatRoom()) {
			return chatRoom;
		}
	}
	if (conferenceServerEnabled()) {
		// Conference servers do not support basic chatrooms
		return nullptr;
	}
	return searchBasicChatRoom(params, localAddress, remoteAddress, participants);
}

std::shared_ptr<AbstractChatRoom> Core::searchChatRoom(const std::string identifier) const {
	auto [localAddress, peerAddress] = ConferenceId::parseIdentifier(identifier);
	if (!localAddress || !localAddress->isValid() || !peerAddress || !peerAddress->isValid()) {
		return nullptr;
	}
	return searchChatRoom(nullptr, localAddress, peerAddress, {});
}

/*
 * This function searches a basic chatroom that matches the arguments provided. It is therefore not applicable to
 * conference servers. The application is free to provide the argument it wishes, however the execution time depends on
 * which of them are given. If both the peer and local addresses are provided, then the search can be carried out
 * directly on the basic chatroom map mBasicChatRoomsById as its key is a ConferenceId object. This is the fastest way
 * to look for a basic chatroom and compare against a participant list and/or parameters should they be given. If either
 * the peer or the local address is given, then the search will take longer as all items in the map must have their
 * address checked against the provided one. The initial raw search may lead to find more than one basic chatroom and
 * the participant list and/or parameters can help to get down to one item only. The slowest way of finding a basic
 * chatroom is by not giving neither the local nor the peer address as every basic chatroom will be matched against the
 * participant list and/or the parameters If multiple matches occur with the provided arguments, only one will be
 * returned.
 */
std::shared_ptr<AbstractChatRoom>
Core::searchBasicChatRoom(const std::shared_ptr<ConferenceParams> &params,
                          const std::shared_ptr<const Address> &localAddress,
                          const std::shared_ptr<const Address> &remoteAddress,
                          const std::list<std::shared_ptr<Address>> &participants) const {
	L_D();
	Core::ChatRoomWeakCompareMap resultChatRooms;

	if (remoteAddress && localAddress) {
		ConferenceId conferenceId(remoteAddress, localAddress, createConferenceIdParams());
		try {
			resultChatRooms.insert(std::make_pair(conferenceId, d->mBasicChatRoomsById.at(conferenceId)));
		} catch (const out_of_range &) {
		}
	} else if (remoteAddress) {
		auto remoteAddressWithoutGruu = remoteAddress->getUriWithoutGruu();
		/* TODO with C++20
		resultChatRooms = d->mBasicChatRoomsById | std::views::filter([&remoteAddressWithoutGruu](auto &chatRoom) {
		    return remoteAddressWithoutGruu.toStringUriOnlyOrdered(false) ==
		chatRoom->getPeerAddress()->getUriWithoutGruu().toStringUriOnlyOrdered(false);
		});
		*/
		for (const auto &[id, chatRoom] : d->mBasicChatRoomsById) {
			if (remoteAddressWithoutGruu.toStringUriOnlyOrdered(false) ==
			    chatRoom->getPeerAddress()->getUriWithoutGruu().toStringUriOnlyOrdered(false)) {
				resultChatRooms.insert(std::make_pair(id, chatRoom));
			}
		}
	} else if (localAddress) {
		auto localAddressWithoutGruu = localAddress->getUriWithoutGruu();
		/* TODO with C++20
		resultChatRooms = d->mBasicChatRoomsById | std::views::filter([&localAddressWithoutGruu](auto &chatRoom) {
		    return localAddressWithoutGruu.toStringUriOnlyOrdered(false) ==
		chatRoom->getLocalAddress()->getUriWithoutGruu().toStringUriOnlyOrdered(false);
		});
		*/
		for (const auto &[id, chatRoom] : d->mBasicChatRoomsById) {
			if (localAddressWithoutGruu.toStringUriOnlyOrdered(false) ==
			    chatRoom->getLocalAddress()->getUriWithoutGruu().toStringUriOnlyOrdered(false)) {
				resultChatRooms.insert(std::make_pair(id, chatRoom));
			}
		}
	} else {
		resultChatRooms = d->mBasicChatRoomsById;
	}

	std::shared_ptr<AbstractChatRoom> chatRoom;
	if (!resultChatRooms.empty()) {
		if (params || !participants.empty()) {
			ConferenceContext referenceConferenceContext(params, participants);
			const auto it = std::find_if(resultChatRooms.begin(), resultChatRooms.end(),
			                             [&referenceConferenceContext](const auto &chatRoomIdPair) {
				                             auto &chatRoom = chatRoomIdPair.second;
				                             ConferenceContext conferenceContext(chatRoom->getCurrentParams(),
											                                     chatRoom->getParticipantAddresses());
				                             return (referenceConferenceContext == conferenceContext);
			                             });

			if (it != resultChatRooms.cend()) {
				chatRoom = it->second;
			}
		} else {
			auto resultSize = resultChatRooms.size();
			if (resultSize > 1) {
				lError() << resultSize
				         << " basic chatrooms have been found but only one will be return by the search function.";
			}
			chatRoom = resultChatRooms.begin()->second;
		}
	}
	return chatRoom;
}

shared_ptr<AbstractChatRoom> Core::findChatRoom(const ConferenceId &conferenceId, bool logIfNotFound) const {
	L_D();
	auto chatRoom = searchChatRoom(nullptr, conferenceId.getLocalAddress(), conferenceId.getPeerAddress(), {});
	if (chatRoom) {
		lDebug() << "Found chat room in RAM for conference ID " << conferenceId << ".";
		return chatRoom;
	}

	auto alreadyExhumedOneOnOne = d->findExhumedChatRoomFromPreviousConferenceId(conferenceId);
	if (alreadyExhumedOneOnOne) {
		lWarning() << conferenceId << " is assigned to already exhumed " << *alreadyExhumedOneOnOne
		           << " with new conference ID " << alreadyExhumedOneOnOne->getConferenceId() << ".";
		return alreadyExhumedOneOnOne;
	}
	if (logIfNotFound) lInfo() << "Unable to find chat room in RAM: " << conferenceId << ".";
	return nullptr;
}

list<shared_ptr<AbstractChatRoom>> Core::findChatRooms(const std::shared_ptr<Address> &peerAddress) const {
	list<shared_ptr<AbstractChatRoom>> output;
	for (const auto &chatRoom : getRawChatRoomList()) {
		if (*chatRoom->getPeerAddress() == *peerAddress) {
			output.push_front(chatRoom);
		}
	}

	return output;
}

shared_ptr<AbstractChatRoom> Core::getOrCreateBasicChatRoom(const ConferenceId &conferenceId) {
	L_D();
	ChatRoom::CapabilitiesMask capabilities({ChatRoom::Capabilities::Basic, ChatRoom::Capabilities::OneToOne});
	auto params = ConferenceParams::fromCapabilities(capabilities, getSharedFromThis());
	shared_ptr<AbstractChatRoom> chatRoom =
	    searchChatRoom(params, conferenceId.getLocalAddress(), conferenceId.getPeerAddress(), {});
	if (chatRoom) {
		return chatRoom;
	}
	chatRoom = d->createBasicChatRoom(conferenceId, params);
	d->insertChatRoom(chatRoom);
	d->insertChatRoomWithDb(chatRoom);
	lInfo() << "Basic " << *chatRoom << " with id " << conferenceId << " has been successfully created";
	return chatRoom;
}

shared_ptr<AbstractChatRoom> Core::getOrCreateBasicChatRoom(const std::shared_ptr<const Address> &localAddress,
                                                            const std::shared_ptr<const Address> &peerAddress) {
	L_D();
	auto chatRoomLocalAddress =
	    (localAddress && localAddress->isValid()) ? localAddress : d->getDefaultLocalAddress(peerAddress, false);
	auto conferenceIdParams = createConferenceIdParams();
	ConferenceId conferenceId(peerAddress, chatRoomLocalAddress, conferenceIdParams);
	return getOrCreateBasicChatRoom(conferenceId);
}

shared_ptr<AbstractChatRoom> Core::getOrCreateBasicChatRoomFromUri(const std::string &localAddressUri,
                                                                   const std::string &peerAddressUri) {
	std::shared_ptr<Address> peerAddress(interpretUrl(peerAddressUri, true));
	if (!peerAddress || !peerAddress->isValid()) {
		lError() << "Cannot make a valid address with: `" << peerAddressUri << "`.";
		return nullptr;
	}
	std::shared_ptr<Address> localAddress(interpretUrl(localAddressUri, true));
	if (!localAddress || !localAddress->isValid()) {
		lError() << "Cannot make a valid address with: `" << localAddressUri << "`.";
		return nullptr;
	}
	return getOrCreateBasicChatRoom(localAddress, peerAddress);
}

void Core::deleteChatRoom(const shared_ptr<AbstractChatRoom> &chatRoom) {
	L_D();
	lInfo() << "Trying to delete " << *chatRoom;

	const ConferenceId &conferenceId = chatRoom->getConferenceId();
	auto chatRoomInCoreMap = searchChatRoom(nullptr, conferenceId.getLocalAddress(), conferenceId.getPeerAddress(), {});
	if (chatRoomInCoreMap) {
		deleteConference(conferenceId);
		d->mBasicChatRoomsById.erase(conferenceId);
		if (auto db = getDatabase()) {
			db.value().get().deleteChatRoom(conferenceId);
		}
	} else {
		lError() << "Unable to delete " << *chatRoom << " because it cannot be found.";
	}
}

const std::string Core::groupChatVersionAsString() {
	std::ostringstream os;
	os << CorePrivate::groupChatProtocolVersion;
	return os.str();
}

const std::string Core::ephemeralVersionAsString() {
	std::ostringstream os;
	os << CorePrivate::ephemeralProtocolVersion;
	return os.str();
}

void CorePrivate::stopChatMessagesAggregationTimer() {
	L_Q();

	if (chatMessagesAggregationTimer) {
		LinphoneCore *cCore = q->getCCore();

		if (cCore && cCore->sal) {
			cCore->sal->cancelTimer(chatMessagesAggregationTimer);
		}

		belle_sip_object_unref(chatMessagesAggregationTimer);
		chatMessagesAggregationTimer = nullptr;
	}

	for (const auto &chatRoom : q->getRawChatRoomList()) {
		chatRoom->notifyAggregatedChatMessages();
	}

	chatMessagesAggregationBackgroundTask.stop();
}

bool Core::isCurrentlyAggregatingChatMessages() const {
	L_D();

	return d->chatMessagesAggregationTimer != nullptr;
}

bool Core::canAggregateChatMessages() const {
	LinphoneCore *cCore = getCCore();
	bool chatMessagesAggregationEnabled = !!linphone_core_get_chat_messages_aggregation_enabled(cCore);
	int chatMessagesAggregationDelay =
	    linphone_config_get_int(linphone_core_get_config(cCore), "sip", "chat_messages_aggregation_delay", 0);
	lDebug() << "Chat messages aggregation enabled? " << chatMessagesAggregationEnabled << " with delay "
	         << chatMessagesAggregationDelay;
	return (chatMessagesAggregationEnabled && chatMessagesAggregationDelay > 0);
}

LinphoneReason
Core::handleChatMessagesAggregation(shared_ptr<AbstractChatRoom> chatRoom, SalOp *op, const SalMessage *sal_msg) {
	L_D();
	if (canAggregateChatMessages()) {
		LinphoneCore *cCore = getCCore();
		int chatMessagesAggregationDelay =
		    linphone_config_get_int(linphone_core_get_config(cCore), "sip", "chat_messages_aggregation_delay", 0);
		if (!d->chatMessagesAggregationTimer) {
			d->chatMessagesAggregationTimer = cCore->sal->createTimer(
			    [d]() -> bool {
				    d->stopChatMessagesAggregationTimer();
				    return false; // BELLE_SIP_STOP
			    },
			    (unsigned int)chatMessagesAggregationDelay, "chat messages aggregation timeout");
		} else {
			belle_sip_source_set_timeout_int64(d->chatMessagesAggregationTimer,
			                                   (unsigned int)chatMessagesAggregationDelay);
		}
		d->chatMessagesAggregationBackgroundTask.start(getSharedFromThis());
	}

	return chatRoom->onSipMessageReceived(op, sal_msg);
}

LinphoneReason Core::onSipMessageReceived(SalOp *op, const SalMessage *sal_msg) {
	L_D();

	LinphoneCore *cCore = getCCore();
	LinphoneReason reason = LinphoneReasonNotAcceptable;
	std::shared_ptr<Address> peerAddress;
	std::shared_ptr<Address> localAddress;

	auto isConferenceServer = conferenceServerEnabled();
	if (isConferenceServer) {
		localAddress = peerAddress = Address::create(op->getToAddress());
	} else {
		peerAddress = Address::create(op->getFromAddress());
		localAddress = Address::create(op->getToAddress());
	}

	shared_ptr<AbstractChatRoom> chatRoom = searchChatRoom(nullptr, localAddress, peerAddress, {});

	// Look up if the sender put down an alternative address and search again the chatroom
	if (!chatRoom) {
		std::string alternativeAddressHeader;
		if (isConferenceServer) {
			alternativeAddressHeader = Conference::kXAlternativeAddressClientHeaderName;
		} else {
			alternativeAddressHeader = Conference::kXAlternativeAddressServerHeaderName;
		}
		const char *alternative_address_str =
		    sal_custom_header_find(op->getRecvCustomHeaders(), alternativeAddressHeader.c_str());
		if (alternative_address_str) {
			if (auto alternativeAddress = Address::create(alternative_address_str);
			    alternativeAddress && alternativeAddress->isValid()) {
				peerAddress = alternativeAddress;
				if (isConferenceServer) {
					localAddress = alternativeAddress;
				}
				chatRoom = searchChatRoom(nullptr, localAddress, peerAddress, {});
			}
		}
	}
	if (chatRoom) {
		bool isBasic = (chatRoom->getCurrentParams()->getChatParams()->getBackend() == ChatParams::Backend::Basic);
		if (isBasic) {
			auto localAccount = guessLocalAccountFromMalformedMessage(localAddress, peerAddress);
			if (localAccount) {
				// We have a match for the from domain and the to username.
				// We may face an IPBPX that sets the To domain to our IP address, which is
				// a terribly stupid idea.
				lWarning() << "Applying workaround to have this existing chat room assigned to a known account.";
				auto oldConfId = chatRoom->getConferenceId();
				ConferenceId conferenceId(peerAddress, localAccount->getAccountParams()->getIdentityAddress(),
				                          createConferenceIdParams());
				if (auto db = getDatabase()) {
					db.value().get().updateChatRoomConferenceId(oldConfId, conferenceId);
				}
				auto basicChatRoom = dynamic_pointer_cast<BasicChatRoom>(chatRoom);
				basicChatRoom->setConferenceId(conferenceId);

				d->mBasicChatRoomsById.erase(oldConfId);
				d->mBasicChatRoomsById[conferenceId] = chatRoom;

				updateChatRoomList();
			}
		}

		reason = handleChatMessagesAggregation(chatRoom, op, sal_msg);
	} else if (!isConferenceServer) {
		const char *session_mode = sal_custom_header_find(op->getRecvCustomHeaders(), "Session-mode");
		/* Client mode but check that it is really for basic chatroom before creating it.*/
		if (session_mode && strcasecmp(session_mode, "true") == 0) {
			lError() << "Message is received in the context of chatroom with " << *peerAddress
			         << " we have no context for.";
			reason = LinphoneReasonNotAcceptable;
		} else {
			auto localAccount = guessLocalAccountFromMalformedMessage(localAddress, peerAddress);
			if (localAccount) {
				// We have a match for the from domain and the to username.
				// We may face an IPBPX that sets the To domain to our IP address, which is
				// a terribly stupid idea.
				lWarning() << "Applying workaround to have this chat room assigned to a known account.";
				localAddress = localAccount->getAccountParams()->getIdentityAddress();
			}
			ConferenceId conferenceId(peerAddress, localAddress, createConferenceIdParams());
			chatRoom = getOrCreateBasicChatRoom(conferenceId);
			if (chatRoom) {
				reason = handleChatMessagesAggregation(chatRoom, op, sal_msg);
			}
		}
	} else {
		/* Server mode but chatroom not found. */
		lError() << "The core has been configured as a conference server, therefore the chatroom with peer address "
		         << *peerAddress << " must be created beforehand.";
		reason = LinphoneReasonNotFound;
	}

	auto callId = op->getCallId();
	if (!callId.empty() && d->lastPushReceivedCallId == callId) {
		lInfo() << "Chat message Call-ID matches last push received Call-ID, stopping push background task";
		d->lastPushReceivedCallId = "";
		d->pushReceivedBackgroundTask.stop();
		static_cast<PlatformHelpers *>(cCore->platform_helper)->stopPushService();
	}

	return reason;
}

void Core::setImdnToEverybodyThreshold(const int threshold) {
	mImdnToEverybodyThreshold = threshold;
}

int Core::getImdnToEverybodyThreshold() const {
	return mImdnToEverybodyThreshold;
}

void Core::enableEmptyChatroomsDeletion(const bool enable) {
	mDeleteEmptyChatrooms = enable;
}

bool Core::emptyChatroomsDeletionEnabled() const {
	return mDeleteEmptyChatrooms;
}

unsigned int Core::getRemainingUploadFileCount() const {
	return mRemainingUploadFileCount;
}

void Core::incrementRemainingUploadFileCount() {
	LinphoneCore *cCore = getCCore();
	if ((mRemainingDownloadFileCount == 0) && (mRemainingUploadFileCount == 0)) {
		static_cast<PlatformHelpers *>(cCore->platform_helper)->startFileTransferService();
	}
	mRemainingUploadFileCount++;
	linphone_core_notify_remaining_number_of_file_transfer_changed(cCore, mRemainingDownloadFileCount,
	                                                               mRemainingUploadFileCount);
}

void Core::decrementRemainingUploadFileCount() {
	if (mRemainingUploadFileCount == 0) {
		lFatal() << "Unexpectedly reaching negative upload file count";
	}
	mRemainingUploadFileCount--;
	LinphoneCore *cCore = getCCore();
	linphone_core_notify_remaining_number_of_file_transfer_changed(cCore, mRemainingDownloadFileCount,
	                                                               mRemainingUploadFileCount);
	if ((mRemainingDownloadFileCount == 0) && (mRemainingUploadFileCount == 0)) {
		static_cast<PlatformHelpers *>(cCore->platform_helper)->stopFileTransferService();
	}
}

unsigned int Core::getRemainingDownloadFileCount() const {
	return mRemainingDownloadFileCount;
}

void Core::incrementRemainingDownloadFileCount() {
	LinphoneCore *cCore = getCCore();
	if ((mRemainingDownloadFileCount == 0) && (mRemainingUploadFileCount == 0)) {
		static_cast<PlatformHelpers *>(cCore->platform_helper)->startFileTransferService();
	}
	mRemainingDownloadFileCount++;
	linphone_core_notify_remaining_number_of_file_transfer_changed(cCore, mRemainingDownloadFileCount,
	                                                               mRemainingUploadFileCount);
}

void Core::decrementRemainingDownloadFileCount() {
	if (mRemainingDownloadFileCount == 0) {
		lFatal() << "Unexpectedly reaching negative dowload file count";
	}
	mRemainingDownloadFileCount--;
	LinphoneCore *cCore = getCCore();
	linphone_core_notify_remaining_number_of_file_transfer_changed(cCore, mRemainingDownloadFileCount,
	                                                               mRemainingUploadFileCount);
	if ((mRemainingDownloadFileCount == 0) && (mRemainingUploadFileCount == 0)) {
		static_cast<PlatformHelpers *>(cCore->platform_helper)->stopFileTransferService();
	}
}

int Core::getMaxDelayToEditRetractAlreadySentMessage() {
	if (mMaxDelayToEditRetractAlreadySentMessage == -1) {
		LinphoneCore *cCore = getCCore();
		LinphoneConfig *config = linphone_core_get_config(cCore);
		mMaxDelayToEditRetractAlreadySentMessage = linphone_config_get_int(
		    config, "chat", "max_delay_to_edit_retract_already_sent_message", 84600); // 24 hours
	}
	return mMaxDelayToEditRetractAlreadySentMessage;
}

void Core::setMaxDelayToEditRetractAlreadySentMessage(int maxDelayInSeconds) {
	LinphoneCore *cCore = getCCore();
	LinphoneConfig *config = linphone_core_get_config(cCore);
	linphone_config_set_int(config, "chat", "max_delay_to_edit_retract_already_sent_message", maxDelayInSeconds);
	mMaxDelayToEditRetractAlreadySentMessage = maxDelayInSeconds;
}

void Core::enableChatMessageFileDeletion(bool enabled) {
	mFileContentIsToBeDeleted = enabled;
	if (linphone_core_ready(getCCore())) {
		LinphoneConfig *config = linphone_core_get_config(getCCore());
		linphone_config_set_int(config, "chat", "delete_contents", enabled ? 1 : 0);
	}
}

void Core::setFileContentsDirectories(const std::list<std::string> &directories) {
	mFileContentsDirs.mList = directories;
}

const ListHolder<std::string> &Core::getFileContentsDirectories() const {
	return mFileContentsDirs;
}

bool Core::chatMessageFileDeletionEnabled() const {
	if (mFileContentIsToBeDeleted == -1) {
		LinphoneConfig *config = linphone_core_get_config(getCCore());
		mFileContentIsToBeDeleted = linphone_config_get_int(config, "chat", "delete_contents", 0);
	}
	return mFileContentIsToBeDeleted == 1 ? true : false;
}

/*
 * For security, only files within the directories specified by setFileContentsDirectories() are considered
 * for deletion. .
 * The [chat]/delete_contents controls enablement of this feature, which FALSE by default.
 */
bool Core::fileContentIsToBeDeleted(const std::string &filepath) {
	if (!chatMessageFileDeletionEnabled()) return false;
	for (const auto &directory : mFileContentsDirs.mList) {
		if (filepath.find(directory) == 0) {
			return true;
		}
	}
	lInfo() << "'" << filepath << "' will not be deleted because it is not in the authorized directories.";
	return false;
}

/* This method calls fileContentIsToBeDeleted() for each element in the path list.
 * It can be used for deleting files from a single ChatMessage, or a whole ChatRoom */
void Core::deleteFileContentsIfNecessary(const std::list<std::string> &paths) {
	for (auto &path : paths) {
		if (fileContentIsToBeDeleted(path)) {
			if (::remove(path.c_str()) != 0) {
				lWarning() << "Cannot remove file '" << path << "': " << strerror(errno);
			} else {
				lInfo() << "'" << path << " deleted.";
			}
		}
	}
}

bool Core::unifyChatRoomAddresses() {
	bool success = true;
	if (conferenceServerEnabled() && (linphone_core_get_global_state(getCCore()) != LinphoneGlobalStartup)) {
		auto chatRooms = getChatRooms();
		for (auto chatRoom : chatRooms) {
			success &= chatRoom->unifyConferenceAddress();
		}
	}
	return success;
}

void Core::enableChatRoomAddressUnification(bool enable) {
	mPerformChatRoomAddressUnification = enable;
}

bool Core::chatRoomAddressUnificationEnabled() const {
	return mPerformChatRoomAddressUnification;
}

LINPHONE_END_NAMESPACE
