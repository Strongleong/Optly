#define OPTLY_IMPLEMENTATION
#include "optly.h"

int main(void) {
  OptlyCommand cmd = {
    .name  = "app",
    .flags = optly_flags(
      optly_flag_enum("format", 'f', "Output format", .required = true,
        optly_enum_values(NULL, "text", "json", "json5", "jsonl", "xml", "csv", "tsv", "html", "markdown", "yaml", "toml", "ini", "properties", "binary", "raw")),
      optly_flag_bool("quiet", 'q', "Quiet mode")
    )
  };

  optly_usage(&cmd);
  return 0;
}
