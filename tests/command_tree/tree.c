// Prints the usage of the deepest command given on the command line, for a
// tree with an enum flag, a subcommand without flags of its own and a
// nested subcommand.
#define OPTLY_IMPLEMENTATION
#define OPTLY_GEN_HELP_FLAG
#include "optly.h"

int main(int argc, char **argv) {
  OptlyCommand cmd = {
    .name  = "app",
    .flags = optly_flags(
      optly_flag_enum("level", 'l', "Log level", optly_enum_values("info", "debug", "info", "warn")),
      optly_flag_string("output", 'o', "Output directory", .value.as_string = "out"),
      optly_flag_bool("dry-run", 'r', "Do nothing")
    ),
    .commands = optly_commands(
      optly_command("run", "Run things",
        .commands = optly_commands(
          optly_command("fast", "Run fast",
            .flags = optly_flags(
              optly_flag_bool("force", 'f', "Do not ask")
            )
          )
        )
      )
    ),
  };

  OptlyErrors errors = optly_parse_args(argc, argv, &cmd);

  if (errors.count > 0) {
    return 1;
  }

  OptlyCommand *deepest = &cmd;

  while (deepest->next_command) {
    deepest = deepest->next_command;
  }

  optly_usage(deepest);
  return 0;
}
