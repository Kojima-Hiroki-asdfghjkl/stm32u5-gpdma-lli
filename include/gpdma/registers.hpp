#pragma once

#include <cstdint>
#include <type_traits>

#include "gpdma/lli_t.hpp"

namespace gpdma
{

// CLLRの各レジスタ更新フラグ
namespace GPDMA_Flag
{
    constexpr uint32_t ULL = (1UL << 16);

    constexpr uint32_t UDA = (1UL << 27);
    constexpr uint32_t USA = (1UL << 28);
    constexpr uint32_t UB1 = (1UL << 29);
    constexpr uint32_t UT2 = (1UL << 30);
    constexpr uint32_t UT1 = (1UL << 31);

    constexpr uint32_t UT3 = (1UL << 26);
    constexpr uint32_t UB2 = (1UL << 25);
}

// LLI型が各レジスタを持つか判定する

template<typename, typename = std::void_t<>>
struct has_ctr1 : std::false_type {};
template<typename T>
struct has_ctr1<T, std::void_t<decltype(T::CTR1)>> : std::true_type {};

template<typename, typename = std::void_t<>>
struct has_ctr2 : std::false_type {};
template<typename T>
struct has_ctr2<T, std::void_t<decltype(T::CTR2)>> : std::true_type {};

template<typename, typename = std::void_t<>>
struct has_cbr1 : std::false_type {};
template<typename T>
struct has_cbr1<T, std::void_t<decltype(T::CBR1)>> : std::true_type {};

template<typename, typename = std::void_t<>>
struct has_csar : std::false_type {};
template<typename T>
struct has_csar<T, std::void_t<decltype(T::CSAR)>> : std::true_type {};

template<typename, typename = std::void_t<>>
struct has_cdar : std::false_type {};
template<typename T>
struct has_cdar<T, std::void_t<decltype(T::CDAR)>> : std::true_type {};

template<typename, typename = std::void_t<>>
struct has_ctr3 : std::false_type {};
template<typename T>
struct has_ctr3<T, std::void_t<decltype(T::CTR3)>> : std::true_type {};

template<typename, typename = std::void_t<>>
struct has_cbr2 : std::false_type {};
template<typename T>
struct has_cbr2<T, std::void_t<decltype(T::CBR2)>> : std::true_type {};

template<typename, typename = std::void_t<>>
struct has_cllr : std::false_type {};
template<typename T>
struct has_cllr<T, std::void_t<decltype(T::CLLR)>> : std::true_type {};

} // namespace gpdma
