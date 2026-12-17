package com.mastering.app

object NativeEngine {
    init {
        System.loadLibrary("mastering_native")
    }

    external fun prepare(sampleRate: Double)
    external fun startAudio(): Boolean
    external fun stopAudio()
    external fun pushParameter(paramId: Int, value: Double): Boolean
    external fun popTelemetry(): FloatArray?

    object ParamId {
        const val EQ_SUB_DB = 0
        const val EQ_LOW_MID_DB = 1
        const val EQ_HIGH_MID_DB = 2
        const val EQ_AIR_DB = 3
        const val DRIVE = 4
        const val CEILING_DB = 5
        const val RESET_METERS = 6
    }
}
