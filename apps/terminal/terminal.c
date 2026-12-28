#include <yuti/terminal.h>
#include <yuti/fs.h>
#include <yuti/home.h>

#include <string.h>

#define COUNT(a) (sizeof(a) / sizeof(*(a)))
#define MAX_ARGS ((TERMINAL_LINE_MAX + 1) / 2)

struct command {
    const char *name;
    const char *arguments;
    size_t min, max;
};

/* Help, tab completion and argument validation share this table.
 * The minimum and maximum counts exclude the command name. */
static const struct command commands[] = {
    {"help", "[command]", 0, 1},
    {"echo", "[text ...]", 0, MAX_ARGS},
    {"ls", "[path]", 0, 1},
    {"cd", "[directory]", 0, 1},
    {"pwd", "", 0, 0},
    {"mkdir", "path", 1, 1},
    {"touch", "path", 1, 1},
    {"cat", "path", 1, 1},
    {"wc", "path", 1, 1},
    {"letters", "path", 1, 1},
    {"write", "path text ...", 2, MAX_ARGS},
    {"append", "path text ...", 2, MAX_ARGS},
    {"rm", "path", 1, 1},
    {"cp", "file new-path", 2, 2},
    {"mv", "path new-path", 2, 2},
    {"search", "[in:home|in:docs] [type:text|type:paint] words or \"phrase\"", 1, 1},
    {"index", "", 0, 0},
    {"disk", "", 0, 0},
    {"snapshot", "", 0, 0},
    {"history", "[clear]", 0, 1},
    {"calc", "expression ...", 1, MAX_ARGS},
    {"run", "hello|duet", 1, 1},
    {"clear", "", 0, 0},
    {"about", "", 0, 0},
    {"version", "", 0, 0},
    {"sysinfo", "", 0, 0},
    {"uptime", "", 0, 0},
    {"memory", "", 0, 0},
    {"cpu", "", 0, 0},
    {"date", "", 0, 0},
    {"time", "", 0, 0},
    {"reboot", "", 0, 0},
    {"shutdown", "", 0, 0}
};

static char history[TERMINAL_HISTORY_MAX][TERMINAL_LINE_MAX + 1];
static size_t next_history, history_count;

static void clear_history(void)
{
    memset(history, 0, sizeof history);
    next_history = history_count = 0;
}

void terminal_init(void)
{
    clear_history();
    fs_init();
}

const char *terminal_cwd(void)
{
    return fs_cwd();
}

const char *terminal_history(size_t age)
{
    if (age >= history_count)
        return NULL;
    return history[(next_history + TERMINAL_HISTORY_MAX - 1 - age) % TERMINAL_HISTORY_MAX];
}

static void remember(const char *line)
{
    memmove(history[next_history], line, strlen(line) + 1);
    next_history = (next_history + 1) % TERMINAL_HISTORY_MAX;
    if (history_count < TERMINAL_HISTORY_MAX)
        ++history_count;
}

const char *terminal_complete(const char *prefix)
{
    if (!prefix)
        return NULL;
    size_t length = strlen(prefix);
    const char *match = NULL;
    for (size_t i = 0; i < COUNT(commands); ++i) {
        if (strncmp(prefix, commands[i].name, length) == 0) {
            if (match)
                return NULL;
            match = commands[i].name;
        }
    }
    return match;
}

static void print_line(const char *text)
{
    terminal_output(text);
    terminal_output("\n");
}

static void number(size_t value)
{
    char digits[3 * sizeof(size_t) + 1];
    size_t i = sizeof digits - 1;
    digits[i] = '\0';
    do {
        digits[--i] = '0' + value % 10;
        value /= 10;
    } while (value);
    terminal_output(&digits[i]);
}

static const struct command *find_command(const char *name)
{
    for (size_t i = 0; i < COUNT(commands); ++i)
        if (strcmp(name, commands[i].name) == 0)
            return &commands[i];
    return NULL;
}

static void usage(const struct command *cmd)
{
    if (!cmd) {
        print_line("Unknown command. Type help for commands.");
        return;
    }
    terminal_output("Usage: ");
    terminal_output(cmd->name);
    if (*cmd->arguments)
        terminal_output(" ");
    print_line(cmd->arguments);
}

static bool space(char c)
{
    return c == ' ' || c == '\t';
}

/* Write compact arguments to a separate line-sized buffer. Each non-final
 * NUL replaces at least one separator. Quoted empty arguments are valid. */
static bool parse(const char *line, char *buffer, char **argv, size_t *argc)
{
    *argc = 0;
    while (*line) {
        if (space(*line)) {
            ++line;
            continue;
        }
        /* Search owns the remaining syntax, including literal quotes,
         * repeated spaces and punctuation inside phrases. */
        if (*argc == 1 && !strcmp(argv[0], "search")) {
            argv[(*argc)++] = buffer;
            strcpy(buffer, line);
            return true;
        }
        argv[(*argc)++] = buffer;
        char quote = 0;
        while (*line && (quote || !space(*line))) {
            char c = *line++;
            if (quote && c == quote)
                quote = 0;
            else if (!quote && (c == '"' || c == '\''))
                quote = c;
            else if (c == '\\' && quote != '\'') {
                if (!*line)
                    return false;
                *buffer++ = *line++;
            } else {
                *buffer++ = c;
            }
        }
        if (quote)
            return false;
        *buffer++ = '\0';
    }
    return true;
}

/* Arguments are contiguous after parsing. Join a trailing range in place. */
static char *join(char **args, size_t count)
{
    for (size_t i = 1; i < count; ++i)
        args[i][-1] = ' ';
    return args[0];
}

static enum fs_status list(const char *path)
{
    const struct fs_entry *dir;
    enum fs_status status = fs_open(path, &dir);
    if (status != FS_OK)
        return status;
    if (!dir->directory) {
        print_line(dir->name);
        return FS_OK;
    }
    size_t cursor = 0;
    const struct fs_entry *child;
    while ((child = fs_next(dir, &cursor)) != NULL) {
        terminal_output(child->name);
        print_line(child->directory ? "/" : "");
    }
    return FS_OK;
}

static enum fs_status cat(const char *path)
{
    const struct fs_entry *file;
    enum fs_status status = fs_open(path, &file);
    if (status != FS_OK)
        return status;
    if (file->directory)
        return FS_IS_DIR;
    terminal_output(file->text);
    if (!file->size || file->text[file->size - 1] != '\n')
        terminal_output("\n");
    return FS_OK;
}

static void search(const char *query)
{
    struct fs_match matches[FS_MAX_ENTRIES];
    struct fs_hint hint;
    size_t count = fs_search_hint(query, matches, COUNT(matches), &hint);
    if (!count) {
        print_line("No local matches.");
        if (hint.length) {
            terminal_output("Did you mean ");
            terminal_output(hint.word);
            print_line("?");
        }
        return;
    }
    for (size_t i = 0; i < count; ++i) {
        const struct fs_match *hit = &matches[i];
        print_line(hit->file->path);
        if (hit->file->drawing) {
            print_line("  Paint drawing    80 x 48    XPM2");
            continue;
        }
        if (!hit->file->size)
            continue;
        char preview[57];
        size_t start = hit->length && hit->offset > 16 ? hit->offset - 16 : 0;
        size_t n = 0;
        while (start + n < hit->file->size && n < sizeof preview - 1) {
            char c = hit->file->text[start + n];
            preview[n++] = c < ' ' ? ' ' : c;
        }
        preview[n] = '\0';
        terminal_output("  ");
        print_line(preview);
    }
}

/* Enter in console.c lands here. For 'write sky.txt winter solstice',
 * the parser splits the command into four arguments including its name.
 * join restores the space between the last two before fs_write runs. */
void terminal_execute(const char *line)
{
    if (!line)
        return;
    if (strlen(line) > TERMINAL_LINE_MAX) {
        print_line("Command too long.");
        return;
    }
    char buffer[TERMINAL_LINE_MAX + 1];
    char *argv[MAX_ARGS];
    size_t argc;
    if (!parse(line, buffer, argv, &argc)) {
        print_line("Unclosed quote or incomplete escape.");
        return;
    }
    if (!argc)
        return;
    const char *name = argv[0];
    const struct command *cmd = find_command(name);
    size_t n = argc - 1;
    char **args = argv + 1;
    if (!cmd || n < cmd->min || n > cmd->max) {
        usage(cmd);
        return;
    }

    if (strcmp(name, "history") == 0) {
        if (n && strcmp(args[0], "clear") == 0)
            clear_history();
        else if (n)
            usage(cmd);
        else
            for (size_t i = history_count; i; --i)
                print_line(terminal_history(i - 1));
        return;
    }
    if (strcmp(name, "search") == 0) {
        search(args[0]);
        return; /* Keep search terms out of command history. */
    }
    remember(line);

    enum fs_status status = FS_OK;
    if (strcmp(name, "help") == 0) {
        if (n) {
            usage(find_command(args[0]));
            return;
        }
        for (size_t i = 0; i < COUNT(commands); ++i) {
            terminal_output(commands[i].name);
            terminal_output((i + 1) % 6 == 0 || i + 1 == COUNT(commands) ? "\n" : "  ");
        }
        print_line("Try help <command>. Use disk to check Home storage.");
    } else if (strcmp(name, "echo") == 0) {
        print_line(n ? join(args, n) : "");
    } else if (strcmp(name, "index") == 0) {
        struct fs_index_stats stats = fs_index_stats();
        number(stats.files);
        terminal_output(" files indexed, ");
        number(stats.used);
        terminal_output(" of ");
        number(stats.buckets);
        print_line(" prefix buckets in use");
        number(stats.bytes);
        print_line(" bytes for postings and file pointers");
    } else if (strcmp(name, "disk") == 0) {
        terminal_output("RAM: ");
        number(fs_count());
        terminal_output("/");
        number(FS_MAX_ENTRIES);
        terminal_output(" slots, ");
        number(fs_bytes());
        terminal_output(" bytes used, ");
        number(FS_TEXT_MAX);
        print_line(" bytes per file.");
        if (home_writable()) {
            terminal_output("Home disk: 2 MiB. Snapshot #");
            number(home_generation());
            print_line(fs_home_dirty() ? " (changes in RAM)" : "");
            print_line("Run snapshot to keep saved files under " FS_HOME ".");
        } else {
            print_line(home_message());
        }
    } else if (strcmp(name, "snapshot") == 0) {
        if (home_save()) {
            terminal_output("Saved " FS_HOME " snapshot #");
            number(home_generation());
            print_line(". Other files remain in RAM.");
        } else {
            print_line(home_message());
        }
    } else if (strcmp(name, "pwd") == 0) {
        print_line(fs_cwd());
    } else if (strcmp(name, "cd") == 0) {
        status = fs_cd(n ? args[0] : FS_HOME);
    } else if (strcmp(name, "ls") == 0) {
        status = list(n ? args[0] : ".");
    } else if (strcmp(name, "cat") == 0) {
        status = cat(args[0]);
    } else if (strcmp(name, "mkdir") == 0) {
        status = fs_mkdir(args[0]);
    } else if (strcmp(name, "touch") == 0) {
        status = fs_touch(args[0]);
    } else if (strcmp(name, "write") == 0) {
        status = fs_write(args[0], join(args + 1, n - 1));
    } else if (strcmp(name, "append") == 0) {
        status = fs_append(args[0], join(args + 1, n - 1));
    } else if (strcmp(name, "rm") == 0) {
        status = fs_remove(args[0]);
    } else if (strcmp(name, "cp") == 0) {
        status = fs_copy(args[0], args[1]);
    } else if (strcmp(name, "mv") == 0) {
        status = fs_move(args[0], args[1]);
    } else if (!terminal_system(name, n ? join(args, n) : "")) {
        print_line("System command unavailable.");
    }
    if (status != FS_OK) {
        terminal_output(name);
        terminal_output(": ");
        print_line(fs_error(status));
    }
}
