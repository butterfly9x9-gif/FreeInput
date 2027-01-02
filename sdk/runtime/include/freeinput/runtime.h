#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
#ifdef FI_RUNTIME_BUILD
#define FI_LIVE __declspec(dllexport)
#else
#define FI_LIVE __declspec(dllimport)
#endif

typedef struct fi_runtime fi_runtime;
typedef struct fi_calibration_v1 fi_calibration_v1;
/* Optional handoff between a monitor and a prepared runtime. Attach a
   single reader at a time, serialize access, discard on removal or device
   selection change. The normal runtime also works without this handle. */
FI_LIVE fi_calibration_v1* fi_calibration_create_v1(void);
FI_LIVE void fi_calibration_free_v1(fi_calibration_v1*);
FI_LIVE int fi_runtime_calibration_v1(fi_runtime*,fi_calibration_v1*);
enum fi_runtime_permission {
    FI_ALLOW_DESKTOP=1, FI_ALLOW_VIRTUAL=2, FI_ALLOW_MAINTENANCE=4,
    FI_ALLOW_FEEDBACK=8, FI_ALLOW_HIDHIDE=16, FI_START_PAUSED=32, FI_MONITOR=64, FI_REVIEW_GRAVITY=128
};
/* UTF-8, NUL terminated. Returned strings are borrowed until the next
   string-returning call on this thread. No handle or ownership transfer. */
FI_LIVE const char* fi_runtime_sources_v1(void);
FI_LIVE const char* fi_runtime_filters_v1(const char* directory,int poll);
FI_LIVE const char* fi_runtime_environment_v1(void);
/* Read-only HidHide preflight. A null key queries global status only.
   No device identities are returned. Start rechecks under its own lease. */
FI_LIVE const char* fi_runtime_visibility_v1(const char* source_key);
/* Local maintenance only. Lists hidden device instance IDs and checks only
   the specified executable (UTF-8 absolute path, or null to skip). Do not log. */
FI_LIVE const char* fi_runtime_hidhide_snapshot_v1(const char* executable);
FI_LIVE const char* fi_runtime_error_v1(void);
/* Prepare never starts output. Read status for plan exclusions first. */
FI_LIVE fi_runtime* fi_runtime_prepare_v1(const char* document,const char* source_key);
FI_LIVE const char* fi_runtime_status_v1(fi_runtime*);
/* Next ordered UTF-8 monitor sample. Drain to empty. Null on loss/error.
   {"discontinuity":true} means reset recorder state before the next sample.
   A monitor gap does not imply loss of the independent live output stream. */
FI_LIVE const char* fi_runtime_preview_v1(fi_runtime*);
// FI_REVIEW_GRAVITY allows start to return success in state "review" before
// any output opens. Resolve once (1 accept risk, 0 skip), or stop.
FI_LIVE int fi_runtime_resolve_gravity_v1(fi_runtime*,int allow);
FI_LIVE int fi_runtime_start_v1(fi_runtime*,uint32_t permissions);
FI_LIVE int fi_runtime_pause_v1(fi_runtime*,int pause);
/* Apply a new program to a paused session with unchanged profile, actions,
   endpoints and sensor requirements. Failure leaves the old plan intact. */
FI_LIVE int fi_runtime_retune_v1(fi_runtime*,const char* document);
/* Paused session with processed gyro only. Check status for completion.
   Collection can finish after resume or live tuning. Neither the document
   nor raw passthrough samples are modified. */
FI_LIVE int fi_runtime_recalibrate_v1(fi_runtime*);
FI_LIVE int fi_runtime_stop_v1(fi_runtime*);
/* Lifecycle calls return 1 on success. If close returns 0 the handle is
   still owned: inspect diagnostics and retry. Serialize close with all calls. */
FI_LIVE int fi_runtime_close_v1(fi_runtime**);

#ifdef __cplusplus
}
#endif
