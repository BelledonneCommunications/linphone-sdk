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

#include "search-normalizer.h"

LINPHONE_BEGIN_NAMESPACE

// clang-format off
// U+00C0..U+00FF (UTF-8: 0xC3 0x80..0xBF). nullptr keeps the original UTF-8 sequence.
const char *const SearchNormalizer::sLatin1Fold[64] = {
    // U+00C0..U+00CF: À Á Â Ã Ä Å Æ Ç È É Ê Ë Ì Í Î Ï
    "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
    // U+00D0..U+00DF: Ð Ñ Ò Ó Ô Õ Ö × Ø Ù Ú Û Ü Ý Þ ß
    "d", "n", "o", "o", "o", "o", "o", nullptr, "o", "u", "u", "u", "u", "y", "th", "ss",
    // U+00E0..U+00EF: à á â ã ä å æ ç è é ê ë ì í î ï
    "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
    // U+00F0..U+00FF: ð ñ ò ó ô õ ö ÷ ø ù ú û ü ý þ ÿ
    "d", "n", "o", "o", "o", "o", "o", nullptr, "o", "u", "u", "u", "u", "y", "th", "y",
};

// U+0100..U+017F (UTF-8: 0xC4 0x80..0xBF, 0xC5 0x80..0xBF).
const char *const SearchNormalizer::sLatinExtAFold[128] = {
    // U+0100..U+010F: Ā ā Ă ă Ą ą Ć ć Ĉ ĉ Ċ ċ Č č Ď ď
    "a", "a", "a", "a", "a", "a", "c", "c", "c", "c", "c", "c", "c", "c", "d", "d",
    // U+0110..U+011F: Đ đ Ē ē Ĕ ĕ Ė ė Ę ę Ě ě Ĝ ĝ Ğ ğ
    "d", "d", "e", "e", "e", "e", "e", "e", "e", "e", "e", "e", "g", "g", "g", "g",
    // U+0120..U+012F: Ġ ġ Ģ ģ Ĥ ĥ Ħ ħ Ĩ ĩ Ī ī Ĭ ĭ Į į
    "g", "g", "g", "g", "h", "h", "h", "h", "i", "i", "i", "i", "i", "i", "i", "i",
    // U+0130..U+013F: İ ı Ĳ ĳ Ĵ ĵ Ķ ķ ĸ Ĺ ĺ Ļ ļ Ľ ľ Ŀ
    "i", "i", "ij", "ij", "j", "j", "k", "k", "k", "l", "l", "l", "l", "l", "l", "l",
    // U+0140..U+014F: ŀ Ł ł Ń ń Ņ ņ Ň ň ŉ Ŋ ŋ Ō ō Ŏ ŏ
    "l", "l", "l", "n", "n", "n", "n", "n", "n", "n", "n", "n", "o", "o", "o", "o",
    // U+0150..U+015F: Ő ő Œ œ Ŕ ŕ Ŗ ŗ Ř ř Ś ś Ŝ ŝ Ş ş
    "o", "o", "oe", "oe", "r", "r", "r", "r", "r", "r", "s", "s", "s", "s", "s", "s",
    // U+0160..U+016F: Š š Ţ ţ Ť ť Ŧ ŧ Ũ ũ Ū ū Ŭ ŭ Ů ů
    "s", "s", "t", "t", "t", "t", "t", "t", "u", "u", "u", "u", "u", "u", "u", "u",
    // U+0170..U+017F: Ű ű Ų ų Ŵ ŵ Ŷ ŷ Ÿ Ź ź Ż ż Ž ž ſ
    "u", "u", "u", "u", "w", "w", "y", "y", "y", "z", "z", "z", "z", "z", "z", "s",
};
// clang-format on

std::string SearchNormalizer::normalize(const std::string &input) const {
	std::string result;
	result.reserve(input.length());

	const size_t len = input.length();
	for (size_t i = 0; i < len; ++i) {
		unsigned char c = static_cast<unsigned char>(input[i]);

		if (c < 0x80) {
			// Single-byte ASCII (U+0000..U+007F): locale-independent lowercasing
			if (c >= 'A' && c <= 'Z') {
				c = static_cast<unsigned char>(c + ('a' - 'A'));
			}
			result.push_back(static_cast<char>(c));
		} else if (c == 0xC3 && i + 1 < len) {
			// Latin-1 Supplement (U+00C0..U+00FF, UTF-8: 0xC3 0x80..0xBF): fold accents and case to base ASCII
			unsigned char c2 = static_cast<unsigned char>(input[i + 1]);
			if ((c2 & 0xC0) == 0x80) {
				const char *folded = sLatin1Fold[c2 - 0x80];
				if (folded != nullptr) {
					result.append(folded);
				} else {
					// Preserve non-letter symbols (× and ÷)
					result.push_back(static_cast<char>(c));
					result.push_back(static_cast<char>(c2));
				}
				++i;
			} else {
				// Invalid continuation byte: preserve raw byte
				result.push_back(static_cast<char>(c));
			}
		} else if ((c == 0xC4 || c == 0xC5) && i + 1 < len) {
			// Latin Extended-A (U+0100..U+017F, UTF-8: 0xC4/0xC5 0x80..0xBF): fold accents and case to base ASCII
			unsigned char c2 = static_cast<unsigned char>(input[i + 1]);
			if ((c2 & 0xC0) == 0x80) {
				const size_t idx = static_cast<size_t>((c - 0xC4) * 64 + (c2 - 0x80));
				result.append(sLatinExtAFold[idx]);
				++i;
			} else {
				result.push_back(static_cast<char>(c));
			}
		} else if (c == 0xCC && i + 1 < len) {
			// NFD Combining Diacritical Marks (U+0300..U+033F, UTF-8: 0xCC 0x80..0xBF): strip combining accents
			unsigned char c2 = static_cast<unsigned char>(input[i + 1]);
			if ((c2 & 0xC0) == 0x80) {
				++i;
			} else {
				result.push_back(static_cast<char>(c));
			}
		} else if (c == 0xCD && i + 1 < len) {
			// NFD Combining Diacritical Marks (U+0340..U+036F, UTF-8: 0xCD 0x80..0xAF): strip combining accents;
			// preserve other code points in the 0xCD lead-byte range (U+0370..U+037F, Greek & Coptic)
			unsigned char c2 = static_cast<unsigned char>(input[i + 1]);
			if (c2 >= 0x80 && c2 <= 0xAF) {
				++i;
			} else if ((c2 & 0xC0) == 0x80) {
				result.push_back(static_cast<char>(c));
				result.push_back(static_cast<char>(c2));
				++i;
			} else {
				result.push_back(static_cast<char>(c));
			}
		} else if (c == 0xD0 && i + 1 < len) {
			// Cyrillic (U+0400..U+043F, UTF-8: 0xD0 0x80..0xBF): case-fold uppercase ranges and fold Ё -> е
			unsigned char c2 = static_cast<unsigned char>(input[i + 1]);
			if ((c2 & 0xC0) == 0x80) {
				if (c2 == 0x81) {
					// Cyrillic Ё (U+0401) -> е (U+0435)
					result.push_back(static_cast<char>(0xD0));
					result.push_back(static_cast<char>(0xB5));
				} else if (c2 >= 0x80 && c2 <= 0x8F) {
					// Cyrillic U+0400..U+040F (Є, І, Ї, Ў, etc.) -> U+0450..U+045F
					result.push_back(static_cast<char>(0xD1));
					result.push_back(static_cast<char>(c2 + 0x10));
				} else if (c2 >= 0x90 && c2 <= 0x9F) {
					// Cyrillic U+0410..U+041F (А..П) -> U+0430..U+043F (а..п)
					result.push_back(static_cast<char>(0xD0));
					result.push_back(static_cast<char>(c2 + 0x20));
				} else if (c2 >= 0xA0 && c2 <= 0xAF) {
					// Cyrillic U+0420..U+042F (Р..Я) -> U+0440..U+044F (р..я)
					result.push_back(static_cast<char>(0xD1));
					result.push_back(static_cast<char>(c2 - 0x20));
				} else {
					// Already lowercase Cyrillic U+0430..U+043F (а..п)
					result.push_back(static_cast<char>(c));
					result.push_back(static_cast<char>(c2));
				}
				++i;
			} else {
				result.push_back(static_cast<char>(c));
			}
		} else if (c == 0xD1 && i + 1 < len) {
			// Cyrillic (U+0440..U+047F, UTF-8: 0xD1 0x80..0xBF): fold ё -> е, preserve other characters
			unsigned char c2 = static_cast<unsigned char>(input[i + 1]);
			if ((c2 & 0xC0) == 0x80) {
				if (c2 == 0x91) {
					// Cyrillic ё (U+0451) -> е (U+0435)
					result.push_back(static_cast<char>(0xD0));
					result.push_back(static_cast<char>(0xB5));
				} else {
					result.push_back(static_cast<char>(c));
					result.push_back(static_cast<char>(c2));
				}
				++i;
			} else {
				result.push_back(static_cast<char>(c));
			}
		} else if (c == 0xE1 && i + 2 < len && static_cast<unsigned char>(input[i + 1]) == 0xBA &&
		           static_cast<unsigned char>(input[i + 2]) == 0x9E) {
			// Latin Capital Letter Sharp S ẞ (U+1E9E, UTF-8: 0xE1 0xBA 0x9E) -> "ss" (matches ß folding)
			result.append("ss");
			i += 2;
		} else if (c >= 0xC0) {
			// Any other multi-byte UTF-8 sequence: copy lead byte and continuation bytes unchanged
			result.push_back(static_cast<char>(c));
			while (i + 1 < len && (static_cast<unsigned char>(input[i + 1]) & 0xC0) == 0x80) {
				result.push_back(input[++i]);
			}
		} else {
			// Orphan UTF-8 continuation byte (0x80..0xBF): preserve as-is
			result.push_back(static_cast<char>(c));
		}
	}

	return result;
}

LINPHONE_END_NAMESPACE
