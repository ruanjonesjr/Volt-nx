package org.yuzu.yuzu_emu.applets.keyboard;

public final class SoftwareKeyboard {
    public static final class KeyboardConfig {
        public String ok_text, header_text, sub_text, guide_text, initial_text;
        public short left_optional_symbol_key, right_optional_symbol_key;
        public int max_text_length, min_text_length, initial_cursor_position;
        public int type, password_mode, text_draw_type, key_disable_flags;
        public boolean use_blur_background, enable_backspace_button, enable_return_button, disable_cancel_button;
    }

    public static final class KeyboardData {
        public String text;
        public int result;
        public KeyboardData(String text, int result) { this.text = text; this.result = result; }
    }

    public static KeyboardData executeNormal(KeyboardConfig config) {
        String initial = config == null || config.initial_text == null ? "" : config.initial_text;
        return new KeyboardData(initial, 0);
    }

    public static void executeInline(KeyboardConfig config) {}
}
