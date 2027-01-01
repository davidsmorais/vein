// Runs other programs, without a shell.
#include "posix.h"
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

// Runs argv with `input` on stdin and captures stdout into a Blob (NULL out = discard). Returns the exit status or -1.
int run_capture(char *const argv[], const char *input, Blob **out) {
    int inpipe[2] = {-1, -1}, outpipe[2] = {-1, -1};
    if (input && pipe(inpipe) != 0) return -1;
    if (out && pipe(outpipe) != 0) return -1;
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        if (input) { dup2(inpipe[0], 0); close(inpipe[0]); close(inpipe[1]); }
        if (out) { dup2(outpipe[1], 1); close(outpipe[0]); close(outpipe[1]); }
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) { if (!out) dup2(devnull, 1); dup2(devnull, 2); }
        execvp(argv[0], argv);
        _exit(127);
    }
    if (input) {
        close(inpipe[0]);
        size_t left = strlen(input);
        const char *p = input;
        while (left) { ssize_t w = write(inpipe[1], p, left); if (w <= 0) break; p += w; left -= (size_t)w; }
        close(inpipe[1]);
    }
    Blob *b = NULL;
    if (out) {
        close(outpipe[1]);
        b = blob_new();
        char buf[8192]; ssize_t r;
        while ((r = read(outpipe[0], buf, sizeof buf)) > 0) blob_put(b, buf, (size_t)r);
        close(outpipe[0]);
        *out = b;
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

// Starts a program in `dir` and does not wait for it.
uint32_t launch_in(const char *dir, char *const argv[]) {
    pid_t pid = fork();
    if (pid < 0) return error_code(errno);
    if (pid == 0) {
        setsid();
        if (dir && chdir(dir) != 0) _exit(126);
        execvp(argv[0], argv);
        _exit(127);
    }
    return 0;
}

// Starts a program and does not wait for it. `command` is its name and its arguments, with a NUL after
// each one. A pipe that closes automatically when the program runs tells if the start was successful.
uint32_t vein_launch(const uint8_t *command, size_t n) {
    char *text = dup_range(command, n);
    size_t count = 0;
    for (size_t i = 0; i < n; i++) if (!command[i]) count++;
    char **argv = calloc(count + 1, sizeof *argv);
    int told[2] = {-1, -1};
    uint32_t err = !text || !argv || !count ? ENOMEM : pipe(told) != 0 ? error_code(errno) : 0;
    if (!err) {
        char *at = text;
        for (size_t i = 0; i < count; i++, at += strlen(at) + 1) argv[i] = at;
        fcntl(told[1], F_SETFD, FD_CLOEXEC);
        pid_t pid = fork();
        if (pid == 0) {
            // A second child, so that no process must wait for the program itself.
            if (fork() != 0) _exit(0);
            setsid();
            close(told[0]);
            execvp(argv[0], argv);
            int why = errno;
            ssize_t sent = write(told[1], &why, sizeof why);
            _exit(sent < 0 ? 126 : 127);
        }
        int why = 0;
        close(told[1]);
        if (pid < 0) err = error_code(errno);
        else {
            waitpid(pid, NULL, 0);
            if (read(told[0], &why, sizeof why) == sizeof why) err = error_code(why);
        }
        close(told[0]);
    }
    free(argv);
    free(text);
    return err;
}

// Only Windows has named pipes that programs listen on.
uint32_t vein_pipe_send(const uint8_t *pipe, size_t pn, const uint8_t *text, size_t tn) { (void)pipe; (void)pn; (void)text; (void)tn; return NOT_SUPPORTED; }
