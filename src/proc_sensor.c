#include <stdio.h>
#include <dirent.h>
#include <unistd.h>
#include <fcntl.h>
#include <mqueue.h>
#include <signal.h>
#include <errno.h>
#include <sysmon_ipc.h>

volatile sig_atomic_t running = 1;

void stop_program(int sig)
{
    (void)sig;
    running = 0;
}

int main(void)
{
    DIR *dir;
    struct dirent *entry;
    ProcData process_data;
    mqd_t mq;
    int i, is_pid;

    signal(SIGTERM, stop_program);
    signal(SIGINT, stop_program);

    // Open message queue
    mq = mq_open(PROC_QUEUE_NAME, O_WRONLY | O_NONBLOCK);

    if (mq == (mqd_t)-1) {
        perror("mq_open");
        return 1;
    }

    while (running) {

        process_data.total_procs = 0;

        dir = opendir("/proc");

        if (dir == NULL) {
            perror("opendir");
            mq_close(mq);
            return 1;
        }

        // Count processes
        while ((entry = readdir(dir)) != NULL) {

            is_pid = 1;

            for (i = 0; entry->d_name[i] != '\0'; i++) {

                if (entry->d_name[i] < '0' ||
                    entry->d_name[i] > '9') {

                    is_pid = 0;
                    break;
                }
            }

            if (is_pid == 1)
                process_data.total_procs++;
        }

        closedir(dir);

        // Send process data
        if (mq_send(mq, (char *)&process_data,
                    sizeof(process_data), 1) == -1 &&
            errno != EAGAIN && running) {

            perror("mq_send");
            mq_close(mq);
            return 1;
        }

        sleep(1);
    }

    mq_close(mq);

    return 0;
}
