# Hegelglobin

Hegelglobin runs [Hegel](https://hegel.dev) property tests inside native
[Blood](https://blood-lang.org/) tests. Write a predicate in Blood. Hegel
generates inputs and shrinks a failure to a small example you can replay.

**[Agent quick start](.agents/skills/testing-with-hegelglobin/SKILL.md)** · [First Blood test](#use-it-in-another-package) · [Property testing guide](docs/testing.md) · [Generators](#write-a-property)

For example, a function that rounds down when counting pages can lose the last
few rows of a report. Give Hegel a range of row counts and ask whether every
row fits. It can reduce a failing report to **one row**. The example below
shows the bug, its fix and how to replay the same input.

## When to use Hegelglobin

Blood already has [tape tests and `verify`](https://github.com/anomalyco/blood/blob/v0.0.20/docs/guide/testing.md).
Keep those for Blood's VM, `--fuzz` and `bt1_` replay. Hegelglobin gives you a
second generator and shrinker for native tests. Use it to:

- Test standard library contracts, such as whether parsing a formatted integer returns the original value.
- Compare two implementations on each generated input, such as an optimized search and a simple scan.
- Share a failing input with another Hegel frontend. We've replayed compatible integer examples in both directions between Blood and Python.

## Quick start for agents

The [Hegelglobin skill](.agents/skills/testing-with-hegelglobin/SKILL.md) adapts
[Hegel's official testing skill](https://github.com/hegeldev/hegel-skill) to
Hegelglobin. Amp discovers it in this checkout. To install just the skill in
another project, run this from that project's root:

```sh
amp skill add pvillega/Hegelglobin/.agents/skills/testing-with-hegelglobin
```

The skill contains instructions. Your project still needs the
[native library and test dependency](#use-it-in-another-package). Try asking:

> Use testing-with-hegelglobin to test our parser. Check valid inputs against an independent reference and test malformed inputs separately. Reproduce any failure in a plain Blood test.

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
x86-64 or macOS arm64. No Hegel server,
Python installation or Rust build is needed.

The suite includes seven adapter tests and 58 properties against Blood's
standard library. The `std_*_tests.blood` files cover numbers, text, collections,
JSON, encodings, compression and time. To run just the adapter tests, use
`blood test hegel_tests.blood --engine native`. For an example of checking a
collection against a simpler model, see [the map tests](std_collections_tests.blood).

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

Blood 0.0.20's linter can flag `conditional_assert` on this shorthand. For a
lint-clean test, use [`check` with an explicit assertion](docs/testing.md#choose-a-property-that-can-catch-a-wrong-answer).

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

## CI and releases

[GitHub Actions](.github/workflows/ci.yml) checks pull requests, pushes to
`main` and version tags. You can also run it manually from the Actions tab.
Each Linux x86-64, Linux arm64 and macOS arm64 job checks and lints Blood,
checks the C bridge, and runs native tests in debug and release modes.
Linux x86-64 also runs AddressSanitizer. The workflow includes the standard
macOS runner only when the repository is public, so it stays within
[GitHub's free public runner policy](https://docs.github.com/en/actions/reference/runners/github-hosted-runners#standard-github-hosted-runners-for-public-repositories).

To prepare a release, update `version` in `package.blood` and push a matching
`vX.Y.Z` tag on the intended commit. Once all test jobs pass, the workflow
creates a **draft GitHub Release** with generated notes, a source archive and
its SHA-256 checksum. Review the draft and publish it from GitHub Releases.
Branch pushes and manual runs never create releases. The archive extracts into
`hegelglobin/`; run `./setup.sh` there to fetch the platform-specific library.
