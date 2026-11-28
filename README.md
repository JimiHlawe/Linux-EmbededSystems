
# Sysmon Phase 3B

In this phase I added a watchdog to restart sensors when they crash.

I continued from phase3-no-pthreads.

## Prerequisites

I created a new branch called phase3b.

The code compiled without warnings and there were no running sensors or old FIFO files.

![Clean baseline](screenshots/01_clean_baseline.png)

## Experiment 1

I killed the memory sensor with kill -9.

Before the crash:

![Before](screenshots/02_memory_before_crash.png)

After the crash:

![After](screenshots/03_memory_after_crash.png)

![Recovery](screenshots/04_memory_recovery.png)

The memory sensor restarted with a new PID.

Question 1A:

The pipe inode changed from 1131062 to 1131091.

The old pipe has no writer after the sensor dies. Sysmond needs to create a new pipe. The FD number is still 5 but it points to a different pipe.

Question 1B:

The CPU FIFO FD stayed 3 and the Process FIFO FD stayed 4.

## Experiment 2

I killed the CPU sensor and sysmond started it again.

The PID changed from 564873 to 565036.

![CPU crash](screenshots/05_cpu_after_crash.png)

![CPU recovery](screenshots/06_cpu_recovery.png)

Question 2A:

Read returns 0 because the writer is gone and there is no more data to read. The FIFO file still exists.

Question 2B:

The new CPU sensor does not block because sysmond already has the FIFO open for reading.

## Experiment 3

I restarted sysmond and killed each sensor twice.

Before:

![Before stress test](screenshots/07_stress_before.png)

After 6 crashes:

![Recovery](screenshots/08_stress_recovery.png)

All sensors restarted twice.

![After stress test](screenshots/09_stress_after.png)

There were no zombie processes in the project and the number of open FDs stayed 6.

## Clean Shutdown

I pressed Ctrl+C.

All sensors stopped and both FIFO files were removed.

![Shutdown](screenshots/10_clean_shutdown.png)

## Summary

All 3 experiments worked.

Sysmond continued working after the sensors crashed.
