#ifndef COLLECTOR_H
#define COLLECTOR_H

// 자식 프로세스에서 프로세스 정보를 수집하고 전송
int send_process_list(int write_fd);

#endif
