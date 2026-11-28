
#include <stdio.h>
#include <unistd.h>
#include <signal.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sysmon_ipc.h>

extern char **environ;

volatile sig_atomic_t running = 1;

// Sensor information
typedef struct {
    char *program;
    pid_t pid;
    int fd;
    int restarts;
} Sensor;

Sensor sensors[3] = {
    {"./bin/mem_sensor", -1, -1, 0},
    {"./bin/cpu_sensor", -1, -1, 0},
    {"./bin/proc_sensor", -1, -1, 0}
};

// Stop on Ctrl+C or SIGTERM
void stop_program(int sig)
{
    (void)sig;
    running = 0;
}

// Start a sensor
int start_sensor(int i)
{
    int p[2] = {-1, -1};
    char pipe_number[20];

    // Memory needs a new anonymous pipe
    if (i == 0) {
        if (pipe(p) == -1) {
            perror("pipe");
            return -1;
        }

        sensors[i].fd = p[0];

        snprintf(pipe_number, sizeof(pipe_number),
                 "%d", p[1]);
    }

    sensors[i].pid = fork();

    if (sensors[i].pid == 0) {

        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);

        if (!running)
            _exit(0);

        // Children do not need the read descriptors
        for (int j = 0; j < 3; j++) {
            if (sensors[j].fd != -1)
                close(sensors[j].fd);
        }

        char *args[] = {
            sensors[i].program, NULL, NULL
        };

        if (i == 0)
            args[1] = pipe_number;

        execve(args[0], args, environ);

        perror("execve");
        _exit(1);
    }

    // Parent does not need the write descriptor
    if (i == 0)
        close(p[1]);

    if (sensors[i].pid == -1) {
        perror("fork");
        return -1;
    }

    return 0;
}

// Recover a crashed sensor
int recover_sensor(int i)
{
    int status;

    pid_t pid = waitpid(sensors[i].pid,
                        &status, WNOHANG);

    // The writer may still be starting or exiting
    if (pid == 0)
        return 0;

    if (pid == -1) {
        if (errno == EINTR)
            return 0;

        perror("waitpid");
        return -1;
    }

    sensors[i].pid = -1;

    if (!running)
        return 0;

    // Check why the sensor stopped
    if (WIFSIGNALED(status))
        printf("\n%s killed by signal %d\n",
               sensors[i].program,
               WTERMSIG(status));

    else if (WIFEXITED(status))
        printf("\n%s exited with code %d\n",
               sensors[i].program,
               WEXITSTATUS(status));

    // Replace only the memory pipe
    if (i == 0) {
        close(sensors[i].fd);
        sensors[i].fd = -1;
    }

    if (!running)
        return 0;

    // Restart the sensor
    if (start_sensor(i) == -1)
        return -1;

    sensors[i].restarts++;

    printf("Recovery: %s | PID: %ld | Restart Count: %d\n",
           sensors[i].program,
           (long)sensors[i].pid,
           sensors[i].restarts);

    printf("Restart Count: MEM=%d CPU=%d PROC=%d\n",
           sensors[0].restarts,
           sensors[1].restarts,
           sensors[2].restarts);

    fflush(stdout);

    return 0;
}

// Read data or detect EOF
int read_sensor(int i, void *data, size_t size)
{
    if (!running)
        return 0;

    ssize_t n = read(sensors[i].fd, data, size);

    if (!running)
        return 0;

    // Data received
    if (n == (ssize_t)size)
        return 1;

    // EOF - check for a crash
    if (n == 0)
        return recover_sensor(i);

    // No data available
    if (n == -1 && (errno == EAGAIN || errno == EINTR))
        return 0;

    fprintf(stderr, "Read error: %s\n",
            sensors[i].program);

    return -1;
}

// Stop sensors and remove FIFOs
void cleanup(void)
{
    running = 0;

    // Stop all sensors
    for (int i = 0; i < 3; i++) {
        if (sensors[i].pid > 0)
            kill(sensors[i].pid, SIGTERM);
    }

    // Wait for sensors and close descriptors
    for (int i = 0; i < 3; i++) {

        if (sensors[i].pid > 0) {
            while (waitpid(sensors[i].pid, NULL, 0) == -1 &&
                   errno == EINTR) {
            }
        }

        if (sensors[i].fd != -1)
            close(sensors[i].fd);
    }

    unlink(CPU_FIFO_PATH);
    unlink(PROC_FIFO_PATH);
}

int main(void)
{
    MemData memory;
    CpuData cpu;
    ProcData proc;

    int n;
    int result = 0;

    signal(SIGINT, stop_program);
    signal(SIGTERM, stop_program);

    // Create FIFOs
    unlink(CPU_FIFO_PATH);
    unlink(PROC_FIFO_PATH);

    if (mkfifo(CPU_FIFO_PATH, 0600) == -1 ||
        mkfifo(PROC_FIFO_PATH, 0600) == -1) {

        perror("mkfifo");
        cleanup();
        return 1;
    }

    // Open FIFO readers once, without blocking
    sensors[1].fd = open(CPU_FIFO_PATH,
                         O_RDONLY | O_NONBLOCK);

    sensors[2].fd = open(PROC_FIFO_PATH,
                         O_RDONLY | O_NONBLOCK);

    if (sensors[1].fd == -1 ||
        sensors[2].fd == -1) {

        perror("open FIFO");
        cleanup();
        return 1;
    }

    // Start all sensors
    for (int i = 0; i < 3 && running; i++) {

        if (start_sensor(i) == -1) {
            cleanup();
            return 1;
        }
    }

    // Read sensor data
    while (running) {

        // Memory
        n = read_sensor(0, &memory, sizeof(memory));

        if (n == -1) {
            result = 1;
            break;
        }

        if (n == 1) {
            printf("\n--- MEMORY ---\n");
            printf("MemTotal: %ld kB\n", memory.mem_total);
            printf("MemFree: %ld kB\n", memory.mem_free);
            printf("MemAvailable: %ld kB\n", memory.mem_avail);
            printf("SwapTotal: %ld kB\n", memory.swap_total);
            printf("SwapFree: %ld kB\n", memory.swap_free);
        }

        // CPU
        n = read_sensor(1, &cpu, sizeof(cpu));

        if (n == -1) {
            result = 1;
            break;
        }

        if (n == 1) {
            printf("\n--- CPU ---\n");
            printf("Load 1 min: %.2f\n", cpu.load1);
            printf("Load 5 min: %.2f\n", cpu.load5);
            printf("Load 15 min: %.2f\n", cpu.load15);
        }

        // Processes
        n = read_sensor(2, &proc, sizeof(proc));

        if (n == -1) {
            result = 1;
            break;
        }

        if (n == 1) {
            printf("\n--- PROCESSES ---\n");
            printf("Total processes: %d\n",
                   proc.total_procs);
        }

        fflush(stdout);
    }

    cleanup();

    return result;
}
