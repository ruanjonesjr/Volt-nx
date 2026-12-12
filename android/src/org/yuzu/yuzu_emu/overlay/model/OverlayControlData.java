package org.yuzu.yuzu_emu.overlay.model;

import kotlin.Pair;

public final class OverlayControlData {
    public String id;
    public boolean enabled;
    public Pair<Integer, Integer> landscapePosition;
    public Pair<Integer, Integer> portraitPosition;
    public Pair<Integer, Integer> foldablePosition;
    public OverlayControlData(String id, boolean enabled, Pair<Integer, Integer> landscapePosition,
            Pair<Integer, Integer> portraitPosition, Pair<Integer, Integer> foldablePosition) {
        this.id = id;
        this.enabled = enabled;
        this.landscapePosition = landscapePosition;
        this.portraitPosition = portraitPosition;
        this.foldablePosition = foldablePosition;
    }
}