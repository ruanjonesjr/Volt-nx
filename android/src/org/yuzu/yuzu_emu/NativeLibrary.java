package org.yuzu.yuzu_emu;

import android.view.Surface;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import java.io.File;

/**
 * Minimal VOLT-NX bridge to the upstream Yuzu Android JNI API.
 * The implementation is provided by libyuzu-android.so.
 */
public final class NativeLibrary {
    private static MainActivityBridge activityBridge;
    public static void setActivityBridge(MainActivityBridge bridge) { activityBridge = bridge; }
    public static void onEmulationStarted() { if (activityBridge != null) activityBridge.onEmulationStarted(); }
    public static void onEmulationStopped(int status) { if (activityBridge != null) activityBridge.onEmulationStopped(status); }
    public static void onProgramChanged(int index) { if (activityBridge != null) activityBridge.onProgramChanged(index); }
    public static void exitEmulationActivity(int status) { onEmulationStopped(status); }
    public static int openContentUri(String path, String mode) {
        if (activityBridge == null) return -1;
        try { ParcelFileDescriptor fd = activityBridge.openContentUri(path, mode); return fd == null ? -1 : fd.detachFd(); }
        catch (Exception error) { return -1; }
    }
    public static long getSize(String path) { File f = new File(path); return f.exists() ? f.length() : 0; }
    public static boolean exists(String path) { return path != null && (new File(path).exists() || (activityBridge != null && activityBridge.exists(path))); }
    public static boolean isDirectory(String path) { return path != null && new File(path).isDirectory(); }
    public static String getParentDirectory(String path) { File p = path == null ? null : new File(path).getParentFile(); return p == null ? "" : p.getAbsolutePath(); }
    public static String getFilename(String path) { String n = path == null ? null : Uri.parse(path).getLastPathSegment(); return n == null ? new File(path == null ? "" : path).getName() : n; }
    public interface MainActivityBridge {
        void onEmulationStarted();
        void onEmulationStopped(int status);
        void onProgramChanged(int index);
        ParcelFileDescriptor openContentUri(String path, String mode) throws Exception;
        boolean exists(String path);
    }

    private static boolean nativeLibraryLoaded;
    private static String nativeLibraryLoadError = "";

    static {
        try {
            System.loadLibrary("yuzu-android");
            nativeLibraryLoaded = true;
        } catch (UnsatisfiedLinkError | SecurityException error) {
            nativeLibraryLoaded = false;
            nativeLibraryLoadError = error.toString();
        }
    }

    public static boolean isNativeLibraryLoaded() {
        return nativeLibraryLoaded;
    }

    public static String getNativeLibraryLoadError() {
        return nativeLibraryLoadError;
    }

    public native void setAppDirectory(String directory);
    public native void initializeSystem(boolean reload);
    public native void initializeGpuDriver(String hookLibDir, String customDriverDir, String customDriverName, String fileRedirectDir);
    public native void run(String path, int programIndex, boolean frontendInitiated);
    public native void surfaceChanged(Surface surface);
    public native void surfaceDestroyed();
    public native void stopEmulation();
    public native void pauseEmulation();
    public native void unpauseEmulation();
    public native boolean isRunning();
    public static native void submitInlineKeyboardText(String text);
    public static native void submitInlineKeyboardInput(int keyCode);
    public native boolean isPaused();
    public native double[] getPerfStats();
}
