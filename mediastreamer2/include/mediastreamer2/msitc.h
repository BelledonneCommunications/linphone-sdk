/*
 * Copyright (c) 2010-2022 Belledonne Communications SARL.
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
#ifndef msitc_h
#define msitc_h

#include <mediastreamer2/msfilter.h>

#define MS_ITC_SINK_CONNECT MS_FILTER_METHOD(MS_ITC_SINK_ID, 0, MSFilter)

/* Optional source-side guard for a recording segment: lock the codec and
 * clock rate and discard packets after an incompatible format change. */
typedef struct _MSItcFormatLock {
	bool_t enabled;
	const MSFmtDescriptor *fmt; /**< Format snapshot returned when enabling the guard. */
} MSItcFormatLock;
#define MS_ITC_SOURCE_LOCK_FORMAT MS_FILTER_METHOD(MS_ITC_SOURCE_ID, 0, MSItcFormatLock)
#define MS_ITC_SOURCE_FORMAT_CHANGED MS_FILTER_METHOD(MS_ITC_SOURCE_ID, 1, bool_t)

#endif
