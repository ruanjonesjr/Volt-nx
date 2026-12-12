package org.yuzu.yuzu_emu;

import android.view.Surface;

/**
 * Minimal VOLT-NX bridge to the upstream Yuzu Android JNI API.
 * The implementation is provided by libyuzu-android.so.
 */
public final class NativeLibrary {
    static {
        System.loadLibrary("yuzu-android");
    }

    public native void setAppDirectory(String directory);
    public native void initializeSystem(boolean reload);
    public native void run(String path, int programIndex, boolean frontendInitiated);
    public native void surfaceChanged(Surface surface);
    public native void surfaceDestroyed();
    public native void stopEmulation();
    public native void pauseEmulation();
    public native void unpauseEmulation();
    public native boolean isRunning();
}
