Build and compositor tests passed. Window masks and brightness effects remain unsupported; visual ROM testing is still pending.

Hardware behavior follows [GBATEK](https://mgba-emu.github.io/gbatek/).

> explain the structure of GameBoyAdvance/src/core. How can it be improved upon implementation and coding both.

<details><summary>3 previous messages</summary>

> I’ll read the core files and their interfaces, then explain how they fit together and where implementation and code organization could improve.
>
> <details><summary>Explored 4 files, a search, a list, ran 3 commands, searched the web</summary>
>
> - Ran `rg --files GameBoyAdvance/src/core; rg --files -g AGENTS.md; wc -l GameBoyAdvance/src/core/*; cat GameBoyAdvance/src/core/cpu.h`
>
> - Ran `cat GameBoyAdvance/src/core/cpu.c; cat GameBoyAdvance/src/core/interrupts.c GameBoyAdvance/src/core/cpu_ops.h; rg -n '^(static )?(void|bool|uint[0-9]+_t|int[0-9]+_t) |ROR|<<|TODO' GameBoyAdvance/src/core/cpu_ops.c GameBoyAdvance/src/core/cpu_arm.c GameBoyAdvance/src/core/cpu_thumb.c`
>
> <details><summary>Explored 5 files, a search, a list</summary>
>
> - Read `./GameBoyAdvance/src/core/cpu_arm.c`
> - Read `./GameBoyAdvance/src/core/cpu_arm.c`
> - Read `./GameBoyAdvance/src/core/cpu_ops.c`
> - Read `./GameBoyAdvance/src/core/cpu_thumb.c`
> - Listed files in `test`
> - Read `./GameBoyAdvance/src/core/interrupts.h`
> - Searched for `arm_check_irq|int_halt|cart_rom_mask|update_waitState` in `GameBoyAdvance`
>
> </details>
>
> Searched the web for `site.developer.arm.com ARM7TDMI ARMv4T architecture technical reference manual`
>
> - Ran `rg --files GameBoyAdvance/test; sed -n '1,117p' GameBoyAdvance/src/core/cpu_ops.c; sed -n '1,85p' GameBoyAdvance/src/core/cpu_thumb.c; sed -n '300,375p' GameBoyAdvance/src/core/cpu_thumb.c; sed -n '460,480p' GameBoyAdvance/src/io/io_regs.c; cat GameBoyAdvance/src/core/cpu_arm.h GameBoyAdvance/src/core/cpu_thumb.h; sed -n '180,240p' GameBoyAdvance/src/core/cpu_arm.c; sed -n '430,510p' GameBoyAdvance/src/core/cpu_ops.c`
>
> </details>
>
> The ARM/Thumb decoder split and shared execution helpers are a useful foundation. The main concerns are correctness: the tables enable instructions beyond ARM7TDMI’s architecture, some shifts invoke undefined C behavior, and flags-only CPSR writes use the wrong mode when restoring banked registers. I’ll distinguish these concrete issues from broader refactoring suggestions.
</details>

`GameBoyAdvance/src/core` implements a CPU interpreter: it fetches an instruction, decodes its operands, executes it, updates registers and flags, and accounts for elapsed cycles.

The existing **ARM/Thumb decoders → shared execution helpers** structure is worth keeping. The biggest improvements should address CPU correctness first, then reduce hidden state and coupling.

**How the files fit together**

| File | Responsibility |
|---|---|
| [cpu.h](./GameBoyAdvance/src/core/cpu.h) | Register state, banked registers, CPSR/SPSR, decoded operand structures, globals, and core API. |
| [cpu.c](./GameBoyAdvance/src/core/cpu.c) | Mode switching, flags, instruction fetching, pipeline handling, initialization, and `arm_exec()`. |
| [cpu_arm.c](./GameBoyAdvance/src/core/cpu_arm.c) | Decodes 32-bit ARM instructions, supplies instruction handlers, and builds ARM dispatch tables. |
| [cpu_thumb.c](./GameBoyAdvance/src/core/cpu_thumb.c) | Equivalent decoding and handlers for 16-bit Thumb instructions. |
| [cpu_ops.c](./GameBoyAdvance/src/core/cpu_ops.c) | Shared arithmetic, logic, shifts, multiplication, and memory operations. |
| [interrupts.c](./GameBoyAdvance/src/core/interrupts.c) | Exception entry, IRQ eligibility checks, reset, and undefined-instruction handling. |

The accompanying headers expose each module’s interfaces.

```mermaid
flowchart TD
    Scheduler["PPU scheduler calls arm_exec(cycle budget)"] --> CPU["cpu.c: fetch and advance pipeline"]
    CPU --> State{"ARM or Thumb?"}
    State --> ARM["cpu_arm.c: decode and dispatch"]
    State --> Thumb["cpu_thumb.c: decode and dispatch"]
    ARM --> Ops["cpu_ops.c: shared execution"]
    Thumb --> Ops
    Ops --> Registers["Registers, flags, banked state"]
    Ops --> Bus["memory/arm_bus.c"]
    IRQ["interrupts.c: exception entry"] --> Registers
    IRQ --> CPU
```

`arm_exec()` runs until its cycle budget is consumed. ARM dispatch uses a 12-bit index assembled from instruction bits; Thumb dispatch uses bits 15–5. Handlers decode remaining fields into structures such as `arm_data_t` and call shared helpers.

`arm_pipe[2]` stores prefetched instructions. Branches refill it, and `pipe_reload` prevents the normal PC increment after a refill. Excess cycles carry into the next `arm_exec()` call.

**Implementation improvements, in priority order**

1. **Restrict decoding to the target architecture.**

   The tables currently enable `BLX`, `CLZ`, saturating arithmetic, DSP multiply instructions, and doubleword transfers. ARM7TDMI implements ARMv4T; these later extensions need to be excluded from a GBA CPU implementation. Also audit the special treatment of condition `0xF`. [ARM7TDMI reference manual](https://documentation-service.arm.com/static/5e8e1323fd977155116a3129)

   Keep the table approach, but explicitly document the architecture supported by every entry and validate remaining encoding bits inside handlers.

2. **Fix shift and rotate edge cases.**

   Several concrete C problems exist:

   - `ROR(val, 0)` shifts by 32 when `val` is 32-bit, which is undefined.
   - `arm_asr()` evaluates `1 << (sh - 1)` when a register supplies a zero shift.
   - Expressions such as `1 << 31` use signed `int`.
   - Branch sign-extension code uses signed left shifts that can overflow.

   Replace the macro with an unsigned, fixed-width rotate helper. Consolidate shifting into a helper returning `{value, carry}`, while preserving the different rules for immediate and register shifts. Test counts `0, 1, 31, 32, 33, 255`.

3. **Correct CPSR writes and register banking.**

   In [arm_reg_to_psr()](./GameBoyAdvance/src/core/cpu_arm.c:197), the new mode comes from masked `op.psr`, rather than the resulting CPSR.

   For a flags-only write, those mode bits are zero. The code then attempts to restore banked registers for mode zero. Compute the full resulting CPSR first, extract its mode, and switch banks only when the mode changes.

4. **Make PC writes and exception returns consistent.**

   PC alignment, pipeline refill, CPSR restoration, and IRQ checking are repeated across handlers.

   One suspicious sequence is `arm_memio_ldm_usr()`: it calls `arm_memio_ldm()`, which can refill the pipeline, **before** restoring CPSR. Returning to Thumb could therefore fetch using the old ARM state.

   Centralize ordinary PC writes, branch exchange, and exception return into distinct helpers with explicit ordering.

5. **Audit fetching and timing together.**

   Instruction fetching directly accesses memory and duplicates bus timing rules. ROM fetches use `0x1ffffff`, while data reads use `cart_rom_mask`; that difference deserves verification.

   Keep a fast fetch path if profiling justifies it, but share address mapping and wait-state rules with the bus. Test sequential accesses, branch refills, memory transfers, HALT, and IRQ entry.

**Coding and organization improvements**

- **Collect CPU globals into a context.** A `cpu_t` containing registers, pipeline, current instruction, cycle accounting, and halted state would make isolated tests and snapshots easier.
- **Move machine initialization out of `cpu.c`.** CPU initialization currently allocates RAM, ROM, and save memory and initializes keypad, timers, and audio. A machine-level module should own those resources and allocation failures.
- **Break circular header dependencies.** `cpu.h` includes `arm_bus.h`, which includes `cpu.h`; `interrupts.h` also includes `cpu.h`. Include dependencies in `.c` files where possible.
- **Use strict prototypes.** Prefer `void arm_reset(void)` and `typedef void (*instruction_handler_t)(void)` over empty parameter lists.
- **Make flags explicit.** Some Thumb decoders initialize `.cout = false`, and shared logic helpers write it into carry. Separate “preserve carry” from “replace carry” so operand structures express the intended behavior.
- **Make dispatch definitions auditable.** Store mask/value/handler entries in descriptor arrays and check overlaps during table construction. Some overlaps are intentional; declare that explicitly.
- **Remove stale comments and unsupported state.** `interrupts.h` still says “TEMPLATE ONLY,” despite an implementation. Monitor-mode state also needs justification for this target.

I would start with focused CPU tests, fix shifts and CPSR banking, then audit architecture decoding and exception returns. After those are stable, introduce the CPU context and move initialization. That order makes structural changes easier to verify.

This was a source review; I haven’t modified the core or run CPU conformance tests.

> explain the structure of GameBoyAdvance/src/core. How can it be improved upon implementation and coding both.

The core is organized around **instruction decoding, shared execution, and CPU state management**. That separation is useful; correctness and clearer state ownership are the main areas to improve.

| Files | Purpose |
|---|---|
| [cpu.c / cpu.h](./GameBoyAdvance/src/core/cpu.c) | Registers, flags, mode banking, instruction fetching, pipeline, and execution loop. |
| [cpu_arm.c / cpu_arm.h](./GameBoyAdvance/src/core/cpu_arm.c) | Decode and dispatch 32-bit ARM instructions. |
| [cpu_thumb.c / cpu_thumb.h](./GameBoyAdvance/src/core/cpu_thumb.c) | Decode and dispatch 16-bit Thumb instructions. |
| [cpu_ops.c / cpu_ops.h](./GameBoyAdvance/src/core/cpu_ops.c) | Execute operations shared between ARM and Thumb: arithmetic, shifts, multiplication, and memory transfers. |
| [interrupts.c / interrupts.h](./GameBoyAdvance/src/core/interrupts.c) | Enter exceptions, check IRQs, reset, and handle undefined instructions. |

**How execution works**

The PPU scheduler calls `arm_exec()` with a cycle budget. The CPU takes an instruction from its pipeline, fetches the next instruction, selects the ARM or Thumb dispatch table, and executes a handler.

Handlers decode operands into structures such as `arm_data_t`, then call shared functions such as `arm_arith_add()`. Those functions update registers, flags, memory, and cycle accounting. Branches and exceptions refill the pipeline.

**Implementation improvements**

These affect emulation behavior and deserve priority:

1. **Match ARM7TDMI’s instruction set.** The dispatch tables currently enable later instructions such as `BLX`, `CLZ`, DSP multiplication, and doubleword transfers. Audit these against ARMv4T and handle unsupported encodings appropriately. [ARM7TDMI reference](https://documentation-service.arm.com/static/5e8e1323fd977155116a3129)

2. **Fix shifts and rotates.** `ROR(value, 0)` can shift a 32-bit value by 32, which is undefined in C. `arm_asr()` also calculates `1 << (sh - 1)` when `sh` can be zero. Use unsigned helpers with explicit handling for zero, 32, and larger shift counts.

3. **Fix CPSR banking logic.** `arm_reg_to_psr()` extracts the destination mode from the masked input rather than the resulting CPSR. A flags-only write can therefore select mode zero for bank restoration.

4. **Centralize PC updates and exception returns.** Alignment, pipeline refill, CPSR restoration, and IRQ checks are repeated across handlers. In `arm_memio_ldm_usr()`, the pipeline can refill before CPSR restoration; audit this particularly for returns to Thumb.

5. **Verify timing and memory mapping.** Fetching duplicates parts of the memory bus. Instruction and data ROM accesses also use different masks. Share mapping rules and test sequential accesses, branch refills, HALT, and interrupt timing.

**Coding improvements**

- Put CPU globals into a `cpu_t` structure containing registers, pipeline, cycles, and execution state. This improves testing and makes dependencies visible.
- Move RAM/ROM allocation and keypad, timer, and audio initialization out of `cpu.c` into machine initialization.
- Break circular includes between `cpu.h`, `arm_bus.h`, and `interrupts.h`.
- Use strict prototypes such as `void arm_reset(void)` and a named instruction-handler function-pointer type.
- Express flag behavior explicitly: “preserve carry” and “replace carry” should be distinct operations.
- Represent dispatch entries as mask/value/handler descriptors, with checks for unintended overlaps.
- Update stale comments, especially the “TEMPLATE ONLY” comment in `interrupts.h`.

I would keep the decoder/shared-helper design and improve it incrementally: **add focused CPU tests → fix shifts and CPSR banking → audit decoding and exception returns → refactor state ownership**. Moving code before establishing those tests would make behavior changes harder to diagnose.

These findings come from source inspection; CPU conformance testing is still needed to establish the full extent of the issues.
