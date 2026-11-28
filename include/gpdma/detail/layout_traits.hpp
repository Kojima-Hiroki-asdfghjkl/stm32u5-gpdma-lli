#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>

#include "gpdma/registers.hpp"

namespace gpdma::detail
{

// LLIのメンバーがGPDMAのレジスタ順と32ビット幅に並んでいるか検査する。
template<typename T>
consteval bool valid_lli_layout_impl()
{
    if constexpr (
        !std::is_standard_layout_v<T> ||
        !requires(T value) {
            { value.CLLR } -> std::convertible_to<uint32_t>;
        }
    )
    {
        return false;
    }
    else
    {
        std::size_t expected_offset = 0;

        if constexpr (has_ctr1<T>::value)
        {
            if (offsetof(T, CTR1) != expected_offset ||
                sizeof(decltype(T::CTR1)) != sizeof(uint32_t))
                return false;
            expected_offset += sizeof(uint32_t);
        }

        if constexpr (has_ctr2<T>::value)
        {
            if (offsetof(T, CTR2) != expected_offset ||
                sizeof(decltype(T::CTR2)) != sizeof(uint32_t))
                return false;
            expected_offset += sizeof(uint32_t);
        }

        if constexpr (has_cbr1<T>::value)
        {
            if (offsetof(T, CBR1) != expected_offset ||
                sizeof(decltype(T::CBR1)) != sizeof(uint32_t))
                return false;
            expected_offset += sizeof(uint32_t);
        }

        if constexpr (has_csar<T>::value)
        {
            if (offsetof(T, CSAR) != expected_offset ||
                sizeof(decltype(T::CSAR)) != sizeof(uint32_t))
                return false;
            expected_offset += sizeof(uint32_t);
        }

        if constexpr (has_cdar<T>::value)
        {
            if (offsetof(T, CDAR) != expected_offset ||
                sizeof(decltype(T::CDAR)) != sizeof(uint32_t))
                return false;
            expected_offset += sizeof(uint32_t);
        }

        if constexpr (has_ctr3<T>::value)
        {
            if (offsetof(T, CTR3) != expected_offset ||
                sizeof(decltype(T::CTR3)) != sizeof(uint32_t))
                return false;
            expected_offset += sizeof(uint32_t);
        }

        if constexpr (has_cbr2<T>::value)
        {
            if (offsetof(T, CBR2) != expected_offset ||
                sizeof(decltype(T::CBR2)) != sizeof(uint32_t))
                return false;
            expected_offset += sizeof(uint32_t);
        }

        return
            alignof(T) == alignof(uint32_t) &&
            offsetof(T, CLLR) == expected_offset &&
            sizeof(decltype(T::CLLR)) == sizeof(uint32_t) &&
            sizeof(T) == expected_offset + sizeof(uint32_t);
    }
}

template<typename T>
constexpr uint32_t _calcCLLR()
{
    uint32_t flags = GPDMA_Flag::ULL;

    if constexpr (has_ctr1<T>::value) flags |= GPDMA_Flag::UT1;
    if constexpr (has_ctr2<T>::value) flags |= GPDMA_Flag::UT2;
    if constexpr (has_cbr1<T>::value) flags |= GPDMA_Flag::UB1;
    if constexpr (has_csar<T>::value) flags |= GPDMA_Flag::USA;
    if constexpr (has_cdar<T>::value) flags |= GPDMA_Flag::UDA;
    if constexpr (has_ctr3<T>::value) flags |= GPDMA_Flag::UT3;
    if constexpr (has_cbr2<T>::value) flags |= GPDMA_Flag::UB2;

    return flags;
}

// DESCのメンバーがGPDMAのレジスタ順（CLLRなし）と32ビット幅に並んでいるか検査する。
template<typename T>
consteval bool valid_desc_layout_impl()
{
    if constexpr (
        !std::is_standard_layout_v<T> ||
        has_cllr<T>::value
    )
    {
        return false;
    }
    else
    {
        std::size_t expected_offset = 0;

        if constexpr (has_ctr1<T>::value)
        {
            if (offsetof(T, CTR1) != expected_offset ||
                sizeof(decltype(T::CTR1)) != sizeof(uint32_t))
                return false;
            expected_offset += sizeof(uint32_t);
        }

        if constexpr (has_ctr2<T>::value)
        {
            if (offsetof(T, CTR2) != expected_offset ||
                sizeof(decltype(T::CTR2)) != sizeof(uint32_t))
                return false;
            expected_offset += sizeof(uint32_t);
        }

        if constexpr (has_cbr1<T>::value)
        {
            if (offsetof(T, CBR1) != expected_offset ||
                sizeof(decltype(T::CBR1)) != sizeof(uint32_t))
                return false;
            expected_offset += sizeof(uint32_t);
        }

        if constexpr (has_csar<T>::value)
        {
            if (offsetof(T, CSAR) != expected_offset ||
                sizeof(decltype(T::CSAR)) != sizeof(uint32_t))
                return false;
            expected_offset += sizeof(uint32_t);
        }

        if constexpr (has_cdar<T>::value)
        {
            if (offsetof(T, CDAR) != expected_offset ||
                sizeof(decltype(T::CDAR)) != sizeof(uint32_t))
                return false;
            expected_offset += sizeof(uint32_t);
        }

        if constexpr (has_ctr3<T>::value)
        {
            if (offsetof(T, CTR3) != expected_offset ||
                sizeof(decltype(T::CTR3)) != sizeof(uint32_t))
                return false;
            expected_offset += sizeof(uint32_t);
        }

        if constexpr (has_cbr2<T>::value)
        {
            if (offsetof(T, CBR2) != expected_offset ||
                sizeof(decltype(T::CBR2)) != sizeof(uint32_t))
                return false;
            expected_offset += sizeof(uint32_t);
        }

        return
            alignof(T) == alignof(uint32_t) &&
            expected_offset > 0 &&
            sizeof(T) == expected_offset;
    }
}

namespace lli_reg_bit
{
    constexpr uint8_t CTR1 = (1U << 0);
    constexpr uint8_t CTR2 = (1U << 1);
    constexpr uint8_t CBR1 = (1U << 2);
    constexpr uint8_t CSAR = (1U << 3);
    constexpr uint8_t CDAR = (1U << 4);
    constexpr uint8_t CTR3 = (1U << 5);
    constexpr uint8_t CBR2 = (1U << 6);
    constexpr uint8_t REQUIRED_1D = CTR1 | CTR2 | CBR1 | CSAR | CDAR;
}

template<typename T>
consteval uint8_t lli_register_mask()
{
    uint8_t mask = 0;
    if constexpr (has_ctr1<T>::value) mask |= lli_reg_bit::CTR1;
    if constexpr (has_ctr2<T>::value) mask |= lli_reg_bit::CTR2;
    if constexpr (has_cbr1<T>::value) mask |= lli_reg_bit::CBR1;
    if constexpr (has_csar<T>::value) mask |= lli_reg_bit::CSAR;
    if constexpr (has_cdar<T>::value) mask |= lli_reg_bit::CDAR;
    if constexpr (has_ctr3<T>::value) mask |= lli_reg_bit::CTR3;
    if constexpr (has_cbr2<T>::value) mask |= lli_reg_bit::CBR2;
    return mask;
}

template<typename T>
inline constexpr uint8_t lli_reg_mask_v =
    (has_ctr1<T>::value ? (1U << 0) : 0U) |
    (has_ctr2<T>::value ? (1U << 1) : 0U) |
    (has_cbr1<T>::value ? (1U << 2) : 0U) |
    (has_csar<T>::value ? (1U << 3) : 0U) |
    (has_cdar<T>::value ? (1U << 4) : 0U) |
    (has_ctr3<T>::value ? (1U << 5) : 0U) |
    (has_cbr2<T>::value ? (1U << 6) : 0U);

constexpr uint8_t cllr_to_reg_mask(uint32_t cllr)
{
    return
        (((cllr & GPDMA_Flag::UT1) != 0) ? (1U << 0) : 0U) |
        (((cllr & GPDMA_Flag::UT2) != 0) ? (1U << 1) : 0U) |
        (((cllr & GPDMA_Flag::UB1) != 0) ? (1U << 2) : 0U) |
        (((cllr & GPDMA_Flag::USA) != 0) ? (1U << 3) : 0U) |
        (((cllr & GPDMA_Flag::UDA) != 0) ? (1U << 4) : 0U) |
        (((cllr & GPDMA_Flag::UT3) != 0) ? (1U << 5) : 0U) |
        (((cllr & GPDMA_Flag::UB2) != 0) ? (1U << 6) : 0U);
}

constexpr bool desc_is_prefix_of_mask(uint8_t desc_mask, uint8_t target_mask)
{
    if (desc_mask == 0 || (desc_mask & ~target_mask) != 0)
    {
        return false;
    }

    uint8_t last_bit = 0;
    for (uint8_t b = 0; b < 7; ++b)
    {
        if ((desc_mask & (1U << b)) != 0)
        {
            last_bit = b;
        }
    }

    const uint8_t prefix_mask = static_cast<uint8_t>((1U << (last_bit + 1U)) - 1U);
    return (desc_mask & prefix_mask) == (target_mask & prefix_mask);
}

constexpr uint32_t CBR1_2D_MASK = 0xF7FF'0000UL;

template<typename T>
constexpr bool valid_gpdma_register_settings(const T& item)
{
    if constexpr (has_ctr1<T>::value)
    {
        const uint32_t sdw_log2 = item.CTR1 & 0x3UL;
        const uint32_t ddw_log2 = (item.CTR1 >> 16) & 0x3UL;
        if (sdw_log2 == 3UL || ddw_log2 == 3UL)
        {
            return false; // 64-bit幅は予約値（USEF）
        }
        if (((item.CTR1 & 0x0000'2000UL) != 0) && (sdw_log2 == 0))
        {
            return false; // バイト幅ソースでのSBXはUSEF
        }
        if (((item.CTR1 & 0x0400'0000UL) != 0) && (ddw_log2 == 0))
        {
            return false; // バイト幅デスティネーションでのDBXはUSEF
        }
        if (((item.CTR1 & 0x0800'0000UL) != 0) && (ddw_log2 != 2UL))
        {
            return false; // 非ワード幅デスティネーションでのDHXはUSEF
        }
    }

    if constexpr (has_cbr1<T>::value)
    {
        if ((item.CBR1 & 0x0800'0000UL) != 0)
        {
            return false; // CBR1予約ビット27
        }
    }

    if constexpr (has_ctr1<T>::value && has_cbr1<T>::value)
    {
        const uint32_t bndt = item.CBR1 & 0xFFFFUL;
        const uint32_t src_width = 1UL << (item.CTR1 & 0x3UL);
        if ((bndt % src_width) != 0)
        {
            return false; // BNDTがソースデータ幅の整数倍でない（USEF）
        }
    }

    return true;
}

} // namespace gpdma::detail
