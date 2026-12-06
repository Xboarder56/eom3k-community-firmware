#include "util/file_replace.h"
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// path + FILE_REPLACE_TMP on the heap, or NULL.
static char* _tmp_path(const char* path) {
    size_t len = strlen(path);
    char* tmp = malloc(len + sizeof(FILE_REPLACE_TMP));
    if (tmp == NULL) return NULL;
    memcpy(tmp, path, len);
    memcpy(tmp + len, FILE_REPLACE_TMP, sizeof(FILE_REPLACE_TMP));
    return tmp;
}

// Make the folder path is in (one level), for a first save into it.
static void _make_folder(const char* path) {
    const char* slash = strrchr(path, '/');
    if (slash == NULL || slash == path) return;
    size_t len = (size_t)(slash - path);
    char* dir = malloc(len + 1);
    if (dir == NULL) return;
    memcpy(dir, path, len);
    dir[len] = '\0';
    mkdir(dir, 0755);
    free(dir);
}

file_replace_result_t file_replace_text(const char* path, const char* data, size_t len) {
    if (path == NULL || path[0] == '\0' || (data == NULL && len > 0)) return FILE_REPLACE_NO_PATH;
    char* tmp = _tmp_path(path);
    if (tmp == NULL) return FILE_REPLACE_NO_PATH;

    FILE* f = fopen(tmp, "w");
    if (f == NULL) {
        // Perhaps the folder is missing (a first save): make it and try once more. Not only on
        // ENOENT, so as not to depend on how the file system reports it; mkdir of a folder that
        // is there does nothing.
        _make_folder(path);
        f = fopen(tmp, "w");
    }
    if (f == NULL) {
        free(tmp);
        return FILE_REPLACE_OPEN_FAILED;
    }
    bool ok = len == 0 || fwrite(data, 1, len, f) == len;
    ok = fflush(f) == 0 && ok;
    ok = fsync(fileno(f)) == 0 && ok;
    ok = fclose(f) == 0 && ok;
    if (!ok) {
        unlink(tmp);
        free(tmp);
        return FILE_REPLACE_WRITE_FAILED;
    }

    unlink(path);
    file_replace_result_t result = rename(tmp, path) == 0 ? FILE_REPLACE_OK : FILE_REPLACE_RENAME_FAILED;
    free(tmp);
    return result;
}

FILE* file_replace_open_read(const char* path) {
    if (path == NULL) return NULL;
    FILE* f = fopen(path, "r");
    if (f != NULL) return f;
    struct stat st;
    if (stat(path, &st) == 0) return NULL; // there, but not readable: not the copy instead
    char* tmp = _tmp_path(path);
    if (tmp == NULL) return NULL;
    f = fopen(tmp, "r");
    free(tmp);
    return f;
}

const char* file_replace_name(file_replace_result_t result) {
    switch (result) {
    case FILE_REPLACE_OK: return "ok";
    case FILE_REPLACE_NO_PATH: return "no path";
    case FILE_REPLACE_OPEN_FAILED: return "cannot create";
    case FILE_REPLACE_WRITE_FAILED: return "write failed";
    case FILE_REPLACE_RENAME_FAILED: return "rename failed";
    }
    return "?";
}
