// Domain: native-server
#pragma once
#include <optional>
#include <string>

namespace pf::routes {

struct ImageData {
	std::string mime;
	std::string bytes;
};

inline int base64_value(char c) {
	if (c >= 'A' && c <= 'Z') return c - 'A';
	if (c >= 'a' && c <= 'z') return c - 'a' + 26;
	if (c >= '0' && c <= '9') return c - '0' + 52;
	if (c == '+') return 62;
	if (c == '/') return 63;
	return -1;
}

//Node の Buffer.from(..., 'base64')。画像の署名・容量の検査は呼び出し側で行う。
inline std::optional<ImageData> image_data(const std::string& data_url) {
	std::string mime;
	for (const char* type : { "image/png", "image/jpeg", "image/webp" }) {
		const std::string prefix = std::string("data:") + type + ";base64,";
		if (data_url.compare(0, prefix.size(), prefix) == 0) mime = type;
	}
	if (mime.empty()) return std::nullopt;
	const std::size_t start = std::string("data:").size() + mime.size() + std::string(";base64,").size();
	std::size_t end = start;
	while (end < data_url.size() && base64_value(data_url[end]) >= 0) ++end;
	std::size_t pad = end;
	while (pad < data_url.size() && data_url[pad] == '=') ++pad;
	if (end == start || pad != data_url.size()) return std::nullopt;
	//余りの 1 文字 (6 bit) は捨て、2・3 文字は 1・2 byte にする
	std::string bytes;
	bytes.reserve((end - start) * 3 / 4);
	unsigned buffer = 0;
	int bits = 0;
	for (std::size_t i = start; i < end; ++i) {
		buffer = (buffer << 6) | static_cast<unsigned>(base64_value(data_url[i]));
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			bytes.push_back(static_cast<char>((buffer >> bits) & 0xff));
		}
	}
	return ImageData{ std::move(mime), std::move(bytes) };
}

}
