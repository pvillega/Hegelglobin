# Hegelglobin

Hegelglobin runs [Hegel](https://hegel.dev) property tests inside native
[Blood](https://blood-lang.org/) tests. Write a predicate in Blood. Hegel
generates inputs and shrinks a failure to a small example you can replay.

Blood already has [tape tests and `verify`](https://github.com/anomalyco/blood/blob/v0.0.20/docs/guide/testing.md).
Use those if you need Blood's VM, `--fuzz` or `bt1_` replay. Use Hegelglobin
when porting a property from another Hegel frontend, checking a Blood
implementation against a reference, or trying another search and shrink strategy.

## Run the suite

Install [Blood 0.0.20](https://github.com/anomalyco/blood/releases/tag/v0.0.20)
and its native toolchain (Clang 16+ on Linux, Xcode Command Line Tools on macOS).
From this checkout:

```sh
./setup.sh
blood check
blood test --engine native
```

The script uses `curl` and `shasum` to fetch and verify the header and static
library from [libhegel 0.53.10](https://github.com/hegeldev/hegel/releases/tag/libhegel/0.53.10).
Run it once per checkout and target machine. It selects Linux arm64, Linux
x86-64 or macOS arm64. Only Linux arm64 has been tested here. No Hegel server,
Python installation or Rust build is needed.

## Use it in another package

Place this checkout beside `app/` and run `./hegelglobin/setup.sh` from the
workspace root. Include both directories in `workspace.blood`:

```blood
Workspace { members: ["app", "hegelglobin"] }
```

Add the test dependency and FFI permission to `app/package.blood`. Keep any
existing `ffi` block instead of adding a second one. Only grant FFI to code
you trust: the tests link native C and Rust code into the process.

```blood
Package {
    name: "app"
    ffi: Ffi {}
    test_deps: [Dep { name: "hegelglobin", allow_ffi: true }]
}
```

Put this in `app/pages_tests.blood` and run `blood test --engine native`:

```blood
namespace app

fn page_count(rows: i64) -> i64 { (rows + 24) / 25 }

test "all rows fit on the pages" {
    provide { hegelglobin.Engine } {
        hegelglobin.property(seed: 494, trials: 200) { mut tc =>
            let rows = tc.integer(0, 1000)?
            .Some(page_count(rows) * 25 >= rows)
        }
    }
}
```

Change the formula to `rows / 25` to see shrinking in action. One row needs a
page, but the broken function gives it zero. The test fails with:

```text
Hegel counterexample:
integer: 1
replay: "AAEAAAAACgEAAAAB"
```

Replace `seed: 494, trials: 200` with `replay: "AAEAAAAACgEAAAAB"` to check
just that example. Restore the formula and run again. Remove `replay:` to
resume exploration. Replay tokens depend on the engine version and draw
sequence. The [tests](hegel_tests.blood) include a token from Hegel for Python
0.6.3. A matching integer draw works across those versions; arbitrary frontend
generators need not consume the same choices.

## Write a property

Use `?` on each draw so Hegel can stop a short shrink attempt. Return
`.Some(true)` to pass, `.Some(false)` to fail or `.None` to discard the case.
Prefer narrow generators over discarding most inputs. Keep the predicate
deterministic and reset mutable state between cases. **Don't assert inside the
closure.** Native assertions and traps exit the test before Hegel can shrink it.

| Draw | Value | Bounds (inclusive) |
| --- | --- | --- |
| `tc.integer(lo, hi)?` | `i64` | Signed value |
| `tc.unsigned(lo, hi)?` | `u64` | Unsigned value, including the full 64-bit range |
| `tc.boolean()?` | `bool` | Either value |
| `tc.float(lo, hi)?` | `f64` | Finite values only |
| `tc.bytes(lo, hi)?` | `Vec<u8>` | Byte count |
| `tc.text(lo, hi)?` | `str` | Unicode scalar count, not UTF-8 byte count |

`property` defaults to seed 0 and 100 trials (`hegelglobin.Options {}`).
Vary the seed to explore different cases. The example database is disabled.
For programmatic checks, `hegelglobin.check` takes the same arguments and
returns `.Passed`, `.Failed { draws, replay, caveat }` or `.Error(message)`.
A replay that never reaches a valid verdict is an error. Text and byte
diagnostics show the first 64 bytes in hex; the replay token retains the choices.

## How it works

[Blood](hegel.blood) owns the loop and lends the closure a `Case` for each
attempt. The [C bridge](bridge.c) owns the libhegel handles, distinguishes
rejected inputs from exhausted draws, and copies the final report before
freeing the run. It follows Hegel's [C example](https://github.com/hegeldev/hegel/blob/libhegel/0.53.10/libhegel/examples/failing.c).
This is a native test library, not a compiler plugin. It doesn't intercept
compiler crashes, provide a VM backend or cover Hegel's state-machine API.
