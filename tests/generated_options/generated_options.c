// Exercise generated help/version flags and commands for one macro combination.
// test.tspec compiles this fixture separately for every configuration.
#define OPTLY_IMPLEMENTATION
#include <stdio.h>
#include <string.h>

#include "optly.h"

static OptlyCommand *app;

static void print_flag(const char *name) {
  const OptlyFlag *flag = optly_get_flag(app, name);

  if (!flag) {
    printf("%s_flag=absent\n", name);
    return;
  }

  printf("%s_value=%d\n", name, flag->value.as_bool);
  printf("%s_present=%d\n", name, flag->present);
}

static void print_command_chain(void) {
  OptlyCommand *command = app->next_command;
#ifdef OPTLY_GEN_HELP_COMMAND
  OptlyCommand *parent = app;
#endif
  size_t index = 0;

  while (command) {
    printf("command%zu=%s\n", index++, command->name);

#ifdef OPTLY_GEN_HELP_COMMAND
    if (optly_is_command(command, "help")) {
      OptlyPositional *target = optly_get_positional(command, "command");

      printf("help_parent=%s\n", parent->name);
      printf("help_target=%s\n", target && target->count ? target->values[0] : "<none>");
    }
    parent = command;
#endif

    command = command->next_command;
  }

  if (index == 0) {
    printf("command=<none>\n");
  }
}

int main(int argc, char **argv) {
  bool print_usage = argc > 1 && strcmp(argv[1], "__usage") == 0;

  OptlyCommand command = {
    .name     = "app",
    .commands = optly_commands(
      optly_command("run", "Run command")
    ),
    .positionals = optly_positionals(
      optly_positional("input", "Required input", .min = 1, .max = 1)
    )
  };

  app = &command;

#if (defined(OPTLY_GEN_VERSION_FLAG) || defined(OPTLY_GEN_VERSION_COMMAND)) && \
  !defined(OPTLY_NO_AUTO_VERSION)
  OptlyErrors errors = optly_parse_args(argc, argv, app, "1.2.3");
#else
  OptlyErrors errors = optly_parse_args(argc, argv, app);
#endif

  printf("returned\n");
  print_flag("help");
  print_flag("version");
  print_command_chain();
  printf("input_count=%zu\n", command.positionals[0].count);
  printf("errors=%zu\n", optly_errors_count(&errors));

  if (print_usage) {
    optly_usage(app);
  }

  return 0;
}
