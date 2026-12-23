# Optly

Optly is a **single-header command line argument parser for C (C99)**.

It is designed to be **small, dependency‑free, and allocation‑free**,
making it ideal for small CLI tools and embedded-style programs.

[![.github/workflows/ci.yml](https://github.com/Strongleong/Optly/actions/workflows/ci.yml/badge.svg)](https://github.com/Strongleong/Optly/actions/workflows/ci.yml)
[![.github/workflows/cd.yml](https://github.com/Strongleong/Optly/actions/workflows/cd.yml/badge.svg)](https://github.com/Strongleong/Optly/actions/workflows/cd.yml)

## Table of Contents

- [Features](#features)
- [Installation](#installation)
- [Example](#example)
- [Error handling](#error-handling)
- [Flags](#flags)
  - [Commenting out flags](#commenting-out-flags)
- [Commands](#commands)
- [Positional Arguments](#positional-arguments)
- [Usage Helpers](#usage-helpers)
- [Help and version command/flag generation](#help-and-version-commandflag-generation)
- [Configuration](#configuration)
- [C only](#c-only)
- [Building](#building)
- [Tests](#tests)
- [Design Goals](#design-goals)
- [License](#license)
- [Related projects](#related-projects)

## Features

-   Single-header library
-   No dynamic memory allocation
-   Portable C99
-   Commands and nested subcommands
-   Command-specific flags
-   Long flags (`--verbose`)
-   Short flags (`-v`)
-   Batched short flags (`-abc`)
-   Commented-out flags (`--/threads 8`, `-a/bc`)
-   Inline flag values (`--threads=4`)
-   Separate flag values (`--threads 4`)
-   Typed flag values
-   Positional arguments
-   Optional and required flags
-   Optional automatic generation and handling of `--help/-h` and `--version/-v` flags
-   Optional automatic generation and handling of `help` / `help cmd` and `version` commands

## Installation

Just drop `optly.h` into your project.

In **one C file**:

``` c
#define OPTLY_IMPLEMENTATION
#include "optly.h"
```

In other files:

``` c
#include "optly.h"
```

## Example

``` c
#define OPTLY_IMPLEMENTATION
#include "optly.h"
#include <stdio.h>

int main(int argc, char **argv)
{
  OptlyCommand cmd = {
    .name = "app",

    .flags = optly_flags(
      optly_flag_bool("verbose", 'v', "Enable verbose output", .value.as_bool = false),
      optly_flag_uint32("threads", 't', "Worker threads", .value.as_uint32 = 4)
    ),

    .commands = optly_commands(
      optly_command("run", "Run server",
        .flags = optly_flags(
          optly_flag_uint16("port", 'p', "Server port", .value.as_uint16 = 8080)
        )
      )
    )
  };

  optly_parse_args(argc, argv, &cmd);

  printf("threads: %u\n", optly_flag_value_uint32(&cmd, "threads"));

  if (cmd.next_command) {
    printf("command: %s\n", cmd.next_command->name);
    printf("port: %u\n", optly_flag_value_uint16(cmd.next_command, "port"));
  }
}
```

Run:

``` bash
./app --threads 8 run --port 9000
```

## Error handling

`optly_parse_args()` collects every problem it finds instead of stopping at the
first one, and returns them:

``` c
OptlyErrors errs = optly_parse_args(argc, argv, &cmd);

for (size_t i = 0; i < optly_errors_count(&errs); i++) {
  OptlyError e = optly_errors_at(&errs, i);
  printf("%s%s%s\n", optly_error_message(e.kind), e.arg ? ": " : "", e.arg ? e.arg : "");
}
```

`optly_error_print(&errs)` does the same thing if the default wording is fine.

**By default optly calls `exit()` when parsing fails.** A CLI parser runs once,
at startup, and bad arguments mean the program should not continue. To take
that decision yourself -- in tests, or when you want to print your own message
-- define:

``` c
#define OPTLY_NO_EXIT
```

Optly also logs each error as it happens. Out of the box that goes to `stderr`
via `fprintf`. If [logcie](https://github.com/Strongleong/logcie) is included
before optly, its module logging is used instead, so your application decides
where optly's output goes. To route it somewhere else entirely, define
`OPTLY_LOG` before including optly:

``` c
#define OPTLY_LOG(level, ...) my_logger(#level, __VA_ARGS__)
```

## Flags

Supported forms:

    --verbose
    -v
    --threads 4
    --threads=4
    -t 4

Short flags can be batched:

    -abc

Equivalent to:

    -a -b -c

The last flag in a batch may take a value, the way tar does it:

    tar -xzvf archive.tar

Everything before the last one must be boolean -- a flag in the middle has no
way to say where its value ends.

### Commenting out flags

Put `/` before a flag name to comment out one occurrence. In a batch,
`-a/bc` comments out only `-b`.

    --/threads 8        --/threads=8
    -/t 8               -/t=8

Optly still checks the flag name and consumes and validates its value.
`--/threads=abc` is an error. `--threads 4 --/threads 8` leaves the value at 4.

Only an active occurrence sets `present` and satisfies `required`.
For a required `--token`, `--/token x` reports a missing flag, while
`--token a --/token b` keeps `a` and passes validation.

`disabled` tells you whether the last occurrence was commented out.
Commented help and version flags leave normal argument validation in effect.

Define `OPTLY_NO_FLAG_COMMENTS` before including the implementation to use
`/` as an ordinary flag character.

## Commands

Commands are positional tokens:

    app run
    app build
    app run check

Each command may define its own:

-   name
-   description
-   flags
-   subcommands
-   positional arguments
-   [additional info before usage](#usage-helpers)
-   [additional info after usage](#usage-helpers)

## Positional Arguments

Declare them on the command that accepts them:

``` c
.positionals = optly_positionals(
  optly_positional("files", "Files to build", .min = 1, .max = 0)
)
```

`min` is how many are required, `max` how many are allowed; `max = 0` means any
number. Everything after a bare `--` is treated as positional, even if it looks
like a flag:

    app build file1 file2
    app build -- --not-a-flag

Access them via:

``` c
OptlyPositional *p = optly_get_positional(&cmd, "files");

for (size_t i = 0; i < p->count; i++) {
  printf("%s\n", p->values[i]);
}
```

## Usage Helpers

``` c
optly_usage(&cmd);                 // usage for the whole program
optly_usage(cmd.next_command);     // usage for the selected command
```


When defining `OptlyCommand` you can add fields `.usage_pre` and/or `.usage_post`
to add some additional info on help text.

Enum values go below the flag so long lists don't push the descriptions to the right.

```text
FLAGS
  -l --level <enum>  Log level (default: info)
      [debug|info|warn]
  -o --output <str>  Output directory (default: out)
  -r --dry-run       Do nothing
```

`OPTLY_ENUM_WIDTH` defaults to 80 bytes per line, including indentation and
brackets. Lists wrap after `|`. A single value is never split. Set it to
`0` to keep the list on one line.

## Help and version command/flag generation

You can define

```c
  #define OPTLY_GEN_HELP_FLAG
  #define OPTLY_GEN_HELP_COMMAND
```

to generate help flag `--help | -h` and/or help command `help cmd`, or

```c
#define OPTLY_GEN_VERSION_FLAG
#define OPTLY_GEN_VERSION_COMMAND
```

to generate version flag `--version | -v` and/or version command `version`.

If help/version command/flag would be found during parsing usage would be
automatically called and `exit(0)` is called.

Note that user defined flags with `-h`/`-v` would interfere with generated flags.
Their short forms can be moved with `OPTLY_HELP_SHORT_FLAG` and
`OPTLY_VERSION_SHORT_FLAG`.

`OPTLY_GEN_VERSION_FLAG` and `OPTLY_GEN_VERSION_COMMAND` add a fourth parameter
to `optly_parse_args()`, the version string:

``` c
optly_parse_args(argc, argv, &cmd, "1.0.0");
```

## Configuration

Define these before including `optly.h`:

| Macro                       | Default             | Effect                                                    |
| --------------------------- | ------------------- | --------------------------------------------------------- |
| `OPTLY_IMPLEMENTATION`      | undefined           | Include function definitions in this translation unit     |
| `OPTLY_GEN_HELP_FLAG`       | off                 | Generate the `--help` flag                                |
| `OPTLY_GEN_HELP_COMMAND`    | off                 | Generate the `help` command                               |
| `OPTLY_GEN_VERSION_FLAG`    | off                 | Generate the `--version` flag                             |
| `OPTLY_GEN_VERSION_COMMAND` | off                 | Generate the `version` command                            |
| `OPTLY_NO_FLAG_COMMENTS`    | off                 | Treat `/` as an ordinary flag character                   |
| `OPTLY_NO_AUTO_HELP`        | off                 | Do not automatically handle generated help options        |
| `OPTLY_NO_AUTO_VERSION`     | off                 | Do not automatically handle generated version options     |
| `OPTLY_HELP_SHORT_FLAG`     | `"-h"`              | Short flag for generated help                             |
| `OPTLY_VERSION_SHORT_FLAG`  | `"-v"`              | Short flag for generated version                          |
| `OPTLY_USAGE_ON_ERROR`      | off                 | Automatically call `optly_usage()` on errors before exit  |
| `OPTLY_NO_EXIT`             | off                 | Do not call `exit()` on parsing errors                    |
| `OPTLY_MAX_POSITIONALS`     | 64                  | Maximum values one positional argument can hold           |
| `OPTLY_MAX_ERRORS`          | 32                  | Maximum errors collected before further ones are dropped  |
| `OPTLY_ENUM_WIDTH`          | 80                  | Line width for enum values in help. 0 disables wrapping   |
| `OPTLY_FLAG_BUFFER_LENGTH`  | 256                 | Buffer for inline flag arguments and flag names in help   |
| `OPTLY_LOG`                 | `fprintf` to stderr | Where Optly's own messages go                             |
| `OPTLYDEF`                  | empty               | Linkage of the public functions                           |

## C only

Optly targets C99. It is not intended or tested for use as C++.
For C++, consider a dedicated argument-parsing library such as
CLI11 or cxxopts.

## Building

Optly uses [build.c](https://github.com/Strongleong/build.c).

```console
cc -o build build.c
./build --help
```

Run `./build` to compile the examples into `out/`.

## Tests

Tests live in `./tests/`, one directory per concept. Each holds a small C
fixture and a `test.tspec` that compiles it, runs it, and compares the exact
bytes it writes.

Run them with [Strum](https://github.com/Strongleong/Strum):

``` bash
./build test
```

strum has to be on your `PATH`. Use `--tspec-runner` to point at a different
implementation of the format.

## Design Goals

Optly focuses on:

-   **minimal runtime overhead**
-   **zero allocations**
-   **simple static configuration**

This makes it suitable for:

-   CLI utilities
-   embedded tools
-   static binaries
-   low-level C projects

## License

Optly is dual licensed:

-   MIT License
-   Public Domain (Unlicense)

Choose whichever works best for your project.

## Related projects

- [Strum](https://github.com/Strongleong/Strum) — Run command-line tests from `.tspec` files.
- [shredder](https://github.com/Strongleong/shredder) — A small Unix CLI that uses Optly and logcie.
- [sfcgi](https://github.com/Strongleong/sfcgi) — FastCGI records and a command-line inspector.
