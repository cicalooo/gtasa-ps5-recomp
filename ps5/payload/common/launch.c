/*
 * GTA San Andreas (Xbox recomp) for the PlayStation 5 - starting the title
 * from a payload.
 *
 * Own code. The launch calls and their parameter block are the console's
 * (libSceSystemService, libSceUserService), as payloads that start titles
 * use them.
 *
 * SPDX-License-Identifier: MIT
 */
#include "launch.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#if defined(__PROSPERO__)
typedef struct {
    uint32_t size;
    int32_t user_id;
    uint32_t app_opt;
    uint64_t crash_report;
    uint64_t check_flag;
} launch_param;

typedef struct {
    int32_t user_id[4];
} login_users;

uint32_t sceLncUtilGetAppIdOfRunningBigApp(void);
int sceLncUtilGetAppTitleId(uint32_t app_id, char *title_id);
int sceLncUtilLaunchApp(const char *title_id, const char *argv[], launch_param *param);
int sceSystemServiceLaunchApp(const char *title_id, const char *argv[], launch_param *param);
int sceUserServiceInitialize(void *param);
int sceUserServiceGetForegroundUser(int32_t *user_id);
int sceUserServiceGetLoginUserIdList(login_users *list);

int launch_title_running(const char *title_id)
{
    char running[32] = { 0 };
    uint32_t app = sceLncUtilGetAppIdOfRunningBigApp();

    if (app == 0 || app == 0xFFFFFFFFu || sceLncUtilGetAppTitleId(app, running) != 0)
        return 0;
    return strncmp(running, title_id, 9) == 0;
}

int launch_title(const char *title_id, const char *title_dir, launch_log_fn log)
{
    int32_t foreground = -1, login = -1;
    login_users users;

    (void)title_dir;
    sceUserServiceInitialize(NULL);
    if (sceUserServiceGetForegroundUser(&foreground) != 0)
        foreground = -1;
    memset(&users, 0, sizeof users);
    if (sceUserServiceGetLoginUserIdList(&users) == 0)
        for (int i = 0; i < 4 && login < 0; i++)
            if (users.user_id[i] >= 0)
                login = users.user_id[i];

    /* Which call and user a console accepts varies with what runs it: try
     * each, and ask the console whether the title came up before the next.
     * (sceLncUtilLaunchApp as the foreground user started it on the
     * developer's console, answering 0x6018 while the title came up.) */
    struct {
        const char *name;
        int (*call)(const char *, const char *[], launch_param *);
        int32_t user;
    } tries[] = {
        { "sceLncUtilLaunchApp, foreground user", sceLncUtilLaunchApp, foreground },
        { "sceLncUtilLaunchApp, login user", sceLncUtilLaunchApp, login },
        { "sceSystemServiceLaunchApp, login user", sceSystemServiceLaunchApp, login },
    };
    for (size_t i = 0; i < sizeof tries / sizeof tries[0]; i++) {
        launch_param p;
        if (tries[i].user < 0)
            continue;
        memset(&p, 0, sizeof p);
        p.size = sizeof p;
        p.user_id = tries[i].user;
        uint32_t r = (uint32_t)tries[i].call(title_id, NULL, &p);
        log("start %s: %s %d -> 0x%08x", title_id, tries[i].name, tries[i].user, r);
        for (int wait = 0; wait < 40; wait++) {
            if (launch_title_running(title_id))
                return 0;
            usleep(250000);
        }
    }
    return -1;
}
#else
int launch_title_running(const char *title_id)
{
    (void)title_id;
    return 0;
}

int launch_title(const char *title_id, const char *title_dir, launch_log_fn log)
{
    char path[2048];
    FILE *f;

    snprintf(path, sizeof path, "%s/.installer/launched", title_dir);   /* the host tests' stand-in */
    if ((f = fopen(path, "w")) != NULL) {
        fprintf(f, "%s\n", title_id);
        fclose(f);
    }
    log("start %s (host: written to %s)", title_id, path);
    return 0;
}
#endif
