#pragma once
#include <string_view>
namespace pso {
constexpr bool needsRefresh(std::string_view applied,std::string_view desired) noexcept {
    return applied!=desired;
}
}
