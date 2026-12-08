#pragma once
namespace pso {
constexpr bool remoteEligible(bool localKnown,bool sameAddress,bool engineLocal,bool sameUuid,bool validIds) noexcept {
    return localKnown && validIds && !sameAddress && !engineLocal && !sameUuid;
}
}
