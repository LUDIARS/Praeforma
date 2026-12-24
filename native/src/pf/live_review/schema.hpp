// Domain: live-review
#pragma once
//shared/live-review.ts の写し: データ契約 pf-live-review/1 の上限と zod の検査、PATCH と「シーンに反映」の本文
//  検査の順・文言・error.flatten() の形・出力のキー順を Node 版と同じにする (native/tests/fixtures/live-review.json)
#include <cstddef>
#include <string>
#include <string_view>

#include "pf/zod/zod.hpp"

namespace pf::live_review {

inline constexpr const char* kSchema = "pf-live-review/1";
inline constexpr const char* kSource = "live-review";

//LIVE_REVIEW_LIMITS
namespace limits {
inline constexpr int shots = 8;
inline constexpr int annotations = 64;
inline constexpr double coord_max = 10000;
inline constexpr int strokes_per_annotation = 32;
inline constexpr int stroke_length_min = 4;
inline constexpr int stroke_length_max = 1024;
inline constexpr double strokes_per_submission = 256;
inline constexpr double points_per_submission = 16384;
inline constexpr int note_chars = 2000;
inline constexpr int target_text_chars = 512;
inline constexpr std::size_t target_attrs_bytes = 2048;
inline constexpr double image_bytes = 1024 * 1024;
inline constexpr double images_bytes_per_submission = 4 * 1024 * 1024;
inline constexpr std::size_t body_bytes = 8 * 1024 * 1024;
inline constexpr double project_image_bytes = 500.0 * 1024 * 1024;
inline constexpr std::size_t fragment_chars = 20000;
inline constexpr std::size_t fragment_note_chars = 300;
inline constexpr int assignee_chars = 128;
inline constexpr int resolution_note_chars = 4000;
inline constexpr int external_ref_chars = 256;
inline constexpr int host_unit_chars = 32;
}

//base64DecodedLength: 文字数 (UTF-16) から復号後の長さを出す (復号しない)
double base64_decoded_length(std::string_view value);

//liveReviewSubmissionSchema
const zod::Schema& submission_schema();
//revisionTaskPatchSchema
const zod::Schema& patch_schema();
//layoutApplyRequestSchema
const zod::Schema& apply_request_schema();

}
