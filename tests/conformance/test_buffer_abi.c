/* A08 conformance: the public buffer contract, exercised from C11 using only
 * <edgeflow/edgeflow.h>. This file must never include a C++ header. */
#include <edgeflow/edgeflow.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int fail(int code, const char* what) {
    fprintf(stderr, "FAIL %d: %s (last error: \"%s\")\n", code, what, ef_last_error_message());
    return code;
}

int main(void) {
    float source[8] = {1.f, 2.f, 3.f, 4.f, 5.f, 6.f, 7.f, 8.f};
    const size_t bytes = sizeof(source);

    /* --- creation rejects malformed input and publishes nothing --- */
    ef_buf_t* buf = (ef_buf_t*)(uintptr_t)1;
    if (ef_buf_create(NULL, bytes, &buf) != EF_INVALID_ARGUMENT || buf != NULL)
        return fail(1, "null source was not rejected transactionally");

    buf = (ef_buf_t*)(uintptr_t)1;
    if (ef_buf_create(source, 0, &buf) != EF_INVALID_ARGUMENT || buf != NULL)
        return fail(2, "zero size was not rejected");

    if (ef_buf_create(source, bytes, NULL) != EF_INVALID_ARGUMENT)
        return fail(3, "null out pointer was not rejected");

    /* --- creation copies, and the copy is independent of the source --- */
    buf = NULL;
    if (ef_buf_create(source, bytes, &buf) != EF_OK || buf == NULL)
        return fail(4, "valid creation failed");

    const void* data = NULL;
    size_t size = 0;
    if (ef_buf_data(buf, &data, &size) != EF_OK) return fail(5, "view failed");
    if (data == NULL || size != bytes) return fail(6, "view reported wrong data/size");
    if (memcmp(data, source, bytes) != 0) return fail(7, "copied bytes differ from source");

    source[0] = -1.f;
    if (((const float*)data)[0] != 1.f)
        return fail(8, "buffer aliased the caller's source instead of copying");

    /* --- failure leaves the caller's out-parameters untouched --- */
    const void* untouched_data = (const void*)(uintptr_t)0xabc;
    size_t untouched_size = 12345;
    if (ef_buf_data(NULL, &untouched_data, &untouched_size) != EF_INVALID_HANDLE)
        return fail(9, "null handle was not rejected");
    if (untouched_data != (const void*)(uintptr_t)0xabc || untouched_size != 12345)
        return fail(10, "out-parameters were written on a failed view");

    if (ef_buf_data((const ef_buf_t*)(uintptr_t)0x12345, &untouched_data, &untouched_size) != EF_INVALID_HANDLE)
        return fail(11, "foreign handle was not rejected");

    if (ef_buf_data(buf, NULL, &untouched_size) != EF_INVALID_ARGUMENT)
        return fail(12, "null out_data was not rejected");
    if (ef_buf_data(buf, &untouched_data, NULL) != EF_INVALID_ARGUMENT)
        return fail(13, "null out_size was not rejected");

    /* --- wrong handle type: an engine handle is not a buffer --- */
    ef_engine_config_t config = {
        sizeof(ef_engine_config_t), EF_ENGINE_CONFIG_VERSION, 4, "./models", 0
    };
    ef_engine_t* engine = NULL;
    if (ef_engine_create(&config, &engine) != EF_OK || engine == NULL)
        return fail(14, "engine creation failed");
    if (ef_buf_data((const ef_buf_t*)engine, &untouched_data, &untouched_size) != EF_INVALID_HANDLE)
        return fail(15, "engine handle was accepted as a buffer handle");

    /* --- release: exactly once, null-safe, stale-safe --- */
    ef_buf_release(buf);
    if (ef_last_error_message()[0] != '\0')
        return fail(16, "successful release left an error message");

    ef_buf_release(buf);
    if (ef_last_error_message()[0] == '\0')
        return fail(17, "stale release did not report an error");

    ef_buf_release(NULL);
    if (ef_last_error_message()[0] != '\0')
        return fail(18, "null release was not a clean no-op");

    if (ef_buf_data(buf, &untouched_data, &untouched_size) != EF_INVALID_HANDLE)
        return fail(19, "released handle still resolved");

    /* the buffer outlives the engine it was created alongside */
    ef_engine_destroy(engine);

    ef_buf_t* after_engine = NULL;
    if (ef_buf_create(source, bytes, &after_engine) != EF_OK || after_engine == NULL)
        return fail(20, "buffer creation after engine destroy failed");
    if (ef_buf_data(after_engine, &data, &size) != EF_OK || size != bytes)
        return fail(21, "buffer view after engine destroy failed");
    ef_buf_release(after_engine);

    /* allocation failure is a status, not a crash, and publishes nothing */
    ef_buf_t* huge = (ef_buf_t*)(uintptr_t)1;
    if (ef_buf_create(source, SIZE_MAX, &huge) != EF_OUT_OF_MEMORY || huge != NULL)
        return fail(22, "oversized copy did not report EF_OUT_OF_MEMORY");

    printf("Public buffer ABI conformance passed: create/view/copy/release\n");
    return 0;
}
