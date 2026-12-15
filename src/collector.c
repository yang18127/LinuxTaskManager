#include <unistd.h>
#include <errno.h>

#include "collector.h"
#include "process.h"

#define MAX_PROCESSES 4096

// 데이터를 모두 파이프에 기록
static int write_all(int fd, const void *buffer, size_t size)
{
    const char *ptr = buffer;
    size_t total = 0;

    while (total < size) {
        ssize_t n = write(fd, ptr + total, size - total);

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

// 프로세스 정보 수집 및 전송
int send_process_list(int write_fd)
{
    ProcessInfo processes[MAX_PROCESSES];

    int count = get_process_list(processes, MAX_PROCESSES);

    if (count < 0)
        return -1;

    // 프로세스 개수 전송
    if (write_all(write_fd, &count, sizeof(count)) < 0)
        return -1;

    // 프로세스 정보 전송
    if (write_all(write_fd, processes,
                  sizeof(ProcessInfo) * count) < 0)
        return -1;

    return 0;
}
