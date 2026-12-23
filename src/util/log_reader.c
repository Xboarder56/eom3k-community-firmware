#include "util/log_reader.h"
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

void log_reader_close(log_reader_t* r) {
    if (r->fd >= 0) close(r->fd);
    r->fd = -1;
}

static log_reader_result_t _open(log_reader_t* r, const char* path) {
    struct stat st;
    if (strlen(path) >= sizeof(r->path)) return LOG_READER_NOT_FOUND;
    int fd = open(path, O_RDONLY);
    if (fd < 0) return errno == ENOENT || errno == EISDIR ? LOG_READER_NOT_FOUND : LOG_READER_FAILED;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        close(fd);
        return LOG_READER_NOT_FOUND;
    }
    r->fd = fd;
    r->size = (uint32_t)st.st_size;
    r->at = 0;
    strcpy(r->path, path);
    return LOG_READER_OK;
}

// All of len, or false. read(), not fread(): straight into buf, in one go of the card.
static bool _read(log_reader_t* r, uint32_t offset, uint8_t* buf, uint32_t len) {
    if (r->at != offset && lseek(r->fd, (off_t)offset, SEEK_SET) != (off_t)offset) return false;
    for (uint32_t done = 0; done < len;) {
        ssize_t n = read(r->fd, buf + done, len - done);
        if (n <= 0) return false;
        done += (uint32_t)n;
    }
    r->at = offset + len;
    return true;
}

log_reader_result_t log_reader_read(
    log_reader_t* r, const char* path, uint32_t offset, void* buf, uint32_t* len, int64_t now_ms
) {
    if (r->fd >= 0 && strcmp(r->path, path) != 0) log_reader_close(r);
    if (r->fd < 0) {
        log_reader_result_t opened = _open(r, path);
        if (opened != LOG_READER_OK) return opened;
    }
    r->used_ms = now_ms;

    log_reader_result_t result = LOG_READER_OK;
    if (offset > r->size) {
        result = LOG_READER_PAST_END;
    } else {
        if (*len > r->size - offset) *len = r->size - offset;
        if (!_read(r, offset, buf, *len)) result = LOG_READER_FAILED;
    }
    if (result != LOG_READER_OK || offset + *len >= r->size) log_reader_close(r);
    return result;
}

bool log_reader_idle(const log_reader_t* r, int64_t now_ms) {
    return r->fd >= 0 && now_ms - r->used_ms >= LOG_READER_IDLE_MS;
}
