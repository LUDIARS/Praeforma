// Domain: native-server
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
	//regex(re, message): 当たらなければ message (省略時 "Invalid")。判定は呼び出し側が JS の正規表現と同じに書く
	std::shared_ptr<StringSchema> regex(std::function<bool(const std::string&)> test, std::string message = "Invalid") const;
	std::optional<Json> parse(const Json* value, Context& ctx) const override;

private:
	struct Check {
		enum Kind { trim, min, max, regex } kind;
		double value = 0;
		std::function<bool(const std::string&)> test;
		std::string message;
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
	std::shared_ptr<NumberSchema> finite() const;
	std::optional<Json> parse(const Json* value, Context& ctx) const override;

private:
	struct Check {
		enum Kind { integer, min, max, finite } kind = integer;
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
	//.strict(): 知らないキーは捨てずに "Unrecognized key(s) in object: ..." (partial/extend/omit は引き継がない)
	std::shared_ptr<ObjectSchema> strict() const;
	std::optional<Json> parse(const Json* value, Context& ctx) const override;
	const Shape& shape() const { return shape_; }

private:
	Shape shape_;
	bool strict_ = false;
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
//z.record(z.string(), value)
SchemaPtr record(SchemaPtr value, SchemaPtr key = nullptr);
//z.literal(v): === でなければ "Invalid literal value, expected <JSON.stringify(v)>" (値が無くても Required にはならない)
SchemaPtr literal(Json value);
//z.discriminatedUnion(key, [...]): object でなければ型の問題、key の値に当たる選択肢が無ければ
//"Invalid discriminator value. Expected 'a' | 'b'" (位置は key)。当たればその選択肢で検査する
SchemaPtr discriminated_union(std::string key, std::vector<std::pair<std::string, SchemaPtr>> options);
//z.union([...]): 当たった最初のもの、無ければ最初の dirty の問題、それも無ければ "Invalid input"
SchemaPtr union_(std::vector<SchemaPtr> options);
//.superRefine(fn): 中身が aborted でなければ (dirty でも) fn を呼ぶ。fn は ctx に問題を足す (ctx の位置は中身と同じ)
SchemaPtr super_refine(SchemaPtr inner, std::function<void(const Json& value, Context& ctx)> fn);
//.refine(test, { message }): superRefine と同じ時に test を呼び、偽なら message (custom の問題。aborted にはしない)
SchemaPtr refine(SchemaPtr inner, std::function<bool(const Json& value)> test, std::string message);
//z.tuple([...]) (rest なし): 短ければ "Array must contain at least N element(s)" で aborted、
//長ければ "Array must contain at most N element(s)" (dirty) を出し、先頭の N 個だけを検査して返す
SchemaPtr tuple(std::vector<SchemaPtr> items);
//.default(v): 値が無い (undefined) ときは v を中身で検査する。optional(...) で包むと (partial) 無いときは無いまま
SchemaPtr default_(SchemaPtr inner, Json value);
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
