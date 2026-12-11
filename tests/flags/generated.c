// Flags next to the generated --help and --version, to check that a value is
// not taken for -h or -v.
#define OPTLY_GEN_HELP_FLAG
#define OPTLY_GEN_VERSION_FLAG
#define OPTLY_IMPLEMENTATION
#include "optly.h"
#include <stdio.h>

int main(int argc, char **argv) {
  OptlyCommand cmd = {
    .name  = "app",
    .flags = optly_flags(
      optly_flag_bool("quiet", 'q', "Quiet", .value.as_bool = false),
      optly_flag_string("out", 'o', "Output", .value.as_string = "a.out")
    )
  };

  optly_parse_args(argc, argv, &cmd, "1.0.0");

  printf("quiet=%d\n", optly_flag_value_bool(&cmd, "quiet"));
  printf("out=%s\n", optly_flag_value_string(&cmd, "out"));
  return 0;
}
