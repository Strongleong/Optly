// Every macro with only the name, which ISO C99 allows only if the name is
// part of the "..." (the test compiles with -std=c99 -pedantic -Werror).
#define OPTLY_IMPLEMENTATION
#include "optly.h"
#include <stdio.h>

int main(int argc, char **argv) {
  OptlyCommand cmd = {
    .name  = "app",
    .flags = optly_flags(
      optly_flag_bool("all"),
      optly_flag_enum("color", 'c', "Color", optly_enum_values("auto"))
    ),
    .commands    = optly_commands(optly_command("run")),
    .positionals = optly_positionals(optly_positional("files"))
  };

  optly_parse_args(argc, argv, &cmd);

  printf("all=%d\n", optly_flag_value_bool(&cmd, "all"));
  printf("color=%s\n", optly_flag_value_enum(&cmd, "color"));
  printf("command=%s\n", cmd.next_command ? cmd.next_command->name : "none");
  return 0;
}
