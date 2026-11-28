#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>

#include "gpdma/chain.hpp"
#include "gpdma/detail/step_nodes.hpp"

namespace gpdma
{

template<typename ExecutorImage>
inline constexpr bool supported_descriptor_executor_image_v =
    std::same_as<ExecutorImage, std::remove_cvref_t<ExecutorImage>> &&
    (valid_desc_layout<ExecutorImage>() || valid_lli_layout<ExecutorImage>());

// selectorのCSAR/CDAR/CLLRとexecutor更新像を連続配置する。
// executor更新像は全DESC_*型およびCLLR込みの全LLI_*型を受け付ける。
template<typename ExecutorImage>
    requires supported_descriptor_executor_image_v<ExecutorImage>
struct descriptor_step
{
    union
    {
        uint32_t next_selector_csar;
        const descriptor_step* next_selector_csar_pointer;
    };
    union
    {
        uint32_t next_selector_cdar;
        uint32_t* next_selector_cdar_pointer;
    };
    uint32_t next_selector_cllr;
    ExecutorImage executor;
};

static_assert(std::is_standard_layout_v<descriptor_step<DESC_12BSD_t>>);
static_assert(sizeof(descriptor_step<DESC_12BSD_t>) == 32);
static_assert(offsetof(descriptor_step<DESC_12BSD_t>, executor) == 12);
static_assert(std::is_standard_layout_v<descriptor_step<LLI_12BSD_t>>);
static_assert(sizeof(descriptor_step<LLI_12BSD_t>) == 36);
static_assert(offsetof(descriptor_step<LLI_12BSD_t>, executor) == 12);
static_assert(std::is_standard_layout_v<descriptor_step<LLI__t>>);
static_assert(sizeof(descriptor_step<LLI__t>) == 16);
static_assert(offsetof(descriptor_step<LLI__t>, executor) == 12);

// Mode B: SelectorのCBR1/CSAR/CDAR/CLLR(16B)と実サイズのexecutor更新像を隙間なく配置する。
template<typename ExecutorImage>
    requires supported_descriptor_executor_image_v<ExecutorImage>
struct variable_descriptor_step
{
    uint32_t next_selector_cbr1;
    union
    {
        uint32_t next_selector_csar;
        const void* next_selector_csar_pointer;
    };
    union
    {
        uint32_t next_selector_cdar;
        uint32_t* next_selector_cdar_pointer;
    };
    uint32_t next_selector_cllr;
    ExecutorImage executor;
};

static_assert(std::is_standard_layout_v<variable_descriptor_step<LLI_12BSD_t>>);
static_assert(sizeof(variable_descriptor_step<LLI_12BSD_t>) == 40);
static_assert(offsetof(variable_descriptor_step<LLI_12BSD_t>, executor) == 16);
static_assert(std::is_standard_layout_v<variable_descriptor_step<DESC_12B_t>>);
static_assert(sizeof(variable_descriptor_step<DESC_12B_t>) == 28);
static_assert(offsetof(variable_descriptor_step<DESC_12B_t>, executor) == 16);
static_assert(std::is_standard_layout_v<variable_descriptor_step<LLI__t>>);
static_assert(sizeof(variable_descriptor_step<LLI__t>) == 20);
static_assert(offsetof(variable_descriptor_step<LLI__t>, executor) == 16);

template<typename... StepImages>
    requires (sizeof...(StepImages) > 0 && (supported_descriptor_executor_image_v<StepImages> && ...))
struct descriptor_step_chain
{
    static constexpr std::size_t step_count = sizeof...(StepImages);
    detail::step_chain_nodes<variable_descriptor_step, StepImages...> nodes{};

    template<std::size_t Index>
        requires (Index < step_count)
    constexpr auto& step() noexcept
    {
        return nodes.template at<Index>();
    }

    template<std::size_t Index>
        requires (Index < step_count)
    constexpr const auto& step() const noexcept
    {
        return nodes.template at<Index>();
    }
};

template<std::size_t Index, typename... StepImages>
    requires (Index < sizeof...(StepImages))
constexpr auto& step_at(descriptor_step_chain<StepImages...>& chain) noexcept
{
    return chain.template step<Index>();
}

template<std::size_t Index, typename... StepImages>
    requires (Index < sizeof...(StepImages))
constexpr const auto& step_at(const descriptor_step_chain<StepImages...>& chain) noexcept
{
    return chain.template step<Index>();
}

// descriptor dispatcherの初期descriptor番号を型で指定する。
template<std::size_t Index>
struct start_at
{
    static constexpr std::size_t index = Index;
};

} // namespace gpdma
