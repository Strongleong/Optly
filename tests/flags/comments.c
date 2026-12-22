#define OPTLY_NO_EXIT
#define OPTLY_IMPLEMENTATION
#include "optly.h"
#include <stdio.h>

int main(int argc, char **argv) {
  OptlyCommand cmd = {
    .name  = "app",
    .flags = optly_flags(
      optly_flag_bool("quiet", 'q', "Quiet", .required = true),
      optly_flag_uint32("threads", 't', "Threads", .value.as_uint32 = 4),
      optly_flag_bool("/literal", '/', "Slash")
    )
  };

  OptlyErrors errs = optly_parse_args(argc, argv, &cmd);

  for (size_t i = 0; i < optly_errors_count(&errs); i++) {
    OptlyError e = optly_errors_at(&errs, i);
    printf("%s (%s)\n", optly_error_message(e.kind), e.arg);
  }

  for (OptlyFlag *f = cmd.flags; !optly_is_flag_null(f); f++) {
    printf("%s present=%d disabled=%d\n", f->fullname, f->present, f->disabled);
  }

  printf("threads=%u\n", optly_flag_value_uint32(&cmd, "threads"));
  return 0;
}
