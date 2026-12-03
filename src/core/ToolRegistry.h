#pragma once

#include "core/Tool.h"

#include <memory>
#include <vector>

namespace mt {

class ToolRegistry
{
public:
    static ToolRegistry &instance();
    static void registerBuiltinTools();

    void add(std::unique_ptr<Tool> tool);
    const std::vector<std::unique_ptr<Tool>> &tools() const { return m_tools; }
    Tool *find(const QString &id) const;

private:
    std::vector<std::unique_ptr<Tool>> m_tools;
};

} // namespace mt
