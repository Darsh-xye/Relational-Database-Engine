#pragma once
#include "Row.h"
#include "Schema.h"
#include "Types.h"
#include <memory>
#include <string>

enum class CompareOp { EQUAL, LESS, LESS_EQUAL, GREATER, GREATER_EQUAL };

std::string toString(CompareOp op);

// AbstractExpression: Evaluates a condition against a Row
class AbstractExpression {
public:
    virtual ~AbstractExpression() = default;
    virtual bool evaluate(const Row& row) const = 0;
};

// ComparisonExpression: <column> <op> <constant>, e.g. id >= 10 or name = 'bob'
class ComparisonExpression : public AbstractExpression {
private:
    uint32_t columnIndex;
    CompareOp op;
    DBValue value;

public:
    ComparisonExpression(uint32_t colIdx, CompareOp op, const DBValue& val);
    bool evaluate(const Row& row) const override;
};

// AndExpression: true only if both sides are true
class AndExpression : public AbstractExpression {
private:
    std::unique_ptr<AbstractExpression> left;
    std::unique_ptr<AbstractExpression> right;

public:
    AndExpression(std::unique_ptr<AbstractExpression> left, std::unique_ptr<AbstractExpression> right);
    bool evaluate(const Row& row) const override;
};
