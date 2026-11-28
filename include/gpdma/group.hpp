#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>

#include "gpdma/types.hpp"
#include "gpdma/detail/group_meta.hpp"
#include "gpdma/detail/group_wiring.hpp"

namespace gpdma
{

template<typename T>
struct is_finalized_lli_group : std::false_type
{
};

template<typename HEAD, typename... TAIL>
    requires (detail::is_lli_list_v<HEAD> && (detail::is_lli_list_v<TAIL> && ...))
struct is_finalized_lli_group<finalized_lli_group<HEAD, TAIL...>> : std::true_type
{
};

template<typename T>
inline constexpr bool is_finalized_lli_group_v =
    is_finalized_lli_group<std::remove_cvref_t<T>>::value;

template<typename T>
concept MutableLliGroup =
    detail::is_mutable_lli_group_v<T>;

template<typename T>
concept FinalizedLliGroup =
    is_finalized_lli_group_v<T>;

template<typename T>
concept GroupBuildItem =
    detail::GroupBuildPart<T> ||
    WiringRule<T>;

template<typename GroupTag, typename ListTag, typename GROUP>
struct group_list_index : detail::group_list_index_impl<GroupTag, ListTag, GROUP>
{
};

template<typename GroupTag, typename ListTag, typename GROUP>
inline constexpr bool group_has_list_v =
    group_list_index<
        GroupTag,
        ListTag,
        std::remove_cvref_t<GROUP>
    >::value <
    group_traits<std::remove_cvref_t<GROUP>>::chain_count;

template<typename POSITION, typename GROUP>
struct node_position_traits
    : detail::node_position_traits_impl<
          std::remove_cvref_t<POSITION>,
          std::remove_cvref_t<GROUP>
      >
{
};

template<std::size_t ChainIndex, std::size_t NodeIndex, typename GROUP>
concept ValidGroupNode =
    (ChainIndex <
        group_traits<std::remove_cvref_t<GROUP>>::chain_count) &&
    requires {
        typename group_chain_type<
            ChainIndex,
            std::remove_cvref_t<GROUP>
        >::type;
        requires (
            NodeIndex <
            node_traits<
                typename group_chain_type<
                    ChainIndex,
                    std::remove_cvref_t<GROUP>
                >::type
            >::size
        );
    };

template<typename POSITION, typename GROUP>
concept ValidNodePosition =
    node_position_traits<POSITION, GROUP>::valid &&
    ValidGroupNode<
        node_position_traits<POSITION, GROUP>::chain_index,
        node_position_traits<POSITION, GROUP>::node_index,
        GROUP
    >;

template<typename GroupTag, typename ListTag, typename Chain>
consteval auto make_list(Chain chain)
{
    using chain_t = std::remove_cvref_t<Chain>;
    if constexpr (!detail::is_lli_node_v<chain_t>)
    {
        (void)sizeof(detail::trigger_diagnostic<detail::invalid_lli_chain_error<chain_t>, detail::dependent_true_v<Chain>>);
        return detail::fallback_lli_list();
    }
    else
    {
        return lli_list<GroupTag, ListTag, chain_t>{chain};
    }
}

// Groupタグだけを省略し、Listタグによる名前付き位置指定を維持する。
template<typename ListTag, typename Chain>
consteval auto make_list(Chain chain)
{
    return make_list<default_group_tag, ListTag>(chain);
}

// Group/Listタグを両方省略する。
// Chain型が同じListを複数含めても、名前付き位置APIを使わないため許可する。
template<typename Chain>
consteval auto make_list(Chain chain)
{
    return make_list<default_group_tag, anonymous_list_tag<Chain>>(chain);
}

// List末尾を同一Groupタグ内の次Listへ自動接続しない。
template<
    typename GroupTag,
    typename ListTag,
    typename Chain,
    bool ExplicitEnd
>
consteval auto end_list(
    const lli_list<GroupTag, ListTag, Chain, ExplicitEnd>& list
)
{
    return lli_list<GroupTag, ListTag, Chain, true>{list.chain};
}

// ROOT内のチェーン先頭LLIのオフセットを型から求める。
template<std::size_t Index, typename GROUP>
constexpr std::size_t lli_offset()
{
    using group_t = std::remove_cvref_t<GROUP>;
    if constexpr (detail::is_fallback_error_v<group_t>)
    {
        return std::size_t{0};
    }
    else
    {
        constexpr std::size_t count = group_traits<group_t>::chain_count;
        using err_t = std::conditional_t<
            !std::is_void_v<detail::root_error_t<group_t>>,
            detail::root_error_t<group_t>,
            std::conditional_t<
                (Index >= count),
                detail::chain_index_out_of_range_error<Index, count>,
                void
            >
        >;
        (void)sizeof(detail::trigger_diagnostic<err_t, detail::dependent_true_v<GROUP>>);
        if constexpr (!std::is_void_v<err_t>)
        {
            return std::size_t{0};
        }
        else
        {
            using chain_t =
                typename group_chain_type<Index, group_t>::type;

            return
                group_chain_offset<Index, group_t>() +
                chain_node_offset<0, chain_t>();
        }
    }
}

// チェーン番号からLLI型とROOT基準のオフセットを求め、開始用CLLRを生成する。
template<std::size_t Index, typename ROOT>
constexpr uint32_t start_cllr(
    const ROOT&
)
{
    using group_t = std::remove_cvref_t<ROOT>;
    if constexpr (detail::is_fallback_error_v<group_t>)
    {
        return 0;
    }
    else
    {
        constexpr std::size_t count = group_traits<group_t>::chain_count;
        using err_t = std::conditional_t<
            !std::is_void_v<detail::root_error_t<group_t>>,
            detail::root_error_t<group_t>,
            std::conditional_t<
                (Index >= count),
                detail::chain_index_out_of_range_error<Index, count>,
                void
            >
        >;
        (void)sizeof(detail::trigger_diagnostic<err_t, detail::dependent_true_v<ROOT>>);
        if constexpr (!std::is_void_v<err_t>)
        {
            return 0;
        }
        else
        {
            using chain_t =
                typename group_chain_type<Index, group_t>::type;
            using lli_t = typename node_traits<chain_t>::current_type;

            constexpr std::size_t offset = lli_offset<Index, group_t>();

            static_assert(
                (offset & 0x3U) == 0,
                "LLI start target must be 4-byte aligned"
            );
            static_assert(
                offset <= 0xFFFCU,
                "LLI start target exceeds the 16-bit CLLR.LA offset range"
            );

            return start_cllr<lli_t>(static_cast<uint32_t>(offset));
        }
    }
}

// node_atで指定した位置のLLI型とROOT基準オフセットから開始用CLLRを生成する。
template<typename POSITION, typename ROOT>
    requires (!std::convertible_to<const ROOT&, uint32_t>)
constexpr uint32_t start_cllr(
    const ROOT&
)
{
    using root_t = std::remove_cvref_t<ROOT>;
    if constexpr (detail::is_fallback_error_v<root_t>)
    {
        return 0;
    }
    else
    {
        using err_t = detail::root_position_error_t<POSITION, root_t>;
        (void)sizeof(detail::trigger_diagnostic<err_t, detail::dependent_true_v<POSITION, ROOT>>);
        if constexpr (!std::is_void_v<err_t>)
        {
            return 0;
        }
        else
        {
            using position_t = node_position_traits<POSITION, root_t>;
            using chain_t =
                typename group_chain_type<position_t::chain_index, root_t>::type;
            using node_t =
                typename chain_node_type<position_t::node_index, chain_t>::type;
            using lli_t = typename node_traits<node_t>::current_type;

            constexpr std::size_t offset =
                group_chain_offset<position_t::chain_index, root_t>() +
                chain_node_offset<position_t::node_index, chain_t>();

            static_assert(
                (offset & 0x3U) == 0,
                "LLI start target must be 4-byte aligned"
            );
            static_assert(
                offset <= 0xFFFCU,
                "LLI start target exceeds the 16-bit CLLR.LA offset range"
            );

            return start_cllr<lli_t>(static_cast<uint32_t>(offset));
        }
    }
}

// 未finalizeのGroupに新しいインスタンスタグを付け、配線ルールも変換した新しいGroupを返す。
template<typename InstanceTag, typename GROUP>
[[nodiscard]]
consteval auto instantiate(
    const GROUP& group
)
{
    using group_t = std::remove_cvref_t<GROUP>;
    if constexpr (detail::is_fallback_error_v<group_t>)
    {
        return detail::fallback_mutable_group();
    }
    else
    {
        using inst_err_t = std::conditional_t<
            is_finalized_lli_group_v<group_t>,
            detail::finalized_group_immutable_error<>,
            std::conditional_t<
                !detail::is_mutable_lli_group_v<group_t>,
                detail::invalid_lli_root_error<group_t>,
                void
            >
        >;

        (void)sizeof(detail::trigger_diagnostic<inst_err_t, detail::dependent_true_v<GROUP>>);

        if constexpr (!std::is_void_v<inst_err_t>)
        {
            return detail::fallback_mutable_group();
        }
        else
        {
            auto root = detail::instantiate_group_raw<InstanceTag>(group);
            using root_t = decltype(root);

            if constexpr (!std::is_standard_layout_v<root_t>)
            {
                (void)sizeof(detail::trigger_diagnostic<detail::non_standard_layout_group_error<>, detail::dependent_true_v<GROUP>>);
                return detail::fallback_mutable_group();
            }
            else if constexpr (sizeof(root_t) > 0x10000U)
            {
                (void)sizeof(detail::trigger_diagnostic<detail::oversized_lli_group_error<sizeof(root_t)>, detail::dependent_true_v<GROUP>>);
                return detail::fallback_mutable_group();
            }
            else
            {
                detail::wire_and_validate_group(root);
                return root;
            }
        }
    }
}

// List、未finalize Group、および配線ルールを統合して一つのGroupにする。
template<typename... ITEMS>
consteval auto make_lli_group(const ITEMS&... items)
{
    if constexpr ((detail::is_fallback_error_v<ITEMS> || ...))
    {
        return detail::fallback_mutable_group();
    }
    else
    {
        using bad_item_err_t = detail::first_bad_build_item_error_t<ITEMS...>;

        if constexpr (!std::is_void_v<bad_item_err_t>)
        {
            (void)sizeof(detail::trigger_diagnostic<bad_item_err_t, detail::dependent_true_v<ITEMS...>>);
            return detail::fallback_mutable_group();
        }
        else if constexpr (!(detail::GroupBuildPart<ITEMS> || ...))
        {
            (void)sizeof(detail::trigger_diagnostic<detail::empty_lli_group_build_error<>, detail::dependent_true_v<ITEMS...>>);
            return detail::fallback_mutable_group();
        }
        else
        {
            using inner_rules_t = concat_wiring_rules_t<detail::item_inner_rules_t<ITEMS>...>;
            using outer_rules_t = concat_wiring_rules_t<detail::item_outer_rules_t<ITEMS>...>;
            using combined_rules_t = concat_wiring_rules_t<inner_rules_t, outer_rules_t>;
            using shapes_t = detail::concat_list_shapes_t<detail::item_list_shapes_t<ITEMS>...>;
            using err_t = detail::first_error_t<
                detail::first_duplicate_tag_error_t<shapes_t>,
                detail::first_error_t<
                    detail::first_invalid_wiring_error_t<combined_rules_t, shapes_t>,
                    detail::first_conflicting_wiring_error_t<outer_rules_t, shapes_t>
                >
            >;

            (void)sizeof(detail::trigger_diagnostic<err_t, detail::dependent_true_v<ITEMS...>>);

            if constexpr (!std::is_void_v<err_t>)
            {
                return detail::fallback_mutable_group();
            }
            else
            {
                auto root = detail::retag_group_rules<combined_rules_t>(
                    detail::concat_items_to_raw_group(items...)
                );
                using root_t = decltype(root);

                if constexpr (!std::is_standard_layout_v<root_t>)
                {
                    (void)sizeof(detail::trigger_diagnostic<detail::non_standard_layout_group_error<>, detail::dependent_true_v<ITEMS...>>);
                    return detail::fallback_mutable_group();
                }
                else if constexpr (sizeof(root_t) > 0x10000U)
                {
                    (void)sizeof(detail::trigger_diagnostic<detail::oversized_lli_group_error<sizeof(root_t)>, detail::dependent_true_v<ITEMS...>>);
                    return detail::fallback_mutable_group();
                }
                else
                {
                    detail::wire_and_validate_group(root);
                    return root;
                }
            }
        }
    }
}

// 妥当性確認済みのROOTへ型を変え、配線ルール型を外してdescriptor/DMA APIへ渡せる状態にする。
template<typename GROUP>
[[nodiscard]]
consteval auto finalize_lli_group(
    const GROUP& root
)
{
    using group_t = std::remove_cvref_t<GROUP>;
    if constexpr (detail::is_fallback_error_v<group_t>)
    {
        return detail::fallback_finalized_group();
    }
    else
    {
        using fin_err_t = std::conditional_t<
            is_finalized_lli_group_v<group_t>,
            detail::finalized_group_immutable_error<>,
            std::conditional_t<
                !detail::is_mutable_lli_group_v<group_t>,
                detail::invalid_lli_root_error<group_t>,
                void
            >
        >;

        (void)sizeof(detail::trigger_diagnostic<fin_err_t, detail::dependent_true_v<GROUP>>);

        if constexpr (!std::is_void_v<fin_err_t>)
        {
            return detail::fallback_finalized_group();
        }
        else
        {
            return detail::finalize_validated_mutable_group(root);
        }
    }
}

template<typename LEFT, typename RIGHT, typename... RULES>
consteval auto append_lli_group(
    const LEFT& left,
    const RIGHT& right,
    const RULES&... rules
)
{
    using left_t = std::remove_cvref_t<LEFT>;
    using right_t = std::remove_cvref_t<RIGHT>;
    if constexpr (
        detail::is_fallback_error_v<left_t> ||
        detail::is_fallback_error_v<right_t> ||
        (detail::is_fallback_error_v<RULES> || ...)
    )
    {
        return detail::fallback_mutable_group();
    }
    else
    {
        using append_err_t = std::conditional_t<
            is_finalized_lli_group_v<left_t> || is_finalized_lli_group_v<right_t>,
            detail::finalized_group_immutable_error<>,
            std::conditional_t<
                !detail::is_mutable_lli_group_v<left_t>,
                detail::invalid_lli_root_error<left_t>,
                std::conditional_t<
                    !detail::is_mutable_lli_group_v<right_t>,
                    detail::invalid_lli_root_error<right_t>,
                    detail::first_bad_append_rule_error_t<RULES...>
                >
            >
        >;

        (void)sizeof(detail::trigger_diagnostic<append_err_t, detail::dependent_true_v<LEFT, RIGHT, RULES...>>);

        if constexpr (!std::is_void_v<append_err_t>)
        {
            return detail::fallback_mutable_group();
        }
        else
        {
            return make_lli_group(left, right, rules...);
        }
    }
}

} // namespace gpdma
