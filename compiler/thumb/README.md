# Thumb block translation: proof boundary

From the Ferrite root, `make thumb-proof` checks the Rattle crate and its AnTT proofs with Bazel. `make thumb-check` also runs the emitted bytes through Unicorn using the adjacent EchoEmu Python environment and compares the individual operations with LLVM.

## Statement

[`block`](src/lib.rt) accepts a finite slice of `Op` and emits a byte vector. Each operation represents `r0 := op(r0, r1)` on u32 values. For example `[Add, Mul]` computes `(a + b) * b` and emits `40 18 48 43 70 47` (ADDS, MULS, BX LR). The empty block returns its input. Other operand forms and other operations have no constructor in this input type.

The public postcondition [`Simulation`](specs/Block.antt) applies to the actual return value. For `n` operations the vector has `2*n + 2` bytes. Given an odd LR, the modeled machine returns to `LR - 1` with the result in r0. The whole returned state equals the entry state with only r0 and PC replaced. This covers r1, r2–r12, SP, LR and the data-memory function.

* `source` constructs wrapping `RattleLanguage.Syntax.BinaryOp` values. `eval` uses `RattleLanguage.Operators.binary_value` at each assignment. `defined` proves success for every chain, so simultaneous failure cannot satisfy the result.
* `checked` uses strict operators, as in the restricted player translator. `agrees` uses `from_bits-to_bits` on every successful intermediate result. `strict_correct` requires a successful strict evaluation. If any assignment overflows, the machine still wraps; the proof makes no claim that it traps. A caller lowering strict MIR must establish definedness on reachable inputs.
* [`instruction`](src/lib.rt) appends the specified little-endian bytes. The [loop invariant](proofs/Invariants.antt) states that the output prefix followed by the remaining program equals the original program, including the return. `correct` proceeds by structural induction over that program. [`block-returns-clause-simulation`](proofs/Lib.antt) applies `certify` to the checked encoding result. The previous packed `leaf` interface has a separate proof.

## Assumptions

The target interpreter fetches consecutive byte pairs from an immutable stream and interprets four specific Thumb encodings. It assumes ordinary Thumb execution with valid instruction fetches and an ordinary odd return address. PC is a mathematical next-fetch address. There is no address-space wrap, exception return, IT state, flag observation, memory aliasing with code, interrupt or timing model. Preservation of SP and memory covers instructions that never use the stack or access data memory.

The proof starts at the typed accumulator slice. It excludes serialized MIR decoding, normalization of statements and locals, control flow, spills, register allocation, linking, code placement and C calls. It relies on the stated target model, Rattle's language semantics, proof generation and checking infrastructure, AnTT and the build environment. The compiler producing the host executable, the printing driver, Python and Unicorn are outside the theorem. No new axioms or unproved targets were enabled. Firmware continues to use LLVM.

## Independent checks

The driver emits all 40 chains of length 0–3 and a 64-multiply chain. For each, the test runs 36 edge pairs and 1000 deterministic random pairs, checks the instruction addresses, return PC, registers and absence of data writes. Of 42,476 wrapping runs, 6,609 also had no intermediate strict overflow. This finite check exercises the model assumptions separately from the induction. As a negative check, replacing the SUBS byte `1a` with `18` in the emitter caused Bazel to reject `instruction`'s postcondition.
