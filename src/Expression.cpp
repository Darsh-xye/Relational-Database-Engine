#include "../include/Expression.h"

std::string toString(CompareOp op) {
    switch (op) {
        case CompareOp::EQUAL:         return "=";
        case CompareOp::LESS:          return "<";
        case CompareOp::LESS_EQUAL:    return "<=";
        case CompareOp::GREATER:       return ">";
        case CompareOp::GREATER_EQUAL: return ">=";
    }
    return "?";
}

ComparisonExpression::ComparisonExpression(uint32_t colIdx, CompareOp op, const DBValue& val)
    : columnIndex(colIdx), op(op), value(val) {}

bool ComparisonExpression::evaluate(const Row& row) const {
    const auto& values = row.getValues();
    if (columnIndex >= values.size()) {
        return false; // Out of bounds
    }

    const DBValue& rowValue = values[columnIndex];
    if (rowValue.type != value.type) return false;

    // cmp < 0: row value is smaller, 0: equal, > 0: row value is larger
    int cmp;
    if (rowValue.type == DataType::INT) {
        cmp = (rowValue.intValue < value.intValue) ? -1 : (rowValue.intValue > value.intValue ? 1 : 0);
    } else {
        cmp = rowValue.stringValue.compare(value.stringValue);
    }

    switch (op) {
        case CompareOp::EQUAL:         return cmp == 0;
        case CompareOp::LESS:          return cmp < 0;
        case CompareOp::LESS_EQUAL:    return cmp <= 0;
        case CompareOp::GREATER:       return cmp > 0;
        case CompareOp::GREATER_EQUAL: return cmp >= 0;
    }
    return false;
}

AndExpression::AndExpression(std::unique_ptr<AbstractExpression> left, std::unique_ptr<AbstractExpression> right)
    : left(std::move(left)), right(std::move(right)) {}

bool AndExpression::evaluate(const Row& row) const {
    return left->evaluate(row) && right->evaluate(row);
}
