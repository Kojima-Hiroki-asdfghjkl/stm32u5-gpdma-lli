#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

#include "gpdma/step.hpp"
#include "gpdma/group.hpp"
#include "gpdma/validation.hpp"

namespace gpdma
{

// descriptor dispatcherの物理配置とpatch範囲をROOT型から導出する。
// 呼び出し側にはselector/executorのオフセット計算を公開しない。
template<
    typename SelectorPosition,
    typename ExecutorPosition,
    typename ROOT
>
struct descriptor_dispatch_layout;

} // namespace gpdma

namespace gpdma::detail
{

template<typename T>
struct is_descriptor_dispatch_layout : std::false_type
{
};

template<
    typename SelectorPosition,
    typename ExecutorPosition,
    typename ROOT
>
struct is_descriptor_dispatch_layout<
    descriptor_dispatch_layout<SelectorPosition, ExecutorPosition, ROOT>
> : std::true_type
{
};

template<typename T>
concept DispatchLayoutType =
    is_descriptor_dispatch_layout<std::remove_cvref_t<T>>::value;

template<typename T>
struct is_descriptor_step_array : std::false_type
{
};

template<typename ExecutorImage, std::size_t StepCount>
struct is_descriptor_step_array<descriptor_step<ExecutorImage>[StepCount]> : std::true_type
{
};

template<typename ExecutorImage, std::size_t StepCount>
struct is_descriptor_step_array<std::array<descriptor_step<ExecutorImage>, StepCount>> : std::true_type
{
};

template<typename T>
struct is_descriptor_step_chain : std::false_type
{
};

template<typename... StepImages>
struct is_descriptor_step_chain<descriptor_step_chain<StepImages...>> : std::true_type
{
};

template<typename ExecutorImage, std::size_t StepCount>
struct is_descriptor_steps<descriptor_step<ExecutorImage>[StepCount]> : std::true_type
{
};

template<typename ExecutorImage, std::size_t StepCount>
struct is_descriptor_steps<std::array<descriptor_step<ExecutorImage>, StepCount>> : std::true_type
{
};

template<typename... StepImages>
struct is_descriptor_steps<descriptor_step_chain<StepImages...>> : std::true_type
{
};

template<typename T>
inline constexpr bool is_descriptor_step_array_v =
    is_descriptor_step_array<std::remove_cvref_t<T>>::value;

template<typename T>
inline constexpr bool is_descriptor_step_chain_v =
    is_descriptor_step_chain<std::remove_cvref_t<T>>::value;

template<typename T>
inline constexpr bool is_descriptor_steps_v =
    is_descriptor_step_array_v<T> || is_descriptor_step_chain_v<T>;

template<std::size_t Index, typename... StepImages>
constexpr bool step_chain_uses_2d_impl(const descriptor_step_chain<StepImages...>& chain)
{
    const auto& cur = chain.template step<Index>().executor;
    using img_t = std::remove_cvref_t<decltype(cur)>;
    if constexpr (has_ctr3<img_t>::value || has_cbr2<img_t>::value)
    {
        return true;
    }
    else
    {
        if constexpr (has_cbr1<img_t>::value)
        {
            if ((cur.CBR1 & CBR1_2D_MASK) != 0)
            {
                return true;
            }
        }
        if constexpr (Index + 1 < sizeof...(StepImages))
        {
            return step_chain_uses_2d_impl<Index + 1>(chain);
        }
        else
        {
            return false;
        }
    }
}

template<std::size_t Index, typename... StepImages>
constexpr bool validate_step_chain_settings_impl(const descriptor_step_chain<StepImages...>& steps)
{
    const auto& cur = steps.template step<Index>().executor;
    using img_t = std::remove_cvref_t<decltype(cur)>;
    if (!valid_gpdma_register_settings(cur))
    {
        return false;
    }
    if constexpr (!has_ctr1<img_t>::value && has_cbr1<img_t>::value)
    {
        if (((cur.CBR1 & 0xFFFFUL) % sizeof(uint32_t)) != 0)
        {
            return false;
        }
    }
    if constexpr (Index + 1 < sizeof...(StepImages))
    {
        return validate_step_chain_settings_impl<Index + 1>(steps);
    }
    else
    {
        return true;
    }
}

template<typename SelectorLLI>
consteval bool valid_descriptor_selector_lli()
{
    if constexpr (
        !valid_lli_layout<SelectorLLI>() ||
        !has_cbr1<SelectorLLI>::value ||
        !has_csar<SelectorLLI>::value ||
        !has_cdar<SelectorLLI>::value ||
        has_ctr3<SelectorLLI>::value ||
        has_cbr2<SelectorLLI>::value ||
        !requires(SelectorLLI s, const void* cp, void* p) {
            s.CSAR_pointer = cp;
            s.CDAR_pointer = p;
        }
    )
    {
        return false;
    }
    else
    {
        constexpr std::size_t csar_offset = offsetof(SelectorLLI, CSAR);
        return
            offsetof(SelectorLLI, CDAR) == csar_offset + sizeof(uint32_t) &&
            offsetof(SelectorLLI, CLLR) == csar_offset + 2 * sizeof(uint32_t) &&
            sizeof(SelectorLLI) == csar_offset + 3 * sizeof(uint32_t);
    }
}

struct step_header_entry
{
    uint32_t cbr1 = 0;
    uint32_t cllr = 0;
};

template<std::size_t StepCount>
struct step_header_plan
{
    bool valid = false;
    std::array<step_header_entry, StepCount> effective{};
    std::array<step_header_entry, StepCount> next{};
};

template<typename RootExecutorLLI, typename... StepImages>
constexpr step_header_plan<sizeof...(StepImages)> compute_step_header_table(
    uint32_t executor_offset,
    std::size_t header_bytes,
    bool is_ring
)
{
    constexpr std::size_t N = sizeof...(StepImages);
    step_header_plan<N> plan{};
    if constexpr (N == 0)
    {
        return plan;
    }

    const uint32_t root_cllr = start_cllr<RootExecutorLLI>(executor_offset);
    constexpr std::array<bool, N> step_has_cllr = { has_cllr<StepImages>::value... };
    constexpr std::array<uint8_t, N> step_masks = { lli_reg_mask_v<StepImages>... };
    const std::array<uint32_t, N> step_own_cllr = {
        (has_cllr<StepImages>::value ? start_cllr<StepImages>(executor_offset) : 0U)...
    };
    const std::array<uint32_t, N> step_cbr1 = {
        static_cast<uint32_t>(header_bytes + sizeof(StepImages))...
    };

    for (std::size_t i = 0; i < N; ++i)
    {
        const uint32_t prev_cllr = (i == 0) ? root_cllr : plan.effective[i - 1].cllr;
        if (step_has_cllr[i])
        {
            plan.effective[i].cllr = step_own_cllr[i];
        }
        else
        {
            if (!desc_is_prefix_of_mask(step_masks[i], cllr_to_reg_mask(prev_cllr)))
            {
                return plan;
            }
            plan.effective[i].cllr = prev_cllr;
        }
        plan.effective[i].cbr1 = step_cbr1[i];
    }

    if (is_ring && !step_has_cllr[0])
    {
        const uint32_t wrap_cllr = plan.effective[N - 1].cllr;
        if (!desc_is_prefix_of_mask(step_masks[0], cllr_to_reg_mask(wrap_cllr)) ||
            wrap_cllr != plan.effective[0].cllr)
        {
            return plan;
        }
    }

    for (std::size_t i = 0; i < N; ++i)
    {
        if (i + 1 < N)
        {
            plan.next[i] = plan.effective[i + 1];
        }
        else if (is_ring)
        {
            plan.next[i] = plan.effective[0];
        }
        else
        {
            plan.next[i] = { 0U, 0U };
        }
    }

    plan.valid = true;
    return plan;
}

template<typename ExecutorImage, typename ExecutorLLI>
consteval bool executor_image_matches_lli()
{
    if constexpr (
        !supported_descriptor_executor_image_v<ExecutorImage> ||
        !valid_lli_layout<ExecutorLLI>()
    )
    {
        return false;
    }
    else if constexpr (has_cllr<ExecutorImage>::value)
    {
        return sizeof(ExecutorImage) <= sizeof(ExecutorLLI);
    }
    else
    {
        return
            sizeof(ExecutorImage) <= offsetof(ExecutorLLI, CLLR) &&
            desc_is_prefix_of_mask(lli_reg_mask_v<ExecutorImage>, lli_reg_mask_v<ExecutorLLI>);
    }
}

template<typename Position, typename ROOT>
    requires ValidNodePosition<Position, std::remove_cvref_t<ROOT>>
struct root_node_info
{
    using root_type = std::remove_cvref_t<ROOT>;
    using position = node_position_traits<Position, root_type>;
    using chain_type =
        typename group_chain_type<position::chain_index, root_type>::type;
    using node_type =
        typename chain_node_type<position::node_index, chain_type>::type;
    using lli_type = typename node_traits<node_type>::current_type;

    static constexpr std::size_t offset =
        group_chain_offset<position::chain_index, root_type>() +
        chain_node_offset<position::node_index, chain_type>();
};

template<typename SelectorPosition, typename ROOT, bool Valid = ValidNodePosition<SelectorPosition, std::remove_cvref_t<ROOT>>>
inline constexpr bool valid_descriptor_selector_position_v = false;

template<typename SelectorPosition, typename ROOT>
inline constexpr bool valid_descriptor_selector_position_v<SelectorPosition, ROOT, true> =
    valid_descriptor_selector_lli<typename root_node_info<SelectorPosition, ROOT>::lli_type>();

template<typename ExecutorPosition, typename ExecutorImage, typename ROOT, bool Valid = ValidNodePosition<ExecutorPosition, std::remove_cvref_t<ROOT>>>
inline constexpr bool valid_descriptor_executor_match_v = false;

template<typename ExecutorPosition, typename ExecutorImage, typename ROOT>
inline constexpr bool valid_descriptor_executor_match_v<ExecutorPosition, ExecutorImage, ROOT, true> =
    executor_image_matches_lli<
        ExecutorImage,
        typename root_node_info<ExecutorPosition, ROOT>::lli_type
    >();

template<
    typename SelectorPosition,
    typename ExecutorPosition,
    typename ROOT,
    bool Valid = (
        ValidNodePosition<SelectorPosition, std::remove_cvref_t<ROOT>> &&
        ValidNodePosition<ExecutorPosition, std::remove_cvref_t<ROOT>>
    )
>
inline constexpr bool adjacent_descriptor_nodes_v = false;

template<typename SelectorPosition, typename ExecutorPosition, typename ROOT>
inline constexpr bool adjacent_descriptor_nodes_v<SelectorPosition, ExecutorPosition, ROOT, true> =
    (root_node_info<ExecutorPosition, ROOT>::offset ==
     root_node_info<SelectorPosition, ROOT>::offset +
         sizeof(typename root_node_info<SelectorPosition, ROOT>::lli_type));

template<
    typename ExecutorImage,
    bool Supported = supported_descriptor_executor_image_v<ExecutorImage>
>
inline constexpr bool valid_descriptor_step_size_v = false;

template<typename ExecutorImage>
inline constexpr bool valid_descriptor_step_size_v<ExecutorImage, true> =
    (offsetof(descriptor_step<ExecutorImage>, executor) == 3 * sizeof(uint32_t)) &&
    (sizeof(descriptor_step<ExecutorImage>) <= 0xFFFFU) &&
    ((sizeof(descriptor_step<ExecutorImage>) % sizeof(uint32_t)) == 0);

template<
    typename ExecutorImage,
    bool Supported = supported_descriptor_executor_image_v<std::remove_cvref_t<ExecutorImage>>
>
struct safe_descriptor_step
{
    using type = descriptor_step<LLI__t>;
};

template<typename ExecutorImage>
struct safe_descriptor_step<ExecutorImage, true>
{
    using type = descriptor_step<std::remove_cvref_t<ExecutorImage>>;
};

template<typename ExecutorImage>
using safe_descriptor_step_t = typename safe_descriptor_step<ExecutorImage>::type;

constexpr bool valid_selector_ctr1(uint32_t ctr1)
{
    return
        (ctr1 & 0x0000'0003UL) == 0x0000'0002UL &&
        (ctr1 & 0x0000'0008UL) != 0 &&
        (ctr1 & 0x0000'1800UL) == 0 &&
        (ctr1 & 0x0000'2000UL) == 0 &&
        (ctr1 & 0x0003'0000UL) == 0x0002'0000UL &&
        (ctr1 & 0x0008'0000UL) != 0 &&
        (ctr1 & 0x0C00'0000UL) == 0;
}

constexpr bool valid_selector_ctr2(uint32_t ctr2)
{
    return
        (ctr2 & 0x0000'1000UL) == 0 &&
        (ctr2 & 0x0300'0000UL) != 0x0300'0000UL;
}

template<
    typename SelectorPosition,
    typename ExecutorPosition,
    typename ROOT
>
inline constexpr bool valid_descriptor_dispatch_layout_args_v =
    is_finalized_lli_group_v<ROOT> &&
    ValidNodePosition<SelectorPosition, std::remove_cvref_t<ROOT>> &&
    ValidNodePosition<ExecutorPosition, std::remove_cvref_t<ROOT>> &&
    valid_descriptor_selector_position_v<SelectorPosition, std::remove_cvref_t<ROOT>> &&
    adjacent_descriptor_nodes_v<SelectorPosition, ExecutorPosition, std::remove_cvref_t<ROOT>>;

template<
    typename SelectorPosition,
    typename ROOT,
    bool ValidPos = ValidNodePosition<SelectorPosition, std::remove_cvref_t<ROOT>>
>
struct dispatch_selector_error
{
    using type = void;
};

template<typename SelectorPosition, typename ROOT>
struct dispatch_selector_error<SelectorPosition, ROOT, true>
{
    using root_t = std::remove_cvref_t<ROOT>;
    using type = std::conditional_t<
        valid_descriptor_selector_position_v<SelectorPosition, root_t>,
        void,
        invalid_selector_lli_error<typename root_node_info<SelectorPosition, root_t>::lli_type>
    >;
};

template<
    typename SelectorPosition,
    typename ExecutorPosition,
    typename ROOT,
    bool ValidBoth = (
        ValidNodePosition<SelectorPosition, std::remove_cvref_t<ROOT>> &&
        ValidNodePosition<ExecutorPosition, std::remove_cvref_t<ROOT>>
    )
>
struct dispatch_adjacency_error
{
    using type = void;
};

template<typename SelectorPosition, typename ExecutorPosition, typename ROOT>
struct dispatch_adjacency_error<SelectorPosition, ExecutorPosition, ROOT, true>
{
    using root_t = std::remove_cvref_t<ROOT>;
    using type = std::conditional_t<
        adjacent_descriptor_nodes_v<SelectorPosition, ExecutorPosition, root_t>,
        void,
        non_adjacent_descriptor_nodes_error<SelectorPosition, ExecutorPosition>
    >;
};

template<typename SelectorPosition, typename ExecutorPosition, typename ROOT>
struct dispatch_layout_3arg_error
{
private:
    using root_t = std::remove_cvref_t<ROOT>;
    using sel_pos_err = std::conditional_t<
        !is_node_position_v<SelectorPosition>,
        invalid_node_position_type_error<SelectorPosition>,
        void
    >;
    using exe_pos_err = std::conditional_t<
        !is_node_position_v<ExecutorPosition>,
        invalid_node_position_type_error<ExecutorPosition>,
        void
    >;
    using fin_err = std::conditional_t<
        supported_descriptor_executor_image_v<root_t>,
        missing_dispatch_root_arg_error<root_t>,
        std::conditional_t<
            !is_finalized_lli_group_v<root_t>,
            unfinalized_dispatch_root_error<>,
            void
        >
    >;

public:
    using type = std::conditional_t<
        is_fallback_error_v<root_t>,
        void,
        std::conditional_t<
            !std::is_void_v<sel_pos_err>,
            sel_pos_err,
            std::conditional_t<
                !std::is_void_v<exe_pos_err>,
                exe_pos_err,
                std::conditional_t<
                    !std::is_void_v<fin_err>,
                    fin_err,
                    std::conditional_t<
                        !std::is_void_v<position_error_t<SelectorPosition, root_t>>,
                        position_error_t<SelectorPosition, root_t>,
                        std::conditional_t<
                            !std::is_void_v<position_error_t<ExecutorPosition, root_t>>,
                            position_error_t<ExecutorPosition, root_t>,
                            std::conditional_t<
                                !std::is_void_v<typename dispatch_selector_error<SelectorPosition, root_t>::type>,
                                typename dispatch_selector_error<SelectorPosition, root_t>::type,
                                typename dispatch_adjacency_error<SelectorPosition, ExecutorPosition, root_t>::type
                            >
                        >
                    >
                >
            >
        >
    >;
};

template<typename SelectorPosition, typename ExecutorPosition, typename ROOT>
using dispatch_layout_3arg_error_t =
    typename dispatch_layout_3arg_error<SelectorPosition, ExecutorPosition, ROOT>::type;

template<
    typename ExecutorPosition,
    typename ExecutorImage,
    typename ROOT,
    bool ValidExePos = ValidNodePosition<ExecutorPosition, std::remove_cvref_t<ROOT>>
>
struct dispatch_executor_match_error
{
    using type = void;
};

template<typename ExecutorPosition, typename ExecutorImage, typename ROOT>
struct dispatch_executor_match_error<ExecutorPosition, ExecutorImage, ROOT, true>
{
    using root_t = std::remove_cvref_t<ROOT>;
    using type = std::conditional_t<
        valid_descriptor_executor_match_v<ExecutorPosition, ExecutorImage, root_t>,
        void,
        mismatched_executor_image_error<
            ExecutorImage,
            typename root_node_info<ExecutorPosition, root_t>::lli_type
        >
    >;
};

template<typename ExecutorPosition, typename ExecutorImage, typename ROOT>
struct dispatch_executor_error
{
private:
    using root_t = std::remove_cvref_t<ROOT>;
    using type_err = std::conditional_t<
        !supported_descriptor_executor_image_v<ExecutorImage>,
        invalid_executor_image_type_error<ExecutorImage>,
        void
    >;
    using match_err = typename dispatch_executor_match_error<
        ExecutorPosition,
        ExecutorImage,
        root_t
    >::type;
    using size_err = std::conditional_t<
        !valid_descriptor_step_size_v<ExecutorImage>,
        oversized_descriptor_step_error<ExecutorImage>,
        void
    >;

public:
    using type = std::conditional_t<
        is_fallback_error_v<root_t>,
        void,
        std::conditional_t<
            !std::is_void_v<type_err>,
            type_err,
            std::conditional_t<
                !std::is_void_v<match_err>,
                match_err,
                size_err
            >
        >
    >;
};

template<typename ExecutorPosition, typename ExecutorImage, typename ROOT>
using dispatch_executor_error_t =
    typename dispatch_executor_error<ExecutorPosition, ExecutorImage, ROOT>::type;

template<
    typename SelectorPosition,
    typename ExecutorPosition,
    typename ExecutorImage,
    typename ROOT
>
using dispatch_layout_4arg_error_t = std::conditional_t<
    !std::is_void_v<dispatch_layout_3arg_error_t<SelectorPosition, ExecutorPosition, ROOT>>,
    dispatch_layout_3arg_error_t<SelectorPosition, ExecutorPosition, ROOT>,
    dispatch_executor_error_t<ExecutorPosition, ExecutorImage, ROOT>
>;

struct fallback_dispatch_layout
{
    using selector_lli_type = LLI_12BSD_t;
    using executor_lli_type = LLI_12BSD_t;
    static constexpr uint32_t selector_to_executor_cllr = 0;

    template<typename ExecutorImage, std::size_t StepCount, std::size_t StartIndex = 0>
    static constexpr void initialize_selector(
        auto&,
        auto&,
        const descriptor_step<ExecutorImage> (&)[StepCount],
        start_at<StartIndex> = {}
    )
    {
    }

    template<typename ExecutorImage>
    static constexpr descriptor_step<ExecutorImage> make_step(
        const descriptor_step<ExecutorImage>*,
        auto&,
        const ExecutorImage& executor
    )
    {
        return { .executor = executor };
    }

    template<typename ExecutorImage, std::size_t StepCount, std::size_t StartIndex = 0>
    static constexpr void connect_selector(
        auto&,
        const descriptor_step<ExecutorImage> (&)[StepCount],
        start_at<StartIndex> = {}
    )
    {
    }

    template<typename ExecutorImage, std::size_t StepCount>
    static constexpr bool connect_selector(
        auto&,
        const descriptor_step<ExecutorImage> (&)[StepCount],
        std::size_t
    )
    {
        return true;
    }

    static constexpr bool validate(const auto&, const auto&, const auto&) { return true; }
    static constexpr bool validate(const auto&, const auto&) { return true; }
    static constexpr bool validate_selector_preserved(const auto&, const auto&) { return true; }
    template<typename>
    static constexpr bool validate_selector_preserved_from_entry(const auto&, const auto&) { return true; }
    static constexpr bool all_steps_reachable(const auto&, const auto&) { return true; }
    template<typename>
    static constexpr bool all_dispatch_reachable(const auto&, const auto&) { return true; }
    template<typename>
    static constexpr bool is_acyclic(const auto&, const auto&) { return true; }
    template<typename>
    static constexpr bool validate_no_empty_loops(const auto&, const auto&) { return true; }
};

} // namespace gpdma::detail
