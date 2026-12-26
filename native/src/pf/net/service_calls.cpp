// Domain: native-server
#include "pf/net/service_calls.hpp"

#include <utility>

namespace pf::net {

void ServiceCalls::open(Call call) {
	auto next = std::make_shared<const Call>(std::move(call));
	const std::lock_guard lock(mutex_);
	call_ = std::move(next);
}

void ServiceCalls::close() {
	const std::lock_guard lock(mutex_);
	call_.reset();
}

ServiceAnswer ServiceCalls::call(const ServiceRequest& request) const {
	std::shared_ptr<const Call> call;
	{
		const std::lock_guard lock(mutex_);
		call = call_;
	}
	if (!call) return { {}, {}, "the service link is not open" };
	return (*call)(request);
}

}
