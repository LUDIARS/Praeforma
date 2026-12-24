// Domain: concept-sheet
#include "pf/areas/a03_concept_sheets/sheet_html.hpp"

#include <algorithm>
#include <array>
#include <string_view>

#include "lapilli/text.hpp"
#include "pf/text/js_space.hpp"

namespace pf::concept_sheets {

namespace {

using View = std::u16string_view;
constexpr std::size_t npos = View::npos;

char16_t fold(char16_t c) { return c >= u'A' && c <= u'Z' ? static_cast<char16_t>(c + 32) : c; }
bool is_alpha(char16_t c) { return fold(c) >= u'a' && fold(c) <= u'z'; }
bool is_digit(char16_t c) { return c >= u'0' && c <= u'9'; }
bool is_word(char16_t c) { return is_alpha(c) || is_digit(c) || c == u'_'; }
bool is_space(char16_t c) { return text::is_js_space(c); }

//word は小文字の ASCII
bool at_word(View s, std::size_t at, View word) {
	if (at > s.size() || s.size() - at < word.size()) return false;
	for (std::size_t i = 0; i < word.size(); ++i)
		if (fold(s[at + i]) != word[i]) return false;
	return true;
}
std::size_t find_word(View s, View word, std::size_t from = 0) {
	if (s.size() < word.size()) return npos;
	for (std::size_t i = from; i + word.size() <= s.size(); ++i)
		if (at_word(s, i, word)) return i;
	return npos;
}
//直前が語の文字だと分かっている位置の \b
bool word_ends(View s, std::size_t at) { return at >= s.size() || !is_word(s[at]); }
std::size_t skip_space(View s, std::size_t at) {
	while (at < s.size() && is_space(s[at])) ++at;
	return at;
}

///<script\b/i
bool has_script(View s) {
	for (std::size_t i = 0; (i = find_word(s, u"<script", i)) != npos; ++i)
		if (word_ends(s, i + 7)) return true;
	return false;
}

///\son[a-z]+\s*=/i
bool has_event_attribute(View s) {
	for (std::size_t i = 0; i < s.size(); ++i) {
		if (!is_space(s[i]) || !at_word(s, i + 1, u"on")) continue;
		std::size_t j = i + 3;
		while (j < s.size() && is_alpha(s[j])) ++j;
		if (j == i + 3) continue;
		j = skip_space(s, j);
		if (j < s.size() && s[j] == u'=') return true;
	}
	return false;
}

///<(iframe|…)\b/i
bool has_forbidden_element(View s) {
	static constexpr std::array<View, 18> names = { u"iframe", u"frame", u"frameset", u"object", u"embed", u"form", u"input", u"button",
		u"textarea", u"select", u"link", u"meta", u"base", u"audio", u"video", u"source", u"track", u"portal" };
	for (std::size_t i = s.find(u'<'); i != npos; i = s.find(u'<', i + 1)) {
		for (const View name : names)
			if (at_word(s, i + 1, name) && word_ends(s, i + 1 + name.size())) return true;
	}
	return false;
}

///\s*["']?\s*(?:[a-z][a-z0-9+.-]*:|\/\/)/i (at から)
bool external_url_at(View s, std::size_t at) {
	at = skip_space(s, at);
	if (at < s.size() && (s[at] == u'"' || s[at] == u'\'')) at = skip_space(s, at + 1);
	if (at + 1 < s.size() && s[at] == u'/' && s[at + 1] == u'/') return true;
	if (at >= s.size() || !is_alpha(s[at])) return false;
	++at;
	while (at < s.size() && (is_alpha(s[at]) || is_digit(s[at]) || s[at] == u'+' || s[at] == u'.' || s[at] == u'-')) ++at;
	return at < s.size() && s[at] == u':';
}

///(?:src|href|srcset|poster|action)\s*=\s*["']?\s*(?:…)/i
bool has_external_attribute(View s) {
	static constexpr std::array<View, 5> names = { u"src", u"href", u"srcset", u"poster", u"action" };
	for (std::size_t i = 0; i < s.size(); ++i) {
		for (const View name : names) {
			if (!at_word(s, i, name)) continue;
			const std::size_t j = skip_space(s, i + name.size());
			if (j < s.size() && s[j] == u'=' && external_url_at(s, j + 1)) return true;
		}
	}
	return false;
}

///url\(\s*["']?\s*(?:…)/i
bool has_external_css_url(View s) {
	for (std::size_t i = 0; (i = find_word(s, u"url(", i)) != npos; ++i)
		if (external_url_at(s, i + 4)) return true;
	return false;
}

///<html[\s>]/i
bool has_html_open(View s) {
	for (std::size_t i = 0; (i = find_word(s, u"<html", i)) != npos; ++i)
		if (i + 5 < s.size() && (s[i + 5] == u'>' || is_space(s[i + 5]))) return true;
	return false;
}

//Number(digits) >= count
bool index_out_of_range(View digits, std::size_t count) {
	while (digits.size() > 1 && digits.front() == u'0') digits.remove_prefix(1);
	if (digits.size() > 9) return true;
	std::size_t n = 0;
	for (const char16_t c : digits) n = n * 10 + static_cast<std::size_t>(c - u'0');
	return n >= count;
}

//s.replace(/<style\b[\s\S]*?<\/style>/gi, '')
std::u16string without_styles(View s) {
	std::u16string out;
	std::size_t at = 0;
	for (;;) {
		std::size_t open = at;
		while ((open = find_word(s, u"<style", open)) != npos && !word_ends(s, open + 6)) ++open;
		if (open == npos) break;
		const std::size_t close = find_word(s, u"</style>", open + 6);
		if (close == npos) break;	//これより後ろの <style にも閉じは無い
		out.append(s.substr(at, open - at));
		at = close + 8;
	}
	out.append(s.substr(at));
	return out;
}

//s.replace(/<[^>]*>/g, '')
std::u16string without_tags(View s) {
	std::u16string out;
	std::size_t at = 0;
	for (;;) {
		const std::size_t open = s.find(u'<', at);
		const std::size_t close = open == npos ? npos : s.find(u'>', open + 1);
		if (close == npos) break;
		out.append(s.substr(at, open - at));
		at = close + 1;
	}
	out.append(s.substr(at));
	return out;
}

std::u16string replace_all(View s, View from, View to) {
	std::u16string out;
	std::size_t at = 0;
	for (std::size_t hit; (hit = s.find(from, at)) != npos; at = hit + from.size()) {
		out.append(s.substr(at, hit - at));
		out.append(to);
	}
	out.append(s.substr(at));
	return out;
}

std::u16string without_space(View s) {
	std::u16string out;
	out.reserve(s.size());
	for (const char16_t c : s)
		if (!is_space(c)) out.push_back(c);
	return out;
}

std::u16string visible_text(const std::string& html) {
	std::u16string s = without_tags(without_styles(lapilli::text::to_utf16(html)));
	//空白はこの後で落とすので、&nbsp; と &#160; は空白 1 つに置き換える (前後がつながって別の文字参照にならないように)
	std::u16string spaced;
	for (std::size_t i = 0; i < s.size();) {
		const View rest = View(s).substr(i);
		if (rest.starts_with(u"&nbsp;") || rest.starts_with(u"&#160;")) {
			spaced.push_back(u' ');
			i += 6;
		} else {
			spaced.push_back(s[i++]);
		}
	}
	s = replace_all(spaced, u"&lt;", u"<");
	s = replace_all(s, u"&gt;", u">");
	s = replace_all(s, u"&quot;", u"\"");
	s = replace_all(s, u"&#39;", u"'");
	s = replace_all(s, u"&amp;", u"&");
	return without_space(s);
}

}

std::vector<std::string> design_html_issues(const std::string& html, std::size_t image_count) {
	std::vector<std::string> issues;
	const auto add = [&](std::string issue) {
		if (std::find(issues.begin(), issues.end(), issue) == issues.end()) issues.push_back(std::move(issue));
	};
	const std::u16string wide = lapilli::text::to_utf16(html);
	const View s = wide;
	if (html.size() > kHtmlMaxBytes) add("大きすぎる");
	if (!has_html_open(s) || find_word(s, u"</html>") == npos) add("<html> から </html> までの 1 文書にする");
	if (has_script(s)) add("script を含めない");
	if (has_event_attribute(s)) add("on で始まる属性 (イベント) を含めない");
	if (find_word(s, u"javascript:") != npos || find_word(s, u"vbscript:") != npos) add("javascript: を含めない");
	if (has_forbidden_element(s)) add("埋め込み・フォーム・link・meta を含めない");
	if (find_word(s, u"@import") != npos) add("@import を含めない");
	if (has_external_attribute(s)) add("外部や data: の URL を属性に書かない (画像は {{IMAGE_n}} を使う)");
	if (has_external_css_url(s)) add("CSS の url() に外部や data: の URL を書かない (画像は {{IMAGE_n}} を使う)");
	///\{\{IMAGE_(\d+)\}\}/g (大小を区別する)
	constexpr View open = u"{{IMAGE_";
	for (std::size_t i = 0; (i = s.find(open, i)) != npos;) {
		const std::size_t digits = i + open.size();
		std::size_t end = digits;
		while (end < s.size() && is_digit(s[end])) ++end;
		if (end == digits || s.substr(end, 2) != u"}}") {
			++i;
			continue;
		}
		const View number = s.substr(digits, end - digits);
		if (index_out_of_range(number, image_count)) add("存在しない画像 {{IMAGE_" + lapilli::text::to_utf8(number) + "}} を参照している");
		i = end + 2;
	}
	return issues;
}

bool sheet_shows_text(const std::string& html, const std::string& text) {
	const std::u16string wanted = without_space(lapilli::text::to_utf16(text));
	return !wanted.empty() && visible_text(html).find(wanted) != npos;
}

}
