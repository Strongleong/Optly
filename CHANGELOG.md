# Changelog

## Upcoming

## v3.4.0

### Added

- Comment out a flag with `/` (`--/threads 8`, `-/t=8`). In `-a/bc` only
  `-b` is commented out. Optly still checks the value but leaves the
  previous value and `present` unchanged. A commented flag alone cannot
  satisfy a required flag.
- `OptlyFlag.disabled` tells you whether the last occurrence was commented out.
- Define `OPTLY_NO_FLAG_COMMENTS` to treat `/` as an ordinary flag character.

### Fixed

- An empty numeric value (`--threads=`) was accepted as zero. Invalid
  numbers no longer overwrite the previous value.

### Breaking

- `OptlyFlag` has a new field between `present` and `value`. If you initialize
  it by position, insert `false` before `value`. The flag macros need no changes.

## v3.3.0

### Changed

- Help shows `<enum>` next to the flag and lists the values underneath.
  Long lists wrap after `|` at 80 bytes, including indentation. Define
  `OPTLY_ENUM_WIDTH` to change the width or set it to 0 to disable wrapping.

### Fixed

- Help prints all enum values even when the list is longer than
  `OPTLY_FLAG_BUFFER_LENGTH`.

## v3.2.2

### Fixed

- With two positionals, extra values of the last one go to the first, so
  `sources` (variadic) and `dest` (one value) split `a b c` into `a b` and
  `c`. It was an error: `Too many values for positional 'dest'`. Three or
  more positionals already worked, except between the first two.
- A value on a bool flag (`--verbose=no`, `-v=no`) is an error: `Invalid
  value for flag`. The value was ignored and the flag was set to true.
- A batch may end with an inline value: `-vo=bin/app` is `-v -o bin/app`.
  A batch with `=` was skipped without an error.
- With the generated `--help` or `--version` flag, an inline value with an
  `h` or a `v` in it (`-o=hello`) is a value: it showed the help or the
  version.
- The macros take only a name in ISO C99 (`optly_command("run")`,
  `optly_flag_bool("all")`, `optly_enum_values("auto")`). That was a
  `-pedantic` warning, and an error for the flag and enum macros.

## v3.2.1

### Fixed

- Usage shows the description of positional arguments, names aligned:
  `files  Files to process (0.. values)`.

## v3.2.0

### Added

- A flag of a parent command given after a subcommand gets a hint:
  `Unknown flag: -r (a flag of 'app', put it before 'run')`. Its value is
  skipped too, so it is not reported as an unknown command.
- `OptlyCommand.parent`, set while parsing (and by the help command).

### Changed

- Usage shows the whole command path (`Usage: app run [FLAGS]`), also in the
  help command's footer.
- `[COMMAND]` instead of `<COMMAND>`: optly never requires a command.
- Unknown flags, batching a non-boolean flag and a missing flag value are
  logged as ERROR (were WARN, and FATAL for a missing value).

### Fixed

- The flag column is wide enough for enum values and types, so descriptions
  line up. Bool flags no longer carry a trailing space.
- No blank line under `FLAGS` when a command has no flags of its own.

## v3.1.0

### Added

- Introduced `usage_pre` and `usage_post` in `OptlyCommand`. With `usage_pre` you can
  Add addinional info in usage before "main" body of help info, just above
  usage line. And with `usage_post` you can add additional info at the bottom of
  help text

## v3.0.0

### Added

- `OPTLY_NO_AUTO_HELP` and `OPTLY_NO_AUTO_VERSION`. When defined, generated
  help/version flags and commands are parsed normally instead of being handled
  automatically. This allows applications to implement their own help and
  version handling.
- Generated help commands now accept an optional command name, allowing help
  output for specific commands and subcommands.
- Tests covering all combinations of generated help/version flags and commands
  with automatic handling enabled or disabled.

### Changed

- `optly_get_flag()` now accepts an `OptlyCommand` pointer as its first
  argument, allowing flags to be looked up in the scope of a specific command.
- `optly_parse_args()` now accepts the version string only when automatic
  version handling is enabled. When `OPTLY_NO_AUTO_VERSION` is defined, the
  version argument is no longer required.

### Breaking

- `optly_get_flag()` now requires an `OptlyCommand` pointer as its first
  argument. Existing calls must be updated.
- The `optly_parse_args()` signature depends on the version-handling
  configuration. Update existing calls accordingly.
- `NULL_FLAG`, `NULL_COMMAND` and `NULL_POSITIONAL` are removed as deprecated.
  Use `OPTLY_NULL_FLAG`, `OPTLY_NULL_COMMAND` and `OPTLY_NULL_POSITIONAL` instead

## v2.6.2

### Fixed

- Removed warnings when compiling with msvc

## v2.6.1

### Fixed

- When passing `--help` argument as positinal via `./exe -- --help` parser ignored `--` and
  `--help` flag was treated like flag instead of positional. Now `--help` is treated like
  positional when `--` is present.

## v2.6.0

### Added

- `OPTLY_USAGE_ON_ERROR`. If defined optly will automatically call
  `optly_usage()` when error occursed and `OPTLY_NO_EXIT` is NOT defined

### Fixed
- Now when `OPTLY_ERR_MISSING_VALUE` error is raised in batched flag parsing
  it will actually pass name of the flag that miss its value

## v2.5.0

### Added

- The last flag in a batch of short flags can now take a value, the way tar
  spells `-xzvf archive.tar`. So `-vqo out.txt` works. Everything before the
  last flag still has to be boolean, since a flag in the middle has no way to
  say where its value ends.

## v2.4.0

### Added

- `OPTLY_NULL_FLAG`, `OPTLY_NULL_COMMAND` and `OPTLY_NULL_POSITIONAL`.
  The old spellings still work, but they are deprecated and will be
  removed in v3.
- `optly_flag_value_enum()` is declared in the header. It has always been
  there, but only code that defined `OPTLY_IMPLEMENTATION` could reach it.
- A test suite in the .tspec format, run with strum. 43 tests across 11
  directories, covering flag forms, every value type, commands and
  subcommands, positionals, error accumulation, enums, usage output and the
  exit behaviour.

### Fixed

- **A crash reachable from any optly program's command line.** A flag written
  as `--name=value` where the name is longer than `OPTLY_FLAG_BUFFER_LENGTH`
  (256) was truncated before its `=`, and the split then wrote through a NULL
  pointer. Such a flag is now reported as unknown.
- `OPTLY_HELP_SHORT_FLAG` and `OPTLY_VERSION_SHORT_FLAG` were honoured when
  parsing but ignored when printing usage, so overriding them left a program
  advertising flags it did not accept.
- `optly_get_positional()` was declared twice in the header.

### Changed

- `build.sh` is replaced by `build.c`. The script never compiled the examples:
  it guarded the compile with a variable it never assigned. Its flag handling
  was broken too, and bash ruled out Windows. See the README for usage.

## v2.3.6

### Fixed

- Optly no longer includes `<strings.h>`. It is POSIX-only and MSVC does not
  ship it, so the header failed to compile on Windows. Nothing in optly used
  it.
- The `#warning` about an old Logcie version is only emitted on GCC and Clang.
  `#warning` is not standard C before C23, so on other compilers the fallback
  path warned about itself.
- Internal function names no longer contain a double underscore, which is
  reserved by C and C++.
- The usage example in the header printed `address->values[1]`. The first
  positional value is at index 0.
- Assorted typos in the header docs.

### Changed

- Readme is updated, fixed a lot of typos.

### Known issues

- `optly_flag_value_string()` returns char *, but the pointer is only writable
  when the flag was actually present - a missing flag yields a string literal.
  The return type becomes const char * in v3.
