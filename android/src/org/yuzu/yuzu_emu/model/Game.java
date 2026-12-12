package org.yuzu.yuzu_emu.model;

public final class Game {
    public String title;
    public String path;
    public String programId;
    public String developer;
    public String version;
    public boolean isHomebrew;
    public Game(String title, String path, String programId, String developer, String version, boolean isHomebrew) {
        this.title = title;
        this.path = path;
        this.programId = programId;
        this.developer = developer;
        this.version = version;
        this.isHomebrew = isHomebrew;
    }
}