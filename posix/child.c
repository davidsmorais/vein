// Running other programs, without a shell.
#include "posix.h"
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

// Runs argv with `input` on stdin, captures stdout into a Blob (NULL out = discard). Returns exit status or -1.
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

// Starts a program in `dir` and leaves it to itself.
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
