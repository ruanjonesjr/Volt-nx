package org.yuzu.yuzu_emu.model;

public final class Patch {
    public boolean enabled;
    public String name;
    public String version;
    public int type;
    public String programId;
    public String titleId;
    public Patch(boolean enabled, String name, String version, int type, String programId, String titleId) {
        this.enabled = enabled;
        this.name = name;
        this.version = version;
        this.type = type;
        this.programId = programId;
        this.titleId = titleId;
    }
}