#pragma once

#include <cstddef>
#include <type_traits>

#include "gpdma/chain.hpp"

namespace gpdma
{

// Group/Listタグと物理チェーンを結び付ける。
// タグは型情報だけに使い、ROOTにはチェーンのレジスタ像だけを保持する。
template<
    typename GroupTag,
    typename ListTag,
    typename Chain,
    bool ExplicitEnd = false
>
struct lli_list
{
    using group_tag = GroupTag;
    using list_tag = ListTag;
    using chain_type = Chain;

    static constexpr bool explicit_end = ExplicitEnd;

    Chain chain;
};

// 単一Group用の簡易APIで内部補完するGroupタグ。
struct default_group_tag
{
};

// 完全タグ無しListを名前付き位置APIの対象外として識別する。
template<typename Chain>
struct anonymous_list_tag
{
};

template<typename T>
struct is_anonymous_list_tag : std::false_type
{
};

template<typename Chain>
struct is_anonymous_list_tag<anonymous_list_tag<Chain>> : std::true_type
{
};

template<typename T>
inline constexpr bool is_anonymous_list_tag_v =
    is_anonymous_list_tag<std::remove_cvref_t<T>>::value;

// 任意のタグに再利用時のインスタンス識別子を付加する。
template<typename InstanceTag, typename Tag>
struct instanced_tag
{
    using instance_tag = InstanceTag;
    using base_tag = Tag;
};

// ROOT内の位置をGroup/ListタグとList内ノード番号で表す。
template<typename GroupTag, typename ListTag, std::size_t NodeIndex>
struct node_at
{
    using group_tag = GroupTag;
    using list_tag = ListTag;

    static constexpr std::size_t node_index = NodeIndex;
};

// Listの先頭または末尾を、Node番号に依存せずに表す。
template<typename GroupTag, typename ListTag>
struct list_entry
{
    using group_tag = GroupTag;
    using list_tag = ListTag;
};

template<typename GroupTag, typename ListTag>
struct list_tail
{
    using group_tag = GroupTag;
    using list_tag = ListTag;
};

template<typename T>
struct is_node_position : std::false_type
{
};

template<typename GroupTag, typename ListTag, std::size_t NodeIndex>
struct is_node_position<node_at<GroupTag, ListTag, NodeIndex>> : std::true_type
{
};

template<typename GroupTag, typename ListTag>
struct is_node_position<list_entry<GroupTag, ListTag>> : std::true_type
{
};

template<typename GroupTag, typename ListTag>
struct is_node_position<list_tail<GroupTag, ListTag>> : std::true_type
{
};

template<typename T>
inline constexpr bool is_node_position_v =
    is_node_position<std::remove_cvref_t<T>>::value;

template<typename T>
concept NodePosition = is_node_position_v<T>;

// Group構築時に指定するノード間ジャンプ配線ルール。
template<NodePosition From, NodePosition To>
struct jump
{
    using from_position = std::remove_cvref_t<From>;
    using to_position = std::remove_cvref_t<To>;
};

// Group構築時に指定するノード終端配線ルール。
template<NodePosition Position>
struct end_node
{
    using position = std::remove_cvref_t<Position>;
};

template<typename T>
struct is_wiring_rule : std::false_type
{
};

template<NodePosition From, NodePosition To>
struct is_wiring_rule<jump<From, To>> : std::true_type
{
};

template<NodePosition Position>
struct is_wiring_rule<end_node<Position>> : std::true_type
{
};

template<typename T>
inline constexpr bool is_wiring_rule_v =
    is_wiring_rule<std::remove_cvref_t<T>>::value;

template<typename T>
concept WiringRule = is_wiring_rule_v<T>;

template<WiringRule... RULES>
struct wiring_rules
{
};

template<typename... PACKS>
struct concat_wiring_rules;

template<>
struct concat_wiring_rules<>
{
    using type = wiring_rules<>;
};

template<WiringRule... RULES>
struct concat_wiring_rules<wiring_rules<RULES...>>
{
    using type = wiring_rules<RULES...>;
};

template<WiringRule... LEFT, WiringRule... RIGHT, typename... REST>
struct concat_wiring_rules<wiring_rules<LEFT...>, wiring_rules<RIGHT...>, REST...>
    : concat_wiring_rules<wiring_rules<LEFT..., RIGHT...>, REST...>
{
};

template<typename... PACKS>
using concat_wiring_rules_t = typename concat_wiring_rules<PACKS...>::type;

template<typename T>
struct list_traits;

template<
    typename GroupTag,
    typename ListTag,
    typename Chain,
    bool ExplicitEnd
>
struct list_traits<lli_list<GroupTag, ListTag, Chain, ExplicitEnd>>
{
    using group_tag = GroupTag;
    using list_tag = ListTag;
    using chain_type = Chain;

    static constexpr bool explicit_end = ExplicitEnd;
};

template<typename... LISTS>
struct unique_group_list_tags : std::true_type
{
};

template<typename HEAD, typename... TAIL>
struct unique_group_list_tags<HEAD, TAIL...>
    : std::bool_constant<
        (is_anonymous_list_tag_v<typename list_traits<HEAD>::list_tag> ||
         (!(std::is_same_v<
                typename list_traits<HEAD>::group_tag,
                typename list_traits<TAIL>::group_tag
            > &&
            std::is_same_v<
                typename list_traits<HEAD>::list_tag,
                typename list_traits<TAIL>::list_tag
            >) && ...)) &&
        unique_group_list_tags<TAIL...>::value
    >
{
};

template<typename... LISTS>
inline constexpr bool unique_group_list_tags_v =
    unique_group_list_tags<LISTS...>::value;

// 複数の名前付きListをhead/tailの入れ子で保持する。
template<typename Rules, typename... LISTS>
struct lli_group;

template<typename... LISTS>
struct finalized_lli_group;

template<WiringRule... RULES>
struct lli_group<wiring_rules<RULES...>>
{
    using rules_type = wiring_rules<RULES...>;
};

template<WiringRule... RULES, typename HEAD, typename... TAIL>
struct lli_group<wiring_rules<RULES...>, HEAD, TAIL...>
{
    using rules_type = wiring_rules<RULES...>;

    HEAD head;
    lli_group<wiring_rules<>, TAIL...> tail;
};

template<typename Rules>
constexpr auto make_raw_lli_group()
{
    return lli_group<Rules>{};
}

template<typename Rules, typename HEAD, typename... TAIL>
constexpr auto make_raw_lli_group(const HEAD& head, const TAIL&... tail)
{
    return lli_group<Rules, HEAD, TAIL...>{
        head,
        make_raw_lli_group<wiring_rules<>>(tail...)
    };
}

template<typename... LISTS>
struct finalized_lli_group
{
    using base_type = lli_group<wiring_rules<>, LISTS...>;

    base_type root;

    constexpr finalized_lli_group() = default;

    constexpr explicit finalized_lli_group(const base_type& value)
        : root(value)
    {
    }

    constexpr const base_type& data() const noexcept
    {
        return root;
    }

    constexpr base_type& data() noexcept
    {
        return root;
    }
};

// グループ内のチェーン数と、次のtail型を取得する。
template<typename GROUP>
struct group_traits
{
    static constexpr std::size_t chain_count = 0;
};

template<WiringRule... RULES>
struct group_traits<lli_group<wiring_rules<RULES...>>>
{
    static constexpr std::size_t chain_count = 0;
};

template<WiringRule... RULES, typename HEAD, typename... TAIL>
struct group_traits<lli_group<wiring_rules<RULES...>, HEAD, TAIL...>>
{
    static constexpr std::size_t chain_count =
        1 + group_traits<lli_group<wiring_rules<>, TAIL...>>::chain_count;

    using tail_type = lli_group<wiring_rules<>, TAIL...>;
};

template<typename... LISTS>
struct group_traits<finalized_lli_group<LISTS...>>
    : group_traits<lli_group<wiring_rules<>, LISTS...>>
{
};

// 指定したチェーン番号に対応するチェーン型を取得する。
template<std::size_t Index, typename GROUP>
struct group_chain_type;

template<WiringRule... RULES, typename HEAD, typename... TAIL>
struct group_chain_type<0, lli_group<wiring_rules<RULES...>, HEAD, TAIL...>>
{
    using type = typename list_traits<HEAD>::chain_type;
};

template<std::size_t Index, WiringRule... RULES, typename HEAD, typename... TAIL>
    requires (Index > 0)
struct group_chain_type<Index, lli_group<wiring_rules<RULES...>, HEAD, TAIL...>>
    : group_chain_type<Index - 1, lli_group<wiring_rules<>, TAIL...>>
{
};

template<std::size_t Index, typename... LISTS>
struct group_chain_type<Index, finalized_lli_group<LISTS...>>
    : group_chain_type<Index, lli_group<wiring_rules<>, LISTS...>>
{
};

template<bool Valid, std::size_t ChainIndex, typename GROUP>
struct list_tail_node_index
{
    static constexpr std::size_t value = 0;
};

template<std::size_t ChainIndex, typename GROUP>
struct list_tail_node_index<true, ChainIndex, GROUP>
{
    using chain_type =
        typename group_chain_type<
            ChainIndex,
            GROUP
        >::type;

    static constexpr std::size_t value =
        node_traits<chain_type>::size - 1;
};

// 指定したチェーンの実体をROOTから取得する。
template<std::size_t Index, WiringRule... RULES, typename HEAD, typename... TAIL>
constexpr decltype(auto) group_chain_at(
    lli_group<wiring_rules<RULES...>, HEAD, TAIL...>& group
)
{
    if constexpr (Index == 0)
    {
        return (group.head.chain);
    }
    else
    {
        return group_chain_at<Index - 1>(group.tail);
    }
}

template<std::size_t Index, WiringRule... RULES, typename HEAD, typename... TAIL>
constexpr decltype(auto) group_chain_at(
    const lli_group<wiring_rules<RULES...>, HEAD, TAIL...>& group
)
{
    if constexpr (Index == 0)
    {
        return (group.head.chain);
    }
    else
    {
        return group_chain_at<Index - 1>(group.tail);
    }
}

template<std::size_t Index, typename... LISTS>
constexpr decltype(auto) group_chain_at(
    finalized_lli_group<LISTS...>& group
)
{
    return group_chain_at<Index>(group.root);
}

template<std::size_t Index, typename... LISTS>
constexpr decltype(auto) group_chain_at(
    const finalized_lli_group<LISTS...>& group
)
{
    return group_chain_at<Index>(group.root);
}

// 指定したチェーンの開始位置をROOT先頭からのオフセットで求める。
template<typename GROUP>
struct mutable_group_type
{
    using type = std::remove_cvref_t<GROUP>;
};

template<typename... LISTS>
struct mutable_group_type<finalized_lli_group<LISTS...>>
{
    using type = lli_group<wiring_rules<>, LISTS...>;
};

template<typename GROUP>
using mutable_group_type_t =
    typename mutable_group_type<std::remove_cvref_t<GROUP>>::type;

template<std::size_t Index, typename GROUP>
constexpr std::size_t group_chain_offset()
{
    using group_t = mutable_group_type_t<GROUP>;

    if constexpr (Index == 0)
    {
        using list_t =
            std::remove_cvref_t<decltype(group_t::head)>;

        return
            offsetof(group_t, head) +
            offsetof(list_t, chain);
    }
    else
    {
        using tail_t = typename group_traits<group_t>::tail_type;

        return
            offsetof(group_t, tail) +
            group_chain_offset<Index - 1, tail_t>();
    }
}

} // namespace gpdma
