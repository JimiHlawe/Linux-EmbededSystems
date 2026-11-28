# Sysmon Phase 4

In this phase I replaced the pipes and FIFOs with POSIX message queues.

Sysmond starts the three sensors using fork and execve.
Each sensor sends data every second using mq_send.
Sysmond receives the data using mq_receive.

The default message priority is 1.
If the CPU load is above 1.50, the priority is 10.

## Build

```
make clean && make
```

All files compiled without errors.

![Build](screenshots/1_build.png)

## Run

```
./bin/sysmond
```

The program shows memory, CPU, processes, PID and message priority.

![Running](screenshots/2_running.png)

## Check processes

```
ps -ef | grep '[.]/bin/'
```

Sysmond and all three sensors are running.

![Processes](screenshots/3_processes.png)

## Check message queues

```
ls -l /dev/mqueue
cat /dev/mqueue/sysmon_*
```

All three message queues were created.

![Queues](screenshots/4_queues.png)

## Cleanup

After pressing Ctrl+C, all sensors stopped and all message queues were removed.

```
ps -ef | grep '[.]/bin/'
ls -l /dev/mqueue
```

![Cleanup](screenshots/5_cleanup.png)
