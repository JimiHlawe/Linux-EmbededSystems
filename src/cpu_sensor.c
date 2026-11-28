#include <stdio.h>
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
    CpuData cpu_data;
    mqd_t mq;
    unsigned int priority;

    signal(SIGTERM, stop_program);
    signal(SIGINT, stop_program);

    // Open message queue
    mq = mq_open(CPU_QUEUE_NAME, O_WRONLY | O_NONBLOCK);

    if (mq == (mqd_t)-1) {
        perror("mq_open");
        return 1;
    }

    while (running) {

        file = fopen("/proc/loadavg", "r");

        if (file == NULL) {
            perror("loadavg");
            mq_close(mq);
            return 1;
        }

        // Read CPU load
        if (fscanf(file, "%lf %lf %lf",
                   &cpu_data.load1,
                   &cpu_data.load5,
                   &cpu_data.load15) != 3) {

            fclose(file);
            mq_close(mq);
            return 1;
        }

        fclose(file);

        // Set message priority
        if (cpu_data.load1 > 1.50)
            priority = 10;
        else
            priority = 1;

        // Send CPU data
        if (mq_send(mq, (char *)&cpu_data, sizeof(cpu_data), priority) == -1 &&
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
