// W7-A02 — Android JNI bridge (ADR-0011, ADR-0012).
//
// Thin transport only: every native method maps to one approved ef_* function
// from the public C ABI. No ExecuTorch or EdgeFlow internal type is used here,
// no policy is added, and handles travel to Kotlin as jlong tokens that the
// public facade keeps private (never dereferenced by the bridge).
#include <jni.h>
#include <edgeflow/edgeflow.h>

#include <cstdint>
#include <cstring>
#include <string>

namespace {

jstring to_jstring(JNIEnv* env, const char* text) {
    if (text == nullptr) text = "";
    return env->NewStringUTF(text);
}

std::string from_jstring(JNIEnv* env, jstring value) {
    if (value == nullptr) return {};
    const char* chars = env->GetStringUTFChars(value, nullptr);
    if (chars == nullptr) return {};
    std::string result(chars);
    env->ReleaseStringUTFChars(value, chars);
    return result;
}

jlong to_handle(const void* handle) {
    return static_cast<jlong>(reinterpret_cast<std::intptr_t>(handle));
}

template <typename T>
T* from_handle(jlong handle) {
    return reinterpret_cast<T*>(static_cast<std::intptr_t>(handle));
}

// Builds the input tensor descriptor from the predictor's own contract: the
// facade never hard-codes a dtype, rank or shape (ADR-0011 D6). The input bytes
// are copied by core during predict/submit; the array is released afterwards.
bool build_input_descriptor(JNIEnv* env,
                            ef_predictor_t* predictor,
                            jfloatArray input,
                            ef_tensor_desc_t& desc,
                            jfloat** elements) {
    std::memset(&desc, 0, sizeof desc);
    desc.struct_size = sizeof desc;
    desc.struct_version = EF_TENSOR_DESC_VERSION;
    if (ef_predictor_input_spec(predictor, &desc) != EF_OK) return false;

    jfloat* data = env->GetFloatArrayElements(input, nullptr);
    if (data == nullptr) return false;
    desc.data = data;
    desc.data_size = static_cast<size_t>(env->GetArrayLength(input)) * sizeof(jfloat);
    *elements = data;
    return true;
}

jint copy_buffer_to_array(JNIEnv* env, ef_buf_t* buffer, jfloatArray output) {
    const void* view = nullptr;
    size_t size = 0;
    ef_status_t status = ef_buf_data(buffer, &view, &size);
    if (status != EF_OK) return status;

    const jsize length = env->GetArrayLength(output);
    if (size != static_cast<size_t>(length) * sizeof(jfloat)) {
        return EF_RUNTIME_ERROR;  // output contract mismatch: never overrun the array
    }
    env->SetFloatArrayRegion(output, 0, length, static_cast<const jfloat*>(view));
    return EF_OK;
}

}  // namespace

extern "C" {

JNIEXPORT jint JNICALL Java_dev_edgeflow_android_NativeBinding_nativeAbiVersion(
    JNIEnv*, jobject) {
    return static_cast<jint>(ef_abi_version());
}

JNIEXPORT jstring JNICALL Java_dev_edgeflow_android_NativeBinding_nativeVersion(
    JNIEnv* env, jobject) {
    return to_jstring(env, ef_version());
}

JNIEXPORT jstring JNICALL Java_dev_edgeflow_android_NativeBinding_nativeStatusString(
    JNIEnv* env, jobject, jint status) {
    return to_jstring(env, ef_status_string(static_cast<ef_status_t>(status)));
}

JNIEXPORT jstring JNICALL Java_dev_edgeflow_android_NativeBinding_nativeLastErrorMessage(
    JNIEnv* env, jobject) {
    return to_jstring(env, ef_last_error_message());
}

JNIEXPORT jlong JNICALL Java_dev_edgeflow_android_NativeBinding_nativeEngineCreate(
    JNIEnv* env, jobject, jint max_sessions, jstring storage_root, jintArray out_status) {
    const std::string root = from_jstring(env, storage_root);
    ef_engine_config_t config;
    std::memset(&config, 0, sizeof config);
    config.struct_size = sizeof config;
    config.struct_version = EF_ENGINE_CONFIG_VERSION;
    config.max_sessions = static_cast<uint32_t>(max_sessions);
    config.storage_root = root.c_str();

    ef_engine_t* engine = nullptr;
    const ef_status_t status = ef_engine_create(&config, &engine);
    const jint reported = static_cast<jint>(status);
    env->SetIntArrayRegion(out_status, 0, 1, &reported);
    if (status != EF_OK) return 0;
    return to_handle(engine);
}

JNIEXPORT void JNICALL Java_dev_edgeflow_android_NativeBinding_nativeEngineDestroy(
    JNIEnv*, jobject, jlong engine) {
    ef_engine_destroy(from_handle<ef_engine_t>(engine));
}

JNIEXPORT jlong JNICALL Java_dev_edgeflow_android_NativeBinding_nativePredictorCreate(
    JNIEnv* env, jobject, jlong engine, jstring model_name, jintArray out_status) {
    const std::string name = from_jstring(env, model_name);
    ef_predictor_t* predictor = nullptr;
    const ef_status_t status =
        ef_predictor_create(from_handle<ef_engine_t>(engine), name.c_str(), &predictor);
    const jint reported = static_cast<jint>(status);
    env->SetIntArrayRegion(out_status, 0, 1, &reported);
    if (status != EF_OK) return 0;
    return to_handle(predictor);
}

JNIEXPORT jint JNICALL Java_dev_edgeflow_android_NativeBinding_nativePredictorWarm(
    JNIEnv*, jobject, jlong predictor) {
    return static_cast<jint>(ef_predictor_warm(from_handle<ef_predictor_t>(predictor)));
}

JNIEXPORT void JNICALL Java_dev_edgeflow_android_NativeBinding_nativePredictorDestroy(
    JNIEnv*, jobject, jlong predictor) {
    ef_predictor_destroy(from_handle<ef_predictor_t>(predictor));
}

// Layout: [status, dtype, rank, shape0..shape7, dataSize] (12 longs).
JNIEXPORT jlongArray JNICALL Java_dev_edgeflow_android_NativeBinding_nativePredictorSpec(
    JNIEnv* env, jobject, jlong predictor, jboolean is_input) {
    ef_predictor_t* handle = from_handle<ef_predictor_t>(predictor);
    ef_tensor_desc_t desc;
    std::memset(&desc, 0, sizeof desc);
    desc.struct_size = sizeof desc;
    desc.struct_version = EF_TENSOR_DESC_VERSION;
    const ef_status_t status =
        is_input ? ef_predictor_input_spec(handle, &desc) : ef_predictor_output_spec(handle, &desc);

    jlong values[12];
    values[0] = static_cast<jlong>(status);
    values[1] = static_cast<jlong>(desc.dtype);
    values[2] = static_cast<jlong>(desc.rank);
    for (int index = 0; index < 8; ++index) values[3 + index] = static_cast<jlong>(desc.shape[index]);
    values[11] = static_cast<jlong>(desc.data_size);

    jlongArray result = env->NewLongArray(12);
    if (result != nullptr) env->SetLongArrayRegion(result, 0, 12, values);
    return result;
}

JNIEXPORT jint JNICALL Java_dev_edgeflow_android_NativeBinding_nativePredictorPredict(
    JNIEnv* env, jobject, jlong predictor, jfloatArray input, jfloatArray output) {
    ef_predictor_t* handle = from_handle<ef_predictor_t>(predictor);
    ef_tensor_desc_t desc;
    jfloat* elements = nullptr;
    if (!build_input_descriptor(env, handle, input, desc, &elements)) return EF_INVALID_ARGUMENT;

    ef_buf_t* buffer = nullptr;
    ef_status_t status = ef_predictor_predict(handle, &desc, &buffer);
    env->ReleaseFloatArrayElements(input, elements, JNI_ABORT);
    if (status != EF_OK) return static_cast<jint>(status);

    status = copy_buffer_to_array(env, buffer, output);
    ef_buf_release(buffer);
    return static_cast<jint>(status);
}

JNIEXPORT jlong JNICALL Java_dev_edgeflow_android_NativeBinding_nativeSubmit(
    JNIEnv* env, jobject, jlong predictor, jfloatArray input, jintArray out_status) {
    ef_predictor_t* handle = from_handle<ef_predictor_t>(predictor);
    ef_tensor_desc_t desc;
    jfloat* elements = nullptr;
    if (!build_input_descriptor(env, handle, input, desc, &elements)) {
        const jint reported = EF_INVALID_ARGUMENT;
        env->SetIntArrayRegion(out_status, 0, 1, &reported);
        return 0;
    }

    ef_run_t* run = nullptr;
    const ef_status_t status = ef_predictor_submit(handle, &desc, &run);
    env->ReleaseFloatArrayElements(input, elements, JNI_ABORT);
    const jint reported = static_cast<jint>(status);
    env->SetIntArrayRegion(out_status, 0, 1, &reported);
    if (status != EF_OK) return 0;
    return to_handle(run);
}

JNIEXPORT jint JNICALL Java_dev_edgeflow_android_NativeBinding_nativeRunPoll(
    JNIEnv* env, jobject, jlong run, jintArray out_state) {
    ef_run_state_t state = EF_RUN_QUEUED;
    const ef_status_t status = ef_run_poll(from_handle<ef_run_t>(run), &state);
    const jint reported = static_cast<jint>(state);
    env->SetIntArrayRegion(out_state, 0, 1, &reported);
    return static_cast<jint>(status);
}

JNIEXPORT jint JNICALL Java_dev_edgeflow_android_NativeBinding_nativeRunWait(
    JNIEnv*, jobject, jlong run, jint timeout_ms) {
    return static_cast<jint>(
        ef_run_wait(from_handle<ef_run_t>(run), static_cast<uint32_t>(timeout_ms)));
}

JNIEXPORT jint JNICALL Java_dev_edgeflow_android_NativeBinding_nativeRunCancel(
    JNIEnv*, jobject, jlong run) {
    return static_cast<jint>(ef_run_cancel(from_handle<ef_run_t>(run)));
}

JNIEXPORT jint JNICALL Java_dev_edgeflow_android_NativeBinding_nativeRunResult(
    JNIEnv* env, jobject, jlong run, jfloatArray output) {
    ef_buf_t* buffer = nullptr;
    ef_status_t status = ef_run_result(from_handle<ef_run_t>(run), &buffer);
    if (status != EF_OK) return static_cast<jint>(status);
    status = copy_buffer_to_array(env, buffer, output);
    ef_buf_release(buffer);
    return static_cast<jint>(status);
}

JNIEXPORT void JNICALL Java_dev_edgeflow_android_NativeBinding_nativeRunRelease(
    JNIEnv*, jobject, jlong run) {
    ef_run_release(from_handle<ef_run_t>(run));
}

}  // extern "C"
