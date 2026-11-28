#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

#include "gpdma/group.hpp"

namespace gpdma::detail
{

// ============================================================================
// 2Dレジスタ使用判定（Ch0..11の1D専用チャネル誤用防止など）
// ============================================================================

template<std::size_t ChainIndex, std::size_t NodeIndex, typename ROOT>
consteval bool root_type_uses_2d_impl()
{
    using root_t = mutable_group_type_t<ROOT>;
    using chain_t = typename group_chain_type<ChainIndex, root_t>::type;
    using node_t = typename chain_node_type<NodeIndex, chain_t>::type;
    using lli_t = typename node_traits<node_t>::current_type;

    if constexpr (has_ctr3<lli_t>::value || has_cbr2<lli_t>::value)
    {
        return true;
    }
    else if constexpr (NodeIndex + 1 < node_traits<chain_t>::size)
    {
        return root_type_uses_2d_impl<ChainIndex, NodeIndex + 1, root_t>();
    }
    else if constexpr (ChainIndex + 1 < group_traits<root_t>::chain_count)
    {
        return root_type_uses_2d_impl<ChainIndex + 1, 0, root_t>();
    }
    else
    {
        return false;
    }
}

template<typename ROOT>
constexpr bool uses_2d_registers_root_impl(const ROOT& root)
{
    using root_t = std::remove_cvref_t<ROOT>;
    if constexpr (is_fallback_error_v<root_t>)
    {
        return false;
    }
    else
    {
        using err_t = root_error_t<root_t>;
        (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<ROOT>>);
        if constexpr (!std::is_void_v<err_t>)
        {
            return false;
        }
        else if constexpr (root_type_uses_2d_impl<0, 0, root_t>())
        {
            return true;
        }
        else
        {
            const auto nodes = summarize_root_nodes(root);
            for (const auto& n : nodes)
            {
                if (n.has_cbr1_reg && ((n.cbr1_val & CBR1_2D_MASK) != 0))
                {
                    return true;
                }
            }
            return false;
        }
    }
}

// ============================================================================
// GPDMA USEF（User Setting Error）予防のためのレジスタ値整合検査
// ============================================================================

template<
    std::size_t ChainIndex,
    std::size_t NodeIndex,
    WiringRule... RULES,
    typename... CHAINS
>
constexpr bool chain_node_settings_valid(
    const lli_group<wiring_rules<RULES...>, CHAINS...>& root
)
{
    using root_t = lli_group<wiring_rules<RULES...>, CHAINS...>;
    using chain_t = typename group_chain_type<ChainIndex, root_t>::type;

    const auto& cur =
        chain_node_at<NodeIndex>(group_chain_at<ChainIndex>(root)).current;

    if (!valid_gpdma_register_settings(cur))
    {
        return false;
    }

    if constexpr (NodeIndex + 1 < node_traits<chain_t>::size)
    {
        return chain_node_settings_valid<ChainIndex, NodeIndex + 1>(root);
    }
    else if constexpr (ChainIndex + 1 < sizeof...(CHAINS))
    {
        return chain_node_settings_valid<ChainIndex + 1, 0>(root);
    }
    else
    {
        return true;
    }
}

template<typename ROOT>
constexpr bool validate_node_settings_impl(const ROOT& root)
{
    using root_t = std::remove_cvref_t<ROOT>;
    if constexpr (is_fallback_error_v<root_t>)
    {
        return true;
    }
    else
    {
        using err_t = root_error_t<root_t>;
        (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<ROOT>>);
        if constexpr (!std::is_void_v<err_t>)
        {
            return true;
        }
        else
        {
            bool base_ok = false;
            if constexpr (is_finalized_lli_group_v<root_t>)
            {
                base_ok = chain_node_settings_valid<0, 0>(root.root);
            }
            else
            {
                base_ok = chain_node_settings_valid<0, 0>(root);
            }
            if (!base_ok)
            {
                return false;
            }

            const auto nodes = summarize_root_nodes(root);
            constexpr std::size_t total = root_total_nodes<root_t>();
            for (std::size_t s = 0; s < total; ++s)
            {
                if (nodes[s].has_ctr1_reg)
                {
                    const uint32_t src_width = 1UL << (nodes[s].ctr1_val & 0x3UL);
                    std::array<bool, total> visited{};
                    visited[s] = true;
                    int32_t cur = nodes[s].next_index;
                    while (cur >= 0)
                    {
                        const auto idx = static_cast<std::size_t>(cur);
                        if (visited[idx] || nodes[idx].has_ctr1_reg)
                        {
                            break;
                        }
                        visited[idx] = true;
                        if (nodes[idx].has_cbr1_reg && (((nodes[idx].cbr1_val & 0xFFFFUL) % src_width) != 0))
                        {
                            return false;
                        }
                        cur = nodes[idx].next_index;
                    }
                }
            }
            return true;
        }
    }
}

// ============================================================================
// 先頭ノードからの必須レジスタ初期化漏れ・CBR1=0素通り空振り検査
// ============================================================================

template<typename EntryPosition, typename ROOT>
constexpr bool validate_entry_init_impl(const ROOT& root)
{
    using root_t = std::remove_cvref_t<ROOT>;
    if constexpr (is_fallback_error_v<root_t>)
    {
        return true;
    }
    else
    {
        using err_t = root_position_error_t<EntryPosition, root_t>;
        (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<EntryPosition, ROOT>>);
        if constexpr (!std::is_void_v<err_t>)
        {
            return true;
        }
        else
        {
            if (!validate_root_impl(root))
            {
                return false;
            }

            constexpr std::size_t total = root_total_nodes<root_t>();
            const auto nodes = summarize_root_nodes(root);

            std::array<bool, total> visited{};
            int32_t cur = static_cast<int32_t>(root_flat_node_index<EntryPosition, root_t>());
            uint8_t init_mask = 0;
            uint32_t current_bndt = 0;
            bool pending_untransferred_sa = false;
            bool pending_untransferred_da = false;

            while (cur >= 0)
            {
                const auto idx = static_cast<std::size_t>(cur);
                if (visited[idx])
                {
                    return false; // 一度も実転送(BNDT > 0)が行われないままループした
                }
                visited[idx] = true;

                // BNDT == 0のまま前のノードで設定したCSAR/CDARが未転送で上書きされたら空振りバグ
                if ((pending_untransferred_sa && ((nodes[idx].reg_mask & lli_reg_bit::CSAR) != 0)) ||
                    (pending_untransferred_da && ((nodes[idx].reg_mask & lli_reg_bit::CDAR) != 0)))
                {
                    return false;
                }

                init_mask |= nodes[idx].reg_mask;
                if (nodes[idx].has_cbr1_reg)
                {
                    current_bndt = nodes[idx].cbr1_val & 0xFFFFUL;
                }

                if (current_bndt > 0)
                {
                    return (init_mask & lli_reg_bit::REQUIRED_1D) == lli_reg_bit::REQUIRED_1D;
                }

                if ((nodes[idx].reg_mask & lli_reg_bit::CSAR) != 0)
                {
                    pending_untransferred_sa = true;
                }
                if ((nodes[idx].reg_mask & lli_reg_bit::CDAR) != 0)
                {
                    pending_untransferred_da = true;
                }

                cur = nodes[idx].next_index;
            }

            // 実転送が一度も起きずに終端または不正リンクへ達した
            return false;
        }
    }
}

// ============================================================================
// 転送ゼロ（BNDT == 0）の無限空回りループ検査
// ============================================================================

template<std::size_t TotalNodes>
constexpr bool validate_no_empty_loops_from_node(
    const std::array<lli_node_summary, TotalNodes>& nodes,
    std::size_t entry_idx
)
{
    std::array<std::array<int32_t, 2>, TotalNodes> seen_transfers{};
    for (std::size_t i = 0; i < TotalNodes; ++i)
    {
        seen_transfers[i][0] = -1;
        seen_transfers[i][1] = -1;
    }

    int32_t cur = static_cast<int32_t>(entry_idx);
    bool bndt_nonzero = false;
    int32_t total_transfers = 0;

    while (cur >= 0)
    {
        const auto idx = static_cast<std::size_t>(cur);
        if (nodes[idx].has_cbr1_reg)
        {
            bndt_nonzero = ((nodes[idx].cbr1_val & 0xFFFFUL) != 0);
        }

        const std::size_t state_idx = bndt_nonzero ? 1U : 0U;
        if (seen_transfers[idx][state_idx] >= 0)
        {
            return total_transfers > seen_transfers[idx][state_idx];
        }

        seen_transfers[idx][state_idx] = total_transfers;
        if (bndt_nonzero)
        {
            ++total_transfers;
        }

        cur = nodes[idx].next_index;
    }

    return cur == -1;
}

template<typename EntryPosition, typename ROOT>
constexpr bool validate_no_empty_loops_entry_impl(const ROOT& root)
{
    using root_t = std::remove_cvref_t<ROOT>;
    if constexpr (is_fallback_error_v<root_t>)
    {
        return true;
    }
    else
    {
        using err_t = root_position_error_t<EntryPosition, root_t>;
        (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<EntryPosition, ROOT>>);
        if constexpr (!std::is_void_v<err_t>)
        {
            return true;
        }
        else
        {
            if (!validate_root_impl(root))
            {
                return false;
            }

            const auto nodes = summarize_root_nodes(root);
            return validate_no_empty_loops_from_node(
                nodes,
                root_flat_node_index<EntryPosition, root_t>()
            );
        }
    }
}

template<typename ROOT>
constexpr bool validate_no_empty_loops_all_impl(const ROOT& root)
{
    using root_t = std::remove_cvref_t<ROOT>;
    if constexpr (is_fallback_error_v<root_t>)
    {
        return true;
    }
    else
    {
        using err_t = root_error_t<root_t>;
        (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<ROOT>>);
        if constexpr (!std::is_void_v<err_t>)
        {
            return true;
        }
        else
        {
            if (!validate_root_impl(root))
            {
                return false;
            }

            constexpr std::size_t total = root_total_nodes<root_t>();
            const auto nodes = summarize_root_nodes(root);

            std::array<bool, total> has_incoming{};
            for (std::size_t i = 0; i < total; ++i)
            {
                if (nodes[i].next_index >= 0)
                {
                    has_incoming[static_cast<std::size_t>(nodes[i].next_index)] = true;
                }
            }
            for (std::size_t i = 0; i < total; ++i)
            {
                if (!has_incoming[i] && !validate_no_empty_loops_from_node(nodes, i))
                {
                    return false;
                }
            }

            // どこかのノードでBNDT > 0が設定された後に到達できるノードをマークする
            std::array<bool, total> can_have_nonzero_bndt{};
            for (std::size_t s = 0; s < total; ++s)
            {
                if (nodes[s].has_cbr1_reg && ((nodes[s].cbr1_val & 0xFFFFUL) != 0))
                {
                    int32_t cur = static_cast<int32_t>(s);
                    std::array<bool, total> visited{};
                    while (cur >= 0)
                    {
                        const auto idx = static_cast<std::size_t>(cur);
                        if (visited[idx])
                        {
                            break;
                        }
                        visited[idx] = true;
                        if (idx != s && nodes[idx].has_cbr1_reg && ((nodes[idx].cbr1_val & 0xFFFFUL) == 0))
                        {
                            break;
                        }
                        can_have_nonzero_bndt[idx] = true;
                        cur = nodes[idx].next_index;
                    }
                }
            }

            // 全ての閉路に少なくとも1つの実転送可能ノードが含まれ、かつ閉路内でBNDT=0固定にならないか検査
            for (std::size_t start = 0; start < total; ++start)
            {
                std::array<bool, total> visited{};
                int32_t cur = static_cast<int32_t>(start);
                while (cur >= 0 && !visited[static_cast<std::size_t>(cur)])
                {
                    visited[static_cast<std::size_t>(cur)] = true;
                    cur = nodes[static_cast<std::size_t>(cur)].next_index;
                }

                if (cur == static_cast<int32_t>(start))
                {
                    bool any_sets_positive = false;
                    bool any_sets_zero = false;
                    bool any_can_transfer = false;

                    int32_t c = cur;
                    do
                    {
                        const auto c_idx = static_cast<std::size_t>(c);
                        if (nodes[c_idx].has_cbr1_reg)
                        {
                            if ((nodes[c_idx].cbr1_val & 0xFFFFUL) != 0)
                            {
                                any_sets_positive = true;
                            }
                            else
                            {
                                any_sets_zero = true;
                            }
                        }
                        if (can_have_nonzero_bndt[c_idx])
                        {
                            any_can_transfer = true;
                        }
                        c = nodes[c_idx].next_index;
                    } while (c != cur);

                    if (!any_sets_positive && (any_sets_zero || !any_can_transfer))
                    {
                        return false;
                    }
                }
            }

            return true;
        }
    }
}

// ============================================================================
// 静的グラフ構造検査（未到達ノード検出・ワンショット非巡回検査）
// ============================================================================

template<typename EntryPosition, typename ROOT>
constexpr bool all_nodes_reachable_impl(const ROOT& root)
{
    using root_t = std::remove_cvref_t<ROOT>;
    if constexpr (is_fallback_error_v<root_t>)
    {
        return true;
    }
    else
    {
        using err_t = root_position_error_t<EntryPosition, root_t>;
        (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<EntryPosition, ROOT>>);
        if constexpr (!std::is_void_v<err_t>)
        {
            return true;
        }
        else
        {
            if (!validate_root_impl(root))
            {
                return false;
            }

            constexpr std::size_t total = root_total_nodes<root_t>();
            const auto nodes = summarize_root_nodes(root);

            std::array<bool, total> visited{};
            int32_t cur = static_cast<int32_t>(root_flat_node_index<EntryPosition, root_t>());
            while (cur >= 0)
            {
                const auto idx = static_cast<std::size_t>(cur);
                if (visited[idx])
                {
                    break;
                }
                visited[idx] = true;
                cur = nodes[idx].next_index;
            }

            for (std::size_t i = 0; i < total; ++i)
            {
                if (!visited[i])
                {
                    return false;
                }
            }
            return true;
        }
    }
}

template<typename EntryPosition, typename ROOT>
constexpr bool is_acyclic_impl(const ROOT& root)
{
    using root_t = std::remove_cvref_t<ROOT>;
    if constexpr (is_fallback_error_v<root_t>)
    {
        return true;
    }
    else
    {
        using err_t = root_position_error_t<EntryPosition, root_t>;
        (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<EntryPosition, ROOT>>);
        if constexpr (!std::is_void_v<err_t>)
        {
            return true;
        }
        else
        {
            if (!validate_root_impl(root))
            {
                return false;
            }

            constexpr std::size_t total = root_total_nodes<root_t>();
            const auto nodes = summarize_root_nodes(root);

            std::array<bool, total> visited{};
            int32_t cur = static_cast<int32_t>(root_flat_node_index<EntryPosition, root_t>());
            while (cur >= 0)
            {
                const auto idx = static_cast<std::size_t>(cur);
                if (visited[idx])
                {
                    return false;
                }
                visited[idx] = true;
                cur = nodes[idx].next_index;
            }

            return cur == -1;
        }
    }
}

} // namespace gpdma::detail
