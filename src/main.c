#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <time.h>

#include "process.h"
#include "ipc.h"

#define MAX_PROCESSES 4096

enum {
    COL_PID,
    COL_NAME,
    COL_CPU,
    COL_MEMORY,
    COL_RSS,
    NUM_COLS
};

static GtkListStore *store;
static GtkTreeModelFilter *filter_model;
static GtkWidget *search_entry;
static GtkWidget *status_label;
static GtkWidget *tree_view;

static ProcessInfo previous[MAX_PROCESSES];
static int previous_count = 0;
static struct timespec previous_time;
static int first_update = 1;
static unsigned long total_memory = 0;

// 로그 파일에 작업 기록
static void write_log(const char *message)
{
    FILE *fp = fopen("logs/taskmanager.log", "a");

    if (fp == NULL)
        return;

    time_t now = time(NULL);
    struct tm *t = localtime(&now);

    if (t != NULL) {
        fprintf(fp, "[%04d-%02d-%02d %02d:%02d:%02d] %s\n",
                t->tm_year + 1900, t->tm_mon + 1, t->tm_mday,
                t->tm_hour, t->tm_min, t->tm_sec, message);
    }

    fclose(fp);
}

// 이전 측정값에서 PID 검색
static int find_previous(int pid)
{
    for (int i = 0; i < previous_count; i++) {
        if (previous[i].pid == pid)
            return i;
    }

    return -1;
}

// 검색 조건에 맞는 프로세스만 표시
static gboolean filter_visible(GtkTreeModel *model,
                               GtkTreeIter *iter,
                               gpointer data)
{
    (void)data;

    const char *query =
        gtk_entry_get_text(GTK_ENTRY(search_entry));

    if (query == NULL || query[0] == '\0')
        return TRUE;

    int pid;
    char *name;

    gtk_tree_model_get(model, iter,
                       COL_PID, &pid,
                       COL_NAME, &name,
                       -1);

    char pid_text[32];
    snprintf(pid_text, sizeof(pid_text), "%d", pid);

    char *lower_name = g_ascii_strdown(name ? name : "", -1);
    char *lower_query = g_ascii_strdown(query, -1);

    gboolean visible =
        strstr(pid_text, query) != NULL ||
        strstr(lower_name, lower_query) != NULL;

    g_free(lower_name);
    g_free(lower_query);
    g_free(name);

    return visible;
}

// 프로세스 목록 새로고침
static gboolean refresh_processes(gpointer data)
{
    (void)data;

    ProcessInfo processes[MAX_PROCESSES];

    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);

    int count = collect_processes(processes, MAX_PROCESSES);

    if (count < 0) {
        gtk_label_set_text(GTK_LABEL(status_label),
                           "프로세스 정보를 가져오지 못했습니다");
        return TRUE;
    }

    double elapsed = 0.0;

    if (!first_update) {
        elapsed = (now.tv_sec - previous_time.tv_sec) +
                  (now.tv_nsec - previous_time.tv_nsec) / 1e9;
    }

    long ticks_per_second = sysconf(_SC_CLK_TCK);

    gtk_list_store_clear(store);

    for (int i = 0; i < count; i++) {
        double cpu = 0.0;

        // 이전 측정값과 비교하여 CPU 사용률 계산
        int old_index = find_previous(processes[i].pid);

        if (!first_update && old_index >= 0 &&
            elapsed > 0.0 && ticks_per_second > 0) {

            unsigned long long old_ticks =
                previous[old_index].cpu_ticks;

            if (processes[i].cpu_ticks >= old_ticks) {
                cpu = (double)(
                    processes[i].cpu_ticks - old_ticks
                ) / ticks_per_second / elapsed * 100.0;
            }
        }

        // 프로세스 메모리 사용률 계산
        double memory = 0.0;

        if (total_memory > 0) {
            memory = (double)processes[i].rss_kb /
                     total_memory * 100.0;
        }

        char cpu_text[32];
        char memory_text[32];
        char rss_text[32];

        snprintf(cpu_text, sizeof(cpu_text), "%.2f", cpu);
        snprintf(memory_text, sizeof(memory_text), "%.2f", memory);
        snprintf(rss_text, sizeof(rss_text), "%lu",
                 processes[i].rss_kb);

        GtkTreeIter iter;

        gtk_list_store_append(store, &iter);

        gtk_list_store_set(store, &iter,
                           COL_PID, processes[i].pid,
                           COL_NAME, processes[i].name,
                           COL_CPU, cpu_text,
                           COL_MEMORY, memory_text,
                           COL_RSS, rss_text,
                           -1);
    }

    // 다음 CPU 사용률 계산을 위해 이전 값 저장
    memcpy(previous, processes, sizeof(ProcessInfo) * count);
    previous_count = count;
    previous_time = now;
    first_update = 0;

    char message[128];

    snprintf(message, sizeof(message),
             "실행 중인 프로세스: %d개 | 1초마다 자동 갱신", count);

    gtk_label_set_text(GTK_LABEL(status_label), message);

    gtk_tree_model_filter_refilter(filter_model);

    return TRUE;
}

// 검색어 변경 시 목록 필터링
static void search_changed(GtkEditable *editable, gpointer data)
{
    (void)editable;
    (void)data;

    gtk_tree_model_filter_refilter(filter_model);
}

// 새로고침 버튼 처리
static void refresh_clicked(GtkButton *button, gpointer data)
{
    (void)button;
    (void)data;

    refresh_processes(NULL);
}

// 선택한 프로세스 종료
static void kill_selected(GtkButton *button, gpointer data)
{
    (void)button;

    GtkWidget *window = GTK_WIDGET(data);

    GtkTreeSelection *selection =
        gtk_tree_view_get_selection(GTK_TREE_VIEW(tree_view));

    GtkTreeModel *model;
    GtkTreeIter iter;

    if (!gtk_tree_selection_get_selected(selection,
                                         &model, &iter)) {
        GtkWidget *dialog = gtk_message_dialog_new(
            GTK_WINDOW(window),
            GTK_DIALOG_MODAL,
            GTK_MESSAGE_WARNING,
            GTK_BUTTONS_OK,
            "종료할 프로세스를 선택해 주세요"
        );

        gtk_dialog_run(GTK_DIALOG(dialog));
        gtk_widget_destroy(dialog);
        return;
    }

    int pid;

    gtk_tree_model_get(model, &iter, COL_PID, &pid, -1);

    // 시스템 핵심 프로세스와 프로그램 자체 종료 방지
    if (pid <= 1 || pid == getpid()) {
        GtkWidget *dialog = gtk_message_dialog_new(
            GTK_WINDOW(window),
            GTK_DIALOG_MODAL,
            GTK_MESSAGE_WARNING,
            GTK_BUTTONS_OK,
            "이 프로세스는 종료할 수 없습니다"
        );

        gtk_dialog_run(GTK_DIALOG(dialog));
        gtk_widget_destroy(dialog);
        return;
    }

    GtkWidget *confirm = gtk_message_dialog_new(
        GTK_WINDOW(window),
        GTK_DIALOG_MODAL,
        GTK_MESSAGE_QUESTION,
        GTK_BUTTONS_YES_NO,
        "PID %d 프로세스를 종료하시겠습니까?", pid
    );

    int response = gtk_dialog_run(GTK_DIALOG(confirm));
    gtk_widget_destroy(confirm);

    if (response != GTK_RESPONSE_YES)
        return;

    if (kill(pid, SIGTERM) == 0) {
        char message[128];

        snprintf(message, sizeof(message),
                 "PID %d 프로세스 종료 요청", pid);

        write_log(message);
    } else {
        perror("kill");

        GtkWidget *dialog = gtk_message_dialog_new(
            GTK_WINDOW(window),
            GTK_DIALOG_MODAL,
            GTK_MESSAGE_ERROR,
            GTK_BUTTONS_OK,
            "프로세스 종료 실패: 권한이 없거나 이미 종료되었습니다"
        );

        gtk_dialog_run(GTK_DIALOG(dialog));
        gtk_widget_destroy(dialog);
    }

    refresh_processes(NULL);
}

// 프로세스 목록 열 생성
static void add_text_column(GtkTreeView *tree,
                            const char *title,
                            int column_id)
{
    GtkCellRenderer *renderer = gtk_cell_renderer_text_new();

    GtkTreeViewColumn *column =
        gtk_tree_view_column_new_with_attributes(
            title, renderer, "text", column_id, NULL
        );

    gtk_tree_view_append_column(tree, column);
}

// 프로그램 실행 시작 지점
int main(int argc, char *argv[])
{
    (void)argv;

    gtk_init(&argc, &argv);

    // 시스템 전체 메모리 조회
    total_memory = get_total_memory();

    // 프로세스 목록 저장 모델 생성
    store = gtk_list_store_new(
        NUM_COLS,
        G_TYPE_INT,
        G_TYPE_STRING,
        G_TYPE_STRING,
        G_TYPE_STRING,
        G_TYPE_STRING
    );

    // 검색 필터 모델 생성
    filter_model = GTK_TREE_MODEL_FILTER(
        gtk_tree_model_filter_new(GTK_TREE_MODEL(store), NULL)
    );

    gtk_tree_model_filter_set_visible_func(
        filter_model, filter_visible, NULL, NULL
    );

    // 메인 창 생성
    GtkWidget *window = gtk_window_new(GTK_WINDOW_TOPLEVEL);

    gtk_window_set_title(GTK_WINDOW(window),
                         "Linux Task Manager");

    gtk_window_set_default_size(GTK_WINDOW(window), 850, 550);
    gtk_container_set_border_width(GTK_CONTAINER(window), 10);

    g_signal_connect(window, "destroy",
                     G_CALLBACK(gtk_main_quit), NULL);

    // 전체 레이아웃 생성
    GtkWidget *vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_add(GTK_CONTAINER(window), vbox);

    // 제목 표시
    GtkWidget *title = gtk_label_new("Linux Task Manager");
    gtk_widget_set_halign(title, GTK_ALIGN_START);

    gtk_box_pack_start(GTK_BOX(vbox), title, FALSE, FALSE, 4);

    // 검색 입력창 생성
    search_entry = gtk_search_entry_new();

    gtk_entry_set_placeholder_text(
        GTK_ENTRY(search_entry),
        "PID 또는 프로세스 이름 검색"
    );

    gtk_box_pack_start(GTK_BOX(vbox), search_entry,
                       FALSE, FALSE, 4);

    g_signal_connect(search_entry, "changed",
                     G_CALLBACK(search_changed), NULL);

    // 프로세스 목록 생성
    tree_view = gtk_tree_view_new_with_model(
        GTK_TREE_MODEL(filter_model)
    );

    add_text_column(GTK_TREE_VIEW(tree_view), "PID", COL_PID);
    add_text_column(GTK_TREE_VIEW(tree_view), "PROCESS", COL_NAME);
    add_text_column(GTK_TREE_VIEW(tree_view), "CPU (%)", COL_CPU);
    add_text_column(GTK_TREE_VIEW(tree_view), "MEMORY (%)", COL_MEMORY);
    add_text_column(GTK_TREE_VIEW(tree_view), "RSS (KB)", COL_RSS);

    // 스크롤 영역 생성
    GtkWidget *scroll = gtk_scrolled_window_new(NULL, NULL);

    gtk_scrolled_window_set_policy(
        GTK_SCROLLED_WINDOW(scroll),
        GTK_POLICY_AUTOMATIC,
        GTK_POLICY_AUTOMATIC
    );

    gtk_container_add(GTK_CONTAINER(scroll), tree_view);

    gtk_box_pack_start(GTK_BOX(vbox), scroll, TRUE, TRUE, 4);

    // 버튼 영역 생성
    GtkWidget *hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);

    GtkWidget *refresh_button =
        gtk_button_new_with_label("새로고침");

    GtkWidget *kill_button =
        gtk_button_new_with_label("프로세스 종료");

    gtk_box_pack_start(GTK_BOX(hbox), refresh_button,
                       FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(hbox), kill_button,
                       FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(vbox), hbox, FALSE, FALSE, 4);

    g_signal_connect(refresh_button, "clicked",
                     G_CALLBACK(refresh_clicked), NULL);

    g_signal_connect(kill_button, "clicked",
                     G_CALLBACK(kill_selected), window);

    // 상태 표시
    status_label = gtk_label_new("프로세스 정보를 불러오는 중...");
    gtk_widget_set_halign(status_label, GTK_ALIGN_START);

    gtk_box_pack_start(GTK_BOX(vbox), status_label,
                       FALSE, FALSE, 4);

    // 첫 프로세스 목록 조회
    refresh_processes(NULL);

    // 1초마다 자동 갱신
    g_timeout_add_seconds(1, refresh_processes, NULL);

    gtk_widget_show_all(window);
    gtk_main();

    return 0;
}
