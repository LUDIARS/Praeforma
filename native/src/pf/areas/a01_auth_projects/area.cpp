// Domain: project-access
//担当01: 複数人モードの認証 (PASETO)、projects / members の書き込み (server/src/routes/projects.ts、auth/paseto.ts)
#include "pf/areas/a01_auth_projects/paseto.hpp"
#include "pf/areas/a01_auth_projects/projects.hpp"
#include "pf/areas/areas.hpp"

namespace pf::areas {

namespace {

void prepare(http::AppContext& app, Runtime& runtime) {
	if (!app.config.local_mode) app.token_verifier = auth::make_cernere_verifier(app.config, runtime);
}

}

Area auth_projects() { return { .name = "01-auth-projects", .prepare = prepare, .routes = a01::project_routes }; }

}
