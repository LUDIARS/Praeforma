// Domain: service-link
#include "pf/areas/a12_service_link/link_config.hpp"

#include <algorithm>
#include <charconv>
#include <stdexcept>
#include <string_view>

#include "lapilli/text.hpp"

namespace pf::service_link {

namespace {

//変数の名前は、どれも PRAEFORMA_SERVICE_LINK_ で始まる
std::string named(std::string_view name) { return "PRAEFORMA_SERVICE_LINK_" + std::string(name); }

//Vault や環境変数で、改行を \n の 2 文字で渡した PEM を戻す
std::string unescaped_pem(std::string pem) {
	for (std::size_t at = 0; (at = pem.find("\\n", at)) != std::string::npos; ++at) pem.replace(at, 2, "\n");
	return pem;
}

std::uint16_t read_port(const std::string& text, int http_port) {
	std::uint16_t value = 0;
	const char* const end = text.data() + text.size();
	const auto [ptr, ec] = std::from_chars(text.data(), end, value);
	if (ec != std::errc{} || ptr != end || value == 0) throw std::invalid_argument(named("PORT") + " must be an integer between 1 and 65535");
	if (value == http_port) throw std::invalid_argument(named("PORT") + " must differ from PRAEFORMA_PORT");
	return value;
}

std::vector<std::string> read_fingerprints(const std::string& text) {
	std::vector<std::string> out;
	for (std::size_t from = 0; from <= text.size();) {
		const std::size_t comma = std::min(text.find(',', from), text.size());
		out.push_back(lapilli::text::js_trim(text.substr(from, comma - from)));
		from = comma + 1;
	}
	const auto valid = [](const std::string& key) { return key.size() == 64 && key.find_first_not_of("0123456789abcdef") == std::string::npos; };
	if (out.size() > 2 || !std::ranges::all_of(out, valid)) {
		throw std::invalid_argument(named("CERNERE_KEYS") + " must be one or two SHA-256 fingerprints (64 lowercase hex digits, separated by a comma)");
	}
	return out;
}

}

std::optional<LinkConfig> load_link_config(const EnvLookup& env, int http_port, bool local_mode) {
	const auto value = [&env](std::string_view name) { return lapilli::text::js_trim(env(named(name)).value_or("")); };
	LinkConfig out;
	out.private_key_pem = unescaped_pem(value("KEY"));
	if (out.private_key_pem.empty()) {
		//ほかの値だけがあるのは、鍵の渡し忘れ。黙って閉じたままにしない
		for (const char* name : { "NAME", "PORT", "CERNERE_KEYS", "CERNERE_URL", "CONCORDIA", "CONCORDIA_URL", "WRITES", "OWNER", "CLIENT_ID", "CLIENT_SECRET" }) {
			if (!value(name).empty()) throw std::invalid_argument(named(name) + " requires " + named("KEY"));
		}
		return std::nullopt;
	}
	if (std::string name = value("NAME"); !name.empty()) out.service = std::move(name);
	if (const std::string port = value("PORT"); !port.empty()) out.port = read_port(port, http_port);
	const auto url = [&value](std::string_view name) {
		std::string text = value(name);
		if (!text.empty() && !text.starts_with("wss://")) throw std::invalid_argument(named(name) + " must start with wss://");
		return text;
	};
	out.cernere_url = url("CERNERE_URL");
	out.concordia_url = url("CONCORDIA_URL");
	const auto enabled = [&value](std::string_view name) {
		const std::string text = value(name);
		if (!text.empty() && text != "1") throw std::invalid_argument(named(name) + " must be 1 or empty");
		return text == "1";
	};
	out.concordia = enabled("CONCORDIA");
	out.writes = enabled("WRITES");
	out.owner = value("OWNER");
	if (!out.owner.empty() && !(out.writes && local_mode)) throw std::invalid_argument(named("OWNER") + " is only for the local mode with " + named("WRITES") + "=1");
	if (!out.concordia && !out.concordia_url.empty()) throw std::invalid_argument(named("CONCORDIA_URL") + " requires " + named("CONCORDIA") + "=1");
	out.client_id = value("CLIENT_ID");
	out.client_secret = value("CLIENT_SECRET");
	for (const char* name : { "CERNERE_KEYS", "CLIENT_ID", "CLIENT_SECRET" }) {
		if (value(name).empty()) throw std::invalid_argument(named("KEY") + " requires " + named(name));
	}
	out.cernere_keys = read_fingerprints(value("CERNERE_KEYS"));
	return out;
}

}
