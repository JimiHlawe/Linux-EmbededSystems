#include <stdio.h>
#include <string.h>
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
    FILE *file;
    MemData memory;
    char line[256];
    char name[50];
    long value;
    mqd_t mq;

    signal(SIGTERM, stop_program);
    signal(SIGINT, stop_program);

    // Open message queue
    mq = mq_open(MEM_QUEUE_NAME, O_WRONLY | O_NONBLOCK);

    if (mq == (mqd_t)-1) {
        perror("mq_open");
        return 1;
    }

    while (running) {

        memory = (MemData){0};

        file = fopen("/proc/meminfo", "r");

        if (file == NULL) {
            perror("meminfo");
            mq_close(mq);
            return 1;
        }

        // Read memory values
        while (fgets(line, sizeof(line), file) != NULL) {

            if (sscanf(line, "%49s %ld", name, &value) == 2) {

                if (strcmp(name, "MemTotal:") == 0)
                    memory.mem_total = value;

                if (strcmp(name, "MemFree:") == 0)
                    memory.mem_free = value;

                if (strcmp(name, "MemAvailable:") == 0)
                    memory.mem_avail = value;

                if (strcmp(name, "SwapTotal:") == 0)
                    memory.swap_total = value;

                if (strcmp(name, "SwapFree:") == 0)
                    memory.swap_free = value;
            }
        }

        fclose(file);

        // Send memory data
        if (mq_send(mq, (char *)&memory, sizeof(memory), 1) == -1 &&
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
