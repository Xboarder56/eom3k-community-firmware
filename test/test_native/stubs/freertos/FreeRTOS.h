#ifndef __native_stub_freertos_h
#define __native_stub_freertos_h

// Native-test stand-in: see README.md in this directory. One thread, so a lock only counts how
// often it is held: a test can check that something happens under it, and that it is given back.
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(mux) ((void)++*(mux))
#define portEXIT_CRITICAL(mux) ((void)--*(mux))

#endif
