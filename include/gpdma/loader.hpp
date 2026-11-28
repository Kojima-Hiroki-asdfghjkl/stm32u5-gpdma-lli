#pragma once

#include <cstdint>
#include <type_traits>

#include "gpdma/group.hpp"
#include "gpdma/detail/diagnostics.hpp"

namespace gpdma
{

template<typename CHANNEL>
concept GPDMAChannel =
    requires(CHANNEL& channel, uint32_t value) {
        channel.CLBAR = value;
        channel.CLLR = value;
    };

// 停止中のDMAチャネルへROOTの開始位置を設定する。
// 本関数はチャネルを停止・開始しない。
// CCR.EN == 1の場合、CLBAR/CLLRはロックされるため設定は反映されない。
// 64KB境界配置はリンカ側で保証する。
template<typename POSITION, GPDMAChannel CHANNEL, typename ROOT>
inline void load_lli(
    CHANNEL& channel,
    const ROOT& root
)
{
    using root_t = std::remove_cvref_t<ROOT>;
    if constexpr (detail::is_fallback_error_v<root_t>)
    {
        return;
    }
    else
    {
        using err_t = std::conditional_t<
            !is_finalized_lli_group_v<root_t>,
            detail::unfinalized_load_lli_error<>,
            detail::position_error_t<POSITION, root_t>
        >;
        (void)sizeof(detail::trigger_diagnostic<err_t, detail::dependent_true_v<POSITION, ROOT>>);
        if constexpr (std::is_void_v<err_t>)
        {
            const uintptr_t root_address =
                reinterpret_cast<uintptr_t>(&root.root);

            channel.CLBAR =
                static_cast<uint32_t>(root_address);
            channel.CLLR = start_cllr<POSITION>(root);
        }
    }
}

} // namespace gpdma
