// Domain: collaborative-editing
#include "pf/areas/a02_collab/message.hpp"

#include <stdexcept>

#include "lapilli/text.hpp"
#include "portus/json.hpp"

namespace pf::collab {

namespace {

//入れ子の上限 (Node 版の ws/collab.ts と同じ)
constexpr std::size_t max_depth = 1000;

std::optional<std::string> string_member(const portus::Json& value, std::string_view key) {
	const portus::Json* member = value.find(key);
	return member && member->is_string() ? std::optional(member->as_string()) : std::nullopt;
}

}

Message parse_message(std::string_view bytes) {
	Message out;
	portus::Json value;
	try {
		portus::JsonParseLimits limits;
		limits.max_depth = max_depth;
		//配送では対にならないサロゲートのエスケープを JSON.stringify と同じく元の形で返す
		limits.lone_surrogates = portus::JsonLoneSurrogate::keep;
		value = portus::Json::parse(lapilli::text::sanitize_utf8(bytes), limits);
	} catch (const portus::JsonError&) {
		return out;
	}
	out.is_json = true;
	out.is_null = value.is_null();
	out.type = string_member(value, "type");
	out.token = string_member(value, "token");
	out.op = string_member(value, "op");
	out.target_kind = string_member(value, "target_kind");
	out.target_id = string_member(value, "target_id");
	if (const portus::Json* payload = value.find("payload"); payload && !payload->is_null()) out.payload = payload->dump();
	if (const portus::Json* version = value.find("prev_version"); version && version->is_number()) out.prev_version = version->as_number();
	return out;
}

std::string db_text(std::string_view value) {
	std::string out(value);
	for (std::size_t i = 0; i < out.size(); ++i) {
		const auto byte = [&](std::size_t at) { return static_cast<unsigned char>(out[at]); };
		if (byte(i) == 0) throw std::runtime_error("invalid byte sequence for encoding \"UTF8\": 0x00");
		//WTF-8 のサロゲート (ED A0 80〜ED BF BF)
		if (byte(i) == 0xED && i + 2 < out.size() && byte(i + 1) >= 0xA0) out.replace(i, 3, "\xEF\xBF\xBD");
	}
	return out;
}

}
