// Domain: native-server
#pragma once
//server/src/lib/errors.ts の AppError。応答は { error, detail? } と status
#include <optional>
#include <stdexcept>
#include <string>

#include "lapilli/json.hpp"

namespace pf::http {

class AppError : public std::runtime_error {
public:
	AppError(std::string error, int status, std::optional<lapilli::Json> detail = std::nullopt)
		: std::runtime_error(error), status_(status), error_(std::move(error)), detail_(std::move(detail)) {}
	int status() const noexcept { return status_; }
	const std::string& error() const noexcept { return error_; }
	lapilli::Json to_json() const {
		lapilli::Json j = lapilli::Json::object();
		j["error"] = error_;
		if (detail_) j["detail"] = *detail_;
		return j;
	}

	static AppError bad_request(std::string msg, std::optional<lapilli::Json> detail = std::nullopt) {
		return AppError(std::move(msg), 400, std::move(detail));
	}
	static AppError conflict(std::string msg, std::optional<lapilli::Json> detail = std::nullopt) {
		return AppError(std::move(msg), 409, std::move(detail));
	}
	static AppError forbidden(std::string msg = "forbidden") { return AppError(std::move(msg), 403); }
	static AppError not_found(std::string msg = "not_found") { return AppError(std::move(msg), 404); }
	static AppError internal(std::string msg = "internal_error") { return AppError(std::move(msg), 500); }

private:
	int status_;
	std::string error_;
	std::optional<lapilli::Json> detail_;
};

}
