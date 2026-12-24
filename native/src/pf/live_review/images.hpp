// Domain: live-review
#pragma once
//lib/revision-task-images.ts と revision-task-image-signature.ts: 提出の画像の復号・先頭バイト・大きさ、プロジェクトの保存量
#include <string>
#include <string_view>
#include <vector>

#include "lapilli/json.hpp"

namespace pf::live_review {

//Buffer.from(value, 'base64')。base64 の文字だけを読み (ほかの文字は飛ばす)、'=' で止まる。4 文字に満たない末尾の 1 文字は捨てる
std::string decode_base64(std::string_view value);
std::string encode_base64(std::string_view bytes);

//imageSignatureMatches: JPEG FF D8 FF、PNG の 8 バイト、WebP は RIFF と 8 バイト目からの WEBP
bool image_signature_matches(const std::string& content_type, std::string_view bytes);

struct DecodedImage {
	std::string shot_id;
	std::string content_type;
	std::string data_base64;
	double byte_length = 0;
};

//decodeSubmissionImages: 400 invalid_live_review { code: image_too_large | image_signature_mismatch, shotId } /
//  { code: images_too_large } を AppError で投げる
std::vector<DecodedImage> decode_submission_images(const lapilli::Json& shots);

struct FittedImages {
	std::vector<DecodedImage> images;
	bool dropped = false;
};
//fitImagesToStorage: 上限に収まれば全部、収まらなければ 1 枚も保存しない (指摘は登録する)
FittedImages fit_images_to_storage(std::vector<DecodedImage> images, double used_bytes, double limit_bytes);

}
