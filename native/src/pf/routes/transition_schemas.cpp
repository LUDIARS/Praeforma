// Domain: screen-flow
#include "pf/routes/transition_schemas.hpp"

namespace pf::routes {

bool is_transition_trigger(const std::string& text) {
	if (text == "tap" || text == "submit" || text == "timeout") return true;
	const std::string prefix = "event:";
	if (text.compare(0, prefix.size(), prefix) != 0) return false;
	const std::size_t n = text.size() - prefix.size();
	if (n < 1 || n > 80) return false;
	for (std::size_t i = prefix.size(); i < text.size(); ++i) {
		const char c = text[i];
		const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.' || c == '-';
		if (!ok) return false;
	}
	return true;
}

std::shared_ptr<zod::ObjectSchema> transition_create_schema() {
	using namespace zod;
	static const auto schema = object({
		{ "from_layout_id", string()->min(1) },
		{ "source_object_id", nullish(string()->min(1)) },
		{ "to_layout_id", string()->min(1) },
		{ "trigger", default_(string()->regex(is_transition_trigger), "tap") },
		{ "condition", default_(string()->max(500), "") },
		{ "label", nullish(string()->max(200)) },
		{ "ordinal", default_(number()->int_()->min(0), 0) },
	});
	return schema;
}

std::shared_ptr<zod::ObjectSchema> transition_update_schema() {
	using namespace zod;
	static const auto schema = transition_create_schema()->partial()->extend({ { "version", number()->int_()->positive() } });
	return schema;
}

}
