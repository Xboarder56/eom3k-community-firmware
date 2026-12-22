// Stand-in for the host build of make_fixture.py: only the names the firmware's headers use.
#pragma once
#include <stddef.h>
#include <stdint.h>
typedef void* httpd_handle_t;
typedef struct {
    void* sess_ctx;
} httpd_req_t;
