#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <ctype.h>

#include "process.h"

// 프로세스의 CPU 누적 시간 조회
static unsigned long long get_cpu_ticks(int pid)
{
    char path[64];
    char buffer[1024];
    FILE *fp;

    snprintf(path, sizeof(path), "/proc/%d/stat", pid);

    fp = fopen(path, "r");
    if (fp == NULL)
        return 0;

    if (fgets(buffer, sizeof(buffer), fp) == NULL) {
        fclose(fp);
        return 0;
    }

    fclose(fp);

    // 프로세스 이름 뒤에서 필드 파싱
    char *ptr = strrchr(buffer, ')');
    if (ptr == NULL)
        return 0;

    ptr += 2;

    char *token = strtok(ptr, " ");
    int field = 3;
    unsigned long long utime = 0;
    unsigned long long stime = 0;

    while (token != NULL) {
        if (field == 14)
            utime = strtoull(token, NULL, 10);

        if (field == 15) {
            stime = strtoull(token, NULL, 10);
            break;
        }

        token = strtok(NULL, " ");
        field++;
    }

    return utime + stime;
}

// 프로세스의 RSS 메모리 조회
static unsigned long get_memory_kb(int pid)
{
    char path[64];
    char line[256];
    FILE *fp;
    unsigned long memory = 0;

    snprintf(path, sizeof(path), "/proc/%d/status", pid);

    fp = fopen(path, "r");
    if (fp == NULL)
        return 0;

    while (fgets(line, sizeof(line), fp) != NULL) {
        if (strncmp(line, "VmRSS:", 6) == 0) {
            sscanf(line + 6, "%lu", &memory);
            break;
        }
    }

    fclose(fp);
    return memory;
}

// 실행 중인 프로세스 목록 조회
int get_process_list(ProcessInfo processes[], int max_count)
{
    DIR *dir;
    struct dirent *entry;
    int count = 0;

    dir = opendir("/proc");

    if (dir == NULL) {
        perror("opendir");
        return -1;
    }

    while ((entry = readdir(dir)) != NULL && count < max_count) {

        // 숫자로 시작하지 않는 항목은 제외
        if (!isdigit((unsigned char)entry->d_name[0]))
            continue;

        int pid = atoi(entry->d_name);

        char path[64];
        snprintf(path, sizeof(path), "/proc/%d/comm", pid);

        FILE *fp = fopen(path, "r");
        if (fp == NULL)
            continue;

        if (fgets(processes[count].name,
                  NAME_SIZE, fp) == NULL) {
            fclose(fp);
            continue;
        }

        fclose(fp);

        // 프로세스 이름의 개행 문자 제거
        processes[count].name[
            strcspn(processes[count].name, "\n")
        ] = '\0';

        processes[count].pid = pid;
        processes[count].cpu_ticks = get_cpu_ticks(pid);
        processes[count].rss_kb = get_memory_kb(pid);

        count++;
    }

    closedir(dir);
    return count;
}

// 시스템 전체 메모리 크기 조회
unsigned long get_total_memory(void)
{
    FILE *fp = fopen("/proc/meminfo", "r");
    char line[256];
    unsigned long total = 0;

    if (fp == NULL)
        return 0;

    while (fgets(line, sizeof(line), fp) != NULL) {
        if (sscanf(line, "MemTotal: %lu", &total) == 1)
            break;
    }

    fclose(fp);
    return total;
}
