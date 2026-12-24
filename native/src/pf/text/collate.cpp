// Domain: native-server
#include "pf/text/collate.hpp"

#include <memory>
#include <stdexcept>
#include <unicode/coll.h>
#include <unicode/unistr.h>

namespace pf::text {
namespace {

std::unique_ptr<const icu::Collator> make_collator(const icu::Locale& locale) {
	UErrorCode status = U_ZERO_ERROR;
	std::unique_ptr<icu::Collator> collator(icu::Collator::createInstance(locale, status));
	if (U_FAILURE(status)) throw std::runtime_error(u_errorName(status));

	//Intl.Collator の sort / variant。V8 と同じく正準等価な文字列を同じとみなす。
	collator->setStrength(icu::Collator::TERTIARY);
	collator->setAttribute(UCOL_NORMALIZATION_MODE, UCOL_ON, status);
	if (U_FAILURE(status)) throw std::runtime_error(u_errorName(status));
	return collator;
}

const icu::Collator& collator_for(Locale locale) {
	if (locale == Locale::ja) {
		static const auto ja = make_collator(icu::Locale::getJapanese());
		return *ja;
	}
	static const auto en_us = make_collator(icu::Locale::getUS());
	return *en_us;
}

}

int js_locale_compare(std::string_view a, std::string_view b, Locale locale) {
	const auto left = icu::UnicodeString::fromUTF8(a);
	const auto right = icu::UnicodeString::fromUTF8(b);
	UErrorCode status = U_ZERO_ERROR;
	const auto result = collator_for(locale).compare(left, right, status);
	if (U_FAILURE(status)) throw std::runtime_error(u_errorName(status));
	return result;
}

}
