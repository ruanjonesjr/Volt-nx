package org.yuzu.yuzu_emu.features.input;

/** Thin JNI entry points for Yuzu's Android virtual controller. */
public final class NativeInput {
    private NativeInput() {}
    public static native void onOverlayButtonEventImpl(int port, int buttonId, int action);
    public static native void onOverlayJoystickEventImpl(int port, int stickId, float x, float y);
    public static native void onTouchPressed(int id, float x, float y);
    public static native void onTouchMoved(int id, float x, float y);
    public static native void onTouchReleased(int id);
}
