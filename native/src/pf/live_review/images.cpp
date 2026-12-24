// Domain: live-review
#include "pf/live_review/images.hpp"

#include <array>
#include <utility>

#include "pf/http/app_error.hpp"
#include "pf/live_review/schema.hpp"

namespace pf::live_review {

using lapilli::Json;

namespace {

int base64_value(char c) {
	if (c >= 'A' && c <= 'Z') return c - 'A';
	if (c >= 'a' && c <= 'z') return c - 'a' + 26;
	if (c >= '0' && c <= '9') return c - '0' + 52;
	if (c == '+' || c == '-') return 62;
	if (c == '/' || c == '_') return 63;
	return -1;
}

bool starts_with(std::string_view bytes, std::string_view prefix, std::size_t at = 0) {
	return bytes.size() >= at + prefix.size() && bytes.substr(at, prefix.size()) == prefix;
}

http::AppError invalid(const char* code, const std::string* shot_id = nullptr) {
	Json detail = Json::object();
	detail["code"] = code;
	if (shot_id && !shot_id->empty()) detail["shotId"] = *shot_id;
	return http::AppError::bad_request("invalid_live_review", detail);
}

}

std::string decode_base64(std::string_view value) {
	std::string bytes;
	bytes.reserve(value.size() * 3 / 4);
	unsigned buffer = 0;
	int bits = 0;
	for (const char c : value) {
		if (c == '=') break;
		const int v = base64_value(c);
		if (v < 0) continue;
		buffer = ((buffer << 6) | static_cast<unsigned>(v)) & 0xFFFFFF;
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			bytes.push_back(static_cast<char>((buffer >> bits) & 0xff));
		}
	}
	return bytes;
}

std::string encode_base64(std::string_view bytes) {
	static constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string out;
	out.reserve((bytes.size() + 2) / 3 * 4);
	std::size_t i = 0;
	for (; i + 2 < bytes.size(); i += 3) {
		const unsigned n = (static_cast<unsigned char>(bytes[i]) << 16) | (static_cast<unsigned char>(bytes[i + 1]) << 8) | static_cast<unsigned char>(bytes[i + 2]);
		out += kAlphabet[(n >> 18) & 63];
		out += kAlphabet[(n >> 12) & 63];
		out += kAlphabet[(n >> 6) & 63];
		out += kAlphabet[n & 63];
	}
	if (i < bytes.size()) {
		const bool two = i + 1 < bytes.size();
		const unsigned n = (static_cast<unsigned char>(bytes[i]) << 16) | (two ? static_cast<unsigned char>(bytes[i + 1]) << 8 : 0u);
		out += kAlphabet[(n >> 18) & 63];
		out += kAlphabet[(n >> 12) & 63];
		out += two ? kAlphabet[(n >> 6) & 63] : '=';
		out += '=';
	}
	return out;
}

bool image_signature_matches(const std::string& content_type, std::string_view bytes) {
	if (content_type == "image/jpeg") return starts_with(bytes, "\xff\xd8\xff");
	if (content_type == "image/png") return starts_with(bytes, std::string_view("\x89PNG\r\n\x1a\n", 8));
	return starts_with(bytes, "RIFF") && starts_with(bytes, "WEBP", 8);
}

std::vector<DecodedImage> decode_submission_images(const Json& shots) {
	std::vector<DecodedImage> images;
	double total = 0;
	for (const Json& shot : shots) {
		const auto image = shot.find("image");
		if (image == shot.end()) continue;
		const std::string shot_id = shot.at("id").get<std::string>();
		const std::string data = image->at("dataBase64").get<std::string>();
		const std::string content_type = image->at("contentType").get<std::string>();
		const std::string bytes = decode_base64(data);
		const double length = static_cast<double>(bytes.size());
		if (length > limits::image_bytes) throw invalid("image_too_large", &shot_id);
		if (!image_signature_matches(content_type, bytes)) throw invalid("image_signature_mismatch", &shot_id);
		total += length;
		images.push_back({ shot_id, content_type, data, length });
	}
	if (total > limits::images_bytes_per_submission) throw invalid("images_too_large");
	return images;
}

FittedImages fit_images_to_storage(std::vector<DecodedImage> images, double used_bytes, double limit_bytes) {
	double incoming = 0;
	for (const DecodedImage& image : images) incoming += image.byte_length;
	if (used_bytes + incoming <= limit_bytes) return { std::move(images), false };
	return { {}, !images.empty() };
}

}
