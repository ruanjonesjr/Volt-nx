package org.yuzu.yuzu_emu.features.input;

public interface YuzuInputDevice {
    String getName();
    String getGUID();
    int getPort();
    boolean getSupportsVibration();
    void vibrate(float strength);
    Integer[] getAxes();
    boolean[] hasKeys(int[] keyCodes);
}