#pragma once
//zod v3 (server が使う 3.25) のうち、移したルートが使う部分の写し。
//検査の順と既定の文言、safeParse の出力 (知らないキーは捨てる)、error.flatten() の形を zod と同じにする。
//  値が無い (undefined) は nullptr で表す
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "lapilli/json.hpp"

namespace pf::zod {

using lapilli::Json;

struct Issue {
	std::vector<Json> path;	//キーは文字列、配列の位置は数
	std::string message;
};

class Context {
public:
	Context() = default;
	//union の選択肢ごとの検査 (同じ位置から始める)
	explicit Context(std::vector<Json> path) : path_(std::move(path)) {}
	void add(std::string message) { issues_.push_back({ path_, std::move(message) }); }
	//zod の INVALID (aborted)。dirty (検査だけ落ちた) と分ける。入れ物は中身が aborted なら aborted
	void abort() { aborted_ = true; }
	bool aborted() const { return aborted_; }
	const std::vector<Json>& path() const { return path_; }
	void append(const Context& other) { issues_.insert(issues_.end(), other.issues_.begin(), other.issues_.end()); }
	void push(Json key) { path_.push_back(std::move(key)); }
	void pop() { path_.pop_back(); }
	const std::vector<Issue>& issues() const { return issues_; }

private:
	std::vector<Issue> issues_;
	std::vector<Json> path_;
	bool aborted_ = false;
};

class Schema {
public:
	virtual ~Schema() = default;
	//出力 (空は undefined)。問題は ctx に積む
	virtual std::optional<Json> parse(const Json* value, Context& ctx) const = 0;
};
using SchemaPtr = std::shared_ptr<const Schema>;

//getParsedType の名前 (JSON で出てくるものだけ)
std::string parsed_type(const Json* value);

class StringSchema : public Schema {
public:
	std::shared_ptr<StringSchema> trim() const;
	std::shared_ptr<StringSchema> min(double n) const;
	std::shared_ptr<StringSchema> max(double n) const;
	//regex(re): 当たらなければ "Invalid"。判定は呼び出し側が JS の正規表現と同じに書く
	std::shared_ptr<StringSchema> regex(std::function<bool(const std::string&)> test) const;
	std::optional<Json> parse(const Json* value, Context& ctx) const override;

private:
	struct Check {
		enum Kind { trim, min, max, regex } kind;
		double value = 0;
		std::function<bool(const std::string&)> test;
	};
	std::vector<Check> checks_;
	std::shared_ptr<StringSchema> with(Check check) const;
};

class NumberSchema : public Schema {
public:
	std::shared_ptr<NumberSchema> int_() const;
	std::shared_ptr<NumberSchema> positive() const;
	std::shared_ptr<NumberSchema> min(double n) const;	//gte
	std::shared_ptr<NumberSchema> max(double n) const;	//lte
	std::optional<Json> parse(const Json* value, Context& ctx) const override;

private:
	struct Check {
		enum Kind { integer, min, max } kind;
		double value = 0;
		bool inclusive = true;
	};
	std::vector<Check> checks_;
	std::shared_ptr<NumberSchema> with(Check check) const;
};

class ObjectSchema : public Schema {
public:
	using Shape = std::vector<std::pair<std::string, SchemaPtr>>;
	explicit ObjectSchema(Shape shape) : shape_(std::move(shape)) {}
	std::shared_ptr<ObjectSchema> partial() const;
	std::shared_ptr<ObjectSchema> extend(const Shape& more) const;
	std::shared_ptr<ObjectSchema> omit(const std::vector<std::string>& keys) const;
	std::optional<Json> parse(const Json* value, Context& ctx) const override;
	const Shape& shape() const { return shape_; }

private:
	Shape shape_;
};

std::shared_ptr<StringSchema> string();
std::shared_ptr<NumberSchema> number();
SchemaPtr boolean();
SchemaPtr unknown();
SchemaPtr enum_(std::vector<std::string> values);
//length は exact (z.array(x).length(n))
SchemaPtr array(SchemaPtr element, std::optional<double> min = std::nullopt, std::optional<double> max = std::nullopt,
	std::optional<double> length = std::nullopt);
std::shared_ptr<ObjectSchema> object(ObjectSchema::Shape shape);
//z.union([...]): 当たった最初のもの、無ければ最初の dirty の問題、それも無ければ "Invalid input"
SchemaPtr union_(std::vector<SchemaPtr> options);
SchemaPtr optional(SchemaPtr inner);
SchemaPtr nullable(SchemaPtr inner);
SchemaPtr nullish(SchemaPtr inner);

struct Result {
	std::optional<Json> data;	//成功したときだけ
	std::vector<Issue> issues;
	bool success() const { return issues.empty(); }
	//error.flatten(): { formErrors, fieldErrors }
	Json flatten() const;
};
Result safe_parse(const Schema& schema, const Json* value);

}
