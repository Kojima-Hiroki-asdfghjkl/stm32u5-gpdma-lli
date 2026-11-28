#pragma once

#include <cstddef>

namespace gpdma::detail
{

template<template<typename> class StepWrapper, typename... StepImages>
struct step_chain_nodes;

template<template<typename> class StepWrapper, typename HeadImage>
struct step_chain_nodes<StepWrapper, HeadImage>
{
    StepWrapper<HeadImage> current;

    template<std::size_t Index>
    constexpr auto& at() noexcept
    {
        static_assert(Index == 0);
        return current;
    }

    template<std::size_t Index>
    constexpr const auto& at() const noexcept
    {
        static_assert(Index == 0);
        return current;
    }
};

template<
    template<typename> class StepWrapper,
    typename HeadImage,
    typename NextImage,
    typename... TailImages
>
struct step_chain_nodes<StepWrapper, HeadImage, NextImage, TailImages...>
{
    StepWrapper<HeadImage> current;
    step_chain_nodes<StepWrapper, NextImage, TailImages...> next;

    template<std::size_t Index>
    constexpr auto& at() noexcept
    {
        if constexpr (Index == 0)
        {
            return current;
        }
        else
        {
            return next.template at<Index - 1>();
        }
    }

    template<std::size_t Index>
    constexpr const auto& at() const noexcept
    {
        if constexpr (Index == 0)
        {
            return current;
        }
        else
        {
            return next.template at<Index - 1>();
        }
    }
};

template<typename... StepImages>
struct step_image_pack;

template<typename HeadImage>
struct step_image_pack<HeadImage>
{
    HeadImage head;

    template<std::size_t Index>
    constexpr const auto& at() const noexcept
    {
        static_assert(Index == 0);
        return head;
    }
};

template<typename HeadImage, typename NextImage, typename... TailImages>
struct step_image_pack<HeadImage, NextImage, TailImages...>
{
    HeadImage head;
    step_image_pack<NextImage, TailImages...> tail;

    template<std::size_t Index>
    constexpr const auto& at() const noexcept
    {
        if constexpr (Index == 0)
        {
            return head;
        }
        else
        {
            return tail.template at<Index - 1>();
        }
    }
};

} // namespace gpdma::detail
