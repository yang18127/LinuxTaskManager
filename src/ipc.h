#ifndef IPC_H
#define IPC_H

#include "process.h"

#define MAX_PROCESSES 4096

// 자식 프로세스 생성 및 데이터 수신
int collect_processes(ProcessInfo processes[], int max_count);

#endif
