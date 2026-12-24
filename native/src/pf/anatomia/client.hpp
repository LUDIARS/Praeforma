// Domain: screen-flow
#pragma once
//Anatomia の読み取りのうち、複数の担当が使うもの
//  domain-organization (lib/anatomia-domain-organization.ts): UX の境界候補・UX の根拠
//  domain-view と名前の突合 (lib/anatomia-domains.ts): 会話・ドメイン候補・ドメイン定義の保存・Anatomia 突合
//Studio のグラフ (lib/anatomia-graph/) は担当05、シーン候補 (lib/anatomia-scenes.ts) は担当07 が自分の範囲に持つ
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "lapilli/json.hpp"

namespace pf::anatomia {

//config.ts の anatomiaUrl / anatomiaToken。無ければ空
std::optional<std::string> base_url();
std::optional<std::string> token();

//ANATOMIA_REPO_PATTERN
bool is_valid_repo(std::string_view repo);

//fetchDomainOrganization: { knowledgeHead, domains: [{ id, name, purpose, implementationStatus }] }
lapilli::Json domain_organization(const std::string& repo);

struct Domain {
	std::string name;
	std::optional<std::string> description;
	double implementor_count = 0;
};
//fetchAnatomiaDomains (token は送らない)
std::vector<Domain> fetch_domains(const std::string& repo);

struct Match {
	std::optional<std::string> exact;
	std::vector<std::string> candidates;
};
Match match_domain(std::string_view name, const std::vector<Domain>& catalog);

}
