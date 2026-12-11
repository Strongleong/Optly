// Two positionals where only the first is variadic: the last value is the
// destination, the rest are sources, like cp a b dir.
#define OPTLY_IMPLEMENTATION
#include "optly.h"
#include <stdio.h>

int main(int argc, char **argv) {
  OptlyCommand cmd = {
    .name        = "app",
    .positionals = optly_positionals(
      optly_positional("sources", "Sources", .min = 1, .max = 0),
      optly_positional("dest", "Destination", .min = 1, .max = 1)
    )
  };

  optly_parse_args(argc, argv, &cmd);

  OptlyPositional *sources = optly_get_positional(&cmd, "sources");
  OptlyPositional *dest    = optly_get_positional(&cmd, "dest");

  for (size_t i = 0; i < sources->count; i++) {
    printf("sources[%zu]=%s\n", i, sources->values[i]);
  }

  printf("dest=%s\n", dest->values[0]);
  return 0;
}
