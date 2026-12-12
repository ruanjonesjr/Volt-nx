package org.yuzu.yuzu_emu.disk_shader_cache;

public final class DiskShaderCacheProgress {
    public enum LoadCallbackStage { Prepare, Build, Complete }
    public static void loadProgress(int stage, int progress, int max) {}
}