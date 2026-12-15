#ifndef PROCESS_H
#define PROCESS_H

#define NAME_SIZE 256

// 프로세스 정보 구조체
typedef struct {
    int pid;
    char name[NAME_SIZE];
    unsigned long long cpu_ticks;
    unsigned long rss_kb;
} ProcessInfo;

// 전체 프로세스 목록 조회
int get_process_list(ProcessInfo processes[], int max_count);

// 시스템 전체 메모리 크기 조회
unsigned long get_total_memory(void);

#endif
