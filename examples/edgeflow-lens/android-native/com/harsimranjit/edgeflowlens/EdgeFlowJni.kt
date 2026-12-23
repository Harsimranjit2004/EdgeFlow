package com.harsimranjit.edgeflowlens

import com.facebook.react.bridge.Arguments
import com.facebook.react.bridge.Promise
import com.facebook.react.bridge.WritableMap
import org.json.JSONArray
import org.json.JSONObject

object EdgeFlowJni {
  init { System.loadLibrary("edgeflow_rn") }
  external fun call(method: String, argsJson: String): String
}

internal class NativeFailure(val code: String, message: String) : Exception(message)

internal fun callNative(method: String, args: JSONArray): Any? {
  val res = JSONObject(EdgeFlowJni.call(method, args.toString()))
  if (!res.optBoolean("ok", false)) {
    throw NativeFailure(res.optInt("status", 1).toString(), res.optString("message", "native call failed"))
  }
  return when (val v = res.opt("value")) {
    null, JSONObject.NULL -> null
    is JSONObject, is JSONArray -> v.toString()
    else -> v
  }
}

internal fun dispatchPromise(method: String, args: JSONArray, promise: Promise) {
  try {
    promise.resolve(callNative(method, args))
  } catch (f: NativeFailure) {
    promise.reject(f.code, f.message)
  } catch (e: Exception) {
    promise.reject("1", e.message, e)
  }
}

internal fun argsOf(vararg values: Any?): JSONArray {
  val a = JSONArray()
  for (v in values) a.put(v ?: JSONObject.NULL)
  return a
}

internal fun specToMap(handle: Double, isInput: Boolean): WritableMap {
  val res = JSONObject(EdgeFlowJni.call("predictorSpec", argsOf(handle, isInput).toString()))
  if (!res.optBoolean("ok", false)) {
    throw NativeFailure(res.optInt("status", 1).toString(), res.optString("message", "spec failed"))
  }
  val v = res.getJSONObject("value")
  val map = Arguments.createMap()
  map.putInt("dtype", v.getInt("dtype"))
  map.putInt("rank", v.getInt("rank"))
  val shape = v.getJSONArray("shape")
  val arr = Arguments.createArray()
  for (i in 0 until shape.length()) arr.pushDouble(shape.getDouble(i))
  map.putArray("shape", arr)
  map.putDouble("dataSize", v.getDouble("dataSize"))
  return map
}
