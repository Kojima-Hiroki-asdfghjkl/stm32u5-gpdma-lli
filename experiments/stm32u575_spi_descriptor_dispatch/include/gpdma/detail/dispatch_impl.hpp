#pragma once

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>

#include "gpdma/detail/dispatch_meta.hpp"

namespace gpdma::detail
{

template<
    typename SelectorPosition,
    typename ExecutorPosition,
    typename ROOT
>
struct dispatch_core
{
    using root_type = std::remove_cvref_t<ROOT>;

private:
    using layout_err_t = dispatch_layout_3arg_error_t<
        SelectorPosition,
        ExecutorPosition,
        root_type
    >;
    static_assert(
        sizeof(trigger_diagnostic<layout_err_t, dependent_true_v<SelectorPosition, ExecutorPosition, ROOT>>) > 0
    );
    static constexpr bool layout_valid =
        std::is_void_v<layout_err_t> &&
        !is_fallback_error_v<root_type>;

    template<bool Valid, typename Dummy = void>
    struct layout_impl
    {
        using selector_lli_type = LLI_12BSD_t;
        using executor_lli_type = LLI_12BSD_t;
        static constexpr std::size_t selector_chain_index = 0;
        static constexpr std::size_t selector_node_index = 0;
        static constexpr std::size_t selector_offset = 0;
        static constexpr std::size_t executor_offset = 0;
        static constexpr std::size_t patch_begin = 0;
        static constexpr uint32_t selector_to_executor_cllr = 0;
    };

    template<typename Dummy>
    struct layout_impl<true, Dummy>
    {
        using selector_info = root_node_info<SelectorPosition, root_type>;
        using executor_info = root_node_info<ExecutorPosition, root_type>;
        using selector_position = typename selector_info::position;
        using selector_lli_type = typename selector_info::lli_type;
        using executor_lli_type = typename executor_info::lli_type;

        static constexpr std::size_t selector_chain_index = selector_position::chain_index;
        static constexpr std::size_t selector_node_index = selector_position::node_index;
        static constexpr std::size_t selector_offset = selector_info::offset;
        static constexpr std::size_t executor_offset = executor_info::offset;
        static constexpr std::size_t patch_begin =
            selector_offset + offsetof(selector_lli_type, CSAR);
        static_assert(
            (executor_offset & 0x3U) == 0,
            "LLI start target must be 4-byte aligned"
        );
        static_assert(
            executor_offset <= 0xFFFCU,
            "LLI start target exceeds the 16-bit CLLR.LA offset range"
        );
        static constexpr uint32_t selector_to_executor_cllr =
            start_cllr<executor_lli_type>(static_cast<uint32_t>(executor_offset));
    };

    using impl_t = layout_impl<layout_valid>;

public:
    using selector_lli_type = typename impl_t::selector_lli_type;
    using executor_lli_type = typename impl_t::executor_lli_type;

private:
    template<typename ExecutorImage>
    using exec_err_t = std::conditional_t<
        !layout_valid,
        void,
        dispatch_executor_error_t<ExecutorPosition, ExecutorImage, root_type>
    >;

    template<typename ExecutorImage, bool Ok = std::is_void_v<exec_err_t<ExecutorImage>>>
    struct checked_step_for
    {
        static_assert(
            sizeof(trigger_diagnostic<exec_err_t<ExecutorImage>, dependent_true_v<ExecutorImage>>) > 0
        );
        using type = safe_descriptor_step_t<ExecutorImage>;
    };

    template<typename ExecutorImage>
    struct checked_step_for<ExecutorImage, true>
    {
        using type = safe_descriptor_step_t<ExecutorImage>;
    };

public:
    template<typename ExecutorImage>
    using step_for = typename checked_step_for<ExecutorImage>::type;

private:
    static constexpr std::size_t selector_offset = impl_t::selector_offset;
    static constexpr std::size_t executor_offset = impl_t::executor_offset;
    static constexpr std::size_t patch_begin = impl_t::patch_begin;

    template<typename ExecutorImage>
    static constexpr std::size_t patch_end_for =
        executor_offset + sizeof(ExecutorImage);

public:
    static constexpr uint32_t selector_to_executor_cllr =
        impl_t::selector_to_executor_cllr;

    template<typename ExecutorImage>
    static constexpr uint32_t selector_cllr_for =
        has_cllr<ExecutorImage>::value
            ? start_cllr<ExecutorImage>(static_cast<uint32_t>(executor_offset))
            : selector_to_executor_cllr;

    template<typename ExecutorImage>
    static constexpr safe_descriptor_step_t<ExecutorImage> make_step(
        std::type_identity_t<const safe_descriptor_step_t<ExecutorImage>*> next,
        root_type& root,
        const ExecutorImage& executor
    )
    {
        if constexpr (!layout_valid)
        {
            return {};
        }
        else
        {
            using err_t = exec_err_t<ExecutorImage>;
            (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<ExecutorImage>>);
            if constexpr (!std::is_void_v<err_t>)
            {
                return {};
            }
            else
            {
                static_assert(
                    patch_end_for<ExecutorImage> - patch_begin <=
                        sizeof(descriptor_step<executor_lli_type>),
                    "descriptor patch range must fit within Selector+Executor"
                );

                auto& selector = chain_node_at<impl_t::selector_node_index>(
                    group_chain_at<impl_t::selector_chain_index>(root)
                ).current;

                return {
                    .next_selector_csar_pointer = next,
                    .next_selector_cdar_pointer = &selector.CSAR,
                    .next_selector_cllr = (next == nullptr) ? 0U : selector_cllr_for<ExecutorImage>,
                    .executor = executor
                };
            }
        }
    }

    template<typename ExecutorImage, std::size_t StepCount, std::convertible_to<ExecutorImage>... Args>
        requires (sizeof...(Args) == StepCount && StepCount > 0)
    static constexpr std::array<safe_descriptor_step_t<ExecutorImage>, StepCount> make_step_ring(
        const std::array<safe_descriptor_step_t<ExecutorImage>, StepCount>& self,
        root_type& execution_root,
        const Args&... executors
    )
    {
        std::array<safe_descriptor_step_t<ExecutorImage>, StepCount> result{};
        const std::array<ExecutorImage, StepCount> imgs{ static_cast<ExecutorImage>(executors)... };
        for (std::size_t i = 0; i < StepCount; ++i)
        {
            const std::size_t next_idx = (i + 1 < StepCount) ? (i + 1) : 0;
            result[i] = make_step<ExecutorImage>(&self[next_idx], execution_root, imgs[i]);
        }
        return result;
    }

    template<typename ExecutorImage, std::size_t StepCount, std::convertible_to<ExecutorImage>... Args>
        requires (sizeof...(Args) == StepCount && StepCount > 0)
    static constexpr std::array<safe_descriptor_step_t<ExecutorImage>, StepCount> make_steps(
        const std::array<safe_descriptor_step_t<ExecutorImage>, StepCount>& self,
        root_type& execution_root,
        const Args&... executors
    )
    {
        std::array<safe_descriptor_step_t<ExecutorImage>, StepCount> result{};
        const std::array<ExecutorImage, StepCount> imgs{ static_cast<ExecutorImage>(executors)... };
        for (std::size_t i = 0; i < StepCount; ++i)
        {
            const auto* next_ptr = (i + 1 < StepCount) ? &self[i + 1] : nullptr;
            result[i] = make_step<ExecutorImage>(next_ptr, execution_root, imgs[i]);
        }
        return result;
    }

    template<typename ExecutorImage, std::size_t StepCount, std::size_t StartIndex = 0>
    static constexpr void initialize_selector(
        root_type& image,
        root_type& execution_root,
        const descriptor_step<ExecutorImage> (&steps)[StepCount],
        start_at<StartIndex> = {}
    )
    {
        if constexpr (layout_valid)
        {
            using start_err_t = std::conditional_t<
                (StartIndex >= StepCount),
                start_index_out_of_range_error<StartIndex, StepCount>,
                void
            >;
            using err_t = std::conditional_t<
                !std::is_void_v<start_err_t>,
                start_err_t,
                exec_err_t<ExecutorImage>
            >;
            (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<ExecutorImage>>);
            if constexpr (std::is_void_v<err_t>)
            {
                auto& selector = chain_node_at<impl_t::selector_node_index>(
                    group_chain_at<impl_t::selector_chain_index>(image)
                ).current;

                auto& execution_selector =
                    chain_node_at<impl_t::selector_node_index>(
                        group_chain_at<impl_t::selector_chain_index>(execution_root)
                    ).current;

                selector.CBR1 = sizeof(descriptor_step<ExecutorImage>);
                selector.CSAR_pointer = &steps[StartIndex];
                selector.CDAR_pointer = &execution_selector.CSAR;
                selector.CLLR = selector_cllr_for<ExecutorImage>;
            }
        }
    }

    template<typename ExecutorImage, std::size_t StepCount, std::size_t StartIndex = 0>
    static constexpr void initialize_selector(
        root_type& image,
        root_type& execution_root,
        const std::array<descriptor_step<ExecutorImage>, StepCount>& steps,
        start_at<StartIndex> start = {}
    )
    {
        if constexpr (layout_valid)
        {
            using start_err_t = std::conditional_t<
                (StartIndex >= StepCount),
                start_index_out_of_range_error<StartIndex, StepCount>,
                void
            >;
            using err_t = std::conditional_t<
                !std::is_void_v<start_err_t>,
                start_err_t,
                exec_err_t<ExecutorImage>
            >;
            (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<ExecutorImage>>);
            if constexpr (std::is_void_v<err_t>)
            {
                auto& selector = chain_node_at<impl_t::selector_node_index>(
                    group_chain_at<impl_t::selector_chain_index>(image)
                ).current;

                auto& execution_selector =
                    chain_node_at<impl_t::selector_node_index>(
                        group_chain_at<impl_t::selector_chain_index>(execution_root)
                    ).current;

                selector.CBR1 = sizeof(descriptor_step<ExecutorImage>);
                selector.CSAR_pointer = &steps[StartIndex];
                selector.CDAR_pointer = &execution_selector.CSAR;
                selector.CLLR = selector_cllr_for<ExecutorImage>;
            }
            (void)start;
        }
    }

    template<typename ExecutorImage, std::size_t StepCount, std::size_t StartIndex = 0>
    static constexpr void connect_selector(
        root_type& root,
        const descriptor_step<ExecutorImage> (&steps)[StepCount],
        start_at<StartIndex> = {}
    )
    {
        initialize_selector(root, root, steps, start_at<StartIndex>{});
    }

    template<typename ExecutorImage, std::size_t StepCount, std::size_t StartIndex = 0>
    static constexpr void connect_selector(
        root_type& root,
        const std::array<descriptor_step<ExecutorImage>, StepCount>& steps,
        start_at<StartIndex> = {}
    )
    {
        initialize_selector(root, root, steps, start_at<StartIndex>{});
    }

    template<typename ExecutorImage, std::size_t StepCount>
    static constexpr bool connect_selector(
        root_type& root,
        const descriptor_step<ExecutorImage> (&steps)[StepCount],
        std::size_t start_index
    )
    {
        if (start_index >= StepCount)
        {
            return false;
        }
        if constexpr (layout_valid)
        {
            using err_t = exec_err_t<ExecutorImage>;
            (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<ExecutorImage>>);
            if constexpr (std::is_void_v<err_t>)
            {
                auto& selector = chain_node_at<impl_t::selector_node_index>(
                    group_chain_at<impl_t::selector_chain_index>(root)
                ).current;
                selector.CBR1 = sizeof(descriptor_step<ExecutorImage>);
                selector.CSAR_pointer = &steps[start_index];
                selector.CDAR_pointer = &selector.CSAR;
                selector.CLLR = selector_cllr_for<ExecutorImage>;
            }
        }
        return true;
    }

    template<typename ExecutorImage, std::size_t StepCount>
    static constexpr bool connect_selector(
        root_type& root,
        const std::array<descriptor_step<ExecutorImage>, StepCount>& steps,
        std::size_t start_index
    )
    {
        if (start_index >= StepCount)
        {
            return false;
        }
        if constexpr (layout_valid)
        {
            using err_t = exec_err_t<ExecutorImage>;
            (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<ExecutorImage>>);
            if constexpr (std::is_void_v<err_t>)
            {
                auto& selector = chain_node_at<impl_t::selector_node_index>(
                    group_chain_at<impl_t::selector_chain_index>(root)
                ).current;
                selector.CBR1 = sizeof(descriptor_step<ExecutorImage>);
                selector.CSAR_pointer = &steps[start_index];
                selector.CDAR_pointer = &selector.CSAR;
                selector.CLLR = selector_cllr_for<ExecutorImage>;
            }
        }
        return true;
    }

    template<typename ExecutorImage, std::size_t StepCount>
    static constexpr bool validate(
        const root_type& image,
        const root_type& execution_root,
        const descriptor_step<ExecutorImage> (&steps)[StepCount]
    )
    {
        if constexpr (!layout_valid)
        {
            return true;
        }
        else
        {
            using err_t = exec_err_t<ExecutorImage>;
            (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<ExecutorImage>>);
            if constexpr (!std::is_void_v<err_t>)
            {
                return true;
            }
            else
            {
                if (!validate_root(image))
                {
                    return false;
                }

                const auto& selector = chain_node_at<impl_t::selector_node_index>(
                    group_chain_at<impl_t::selector_chain_index>(image)
                ).current;

                const auto& execution_selector =
                    chain_node_at<impl_t::selector_node_index>(
                        group_chain_at<impl_t::selector_chain_index>(execution_root)
                    ).current;

        if (selector.CBR1 != sizeof(descriptor_step<ExecutorImage>))
        {
            return false;
        }

        if (selector.CLLR != selector_cllr_for<ExecutorImage>)
        {
            return false;
        }

        if constexpr (has_ctr1<selector_lli_type>::value)
        {
            if (!valid_selector_ctr1(selector.CTR1))
            {
                return false;
            }
        }

        if constexpr (has_ctr2<selector_lli_type>::value)
        {
            if (!valid_selector_ctr2(selector.CTR2))
            {
                return false;
            }
        }

        constexpr std::size_t total_nodes = root_total_nodes<root_type>();
        constexpr std::size_t selector_flat_index =
            root_flat_node_index<SelectorPosition, root_type>();
        constexpr std::size_t executor_flat_index =
            root_flat_node_index<ExecutorPosition, root_type>();
        const auto nodes = summarize_root_nodes(image);

        for (std::size_t i = 0; i < StepCount; ++i)
        {
            const auto& step = steps[i];

            const uint32_t expected_next_cllr =
                (step.next_selector_csar_pointer == nullptr)
                    ? 0U
                    : selector_cllr_for<ExecutorImage>;

            if (step.next_selector_cllr != expected_next_cllr)
            {
                return false;
            }

            if constexpr (has_cllr<ExecutorImage>::value)
            {
                if (!valid_cllr_target(image.root, step.executor.CLLR))
                {
                    return false;
                }
            }

            if (step.next_selector_cdar_pointer != &execution_selector.CSAR)
            {
                return false;
            }

            // Selector完了時点でチャネルのCDARはEXECUTION_ROOT内のexecutor直後を指し、
            // UB1==0の場合はBNDTもsizeof(step)に復元されるため、実効BNDT>0でCSAR/CDARを更新しない
            // ExecutorはSRAM上のEXECUTION_ROOTを破壊する。
            // プレフィックス短縮(DESC_12B等)ではselector.CLLRのUSA|UDAによりSRAM上のCSAR/CDARが再ロードされる。
            const uint32_t effective_bndt = [&]() -> uint32_t {
                if constexpr (has_cbr1<ExecutorImage>::value)
                {
                    return step.executor.CBR1 & 0xFFFFUL;
                }
                else
                {
                    return static_cast<uint32_t>(sizeof(descriptor_step<ExecutorImage>));
                }
            }();
            if (effective_bndt > 0)
            {
                constexpr uint32_t required_addr_flags = GPDMA_Flag::USA | GPDMA_Flag::UDA;
                if ((selector_cllr_for<ExecutorImage> & required_addr_flags) != required_addr_flags)
                {
                    return false;
                }
            }

            if (step.next_selector_csar_pointer != nullptr)
            {
                bool found_next = false;
                for (std::size_t j = 0; j < StepCount; ++j)
                {
                    if (step.next_selector_csar_pointer == &steps[j])
                    {
                        found_next = true;
                        break;
                    }
                }
                if (!found_next)
                {
                    return false;
                }
            }
            else
            {
                // next == nullptr の終端ステップから同じ Selector へ戻る経路があると
                // 次周回で CSAR = 0x00000000 を読んで暴走するため拒否する。
                int32_t cur = -1;
                if constexpr (has_cllr<ExecutorImage>::value)
                {
                    cur = resolve_cllr_node_index(
                        nodes,
                        static_cast<uint32_t>(sizeof(root_type)),
                        step.executor.CLLR
                    );
                }
                else
                {
                    cur = nodes[executor_flat_index].next_index;
                }

                std::array<bool, total_nodes> visited{};
                while (cur >= 0)
                {
                    const auto idx = static_cast<std::size_t>(cur);
                    if (idx == selector_flat_index)
                    {
                        return false;
                    }
                    if (visited[idx])
                    {
                        break;
                    }
                    visited[idx] = true;

                    if constexpr (has_cllr<ExecutorImage>::value)
                    {
                        if (idx == executor_flat_index)
                        {
                            cur = resolve_cllr_node_index(
                                nodes,
                                static_cast<uint32_t>(sizeof(root_type)),
                                step.executor.CLLR
                            );
                            continue;
                        }
                    }
                    cur = nodes[idx].next_index;
                }
            }
        }

        if (selector.CDAR_pointer != static_cast<const void*>(&execution_selector.CSAR))
        {
            return false;
        }

        bool found_start = false;
        for (std::size_t i = 0; i < StepCount; ++i)
        {
            if (selector.CSAR_pointer == static_cast<const void*>(&steps[i]))
            {
                found_start = true;
                break;
            }
        }

        return found_start;
            }
        }
    }

    template<typename ExecutorImage, std::size_t StepCount>
    static constexpr bool validate(
        const root_type& root,
        const descriptor_step<ExecutorImage> (&steps)[StepCount]
    )
    {
        return validate(root, root, steps);
    }

    template<typename ExecutorImage, std::size_t StepCount>
    static constexpr bool validate_selector_preserved(
        const root_type& image,
        const descriptor_step<ExecutorImage> (&steps)[StepCount]
    )
    {
        if constexpr (!layout_valid)
        {
            return true;
        }
        else
        {
            using err_t = exec_err_t<ExecutorImage>;
            (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<ExecutorImage>>);
            if constexpr (!std::is_void_v<err_t>)
            {
                return true;
            }
            else
            {
                if (!validate_root(image))
                {
                    return false;
                }

                const auto& selector = chain_node_at<impl_t::selector_node_index>(
                    group_chain_at<impl_t::selector_chain_index>(image)
                ).current;

        if constexpr (has_ctr1<selector_lli_type>::value)
        {
            if (!valid_selector_ctr1(selector.CTR1))
            {
                return false;
            }
        }
        if constexpr (has_ctr2<selector_lli_type>::value)
        {
            if (!valid_selector_ctr2(selector.CTR2))
            {
                return false;
            }
        }

        if constexpr (has_ctr1<selector_lli_type>::value && has_ctr2<selector_lli_type>::value)
        {
            return true;
        }
        else
        {
            constexpr std::size_t total_nodes = root_total_nodes<root_type>();
            constexpr std::size_t selector_flat_index =
                root_flat_node_index<SelectorPosition, root_type>();
            constexpr std::size_t executor_flat_index =
                root_flat_node_index<ExecutorPosition, root_type>();
            const auto nodes = summarize_root_nodes(image);

            for (std::size_t i = 0; i < StepCount; ++i)
            {
                bool ctr1_ok = true;
                bool ctr2_ok = true;

                if constexpr (has_ctr1<ExecutorImage>::value)
                {
                    ctr1_ok = valid_selector_ctr1(steps[i].executor.CTR1);
                }
                if constexpr (has_ctr2<ExecutorImage>::value)
                {
                    ctr2_ok = valid_selector_ctr2(steps[i].executor.CTR2);
                }

                int32_t cur = -1;
                if constexpr (has_cllr<ExecutorImage>::value)
                {
                    cur = resolve_cllr_node_index(
                        nodes,
                        static_cast<uint32_t>(sizeof(root_type)),
                        steps[i].executor.CLLR
                    );
                    if (cur == -2)
                    {
                        return false;
                    }
                }
                else
                {
                    cur = nodes[executor_flat_index].next_index;
                }

                std::array<bool, total_nodes> visited{};
                while (cur >= 0)
                {
                    const auto idx = static_cast<std::size_t>(cur);
                    if (idx == selector_flat_index)
                    {
                        if constexpr (!has_ctr1<selector_lli_type>::value)
                        {
                            if (!ctr1_ok) return false;
                        }
                        if constexpr (!has_ctr2<selector_lli_type>::value)
                        {
                            if (!ctr2_ok) return false;
                        }
                        break;
                    }
                    if (visited[idx])
                    {
                        break;
                    }
                    visited[idx] = true;

                    if (idx == executor_flat_index)
                    {
                        if constexpr (has_ctr1<ExecutorImage>::value)
                        {
                            ctr1_ok = valid_selector_ctr1(steps[i].executor.CTR1);
                        }
                        if constexpr (has_ctr2<ExecutorImage>::value)
                        {
                            ctr2_ok = valid_selector_ctr2(steps[i].executor.CTR2);
                        }
                        if constexpr (has_cllr<ExecutorImage>::value)
                        {
                            cur = resolve_cllr_node_index(
                                nodes,
                                static_cast<uint32_t>(sizeof(root_type)),
                                steps[i].executor.CLLR
                            );
                            continue;
                        }
                    }
                    else
                    {
                        if (nodes[idx].has_ctr1_reg)
                        {
                            ctr1_ok = valid_selector_ctr1(nodes[idx].ctr1_val);
                        }
                        if (nodes[idx].has_ctr2_reg)
                        {
                            ctr2_ok = valid_selector_ctr2(nodes[idx].ctr2_val);
                        }
                    }

                    cur = nodes[idx].next_index;
                }
            }

            return true;
        }
            }
        }
    }

    template<typename EntryPosition, typename ExecutorImage, std::size_t StepCount>
    static constexpr bool validate_selector_preserved_from_entry(
        const root_type& image,
        const descriptor_step<ExecutorImage> (&steps)[StepCount]
    )
    {
        if constexpr (!layout_valid)
        {
            return true;
        }
        else
        {
            using pos_err_t = position_error_t<EntryPosition, root_type>;
            using err_t = std::conditional_t<
                !std::is_void_v<pos_err_t>,
                pos_err_t,
                exec_err_t<ExecutorImage>
            >;
            (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<ExecutorImage>>);
            if constexpr (!std::is_void_v<err_t>)
            {
                return true;
            }
            else
            {
                if (!validate_selector_preserved(image, steps))
                {
                    return false;
                }

                constexpr std::size_t total_nodes = root_total_nodes<root_type>();
                constexpr std::size_t entry_flat_index =
                    root_flat_node_index<EntryPosition, root_type>();
                constexpr std::size_t selector_flat_index =
                    root_flat_node_index<SelectorPosition, root_type>();
                const auto nodes = summarize_root_nodes(image);

                bool ctr1_ok = false;
                bool ctr2_ok = false;
                std::array<bool, total_nodes> visited{};
                int32_t cur = static_cast<int32_t>(entry_flat_index);

                while (cur >= 0)
                {
                    const auto idx = static_cast<std::size_t>(cur);
                    if (idx == selector_flat_index)
                    {
                        if constexpr (!has_ctr1<selector_lli_type>::value)
                        {
                            if (!ctr1_ok) return false;
                        }
                        if constexpr (!has_ctr2<selector_lli_type>::value)
                        {
                            if (!ctr2_ok) return false;
                        }
                        return true;
                    }
                    if (visited[idx])
                    {
                        return false;
                    }
                    visited[idx] = true;

                    if (nodes[idx].has_ctr1_reg)
                    {
                        ctr1_ok = valid_selector_ctr1(nodes[idx].ctr1_val);
                    }
                    if (nodes[idx].has_ctr2_reg)
                    {
                        ctr2_ok = valid_selector_ctr2(nodes[idx].ctr2_val);
                    }
                    cur = nodes[idx].next_index;
                }

                return false;
            }
        }
    }

    template<std::size_t StepCount>
    struct step_link_table
    {
        bool valid = false;
        std::size_t start_index = 0;
        std::array<int32_t, StepCount> next_step{};
    };

    template<typename ExecutorImage, std::size_t StepCount>
    static constexpr step_link_table<StepCount> build_step_link_table(
        const root_type& image,
        const descriptor_step<ExecutorImage> (&steps)[StepCount]
    )
    {
        step_link_table<StepCount> table{};
        const auto& selector = chain_node_at<impl_t::selector_node_index>(
            group_chain_at<impl_t::selector_chain_index>(image)
        ).current;

        if (selector.CBR1 != sizeof(descriptor_step<ExecutorImage>) ||
            selector.CLLR != selector_cllr_for<ExecutorImage>)
        {
            return table;
        }

        std::size_t start_idx = StepCount;
        for (std::size_t i = 0; i < StepCount; ++i)
        {
            if (selector.CSAR_pointer == static_cast<const void*>(&steps[i]))
            {
                start_idx = i;
                break;
            }
        }
        if (start_idx == StepCount)
        {
            return table;
        }
        table.start_index = start_idx;

        for (std::size_t i = 0; i < StepCount; ++i)
        {
            const auto* next_ptr = steps[i].next_selector_csar_pointer;
            const uint32_t expected_next_cllr =
                (next_ptr == nullptr) ? 0U : selector_cllr_for<ExecutorImage>;
            if (steps[i].next_selector_cllr != expected_next_cllr)
            {
                return table;
            }
            if (next_ptr == nullptr)
            {
                table.next_step[i] = -1;
                continue;
            }
            std::size_t next_idx = StepCount;
            for (std::size_t j = 0; j < StepCount; ++j)
            {
                if (next_ptr == &steps[j])
                {
                    next_idx = j;
                    break;
                }
            }
            if (next_idx == StepCount)
            {
                return table;
            }
            table.next_step[i] = static_cast<int32_t>(next_idx);
        }

        table.valid = true;
        return table;
    }

    template<typename ExecutorImage, std::size_t StepCount>
    static constexpr bool all_steps_reachable(
        const root_type& image,
        const descriptor_step<ExecutorImage> (&steps)[StepCount]
    )
    {
        if constexpr (!layout_valid)
        {
            return true;
        }
        else
        {
            using err_t = exec_err_t<ExecutorImage>;
            (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<ExecutorImage>>);
            if constexpr (!std::is_void_v<err_t>)
            {
                return true;
            }
            else
            {
                if (!validate_root(image))
                {
                    return false;
                }
        const auto table = build_step_link_table(image, steps);
        if (!table.valid)
        {
            return false;
        }

        constexpr std::size_t total_nodes = root_total_nodes<root_type>();
        constexpr std::size_t selector_flat_index =
            root_flat_node_index<SelectorPosition, root_type>();
        constexpr std::size_t executor_flat_index =
            root_flat_node_index<ExecutorPosition, root_type>();
        const auto nodes = summarize_root_nodes(image);

        std::array<bool, StepCount> visited_step{};
        std::array<std::array<bool, StepCount + 1>, total_nodes> visited_state{};

        int32_t cur_node = static_cast<int32_t>(selector_flat_index);
        int32_t mode = -1;

        while (cur_node >= 0)
        {
            const auto u = static_cast<std::size_t>(cur_node);
            const auto mode_slot = static_cast<std::size_t>(mode + 1);
            if (visited_state[u][mode_slot])
            {
                break;
            }
            visited_state[u][mode_slot] = true;

            if (u == selector_flat_index)
            {
                const int32_t s = (mode < 0)
                    ? static_cast<int32_t>(table.start_index)
                    : table.next_step[static_cast<std::size_t>(mode)];
                if (s < 0)
                {
                    return false;
                }
                visited_step[static_cast<std::size_t>(s)] = true;
                cur_node = static_cast<int32_t>(executor_flat_index);
                mode = s;
            }
            else if (u == executor_flat_index && mode >= 0)
            {
                if constexpr (has_cllr<ExecutorImage>::value)
                {
                    cur_node = resolve_cllr_node_index(
                        nodes,
                        static_cast<uint32_t>(sizeof(root_type)),
                        steps[static_cast<std::size_t>(mode)].executor.CLLR
                    );
                    if (cur_node == -2)
                    {
                        return false;
                    }
                }
                else
                {
                    cur_node = nodes[u].next_index;
                }
            }
            else
            {
                cur_node = nodes[u].next_index;
                if (cur_node == -2)
                {
                    return false;
                }
            }
        }

        for (std::size_t i = 0; i < StepCount; ++i)
        {
            if (!visited_step[i])
            {
                return false;
            }
        }
        return true;
            }
        }
    }

    template<typename EntryPosition, typename ExecutorImage, std::size_t StepCount>
    static constexpr bool all_dispatch_reachable(
        const root_type& image,
        const descriptor_step<ExecutorImage> (&steps)[StepCount]
    )
    {
        if constexpr (!layout_valid)
        {
            return true;
        }
        else
        {
            using pos_err_t = position_error_t<EntryPosition, root_type>;
            using err_t = std::conditional_t<
                !std::is_void_v<pos_err_t>,
                pos_err_t,
                exec_err_t<ExecutorImage>
            >;
            (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<ExecutorImage>>);
            if constexpr (!std::is_void_v<err_t>)
            {
                return true;
            }
            else
            {
                if (!validate_root(image))
                {
                    return false;
                }
        const auto table = build_step_link_table(image, steps);
        if (!table.valid)
        {
            return false;
        }

        constexpr std::size_t total_nodes = root_total_nodes<root_type>();
        constexpr std::size_t entry_flat_index =
            root_flat_node_index<EntryPosition, root_type>();
        constexpr std::size_t selector_flat_index =
            root_flat_node_index<SelectorPosition, root_type>();
        constexpr std::size_t executor_flat_index =
            root_flat_node_index<ExecutorPosition, root_type>();
        const auto nodes = summarize_root_nodes(image);

        std::array<bool, total_nodes> visited_node{};
        std::array<bool, StepCount> visited_step{};
        std::array<std::array<bool, StepCount + 1>, total_nodes> visited_state{};

        int32_t cur_node = static_cast<int32_t>(entry_flat_index);
        int32_t mode = -1;

        while (cur_node >= 0)
        {
            const auto u = static_cast<std::size_t>(cur_node);
            const auto mode_slot = static_cast<std::size_t>(mode + 1);
            if (visited_state[u][mode_slot])
            {
                break;
            }
            visited_state[u][mode_slot] = true;
            visited_node[u] = true;

            if (u == selector_flat_index)
            {
                const int32_t s = (mode < 0)
                    ? static_cast<int32_t>(table.start_index)
                    : table.next_step[static_cast<std::size_t>(mode)];
                if (s < 0)
                {
                    return false;
                }
                visited_step[static_cast<std::size_t>(s)] = true;
                cur_node = static_cast<int32_t>(executor_flat_index);
                mode = s;
            }
            else if (u == executor_flat_index && mode >= 0)
            {
                if constexpr (has_cllr<ExecutorImage>::value)
                {
                    cur_node = resolve_cllr_node_index(
                        nodes,
                        static_cast<uint32_t>(sizeof(root_type)),
                        steps[static_cast<std::size_t>(mode)].executor.CLLR
                    );
                    if (cur_node == -2)
                    {
                        return false;
                    }
                }
                else
                {
                    cur_node = nodes[u].next_index;
                }
            }
            else
            {
                cur_node = nodes[u].next_index;
                if (cur_node == -2)
                {
                    return false;
                }
            }
        }

        for (std::size_t i = 0; i < StepCount; ++i)
        {
            if (!visited_step[i])
            {
                return false;
            }
        }
        for (std::size_t i = 0; i < total_nodes; ++i)
        {
            if (!visited_node[i])
            {
                return false;
            }
        }
        return true;
            }
        }
    }

    template<typename EntryPosition, typename ExecutorImage, std::size_t StepCount>
    static constexpr bool is_acyclic(
        const root_type& image,
        const descriptor_step<ExecutorImage> (&steps)[StepCount]
    )
    {
        if constexpr (!layout_valid)
        {
            return true;
        }
        else
        {
            using pos_err_t = position_error_t<EntryPosition, root_type>;
            using err_t = std::conditional_t<
                !std::is_void_v<pos_err_t>,
                pos_err_t,
                exec_err_t<ExecutorImage>
            >;
            (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<ExecutorImage>>);
            if constexpr (!std::is_void_v<err_t>)
            {
                return true;
            }
            else
            {
                if (!validate_root(image))
                {
                    return false;
                }
        const auto table = build_step_link_table(image, steps);
        if (!table.valid)
        {
            return false;
        }

        constexpr std::size_t total_nodes = root_total_nodes<root_type>();
        constexpr std::size_t entry_flat_index =
            root_flat_node_index<EntryPosition, root_type>();
        constexpr std::size_t selector_flat_index =
            root_flat_node_index<SelectorPosition, root_type>();
        constexpr std::size_t executor_flat_index =
            root_flat_node_index<ExecutorPosition, root_type>();
        const auto nodes = summarize_root_nodes(image);

        std::array<std::array<bool, StepCount + 1>, total_nodes> visited_state{};
        int32_t cur_node = static_cast<int32_t>(entry_flat_index);
        int32_t mode = -1;

        while (cur_node >= 0)
        {
            const auto u = static_cast<std::size_t>(cur_node);
            const auto mode_slot = static_cast<std::size_t>(mode + 1);
            if (visited_state[u][mode_slot])
            {
                return false;
            }
            visited_state[u][mode_slot] = true;

            if (u == selector_flat_index)
            {
                const int32_t s = (mode < 0)
                    ? static_cast<int32_t>(table.start_index)
                    : table.next_step[static_cast<std::size_t>(mode)];
                if (s < 0)
                {
                    return false;
                }
                cur_node = static_cast<int32_t>(executor_flat_index);
                mode = s;
            }
            else if (u == executor_flat_index && mode >= 0)
            {
                if constexpr (has_cllr<ExecutorImage>::value)
                {
                    cur_node = resolve_cllr_node_index(
                        nodes,
                        static_cast<uint32_t>(sizeof(root_type)),
                        steps[static_cast<std::size_t>(mode)].executor.CLLR
                    );
                    if (cur_node == -2)
                    {
                        return false;
                    }
                }
                else
                {
                    cur_node = nodes[u].next_index;
                }
            }
            else
            {
                cur_node = nodes[u].next_index;
                if (cur_node == -2)
                {
                    return false;
                }
            }
        }

        return cur_node == -1;
            }
        }
    }

    template<typename EntryPosition, typename ExecutorImage, std::size_t StepCount>
    static constexpr bool validate_no_empty_loops(
        const root_type& image,
        const descriptor_step<ExecutorImage> (&steps)[StepCount]
    )
    {
        if constexpr (!layout_valid)
        {
            return true;
        }
        else
        {
            using pos_err_t = position_error_t<EntryPosition, root_type>;
            using err_t = std::conditional_t<
                !std::is_void_v<pos_err_t>,
                pos_err_t,
                exec_err_t<ExecutorImage>
            >;
            (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<ExecutorImage>>);
            if constexpr (!std::is_void_v<err_t>)
            {
                return true;
            }
            else
            {
                if (!validate_root(image))
                {
                    return false;
                }
        const auto table = build_step_link_table(image, steps);
        if (!table.valid)
        {
            return false;
        }

        constexpr std::size_t total_nodes = root_total_nodes<root_type>();
        constexpr std::size_t entry_flat_index =
            root_flat_node_index<EntryPosition, root_type>();
        constexpr std::size_t selector_flat_index =
            root_flat_node_index<SelectorPosition, root_type>();
        constexpr std::size_t executor_flat_index =
            root_flat_node_index<ExecutorPosition, root_type>();
        const auto nodes = summarize_root_nodes(image);

        std::array<std::array<std::array<int32_t, 2>, StepCount + 1>, total_nodes> seen_transfers{};
        for (std::size_t n = 0; n < total_nodes; ++n)
        {
            for (std::size_t m = 0; m <= StepCount; ++m)
            {
                seen_transfers[n][m][0] = -1;
                seen_transfers[n][m][1] = -1;
            }
        }

        int32_t cur_node = static_cast<int32_t>(entry_flat_index);
        int32_t mode = -1;
        bool bndt_nonzero = false;
        int32_t total_transfers = 0;

        while (cur_node >= 0)
        {
            const auto u = static_cast<std::size_t>(cur_node);
            const auto mode_slot = static_cast<std::size_t>(mode + 1);

            if (u == selector_flat_index)
            {
                bndt_nonzero = true;
            }
            else if (u == executor_flat_index && mode >= 0)
            {
                if constexpr (has_cbr1<ExecutorImage>::value)
                {
                    bndt_nonzero = ((steps[static_cast<std::size_t>(mode)].executor.CBR1 & 0xFFFFUL) != 0);
                }
            }
            else if (nodes[u].has_cbr1_reg)
            {
                bndt_nonzero = ((nodes[u].cbr1_val & 0xFFFFUL) != 0);
            }

            const std::size_t b_idx = bndt_nonzero ? 1U : 0U;
            if (seen_transfers[u][mode_slot][b_idx] >= 0)
            {
                return total_transfers > seen_transfers[u][mode_slot][b_idx];
            }
            seen_transfers[u][mode_slot][b_idx] = total_transfers;
            if (bndt_nonzero)
            {
                ++total_transfers;
            }

            if (u == selector_flat_index)
            {
                const int32_t s = (mode < 0)
                    ? static_cast<int32_t>(table.start_index)
                    : table.next_step[static_cast<std::size_t>(mode)];
                if (s < 0)
                {
                    return false;
                }
                cur_node = static_cast<int32_t>(executor_flat_index);
                mode = s;
            }
            else if (u == executor_flat_index && mode >= 0)
            {
                if constexpr (has_cllr<ExecutorImage>::value)
                {
                    cur_node = resolve_cllr_node_index(
                        nodes,
                        static_cast<uint32_t>(sizeof(root_type)),
                        steps[static_cast<std::size_t>(mode)].executor.CLLR
                    );
                    if (cur_node == -2)
                    {
                        return false;
                    }
                }
                else
                {
                    cur_node = nodes[u].next_index;
                }
            }
            else
            {
                cur_node = nodes[u].next_index;
                if (cur_node == -2)
                {
                    return false;
                }
            }
        }

        return cur_node == -1;
            }
        }
    }

    // ========================================================================
    // Mode A std::array<descriptor_step<ExecutorImage>, StepCount> overloads
    // ========================================================================

    template<typename ExecutorImage, std::size_t StepCount>
    static constexpr bool validate(
        const root_type& image,
        const root_type& execution_root,
        const std::array<descriptor_step<ExecutorImage>, StepCount>& steps
    )
    {
        descriptor_step<ExecutorImage> tmp[StepCount]{};
        for (std::size_t i = 0; i < StepCount; ++i) tmp[i] = steps[i];
        // Note: pointer identity against &steps[i] requires checking against original array:
        if constexpr (!layout_valid) return true;
        else
        {
            using err_t = exec_err_t<ExecutorImage>;
            (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<ExecutorImage>>);
            if constexpr (!std::is_void_v<err_t>) return true;
            else
            {
                if (!validate_root(image)) return false;
                const auto& selector = chain_node_at<impl_t::selector_node_index>(
                    group_chain_at<impl_t::selector_chain_index>(image)
                ).current;
                const auto& execution_selector = chain_node_at<impl_t::selector_node_index>(
                    group_chain_at<impl_t::selector_chain_index>(execution_root)
                ).current;
                if (selector.CBR1 != sizeof(descriptor_step<ExecutorImage>)) return false;
                if (selector.CLLR != selector_cllr_for<ExecutorImage>) return false;
                if constexpr (has_ctr1<selector_lli_type>::value) {
                    if (!valid_selector_ctr1(selector.CTR1)) return false;
                }
                if constexpr (has_ctr2<selector_lli_type>::value) {
                    if (!valid_selector_ctr2(selector.CTR2)) return false;
                }
                if (selector.CDAR_pointer != static_cast<const void*>(&execution_selector.CSAR)) return false;
                bool found_start = false;
                for (std::size_t i = 0; i < StepCount; ++i) {
                    if (selector.CSAR_pointer == static_cast<const void*>(&steps[i])) { found_start = true; break; }
                }
                if (!found_start) return false;
                // Rebind internal pointers to tmp only for graph check after verifying &steps[j]
                for (std::size_t i = 0; i < StepCount; ++i) {
                    if (steps[i].next_selector_csar_pointer != nullptr) {
                        bool ok = false;
                        for (std::size_t j = 0; j < StepCount; ++j) {
                            if (steps[i].next_selector_csar_pointer == &steps[j]) {
                                tmp[i].next_selector_csar_pointer = &tmp[j];
                                ok = true;
                                break;
                            }
                        }
                        if (!ok) return false;
                    }
                }
                auto img2 = image;
                for (std::size_t i = 0; i < StepCount; ++i) {
                    if (selector.CSAR_pointer == static_cast<const void*>(&steps[i])) {
                        chain_node_at<impl_t::selector_node_index>(
                            group_chain_at<impl_t::selector_chain_index>(img2)
                        ).current.CSAR_pointer = &tmp[i];
                        break;
                    }
                }
                return validate(img2, execution_root, tmp);
            }
        }
    }

    template<typename ExecutorImage, std::size_t StepCount>
    static constexpr bool validate(
        const root_type& root,
        const std::array<descriptor_step<ExecutorImage>, StepCount>& steps
    )
    {
        return validate(root, root, steps);
    }

    template<typename ExecutorImage, std::size_t StepCount>
    static constexpr bool validate_selector_preserved(
        const root_type& image,
        const std::array<descriptor_step<ExecutorImage>, StepCount>& steps
    )
    {
        descriptor_step<ExecutorImage> tmp[StepCount]{};
        for (std::size_t i = 0; i < StepCount; ++i) tmp[i] = steps[i];
        return validate_selector_preserved(image, tmp);
    }

    template<typename EntryPosition, typename ExecutorImage, std::size_t StepCount>
    static constexpr bool validate_selector_preserved_from_entry(
        const root_type& image,
        const std::array<descriptor_step<ExecutorImage>, StepCount>& steps
    )
    {
        descriptor_step<ExecutorImage> tmp[StepCount]{};
        for (std::size_t i = 0; i < StepCount; ++i) tmp[i] = steps[i];
        return validate_selector_preserved_from_entry<EntryPosition>(image, tmp);
    }

private:
    template<typename ExecutorImage, std::size_t StepCount>
    static constexpr bool run_array_graph_check(
        const root_type& image,
        const std::array<descriptor_step<ExecutorImage>, StepCount>& steps,
        auto fn
    )
    {
        if constexpr (!layout_valid) return true;
        else
        {
            const auto& selector = chain_node_at<impl_t::selector_node_index>(
                group_chain_at<impl_t::selector_chain_index>(image)
            ).current;
            descriptor_step<ExecutorImage> tmp[StepCount]{};
            for (std::size_t i = 0; i < StepCount; ++i) {
                tmp[i] = steps[i];
                if (steps[i].next_selector_csar_pointer != nullptr) {
                    bool ok = false;
                    for (std::size_t j = 0; j < StepCount; ++j) {
                        if (steps[i].next_selector_csar_pointer == &steps[j]) {
                            tmp[i].next_selector_csar_pointer = &tmp[j];
                            ok = true;
                            break;
                        }
                    }
                    if (!ok) return false;
                }
            }
            auto img2 = image;
            bool found_start = false;
            for (std::size_t i = 0; i < StepCount; ++i) {
                if (selector.CSAR_pointer == static_cast<const void*>(&steps[i])) {
                    chain_node_at<impl_t::selector_node_index>(
                        group_chain_at<impl_t::selector_chain_index>(img2)
                    ).current.CSAR_pointer = &tmp[i];
                    found_start = true;
                    break;
                }
            }
            if (!found_start) return false;
            return fn(img2, tmp);
        }
    }

public:
    template<typename ExecutorImage, std::size_t StepCount>
    static constexpr bool all_steps_reachable(
        const root_type& image,
        const std::array<descriptor_step<ExecutorImage>, StepCount>& steps
    )
    {
        return run_array_graph_check(image, steps, [](const root_type& img, const descriptor_step<ExecutorImage> (&arr)[StepCount]) {
            return all_steps_reachable(img, arr);
        });
    }

    template<typename EntryPosition, typename ExecutorImage, std::size_t StepCount>
    static constexpr bool all_dispatch_reachable(
        const root_type& image,
        const std::array<descriptor_step<ExecutorImage>, StepCount>& steps
    )
    {
        return run_array_graph_check(image, steps, [](const root_type& img, const descriptor_step<ExecutorImage> (&arr)[StepCount]) {
            return all_dispatch_reachable<EntryPosition>(img, arr);
        });
    }

    template<typename EntryPosition, typename ExecutorImage, std::size_t StepCount>
    static constexpr bool is_acyclic(
        const root_type& image,
        const std::array<descriptor_step<ExecutorImage>, StepCount>& steps
    )
    {
        return run_array_graph_check(image, steps, [](const root_type& img, const descriptor_step<ExecutorImage> (&arr)[StepCount]) {
            return is_acyclic<EntryPosition>(img, arr);
        });
    }

    template<typename EntryPosition, typename ExecutorImage, std::size_t StepCount>
    static constexpr bool validate_no_empty_loops(
        const root_type& image,
        const std::array<descriptor_step<ExecutorImage>, StepCount>& steps
    )
    {
        return run_array_graph_check(image, steps, [](const root_type& img, const descriptor_step<ExecutorImage> (&arr)[StepCount]) {
            return validate_no_empty_loops<EntryPosition>(img, arr);
        });
    }

    // ========================================================================
    // Mode B: 可変サイズパックチェーン (16Bヘッダ: CBR1/CSAR/CDAR/CLLR)
    // ========================================================================

    template<typename... StepImages>
    using step_chain_for = descriptor_step_chain<std::remove_cvref_t<StepImages>...>;

private:
    template<bool IsRing, typename... StepImages>
    static constexpr bool valid_variable_step_sequence()
    {
        if constexpr (
            sizeof...(StepImages) == 0 ||
            !(supported_descriptor_executor_image_v<StepImages> && ...) ||
            !((sizeof(StepImages) <= sizeof(executor_lli_type)) && ...) ||
            !(((16U + sizeof(StepImages)) <= 0xFFFFU) && ...)
        )
        {
            return false;
        }
        else if constexpr (!layout_valid)
        {
            return false;
        }
        else
        {
            return compute_step_header_table<executor_lli_type, StepImages...>(
                static_cast<uint32_t>(executor_offset),
                16,
                IsRing
            ).valid;
        }
    }

    template<bool IsRing, typename... StepImages>
    struct step_chain_plan
    {
        using chain_type = descriptor_step_chain<StepImages...>;
        using type = chain_type;
        step_image_pack<StepImages...> images;

        template<std::size_t Index>
        constexpr auto build_step(
            const chain_type& self,
            root_type& execution_root,
            const step_header_plan<sizeof...(StepImages)>& hdr
        ) const
        {
            using cur_img_t = std::remove_cvref_t<decltype(images.template at<Index>())>;
            auto& execution_selector =
                chain_node_at<impl_t::selector_node_index>(
                    group_chain_at<impl_t::selector_chain_index>(execution_root)
                ).current;

            const void* next_ptr = nullptr;
            if constexpr (Index + 1 < sizeof...(StepImages))
            {
                next_ptr = &self.template step<Index + 1>();
            }
            else if constexpr (IsRing)
            {
                next_ptr = &self.template step<0>();
            }

            return variable_descriptor_step<cur_img_t>{
                .next_selector_cbr1 = hdr.next[Index].cbr1,
                .next_selector_csar_pointer = next_ptr,
                .next_selector_cdar_pointer = &execution_selector.CBR1,
                .next_selector_cllr = hdr.next[Index].cllr,
                .executor = images.template at<Index>()
            };
        }

        template<std::size_t... Indices>
        constexpr chain_type bind_impl(
            const chain_type& self,
            root_type& execution_root,
            std::index_sequence<Indices...>
        ) const
        {
            if constexpr (!layout_valid || !valid_variable_step_sequence<IsRing, StepImages...>())
            {
                (void)self;
                (void)execution_root;
                return chain_type{};
            }
            else
            {
                constexpr auto hdr = compute_step_header_table<executor_lli_type, StepImages...>(
                    static_cast<uint32_t>(executor_offset),
                    16,
                    IsRing
                );
                chain_type result{};
                ((result.template step<Indices>() = build_step<Indices>(self, execution_root, hdr)), ...);
                return result;
            }
        }

        constexpr chain_type bind(const chain_type& self, root_type& execution_root) const
        {
            return bind_impl(self, execution_root, std::index_sequence_for<StepImages...>{});
        }
    };

public:
    template<typename... StepImages>
        requires (sizeof...(StepImages) > 0)
    static consteval auto plan_step_ring(const StepImages&... images)
    {
        using err_t = std::conditional_t<
            !layout_valid || valid_variable_step_sequence<true, std::remove_cvref_t<StepImages>...>(),
            void,
            invalid_variable_step_chain_error<>
        >;
        (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<StepImages...>>);
        return step_chain_plan<true, std::remove_cvref_t<StepImages>...>{
            step_image_pack<std::remove_cvref_t<StepImages>...>{ images... }
        };
    }

    template<typename... StepImages>
        requires (sizeof...(StepImages) > 0)
    static consteval auto plan_steps(const StepImages&... images)
    {
        using err_t = std::conditional_t<
            !layout_valid || valid_variable_step_sequence<false, std::remove_cvref_t<StepImages>...>(),
            void,
            invalid_variable_step_chain_error<>
        >;
        (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<StepImages...>>);
        return step_chain_plan<false, std::remove_cvref_t<StepImages>...>{
            step_image_pack<std::remove_cvref_t<StepImages>...>{ images... }
        };
    }

    template<typename... StepImages>
        requires (sizeof...(StepImages) > 0)
    static constexpr descriptor_step_chain<std::remove_cvref_t<StepImages>...> make_step_ring(
        const descriptor_step_chain<std::remove_cvref_t<StepImages>...>& self,
        root_type& execution_root,
        const StepImages&... images
    )
    {
        using err_t = std::conditional_t<
            !layout_valid || valid_variable_step_sequence<true, std::remove_cvref_t<StepImages>...>(),
            void,
            invalid_variable_step_chain_error<>
        >;
        (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<StepImages...>>);
        const step_chain_plan<true, std::remove_cvref_t<StepImages>...> plan{
            step_image_pack<std::remove_cvref_t<StepImages>...>{ images... }
        };
        return plan.bind(self, execution_root);
    }

    template<typename... StepImages>
        requires (sizeof...(StepImages) > 0)
    static constexpr descriptor_step_chain<std::remove_cvref_t<StepImages>...> make_steps(
        const descriptor_step_chain<std::remove_cvref_t<StepImages>...>& self,
        root_type& execution_root,
        const StepImages&... images
    )
    {
        using err_t = std::conditional_t<
            !layout_valid || valid_variable_step_sequence<false, std::remove_cvref_t<StepImages>...>(),
            void,
            invalid_variable_step_chain_error<>
        >;
        (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<StepImages...>>);
        const step_chain_plan<false, std::remove_cvref_t<StepImages>...> plan{
            step_image_pack<std::remove_cvref_t<StepImages>...>{ images... }
        };
        return plan.bind(self, execution_root);
    }

    template<std::size_t StartIndex = 0, typename... StepImages>
    static constexpr void initialize_selector(
        root_type& image,
        root_type& execution_root,
        const descriptor_step_chain<StepImages...>& steps,
        start_at<StartIndex> = {}
    )
    {
        if constexpr (layout_valid)
        {
            constexpr std::size_t N = sizeof...(StepImages);
            using start_err_t = std::conditional_t<
                (StartIndex >= N),
                start_index_out_of_range_error<StartIndex, N>,
                void
            >;
            using err_t = std::conditional_t<
                !std::is_void_v<start_err_t>,
                start_err_t,
                std::conditional_t<
                    valid_variable_step_sequence<false, StepImages...>(),
                    void,
                    invalid_variable_step_chain_error<>
                >
            >;
            (void)sizeof(trigger_diagnostic<err_t, dependent_true_v<StepImages...>>);
            if constexpr (std::is_void_v<err_t>)
            {
                constexpr auto hdr = compute_step_header_table<executor_lli_type, StepImages...>(
                    static_cast<uint32_t>(executor_offset),
                    16,
                    false
                );
                auto& selector = chain_node_at<impl_t::selector_node_index>(
                    group_chain_at<impl_t::selector_chain_index>(image)
                ).current;
                auto& execution_selector =
                    chain_node_at<impl_t::selector_node_index>(
                        group_chain_at<impl_t::selector_chain_index>(execution_root)
                    ).current;

                selector.CBR1 = hdr.effective[StartIndex].cbr1;
                selector.CSAR_pointer = &steps.template step<StartIndex>();
                selector.CDAR_pointer = &execution_selector.CBR1;
                selector.CLLR = hdr.effective[StartIndex].cllr;
            }
        }
    }

    template<std::size_t StartIndex = 0, typename... StepImages>
    static constexpr void connect_selector(
        root_type& root,
        const descriptor_step_chain<StepImages...>& steps,
        start_at<StartIndex> start = {}
    )
    {
        initialize_selector(root, root, steps, start);
    }

private:
    template<typename... StepImages, std::size_t... Indices>
    static constexpr const void* chain_step_addr_at(
        const descriptor_step_chain<StepImages...>& steps,
        std::size_t idx,
        std::index_sequence<Indices...>
    )
    {
        const void* ptr = nullptr;
        ((idx == Indices ? (ptr = &steps.template step<Indices>(), true) : false) || ...);
        return ptr;
    }

public:
    template<typename... StepImages>
    static constexpr bool connect_selector(
        root_type& root,
        const descriptor_step_chain<StepImages...>& steps,
        std::size_t start_index
    )
    {
        constexpr std::size_t N = sizeof...(StepImages);
        if (start_index >= N)
        {
            return false;
        }
        if constexpr (layout_valid)
        {
            constexpr auto hdr = compute_step_header_table<executor_lli_type, StepImages...>(
                static_cast<uint32_t>(executor_offset),
                16,
                false
            );
            auto& selector = chain_node_at<impl_t::selector_node_index>(
                group_chain_at<impl_t::selector_chain_index>(root)
            ).current;

            selector.CBR1 = hdr.effective[start_index].cbr1;
            selector.CSAR_pointer = chain_step_addr_at(steps, start_index, std::index_sequence_for<StepImages...>{});
            selector.CDAR_pointer = &selector.CBR1;
            selector.CLLR = hdr.effective[start_index].cllr;
        }
        return true;
    }

    template<std::size_t FromIndex, std::size_t ToIndex, typename... StepImages>
        requires (FromIndex < sizeof...(StepImages) && ToIndex < sizeof...(StepImages))
    static constexpr void set_next(
        descriptor_step_chain<StepImages...>& steps,
        root_type& execution_root
    )
    {
        if constexpr (layout_valid)
        {
            constexpr auto hdr = compute_step_header_table<executor_lli_type, StepImages...>(
                static_cast<uint32_t>(executor_offset),
                16,
                false
            );
            auto& execution_selector =
                chain_node_at<impl_t::selector_node_index>(
                    group_chain_at<impl_t::selector_chain_index>(execution_root)
                ).current;

            auto& from_step = steps.template step<FromIndex>();
            from_step.next_selector_cbr1 = hdr.effective[ToIndex].cbr1;
            from_step.next_selector_csar_pointer = &steps.template step<ToIndex>();
            from_step.next_selector_cdar_pointer = &execution_selector.CBR1;
            from_step.next_selector_cllr = hdr.effective[ToIndex].cllr;
        }
    }

    template<std::size_t Index, typename... StepImages>
        requires (Index < sizeof...(StepImages))
    static constexpr void set_end(descriptor_step_chain<StepImages...>& steps)
    {
        auto& target = steps.template step<Index>();
        target.next_selector_cbr1 = 0U;
        target.next_selector_csar_pointer = nullptr;
        target.next_selector_cllr = 0U;
    }

private:
    struct chain_step_summary
    {
        const void* addr = nullptr;
        uint32_t next_cbr1 = 0;
        const void* next_csar_ptr = nullptr;
        const void* next_cdar_ptr = nullptr;
        uint32_t next_cllr = 0;
        uint32_t own_cllr = 0;
        uint32_t own_cbr1 = 0;
        uint8_t reg_mask = 0;
        bool has_ctr1 = false;
        bool has_ctr2 = false;
        bool has_cbr1 = false;
        bool has_cllr = false;
        uint32_t ctr1_val = 0;
        uint32_t ctr2_val = 0;
        uint32_t cbr1_val = 0;
        uint32_t cllr_val = 0;
    };

    template<std::size_t Index, typename... StepImages>
    static constexpr chain_step_summary summarize_one_chain_step(
        const descriptor_step_chain<StepImages...>& steps
    )
    {
        const auto& st = steps.template step<Index>();
        using img_t = std::remove_cvref_t<decltype(st.executor)>;
        chain_step_summary s{};
        s.addr = &st;
        s.next_cbr1 = st.next_selector_cbr1;
        s.next_csar_ptr = st.next_selector_csar_pointer;
        s.next_cdar_ptr = st.next_selector_cdar_pointer;
        s.next_cllr = st.next_selector_cllr;
        s.own_cbr1 = static_cast<uint32_t>(16U + sizeof(img_t));
        s.reg_mask = lli_reg_mask_v<img_t>;
        s.has_ctr1 = has_ctr1<img_t>::value;
        s.has_ctr2 = has_ctr2<img_t>::value;
        s.has_cbr1 = has_cbr1<img_t>::value;
        s.has_cllr = has_cllr<img_t>::value;
        if constexpr (has_cllr<img_t>::value)
        {
            s.own_cllr = start_cllr<img_t>(static_cast<uint32_t>(executor_offset));
            s.cllr_val = st.executor.CLLR;
        }
        if constexpr (has_ctr1<img_t>::value)
        {
            s.ctr1_val = st.executor.CTR1;
        }
        if constexpr (has_ctr2<img_t>::value)
        {
            s.ctr2_val = st.executor.CTR2;
        }
        if constexpr (has_cbr1<img_t>::value)
        {
            s.cbr1_val = st.executor.CBR1;
        }
        return s;
    }

    template<typename... StepImages, std::size_t... Indices>
    static constexpr std::array<chain_step_summary, sizeof...(StepImages)> summarize_chain_steps_impl(
        const descriptor_step_chain<StepImages...>& steps,
        std::index_sequence<Indices...>
    )
    {
        return { summarize_one_chain_step<Indices>(steps)... };
    }

    template<typename... StepImages>
    static constexpr std::array<chain_step_summary, sizeof...(StepImages)> summarize_chain_steps(
        const descriptor_step_chain<StepImages...>& steps
    )
    {
        return summarize_chain_steps_impl(steps, std::index_sequence_for<StepImages...>{});
    }

    template<std::size_t StepCount>
    static constexpr step_link_table<StepCount> build_chain_link_table(
        const root_type& image,
        const root_type& execution_root,
        const std::array<chain_step_summary, StepCount>& summaries
    )
    {
        step_link_table<StepCount> table{};
        const auto& selector = chain_node_at<impl_t::selector_node_index>(
            group_chain_at<impl_t::selector_chain_index>(image)
        ).current;
        const auto& execution_selector = chain_node_at<impl_t::selector_node_index>(
            group_chain_at<impl_t::selector_chain_index>(execution_root)
        ).current;

        if (selector.CDAR_pointer != static_cast<const void*>(&execution_selector.CBR1))
        {
            return table;
        }

        std::size_t start_idx = StepCount;
        for (std::size_t i = 0; i < StepCount; ++i)
        {
            if (selector.CSAR_pointer == summaries[i].addr)
            {
                start_idx = i;
                break;
            }
        }
        if (start_idx == StepCount)
        {
            return table;
        }
        table.start_index = start_idx;

        if (selector.CBR1 != summaries[start_idx].own_cbr1)
        {
            return table;
        }
        if ((selector.CLLR & GPDMA_Flag::ULL) == 0 ||
            (selector.CLLR & 0xFFFFUL) != executor_offset)
        {
            return table;
        }
        if (summaries[start_idx].has_cllr)
        {
            if (selector.CLLR != summaries[start_idx].own_cllr)
            {
                return table;
            }
        }
        else
        {
            if (!desc_is_prefix_of_mask(
                    summaries[start_idx].reg_mask,
                    cllr_to_reg_mask(selector.CLLR)))
            {
                return table;
            }
        }

        for (std::size_t i = 0; i < StepCount; ++i)
        {
            if (summaries[i].next_cdar_ptr != static_cast<const void*>(&execution_selector.CBR1))
            {
                return table;
            }
            if (summaries[i].next_csar_ptr == nullptr)
            {
                if (summaries[i].next_cbr1 != 0U || summaries[i].next_cllr != 0U)
                {
                    return table;
                }
                table.next_step[i] = -1;
                continue;
            }
            std::size_t next_idx = StepCount;
            for (std::size_t j = 0; j < StepCount; ++j)
            {
                if (summaries[i].next_csar_ptr == summaries[j].addr)
                {
                    next_idx = j;
                    break;
                }
            }
            if (next_idx == StepCount)
            {
                return table;
            }
            if (summaries[i].next_cbr1 != summaries[next_idx].own_cbr1)
            {
                return table;
            }
            if ((summaries[i].next_cllr & GPDMA_Flag::ULL) == 0 ||
                (summaries[i].next_cllr & 0xFFFFUL) != executor_offset)
            {
                return table;
            }
            if (summaries[next_idx].has_cllr)
            {
                if (summaries[i].next_cllr != summaries[next_idx].own_cllr)
                {
                    return table;
                }
            }
            else
            {
                if (!desc_is_prefix_of_mask(
                        summaries[next_idx].reg_mask,
                        cllr_to_reg_mask(summaries[i].next_cllr)))
                {
                    return table;
                }
            }
            table.next_step[i] = static_cast<int32_t>(next_idx);
        }

        table.valid = true;
        return table;
    }

public:
    template<typename... StepImages>
    static constexpr bool validate(
        const root_type& image,
        const root_type& execution_root,
        const descriptor_step_chain<StepImages...>& steps
    )
    {
        if constexpr (!layout_valid)
        {
            return true;
        }
        else
        {
            if (!validate_root(image))
            {
                return false;
            }

            const auto& selector = chain_node_at<impl_t::selector_node_index>(
                group_chain_at<impl_t::selector_chain_index>(image)
            ).current;

            if constexpr (has_ctr1<selector_lli_type>::value)
            {
                if (!valid_selector_ctr1(selector.CTR1))
                {
                    return false;
                }
            }
            if constexpr (has_ctr2<selector_lli_type>::value)
            {
                if (!valid_selector_ctr2(selector.CTR2))
                {
                    return false;
                }
            }

            constexpr std::size_t StepCount = sizeof...(StepImages);
            const auto summaries = summarize_chain_steps(steps);
            const auto table = build_chain_link_table(image, execution_root, summaries);
            if (!table.valid)
            {
                return false;
            }

            constexpr std::size_t total_nodes = root_total_nodes<root_type>();
            constexpr std::size_t selector_flat_index =
                root_flat_node_index<SelectorPosition, root_type>();
            constexpr std::size_t executor_flat_index =
                root_flat_node_index<ExecutorPosition, root_type>();
            const auto nodes = summarize_root_nodes(image);

            // 全ステップの静的安全性検査（CLLRターゲット、null終端、実効CLLR整合）
            std::array<bool, StepCount> has_eff{};
            std::array<uint32_t, StepCount> eff_cllr{};
            std::array<std::size_t, StepCount> queue{};
            std::size_t q_head = 0;
            std::size_t q_tail = 0;

            eff_cllr[table.start_index] = selector.CLLR;
            has_eff[table.start_index] = true;
            queue[q_tail++] = table.start_index;

            while (q_head < q_tail)
            {
                const std::size_t i = queue[q_head++];
                const int32_t nxt = table.next_step[i];
                if (nxt >= 0)
                {
                    const auto j = static_cast<std::size_t>(nxt);
                    const uint32_t expected_next_cllr =
                        summaries[j].has_cllr ? summaries[j].own_cllr : eff_cllr[i];
                    if (summaries[i].next_cllr != expected_next_cllr)
                    {
                        return false;
                    }
                    if (!has_eff[j])
                    {
                        eff_cllr[j] = expected_next_cllr;
                        has_eff[j] = true;
                        queue[q_tail++] = j;
                    }
                    else if (eff_cllr[j] != expected_next_cllr)
                    {
                        return false;
                    }
                }
            }

            for (std::size_t i = 0; i < StepCount; ++i)
            {
                if (summaries[i].has_cllr)
                {
                    if (!valid_cllr_target(image.root, summaries[i].cllr_val))
                    {
                        return false;
                    }
                }

                const uint32_t active_cllr = has_eff[i]
                    ? eff_cllr[i]
                    : (summaries[i].has_cllr ? summaries[i].own_cllr : selector_to_executor_cllr);

                const uint32_t effective_bndt = summaries[i].has_cbr1
                    ? (summaries[i].cbr1_val & 0xFFFFUL)
                    : 1U;
                if (effective_bndt > 0)
                {
                    constexpr uint32_t required_addr_flags = GPDMA_Flag::USA | GPDMA_Flag::UDA;
                    if ((active_cllr & required_addr_flags) != required_addr_flags)
                    {
                        return false;
                    }
                }

                if (table.next_step[i] < 0)
                {
                    int32_t cur = summaries[i].has_cllr
                        ? resolve_cllr_node_index(
                            nodes,
                            static_cast<uint32_t>(sizeof(root_type)),
                            summaries[i].cllr_val
                        )
                        : nodes[executor_flat_index].next_index;

                    std::array<bool, total_nodes> visited{};
                    while (cur >= 0)
                    {
                        const auto idx = static_cast<std::size_t>(cur);
                        if (idx == selector_flat_index)
                        {
                            return false;
                        }
                        if (visited[idx])
                        {
                            break;
                        }
                        visited[idx] = true;
                        if (summaries[i].has_cllr && idx == executor_flat_index)
                        {
                            cur = resolve_cllr_node_index(
                                nodes,
                                static_cast<uint32_t>(sizeof(root_type)),
                                summaries[i].cllr_val
                            );
                            continue;
                        }
                        cur = nodes[idx].next_index;
                    }
                }
            }

            return true;
        }
    }

    template<typename... StepImages>
    static constexpr bool validate(
        const root_type& root,
        const descriptor_step_chain<StepImages...>& steps
    )
    {
        return validate(root, root, steps);
    }

    template<typename... StepImages>
    static constexpr bool validate_selector_preserved(
        const root_type& image,
        const descriptor_step_chain<StepImages...>& steps
    )
    {
        if constexpr (!layout_valid)
        {
            return true;
        }
        else
        {
            if (!validate_root(image))
            {
                return false;
            }
            const auto& selector = chain_node_at<impl_t::selector_node_index>(
                group_chain_at<impl_t::selector_chain_index>(image)
            ).current;

            if constexpr (has_ctr1<selector_lli_type>::value)
            {
                if (!valid_selector_ctr1(selector.CTR1)) return false;
            }
            if constexpr (has_ctr2<selector_lli_type>::value)
            {
                if (!valid_selector_ctr2(selector.CTR2)) return false;
            }
            if constexpr (has_ctr1<selector_lli_type>::value && has_ctr2<selector_lli_type>::value)
            {
                return true;
            }
            else
            {
                constexpr std::size_t StepCount = sizeof...(StepImages);
                constexpr std::size_t total_nodes = root_total_nodes<root_type>();
                constexpr std::size_t selector_flat_index =
                    root_flat_node_index<SelectorPosition, root_type>();
                constexpr std::size_t executor_flat_index =
                    root_flat_node_index<ExecutorPosition, root_type>();
                const auto nodes = summarize_root_nodes(image);
                const auto summaries = summarize_chain_steps(steps);

                for (std::size_t i = 0; i < StepCount; ++i)
                {
                    bool ctr1_ok = summaries[i].has_ctr1 ? valid_selector_ctr1(summaries[i].ctr1_val) : true;
                    bool ctr2_ok = summaries[i].has_ctr2 ? valid_selector_ctr2(summaries[i].ctr2_val) : true;

                    int32_t cur = summaries[i].has_cllr
                        ? resolve_cllr_node_index(nodes, static_cast<uint32_t>(sizeof(root_type)), summaries[i].cllr_val)
                        : nodes[executor_flat_index].next_index;
                    if (cur == -2) return false;

                    std::array<bool, total_nodes> visited{};
                    while (cur >= 0)
                    {
                        const auto idx = static_cast<std::size_t>(cur);
                        if (idx == selector_flat_index)
                        {
                            if constexpr (!has_ctr1<selector_lli_type>::value) { if (!ctr1_ok) return false; }
                            if constexpr (!has_ctr2<selector_lli_type>::value) { if (!ctr2_ok) return false; }
                            break;
                        }
                        if (visited[idx]) break;
                        visited[idx] = true;

                        if (idx == executor_flat_index)
                        {
                            if (summaries[i].has_ctr1) ctr1_ok = valid_selector_ctr1(summaries[i].ctr1_val);
                            if (summaries[i].has_ctr2) ctr2_ok = valid_selector_ctr2(summaries[i].ctr2_val);
                            if (summaries[i].has_cllr)
                            {
                                cur = resolve_cllr_node_index(nodes, static_cast<uint32_t>(sizeof(root_type)), summaries[i].cllr_val);
                                continue;
                            }
                        }
                        else
                        {
                            if (nodes[idx].has_ctr1_reg) ctr1_ok = valid_selector_ctr1(nodes[idx].ctr1_val);
                            if (nodes[idx].has_ctr2_reg) ctr2_ok = valid_selector_ctr2(nodes[idx].ctr2_val);
                        }
                        cur = nodes[idx].next_index;
                    }
                }
                return true;
            }
        }
    }

    template<typename EntryPosition, typename... StepImages>
    static constexpr bool validate_selector_preserved_from_entry(
        const root_type& image,
        const descriptor_step_chain<StepImages...>& steps
    )
    {
        if constexpr (!layout_valid) return true;
        else
        {
            using pos_err_t = position_error_t<EntryPosition, root_type>;
            (void)sizeof(trigger_diagnostic<pos_err_t, dependent_true_v<EntryPosition, StepImages...>>);
            if constexpr (!std::is_void_v<pos_err_t>) return true;
            else
            {
                if (!validate_selector_preserved(image, steps)) return false;

                constexpr std::size_t total_nodes = root_total_nodes<root_type>();
                constexpr std::size_t entry_flat_index =
                    root_flat_node_index<EntryPosition, root_type>();
                constexpr std::size_t selector_flat_index =
                    root_flat_node_index<SelectorPosition, root_type>();
                const auto nodes = summarize_root_nodes(image);

                bool ctr1_ok = false;
                bool ctr2_ok = false;
                std::array<bool, total_nodes> visited{};
                int32_t cur = static_cast<int32_t>(entry_flat_index);

                while (cur >= 0)
                {
                    const auto idx = static_cast<std::size_t>(cur);
                    if (idx == selector_flat_index)
                    {
                        if constexpr (!has_ctr1<selector_lli_type>::value) { if (!ctr1_ok) return false; }
                        if constexpr (!has_ctr2<selector_lli_type>::value) { if (!ctr2_ok) return false; }
                        return true;
                    }
                    if (visited[idx]) return false;
                    visited[idx] = true;
                    if (nodes[idx].has_ctr1_reg) ctr1_ok = valid_selector_ctr1(nodes[idx].ctr1_val);
                    if (nodes[idx].has_ctr2_reg) ctr2_ok = valid_selector_ctr2(nodes[idx].ctr2_val);
                    cur = nodes[idx].next_index;
                }
                return false;
            }
        }
    }

    template<typename... StepImages>
    static constexpr bool all_steps_reachable(
        const root_type& image,
        const descriptor_step_chain<StepImages...>& steps
    )
    {
        if constexpr (!layout_valid) return true;
        else
        {
            if (!validate_root(image)) return false;
            constexpr std::size_t StepCount = sizeof...(StepImages);
            const auto summaries = summarize_chain_steps(steps);
            const auto table = build_chain_link_table(image, image, summaries);
            if (!table.valid) return false;

            constexpr std::size_t total_nodes = root_total_nodes<root_type>();
            constexpr std::size_t selector_flat_index =
                root_flat_node_index<SelectorPosition, root_type>();
            constexpr std::size_t executor_flat_index =
                root_flat_node_index<ExecutorPosition, root_type>();
            const auto nodes = summarize_root_nodes(image);

            std::array<bool, StepCount> visited_step{};
            std::array<std::array<bool, StepCount + 1>, total_nodes> visited_state{};
            int32_t cur_node = static_cast<int32_t>(selector_flat_index);
            int32_t mode = -1;

            while (cur_node >= 0)
            {
                const auto u = static_cast<std::size_t>(cur_node);
                const auto mode_slot = static_cast<std::size_t>(mode + 1);
                if (visited_state[u][mode_slot]) break;
                visited_state[u][mode_slot] = true;

                if (u == selector_flat_index)
                {
                    const int32_t s = (mode < 0) ? static_cast<int32_t>(table.start_index) : table.next_step[static_cast<std::size_t>(mode)];
                    if (s < 0) return false;
                    visited_step[static_cast<std::size_t>(s)] = true;
                    cur_node = static_cast<int32_t>(executor_flat_index);
                    mode = s;
                }
                else if (u == executor_flat_index && mode >= 0)
                {
                    const auto m = static_cast<std::size_t>(mode);
                    cur_node = summaries[m].has_cllr
                        ? resolve_cllr_node_index(nodes, static_cast<uint32_t>(sizeof(root_type)), summaries[m].cllr_val)
                        : nodes[u].next_index;
                    if (cur_node == -2) return false;
                }
                else
                {
                    cur_node = nodes[u].next_index;
                    if (cur_node == -2) return false;
                }
            }
            for (std::size_t i = 0; i < StepCount; ++i) {
                if (!visited_step[i]) return false;
            }
            return true;
        }
    }

    template<typename EntryPosition, typename... StepImages>
    static constexpr bool all_dispatch_reachable(
        const root_type& image,
        const descriptor_step_chain<StepImages...>& steps
    )
    {
        if constexpr (!layout_valid) return true;
        else
        {
            using pos_err_t = position_error_t<EntryPosition, root_type>;
            (void)sizeof(trigger_diagnostic<pos_err_t, dependent_true_v<EntryPosition, StepImages...>>);
            if constexpr (!std::is_void_v<pos_err_t>) return true;
            else
            {
                if (!validate_root(image)) return false;
                constexpr std::size_t StepCount = sizeof...(StepImages);
                const auto summaries = summarize_chain_steps(steps);
                const auto table = build_chain_link_table(image, image, summaries);
                if (!table.valid) return false;

                constexpr std::size_t total_nodes = root_total_nodes<root_type>();
                constexpr std::size_t entry_flat_index =
                    root_flat_node_index<EntryPosition, root_type>();
                constexpr std::size_t selector_flat_index =
                    root_flat_node_index<SelectorPosition, root_type>();
                constexpr std::size_t executor_flat_index =
                    root_flat_node_index<ExecutorPosition, root_type>();
                const auto nodes = summarize_root_nodes(image);

                std::array<bool, total_nodes> visited_node{};
                std::array<bool, StepCount> visited_step{};
                std::array<std::array<bool, StepCount + 1>, total_nodes> visited_state{};
                int32_t cur_node = static_cast<int32_t>(entry_flat_index);
                int32_t mode = -1;

                while (cur_node >= 0)
                {
                    const auto u = static_cast<std::size_t>(cur_node);
                    const auto mode_slot = static_cast<std::size_t>(mode + 1);
                    if (visited_state[u][mode_slot]) break;
                    visited_state[u][mode_slot] = true;
                    visited_node[u] = true;

                    if (u == selector_flat_index)
                    {
                        const int32_t s = (mode < 0) ? static_cast<int32_t>(table.start_index) : table.next_step[static_cast<std::size_t>(mode)];
                        if (s < 0) return false;
                        visited_step[static_cast<std::size_t>(s)] = true;
                        cur_node = static_cast<int32_t>(executor_flat_index);
                        mode = s;
                    }
                    else if (u == executor_flat_index && mode >= 0)
                    {
                        const auto m = static_cast<std::size_t>(mode);
                        cur_node = summaries[m].has_cllr
                            ? resolve_cllr_node_index(nodes, static_cast<uint32_t>(sizeof(root_type)), summaries[m].cllr_val)
                            : nodes[u].next_index;
                        if (cur_node == -2) return false;
                    }
                    else
                    {
                        cur_node = nodes[u].next_index;
                        if (cur_node == -2) return false;
                    }
                }
                for (std::size_t i = 0; i < StepCount; ++i) { if (!visited_step[i]) return false; }
                for (std::size_t i = 0; i < total_nodes; ++i) { if (!visited_node[i]) return false; }
                return true;
            }
        }
    }

    template<typename EntryPosition, typename... StepImages>
    static constexpr bool is_acyclic(
        const root_type& image,
        const descriptor_step_chain<StepImages...>& steps
    )
    {
        if constexpr (!layout_valid) return true;
        else
        {
            using pos_err_t = position_error_t<EntryPosition, root_type>;
            (void)sizeof(trigger_diagnostic<pos_err_t, dependent_true_v<EntryPosition, StepImages...>>);
            if constexpr (!std::is_void_v<pos_err_t>) return true;
            else
            {
                if (!validate_root(image)) return false;
                constexpr std::size_t StepCount = sizeof...(StepImages);
                const auto summaries = summarize_chain_steps(steps);
                const auto table = build_chain_link_table(image, image, summaries);
                if (!table.valid) return false;

                constexpr std::size_t total_nodes = root_total_nodes<root_type>();
                constexpr std::size_t entry_flat_index =
                    root_flat_node_index<EntryPosition, root_type>();
                constexpr std::size_t selector_flat_index =
                    root_flat_node_index<SelectorPosition, root_type>();
                constexpr std::size_t executor_flat_index =
                    root_flat_node_index<ExecutorPosition, root_type>();
                const auto nodes = summarize_root_nodes(image);

                std::array<std::array<bool, StepCount + 1>, total_nodes> visited_state{};
                int32_t cur_node = static_cast<int32_t>(entry_flat_index);
                int32_t mode = -1;

                while (cur_node >= 0)
                {
                    const auto u = static_cast<std::size_t>(cur_node);
                    const auto mode_slot = static_cast<std::size_t>(mode + 1);
                    if (visited_state[u][mode_slot]) return false;
                    visited_state[u][mode_slot] = true;

                    if (u == selector_flat_index)
                    {
                        const int32_t s = (mode < 0) ? static_cast<int32_t>(table.start_index) : table.next_step[static_cast<std::size_t>(mode)];
                        if (s < 0) return false;
                        cur_node = static_cast<int32_t>(executor_flat_index);
                        mode = s;
                    }
                    else if (u == executor_flat_index && mode >= 0)
                    {
                        const auto m = static_cast<std::size_t>(mode);
                        cur_node = summaries[m].has_cllr
                            ? resolve_cllr_node_index(nodes, static_cast<uint32_t>(sizeof(root_type)), summaries[m].cllr_val)
                            : nodes[u].next_index;
                        if (cur_node == -2) return false;
                    }
                    else
                    {
                        cur_node = nodes[u].next_index;
                        if (cur_node == -2) return false;
                    }
                }
                return cur_node == -1;
            }
        }
    }

    template<typename EntryPosition, typename... StepImages>
    static constexpr bool validate_no_empty_loops(
        const root_type& image,
        const descriptor_step_chain<StepImages...>& steps
    )
    {
        if constexpr (!layout_valid) return true;
        else
        {
            using pos_err_t = position_error_t<EntryPosition, root_type>;
            (void)sizeof(trigger_diagnostic<pos_err_t, dependent_true_v<EntryPosition, StepImages...>>);
            if constexpr (!std::is_void_v<pos_err_t>) return true;
            else
            {
                if (!validate_root(image)) return false;
                constexpr std::size_t StepCount = sizeof...(StepImages);
                const auto summaries = summarize_chain_steps(steps);
                const auto table = build_chain_link_table(image, image, summaries);
                if (!table.valid) return false;

                constexpr std::size_t total_nodes = root_total_nodes<root_type>();
                constexpr std::size_t entry_flat_index =
                    root_flat_node_index<EntryPosition, root_type>();
                constexpr std::size_t selector_flat_index =
                    root_flat_node_index<SelectorPosition, root_type>();
                constexpr std::size_t executor_flat_index =
                    root_flat_node_index<ExecutorPosition, root_type>();
                const auto nodes = summarize_root_nodes(image);

                std::array<std::array<std::array<int32_t, 2>, StepCount + 1>, total_nodes> seen_transfers{};
                for (std::size_t n = 0; n < total_nodes; ++n)
                    for (std::size_t m = 0; m <= StepCount; ++m)
                        seen_transfers[n][m][0] = seen_transfers[n][m][1] = -1;

                int32_t cur_node = static_cast<int32_t>(entry_flat_index);
                int32_t mode = -1;
                bool bndt_nonzero = false;
                int32_t total_transfers = 0;

                while (cur_node >= 0)
                {
                    const auto u = static_cast<std::size_t>(cur_node);
                    const auto mode_slot = static_cast<std::size_t>(mode + 1);

                    if (u == selector_flat_index)
                    {
                        bndt_nonzero = true;
                    }
                    else if (u == executor_flat_index && mode >= 0)
                    {
                        const auto m = static_cast<std::size_t>(mode);
                        if (summaries[m].has_cbr1)
                        {
                            bndt_nonzero = ((summaries[m].cbr1_val & 0xFFFFUL) != 0);
                        }
                    }
                    else if (nodes[u].has_cbr1_reg)
                    {
                        bndt_nonzero = ((nodes[u].cbr1_val & 0xFFFFUL) != 0);
                    }

                    const std::size_t b_idx = bndt_nonzero ? 1U : 0U;
                    if (seen_transfers[u][mode_slot][b_idx] >= 0)
                    {
                        return total_transfers > seen_transfers[u][mode_slot][b_idx];
                    }
                    seen_transfers[u][mode_slot][b_idx] = total_transfers;
                    if (bndt_nonzero) ++total_transfers;

                    if (u == selector_flat_index)
                    {
                        const int32_t s = (mode < 0) ? static_cast<int32_t>(table.start_index) : table.next_step[static_cast<std::size_t>(mode)];
                        if (s < 0) return false;
                        cur_node = static_cast<int32_t>(executor_flat_index);
                        mode = s;
                    }
                    else if (u == executor_flat_index && mode >= 0)
                    {
                        const auto m = static_cast<std::size_t>(mode);
                        cur_node = summaries[m].has_cllr
                            ? resolve_cllr_node_index(nodes, static_cast<uint32_t>(sizeof(root_type)), summaries[m].cllr_val)
                            : nodes[u].next_index;
                        if (cur_node == -2) return false;
                    }
                    else
                    {
                        cur_node = nodes[u].next_index;
                        if (cur_node == -2) return false;
                    }
                }
                return cur_node == -1;
            }
        }
    }
};

} // namespace gpdma::detail
