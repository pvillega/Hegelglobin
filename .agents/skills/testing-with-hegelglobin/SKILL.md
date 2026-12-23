---
name: testing-with-hegelglobin
description: Writes and runs Hegel property tests in Blood with Hegelglobin. Use for generated inputs, differential tests, shrinking failures, or replaying a Hegel token in Blood. Excludes Blood VM tape tests and bt1_ tokens.
license: MIT
---

# Test Blood code with Hegelglobin

Hegel generates inputs and reruns a failing predicate with simpler choices. Return `.Some(false)` to let it shrink. An `assert` **inside** the closure ends the native test before Hegel can shrink it.

## Set up native tests

Look for `hegelglobin.Engine` in existing tests. If the adapter is missing, follow the [workspace example](https://github.com/pvillega/Hegelglobin#use-it-in-another-package). Installing this skill alone doesn't install the library. Use Blood 0.0.20 and run `./setup.sh` in the adapter checkout to fetch its pinned `libhegel` if `vendor/hegel.h` or `vendor/libhegel.a` is missing. The consuming package needs `ffi: Ffi {}` or an existing FFI block and `Dep { name: "hegelglobin", allow_ffi: true }` in `test_deps`.

## Turn a contract into a test

Read the function signature, docs and nearby tests. State what the result must mean. Prefer an independent calculation or a simpler implementation over repeating the code under test. For parsers, test both what valid input produces and which near-valid inputs must be rejected.

Put one property in a `*_tests.blood` test in the target namespace. This example checks that UTF-8 encoding preserves the original text, including embedded NULs:

```blood
namespace app

test "UTF-8 bytes decode to the original text" {
    provide { hegelglobin.Engine } {
        let result = hegelglobin.check(seed: 42, trials: 500) { mut tc =>
            let s = tc.text(0, 128)?
            let decoded: Option<str> = try std.text.from_utf8_slice(std.bytes.of_str(s))
            .Some(decoded == .Some(s.clone()))
        }
        assert result is .Passed
    }
}
```

- Draw with `tc.integer(lo, hi)?` for `i64`, `tc.unsigned(lo, hi)?` for `u64`, `tc.float(lo, hi)?` for finite `f64`, or `tc.boolean()?`. Bounds are inclusive. `tc.bytes(lo, hi)?` counts bytes; `tc.text(lo, hi)?` counts Unicode scalars. Use bytes for malformed UTF-8.
- Construct valid combinations directly. For example, draw a buffer, then draw its prefix length with `tc.unsigned(0, data.len())?`. Bound allocations and reset mutable state on each attempt.
- Propagate a missing draw with `?`. Reserve `.None` for discards. Handle errors from the tested code explicitly: propagating an unexpected missing result as `.None` hides a bug.
- If the assertion fails, inspect `.Failed { draws, replay, caveat }` or `.Error(message)`. For automatic diagnostics, replace `let result = hegelglobin.check` with `hegelglobin.property` and remove the outer assertion. Blood 0.0.20 can flag `conditional_assert` on the latter form, so use `check` with an explicit assertion for linted suites.

## Run and reduce

Run `blood test --engine native -k 'UTF-8 bytes'` with the actual test name. Check that the runner picked the test. For a cheap property, increase `trials:` or vary `seed:` in the source to explore more inputs. Run the native suite, `blood check` and `blood lint` before finishing.

When a property fails, retain the draws, any caveat and the replay token. Replace the options with `replay: "..."` using the actual token. Keep draw order, types and bounds compatible. Blood's `--replay` expects a different format. An engine error or a replay with no valid cases gives no verdict on the code.

Run the smallest failing input in a plain Blood test before calling it a library bug. Check the contract and the reference implementation. If fixing the code, confirm the direct test and replay pass, then remove `replay:` and rerun generation. Report any gaps or inconsistent results.

See the [worked examples](https://github.com/pvillega/Hegelglobin/blob/main/docs/testing.md) for differential testing and cross-language replay. Adapted from [Hegel's agent skill](https://github.com/hegeldev/hegel-skill/tree/88dc42e0751539d8c68208a8210f70f34f3e275d/skills/hegel) under the [MIT license](LICENSE).
