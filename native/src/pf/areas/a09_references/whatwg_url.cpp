// Domain: reference-materials
#include "pf/areas/a09_references/whatwg_url.hpp"

#include <algorithm>
#include <memory>
#include <stdexcept>
#include <vector>

#include <unicode/bytestream.h>
#include <unicode/idna.h>
#include <unicode/stringpiece.h>
#include <unicode/uchar.h>
#include <unicode/unistr.h>

#include "lapilli/text.hpp"
#include "lapilli/url.hpp"
#include "pf/numeric.hpp"

namespace pf::references {

namespace {

bool is_alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_hex(char c) { return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }

//パーセント符号化の集合。C0 制御・DEL・非 ASCII はどれでも符号化する。extra は足す文字
std::string encode(std::string_view text, std::string_view extra) {
	static constexpr char hex[] = "0123456789ABCDEF";
	std::string out;
	for (const char ch : text) {
		const auto c = static_cast<unsigned char>(ch);
		if (c < 0x20 || c > 0x7E || extra.find(ch) != std::string_view::npos) {
			out += '%';
			out += hex[c >> 4];
			out += hex[c & 15];
		} else {
			out += ch;
		}
	}
	return out;
}
constexpr std::string_view path_set = " \"#<>?`{}";	//Node 22 は ^ を符号化しない
constexpr std::string_view userinfo_set = " \"#<>?^`{}/:;=@[\\]|";
constexpr std::string_view query_set = " \"#<>";
constexpr std::string_view fragment_set = " \"<>`";
constexpr std::string_view special_query_set = " \"#<>'";

bool forbidden_host(char c) {
	return c == '\0' || std::string_view("\t\n\r #/:<>?@[\\]^|").find(c) != std::string_view::npos;
}
bool forbidden_domain(char c) {
	const auto u = static_cast<unsigned char>(c);
	return forbidden_host(c) || u <= 0x1F || c == '%' || u == 0x7F;
}

//双方向の文字の決まり (RFC 5893)。Node の URL (ada) は右から左の文字を含むラベルだけを見て、先頭の文字が L かどうかだけで読み方を分ける。
//  ICU の UIDNA_CHECK_BIDI はドメイン全体を見て数字で始まるラベルも拒むので使わない
bool valid_bidi_label(const std::u32string& label) {
	bool rtl = false;
	std::size_t end = 0;	//最後の NSM でない文字の次
	for (std::size_t i = 0; i < label.size(); ++i) {
		const auto d = u_charDirection(static_cast<UChar32>(label[i]));
		if (d == U_RIGHT_TO_LEFT || d == U_RIGHT_TO_LEFT_ARABIC || d == U_ARABIC_NUMBER) rtl = true;
		if (d != U_DIR_NON_SPACING_MARK) end = i + 1;
	}
	if (!rtl) return true;
	if (u_charDirection(static_cast<UChar32>(label[0])) == U_LEFT_TO_RIGHT) {
		//L で始まるラベルは、最後の文字のほかに R・AL・AN があれば拒む (ada は最後の文字を見ない)
		for (std::size_t i = 0; i + 1 < end; ++i) {
			const auto d = u_charDirection(static_cast<UChar32>(label[i]));
			if (d == U_RIGHT_TO_LEFT || d == U_RIGHT_TO_LEFT_ARABIC || d == U_ARABIC_NUMBER) return false;
		}
		return true;
	}
	bool european = false, arabic = false;
	for (std::size_t i = 0; i < end; ++i) {
		switch (u_charDirection(static_cast<UChar32>(label[i]))) {
		case U_EUROPEAN_NUMBER: european = true; break;
		case U_ARABIC_NUMBER: arabic = true; break;
		case U_RIGHT_TO_LEFT: case U_RIGHT_TO_LEFT_ARABIC: break;
		case U_EUROPEAN_NUMBER_SEPARATOR: case U_COMMON_NUMBER_SEPARATOR: case U_EUROPEAN_NUMBER_TERMINATOR:
		case U_OTHER_NEUTRAL: case U_BOUNDARY_NEUTRAL: case U_DIR_NON_SPACING_MARK:
			if (i + 1 == end) return false;	//終わりは R・AL・EN・AN
			break;
		default: return false;
		}
	}
	return !(european && arabic);
}

bool valid_bidi(const icu::UnicodeString& domain) {
	std::u32string label;
	for (std::int32_t i = 0; i < domain.length();) {
		const UChar32 c = domain.char32At(i);
		i += U16_LENGTH(c);
		if (c != '.') label += static_cast<char32_t>(c);
		if (c == '.' || i >= domain.length()) {
			if (!valid_bidi_label(label)) return false;
			label.clear();
		}
	}
	return true;
}

//domain to ASCII (beStrict = false)。だめなら空
std::optional<std::string> domain_to_ascii(const std::string& domain) {
	const std::string lower = lapilli::text::ascii_lower(domain);
	const bool ascii = std::all_of(lower.begin(), lower.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; });
	if (ascii && lower.find("xn--") == std::string::npos) return lower;
	UErrorCode status = U_ZERO_ERROR;
	static const std::unique_ptr<const icu::IDNA> idna(icu::IDNA::createUTS46Instance(
		UIDNA_CHECK_CONTEXTJ | UIDNA_NONTRANSITIONAL_TO_ASCII | UIDNA_NONTRANSITIONAL_TO_UNICODE, status));
	if (U_FAILURE(status) || !idna) throw std::runtime_error("idna unavailable");
	icu::IDNAInfo info;
	std::string out;
	icu::StringByteSink<std::string> sink(&out);
	idna->nameToASCII_UTF8(icu::StringPiece(domain.data(), checked_narrow<std::int32_t>(domain.size())), sink, info, status);
	//CheckHyphens = false・VerifyDnsLength = false なので、この 6 つは誤りにしない
	const std::uint32_t errors = info.getErrors() & ~static_cast<std::uint32_t>(UIDNA_ERROR_EMPTY_LABEL | UIDNA_ERROR_LABEL_TOO_LONG
		| UIDNA_ERROR_DOMAIN_NAME_TOO_LONG | UIDNA_ERROR_LEADING_HYPHEN | UIDNA_ERROR_TRAILING_HYPHEN | UIDNA_ERROR_HYPHEN_3_4);
	if (U_FAILURE(status) || errors != 0) return std::nullopt;
	icu::IDNAInfo unicode_info;
	icu::UnicodeString unicode;
	idna->nameToUnicode(icu::UnicodeString::fromUTF8(out), unicode, unicode_info, status);
	if (U_FAILURE(status) || !valid_bidi(unicode)) return std::nullopt;
	return out;
}

//最後の段が数 (10 進か 0x) なら IPv4 として読む
bool ends_in_number(std::string_view host) {
	if (!host.empty() && host.back() == '.') host.remove_suffix(1);
	const auto dot = host.rfind('.');
	std::string_view last = dot == std::string_view::npos ? host : host.substr(dot + 1);
	if (last.empty()) return false;
	if (std::all_of(last.begin(), last.end(), is_digit)) return true;
	if (last.size() < 2 || last[0] != '0' || (last[1] != 'x' && last[1] != 'X')) return false;
	last.remove_prefix(2);
	return std::all_of(last.begin(), last.end(), is_hex);
}

std::optional<std::string> parse_host(std::string_view raw, bool special) {
	if (!raw.empty() && raw.front() == '[') {
		if (raw.back() != ']') return std::nullopt;
		return lapilli::url::parse_ipv6_host(raw.substr(1, raw.size() - 2));
	}
	if (!special) {
		if (std::any_of(raw.begin(), raw.end(), forbidden_host)) return std::nullopt;
		return encode(raw, "");
	}
	const auto ascii = domain_to_ascii(lapilli::text::sanitize_utf8(lapilli::url::percent_decode(raw)));
	if (!ascii || ascii->empty() || std::any_of(ascii->begin(), ascii->end(), forbidden_domain)) return std::nullopt;
	if (ends_in_number(*ascii)) return lapilli::url::parse_ipv4_host(*ascii);
	return ascii;
}

bool is_drive_letter(std::string_view s) { return s.size() == 2 && is_alpha(s[0]) && (s[1] == ':' || s[1] == '|'); }

//パスの状態。raw は最初の区切りを含む
std::string parse_path(std::string_view raw, bool special, bool file) {
	const auto is_separator = [&](char c) { return c == '/' || (special && c == '\\'); };
	if (raw.empty()) return special ? "/" : "";
	if (is_separator(raw.front())) raw.remove_prefix(1);
	std::vector<std::string> segments;
	std::size_t start = 0;
	for (std::size_t i = 0; i <= raw.size(); ++i) {
		const bool last = i == raw.size();
		if (!last && !is_separator(raw[i])) continue;
		const std::string_view segment = raw.substr(start, i - start);
		start = i + 1;
		const std::string lower = lapilli::text::ascii_lower(segment);
		if (lower == ".." || lower == ".%2e" || lower == "%2e." || lower == "%2e%2e") {
			//file: のドライブ名は消さない
			if (!segments.empty() && !(file && segments.size() == 1 && segments[0].size() == 2 && is_alpha(segments[0][0]) && segments[0][1] == ':'))
				segments.pop_back();
			if (last) segments.emplace_back();
		} else if (lower == "." || lower == "%2e") {
			if (last) segments.emplace_back();
		} else {
			std::string encoded = encode(segment, path_set);
			if (file && segments.empty() && is_drive_letter(segment)) encoded = std::string(1, segment[0]) + ":";
			segments.push_back(std::move(encoded));
		}
	}
	std::string out;
	for (const auto& segment : segments) out += "/" + segment;
	return out;
}

//authority (user:pass@host:port) を読む。だめなら false
bool parse_authority(std::string_view authority, bool special, WhatwgUrl& url) {
	const auto at = authority.rfind('@');
	const bool credentials = at != std::string_view::npos;
	if (credentials) {
		const std::string_view userinfo = authority.substr(0, at);
		const auto colon = userinfo.find(':');
		url.username = encode(userinfo.substr(0, colon), userinfo_set);
		if (colon != std::string_view::npos) url.password = encode(userinfo.substr(colon + 1), userinfo_set);
		authority.remove_prefix(at + 1);
		if (authority.empty()) return false;
	}
	std::size_t colon = std::string_view::npos;
	bool brackets = false;
	for (std::size_t i = 0; i < authority.size() && colon == std::string_view::npos; ++i) {
		if (authority[i] == '[') brackets = true;
		else if (authority[i] == ']') brackets = false;
		else if (authority[i] == ':' && !brackets) colon = i;
	}
	const std::string_view host = authority.substr(0, colon);
	if (host.empty()) {
		if (special || colon != std::string_view::npos) return false;
		return true;	//特別でない scheme は空のホストを受ける
	}
	auto parsed = parse_host(host, special);
	if (!parsed) return false;
	url.hostname = std::move(*parsed);
	if (colon != std::string_view::npos) {
		const std::string_view digits = authority.substr(colon + 1);
		unsigned value = 0;
		for (const char c : digits) {
			if (!is_digit(c)) return false;
			value = value * 10 + static_cast<unsigned>(c - '0');
			if (value > 65535) return false;
		}
		if (!digits.empty()) {
			const std::string text = std::to_string(value);
			if (text != lapilli::url::default_port(url.protocol)) url.port = text;
		}
	}
	return true;
}

bool parse_file(std::string_view rest, WhatwgUrl& url) {
	const auto is_separator = [](char c) { return c == '/' || c == '\\'; };
	if (rest.size() < 2 || !is_separator(rest[0]) || !is_separator(rest[1])) {
		url.pathname = parse_path(rest, true, true);
		return true;
	}
	rest.remove_prefix(2);
	const std::string_view host = rest.substr(0, rest.find_first_of("/\\"));
	if (is_drive_letter(host)) {
		url.pathname = parse_path(rest, true, true);
		return true;
	}
	if (!host.empty()) {
		auto parsed = parse_host(host, true);
		if (!parsed) return false;
		if (*parsed != "localhost") url.hostname = std::move(*parsed);
	}
	url.pathname = parse_path(rest.substr(host.size()), true, true);
	return true;
}

std::string origin_of(const WhatwgUrl& url) {
	if (url.protocol == "blob:") {
		//中身が http(s) のときだけ読む ("blob:blob:…" を深く追わない)
		std::string_view path = url.pathname;
		path.remove_prefix(std::min(path.find_first_not_of(' '), path.size()));
		if (!lapilli::text::ascii_lower(path.substr(0, 4)).starts_with("http")) return "null";
		const auto inner = parse_whatwg_url(path);
		return inner && (inner->protocol == "http:" || inner->protocol == "https:") ? inner->origin : "null";
	}
	if (url.protocol == "file:" || !lapilli::url::is_special_scheme(url.protocol)) return "null";
	return url.protocol + "//" + url.hostname + (url.port.empty() ? "" : ":" + url.port);
}

}

std::optional<WhatwgUrl> parse_whatwg_url(std::string_view input) {
	while (!input.empty() && static_cast<unsigned char>(input.front()) <= 0x20) input.remove_prefix(1);
	while (!input.empty() && static_cast<unsigned char>(input.back()) <= 0x20) input.remove_suffix(1);
	std::string text;
	for (const char c : input)
		if (c != '\t' && c != '\n' && c != '\r') text += c;

	//scheme。基準の URL が無いので、scheme が無ければ読めない
	if (text.empty() || !is_alpha(text[0])) return std::nullopt;
	std::size_t colon = 0;
	while (colon < text.size() && (is_alpha(text[colon]) || is_digit(text[colon]) || text[colon] == '+' || text[colon] == '-' || text[colon] == '.')) ++colon;
	if (colon >= text.size() || text[colon] != ':') return std::nullopt;
	WhatwgUrl url;
	url.protocol = lapilli::text::ascii_lower(std::string_view(text).substr(0, colon + 1));
	const bool special = lapilli::url::is_special_scheme(url.protocol);
	std::string_view rest = std::string_view(text).substr(colon + 1);
	if (const auto mark = rest.find('#'); mark != std::string_view::npos) {
		if (mark + 1 < rest.size()) url.hash = "#" + encode(rest.substr(mark + 1), fragment_set);
		rest = rest.substr(0, mark);
	}
	std::optional<std::string_view> query;
	if (const auto mark = rest.find('?'); mark != std::string_view::npos) {
		query = rest.substr(mark + 1);
		rest = rest.substr(0, mark);
	}
	if (query && !query->empty()) url.search = "?" + encode(*query, special ? special_query_set : query_set);

	if (url.protocol == "file:") {
		if (!parse_file(rest, url)) return std::nullopt;
	} else if (special || rest.starts_with("//")) {
		//特別な scheme は "/" と "\" がいくつあっても (無くても) 読み飛ばす
		if (special) rest.remove_prefix(std::min(rest.find_first_not_of("/\\"), rest.size()));
		else rest.remove_prefix(2);
		const auto end = std::min(rest.find_first_of(special ? "/\\" : "/"), rest.size());
		if (!parse_authority(rest.substr(0, end), special, url)) return std::nullopt;
		url.pathname = parse_path(rest.substr(end), special, false);
	} else if (rest.starts_with("/")) {
		url.pathname = parse_path(rest, false, false);
	} else {
		url.pathname = encode(rest, "");
	}
	url.origin = origin_of(url);
	return url;
}

}
