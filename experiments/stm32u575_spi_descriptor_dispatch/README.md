# STM32U575 Static GPDMA Descriptor Dispatch

[English](#english) | [日本語](#日本語)

> **Status: v2.0.0-beta.4 public release record**
>
> This README is the canonical source for public information about the current
> v2.0.0-beta.4 release state, supported behavior, validation results, known
> limitations, and remaining release work. The usage guides explain how to use
> the API, the design-decision document preserves detailed rationale, and the
> development-status document is frozen as the beta.2 development snapshot.
>
> beta.4 generalizes the descriptor dispatcher (3-argument
> `descriptor_dispatch_layout`, Mode A fixed-slot & Mode B variable-size
> packed chains, `make_dispatch_pair()`, all 4 1D Selectors, and all 127
> `DESC_*` / 128 `LLI_*` Executors), adds `CSAR_pointer` / `CDAR_pointer`
> static relocation unions, unifies topology construction under `consteval`
> (removing runtime `__builtin_trap()`), introduces the `validate_chain()` /
> `validate_dispatcher()` static validation suite, organizes public APIs into
> `namespace gpdma`, and splits the library into `Inc/gpdma_lli.hpp` +
> `Inc/gpdma/` (`detail/` included).

---

# English

## Overview

This example demonstrates a self-modifying STM32U575 GPDMA linked-list
sequence using the v2.0.0-beta.4 library model.

After the CPU prepares the channel register file, loads the named entry point,
and enables GPDMA1 Channel 0, GPDMA executes two instantiated `GpioDSequence`
pulses (`Instance1` → `Instance2`) and then repeatedly performs the SPI
descriptor-dispatch loop without further CPU descriptor selection:

1. Reads one descriptor from a Flash `.rodata` descriptor ring.
2. Rewrites the selector state for the next descriptor.
3. Rewrites the executor node with the selected SPI transfer.
4. Executes the SPI transfer.
5. Disables SPI after the transfer completes.
6. Updates the GPIO control signal.
7. Returns to the selector and repeats.

The descriptor sequence reproduced during hardware testing is unchanged from
alpha.1 and beta.3:

| Descriptor | Source offset | Length | Observed MOSI data |
|---:|---:|---:|---|
| 0 | `DUMMY + 10` | 10 bytes | `10-19` |
| 1 | `DUMMY + 0` | 10 bytes | `0-9` |
| 2 | `DUMMY + 40` | 10 bytes | `40-49` |
| 3 | `DUMMY + 12` | 10 bytes | `12-21` |

After descriptor 3, the ring returns to descriptor 0.

## What changed in beta.4

### 1. Generalized Descriptor Dispatcher (3-arg layout, Mode A & Mode B, `make_dispatch_pair`)

- **3-argument `descriptor_dispatch_layout`**:
  - Unified `descriptor_dispatch_layout<SelectorPosition, ExecutorPosition, ROOT>`
    to the 3-argument form (removed the 4-argument form); `ExecutorImage` is
    deduced per `make_step()` / `initialize_selector()` call or specified via
    `step_for<ExecutorImage>`.
- **`make_dispatch_pair()`**:
  - Added `make_dispatch_pair<ExecutorLLI>(selector)` and
    `make_dispatch_pair(selector, initial_executor)` to build adjacent
    Selector + Executor pairs without manual boilerplate.
- **Expanded Selector & Executor support**:
  - Supported all 4 1D Selector types (`LLI_12BSD_t`, `LLI_1BSD_t`,
    `LLI_2BSD_t`, `LLI_BSD_t`). `selector.CBR1` and `selector.CLLR` are
    derived automatically; `CTR1` / `CTR2` validate only hardware-mandatory
    bits (`SINC=1`, `DINC=1`, Word width, `PAM==0`, `PFREQ==0`,
    `TRIGPOL!=0b11`), allowing hardware-triggered Selectors (`SWREQ=0`) as
    well as software-triggered ones.
  - Supported all 127 `DESC_*` types (excluding empty `DESC__t`) and all 128
    `LLI_*` types (including `CLLR`-based dynamic branching) as Executor images.
- **Mode A (fixed-slot array, 12B header)** & **Mode B (variable-size packed chain, 16B header)**:
  - **Mode A**: `descriptor_step<ExecutorImage>` (`CSAR`/`CDAR`/`CLLR` header)
    with C arrays or `std::array`, `make_step()`, `make_step_ring()`,
    `make_steps()`, and prefix-shortened `DESC_*` support.
  - **Mode B**: `variable_descriptor_step<ExecutorImage>` and
    `descriptor_step_chain<StepImages...>` (`CBR1`/`CSAR`/`CDAR`/`CLLR` header)
    for heterogeneous packed steps via `plan_step_ring()`, `plan_steps()`,
    `make_step_ring()`, `make_steps()`, and runtime `set_next<From, To>()` /
    `set_end<Idx>()`.
  - Added runtime-index `connect_selector(root, steps, start_index)` for both
    Mode A and Mode B.

### 2. Static relocation pointer unions & `GPDMA_Flag` fix

- Added anonymous `CSAR_pointer` / `CDAR_pointer` union members to
  `LLI_Static_t`, `LLI_Static_2D_t`, and all `LLI_*` / `DESC_*` structs that
  contain `CSAR` or `CDAR`, enabling `constexpr` / `constinit` address
  embedding via ELF relocations without `reinterpret_cast`.
- Fixed `GPDMA_Flag::UT3` (`0x0400'0000`, bit 26) and `GPDMA_Flag::UB2`
  (`0x0200'0000`, bit 25) to match RM0456 / `stm32u575xx.h`.

### 3. `consteval` topology construction & pinpoint diagnostics (`__builtin_trap()` removed)

- Unified topology-building APIs (`make_lli()`, `make_list()`, `end_list()`,
  `make_lli_group()`, `append_lli_group()`, `instantiate()`,
  `finalize_lli_group()`, `make_dispatch_pair()`) to `consteval`, completely
  removing runtime `__builtin_trap()` paths.
- Added same-call source-node wiring conflict `static_assert` detection in
  `make_lli_group()` / `append_lli_group()` (while preserving outer-overrides-inner
  composition).
- Improved compile-time diagnostics with pinpoint `static_assert` messages and
  public concepts (`MutableLliGroup`, `FinalizedLliGroup`, `GroupBuildItem`,
  `ValidDescriptorDispatchLayout`).

### 4. Static validation API suite (`validate_chain` / `validate_dispatcher`)

- Added composite entry points:
  - `validate_chain<Entry>(root)`
  - `validate_dispatcher<Entry, DispatchLayout>(image, execution_root, steps)` / `(root, steps)`
- Added granular `constexpr` checks:
  - **Core safety**: `validate_root()`, `validate_dispatch()` (including
    rejection of `next == nullptr` loops back to Selector and effective
    `BNDT > 0` without `CSAR`+`CDAR`).
  - **Initialization & register protection**: `validate_entry_init()`,
    `validate_selector_preserved()`, `validate_node_settings()`,
    `validate_step_settings()`, `uses_2d_registers()`.
  - **Graph structure**: `all_nodes_reachable()`, `all_steps_reachable()`,
    `all_dispatch_reachable()`, `is_acyclic()`, `validate_no_empty_loops()`.

### 5. `namespace gpdma` & modular header split

- Organized all public types, concepts, and functions into `namespace gpdma`,
  with internal helpers isolated in `namespace gpdma::detail`.
- Split the library into the umbrella header `Inc/gpdma_lli.hpp` plus 17
  modular headers:
  - Public modules (`Inc/gpdma/`): `lli_t.hpp` (replacing `Inc/gpdma_lli_t.hpp`),
    `registers.hpp`, `chain.hpp`, `types.hpp`, `group.hpp`, `validation.hpp`,
    `step.hpp`, `dispatch.hpp`, `loader.hpp`.
  - Internal implementation (`Inc/gpdma/detail/`): `diagnostics.hpp`,
    `layout_traits.hpp`, `step_nodes.hpp`, `group_meta.hpp`, `group_wiring.hpp`,
    `validation_impl.hpp`, `dispatch_meta.hpp`, `dispatch_impl.hpp`.

## Build-time example (`Src/user_main.cpp`)

```cpp
constexpr auto DESC_SEL_EXE = gpdma::make_dispatch_pair<gpdma::LLI_12BSD_t>(
    gpdma::LLI_12BSD_t{
        .CTR1 = 0x000A'400A,
        .CTR2 = 0x0000'0200
    }
);

namespace SpiGpioSequence
{
    using namespace gpdma;

    struct Group;
    struct Initial;
    struct LoopSetup;
    struct Dispatch;
    struct Finish;

    using Entry = list_entry<Group, Initial>;
    using DispatchSelector = list_entry<Group, Dispatch>;
    using DispatchExecutor = list_tail<Group, Dispatch>;

    constexpr auto group = make_lli_group(
        make_list<Group, Initial>(...),
        make_list<Group, LoopSetup>(...),
        make_list<Group, Dispatch>(DESC_SEL_EXE),
        make_list<Group, Finish>(...),
        jump<list_tail<Group, Initial>, DispatchSelector>{},
        jump<list_tail<Group, Finish>, list_entry<Group, LoopSetup>>{}
    );
}

constexpr auto SPI_GPIO_ROOT = gpdma::finalize_lli_group(
    gpdma::append_lli_group(
        GpioDSequence::group,
        SpiGpioSequence::group,
        gpdma::jump<GpioDSequence::Exit, SpiGpioSequence::Entry>{}
    )
);

static_assert(gpdma::validate_chain<GpioDSequence::Entry>(SPI_GPIO_ROOT));
static_assert(gpdma::validate_node_settings(SPI_GPIO_ROOT));
static_assert(gpdma::all_nodes_reachable<GpioDSequence::Entry>(SPI_GPIO_ROOT));
static_assert(!gpdma::uses_2d_registers(SPI_GPIO_ROOT));
static_assert(gpdma::is_finalized_lli_group_v<decltype(SPI_GPIO_ROOT)>);

using root_t = std::remove_cv_t<decltype(SPI_GPIO_ROOT)>;
using descriptor_dispatch_t = gpdma::descriptor_dispatch_layout<
    SpiGpioSequence::DispatchSelector,
    SpiGpioSequence::DispatchExecutor,
    root_t
>;

extern root_t SPI_GPIO_EXECUTION_ROOT;

constexpr descriptor_step_t descList[4] = {
    descriptor_dispatch_t::make_step(&descList[1], SPI_GPIO_EXECUTION_ROOT, test_spi_dat1),
    descriptor_dispatch_t::make_step(&descList[2], SPI_GPIO_EXECUTION_ROOT, test_spi_dat2),
    descriptor_dispatch_t::make_step(&descList[3], SPI_GPIO_EXECUTION_ROOT, test_spi_dat3),
    descriptor_dispatch_t::make_step(&descList[0], SPI_GPIO_EXECUTION_ROOT, test_spi_dat4)
};

constexpr auto make_execution_root_image()
{
    auto root = SPI_GPIO_ROOT;
    descriptor_dispatch_t::initialize_selector(
        root, SPI_GPIO_EXECUTION_ROOT, descList, gpdma::start_at<0>{}
    );
    return root;
}

static_assert(gpdma::validate_dispatcher<GpioDSequence::Entry, descriptor_dispatch_t>(
    make_execution_root_image(),
    SPI_GPIO_EXECUTION_ROOT,
    descList
));
static_assert(!gpdma::uses_2d_registers(descList));

[[gnu::used]]
[[gnu::section(".SRAM2")]]
constinit root_t SPI_GPIO_EXECUTION_ROOT = make_execution_root_image();
```

## beta.4 validation status

- **Compile tests (`ctest --test-dir build/Debug`)**: **37/37 passed**
  (with `-Wall -Wextra`), covering topology composition, `finalize_lli_group()`,
  wiring conflict detection, 3-arg `descriptor_dispatch_layout`, Mode A / Mode B
  (`descriptor_step_chain`, `make_step_ring`, `plan_step_ring`, `set_next`,
  `set_end`), `make_dispatch_pair()`, `validate_chain()`, `validate_dispatcher()`,
  all opt-in checks, and pinpoint negative diagnostics.
- **Modular header check**: Standalone `-fsyntax-only` verified across all 18
  headers (`Inc/gpdma_lli.hpp`, `Inc/gpdma/*.hpp`, `Inc/gpdma/detail/*.hpp`).
- **Optimization & LTO Builds**: Verified across `Debug`, `Os`, `O2-LTO`,
  `O3-LTO`, and `Os-LTO`, confirming:
  - `.SRAM2` = **280 B** (`0x000118` at `0x20030000`, `SPI_GPIO_EXECUTION_ROOT`)
  - `descList` = **128 B** (`0x80` in Flash `.rodata`)
  - Zero `LOAD segment with RWX permissions` warnings (`LOAD` flags: `R E` / `RW`)
  - **Zero `_GLOBAL__sub_I_*` dynamic initializers** via `arm-none-eabi-nm`
- **Hardware validation (STM32U575)**:
  - Verified full execution of two GPIOD toggles followed by continuous SPI
    descriptor-dispatch transfers, including cold boot from Flash, using the
    `consteval`-unified and modularized headers.

## Hardware & runtime integration notes

- **SRAM2 execution image & startup copy**: The writable execution ROOT
  (`SPI_GPIO_EXECUTION_ROOT`) is placed in `.SRAM2` (`> SRAM2 AT > ROM`), and
  `Reset_Handler` copies `__sram2_load__` to `__sram2_start__ .. __sram2_end__`
  immediately after `SystemInit()` and before `.data`/`.bss` initialization.
- **Flash `.rodata` descriptor ring**: `descList` is declared `constexpr` in
  Flash `.rodata`, linked via static ELF relocations without runtime
  initialization while remaining directly usable in `constexpr` static checks.
- **Runtime update safety**: Topology construction is `consteval`-only. At
  runtime, update data/control registers (`CSAR`, `CDAR`, `CBR1.BNDT`, `CTR2`,
  etc.) on SRAM2 `EXECUTION_ROOT` / RAM steps while GPDMA is stopped (without
  corrupting `CLLR` or `UB1`/`UB2`), or switch pre-defined links via
  `connect_selector()`, `start_cllr<Pos>(root)`, and Mode B `set_next()` /
  `set_end()`.
- **Null LLI0 before `load_lli()`**: `CCR.RESET` does not clear `CBR1`, `CSAR`,
  or `CDAR`. Set `CBR1 = 0` explicitly before `load_lli()` and enabling `CCR.EN`.
- **Hardware setup in `Src/user_main.cpp`**: STM32U575 (80 MHz, HSI16 for SPI1),
  GPDMA1 Channel 0, SPI1 unidirectional TX (`PA5` SCK, `PA7` MOSI), `PC6`
  control output, `PD11` GPIOD toggle output, `LPTIM1` 1 kHz trigger.
- **Hardware-specific limitation**: SPI1 disable uses an observed undocumented
  SPI RX DMA request near TXC after enabling unidirectional TX; revalidate if
  MCU, silicon revision, SPI configuration, or clock setup changes.
- **Linker warning resolved**: `STM32U575xx_FLASH.ld` SRAM regions use `(rw)`
  and `.gpdma_relocation_probe` uses `(READONLY)`, eliminating
  `LOAD segment with RWX permissions` (ROM segment flags are `R E`).

## Current limitations & remaining work before RC

- **`rc.1` (CMake target & repository layout)**:
  - Define an `INTERFACE` CMake library target and reorganize library headers
    under `include/` and demo code under `examples/`.
  - Decide whether `Src/gpdma_static_relocation_probe.cpp` is included in the
    final release or separated as validation-only code.
  - Finalize `CMakePresets.json` `Release` preset optimization flags.
- **`rc.2` (Binary/relocation CTest & compiler compatibility)**:
  - Add linked execution/layout CTest checks (32-bit target / ARM ELF) and
    automated `_GLOBAL__sub_I_*` checks across optimization levels.
  - Verify `clang++` (`-std=c++20 -Wall -Wextra -Wpedantic`) compatibility.
- **`v2.0.0`**: Final documentation refresh and public API freeze.

## Logic capture

The runtime DMA sequence and output waveforms of `Src/user_main.cpp` in
`v2.0.0-beta.4` are **identical** to `v2.0.0-beta.3`. Refer to the existing
hardware verification captures in `capture/`:

- `capture/v2_0_0_beta_3_capture.sal`: Original Saleae Logic 2 capture.
- `capture/v2_0_0_beta_3_capture.csv`: Exported SPI analyzer data.
- `capture/v2_0_0_beta_3_capture_1.png`, `capture/v2_0_0_beta_3_capture_2.png`: Logic 2 waveform screenshots.

The alpha.1 reference captures (`capture/v2_0_0_alpha_capture.*`) are also retained in `capture/`.

## Related documentation

- `gpdma_lli_v2_group_list_guide.md`: API usage guide synchronized for v2.0.0-beta.4.
- `gpdma_lli_v2_design_decisions.md`: detailed design rationale and release boundary records.
- `gpdma_lli_v2_development_status.md`: frozen beta.2 development snapshot.

---

# 日本語

## 概要

このREADMEは、`v2.0.0-beta.4` の公開状態、対応動作、検証結果、既知の制限、
およびRCまでの残作業に関する公開情報の正本です。APIの使用方法は使用ガイド、
詳細な設計根拠は設計判断文書を参照してください（`gpdma_lli_v2_development_status.md`
はbeta.2時点で凍結したスナップショットです）。

beta.4では、**Descriptor APIの汎用化**（3引数版 `descriptor_dispatch_layout`、
固定スロット配列の **Mode A** と可変サイズパックチェーンの **Mode B**、
`make_dispatch_pair()`、4種1D Selector・全127種 `DESC_*` / 全128種 `LLI_*`
Executor対応）、**`CSAR_pointer` / `CDAR_pointer` 共用体による静的リロケーション対応**、
**トポロジー構築の `consteval` 統一（実行時 `__builtin_trap()` 廃止）**、
**静的検査API群（`validate_chain` / `validate_dispatcher` 等）**、
**`namespace gpdma` 整理**、および **`Inc/gpdma_lli.hpp` ＋ `Inc/gpdma/`（`detail/`含む）へのモジュール分割** を行いました。

CPUがチャネルレジスタと開始位置を設定して `GPDMA1_Channel0` を有効化した後は、
`GpioDSequence`（`Instance1` → `Instance2`）を実行した後、CPUの介在なしでSPIの
descriptor-dispatchループを繰り返します。

1. Flash `.rodata` 上の descriptor ring から descriptor を1件読み込む。
2. selector を次の descriptor へ進める。
3. 選択された SPI 転送内容で executor ノードを書き換える。
4. SPI 転送を実行する。
5. 転送完了後に SPI を無効化する。
6. GPIO 制御信号を更新する。
7. selector へ戻り、次の descriptor を処理する。

## beta.4での変更点

### 1. Descriptor API の汎用化（3引数版、Mode A / Mode B、`make_dispatch_pair`）

- **3引数版 `descriptor_dispatch_layout` への一本化**:
  - `descriptor_dispatch_layout<SelectorPosition, ExecutorPosition, ROOT>` へ統一し、旧4引数版を廃止しました。`ExecutorImage` 型は `make_step()` / `initialize_selector()` 呼び出し時の推論または `step_for<ExecutorImage>` で指定します。
- **`make_dispatch_pair()` の追加**:
  - `make_dispatch_pair<ExecutorLLI>(selector)` および `make_dispatch_pair(selector, initial_executor)` を追加し、隣接 Selector + Executor ペアを簡潔に構築できるようにしました。
- **対応 Selector / Executor の拡張**:
  - Selector は 1D の `LLI_12BSD_t` / `LLI_1BSD_t` / `LLI_2BSD_t` / `LLI_BSD_t` の4種に対応しました。`selector.CBR1` / `selector.CLLR` は自動導出され、`CTR1` / `CTR2` はハードウェア必須ビット（`SINC=1`、`DINC=1`、Word幅、`PAM==0`、`PFREQ==0`、`TRIGPOL!=0b11`）のみを検証するため、`SWREQ=0` のハードウェアトリガ起動 Selector も利用可能です。
  - Executor 像は `DESC__t` を除く全127種の `DESC_*` および `CLLR` による動的分岐を含む全128種の `LLI_*` に対応しました。
- **Mode A（12B ヘッダ・固定スロット配列）と Mode B（16B ヘッダ・可変サイズパックチェーン）**:
  - **Mode A**: `descriptor_step<ExecutorImage>`（`CSAR`/`CDAR`/`CLLR` ヘッダ）を用い、C配列・`std::array`、`make_step()`、`make_step_ring()`、`make_steps()`、および `DESC_*` 先頭プレフィックス短縮に対応しました。
  - **Mode B**: `variable_descriptor_step<ExecutorImage>` と `descriptor_step_chain<StepImages...>`（`CBR1`/`CSAR`/`CDAR`/`CLLR` ヘッダ）を用い、ステップごとに異なる型の `DESC_*` / `LLI_*` を隙間なく連結できます（`plan_step_ring()`、`plan_steps()`、`make_step_ring()`、`make_steps()`、実行時 `set_next<From, To>()` / `set_end<Idx>()`）。
  - 実行時インデックス指定の `connect_selector(root, steps, start_index)` を Mode A / Mode B 両方に追加しました。

### 2. 静的リロケーション用ポインタ共用体と `GPDMA_Flag` 修正

- `LLI_Static_t` / `LLI_Static_2D_t` および `CSAR` / `CDAR` を持つ全 `LLI_*` / `DESC_*` 構造体に無名 `union`（`CSAR_pointer` / `CDAR_pointer`）を追加し、`reinterpret_cast` なしで `constexpr` / `constinit` 初期化できるようにしました。
- `GPDMA_Flag::UT3`（`0x0400'0000`, bit 26）および `GPDMA_Flag::UB2`（`0x0200'0000`, bit 25）のビット位置を RM0456 / `stm32u575xx.h` 準拠へ修正しました。

### 3. トポロジー構築の `consteval` 統一とピンポイント診断（`__builtin_trap()` 廃止）

- トポロジー構築・確定 API（`make_lli()`、`make_list()`、`end_list()`、`make_lli_group()`、`append_lli_group()`、`instantiate()`、`finalize_lli_group()`、`make_dispatch_pair()`）をすべて `consteval` に統一し、実行時 `__builtin_trap()` パスを廃止しました。
- 1回の `make_lli_group()` / `append_lli_group()` 呼び出し内で同じ出発ノードへ複数の配線ルールを指定した場合の競合 `static_assert` 検出を追加しました（外側から内側サブ Group を上書きする合成ルールは維持）。
- ピンポイントな `static_assert` 診断と公開コンセプト（`MutableLliGroup`、`FinalizedLliGroup`、`GroupBuildItem`、`ValidDescriptorDispatchLayout`）を整備しました。

### 4. 静的検査 API 群（`validate_chain` / `validate_dispatcher` 等）

- **推奨複合エントリポイント**:
  - 通常チェーン用 `validate_chain<Entry>(root)`
  - Dispatcher 用 `validate_dispatcher<Entry, DispatchLayout>(image, execution_root, steps)` / `(root, steps)`
- **機能別 `constexpr` 検査群**:
  - **基本安全性**: `validate_root()`、`validate_dispatch()`（`next == nullptr` 終端から Selector への暴走戻り拒否、および実効 `BNDT > 0` で `CSAR`+`CDAR` 未更新となる SRAM 破壊拒否を含む）。
  - **初期化・設定保護**: `validate_entry_init()`、`validate_selector_preserved()`、`validate_node_settings()`、`validate_step_settings()`、`uses_2d_registers()`。
  - **グラフ構造**: `all_nodes_reachable()`、`all_steps_reachable()`、`all_dispatch_reachable()`、`is_acyclic()`、`validate_no_empty_loops()`。

### 5. `namespace gpdma` 整理とヘッダのモジュール分割

- 公開 API を `namespace gpdma` に整理し、内部実装ヘルパーを `namespace gpdma::detail` へ隔離しました。
- アンブレラヘッダ `Inc/gpdma_lli.hpp` を維持しつつ、公開モジュール `Inc/gpdma/`（`lli_t.hpp`〔旧 `Inc/gpdma_lli_t.hpp`〕、`registers.hpp`、`chain.hpp`、`types.hpp`、`group.hpp`、`validation.hpp`、`step.hpp`、`dispatch.hpp`、`loader.hpp`）と内部実装 `Inc/gpdma/detail/`（`diagnostics.hpp`、`layout_traits.hpp`、`step_nodes.hpp`、`group_meta.hpp`、`group_wiring.hpp`、`validation_impl.hpp`、`dispatch_meta.hpp`、`dispatch_impl.hpp`）の全18ヘッダへ分割しました。

## beta.4検証状況

- **コンパイル試験（`ctest --test-dir build/Debug`）**: **37/37 件パス**（`-Wall -Wextra` 有効）
  - 正常系（タグ一意性、サブGroup合成、宣言配線合成・上書き、`finalize_lli_group()`、3引数 `descriptor_dispatch_layout`、Mode A / Mode B、`make_dispatch_pair()`、`validate_chain()`、`validate_dispatcher()`、全オプトイン検査）
  - 拒否系（配線競合、不正 `Selector` / `ExecutorImage`、`make_dispatch_pair` 不正 Selector、finalize後操作拒否、各種ピンポイント診断）
- **分割ヘッダ単体検査**: 全18ヘッダの単体 `-fsyntax-only` をパス。
- **最適化・LTO・ELF検査**: `Debug`、`Os`、`O2-LTO`、`O3-LTO`、`Os-LTO` で以下を確認済み。
  - `.SRAM2` = **280 B**（`0x000118` @ `0x20030000`、`SPI_GPIO_EXECUTION_ROOT`）
  - `descList` = **128 B**（`0x80`、Flash `.rodata`）
  - `LOAD segment with RWX permissions` 警告 **0 件**（`LOAD` セグメント権限: `R E` / `RW`）
  - `arm-none-eabi-nm` により **`_GLOBAL__sub_I_*`（動的初期化子）が 0 件** であることを確認
- **実機確認（STM32U575）**:
  - `consteval` 統一・分割ヘッダ構成にて、GPIOD 2回トグル後の SPI 転送ループ連続動作および電源断からのコールドブート成功を確認済み。

## ハードウェア・実行時統合の前提と制限

- **SRAM2実行イメージと起動時コピー**: 書き換え可能ROOT（`SPI_GPIO_EXECUTION_ROOT`）は `.SRAM2`（`> SRAM2 AT > ROM`）へ配置し、`Reset_Handler` が `SystemInit()` 直後・`.data`/`.bss` 初期化前に `__sram2_load__` から `__sram2_start__ .. __sram2_end__` へコピーします。
- **Flash `.rodata` 配置の descriptor ring**: `descList` は `constexpr` として Flash `.rodata` に配置され、静的検証（`validate_dispatcher` 等）へそのまま渡せる一方、実行時初期化なしに ELF リロケーションでアドレス解決されます。
- **実行時書き換えの安全境界**: トポロジー構築は `consteval` 専用です。実行時は GPDMA 停止中（または安全区間）に SRAM 上の `EXECUTION_ROOT` / ステップの `CSAR`/`CDAR`/`CBR1.BNDT`/`CTR2` 等を書き換えるか、`connect_selector()`、`start_cllr<Pos>(root)`、Mode B の `set_next()` / `set_end()` を使用してください。
- **`load_lli()` 前の null LLI0**: `CCR.RESET` は `CBR1`、`CSAR`、`CDAR` をゼロクリアしないため、`load_lli()` と `CCR.EN` の前に `CBR1 = 0` を明示する必要があります。
- **実機確認時の構成（`Src/user_main.cpp`）**: STM32U575（80 MHz、SPI1クロック HSI16）、GPDMA1 Channel 0、SPI1単方向送信（`PA5` SCK、`PA7` MOSI）、`PC6` 制御出力、`PD11` GPIODトグル出力、`LPTIM1` 1 kHzトリガー。
- **ハードウェア固有の制限**: SPI無効化トリガーには、単方向送信有効化直後のTXC付近で観測された仕様書未記載のSPI RX DMA要求を利用しているため、MCU・リビジョン・SPI設定・クロック変更時は再検証が必要です。
- **リンカ警告の解消**: `STM32U575xx_FLASH.ld` の SRAM 領域属性 `(rw)` および `.gpdma_relocation_probe` の `(READONLY)` 指定により、`LOAD segment with RWX permissions` 警告は解消済みです（ROM セグメント属性は `R E`）。

## 現在の既知の制限・RCまでの残作業

- **`rc.1`（CMake ターゲット化とリポジトリ整理）**:
  - `INTERFACE` ライブラリターゲットの定義と、`include/`・`examples/` 構成への整理。
  - `Src/gpdma_static_relocation_probe.cpp` の最終リリース収録範囲の確定。
  - `CMakePresets.json` の `Release` プリセット最適化フラグの整備。
- **`rc.2`（実行・バイナリ検証テストと互換性確認）**:
  - リンク・実行されるメモリ配置／リロケーション検証テストの CTest 組み込み、および最適化レベル別の `_GLOBAL__sub_I_*` 不在チェック自動化。
  - `clang++`（`-std=c++20 -Wall -Wextra -Wpedantic`）でのビルド・互換性確認。
- **`v2.0.0`**: 最終文書の全面刷新と公開API凍結。

## Logic capture

`v2.0.0-beta.4` における `Src/user_main.cpp` の動作シーケンスおよび出力波形は **`v2.0.0-beta.3` と同一** です。実機動作確認のロジックアナライザ記録は既存の `capture/` を参照してください。

- `capture/v2_0_0_beta_3_capture.sal`: Saleae Logic 2 の元キャプチャファイル
- `capture/v2_0_0_beta_3_capture.csv`: SPI Analyzer のエクスポート結果
- `capture/v2_0_0_beta_3_capture_1.png`、`capture/v2_0_0_beta_3_capture_2.png`: Logic 2 の波形スクリーンショット

なお、alpha.1 時の参照キャプチャ（`capture/v2_0_0_alpha_capture.*`）も `capture/` に引き続き保存しています。

## 関連文書

- [gpdma_lli_v2_group_list_guide.md](gpdma_lli_v2_group_list_guide.md): `v2.0.0-beta.4` 仕様へ同期済みのAPI使用ガイド
- [gpdma_lli_v2_design_decisions.md](gpdma_lli_v2_design_decisions.md): 設計根拠とリリース境界の記録
- [gpdma_lli_v2_development_status.md](gpdma_lli_v2_development_status.md): `beta.2` 時点の凍結スナップショット
