#pragma once

#include <cstddef>
#include <type_traits>

namespace gpdma::detail
{

template<typename Err, bool Dependent = true>
struct trigger_diagnostic : Err
{
};

template<bool Dependent>
struct trigger_diagnostic<void, Dependent>
{
};

template<bool Ok = false>
struct finalized_group_immutable_error
{
    static_assert(
        Ok,
        "finalized_lli_group cannot be modified, wired, appended, instantiated, or finalized again"
    );
};

template<typename Item, bool Ok = false>
struct invalid_group_build_item_error
{
    static_assert(
        Ok,
        "make_lli_group arguments must be lli_list, unfinalized lli_group, jump, or end_node"
    );
};

template<typename Item, bool Ok = false>
struct invalid_append_wiring_rule_error
{
    static_assert(
        Ok,
        "append_lli_group trailing arguments must be jump or end_node wiring rules"
    );
};

template<bool Ok = false>
struct empty_lli_group_build_error
{
    static_assert(
        Ok,
        "make_lli_group requires at least one lli_list or unfinalized lli_group"
    );
};

template<typename Chain, bool Ok = false>
struct invalid_lli_chain_error
{
    static_assert(
        Ok,
        "make_list argument must be an LLI chain created by make_lli(...)"
    );
};

template<typename GroupTag, typename ListTag, bool Ok = false>
struct duplicate_group_list_tag_error
{
    static_assert(Ok, "GroupTag/ListTag pair must be unique in one ROOT");
};

template<typename Rule, typename BadPosition, bool Ok = false>
struct invalid_wiring_position_error
{
    static_assert(Ok, "Wiring rule target position must exist in one ROOT");
};

template<typename FirstRule, typename SecondRule, bool Ok = false>
struct conflicting_wiring_rules_error
{
    static_assert(
        Ok,
        "Conflicting wiring rules target the same source node in one group call"
    );
};

template<bool Ok = false>
struct non_standard_layout_group_error
{
    static_assert(Ok, "LLI group must have a standard memory layout");
};

template<std::size_t ByteSize, bool Ok = false>
struct oversized_lli_group_error
{
    static_assert(Ok, "LLI group must fit within the 16-bit CLLR.LA offset range");
};

template<typename Position, bool Ok = false>
struct invalid_node_position_type_error
{
    static_assert(Ok, "Position type must be node_at, list_entry, or list_tail");
};

template<typename GroupTag, typename ListTag, bool Ok = false>
struct missing_list_position_error
{
    static_assert(Ok, "Specified GroupTag/ListTag does not exist in ROOT");
};

template<typename Position, std::size_t NodeCount, bool Ok = false>
struct node_index_out_of_range_error
{
    static_assert(Ok, "Specified NodeIndex is out of range for target List in ROOT");
};

template<std::size_t ChainIndex, std::size_t ChainCount, bool Ok = false>
struct chain_index_out_of_range_error
{
    static_assert(Ok, "Specified ChainIndex is out of range in ROOT");
};

template<typename Root, bool Ok = false>
struct invalid_lli_root_error
{
    static_assert(Ok, "Argument must be a non-empty lli_group or finalized_lli_group");
};

template<bool Ok = false>
struct unfinalized_load_lli_error
{
    static_assert(
        Ok,
        "load_lli requires a finalized_lli_group; call finalize_lli_group first"
    );
};

template<bool Ok = false>
struct unfinalized_dispatch_root_error
{
    static_assert(
        Ok,
        "descriptor_dispatch_layout requires a finalized_lli_group; call finalize_lli_group first"
    );
};

template<typename ExecutorImage, bool Ok = false>
struct missing_dispatch_root_arg_error
{
    static_assert(
        Ok,
        "descriptor_dispatch_layout<Selector, Executor, ROOT> requires a finalized_lli_group as the 3rd argument"
    );
};

template<typename SelectorLLI, bool Ok = false>
struct invalid_selector_lli_error
{
    static_assert(
        Ok,
        "Selector node must be LLI_BSD_t, LLI_1BSD_t, LLI_2BSD_t, or LLI_12BSD_t"
    );
};

template<typename SelectorPosition, typename ExecutorPosition, bool Ok = false>
struct non_adjacent_descriptor_nodes_error
{
    static_assert(
        Ok,
        "Executor node must be placed immediately after Selector node in ROOT"
    );
};

template<typename ExecutorImage, bool Ok = false>
struct invalid_executor_image_type_error
{
    static_assert(
        Ok,
        "ExecutorImage must be a valid DESC_*_t or LLI_*_t layout type"
    );
};

template<typename ExecutorImage, typename ExecutorLLI, bool Ok = false>
struct mismatched_executor_image_error
{
    static_assert(
        Ok,
        "ExecutorImage registers must match Executor LLI node in ROOT"
    );
};

template<typename ExecutorImage, bool Ok = false>
struct oversized_descriptor_step_error
{
    static_assert(Ok, "descriptor_step size must be a 4-byte multiple within 64KB");
};

template<std::size_t StartIndex, std::size_t StepCount, bool Ok = false>
struct start_index_out_of_range_error
{
    static_assert(Ok, "start_at<Index> must be less than descriptor step count");
};

template<bool Ok = false>
struct invalid_variable_step_chain_error
{
    static_assert(Ok, "Variable descriptor step chain is incompatible with Selector/Executor layout or prefix");
};

template<typename...>
inline constexpr bool dependent_true_v = true;

template<typename ErrA, typename ErrB>
using first_error_t = std::conditional_t<!std::is_void_v<ErrA>, ErrA, ErrB>;

struct fallback_group_tag
{
};

struct fallback_list_tag
{
};

} // namespace gpdma::detail
