/* Boot job for the pre-Gate 4 session image: remove the two System Check
 * tab logs, and nothing else, before the app is first opened.
 *
 * The tab markers (tests marked crashed by earlier launches, skipped until
 * "Run again") persist in each tab's log file inside the app container on
 * the persistent /var, which the ramdisk does not control. The image
 * controls its boot jobs, and the earlier clean_gpucheck job is the measured
 * precedent: it removes gpucheck.log at boot and the next GPU-tab run starts
 * with zero marked tests (glmetal9, 2026-12-30).
 *
 * This job extends that design to both tabs. gpucheck.log is the proven
 * name, printed by the app itself. metalcheck.log is the symmetric name for
 * the Metal tab, whose first line prints the run and the marked test but not
 * the log path, so the name is not proven offline: the session queue checks
 * the marked count on the first opening and falls back to "Run again" in
 * the same opening if markers survive. Every file actually removed is
 * printed, so the console log names what this job did.
 */
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static const char *const kLogNames[] = {"gpucheck.log", "metalcheck.log"};

static int remove_one(const char *path) {
    if (unlink(path) == 0) {
        printf("clean_checklogs: removed %s\n", path);
        fflush(stdout);
        return 1;
    }
    return 0;
}

int main(void) {
    int removed = 0;
    char path[1024];

    for (size_t i = 0; i < sizeof(kLogNames) / sizeof(kLogNames[0]); i++) {
        snprintf(path, sizeof(path), "/private/var/mobile/Documents/%s",
                 kLogNames[i]);
        removed += remove_one(path);
    }

    const char *containers = "/private/var/mobile/Containers/Data/Application";
    DIR *dir = opendir(containers);
    if (dir != NULL) {
        struct dirent *entry;
        while ((entry = readdir(dir)) != NULL) {
            if (entry->d_name[0] == '.') continue;
            for (size_t i = 0; i < sizeof(kLogNames) / sizeof(kLogNames[0]); i++) {
                snprintf(path, sizeof(path), "%s/%s/Documents/%s", containers,
                         entry->d_name, kLogNames[i]);
                removed += remove_one(path);
            }
        }
        closedir(dir);
    }

    printf("clean_checklogs: done, %d log file(s) removed\n", removed);
    fflush(stdout);
    return 0;
}
