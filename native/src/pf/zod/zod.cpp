// Domain: native-server
#include "pf/zod/zod.hpp"

#include <algorithm>
#include <cmath>

#include "lapilli/text.hpp"

namespace pf::zod {

namespace {

std::string js_number(double n) { return lapilli::json::number_to_js_string(n); }

std::string join_values(const std::vector<std::string>& values) {
	std::string out;
	for (std::size_t i = 0; i < values.size(); ++i) {
		if (i) out += " | ";
		out += "'" + values[i] + "'";
	}
	return out;
}

void invalid_type(Context& ctx, const std::string& expected, const Json* value) {
	const std::string received = parsed_type(value);
	ctx.add(received == "undefined" ? std::string("Required") : "Expected " + expected + ", received " + received);
	ctx.abort();
}

class BooleanSchema : public Schema {
public:
	std::optional<Json> parse(const Json* value, Context& ctx) const override {
		if (!value || !value->is_boolean()) {
			invalid_type(ctx, "boolean", value);
			return std::nullopt;
		}
		return *value;
	}
};

class UnknownSchema : public Schema {
public:
	std::optional<Json> parse(const Json* value, Context&) const override {
		if (!value) return std::nullopt;
		return *value;
	}
};

//z.record(key, value): key の指定があれば値の前に検査する。
//  出力の組み立て (mergeObjectSync) は "__proto__" のキーを捨てる
class RecordSchema : public Schema {
public:
	RecordSchema(SchemaPtr value, SchemaPtr key) : value_(std::move(value)), key_(std::move(key)) {}
	std::optional<Json> parse(const Json* value, Context& ctx) const override {
		if (!value || !value->is_object()) {
			invalid_type(ctx, "object", value);
			return std::nullopt;
		}
		Json out = Json::object();
		for (const auto& [key, item] : value->items()) {
			ctx.push(Json(key));
			if (key_) {
				const Json name(key);
				key_->parse(&name, ctx);
			}
			auto parsed = value_->parse(&item, ctx);
			ctx.pop();
			if (key != "__proto__" && parsed) out[key] = std::move(*parsed);
		}
		return out;
	}

private:
	SchemaPtr value_, key_;
};

class EnumSchema : public Schema {
public:
	explicit EnumSchema(std::vector<std::string> values) : values_(std::move(values)) {}
	std::optional<Json> parse(const Json* value, Context& ctx) const override {
		if (!value || !value->is_string()) {
			invalid_type(ctx, join_values(values_), value);
			return std::nullopt;
		}
		const std::string s = value->get<std::string>();
		for (const std::string& v : values_)
			if (v == s) return *value;
		ctx.add("Invalid enum value. Expected " + join_values(values_) + ", received '" + s + "'");
		ctx.abort();
		return std::nullopt;
	}

private:
	std::vector<std::string> values_;
};

class ArraySchema : public Schema {
public:
	ArraySchema(SchemaPtr element, std::optional<double> min, std::optional<double> max, std::optional<double> length)
		: element_(std::move(element)), min_(min), max_(max), length_(length) {}
	std::optional<Json> parse(const Json* value, Context& ctx) const override {
		if (!value || !value->is_array()) {
			invalid_type(ctx, "array", value);
			return std::nullopt;
		}
		const double n = static_cast<double>(value->size());
		//ZodArray: 長さの検査を先に、それから要素
		if (length_ && n != *length_) {
			ctx.add("Array must contain exactly " + js_number(*length_) + " element(s)");
		}
		if (min_ && n < *min_) ctx.add("Array must contain at least " + js_number(*min_) + " element(s)");
		if (max_ && n > *max_) ctx.add("Array must contain at most " + js_number(*max_) + " element(s)");
		Json out = Json::array();
		for (std::size_t i = 0; i < value->size(); ++i) {
			ctx.push(Json(i));
			auto item = element_->parse(&(*value)[i], ctx);
			ctx.pop();
			out.push_back(item ? std::move(*item) : Json(nullptr));
		}
		return out;
	}

private:
	SchemaPtr element_;
	std::optional<double> min_, max_, length_;
};

class TupleSchema : public Schema {
public:
	explicit TupleSchema(std::vector<SchemaPtr> items) : items_(std::move(items)) {}
	std::optional<Json> parse(const Json* value, Context& ctx) const override {
		if (!value || !value->is_array()) {
			invalid_type(ctx, "array", value);
			return std::nullopt;
		}
		const std::string n = js_number(static_cast<double>(items_.size()));
		if (value->size() < items_.size()) {
			ctx.add("Array must contain at least " + n + " element(s)");
			ctx.abort();
			return std::nullopt;
		}
		if (value->size() > items_.size()) ctx.add("Array must contain at most " + n + " element(s)");
		Json out = Json::array();
		for (std::size_t i = 0; i < items_.size(); ++i) {
			ctx.push(Json(i));
			auto item = items_[i]->parse(&(*value)[i], ctx);
			ctx.pop();
			out.push_back(item ? std::move(*item) : Json(nullptr));
		}
		return out;
	}

private:
	std::vector<SchemaPtr> items_;
};

class UnionSchema : public Schema {
public:
	explicit UnionSchema(std::vector<SchemaPtr> options) : options_(std::move(options)) {}
	std::optional<Json> parse(const Json* value, Context& ctx) const override {
		std::optional<Context> dirty;
		std::optional<Json> dirty_out;
		for (const SchemaPtr& option : options_) {
			Context child(ctx.path());
			auto out = option->parse(value, child);
			if (child.issues().empty() && !child.aborted()) return out;
			if (!child.aborted() && !dirty) {
				dirty = std::move(child);
				dirty_out = std::move(out);
			}
		}
		if (dirty) {
			ctx.append(*dirty);
			return dirty_out;
		}
		ctx.add("Invalid input");
		ctx.abort();
		return std::nullopt;
	}

private:
	std::vector<SchemaPtr> options_;
};

class LiteralSchema : public Schema {
public:
	explicit LiteralSchema(Json value) : value_(std::move(value)) {}
	std::optional<Json> parse(const Json* value, Context& ctx) const override {
		if (!value || *value != value_) {
			ctx.add("Invalid literal value, expected " + lapilli::json::stringify(value_));
			ctx.abort();
			return std::nullopt;
		}
		return *value;
	}

private:
	Json value_;
};

class DiscriminatedUnionSchema : public Schema {
public:
	DiscriminatedUnionSchema(std::string key, std::vector<std::pair<std::string, SchemaPtr>> options)
		: key_(std::move(key)), options_(std::move(options)) {}
	std::optional<Json> parse(const Json* value, Context& ctx) const override {
		if (!value || !value->is_object()) {
			invalid_type(ctx, "object", value);
			return std::nullopt;
		}
		const auto it = value->find(key_);
		if (it != value->end() && it->is_string()) {
			for (const auto& [name, option] : options_)
				if (name == it->get<std::string>()) return option->parse(value, ctx);
		}
		std::vector<std::string> names;
		for (const auto& option : options_) names.push_back(option.first);
		ctx.push(Json(key_));
		ctx.add("Invalid discriminator value. Expected " + join_values(names));
		ctx.pop();
		ctx.abort();
		return std::nullopt;
	}

private:
	std::string key_;
	std::vector<std::pair<std::string, SchemaPtr>> options_;
};

class SuperRefineSchema : public Schema {
public:
	SuperRefineSchema(SchemaPtr inner, std::function<void(const Json&, Context&)> fn) : inner_(std::move(inner)), fn_(std::move(fn)) {}
	std::optional<Json> parse(const Json* value, Context& ctx) const override {
		Context child(ctx.path());
		auto out = inner_->parse(value, child);
		ctx.append(child);
		if (child.aborted()) {
			ctx.abort();
			return out;
		}
		if (out) fn_(*out, ctx);
		return out;
	}

private:
	SchemaPtr inner_;
	std::function<void(const Json&, Context&)> fn_;
};

class DefaultSchema : public Schema {
public:
	DefaultSchema(SchemaPtr inner, Json value) : inner_(std::move(inner)), value_(std::move(value)) {}
	std::optional<Json> parse(const Json* value, Context& ctx) const override {
		return inner_->parse(value ? value : &value_, ctx);
	}

private:
	SchemaPtr inner_;
	Json value_;
};

class OptionalSchema : public Schema {
public:
	explicit OptionalSchema(SchemaPtr inner) : inner_(std::move(inner)) {}
	std::optional<Json> parse(const Json* value, Context& ctx) const override {
		if (!value) return std::nullopt;
		return inner_->parse(value, ctx);
	}

private:
	SchemaPtr inner_;
};

class NullableSchema : public Schema {
public:
	explicit NullableSchema(SchemaPtr inner) : inner_(std::move(inner)) {}
	std::optional<Json> parse(const Json* value, Context& ctx) const override {
		if (value && value->is_null()) return Json(nullptr);
		return inner_->parse(value, ctx);
	}

private:
	SchemaPtr inner_;
};

}

std::string parsed_type(const Json* value) {
	if (!value) return "undefined";
	switch (value->type()) {
	case Json::value_t::string: return "string";
	case Json::value_t::boolean: return "boolean";
	case Json::value_t::null: return "null";
	case Json::value_t::array: return "array";
	case Json::value_t::object: return "object";
	case Json::value_t::number_float:
		return std::isnan(value->get<double>()) ? "nan" : "number";
	case Json::value_t::number_integer:
	case Json::value_t::number_unsigned:
		return "number";
	default: return "unknown";
	}
}

//--- string ---

std::shared_ptr<StringSchema> StringSchema::with(Check check) const {
	auto next = std::make_shared<StringSchema>(*this);
	next->checks_.push_back(std::move(check));
	return next;
}
std::shared_ptr<StringSchema> StringSchema::trim() const { return with({ Check::trim, 0, {}, {} }); }
std::shared_ptr<StringSchema> StringSchema::min(double n) const { return with({ Check::min, n, {}, {} }); }
std::shared_ptr<StringSchema> StringSchema::max(double n) const { return with({ Check::max, n, {}, {} }); }
std::shared_ptr<StringSchema> StringSchema::regex(std::function<bool(const std::string&)> test, std::string message) const {
	return with({ Check::regex, 0, std::move(test), std::move(message) });
}

std::optional<Json> StringSchema::parse(const Json* value, Context& ctx) const {
	if (!value || !value->is_string()) {
		invalid_type(ctx, "string", value);
		return std::nullopt;
	}
	std::string s = value->get<std::string>();
	for (const Check& check : checks_) {
		switch (check.kind) {
		case Check::trim: s = lapilli::text::js_trim(s); break;
		case Check::min:
			if (static_cast<double>(lapilli::text::js_length(s)) < check.value)
				ctx.add("String must contain at least " + js_number(check.value) + " character(s)");
			break;
		case Check::max:
			if (static_cast<double>(lapilli::text::js_length(s)) > check.value)
				ctx.add("String must contain at most " + js_number(check.value) + " character(s)");
			break;
		case Check::regex:
			if (!check.test(s)) ctx.add(check.message);
			break;
		}
	}
	return Json(s);
}

//--- number ---

std::shared_ptr<NumberSchema> NumberSchema::with(Check check) const {
	auto next = std::make_shared<NumberSchema>(*this);
	next->checks_.push_back(check);
	return next;
}
std::shared_ptr<NumberSchema> NumberSchema::int_() const { return with({ Check::integer }); }
std::shared_ptr<NumberSchema> NumberSchema::positive() const { return with({ Check::min, 0, false }); }
std::shared_ptr<NumberSchema> NumberSchema::min(double n) const { return with({ Check::min, n, true }); }
std::shared_ptr<NumberSchema> NumberSchema::max(double n) const { return with({ Check::max, n, true }); }
std::shared_ptr<NumberSchema> NumberSchema::finite() const { return with({ Check::finite }); }

std::optional<Json> NumberSchema::parse(const Json* value, Context& ctx) const {
	if (!value || !value->is_number() || parsed_type(value) != "number") {
		invalid_type(ctx, "number", value);
		return std::nullopt;
	}
	const double n = lapilli::json::js_number_value(*value);
	for (const Check& check : checks_) {
		switch (check.kind) {
		case Check::integer:
			//Number.isInteger
			if (!std::isfinite(n) || std::trunc(n) != n) ctx.add("Expected integer, received float");
			break;
		case Check::min:
			if (check.inclusive ? n < check.value : n <= check.value)
				ctx.add(std::string("Number must be ") + (check.inclusive ? "greater than or equal to " : "greater than ") + js_number(check.value));
			break;
		case Check::max:
			if (check.inclusive ? n > check.value : n >= check.value)
				ctx.add(std::string("Number must be ") + (check.inclusive ? "less than or equal to " : "less than ") + js_number(check.value));
			break;
		case Check::finite:
			if (!std::isfinite(n)) ctx.add("Number must be finite");
			break;
		}
	}
	return *value;
}

//--- object ---

std::shared_ptr<ObjectSchema> ObjectSchema::partial() const {
	Shape shape;
	for (const auto& [key, schema] : shape_) shape.emplace_back(key, optional(schema));
	return std::make_shared<ObjectSchema>(std::move(shape));
}

std::shared_ptr<ObjectSchema> ObjectSchema::extend(const Shape& more) const {
	Shape shape = shape_;
	for (const auto& [key, schema] : more) {
		bool replaced = false;
		for (auto& item : shape)
			if (item.first == key) {
				item.second = schema;
				replaced = true;
			}
		if (!replaced) shape.emplace_back(key, schema);
	}
	return std::make_shared<ObjectSchema>(std::move(shape));
}

std::shared_ptr<ObjectSchema> ObjectSchema::omit(const std::vector<std::string>& keys) const {
	Shape shape;
	for (const auto& item : shape_)
		if (std::find(keys.begin(), keys.end(), item.first) == keys.end()) shape.push_back(item);
	return std::make_shared<ObjectSchema>(std::move(shape));
}

std::shared_ptr<ObjectSchema> ObjectSchema::strict() const {
	auto next = std::make_shared<ObjectSchema>(shape_);
	next->strict_ = true;
	return next;
}

std::optional<Json> ObjectSchema::parse(const Json* value, Context& ctx) const {
	if (!value || !value->is_object()) {
		invalid_type(ctx, "object", value);
		return std::nullopt;
	}
	//知らないキーは捨てる (strip)。出力のキーは定義の順で、入力にあったものだけ
	Json out = Json::object();
	for (const auto& [key, schema] : shape_) {
		const auto it = value->find(key);
		const Json* item = it == value->end() ? nullptr : &*it;
		ctx.push(Json(key));
		auto parsed = schema->parse(item, ctx);
		ctx.pop();
		if (parsed || item) out[key] = parsed ? std::move(*parsed) : Json(nullptr);
	}
	if (strict_) {
		std::string keys;
		for (auto it = value->begin(); it != value->end(); ++it) {
			const bool known = std::any_of(shape_.begin(), shape_.end(), [&](const auto& item) { return item.first == it.key(); });
			if (!known) keys += (keys.empty() ? "'" : ", '") + it.key() + "'";
		}
		if (!keys.empty()) ctx.add("Unrecognized key(s) in object: " + keys);
	}
	return out;
}

//--- 組み立て ---

std::shared_ptr<StringSchema> string() { return std::make_shared<StringSchema>(); }
std::shared_ptr<NumberSchema> number() { return std::make_shared<NumberSchema>(); }
SchemaPtr boolean() { return std::make_shared<BooleanSchema>(); }
SchemaPtr unknown() { return std::make_shared<UnknownSchema>(); }
SchemaPtr record(SchemaPtr value, SchemaPtr key) { return std::make_shared<RecordSchema>(std::move(value), std::move(key)); }
SchemaPtr enum_(std::vector<std::string> values) { return std::make_shared<EnumSchema>(std::move(values)); }
SchemaPtr array(SchemaPtr element, std::optional<double> min, std::optional<double> max, std::optional<double> length) {
	return std::make_shared<ArraySchema>(std::move(element), min, max, length);
}
std::shared_ptr<ObjectSchema> object(ObjectSchema::Shape shape) { return std::make_shared<ObjectSchema>(std::move(shape)); }
SchemaPtr super_refine(SchemaPtr inner, std::function<void(const Json&, Context&)> fn) {
	return std::make_shared<SuperRefineSchema>(std::move(inner), std::move(fn));
}
SchemaPtr refine(SchemaPtr inner, std::function<bool(const Json&)> test, std::string message) {
	return super_refine(std::move(inner), [test = std::move(test), message = std::move(message)](const Json& value, Context& ctx) {
		if (!test(value)) ctx.add(message);
	});
}
SchemaPtr tuple(std::vector<SchemaPtr> items) { return std::make_shared<TupleSchema>(std::move(items)); }
SchemaPtr default_(SchemaPtr inner, Json value) { return std::make_shared<DefaultSchema>(std::move(inner), std::move(value)); }
SchemaPtr literal(Json value) { return std::make_shared<LiteralSchema>(std::move(value)); }
SchemaPtr discriminated_union(std::string key, std::vector<std::pair<std::string, SchemaPtr>> options) {
	return std::make_shared<DiscriminatedUnionSchema>(std::move(key), std::move(options));
}
SchemaPtr union_(std::vector<SchemaPtr> options) { return std::make_shared<UnionSchema>(std::move(options)); }
SchemaPtr optional(SchemaPtr inner) { return std::make_shared<OptionalSchema>(std::move(inner)); }
SchemaPtr nullable(SchemaPtr inner) { return std::make_shared<NullableSchema>(std::move(inner)); }
SchemaPtr nullish(SchemaPtr inner) { return optional(nullable(std::move(inner))); }

Result safe_parse(const Schema& schema, const Json* value) {
	Context ctx;
	auto data = schema.parse(value, ctx);
	Result result;
	result.issues = ctx.issues();
	if (result.issues.empty()) result.data = data ? std::move(*data) : Json(nullptr);
	return result;
}

Json Result::flatten() const {
	Json form = Json::array();
	Json fields = Json::object();
	for (const Issue& issue : issues) {
		if (issue.path.empty()) {
			form.push_back(issue.message);
			continue;
		}
		const Json& first = issue.path.front();
		const std::string key = first.is_string() ? first.get<std::string>() : lapilli::json::stringify(first);
		if (!fields.contains(key)) fields[key] = Json::array();
		fields[key].push_back(issue.message);
	}
	Json out = Json::object();
	out["formErrors"] = std::move(form);
	out["fieldErrors"] = std::move(fields);
	return out;
}

}
