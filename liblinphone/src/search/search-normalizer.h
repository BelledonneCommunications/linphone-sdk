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

#ifndef _L_SEARCH_NORMALIZER_H_
#define _L_SEARCH_NORMALIZER_H_

#include <string>

#include "linphone/utils/general.h"

LINPHONE_BEGIN_NAMESPACE

/**
 * Normalizes UTF-8 strings for case- and diacritic-insensitive contact search and sorting.
 *
 * Performs locale-independent ASCII lowercasing, folds Latin-1 Supplement (U+00C0..U+00FF)
 * and Latin Extended-A (U+0100..U+017F) characters to their base lowercase ASCII equivalents,
 * strips NFD combining diacritical marks (U+0300..U+036F), and case-folds basic Cyrillic
 * (U+0400..U+042F, with Ё/ё folded to е).
 */
class SearchNormalizer {
public:
	SearchNormalizer() = default;
	~SearchNormalizer() = default;

	std::string normalize(const std::string &input) const;

private:
	// Latin-1 Supplement: U+00C0..U+00FF (UTF-8: 0xC3 0x80..0xBF)
	static const char *const sLatin1Fold[64];
	// Latin Extended-A: U+0100..U+017F (UTF-8: 0xC4 0x80..0xBF and 0xC5 0x80..0xBF)
	static const char *const sLatinExtAFold[128];
};

LINPHONE_END_NAMESPACE

#endif // _L_SEARCH_NORMALIZER_H_
