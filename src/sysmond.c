#include <stdio.h>
#include <unistd.h>
#include <signal.h>
#include <fcntl.h>
#include <errno.h>
#include <mqueue.h>
#include <sys/wait.h>
#include <sysmon_ipc.h>

extern char **environ;

volatile sig_atomic_t running = 1;

// Sensor information
typedef struct {
    char *program;
    char *queue_name;
    long size;
    mqd_t mq;
    pid_t pid;
    int restarts;
} Sensor;

Sensor sensors[3] = {
    {"./bin/mem_sensor", MEM_QUEUE_NAME, sizeof(MemData), -1, -1, 0},
    {"./bin/cpu_sensor", CPU_QUEUE_NAME, sizeof(CpuData), -1, -1, 0},
    {"./bin/proc_sensor", PROC_QUEUE_NAME, sizeof(ProcData), -1, -1, 0}
};

// Stop program
void stop_program(int sig)
{
    (void)sig;
    running = 0;
}

// Start sensor
int start_sensor(int i)
{
    sensors[i].pid = fork();

    if (sensors[i].pid == 0) {

        // Close inherited queues
        for (int j = 0; j < 3; j++)
            mq_close(sensors[j].mq);

        char *args[] = {sensors[i].program, NULL};

        execve(args[0], args, environ);

        perror("execve");
        _exit(1);
    }

    if (sensors[i].pid == -1) {
        perror("fork");
        return -1;
    }

    return 0;
}

// Restart stopped sensor
int recover_sensor(int i)
{
    pid_t pid = waitpid(sensors[i].pid, NULL, WNOHANG);

    if (pid == 0 || (pid == -1 && errno == EINTR))
        return 0;

    if (pid == -1) {
        perror("waitpid");
        return -1;
    }

    sensors[i].pid = -1;

    if (!running)
        return 0;

    if (start_sensor(i) == -1)
        return -1;

    sensors[i].restarts++;

    printf("Restarted %s | PID: %ld | Restarts: %d\n",
           sensors[i].program,
           (long)sensors[i].pid,
           sensors[i].restarts);

    return 0;
}

// Receive sensor data
int read_sensor(int i, void *data, unsigned int *priority)
{
    if (mq_receive(sensors[i].mq, data,
                   sensors[i].size, priority) == -1) {

        if (errno == EAGAIN || errno == EINTR)
            return 0;

        perror("mq_receive");
        return -1;
    }

    return 1;
}

// Stop sensors and remove queues
void cleanup(void)
{
    for (int i = 0; i < 3; i++) {

        if (sensors[i].pid > 0)
            kill(sensors[i].pid, SIGTERM);
    }

    for (int i = 0; i < 3; i++) {

        if (sensors[i].pid > 0) {
            while (waitpid(sensors[i].pid, NULL, 0) == -1 &&
                   errno == EINTR) {
            }
        }

        if (sensors[i].mq != (mqd_t)-1) {
            mq_close(sensors[i].mq);
            mq_unlink(sensors[i].queue_name);
        }
    }
}

int main(void)
{
    MemData memory;
    CpuData cpu;
    ProcData proc;

    unsigned int priority;
    int result = 0;
    int n;

    signal(SIGINT, stop_program);
    signal(SIGTERM, stop_program);

    // Create message queues
    for (int i = 0; i < 3; i++) {

        struct mq_attr attr = {0};

        attr.mq_maxmsg = MAX_MESSAGES;
        attr.mq_msgsize = sensors[i].size;

        mq_unlink(sensors[i].queue_name);

        sensors[i].mq = mq_open(
            sensors[i].queue_name,
            O_CREAT | O_RDONLY | O_NONBLOCK,
            0666,
            &attr
        );

        if (sensors[i].mq == (mqd_t)-1) {
            perror("mq_open");
            cleanup();
            return 1;
        }
    }

    // Start sensors
    for (int i = 0; i < 3 && running; i++) {

        if (start_sensor(i) == -1) {
            cleanup();
            return 1;
        }
    }

    while (running) {

        // Check sensors
        for (int i = 0; i < 3 && running; i++) {

            if (recover_sensor(i) == -1) {
                result = 1;
                running = 0;
            }
        }

        if (!running)
            break;

        // Memory
        n = read_sensor(0, &memory, &priority);

        if (n == -1) {
            result = 1;
            break;
        }

        if (n == 1) {

            printf("\n--- MEMORY | PID: %ld | Priority: %u ---\n",
                   (long)sensors[0].pid, priority);

            printf("MemTotal: %ld kB\n", memory.mem_total);
            printf("MemFree: %ld kB\n", memory.mem_free);
            printf("MemAvailable: %ld kB\n", memory.mem_avail);
            printf("SwapTotal: %ld kB\n", memory.swap_total);
            printf("SwapFree: %ld kB\n", memory.swap_free);
        }

        // CPU
        n = read_sensor(1, &cpu, &priority);

        if (n == -1) {
            result = 1;
            break;
        }

        if (n == 1) {

            printf("\n--- CPU | PID: %ld | Priority: %u ---\n",
                   (long)sensors[1].pid, priority);

            printf("Load 1 min: %.2f\n", cpu.load1);
            printf("Load 5 min: %.2f\n", cpu.load5);
            printf("Load 15 min: %.2f\n", cpu.load15);
        }

        // Processes
        n = read_sensor(2, &proc, &priority);

        if (n == -1) {
            result = 1;
            break;
        }

        if (n == 1) {

            printf("\n--- PROCESSES | PID: %ld | Priority: %u ---\n",
                   (long)sensors[2].pid, priority);

            printf("Total processes: %d\n", proc.total_procs);
        }

        fflush(stdout);

        sleep(1);
    }

    cleanup();

    return result;
}
