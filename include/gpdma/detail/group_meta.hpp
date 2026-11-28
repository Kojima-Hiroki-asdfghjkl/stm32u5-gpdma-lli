#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

#include "gpdma/types.hpp"
#include "gpdma/detail/diagnostics.hpp"
#include "gpdma/detail/layout_traits.hpp"

namespace gpdma::detail
{

template<typename T>
struct is_lli_list : std::false_type
{
};

template<typename GroupTag, typename ListTag, typename Chain, bool ExplicitEnd>
struct is_lli_list<lli_list<GroupTag, ListTag, Chain, ExplicitEnd>>
    : std::true_type
{
};

template<typename T>
inline constexpr bool is_lli_list_v =
    is_lli_list<std::remove_cvref_t<T>>::value;

template<typename T>
struct is_lli_node : std::false_type
{
};

template<LLIType... Ts>
struct is_lli_node<LLI_Node<Ts...>> : std::true_type
{
};

template<typename T>
inline constexpr bool is_lli_node_v =
    is_lli_node<std::remove_cvref_t<T>>::value;

template<typename T>
struct is_mutable_lli_group : std::false_type
{
};

template<WiringRule... RULES, typename HEAD, typename... TAIL>
    requires (is_lli_list_v<HEAD> && (is_lli_list_v<TAIL> && ...))
struct is_mutable_lli_group<lli_group<wiring_rules<RULES...>, HEAD, TAIL...>>
    : std::true_type
{
};

template<typename T>
inline constexpr bool is_mutable_lli_group_v =
    is_mutable_lli_group<std::remove_cvref_t<T>>::value;

template<typename T>
struct is_finalized_lli_group_impl : std::false_type
{
};

template<typename HEAD, typename... TAIL>
    requires (is_lli_list_v<HEAD> && (is_lli_list_v<TAIL> && ...))
struct is_finalized_lli_group_impl<finalized_lli_group<HEAD, TAIL...>> : std::true_type
{
};

template<typename T>
inline constexpr bool is_finalized_lli_group_impl_v =
    is_finalized_lli_group_impl<std::remove_cvref_t<T>>::value;

template<typename GroupTag, typename ListTag, typename GROUP>
struct group_list_index_impl
{
    static constexpr std::size_t value = 0;
};

template<
    typename GroupTag,
    typename ListTag,
    WiringRule... RULES,
    typename HEAD,
    typename... TAIL
>
struct group_list_index_impl<
    GroupTag,
    ListTag,
    lli_group<wiring_rules<RULES...>, HEAD, TAIL...>
>
{
private:
    static constexpr bool matches =
        !is_anonymous_list_tag_v<ListTag> &&
        !std::is_same_v<GroupTag, fallback_group_tag> &&
        std::is_same_v<GroupTag, typename list_traits<HEAD>::group_tag> &&
        std::is_same_v<ListTag, typename list_traits<HEAD>::list_tag>;

public:
    static constexpr std::size_t value = [] {
        if constexpr (matches)
        {
            return std::size_t{0};
        }
        else
        {
            return std::size_t{1} +
                group_list_index_impl<
                    GroupTag,
                    ListTag,
                    lli_group<wiring_rules<>, TAIL...>
                >::value;
        }
    }();
};

template<typename GroupTag, typename ListTag, WiringRule... RULES>
struct group_list_index_impl<GroupTag, ListTag, lli_group<wiring_rules<RULES...>>>
{
    static constexpr std::size_t value = 0;
};

template<typename GroupTag, typename ListTag, typename... LISTS>
struct group_list_index_impl<
    GroupTag,
    ListTag,
    finalized_lli_group<LISTS...>
> : group_list_index_impl<GroupTag, ListTag, lli_group<wiring_rules<>, LISTS...>>
{
};

template<typename GroupTag, typename ListTag, typename GROUP>
inline constexpr bool group_has_list_impl_v =
    group_list_index_impl<
        GroupTag,
        ListTag,
        std::remove_cvref_t<GROUP>
    >::value <
    group_traits<std::remove_cvref_t<GROUP>>::chain_count;

template<typename POSITION, typename GROUP>
struct node_position_traits_impl
{
    static constexpr bool valid = false;
    static constexpr std::size_t chain_index = 0;
    static constexpr std::size_t node_index = 0;
};

template<
    typename GroupTag,
    typename ListTag,
    std::size_t NodeIndex,
    typename GROUP
>
struct node_position_traits_impl<
    node_at<GroupTag, ListTag, NodeIndex>,
    GROUP
>
{
    static constexpr bool valid =
        group_has_list_impl_v<GroupTag, ListTag, GROUP>;
    static constexpr std::size_t chain_index =
        group_list_index_impl<
            GroupTag,
            ListTag,
            std::remove_cvref_t<GROUP>
        >::value;
    static constexpr std::size_t node_index = NodeIndex;
};

template<typename GroupTag, typename ListTag, typename GROUP>
struct node_position_traits_impl<
    list_entry<GroupTag, ListTag>,
    GROUP
>
{
    static constexpr bool valid =
        group_has_list_impl_v<GroupTag, ListTag, GROUP>;
    static constexpr std::size_t chain_index =
        group_list_index_impl<
            GroupTag,
            ListTag,
            std::remove_cvref_t<GROUP>
        >::value;
    static constexpr std::size_t node_index = 0;
};

template<typename GroupTag, typename ListTag, typename GROUP>
struct node_position_traits_impl<
    list_tail<GroupTag, ListTag>,
    GROUP
>
{
    static constexpr bool valid =
        group_has_list_impl_v<GroupTag, ListTag, GROUP>;
    static constexpr std::size_t chain_index =
        group_list_index_impl<
            GroupTag,
            ListTag,
            std::remove_cvref_t<GROUP>
        >::value;
    static constexpr std::size_t node_index =
        list_tail_node_index<
            valid,
            chain_index,
            std::remove_cvref_t<GROUP>
        >::value;
};

template<std::size_t ChainIndex, std::size_t NodeIndex, typename GROUP>
concept valid_group_node_v =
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
concept valid_node_position_v =
    node_position_traits_impl<
        std::remove_cvref_t<POSITION>,
        std::remove_cvref_t<GROUP>
    >::valid &&
    valid_group_node_v<
        node_position_traits_impl<
            std::remove_cvref_t<POSITION>,
            std::remove_cvref_t<GROUP>
        >::chain_index,
        node_position_traits_impl<
            std::remove_cvref_t<POSITION>,
            std::remove_cvref_t<GROUP>
        >::node_index,
        GROUP
    >;

template<typename T>
struct is_fallback_error_list : std::false_type
{
};

template<typename Chain, bool ExplicitEnd>
struct is_fallback_error_list<
    lli_list<fallback_group_tag, fallback_list_tag, Chain, ExplicitEnd>
> : std::true_type
{
};

template<typename T>
inline constexpr bool is_fallback_error_list_v =
    is_fallback_error_list<std::remove_cvref_t<T>>::value;

consteval auto fallback_lli_list()
{
    return lli_list<fallback_group_tag, fallback_list_tag, LLI_Node<LLI__t>>{};
}

template<typename T>
struct is_fallback_error_group : std::false_type
{
};

template<WiringRule... RULES, typename Chain, bool ExplicitEnd>
struct is_fallback_error_group<
    lli_group<wiring_rules<RULES...>, lli_list<fallback_group_tag, fallback_list_tag, Chain, ExplicitEnd>>
> : std::true_type
{
};

template<typename Chain, bool ExplicitEnd>
struct is_fallback_error_group<
    finalized_lli_group<lli_list<fallback_group_tag, fallback_list_tag, Chain, ExplicitEnd>>
> : std::true_type
{
};

template<typename T>
inline constexpr bool is_fallback_error_group_v =
    is_fallback_error_group<std::remove_cvref_t<T>>::value;

template<typename T>
inline constexpr bool is_fallback_error_v =
    is_fallback_error_group_v<T> || is_fallback_error_list_v<T>;

consteval auto fallback_mutable_group()
{
    return lli_group<
        wiring_rules<>,
        lli_list<fallback_group_tag, fallback_list_tag, LLI_Node<LLI__t>>
    >{};
}

consteval auto fallback_finalized_group()
{
    return finalized_lli_group<
        lli_list<fallback_group_tag, fallback_list_tag, LLI_Node<LLI__t>>
    >{};
}

template<typename GroupTag, typename ListTag, std::size_t NodeCount>
struct list_shape
{
    using group_tag = GroupTag;
    using list_tag = ListTag;
    static constexpr std::size_t node_count = NodeCount;
};

template<typename... SHAPES>
struct list_shape_pack
{
    static constexpr std::size_t size = sizeof...(SHAPES);
};

template<typename List>
struct list_shape_from_list;

template<typename GroupTag, typename ListTag, typename Chain, bool ExplicitEnd>
struct list_shape_from_list<lli_list<GroupTag, ListTag, Chain, ExplicitEnd>>
{
    using type = list_shape<GroupTag, ListTag, node_traits<Chain>::size>;
};

template<typename List>
using list_shape_from_list_t =
    typename list_shape_from_list<std::remove_cvref_t<List>>::type;

template<typename... PACKS>
struct concat_list_shapes;

template<>
struct concat_list_shapes<>
{
    using type = list_shape_pack<>;
};

template<typename... SHAPES>
struct concat_list_shapes<list_shape_pack<SHAPES...>>
{
    using type = list_shape_pack<SHAPES...>;
};

template<typename... LEFT, typename... RIGHT, typename... REST>
struct concat_list_shapes<list_shape_pack<LEFT...>, list_shape_pack<RIGHT...>, REST...>
    : concat_list_shapes<list_shape_pack<LEFT..., RIGHT...>, REST...>
{
};

template<typename... PACKS>
using concat_list_shapes_t = typename concat_list_shapes<PACKS...>::type;

template<typename T>
struct item_list_shapes
{
    using type = list_shape_pack<>;
};

template<typename GroupTag, typename ListTag, typename Chain, bool ExplicitEnd>
struct item_list_shapes<lli_list<GroupTag, ListTag, Chain, ExplicitEnd>>
{
    using type = list_shape_pack<list_shape_from_list_t<lli_list<GroupTag, ListTag, Chain, ExplicitEnd>>>;
};

template<WiringRule... RULES, typename... LISTS>
struct item_list_shapes<lli_group<wiring_rules<RULES...>, LISTS...>>
{
    using type = list_shape_pack<list_shape_from_list_t<LISTS>...>;
};

template<typename T>
using item_list_shapes_t = typename item_list_shapes<std::remove_cvref_t<T>>::type;

template<typename ROOT>
struct collect_list_shapes
{
    using type = list_shape_pack<>;
};

template<WiringRule... RULES, typename... LISTS>
struct collect_list_shapes<lli_group<wiring_rules<RULES...>, LISTS...>>
{
    using type = list_shape_pack<list_shape_from_list_t<LISTS>...>;
};

template<typename... LISTS>
struct collect_list_shapes<finalized_lli_group<LISTS...>>
{
    using type = list_shape_pack<list_shape_from_list_t<LISTS>...>;
};

template<typename ROOT>
using collect_list_shapes_t =
    typename collect_list_shapes<std::remove_cvref_t<ROOT>>::type;

template<typename GroupTag, typename ListTag, typename ShapePack>
struct shape_pack_find
{
    static constexpr bool found = false;
    static constexpr std::size_t index = 0;
    static constexpr std::size_t node_count = 0;
};

template<typename GroupTag, typename ListTag, typename HEAD, typename... TAIL>
struct shape_pack_find<GroupTag, ListTag, list_shape_pack<HEAD, TAIL...>>
{
private:
    static constexpr bool matches =
        !is_anonymous_list_tag_v<ListTag> &&
        !std::is_same_v<GroupTag, fallback_group_tag> &&
        std::is_same_v<GroupTag, typename HEAD::group_tag> &&
        std::is_same_v<ListTag, typename HEAD::list_tag>;
    using rest_find = shape_pack_find<GroupTag, ListTag, list_shape_pack<TAIL...>>;

public:
    static constexpr bool found = matches || rest_find::found;
    static constexpr std::size_t index = matches ? 0 : (1 + rest_find::index);
    static constexpr std::size_t node_count = matches ? HEAD::node_count : rest_find::node_count;
};

template<typename Position, typename ShapePack>
struct shape_position_check_impl
{
    using error_type = invalid_node_position_type_error<Position>;
    static constexpr std::size_t chain_index = 0;
    static constexpr std::size_t node_index = 0;
};

template<typename GroupTag, typename ListTag, std::size_t NodeIndex, typename ShapePack>
struct shape_position_check_impl<node_at<GroupTag, ListTag, NodeIndex>, ShapePack>
{
private:
    using pos_t = node_at<GroupTag, ListTag, NodeIndex>;
    using found_t = shape_pack_find<GroupTag, ListTag, ShapePack>;

public:
    using error_type = std::conditional_t<
        !found_t::found,
        missing_list_position_error<GroupTag, ListTag>,
        std::conditional_t<
            (NodeIndex >= found_t::node_count),
            node_index_out_of_range_error<pos_t, found_t::node_count>,
            void
        >
    >;
    static constexpr std::size_t chain_index = found_t::index;
    static constexpr std::size_t node_index = NodeIndex;
};

template<typename GroupTag, typename ListTag, typename ShapePack>
struct shape_position_check_impl<list_entry<GroupTag, ListTag>, ShapePack>
{
private:
    using found_t = shape_pack_find<GroupTag, ListTag, ShapePack>;

public:
    using error_type = std::conditional_t<
        !found_t::found,
        missing_list_position_error<GroupTag, ListTag>,
        void
    >;
    static constexpr std::size_t chain_index = found_t::index;
    static constexpr std::size_t node_index = 0;
};

template<typename GroupTag, typename ListTag, typename ShapePack>
struct shape_position_check_impl<list_tail<GroupTag, ListTag>, ShapePack>
{
private:
    using found_t = shape_pack_find<GroupTag, ListTag, ShapePack>;

public:
    using error_type = std::conditional_t<
        !found_t::found,
        missing_list_position_error<GroupTag, ListTag>,
        void
    >;
    static constexpr std::size_t chain_index = found_t::index;
    static constexpr std::size_t node_index =
        found_t::found ? (found_t::node_count - 1) : 0;
};

template<typename Position, typename ShapePack>
using shape_position_check =
    shape_position_check_impl<std::remove_cvref_t<Position>, ShapePack>;

template<typename Position, typename ROOT>
using position_error_t = typename shape_position_check<
    std::remove_cvref_t<Position>,
    collect_list_shapes_t<ROOT>
>::error_type;

template<typename ShapePack>
struct first_duplicate_tag_error
{
    using type = void;
};

template<typename HEAD, typename... TAIL>
struct first_duplicate_tag_error<list_shape_pack<HEAD, TAIL...>>
{
    using type = std::conditional_t<
        !is_anonymous_list_tag_v<typename HEAD::list_tag> &&
            shape_pack_find<
                typename HEAD::group_tag,
                typename HEAD::list_tag,
                list_shape_pack<TAIL...>
            >::found,
        duplicate_group_list_tag_error<
            typename HEAD::group_tag,
            typename HEAD::list_tag
        >,
        typename first_duplicate_tag_error<list_shape_pack<TAIL...>>::type
    >;
};

template<typename ShapePack>
using first_duplicate_tag_error_t = typename first_duplicate_tag_error<ShapePack>::type;

template<typename ROOT>
using root_error_t = std::conditional_t<
    is_fallback_error_v<ROOT>,
    void,
    std::conditional_t<
        !(is_mutable_lli_group_v<ROOT> || is_finalized_lli_group_impl_v<ROOT>),
        invalid_lli_root_error<std::remove_cvref_t<ROOT>>,
        void
    >
>;

template<typename Position, typename ROOT>
using root_position_error_t = std::conditional_t<
    is_fallback_error_v<ROOT>,
    void,
    std::conditional_t<
        !std::is_void_v<root_error_t<ROOT>>,
        root_error_t<ROOT>,
        position_error_t<Position, ROOT>
    >
>;

template<
    std::size_t ChainIndex,
    std::size_t NodeIndex,
    WiringRule... RULES,
    typename... CHAINS
>
constexpr bool cllr_target_exists(
    const lli_group<wiring_rules<RULES...>, CHAINS...>& root,
    uint32_t cllr
)
{
    using root_t = lli_group<wiring_rules<RULES...>, CHAINS...>;
    using chain_t =
        typename group_chain_type<ChainIndex, root_t>::type;
    using node_t =
        typename chain_node_type<NodeIndex, chain_t>::type;
    using lli_t = typename node_traits<node_t>::current_type;

    constexpr std::size_t target_offset =
        group_chain_offset<ChainIndex, root_t>() +
        chain_node_offset<NodeIndex, chain_t>();

    if constexpr (
        target_offset <= 0xFFFCU &&
        (target_offset & 0x3U) == 0
    )
    {
        if (cllr == start_cllr<lli_t>(
                static_cast<uint32_t>(target_offset)
            ))
        {
            return true;
        }
    }

    if constexpr (NodeIndex + 1 < node_traits<chain_t>::size)
    {
        return cllr_target_exists<ChainIndex, NodeIndex + 1>(root, cllr);
    }
    else if constexpr (ChainIndex + 1 < sizeof...(CHAINS))
    {
        return cllr_target_exists<ChainIndex + 1, 0>(root, cllr);
    }
    else
    {
        return false;
    }
}

template<WiringRule... RULES, typename... CHAINS>
constexpr bool valid_cllr_target(
    const lli_group<wiring_rules<RULES...>, CHAINS...>& root,
    uint32_t cllr
)
{
    if (cllr == 0)
    {
        return true;
    }

    const uint32_t target_offset = cllr & 0xFFFCU;
    return
        (cllr & 0x3U) == 0 &&
        target_offset < sizeof(root) &&
        cllr_target_exists<0, 0>(root, cllr);
}

template<
    std::size_t ChainIndex,
    std::size_t NodeIndex,
    WiringRule... RULES,
    typename... CHAINS
>
constexpr bool chain_targets_valid(
    const lli_group<wiring_rules<RULES...>, CHAINS...>& root
)
{
    using root_t = lli_group<wiring_rules<RULES...>, CHAINS...>;
    using chain_t =
        typename group_chain_type<ChainIndex, root_t>::type;

    constexpr std::size_t node_offset =
        group_chain_offset<ChainIndex, root_t>() +
        chain_node_offset<NodeIndex, chain_t>();
    const auto& node =
        chain_node_at<NodeIndex>(
            group_chain_at<ChainIndex>(root)
        );

    if constexpr (
        node_offset > 0xFFFCU ||
        (node_offset & 0x3U) != 0
    )
    {
        return false;
    }
    else if (!valid_cllr_target(root, node.current.CLLR))
    {
        return false;
    }
    else if constexpr (NodeIndex + 1 < node_traits<chain_t>::size)
    {
        return chain_targets_valid<ChainIndex, NodeIndex + 1>(root);
    }
    else if constexpr (ChainIndex + 1 < sizeof...(CHAINS))
    {
        return chain_targets_valid<ChainIndex + 1, 0>(root);
    }
    else
    {
        return true;
    }
}

template<typename ROOT>
constexpr bool validate_root_impl(
    const ROOT& root
)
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
        else if constexpr (
            !std::is_standard_layout_v<root_t> ||
            sizeof(root_t) > 0x10000U
        )
        {
            return false;
        }
        else if constexpr (is_finalized_lli_group_impl_v<root_t>)
        {
            return chain_targets_valid<0, 0>(root.root);
        }
        else
        {
            return chain_targets_valid<0, 0>(root);
        }
    }
}

struct lli_node_summary
{
    uint32_t offset = 0;
    uint32_t expected_cllr = 0;
    uint32_t cllr = 0;
    int32_t next_index = -1;
    uint8_t reg_mask = 0;
    bool has_ctr1_reg = false;
    bool has_ctr2_reg = false;
    bool has_cbr1_reg = false;
    uint32_t ctr1_val = 0;
    uint32_t ctr2_val = 0;
    uint32_t cbr1_val = 0;
};

template<std::size_t ChainIndex, typename ROOT>
consteval std::size_t root_nodes_before_chain()
{
    using root_t = mutable_group_type_t<ROOT>;
    if constexpr (ChainIndex == 0)
    {
        return 0;
    }
    else
    {
        using prev_chain_t = typename group_chain_type<ChainIndex - 1, root_t>::type;
        return
            root_nodes_before_chain<ChainIndex - 1, root_t>() +
            node_traits<prev_chain_t>::size;
    }
}

template<typename ROOT>
consteval std::size_t root_total_nodes()
{
    using root_t = mutable_group_type_t<ROOT>;
    constexpr std::size_t chain_count = group_traits<root_t>::chain_count;
    return root_nodes_before_chain<chain_count, root_t>();
}

template<typename Position, typename ROOT>
    requires valid_node_position_v<Position, std::remove_cvref_t<ROOT>>
consteval std::size_t root_flat_node_index()
{
    using root_t = std::remove_cvref_t<ROOT>;
    using pos_t = node_position_traits_impl<
        std::remove_cvref_t<Position>,
        root_t
    >;
    return
        root_nodes_before_chain<pos_t::chain_index, root_t>() +
        pos_t::node_index;
}

template<
    std::size_t ChainIndex,
    std::size_t NodeIndex,
    std::size_t FlatIndex,
    std::size_t TotalNodes,
    WiringRule... RULES,
    typename... CHAINS
>
constexpr void collect_root_node_summaries(
    const lli_group<wiring_rules<RULES...>, CHAINS...>& root,
    std::array<lli_node_summary, TotalNodes>& out
)
{
    using root_t = lli_group<wiring_rules<RULES...>, CHAINS...>;
    using chain_t = typename group_chain_type<ChainIndex, root_t>::type;
    using node_t = typename chain_node_type<NodeIndex, chain_t>::type;
    using lli_t = typename node_traits<node_t>::current_type;

    constexpr std::size_t offset =
        group_chain_offset<ChainIndex, root_t>() +
        chain_node_offset<NodeIndex, chain_t>();

    const auto& cur =
        chain_node_at<NodeIndex>(group_chain_at<ChainIndex>(root)).current;

    lli_node_summary item{};
    item.offset = static_cast<uint32_t>(offset);
    item.expected_cllr =
        (offset <= 0xFFFCU && (offset & 0x3U) == 0)
            ? start_cllr<lli_t>(static_cast<uint32_t>(offset))
            : 0xFFFF'FFFFUL;
    item.cllr = cur.CLLR;
    item.reg_mask = lli_register_mask<lli_t>();
    item.has_ctr1_reg = has_ctr1<lli_t>::value;
    item.has_ctr2_reg = has_ctr2<lli_t>::value;
    item.has_cbr1_reg = has_cbr1<lli_t>::value;
    if constexpr (has_ctr1<lli_t>::value) item.ctr1_val = cur.CTR1;
    if constexpr (has_ctr2<lli_t>::value) item.ctr2_val = cur.CTR2;
    if constexpr (has_cbr1<lli_t>::value) item.cbr1_val = cur.CBR1;

    out[FlatIndex] = item;

    if constexpr (NodeIndex + 1 < node_traits<chain_t>::size)
    {
        collect_root_node_summaries<ChainIndex, NodeIndex + 1, FlatIndex + 1>(root, out);
    }
    else if constexpr (ChainIndex + 1 < sizeof...(CHAINS))
    {
        collect_root_node_summaries<ChainIndex + 1, 0, FlatIndex + 1>(root, out);
    }
}

template<std::size_t TotalNodes>
constexpr int32_t resolve_cllr_node_index(
    const std::array<lli_node_summary, TotalNodes>& nodes,
    uint32_t root_byte_size,
    uint32_t cllr
)
{
    if (cllr == 0)
    {
        return -1;
    }
    const uint32_t target_offset = cllr & 0xFFFCU;
    if ((cllr & 0x3U) != 0 || target_offset >= root_byte_size)
    {
        return -2;
    }
    for (std::size_t i = 0; i < TotalNodes; ++i)
    {
        if (nodes[i].offset == target_offset && nodes[i].expected_cllr == cllr)
        {
            return static_cast<int32_t>(i);
        }
    }
    return -2;
}

template<typename ROOT>
    requires (group_traits<std::remove_cvref_t<ROOT>>::chain_count > 0)
constexpr auto summarize_root_nodes(const ROOT& root)
{
    using root_t = std::remove_cvref_t<ROOT>;
    constexpr std::size_t total = root_total_nodes<root_t>();
    std::array<lli_node_summary, total> summaries{};

    if constexpr (is_finalized_lli_group_impl_v<root_t>)
    {
        collect_root_node_summaries<0, 0, 0>(root.root, summaries);
    }
    else
    {
        collect_root_node_summaries<0, 0, 0>(root, summaries);
    }

    for (std::size_t i = 0; i < total; ++i)
    {
        summaries[i].next_index = resolve_cllr_node_index(
            summaries,
            static_cast<uint32_t>(sizeof(root_t)),
            summaries[i].cllr
        );
    }

    return summaries;
}

template<typename T>
struct is_descriptor_steps : std::false_type
{
};

} // namespace gpdma::detail
