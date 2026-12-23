/*
 * Background work. The UI thread never touches a disk, the network or a
 * document: it submits a job and gets a call back when there is a result.
 */
#ifndef APP_JOBS_H
#define APP_JOBS_H

typedef enum {
    JOB_NOW,   /* the reader is waiting for it: visible tiles, opening a file */
    JOB_SOON,  /* next pages, text of the visible page */
    JOB_LATER, /* covers, scans, search. Never takes every worker. */
    JOB_LEVELS
} JobLevel;

typedef void (*JobFn)(void *arg);

void jobs_init(void);
void jobs_shutdown(void); /* waits for what is running, drops the rest */
int jobs_workers(void);

/* `work` runs on a worker; `done` (optional) then runs on the UI thread. */
void job_run(JobLevel level, JobFn work, JobFn done, void *arg);

/* Runs on the UI thread as soon as possible. Any thread may call it. */
void ui_post(JobFn fn, void *arg);
void ui_run_posted(void); /* called by the window */

#endif
