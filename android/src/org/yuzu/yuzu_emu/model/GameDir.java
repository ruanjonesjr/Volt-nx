package org.yuzu.yuzu_emu.model;

public final class GameDir {
    public final String directory;
    public final boolean deepScan;
    public GameDir(String directory, boolean deepScan) {
        this.directory = directory;
        this.deepScan = deepScan;
    }
}