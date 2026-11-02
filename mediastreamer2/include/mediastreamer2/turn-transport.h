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

#pragma once

#include <optional>
#include <string>

#include "mediastreamer2/mscommon.h"
#include "ortp/str_utils.h"

namespace mediastreamer::nat {

enum class TurnTransport {
	Udp,
	Tcp,
	Tls,
};

MS2_PUBLIC std::string turnTransportAsString(TurnTransport transport);
MS2_PUBLIC std::optional<TurnTransport> turnTransportFromString(const std::string &transport);

OrtpTurnTransport toOrtpTurnTransport(TurnTransport transport);
TurnTransport fromOrtpTurnTransport(OrtpTurnTransport transport);

}; // namespace mediastreamer::nat