#pragma once
#include "runtime.h"

#ifdef __cplusplus
extern "C" {
#endif
/* Each scan is immutable. Keys are opaque and match fi_runtime_sources_v1.
   Open by key within the scan, then dispose the scan whenever convenient.
   A stream owns its reader. Close it before starting a runtime on that device. */
typedef struct fi_scan_v1 fi_scan_v1;
typedef struct fi_source_v1 fi_source_v1;
FI_LIVE fi_scan_v1* fi_sources_scan_v1(void);
FI_LIVE const char* fi_sources_list_v1(const fi_scan_v1*);
FI_LIVE void fi_sources_free_v1(fi_scan_v1*);
FI_LIVE fi_source_v1* fi_sources_open_v1(const fi_scan_v1*,const char* key);
/* Attach before reading. Recalibration uses the same estimator as mapping. */
FI_LIVE int fi_sources_calibration_v1(fi_source_v1*,fi_calibration_v1*);
FI_LIVE int fi_sources_recalibrate_v1(fi_source_v1*);
FI_LIVE void fi_sources_close_v1(fi_source_v1*);
/* Next ordered UTF-8 monitor sample. Drain to empty. Null on loss/error.
   {"discontinuity":true} means reset recorder state before the next sample.
   A monitor gap does not imply loss of the independent live output stream. */
FI_LIVE const char* fi_sources_read_v1(fi_source_v1*);
/* Optional ordered delivery, independent of the editor queue. One consumer.
   Pointers are borrowed until the next poll or close. All times in ns.
   Motion is gyro (rad/s) followed by acceleration (m/s^2). Each contact
   is normalized x,y followed by its ID. Missing HID IDs use -(slot+1)
   before filtering inactive slots. Hat values are bit masks. */
typedef struct fi_frame_v1 {
    uint64_t arrival,measurement,segment,sequence;
    int32_t fresh,basis,keys,axes,hats,fingers;
    const int32_t *buttons,*values,*directions;
    const double *motion,*points;
} fi_frame_v1;
enum fi_source_delivery { FI_DISARM=0, FI_REPORTS=1, FI_TIMED_REPORTS=2 };
FI_LIVE int fi_sources_arm_v1(fi_source_v1*,int mode);
/* 1 sample, 0 timeout, -1 error. Do not close while polling. */
FI_LIVE int fi_sources_poll_v1(fi_source_v1*,int wait_ms,fi_frame_v1*);
#ifdef __cplusplus
}
#endif
