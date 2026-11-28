#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>

#include "gpdma/registers.hpp"
#include "gpdma/detail/layout_traits.hpp"

namespace gpdma
{

// LLIのメンバーがGPDMAのレジスタ順と32ビット幅に並んでいるか検査する。
template<typename T>
consteval bool valid_lli_layout()
{
    return detail::valid_lli_layout_impl<T>();
}

// LLI型に含まれるレジスタに対応する更新フラグを生成する
template<typename T>
constexpr uint32_t lli_flags()
{
    return
        detail::_calcCLLR<T>()
        & 0xFFFF0000UL;
}

// CLLRを持つ標準レイアウト型だけをLLIとして受け付ける
template<typename T>
concept LLIType =
    std::same_as<T, std::remove_cvref_t<T>> &&
    valid_lli_layout<T>();

// DESCのメンバーがGPDMAのレジスタ順（CLLRなし）と32ビット幅に並んでいるか検査する。
template<typename T>
consteval bool valid_desc_layout()
{
    return detail::valid_desc_layout_impl<T>();
}

template<typename T>
concept DESCType =
    std::same_as<T, std::remove_cvref_t<T>> &&
    valid_desc_layout<T>();

// 異なるLLI型をそのまま保持する単方向チェーン
template<LLIType... Ts>
struct LLI_Node;

template<LLIType Head>
struct LLI_Node<Head>
{
    Head current;
};

template<
    LLIType Head,
    LLIType Next,
    LLIType... Tail
>
struct LLI_Node<Head, Next, Tail...>
{
    Head current;
    LLI_Node<Next, Tail...> next;
};

// LLI値からチェーンを組み立てる。CLLRはグループ生成時に設定する
template<LLIType Head>
consteval auto make_lli(Head head)
{
    head.CLLR = 0;

    return LLI_Node<Head>
    {
        head
    };
}

template<
    LLIType Head,
    LLIType Next,
    LLIType... Tail
>
consteval auto make_lli(
    Head head,
    Next next,
    Tail... tail
)
{
    head.CLLR = 0;

    return LLI_Node<
        Head,
        Next,
        Tail...
    >
    {
        head,
        make_lli(next, tail...)
    };
}

// CLLBAR基準のオフセットとLLI型の更新フラグから次のCLLR値を作る
template<typename Entry>
constexpr uint32_t start_cllr(
    uint32_t offset
)
{
    return
        lli_flags<Entry>()
        |
        (offset & 0xFFFCU);
}

// チェーンの現在ノード型と、末尾かどうかを取得する
template<typename NODE>
struct node_traits;

template<LLIType HEAD>
struct node_traits<
    LLI_Node<HEAD>
>
{
    static constexpr bool last = true;
    static constexpr std::size_t size = 1;

    using current_type = HEAD;
};

template<
    LLIType HEAD,
    LLIType NEXT,
    LLIType... TAIL
>
struct node_traits<
    LLI_Node<
        HEAD,
        NEXT,
        TAIL...
    >
>
{
    static constexpr bool last = false;
    static constexpr std::size_t size =
        1 + node_traits<LLI_Node<NEXT, TAIL...>>::size;

    using current_type = HEAD;

    using next_type =
        LLI_Node<
            NEXT,
            TAIL...
        >;
};

template<typename T>
concept LLIChainType =
    requires {
        typename node_traits<T>::current_type;
    };

// チェーン内の指定したノードを取得する。
template<std::size_t Index, typename NODE>
constexpr decltype(auto) chain_node_at(
    NODE& node
)
{
    if constexpr (Index == 0)
    {
        return (node);
    }
    else
    {
        return chain_node_at<Index - 1>(node.next);
    }
}

template<std::size_t Index, typename NODE>
constexpr decltype(auto) chain_node_at(
    const NODE& node
)
{
    if constexpr (Index == 0)
    {
        return (node);
    }
    else
    {
        return chain_node_at<Index - 1>(node.next);
    }
}

// チェーン内の指定ノード位置をチェーン先頭からのオフセットで求める。
template<std::size_t Index, typename NODE>
constexpr std::size_t chain_node_offset()
{
    if constexpr (Index == 0)
    {
        return offsetof(NODE, current);
    }
    else
    {
        using next_t = typename node_traits<NODE>::next_type;

        return
            offsetof(NODE, next) +
            chain_node_offset<Index - 1, next_t>();
    }
}

// チェーン内の指定ノード型を取得する。
template<std::size_t Index, typename NODE>
struct chain_node_type;

template<typename HEAD, typename... TAIL>
struct chain_node_type<0, LLI_Node<HEAD, TAIL...>>
{
    using type = LLI_Node<HEAD, TAIL...>;
};

template<std::size_t Index, typename HEAD, typename NEXT, typename... TAIL>
    requires (Index > 0)
struct chain_node_type<Index, LLI_Node<HEAD, NEXT, TAIL...>>
    : chain_node_type<Index - 1, LLI_Node<NEXT, TAIL...>>
{
};

} // namespace gpdma
