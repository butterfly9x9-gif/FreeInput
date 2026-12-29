#ifndef FREEINPUT_MAPPING_H
#define FREEINPUT_MAPPING_H

#include <stdint.h>

#ifdef _WIN32
# ifdef FI_MAPPING_BUILD
#  define FI_MAPPING_API __declspec(dllexport)
# else
#  define FI_MAPPING_API __declspec(dllimport)
# endif
#else
# define FI_MAPPING_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Offline mapping API v1. Calls on one replay must be serialized.
 * UTF-8 JSON is copied on open. Error buffers may be NULL with size 0.
 * A document is immutable. Every replay owns independent runtime state. */
/* Read-only Orbit inspection. A review cannot be stepped or saved as a mapping.
 * The caller owns the handle. The UTF-8 report is borrowed until review_close.
 * Per-action issues are returned alongside viable compiled routes. */
typedef struct fi_review_v1 fi_review_v1;
/* Single-consumer, read-only recorder. Open with {document,physical?,catalog?}.
 * Each step returns a review owned by the caller. No output device is opened. */
typedef struct fi_preview_v1 fi_preview_v1;
FI_MAPPING_API fi_preview_v1* fi_preview_open_v1(const char*,uint32_t,char*,uint32_t);
FI_MAPPING_API const char* fi_preview_description_v1(const fi_preview_v1*);
FI_MAPPING_API fi_review_v1* fi_preview_step_v1(fi_preview_v1*,const char*,uint32_t,char*,uint32_t);
FI_MAPPING_API void fi_preview_close_v1(fi_preview_v1*);
/* Offline recording of a document and simulated frames. Each call has
 * private processing state. Optional preview data is read from that run. */
FI_MAPPING_API fi_review_v1* fi_orbit_trace_v1(
    const char* request,uint32_t bytes,char* error,uint32_t capacity);
FI_MAPPING_API fi_review_v1* fi_orbit_inspect_v1(
    const char* json, uint32_t bytes, char* error, uint32_t capacity);
FI_MAPPING_API fi_review_v1* fi_filters_v1(const char* request,uint32_t bytes,const char* directory,char* error,uint32_t capacity);
FI_MAPPING_API const char* fi_review_json_v1(const fi_review_v1* review);
FI_MAPPING_API void fi_review_close_v1(fi_review_v1* review);

/* Offline workspace transactions. A NULL directory is purely in memory.
 * Otherwise the caller explicitly selects a UTF-8 directory for the separate
 * editor-p3 files. Paths are never taken from the document or request.
 * Inspect and release the result with fi_review_json_v1 / fi_review_close_v1. */
FI_MAPPING_API fi_review_v1* fi_workspace_edit_v1(
    const char* request, uint32_t bytes, const char* directory, char* error, uint32_t capacity);

typedef struct fi_mapping_v1 fi_mapping_v1;
typedef struct fi_replay_v1 fi_replay_v1;
typedef struct fi_key_event_v1 {
    uint32_t version, size;
    uint64_t time_ns;
    uint32_t usage;  /* USB HID keyboard usage, page 0x07 */
    uint32_t down;
} fi_key_event_v1;

typedef void (*fi_record_v1)(void* context, const fi_key_event_v1* event);
/* The synchronous callback must not re-enter the handle, retain the
 * event pointer or throw. Recording has no OS or driver side effects. */
FI_MAPPING_API fi_mapping_v1* fi_mapping_open_v1(
    const char* json, uint32_t bytes, char* error, uint32_t capacity);
FI_MAPPING_API void fi_mapping_close_v1(fi_mapping_v1* handle);
/* Canonical saved document, valid until close. Never contains runtime state. */
FI_MAPPING_API const char* fi_mapping_document_v1(const fi_mapping_v1* handle);
/* Resolved routes as UTF-8 JSON. Same lifetime as the saved document. */
FI_MAPPING_API const char* fi_mapping_explain_v1(const fi_mapping_v1* handle);
FI_MAPPING_API uint32_t fi_mapping_button_count_v1(const fi_mapping_v1* handle);
FI_MAPPING_API const char* fi_mapping_button_id_v1(const fi_mapping_v1* handle, uint32_t index);
/* Replay copies the compiled plan. The document can then be closed.
 * Send STOP before close to record any releases. Close itself never calls back. */
FI_MAPPING_API fi_replay_v1* fi_replay_start_v1(
    const fi_mapping_v1* handle, char* error, uint32_t capacity);
FI_MAPPING_API void fi_replay_close_v1(fi_replay_v1* replay);
/* Next timer wake on the same monotonic clock, or zero when idle. */
FI_MAPPING_API uint64_t fi_replay_deadline_v1(const fi_replay_v1* replay);

enum fi_step_kind_v1 { FI_FRAME_V1=1, FI_TIMER_V1=2, FI_STOP_V1=3 };
enum fi_status_v1 { FI_OK_V1=0, FI_ARGUMENT_V1=1, FI_CLOCK_V1=2, FI_FAILED_V1=3, FI_STOPPED_V1=4 };
/* FRAME takes one 0/1 byte for every button in document order.
 * TIMER and STOP take NULL,0. STOP emits remaining releases and is terminal.
 * Invalid arguments and timestamps do not advance the session. */
FI_MAPPING_API int32_t fi_replay_step_v1(fi_replay_v1* replay, uint64_t time_ns,
    uint32_t kind, const uint8_t* buttons, uint32_t count, fi_record_v1 record, void* context);

#ifdef __cplusplus
}
#endif
#endif
