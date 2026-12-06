#ifndef __replay_stub_freertos_h
#define __replay_stub_freertos_h

// Replay stand-in: the replay has one thread, so the locks do nothing.
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(mux) ((void)(mux))
#define portEXIT_CRITICAL(mux) ((void)(mux))

#endif
