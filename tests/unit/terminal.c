#include <yuti/fs.h>
#include <yuti/terminal.h>
#include <yuti/xpm.h>

#include <assert.h>
#include <stdio.h>
#include <string.h>

static char output[8192];

void terminal_output(const char *text)
{
    size_t used = strlen(output);
    assert(used + strlen(text) < sizeof output);
    strcpy(output + used, text);
}

/* Echo parsed arguments so the test can check quoting and dispatch.
 * Running the actual bundled programs requires the QEMU tests. */
bool terminal_system(const char *command, const char *args)
{
    if (strcmp(command, "calc") && strcmp(command, "wc") && strcmp(command, "letters") && strcmp(command, "run"))
        return false;
    terminal_output(args);
    return true;
}

static void run(const char *line, const char *expected)
{
    output[0] = '\0';
    terminal_execute(line);
    if (strcmp(output, expected) != 0)
        fprintf(stderr, "%s produced [%s] instead of [%s]\n", line, output, expected);
    assert(strcmp(output, expected) == 0);
}

static void test_navigation(void)
{
    fs_init();
    const struct fs_entry *file;
    assert(fs_open("/", &file) == FS_OK && file->directory);
    assert(fs_open("/missing", &file) == FS_NOT_FOUND && !file);
    assert(fs_cd("///../../") == FS_OK && strcmp(fs_cwd(), "/") == 0);
    assert(fs_mkdir("a/") == FS_OK);
    assert(fs_mkdir("./a") == FS_EXISTS);
    assert(fs_mkdir("a/b") == FS_OK);
    assert(fs_cd("a//./b/../b") == FS_OK);
    assert(strcmp(fs_cwd(), "/a/b") == 0);
    assert(fs_remove(".") == FS_BUSY);
    assert(fs_remove("/a") == FS_NOT_EMPTY);
    assert(fs_touch("missing/../bad") == FS_NO_PARENT);
    assert(fs_touch("file/") == FS_NOT_DIR);
    assert(fs_touch("") == FS_INVALID);
    assert(fs_write("bad\nname", "x") == FS_INVALID);
    assert(fs_write("test", "a\nb") == FS_OK);
    assert(fs_touch("test") == FS_OK);
    assert(fs_open("test", &file) == FS_OK && file->size == 3);
    assert(strcmp(file->text, "a\nb") == 0);
    assert(fs_cd("test") == FS_NOT_DIR);
    assert(fs_touch("test/../bad") == FS_NOT_DIR);
    assert(fs_copy("test", "test") == FS_EXISTS);
    assert(fs_copy(".", "target") == FS_IS_DIR);
    assert(fs_move("/a", "loop") == FS_INVALID);
    assert(fs_move("/a", "/renamed") == FS_OK);
    assert(strcmp(fs_cwd(), "/renamed/b") == 0);
    assert(fs_open("/renamed/b/test", &file) == FS_OK);
    assert(strcmp(file->name, "test") == 0 && strcmp(file->text, "a\nb") == 0);
    assert(fs_open("/renamed/b", &file) == FS_OK);
    size_t cursor = 0;
    const struct fs_entry *entry = fs_next(file, &cursor);
    assert(entry && strcmp(entry->name, "test") == 0);
    assert(!fs_next(file, &cursor));
    assert(fs_open("/docs/start.txt", &file) == FS_OK && file->read_only);
    assert(fs_move(file->path, "moved") == FS_READ_ONLY);
    assert(fs_remove("/docs/start.txt") == FS_READ_ONLY);
    assert(fs_write("/docs/start.txt", "") == FS_READ_ONLY);
    assert(fs_copy("/docs/start.txt", "copy") == FS_OK);
    assert(fs_append("copy", " edited") == FS_OK);
    assert(fs_mkdir("/docs/new") == FS_READ_ONLY);
    assert(fs_move("copy", "/system/new") == FS_READ_ONLY);
    assert(fs_remove("/") == FS_READ_ONLY);
    assert(fs_move("/temp", "/old") == FS_READ_ONLY);
}

static void test_limits(void)
{
    fs_init();
    char text[FS_TEXT_MAX + 2];
    memset(text, 'x', sizeof text);
    text[FS_NAME_MAX + 1] = '\0';
    assert(fs_touch(text) == FS_TOO_LONG);
    text[FS_NAME_MAX] = '\0';
    assert(fs_mkdir("/a") == FS_OK);
    assert(fs_mkdir("/longname") == FS_OK);
    assert(fs_cd("/a") == FS_OK);
    for (int i = 0; i < 3; ++i) {
        assert(fs_mkdir(text) == FS_OK);
        assert(fs_cd(text) == FS_OK);
    }
    assert(fs_touch(text) == FS_TOO_LONG);
    text[FS_PATH_MAX - strlen(fs_cwd()) - 1] = '\0';
    assert(fs_touch(text) == FS_OK);
    assert(fs_move("/a", "/longname/nested") == FS_TOO_LONG);
    const struct fs_entry *entry;
    assert(fs_open(text, &entry) == FS_OK && strlen(entry->path) == FS_PATH_MAX);
    assert(fs_cd(FS_HOME) == FS_OK);
    size_t bytes = fs_bytes();
    memset(text, 'a', sizeof text);
    text[FS_TEXT_MAX + 1] = '\0';
    assert(fs_write("large", text) == FS_TOO_LARGE);
    assert(fs_open("large", &entry) == FS_NOT_FOUND);
    assert(fs_write("empty", "") == FS_OK);
    text[FS_TEXT_MAX] = '\0';
    assert(fs_write("large", text) == FS_OK);
    assert(fs_append("large", "a") == FS_TOO_LARGE);
    assert(fs_bytes() == bytes + FS_TEXT_MAX);
    assert(fs_open("large", &entry) == FS_OK && strcmp(entry->text, text) == 0);
    size_t slots = FS_MAX_ENTRIES - fs_count();
    for (size_t i = 0; i < slots; ++i) {
        char name[32];
        snprintf(name, sizeof name, "item%zu", i);
        assert(fs_touch(name) == FS_OK);
    }
    assert(fs_count() == FS_MAX_ENTRIES);
    assert(fs_write("overflow", "new") == FS_FULL);
    assert(fs_mkdir("overflow") == FS_FULL);
    assert(fs_write("large", "small") == FS_OK);
    assert(fs_remove("large") == FS_OK);
    assert(fs_write("replacement", "new") == FS_OK);
    assert(fs_bytes() == bytes + 3);
}

static void test_index(void)
{
    fs_init();
    struct fs_match matches[FS_MAX_ENTRIES];
    assert(fs_search("keyb", matches, 64) >= 2);
    assert(fs_search("KEYBOARD,inter", matches, 64) == 1);
    assert(strcmp(matches[0].file->path, "/docs/interrupts.txt") == 0);
    assert(fs_search("!!!", matches, 64) == 0);
    assert(fs_search("key", matches, 0) == 0);
    assert(fs_mkdir("alpha") == FS_OK);
    assert(fs_write("alpha/one", "first\nSeQuOiA and custard") == FS_OK);
    assert(fs_write("alpha/sequoia.txt", "Second") == FS_OK);
    assert(fs_search("seq", matches, 1) == 1);
    assert(strcmp(matches[0].file->name, "sequoia.txt") == 0);
    assert(fs_search("sequoia", matches, 64) == 2);
    assert(matches[0].score > matches[1].score);
    assert(matches[0].length == 0 && matches[1].length == 7 && matches[1].offset == 6);
    assert(fs_search("sequoia cust", matches, 64) == 1);
    assert(fs_write("alpha/one", "abcdefghXY") == FS_OK);
    assert(fs_search("cust", matches, 64) == 0);
    assert(fs_search("abcdefghZZ", matches, 64) == 0); /* shared prefix bucket */
    assert(fs_search("abcdefghx", matches, 64) == 1);
    assert(fs_move("alpha", "zeta") == FS_OK);
    assert(fs_search("alpha", matches, 64) == 0);
    assert(fs_search("zeta", matches, 64) == 2);
    assert(fs_copy("zeta/one", "other") == FS_OK);
    assert(fs_search("abcdefgh", matches, 64) == 2);
    assert(fs_remove("other") == FS_OK);
    assert(fs_search("abcdefgh", matches, 64) == 1);
    fs_init();
    assert(fs_search("zeta", matches, 64) == 0);
}

static void test_commands(void)
{
    terminal_init();
    run("  ", "");
    run("snapshot", "RAM only. Files disappear on reboot.\n");
    run("snapshot now", "Usage: snapshot\n");
    run("pwd", "/home/Harsh\n");
    run("mkdir 'New folder'", "");
    run("cd New\\ folder", "");
    assert(strcmp(terminal_cwd(), "/home/Harsh/New folder") == 0);
    run("write \"my note\" 'cat  dog' test", "");
    run("append 'my note' \" #2\"", "");
    run("cat 'my note'", "cat  dog test #2\n");
    run("cp 'my note' tmp", "");
    run("mv tmp note", "");
    run("ls", "my note\nnote\n");
    run("rm 'my note'", "");
    run("search DOG", "/home/Harsh/New folder/note\n  cat  dog test #2\n");
    run("search in:home \"cat  dog\"", "/home/Harsh/New folder/note\n  cat  dog test #2\n");
    run("search in:home \"cat dog\"", "No local matches.\n");
    run("search in:docs \"cat  dog\"", "No local matches.\n");
    assert(strcmp(terminal_history(0), "rm 'my note'") == 0);
    struct xpm_image art = {0};
    char data[FS_TEXT_MAX + 1];
    assert(xpm_encode(&art, data));
    assert(fs_write("note", data) == FS_OK);
    run("search type:paint in:home", "/home/Harsh/New folder/note\n  Paint drawing    80 x 48    XPM2\n");
    run("search in:home type:text", "No local matches.\n");
    run("write note ''", "");
    run("cat note", "\n");
    run("rm note", "");
    run("cd", "");
    run("rm 'New folder'", "");
    run("cat missing", "cat: not found\n");
    run("help cp", "Usage: cp file new-path\n");
    run("cp missing", "Usage: cp file new-path\n");
    run("echo \"unfinished", "Unclosed quote or incomplete escape.\n");
    run("echo xyz\\", "Unclosed quote or incomplete escape.\n");
    run("calc 1 + 2", "1 + 2");
    run("wc", "Usage: wc path\n");
    run("letters", "Usage: letters path\n");
    run("letters one two", "Usage: letters path\n");
    run("letters 'my note'", "my note");
    run("wc one two", "Usage: wc path\n");
    run("wc 'my note'", "my note");
    run("help run", "Usage: run hello|duet\n");
    run("run", "Usage: run hello|duet\n");
    run("run hello extra", "Usage: run hello|duet\n");
    run("run duet", "duet");
    run("uptime", "System command unavailable.\n");
    run("bogus", "Unknown command. Type help for commands.\n");
    assert(!terminal_complete("c"));
    assert(strcmp(terminal_complete("mk"), "mkdir") == 0);
    run("search in:docs keybaord", "No local matches.\nDid you mean Keyboard?\n");
    run("history clear", "");
    assert(!terminal_history(0));
    run("echo hi", "hi\n");
    run("history", "echo hi\n");
    for (size_t i = 0; i < TERMINAL_HISTORY_MAX; ++i)
        run("pwd", "/home/Harsh\n");
    assert(strcmp(terminal_history(TERMINAL_HISTORY_MAX - 1), "pwd") == 0);
    assert(!terminal_history(TERMINAL_HISTORY_MAX));
    char long_line[TERMINAL_LINE_MAX + 2];
    for (size_t i = 0; i < sizeof long_line; ++i)
        long_line[i] = i % 2 ? ' ' : 'x';
    long_line[TERMINAL_LINE_MAX + 1] = '\0';
    run(long_line, "Command too long.\n");
    long_line[TERMINAL_LINE_MAX] = '\0';
    run(long_line, "Unknown command. Type help for commands.\n");
}

int main(void)
{
    test_navigation();
    test_limits();
    test_index();
    test_commands();
    puts("PASS RAM filesystem, indexed search, terminal commands and history");
    return 0;
}
