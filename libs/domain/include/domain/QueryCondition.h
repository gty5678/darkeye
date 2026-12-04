#pragma once

#include <QList>
#include <variant>

namespace darkeye
{

template <typename Criteria>
struct QueryCondition final
{
    struct Group final
    {
        enum class Operation { All, Any, None };

        Operation operation = Operation::All;
        QList<QueryCondition> children;
    };

    std::variant<Criteria, Group> expression;
};

} // namespace darkeye
