#include <unistd.h>
#include <stdlib.h>
#include <errno.h>
#include <sys/wait.h>
#include <stdio.h>

#include "ipc.h"
#include "collector.h"

// 파이프에서 모든 데이터 읽기
static int read_all(int fd, void *buffer, size_t size)
{
    char *ptr = buffer;
    size_t total = 0;

    while (total < size) {
        ssize_t n = read(fd, ptr + total, size - total);

        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }

        if (n == 0)
            return -1;

        total += n;
    }

    return 0;
}

// 자식 프로세스 생성 및 프로세스 정보 수신
int collect_processes(ProcessInfo processes[], int max_count)
{
    int pipe_fd[2];

    // 파이프 생성
    if (pipe(pipe_fd) == -1) {
        perror("pipe");
        return -1;
    }

    // 자식 프로세스 생성
    pid_t pid = fork();

    if (pid < 0) {
        perror("fork");
        close(pipe_fd[0]);
        close(pipe_fd[1]);
        return -1;
    }

    if (pid == 0) {
        // 자식 프로세스
        close(pipe_fd[0]);

        int result = send_process_list(pipe_fd[1]);

        close(pipe_fd[1]);
        _exit(result == 0 ? 0 : 1);
    }

    // 부모 프로세스
    close(pipe_fd[1]);

    int count;

    if (read_all(pipe_fd[0], &count, sizeof(count)) < 0)
        count = -1;

    if (count < 0 || count > max_count) {
        count = -1;
    } else if (read_all(pipe_fd[0], processes,
                        sizeof(ProcessInfo) * count) < 0) {
        count = -1;
    }

    close(pipe_fd[0]);

    // 자식 프로세스 종료 대기
    int status;
    waitpid(pid, &status, 0);

    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
        return -1;

    return count;
}
