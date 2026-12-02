/*
 * build.c
 *
 * Bootstrap: cc -o build build.c
 * Run:       ./build [options]
 *
 * Crappy C/C++ build system that I build myself.
 *
 * Configure targets in main():
 *
 *   build_dir(&options, "src", "app");       // All sources -> one target
 *   build_children(&options, "examples");    // Each immediate file/directory -> one target
 *   build_file(&options, "tools/foo.c");     // One source file -> one target
 *
 * Source discovery is recursive for build_dir() and directory children.
 * Supported extensions: .c, .cpp, .cc, .cxx. C and C++ cannot be mixed
 * within one target.
 *
 * Optional arguments:
 *   .flags  Additional compiler arguments.
 *   .suffix Output suffix (build_file and build_children).
 *
 * Per-target flags files:
 *   src/build.flags                  build_dir()
 *   examples/foo/build.flags         build_children() for a directory
 *   examples/foo.flags               build_children() for a file
 *   tools/foo.flags                  build_file("tools/foo.c")
 *
 * Flags files contain additional compiler arguments separated by whitespace.
 * Shell quoting is not supported. Missing files are ignored.
 *
 * For custom build functions, combine sources with:
 *   BuildSources sources = {0};
 *   if (!build_sources_add_dir(&sources, "src/core") ||
 *       !build_sources_add_file(&sources, "generated.c")) return false;
 *   return build_target(&options, "custom" EXE_SUFFIX, &sources, NULL, NULL);
 *
 * Project defaults are near the top of this file. Grep for CHANGEME to find
 * places for project-specific targets, commands and build steps.
 *
 * Run ./build --help for available options.
 * Run ./build test to execute the .tspec test suite.
 *
 * License: MIT or public domain, at your choice.
 */

#ifdef _WIN32
#define _CRT_SECURE_NO_WARNINGS
#endif

#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <direct.h>
#include <process.h>
#include <sys/stat.h>
#include <windows.h>
#else
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

// CHANGEME: Some memory limits and default stuff

#define BUILD_SELF_SOURCE "build.c"
#define BUILD_PATH_MAX    4096
#define BUILD_NAME_MAX    260
#define BUILD_COMMAND_MAX 8192
#define BUILD_MAX_ENTRIES 256
#define BUILD_MAX_SOURCES 64
#define BUILD_MAX_FLAGS   64
#define BUILD_MAX_ARGS    256
#define BUILD_MAX_TARGETS 256

#define BUILD_DEFAULT_CC             "clang"
#define BUILD_DEFAULT_CXX            "clang++"
#define BUILD_DEFAULT_OUTDIR         "out"
#define BUILD_DEFAULT_TSPEC_RUNNER   "strum"
#define BUILD_GCC_CLANG_C_STANDARD   "c99"
#define BUILD_GCC_CLANG_CPP_STANDARD "c++11"

static const char *const build_gcc_clang_common_flags[]  = {"-Wall", "-Wextra", NULL};
static const char *const build_gcc_clang_release_flags[] = {"-O3", NULL};
static const char *const build_gcc_clang_debug_flags[]   = {"-O0", "-g3", NULL};
static const char *const build_gcc_clang_include_flags[] = {"-I.", "-I./libs", NULL};

static const char *const build_msvc_common_flags[]  = {"/nologo", "/W4", NULL};
static const char *const build_msvc_release_flags[] = {"/O2", NULL};
static const char *const build_msvc_debug_flags[]   = {"/Od", "/Zi", NULL};
static const char *const build_msvc_include_flags[] = {"/I.", "/I./libs", NULL};

typedef enum BuildLogLevel {
  BUILD_LOG_TRACE,
  BUILD_LOG_DEBUG,
  BUILD_LOG_VERBOSE,
  BUILD_LOG_INFO,
  BUILD_LOG_WARN,
  BUILD_LOG_ERROR,
  BUILD_LOG_FATAL
} BuildLogLevel;

// CHANGEME: Colors of logging levels

static const char *const build_log_levels[] = {
  "\x1b[90;20mTRACE\x1b[0m",
  "\x1b[90;20mDEBUG\x1b[0m",
  "\x1b[90;20mVERBOSE\x1b[0m",
  "\x1b[36;20mINFO\x1b[0m",
  "\x1b[33;20mWARN\x1b[0m",
  "\x1b[31;20mERROR\x1b[0m",
  "\x1b[31;1mFATA\x1b[0mL"
};

static void build_log(BuildLogLevel level, const char *format, ...) {
  FILE *stream = level >= BUILD_LOG_WARN ? stderr : stdout;

  fprintf(stream, "\x1b[90;20m[BUILD]\x1b[0m %-18s", build_log_levels[level]);

  va_list args;
  va_start(args, format);
  vfprintf(stream, format, args);
  va_end(args);

  fputc('\n', stream);
  fflush(stream);
}

#define LOG_TRACE(...)   build_log(BUILD_LOG_TRACE, __VA_ARGS__)
#define LOG_DEBUG(...)   build_log(BUILD_LOG_DEBUG, __VA_ARGS__)
#define LOG_VERBOSE(...) build_log(BUILD_LOG_VERBOSE, __VA_ARGS__)
#define LOG_INFO(...)    build_log(BUILD_LOG_INFO, __VA_ARGS__)
#define LOG_WARN(...)    build_log(BUILD_LOG_WARN, __VA_ARGS__)
#define LOG_ERROR(...)   build_log(BUILD_LOG_ERROR, __VA_ARGS__)
#define LOG_FATAL(...)   build_log(BUILD_LOG_FATAL, __VA_ARGS__)

// start of optly.h (https://github.com/strongleong/optly)
#define OPTLY_MAX_POSITIONALS    64
#define OPTLY_FLAG_BUFFER_LENGTH 256
#define OPTLY_MAX_ERRORS         32
#define OPTLY_HELP_SHORT_FLAG    'h'
#define OPTLY_NO_EXIT
#define OPTLY_GEN_HELP_FLAG
#define OPTLY_LOG(level, ...) build_log(BUILD_LOG_##level, __VA_ARGS__)
#define OPTLY_IMPLEMENTATION
#include "optly.h"
//end of optly.h

// start of platform-specific code
#ifdef _WIN32
#define PATH_SEP          "\\"
#define EXE_SUFFIX        ".exe"
#define BUILD_SELF_TEMP   ".\\build.new.exe"
#define BUILD_SELF_BINARY ".\\build.exe"
#else
#define PATH_SEP   "/"
#define EXE_SUFFIX ""
#endif

typedef enum FsType {
  FS_EXISTS,
  FS_FILE,
  FS_DIR
} FsType;

typedef struct DirEntry {
  char name[BUILD_NAME_MAX];
  bool dir;
  bool file;
} DirEntry;

static bool is_fs(const char *path, FsType type) {
#ifdef _WIN32
  DWORD attributes = GetFileAttributesA(path);

  if (attributes == INVALID_FILE_ATTRIBUTES) {
    return false;
  }

  if (type == FS_EXISTS) {
    return true;
  }

  if (type == FS_DIR) {
    return (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
  }

  return (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
#else
  struct stat st;

  if (stat(path, &st) != 0) {
    return false;
  }

  if (type == FS_EXISTS) {
    return true;
  }

  if (type == FS_DIR) {
    return S_ISDIR(st.st_mode);
  }

  return S_ISREG(st.st_mode);
#endif
}

static int make_dir(const char *path) {
#ifdef _WIN32
  return _mkdir(path);
#else
  return mkdir(path, 0755);
#endif
}

static int process_run(char *const argv[]) {
  fflush(stdout);
  fflush(stderr);

#ifdef _WIN32
  intptr_t status = _spawnvp(_P_WAIT, argv[0], (const char *const *)argv);

  if (status == -1) {
    return -1;
  }

  return (int)status;
#else
  pid_t pid = fork();

  if (pid < 0) {
    return -1;
  }

  if (pid == 0) {
    execvp(argv[0], argv);
    _exit(127);
  }

  for (;;) {
    int   status;
    pid_t result = waitpid(pid, &status, 0);

    if (result < 0 && errno == EINTR) {
      continue;
    }

    if (result < 0) {
      return -1;
    }

    if (WIFEXITED(status)) {
      return WEXITSTATUS(status);
    }

    if (WIFSIGNALED(status)) {
      return 128 + WTERMSIG(status);
    }
  }
#endif
}

static bool process_exec(const char *path, char **argv) {
#ifdef _WIN32
  argv[0] = (char *)path;
  _execvp(path, (const char *const *)argv);
#else
  (void)path;
  execvp(argv[0], argv);
#endif

  return false;
}

static const char *self_rebuild_output(const char *running_binary) {
#ifdef _WIN32
  const char *base  = strrchr(running_binary, '\\');
  const char *slash = strrchr(running_binary, '/');

  if (slash != NULL && (base == NULL || slash > base)) {
    base = slash;
  }

  if (base != NULL) {
    base++;
  } else {
    base = running_binary;
  }

  return strcmp(base, BUILD_SELF_TEMP) == 0 ? BUILD_SELF_BINARY : BUILD_SELF_TEMP;
#else
  return running_binary;
#endif
}

static bool process_replace_self(const char *path, int argc, char **argv) {
#ifdef _WIN32
  char *restart_argv[BUILD_MAX_ARGS];

  if (argc >= BUILD_MAX_ARGS) {
    errno = E2BIG;
    return false;
  }

  restart_argv[0] = (char *)path;

  for (int i = 1; i < argc; i++) {
    restart_argv[i] = argv[i];
  }

  restart_argv[argc] = NULL;
  return process_exec(path, restart_argv);
#else
  (void)path;
  (void)argc;
  return process_exec(argv[0], argv);
#endif
}

static double timer_now(void) {
#ifdef _WIN32
  LARGE_INTEGER frequency;
  LARGE_INTEGER counter;

  QueryPerformanceFrequency(&frequency);
  QueryPerformanceCounter(&counter);
  return (double)counter.QuadPart / (double)frequency.QuadPart;
#else
  struct timespec now;

  if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) {
    return (double)clock() / (double)CLOCKS_PER_SEC;
  }

  return (double)now.tv_sec + (double)now.tv_nsec / 1000000000.0;
#endif
}

static int compare_file_times(const char *source, const char *binary) {
#ifdef _WIN32
  WIN32_FILE_ATTRIBUTE_DATA source_data;
  WIN32_FILE_ATTRIBUTE_DATA binary_data;

  if (!GetFileAttributesExA(source, GetFileExInfoStandard, &source_data)) {
    return -2;
  }

  if (!GetFileAttributesExA(binary, GetFileExInfoStandard, &binary_data)) {
    return 1;
  }

  return CompareFileTime(&source_data.ftLastWriteTime, &binary_data.ftLastWriteTime);
#else
  struct stat source_stat;
  struct stat binary_stat;

  if (stat(source, &source_stat) != 0) {
    return -2;
  }

  if (stat(binary, &binary_stat) != 0) {
    return 1;
  }

#if defined(__APPLE__)
  if (source_stat.st_mtime != binary_stat.st_mtime) {
    return source_stat.st_mtime > binary_stat.st_mtime ? 1 : -1;
  }

  if (source_stat.st_mtimensec != binary_stat.st_mtimensec) {
    return source_stat.st_mtimensec > binary_stat.st_mtimensec ? 1 : -1;
  }
#else
  if (source_stat.st_mtim.tv_sec != binary_stat.st_mtim.tv_sec) {
    return source_stat.st_mtim.tv_sec > binary_stat.st_mtim.tv_sec ? 1 : -1;
  }

  if (source_stat.st_mtim.tv_nsec != binary_stat.st_mtim.tv_nsec) {
    return source_stat.st_mtim.tv_nsec > binary_stat.st_mtim.tv_nsec ? 1 : -1;
  }
#endif

  return 0;
#endif
}

static bool copy_file_mtime(const char *source, const char *destination) {
#ifdef _WIN32
  WIN32_FILE_ATTRIBUTE_DATA source_data;

  if (!GetFileAttributesExA(source, GetFileExInfoStandard, &source_data)) {
    return false;
  }

  HANDLE file = CreateFileA(destination, FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);

  if (file == INVALID_HANDLE_VALUE) {
    return false;
  }

  BOOL ok = SetFileTime(file, NULL, NULL, &source_data.ftLastWriteTime);
  CloseHandle(file);
  return ok != 0;
#else
  struct stat     st;
  struct timespec times[2];

  if (stat(source, &st) != 0) {
    return false;
  }

#if defined(__APPLE__)
  times[0].tv_sec  = st.st_atime;
  times[0].tv_nsec = st.st_atimensec;
  times[1].tv_sec  = st.st_mtime;
  times[1].tv_nsec = st.st_mtimensec;
#else
  times[0] = st.st_atim;
  times[1] = st.st_mtim;
#endif

  return utimensat(AT_FDCWD, destination, times, 0) == 0;
#endif
}

static const char *debug_sanitizer(bool thread_sanitizer) {
#ifdef _WIN32
  (void)thread_sanitizer;
  return NULL;
#else
  return thread_sanitizer ? "-fsanitize=thread" : "-fsanitize=address";
#endif
}

static bool path_join(char *out, size_t cap, const char *left, const char *right) {
  size_t      len       = strlen(left);
  const char *separator = PATH_SEP;

  if (len > 0 && (left[len - 1] == '/' || left[len - 1] == '\\')) {
    separator = "";
  }

  int n = snprintf(out, cap, "%s%s%s", left, separator, right);
  return n >= 0 && (size_t)n < cap;
}

static int list_dir(const char *path, DirEntry *entries) {
  int count = 0;

#ifdef _WIN32
  char             pattern[BUILD_PATH_MAX];
  WIN32_FIND_DATAA data;
  HANDLE           find;

  if (!path_join(pattern, sizeof(pattern), path, "*")) {
    LOG_ERROR("Directory path is too long: %s", path);
    return -1;
  }

  find = FindFirstFileA(pattern, &data);

  if (find == INVALID_HANDLE_VALUE) {
    LOG_ERROR("Could not open directory %s (error %lu)", path, GetLastError());
    return -1;
  }

  do {
    if (strcmp(data.cFileName, ".") == 0 || strcmp(data.cFileName, "..") == 0) {
      continue;
    }

    if (count == BUILD_MAX_ENTRIES || strlen(data.cFileName) >= BUILD_NAME_MAX) {
      LOG_ERROR("Too many entries or an entry name is too long in %s", path);
      FindClose(find);
      return -1;
    }

    strcpy(entries[count].name, data.cFileName);
    entries[count].dir  = (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0 &&
                          (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    entries[count].file = (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0 &&
                          !entries[count].dir;
    count++;
  } while (FindNextFileA(find, &data));

  DWORD error = GetLastError();
  FindClose(find);

  if (error != ERROR_NO_MORE_FILES) {
    LOG_ERROR("Could not finish reading directory %s (error %lu)", path, error);
    return -1;
  }
#else
  DIR *dir = opendir(path);

  if (dir == NULL) {
    LOG_ERROR("Could not open directory %s: %s", path, strerror(errno));
    return -1;
  }

  struct dirent *entry;

  while ((entry = readdir(dir)) != NULL) {
    char        full_path[BUILD_PATH_MAX];
    struct stat st;

    if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
      continue;
    }

    if (count == BUILD_MAX_ENTRIES || strlen(entry->d_name) >= BUILD_NAME_MAX) {
      LOG_ERROR("Too many entries or an entry name is too long in %s", path);
      closedir(dir);
      return -1;
    }

    if (!path_join(full_path, sizeof(full_path), path, entry->d_name)) {
      continue;
    }

    if (lstat(full_path, &st) != 0) {
      continue;
    }

    strcpy(entries[count].name, entry->d_name);
    entries[count].dir  = S_ISDIR(st.st_mode);
    entries[count].file = S_ISREG(st.st_mode);
    count++;
  }

  closedir(dir);
#endif

  return count;
}
// end of platform-specific code

typedef enum BuildLanguage {
  BUILD_C,
  BUILD_CPP
} BuildLanguage;

typedef struct BuildDirParams {
  const char        *source_dir;
  const char        *output_name;
  const char *const *flags;
} BuildDirParams;

typedef struct BuildFileParams {
  const char        *source_file;
  const char        *suffix;
  const char *const *flags;
} BuildFileParams;

typedef struct BuildChildrenParams {
  const char        *source_dir;
  const char        *suffix;
  const char *const *flags;
} BuildChildrenParams;

#define build_dir(options_, source_dir_, output_name_, ...) \
  build_dir_impl((options_), (BuildDirParams){.source_dir = (source_dir_), .output_name = (output_name_), __VA_ARGS__})

#define build_file(options_, source_file_, ...) \
  build_file_impl((options_), (BuildFileParams){.source_file = (source_file_), __VA_ARGS__})

#define build_children(options_, source_dir_, ...) \
  build_children_impl((options_), (BuildChildrenParams){.source_dir = (source_dir_), __VA_ARGS__})

typedef struct BuildSources {
  char        paths[BUILD_MAX_SOURCES][BUILD_PATH_MAX];
  const char *items[BUILD_MAX_SOURCES];
  size_t      count;
  bool        has_c;
  bool        has_cpp;
} BuildSources;

typedef struct BuildOptions {
  const char *cc;
  const char *cxx;
  const char *outdir;
  bool        debug;
  bool        silent;
  bool        dry_run;
  bool        thread_sanitizer;
} BuildOptions;

typedef struct BuildCommand {
  char  *args[BUILD_MAX_ARGS];
  size_t count;
} BuildCommand;

static char   built_names[BUILD_MAX_TARGETS][BUILD_NAME_MAX];
static size_t built_count;

static bool command_add(BuildCommand *command, const char *arg) {
  if (command->count >= BUILD_MAX_ARGS - 1) {
    LOG_ERROR("Too many command arguments");
    return false;
  }

  command->args[command->count++] = (char *)arg;
  command->args[command->count]   = NULL;
  return true;
}

static bool command_add_many(BuildCommand *command, const char *const *args) {
  for (const char *const *arg = args; *arg != NULL; arg++) {
    if (!command_add(command, *arg)) {
      return false;
    }
  }

  return true;
}

static bool compiler_uses_msvc_options(const char *compiler) {
  const char *name = compiler;

  for (const char *p = compiler; *p; p++) {
    if (*p == '/' || *p == '\\') {
      name = p + 1;
    }
  }

  return strcmp(name, "cl") == 0 ||
         strcmp(name, "cl.exe") == 0 ||
         strcmp(name, "clang-cl") == 0 ||
         strcmp(name, "clang-cl.exe") == 0;
}

static bool build_command_gcc_clang(BuildCommand *command, const char *compiler, BuildLanguage language, const BuildOptions *options, const char *output, const char *const sources[]) {
  const char *standard_flag =
    language == BUILD_CPP
      ? "-std=" BUILD_GCC_CLANG_CPP_STANDARD
      : "-std=" BUILD_GCC_CLANG_C_STANDARD;

  if (
    !command_add(command, compiler) ||
    !command_add(command, standard_flag) ||
    !command_add_many(command, build_gcc_clang_common_flags)
  ) {
    return false;
  }

  if (options->debug) {
    if (!command_add_many(command, build_gcc_clang_debug_flags)) {
      return false;
    }

    const char *sanitizer = debug_sanitizer(options->thread_sanitizer);

    if (sanitizer != NULL && (!command_add(command, sanitizer) || !command_add(command, "-fno-omit-frame-pointer"))) {
      return false;
    }
  } else if (!command_add_many(command, build_gcc_clang_release_flags)) {
    return false;
  }

  return command_add_many(command, build_gcc_clang_include_flags) &&
         command_add_many(command, sources) &&
         command_add(command, "-o") &&
         command_add(command, output);
}

static bool build_command_msvc(BuildCommand *command, const char *compiler, BuildLanguage language, const BuildOptions *options, const char *output, const char *const sources[]) {
  const char *standard_flag = language == BUILD_CPP ? "/std:c++14" : "/std:c11";

  const char *const *optimization_flags =
    options->debug
      ? build_msvc_debug_flags
      : build_msvc_release_flags;

  return command_add(command, compiler) &&
         command_add(command, standard_flag) &&
         command_add_many(command, build_msvc_common_flags) &&
         command_add_many(command, optimization_flags) &&
         command_add_many(command, build_msvc_include_flags) &&
         command_add_many(command, sources) &&
         command_add(command, "/Fe:") &&
         command_add(command, output);
}

static bool build_command(BuildCommand *command, const char *compiler, BuildLanguage language, const BuildOptions *options, const char *output, const char *const sources[]) {
  if (compiler_uses_msvc_options(compiler)) {
    return build_command_msvc(command, compiler, language, options, output, sources);
  }

  return build_command_gcc_clang(command, compiler, language, options, output, sources);
}

static bool format_command(char *out, size_t cap, char *const argv[]) {
  size_t len = 0;

  for (size_t i = 0; argv[i] != NULL; i++) {
    const char *arg   = argv[i];
    bool        quote = strpbrk(arg, " \t\"\\") != NULL;

    if (i > 0) {
      if (len + 1 >= cap) {
        return false;
      }

      out[len++] = ' ';
    }

    if (quote) {
      if (len + 1 >= cap) {
        return false;
      }

      out[len++] = '"';
    }

    for (const char *p = arg; *p != '\0'; p++) {
      if (quote && (*p == '"' || *p == '\\')) {
        if (len + 1 >= cap) {
          return false;
        }

        out[len++] = '\\';
      }

      if (len + 1 >= cap) {
        return false;
      }

      out[len++] = *p;
    }

    if (quote) {
      if (len + 1 >= cap) {
        return false;
      }

      out[len++] = '"';
    }
  }

  if (len >= cap) {
    return false;
  }

  out[len] = '\0';
  return true;
}

static int run_command(char *const argv[], bool silent, bool dry_run) {
  char text[BUILD_COMMAND_MAX];

  if (!silent || dry_run) {
    if (format_command(text, sizeof(text), argv)) {
      LOG_INFO("+ %s", text);
    } else {
      LOG_WARN("Command is too long to format for logging");
    }
  }

  if (dry_run) {
    return 0;
  }

  int status = process_run(argv);

  if (status != 0) {
    if (format_command(text, sizeof(text), argv)) {
      LOG_ERROR("Command failed (%d): %s", status, text);
    } else {
      LOG_ERROR("Command failed with status %d", status);
    }
  }

  return status;
}

static bool ensure_outdir(const char *path) {
  if (is_fs(path, FS_DIR)) {
    return true;
  }

  if (is_fs(path, FS_EXISTS)) {
    LOG_ERROR("Output path exists but is not a directory: %s", path);
    return false;
  }

  if (make_dir(path) != 0 && !is_fs(path, FS_DIR)) {
    LOG_ERROR("Could not create output directory %s: %s", path, strerror(errno));
    return false;
  }

  return true;
}

static bool register_target(const char *name) {
  for (size_t i = 0; i < built_count; i++) {
    if (strcmp(built_names[i], name) == 0) {
      LOG_ERROR("Duplicate target name '%s'", name);
      return false;
    }
  }

  if (built_count >= BUILD_MAX_TARGETS || strlen(name) >= BUILD_NAME_MAX) {
    LOG_ERROR("Too many targets or target name is too long: %s", name);
    return false;
  }

  strcpy(built_names[built_count], name);
  built_count++;
  return true;
}

static int read_flags(const char *path, char *storage, size_t cap, char **flags) {
  FILE *file = fopen(path, "rb");

  if (file == NULL) {
    if (errno == ENOENT) {
      return 0;
    }

    LOG_ERROR("Could not open flags file %s: %s", path, strerror(errno));
    return -1;
  }

  size_t len = fread(storage, 1, cap - 1, file);

  if (ferror(file) || (len == cap - 1 && fgetc(file) != EOF)) {
    LOG_ERROR("Could not read flags file or it is too large: %s", path);
    fclose(file);
    return -1;
  }

  fclose(file);
  storage[len] = '\0';

  int   count = 0;
  char *token = strtok(storage, " \t\r\n");

  while (token != NULL) {
    if (count == BUILD_MAX_FLAGS) {
      LOG_ERROR("Too many flags in %s", path);
      return -1;
    }

    flags[count++] = token;
    token          = strtok(NULL, " \t\r\n");
  }

  return count;
}

static bool compile_sources(const BuildOptions *options, const char *output_name, BuildLanguage language, const char *const sources[], const char *const flags[], const char *flags_file) {
  if (!register_target(output_name)) {
    return false;
  }

  char output[BUILD_PATH_MAX];

  if (!path_join(output, sizeof(output), options->outdir, output_name)) {
    LOG_ERROR("Output path is too long for target %s", output_name);
    return false;
  }

  char  flags_storage[BUILD_PATH_MAX];
  char *file_flags[BUILD_MAX_FLAGS];
  int   file_flag_count = 0;

  if (flags_file != NULL) {
    file_flag_count = read_flags(flags_file, flags_storage, sizeof(flags_storage), file_flags);

    if (file_flag_count < 0) {
      return false;
    }
  }

  const char  *compiler = language == BUILD_CPP ? options->cxx : options->cc;
  BuildCommand command  = {0};

  if (!build_command(&command, compiler, language, options, output, sources)) {
    return false;
  }

  if (flags != NULL && !command_add_many(&command, flags)) {
    return false;
  }

  for (int i = 0; i < file_flag_count; i++) {
    if (!command_add(&command, file_flags[i])) {
      return false;
    }
  }

  return run_command(command.args, options->silent, options->dry_run) == 0;
}

static bool source_language(const char *name, BuildLanguage *language) {
  const char *extension = strrchr(name, '.');

  if (extension == NULL) {
    return false;
  }

  if (strcmp(extension, ".c") == 0) {
    *language = BUILD_C;
    return true;
  }

  if (strcmp(extension, ".cpp") == 0 || strcmp(extension, ".cc") == 0 || strcmp(extension, ".cxx") == 0) {
    *language = BUILD_CPP;
    return true;
  }

  return false;
}

static int compare_dir_entries(const void *left, const void *right) {
  const DirEntry *a = left;
  const DirEntry *b = right;

  return strcmp(a->name, b->name);
}

/* Basic building blocks for custom build functions. */
bool build_sources_add_file(BuildSources *sources, const char *source_file) {
  BuildLanguage language;

  if (!is_fs(source_file, FS_FILE) || !source_language(source_file, &language)) {
    LOG_ERROR("Not a supported source file: %s", source_file);
    return false;
  }

  if (sources->count >= BUILD_MAX_SOURCES - 1 || strlen(source_file) >= BUILD_PATH_MAX) {
    LOG_ERROR("Too many source files or source path is too long: %s", source_file);
    return false;
  }

  strcpy(sources->paths[sources->count], source_file);
  sources->items[sources->count] = sources->paths[sources->count];
  sources->count++;
  sources->items[sources->count] = NULL;
  sources->has_c                 = sources->has_c || language == BUILD_C;
  sources->has_cpp               = sources->has_cpp || language == BUILD_CPP;
  return true;
}

bool build_sources_add_dir(BuildSources *sources, const char *source_dir) {
  DirEntry entries[BUILD_MAX_ENTRIES];
  int      count = list_dir(source_dir, entries);

  if (count < 0) {
    return false;
  }

  qsort(entries, (size_t)count, sizeof(entries[0]), compare_dir_entries);

  for (int i = 0; i < count; i++) {
    char path[BUILD_PATH_MAX];

    if (!path_join(path, sizeof(path), source_dir, entries[i].name)) {
      LOG_ERROR("Path is too long: %s/%s", source_dir, entries[i].name);
      return false;
    }

    if (entries[i].dir) {
      if (!build_sources_add_dir(sources, path)) {
        return false;
      }
    } else if (entries[i].file) {
      BuildLanguage language;

      if (source_language(entries[i].name, &language) && !build_sources_add_file(sources, path)) {
        return false;
      }
    }
  }

  return true;
}
static bool build_sources_language(const BuildSources *sources, const char *directory, BuildLanguage *language) {
  if (sources->has_c && sources->has_cpp) {
    LOG_ERROR("Mixed C and C++ sources in %s; split them into separate targets", directory);
    return false;
  }

  *language = sources->has_cpp ? BUILD_CPP : BUILD_C;
  return true;
}

bool build_target(const BuildOptions *options, const char *output_name, const BuildSources *sources, const char *const flags[], const char *flags_file) {
  if (sources == NULL || sources->count == 0) {
    LOG_ERROR("No source files for target %s", output_name);
    return false;
  }

  BuildLanguage language;

  if (!build_sources_language(sources, output_name, &language)) {
    return false;
  }

  return compile_sources(options, output_name, language, sources->items, flags, flags_file);
}

static bool strip_extension(char *out, size_t cap, const char *name) {
  const char *dot = strrchr(name, '.');

  if (dot == NULL || dot == name) {
    return false;
  }

  size_t len = (size_t)(dot - name);

  if (len >= cap) {
    return false;
  }

  memcpy(out, name, len);
  out[len] = '\0';
  return true;
}

static const char *path_basename(const char *path) {
  const char *slash     = strrchr(path, '/');
  const char *backslash = strrchr(path, '\\');

  if (backslash != NULL && (slash == NULL || backslash > slash)) {
    slash = backslash;
  }

  return slash == NULL ? path : slash + 1;
}

static bool make_output_name(char *out, size_t cap, const char *name, const char *suffix) {
  int n = snprintf(out, cap, "%s%s", name, suffix == NULL ? EXE_SUFFIX : suffix);
  return n >= 0 && (size_t)n < cap;
}

static bool make_source_flags_file(char *out, size_t cap, const char *source_file) {
  const char *dot = strrchr(source_file, '.');

  if (dot == NULL) {
    return false;
  }

  int n = snprintf(out, cap, "%.*s.flags", (int)(dot - source_file), source_file);
  return n >= 0 && (size_t)n < cap;
}

bool build_dir_impl(const BuildOptions *options, const BuildDirParams params) {
  if (!is_fs(params.source_dir, FS_DIR)) {
    LOG_ERROR("Source directory does not exist: %s", params.source_dir);
    return false;
  }

  BuildSources sources = {0};

  if (!build_sources_add_dir(&sources, params.source_dir)) {
    return false;
  }

  if (sources.count == 0) {
    LOG_ERROR("No source files found under %s", params.source_dir);
    return false;
  }

  char output_name[BUILD_NAME_MAX];
  char flags_file[BUILD_PATH_MAX];

  if (strrchr(params.output_name, '.') != NULL) {
    int n = snprintf(output_name, sizeof(output_name), "%s", params.output_name);

    if (n < 0 || (size_t)n >= sizeof(output_name)) {
      LOG_ERROR("Output name is too long: %s", params.output_name);
      return false;
    }
  } else if (!make_output_name(output_name, sizeof(output_name), params.output_name, NULL)) {
    LOG_ERROR("Output name is too long: %s", params.output_name);
    return false;
  }

  if (!path_join(flags_file, sizeof(flags_file), params.source_dir, "build.flags")) {
    LOG_ERROR("Flags path is too long in %s", params.source_dir);
    return false;
  }

  return build_target(options, output_name, &sources, params.flags, flags_file);
}

bool build_file_impl(const BuildOptions *options, const BuildFileParams params) {
  BuildSources sources = {0};

  if (!build_sources_add_file(&sources, params.source_file)) {
    return false;
  }

  const char *basename = path_basename(params.source_file);
  char        name[BUILD_NAME_MAX];
  char        output_name[BUILD_NAME_MAX];
  char        flags_file[BUILD_PATH_MAX];

  if (!strip_extension(name, sizeof(name), basename)) {
    LOG_ERROR("Could not derive target name from %s", params.source_file);
    return false;
  }

  if (!make_output_name(output_name, sizeof(output_name), name, params.suffix) || !make_source_flags_file(flags_file, sizeof(flags_file), params.source_file)) {
    LOG_ERROR("Output or flags path is too long for %s", params.source_file);
    return false;
  }

  return build_target(options, output_name, &sources, params.flags, flags_file);
}

bool build_children_impl(const BuildOptions *options, const BuildChildrenParams params) {
  if (!is_fs(params.source_dir, FS_DIR)) {
    return true;
  }

  DirEntry entries[BUILD_MAX_ENTRIES];
  int      count = list_dir(params.source_dir, entries);

  if (count < 0) {
    return false;
  }

  qsort(entries, (size_t)count, sizeof(entries[0]), compare_dir_entries);

  bool ok = true;

  for (int i = 0; i < count; i++) {
    char path[BUILD_PATH_MAX];

    if (!entries[i].file && !entries[i].dir) {
      continue;
    }

    if (!path_join(path, sizeof(path), params.source_dir, entries[i].name)) {
      LOG_ERROR("Path is too long: %s/%s", params.source_dir, entries[i].name);
      ok = false;
      continue;
    }

    if (entries[i].dir) {
      BuildSources sources = {0};

      if (!build_sources_add_dir(&sources, path)) {
        ok = false;
        continue;
      }

      if (sources.count == 0) {
        continue;
      }

      char output_name[BUILD_NAME_MAX];
      char flags_file[BUILD_PATH_MAX];

      if (!make_output_name(output_name, sizeof(output_name), entries[i].name, params.suffix) || !path_join(flags_file, sizeof(flags_file), path, "build.flags")) {
        LOG_ERROR("Output or flags path is too long for %s", path);
        ok = false;
        continue;
      }

      if (!build_target(options, output_name, &sources, params.flags, flags_file)) {
        ok = false;
      }
    } else {
      BuildLanguage language;

      if (!source_language(entries[i].name, &language)) {
        continue;
      }

      if (!build_file_impl(options, (BuildFileParams){.source_file = path, .suffix = params.suffix, .flags = params.flags})) {
        ok = false;
      }
    }
  }

  return ok;
}

static bool run_tests(const BuildOptions *options, OptlyCommand *tests_command) {
  if (!is_fs("tests", FS_DIR)) {
    LOG_ERROR("No tests/ directory in the project root");
    return false;
  }

  const char      *runner  = optly_flag_value_string(tests_command, "tspec-runner");
  OptlyPositional *targets = optly_get_positional(tests_command, "target");
  BuildCommand     command = {0};

  if (!command_add(&command, runner) || !command_add(&command, "tests")) {
    return false;
  }

  if (targets != NULL) {
    for (size_t i = 0; i < targets->count; i++) {
      if (!command_add(&command, targets->values[i])) {
        return false;
      }
    }
  }

  return run_command(command.args, options->silent, options->dry_run) == 0;
}

static bool rebuild_if_needed(const char *compiler, int argc, char **argv, bool silent) {
  int comparison = compare_file_times(BUILD_SELF_SOURCE, argv[0]);

  if (comparison == -2) {
    LOG_ERROR("Could not stat %s: %s", BUILD_SELF_SOURCE, strerror(errno));
    return false;
  }

  if (comparison <= 0) {
    return true;
  }

  const char  *output    = self_rebuild_output(argv[0]);
  BuildOptions options   = {0};
  BuildCommand command   = {0};
  const char  *sources[] = {BUILD_SELF_SOURCE, NULL};

  if (!build_command(&command, compiler, BUILD_C, &options, output, sources)) {
    return false;
  }

  if (run_command(command.args, silent, false) != 0) {
    LOG_ERROR("Could not rebuild %s", argv[0]);
    return false;
  }

  if (compare_file_times(BUILD_SELF_SOURCE, output) > 0 && !copy_file_mtime(BUILD_SELF_SOURCE, output)) {
    LOG_ERROR("Could not update timestamp for %s: %s", output, strerror(errno));
    return false;
  }

  if (!process_replace_self(output, argc, argv)) {
    LOG_ERROR("Could not restart %s: %s", output, strerror(errno));
  }

  return false;
}

int main(int argc, char **argv) {
  OptlyCommand command = optly_command(
    "build",
    .description = "Build project targets",
    .flags       = optly_flags(
      optly_flag_bool("debug", .shortname = 'd', .description = "Compile with debug flags"),
      optly_flag_bool("silent", .shortname = 's', .description = "Hide command output"),
      optly_flag_string("outdir", .shortname = 'o', .description = "Set output directory", .value.as_string = BUILD_DEFAULT_OUTDIR),
      optly_flag_string("c-compiler", .shortname = 'c', .description = "Set C compiler", .value.as_string = BUILD_DEFAULT_CC),
      optly_flag_string("cpp-compiler", .shortname = 'x', .description = "Set C++ compiler", .value.as_string = BUILD_DEFAULT_CXX),
      optly_flag_bool("dry-run", .shortname = 'r', .description = "Show commands without running them"),
      optly_flag_bool("thread-sanitizer", .shortname = 't', .description = "Use thread sanitizer instead of address sanitizer")
    ),
    .commands = optly_commands(
      optly_command(
        "test",
        .description = "Run the .tspec test suite",
        .flags       = optly_flags(
          optly_flag_string("tspec-runner", .shortname = 't', .description = "Executable used to run .tspec files", .value.as_string = BUILD_DEFAULT_TSPEC_RUNNER)
        ),
        .positionals = optly_positionals(
          optly_positional("target", .description = "Arguments passed through to the runner", .min = 0, .max = 0)
        )
      )

      /* CHANGEME: Add another command here, e.g.:
      , optly_command(
          "nginx",
          .description = "Control nginx",
          .flags = optly_flags(
            optly_flag_string("action",
              .shortname = 'a',
              .description = "start, stop, reload or status"
            )
          )
        )
      */
    )
  );

  OptlyErrors errors = optly_parse_args(argc, argv, &command);

  if (errors.count > 0) {
    return 2;
  }

  BuildOptions options;
  options.cc               = optly_flag_value_string(&command, "c-compiler");
  options.cxx              = optly_flag_value_string(&command, "cpp-compiler");
  options.outdir           = optly_flag_value_string(&command, "outdir");
  options.debug            = optly_flag_value_bool(&command, "debug");
  options.silent           = optly_flag_value_bool(&command, "silent");
  options.dry_run          = optly_flag_value_bool(&command, "dry-run");
  options.thread_sanitizer = optly_flag_value_bool(&command, "thread-sanitizer");

  if (!rebuild_if_needed(options.cc, argc, argv, options.silent)) {
    return 1;
  }

  OptlyCommand *subcommand = command.next_command;

  if (subcommand != NULL) {
    if (optly_is_command(subcommand, "test")) {
      return run_tests(&options, subcommand) ? 0 : 1;
    }

    /* CHANGEME: handle project-specific commands declared in command.commands.
     * Example after adding the nginx command above:
     *
     * if (optly_is_command(subcommand, "nginx")) {
     *   const char *action = optly_flag_value_string(subcommand, "action");
     *   char *args[] = { "systemctl", (char *)action, "nginx", NULL };
     *   return run_command(args, options.silent, false) == 0 ? 0 : 1;
     * }
     */

    LOG_ERROR("Unhandled command: %s", subcommand->name);
    return 2;
  }

  double started = timer_now();

  if (!options.dry_run && !ensure_outdir(options.outdir)) {
    // Yes, I am using goto. Because fuck you!
    goto failed;
  }

  built_count = 0;

  // CHANGEME:  add root-level targets or pre-build step here.

  if (!build_children(&options, "examples", .suffix = NULL)) {
    goto failed;
  }

  if (built_count == 0) {
    LOG_WARN("No targets found; add targets in main() or source files to a configured directory");
    LOG_WARN("Nothing to build");
    return 3;
  }

  /* CHANGEME: add project-specific steps after a successful build. */

  if (!options.silent) {
    LOG_INFO("Build completed (%lu target%s) in %.2fs", (unsigned long)built_count, built_count == 1 ? "" : "s", timer_now() - started);
  }

  return 0;

failed:
  LOG_ERROR("Build failed in %.2fs", timer_now() - started);
  return 1;
}

/*
   ------------------------------------------------------------------------------
   This software is available under 2 licenses -- choose whichever you prefer.
   ------------------------------------------------------------------------------
   ALTERNATIVE A - MIT License
   Copyright (c) 2026 Nikita Chulkov nikita_chul@mail.ru
   Permission is hereby granted, free of charge, to any person obtaining a copy of
   this software and associated documentation files (the "Software"), to deal in
   the Software without restriction, including without limitation the rights to
   use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
   of the Software, and to permit persons to whom the Software is furnished to do
   so, subject to the following conditions:
   The above copyright notice and this permission notice shall be included in all
   copies or substantial portions of the Software.
   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
   IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
   FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
   AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
   LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
   OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
   SOFTWARE.
   ------------------------------------------------------------------------------
   ALTERNATIVE B - Public Domain (www.unlicense.org)
   This is free and unencumbered software released into the public domain.
   Anyone is free to copy, modify, publish, use, compile, sell, or distribute this
   software, either in source code form or as a compiled binary, for any purpose,
   commercial or non-commercial, and by any means.
   In jurisdictions that recognize copyright laws, the author or authors of this
   software dedicate any and all copyright interest in the software to the public
   domain. We make this dedication for the benefit of the public at large and to
   the detriment of our heirs and successors. We intend this dedication to be an
   overt act of relinquishment in perpetuity of all present and future rights to
   this software under copyright law.
   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
   IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
   FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
   AUTHORS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN
   ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION
   WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
   ------------------------------------------------------------------------------
*/
