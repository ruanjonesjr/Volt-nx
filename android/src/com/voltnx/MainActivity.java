package com.voltnx;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;

public class MainActivity extends Activity {
    private static final int PICK_ROM_CODE = 2001;
    private static final long A=1L, B=2L, X=4L, Y=8L, L=64L, R=128L,
        ZL=256L, ZR=512L, PLUS=1024L, MINUS=2048L,
        LEFT=4096L, UP=8192L, RIGHT=16384L, DOWN=32768L;

    static {
        try { System.loadLibrary("volt_nx"); }
        catch (UnsatisfiedLinkError ignored) { }
    }

    public native long nativeAdvanceTicks(long frames);
    public native String nativeGetStatus(long buttons);
    public native String nativeRunRom(String romPath, long frames, long buttons);
    public native void nativeSetButtons(long buttons);

    private final Handler ui = new Handler(Looper.getMainLooper());
    private SurfaceView screen;
    private TextView statusView;
    private String selectedName = "Nenhum jogo selecionado";
    private String romPath = "";
    private String screenMessage = "Selecione um arquivo de jogo";
    private volatile boolean booting = false;
    private long heldButtons = 0L;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().setStatusBarColor(Color.rgb(8, 12, 18));
        getWindow().setNavigationBarColor(Color.rgb(8, 12, 18));
        getWindow().getDecorView().setSystemUiVisibility(
            View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);

        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(Color.rgb(8, 12, 18));

        LinearLayout base = new LinearLayout(this);
        base.setOrientation(LinearLayout.VERTICAL);
        base.setPadding(dp(12), dp(10), dp(12), dp(8));

        LinearLayout header = new LinearLayout(this);
        header.setGravity(Gravity.CENTER_VERTICAL);
        header.setOrientation(LinearLayout.HORIZONTAL);
        TextView title = label("VOLT-NX", 20, Color.WHITE);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        header.addView(title, new LinearLayout.LayoutParams(0, dp(42), 1));
        Button open = new Button(this);
        open.setText("ABRIR JOGO");
        open.setOnClickListener(v -> chooseRom());
        header.addView(open);
        base.addView(header);

        FrameLayout viewport = new FrameLayout(this);
        screen = new SurfaceView(this);
        screen.setBackgroundColor(Color.rgb(13, 21, 32));
        viewport.addView(screen, new FrameLayout.LayoutParams(
            FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
        screen.getHolder().addCallback(new SurfaceHolder.Callback() {
            @Override public void surfaceCreated(SurfaceHolder h) { drawScreen(); }
            @Override public void surfaceChanged(SurfaceHolder h, int f, int w, int hgt) { drawScreen(); }
            @Override public void surfaceDestroyed(SurfaceHolder h) { }
        });
        LinearLayout.LayoutParams vp = new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f);
        vp.topMargin = dp(8);
        vp.bottomMargin = dp(8);
        base.addView(viewport, vp);

        statusView = label("Pronto. Selecione um arquivo NSP, XCI ou NRO.", 12, Color.LTGRAY);
        statusView.setPadding(dp(4), dp(4), dp(4), dp(8));
        base.addView(statusView);
        root.addView(base);

        // Controles virtuais sobre a área de jogo.
        LinearLayout dpad = new LinearLayout(this);
        dpad.setOrientation(LinearLayout.VERTICAL);
        dpad.setGravity(Gravity.CENTER);
        dpad.addView(touchButton("▲", UP));
        LinearLayout middle = new LinearLayout(this);
        middle.addView(touchButton("◀", LEFT));
        middle.addView(touchButton("▼", DOWN));
        middle.addView(touchButton("▶", RIGHT));
        dpad.addView(middle);
        FrameLayout.LayoutParams dpLp = new FrameLayout.LayoutParams(
            FrameLayout.LayoutParams.WRAP_CONTENT, FrameLayout.LayoutParams.WRAP_CONTENT,
            Gravity.BOTTOM | Gravity.START);
        dpLp.leftMargin = dp(18); dpLp.bottomMargin = dp(68);
        root.addView(dpad, dpLp);

        LinearLayout face = new LinearLayout(this);
        face.setOrientation(LinearLayout.VERTICAL);
        face.setGravity(Gravity.CENTER);
        LinearLayout row1 = new LinearLayout(this);
        row1.addView(touchButton("X", X)); row1.addView(touchButton("Y", Y));
        LinearLayout row2 = new LinearLayout(this);
        row2.addView(touchButton("B", B)); row2.addView(touchButton("A", A));
        face.addView(row1); face.addView(row2);
        FrameLayout.LayoutParams faceLp = new FrameLayout.LayoutParams(
            FrameLayout.LayoutParams.WRAP_CONTENT, FrameLayout.LayoutParams.WRAP_CONTENT,
            Gravity.BOTTOM | Gravity.END);
        faceLp.rightMargin = dp(18); faceLp.bottomMargin = dp(68);
        root.addView(face, faceLp);

        LinearLayout shoulders = new LinearLayout(this);
        shoulders.addView(touchButton("L", L));
        shoulders.addView(touchButton("ZL", ZL));
        shoulders.addView(touchButton("−", MINUS));
        shoulders.addView(touchButton("+", PLUS));
        shoulders.addView(touchButton("ZR", ZR));
        shoulders.addView(touchButton("R", R));
        FrameLayout.LayoutParams shLp = new FrameLayout.LayoutParams(
            FrameLayout.LayoutParams.WRAP_CONTENT, FrameLayout.LayoutParams.WRAP_CONTENT,
            Gravity.TOP | Gravity.CENTER_HORIZONTAL);
        shLp.topMargin = dp(58);
        root.addView(shoulders, shLp);

        setContentView(root);
        drawScreen();
    }

    private TextView label(String value, int size, int color) {
        TextView t = new TextView(this);
        t.setText(value); t.setTextSize(size); t.setTextColor(color);
        return t;
    }

    private int dp(float value) {
        return (int)(value * getResources().getDisplayMetrics().density + 0.5f);
    }

    private Button touchButton(String text, long mask) {
        Button b = new Button(this);
        b.setText(text);
        b.setTextSize(12f);
        b.setMinWidth(dp(46));
        b.setMinHeight(dp(44));
        b.setPadding(dp(4), 0, dp(4), 0);
        b.setAlpha(0.82f);
        b.setOnTouchListener((v, event) -> {
            if (event.getAction() == MotionEvent.ACTION_DOWN ||
                event.getAction() == MotionEvent.ACTION_POINTER_DOWN) {
                heldButtons |= mask;
                nativeSetButtons(heldButtons);
                v.setPressed(true);
                return true;
            }
            if (event.getAction() == MotionEvent.ACTION_UP ||
                event.getAction() == MotionEvent.ACTION_CANCEL ||
                event.getAction() == MotionEvent.ACTION_POINTER_UP) {
                heldButtons &= ~mask;
                nativeSetButtons(heldButtons);
                v.setPressed(false);
                return true;
            }
            return true;
        });
        return b;
    }

    private void chooseRom() {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType("*/*");
        startActivityForResult(i, PICK_ROM_CODE);
    }

    @Override protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != PICK_ROM_CODE || resultCode != RESULT_OK ||
            data == null || data.getData() == null) return;
        Uri uri = data.getData();
        String name = uri.getLastPathSegment();
        selectedName = name == null ? "Jogo selecionado" : name;
        String copied = copyToCache(uri, name);
        if (copied == null) {
            screenMessage = "Falha ao copiar o arquivo selecionado";
            statusView.setText(screenMessage);
        } else {
            romPath = copied;
            screenMessage = "Arquivo selecionado — verificando formato";
            statusView.setText(selectedName + "\nPreparando tentativa de inicialização...");
            runRom();
        }
        drawScreen();
    }

    private String copyToCache(Uri uri, String name) {
        String ext = ".bin";
        if (name != null && name.lastIndexOf('.') >= 0) {
            String candidate = name.substring(name.lastIndexOf('.')).replaceAll("[^a-zA-Z0-9.]", "");
            if (candidate.length() <= 8) ext = candidate;
        }
        File out = new File(getCacheDir(), "volt_game" + ext);
        try (InputStream in = getContentResolver().openInputStream(uri);
             OutputStream stream = new FileOutputStream(out)) {
            if (in == null) return null;
            byte[] buffer = new byte[1024 * 1024];
            int count;
            while ((count = in.read(buffer)) != -1) stream.write(buffer, 0, count);
            stream.flush();
            return out.getAbsolutePath();
        } catch (Exception e) { return null; }
    }

    private void runRom() {
        if (booting || romPath.isEmpty()) return;
        booting = true;
        screenMessage = "Analisando arquivo...";
        drawScreen();
        new Thread(() -> {
            String result;
            try { result = nativeRunRom(romPath, 1L, heldButtons); }
            catch (Throwable t) { result = "Falha no núcleo nativo: " + t.getMessage(); }
            final String message = result == null ? "Núcleo não retornou estado." : result;
            ui.post(() -> {
                booting = false;
                // Não apresenta uma tela falsa de jogo: informa o estado real do boot.
                screenMessage = message;
                statusView.setText(selectedName + "\n" + message);
                drawScreen();
            });
        }, "volt-nx-boot").start();
    }

    private void drawScreen() {
        if (screen == null || screen.getHolder() == null) return;
        Canvas c = null;
        try {
            c = screen.getHolder().lockCanvas();
            if (c == null) return;
            c.drawColor(Color.rgb(12, 19, 29));
            Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
            p.setColor(Color.rgb(80, 190, 255));
            p.setTextSize(dp(24));
            p.setTypeface(Typeface.DEFAULT_BOLD);
            c.drawText("VOLT-NX", dp(24), dp(48), p);
            p.setColor(Color.WHITE);
            p.setTextSize(dp(16));
            c.drawText(selectedName, dp(24), dp(82), p);
            p.setColor(Color.LTGRAY);
            p.setTextSize(dp(12));
            String msg = screenMessage == null ? "" : screenMessage;
            if (msg.length() > 100) msg = msg.substring(0, 100) + "...";
            c.drawText(msg, dp(24), dp(112), p);
            p.setColor(Color.rgb(110, 130, 150));
            c.drawText("A área de jogo será exibida aqui quando o renderizador estiver ativo.",
                dp(24), dp(142), p);
        } catch (Exception ignored) {
        } finally {
            if (c != null) screen.getHolder().unlockCanvasAndPost(c);
        }
    }
}
