#ifndef GUI_FORMS_TESTS_GUEST_TEST_ABI_H
#define GUI_FORMS_TESTS_GUEST_TEST_ABI_H

/* The guest test module's C interface (guest_test_module.cpp), which the
   embedder (guest_embedder_tests.cpp) reaches through dlsym/GetProcAddress
   only: the embedder links no GUI.Forms, as a real plug-in host links none,
   so each module's GUI.Forms and STXlib are its own. */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum GuestTestPlatform { guest_test_windows = 1, guest_test_macos = 2, guest_test_x11 = 3 };

/* The embedder's parent: an HWND, an NSView*, or an X11 window and its Display*. */
typedef struct GuestTestParent {
    int platform;
    void *native;
    uint64_t x11_window;
    void *x11_display;
} GuestTestParent;

/* The embedder's loop (X11 only; null elsewhere), as GuestLoop. */
typedef void (*GuestTestCall)(void *context);
typedef struct GuestTestLoop {
    void *context;
    int (*watch)(void *context, int descriptor, GuestTestCall call, void *call_context);
    void (*unwatch)(void *context, int descriptor);
    int (*start_timer)(void *context, int milliseconds, GuestTestCall call, void *call_context);
    void (*stop_timer)(void *context);
} GuestTestLoop;

/* guest_test_open: a guest with a small form attached to `parent`; null and
   *status the GuestAttachStatus when it refused. */
typedef void *(*GuestTestOpen)(const GuestTestParent *parent, const GuestTestLoop *loop, int *status);
/* The two halves of guest_test_open, for a form built before the module has
   a guest, or while its last one is still open: guest_test_build makes the
   form, guest_test_open_form takes it (also when it refuses). */
typedef void *(*GuestTestBuild)(void);
typedef void *(*GuestTestOpenForm)(void *form, const GuestTestParent *parent, const GuestTestLoop *loop, int *status);
typedef int (*GuestTestAttach)(void *guest, const GuestTestParent *parent);
typedef void (*GuestTestDetach)(void *guest);
typedef void (*GuestTestClose)(void *guest);
/* How many times the guest's parent was lost (GuestOptions::parent_lost),
   and whether it is attached. */
typedef uint32_t (*GuestTestLosses)(void *guest);
typedef int (*GuestTestAttached)(void *guest);
/* guest_test_open_closing: as guest_test_open, for a guest whose
   parent_lost destroys it there, inside its own dispatch (an embedder that
   frees its editor when the parent goes). guest_test_closed_live: the
   module's live guests read right after that destruction, or UINT32_MAX
   until it has happened; reading it starts the watch again. */
typedef void *(*GuestTestOpenClosing)(const GuestTestParent *parent, const GuestTestLoop *loop, int *status);
typedef uint32_t (*GuestTestClosedLive)(void);
/* How many guests of the module are alive. */
typedef uint32_t (*GuestTestLive)(void);
/* The bytes the module's GUI.Forms holds now on counted path `subsystem`
   (gui_forms::allocation_statistics), and its name; null past the last. */
typedef uint64_t (*GuestTestHeld)(uint32_t subsystem);
typedef const char *(*GuestTestHeldName)(uint32_t subsystem);
/* 1 when the module's STXlib state is private and ManagedThread refuses. */
typedef int (*GuestTestCitizen)(void);

#ifdef __cplusplus
}
#endif

#endif
