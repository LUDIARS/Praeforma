// Domain: management-events
#pragma once
//Concordia (Cc) クライアント (server/src/lib/cc-client.ts)。確定仕様を delegation として送り、run の状態を読む
#include <optional>
#include <string>

#include "lapilli/json.hpp"
#include "pf/config.hpp"
#include "portus/net.hpp"

namespace pf::management {

struct CcOptions {
	std::optional<std::string> url;
	std::optional<std::string> token;
	//委託のテンプレート (call_name)。要求の本文からは受けない (screen-flow.md §6.3)
	std::optional<std::string> call_template;

	bool configured() const { return url && !url->empty(); }
};
//config.ts の ccUrl・ccToken・ccTemplate
CcOptions load_cc_options(const EnvLookup& env = process_env);

struct CcInvocation {
	std::string run_id;
	std::optional<std::string> prompt_file_path;
};

//Cc の run の状態 (9 値) を cc_links.status (4 値) に畳む
std::string fold_cc_status(const std::optional<std::string>& raw);

//どちらも失敗は AppError (cc_unreachable・cc_failed・cc_bad_payload・cc_template_required)
CcInvocation invoke_delegation(const CcOptions& options, const lapilli::Json& args, const std::string& extra_prompt);
std::string fetch_run_status(const CcOptions& options, const std::string& run_id, const portus::FetchCancelFlag& cancel = nullptr);

}
