#ifndef __native_stub_esp_crt_bundle_h
#define __native_stub_esp_crt_bundle_h

// Native-test stand-in: see README.md in this directory. Never called: the client only gets it.
static inline int esp_crt_bundle_attach(void* conf) {
    (void)conf;
    return 0;
}

#endif
