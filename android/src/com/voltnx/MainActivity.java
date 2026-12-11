package com.voltnx;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Canvas;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import android.graphics.Color;
import android.graphics.Paint;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

public class MainActivity extends Activity {
    private static final int PICK_ROM_CODE = 2001;

    static {
        try {
            System.loadLibrary("volt_nx");
        } catch (UnsatisfiedLinkError ignored) {
        }
    }

    public native long nativeAdvanceTicks(long frames);
    public native String nativeGetStatus(long buttons);
    public native String nativeRunRom(String romPath, long frames, long buttons);

    private final Handler uiHandler = new Handler(Looper.getMainLooper());
    private SurfaceView surfaceView;
    private TextView logView;
    private volatile boolean running = false;
    private String selectedRom = "Nenhuma ROM selecionada";
    private String cachedRomPath = "";

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        attachConfigControls();
        updateTouchControlsVisibility();
        super.onCreate(savedInstanceState);

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(Color.parseColor("#121212"));
        root.setPadding(24, 24, 24, 24);

        TextView title = new TextView(this);
        title.setText("VOLT-NX Android");
        title.setTextColor(Color.WHITE);
        title.setTextSize(20f);
        root.addView(title);

        surfaceView = new SurfaceView(this);
        LinearLayout.LayoutParams surfLp = new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, 300
        );
        surfLp.setMargins(0, 16, 0, 16);
        surfaceView.setLayoutParams(surfLp);
        surfaceView.getHolder().addCallback(new SurfaceHolder.Callback() {
            @Override
            public void surfaceCreated(SurfaceHolder holder) {
                renderSurface(holder, "Pronto");
            }

            @Override
            public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
                renderSurface(holder, "Superficie " + width + "x" + height);
            }

            @Override
            public void surfaceDestroyed(SurfaceHolder holder) {
            }
        });
        root.addView(surfaceView);

        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);

        Button pickBtn = new Button(this);
        pickBtn.setText("Escolher ROM");
        pickBtn.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                i.addCategory(Intent.CATEGORY_OPENABLE);
                i.setType("*/*");
                startActivityForResult(i, PICK_ROM_CODE);
            }
        });
        row.addView(pickBtn);

        Button stepBtn = new Button(this);
        stepBtn.setText("Rodar 60 Frames");
        stepBtn.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                runFramesAsync(60L);
            }
        });
        row.addView(stepBtn);

        root.addView(row);

        ScrollView scroll = new ScrollView(this);
        logView = new TextView(this);
        logView.setTextColor(Color.parseColor("#E0E0E0"));
        logView.setPadding(0, 16, 0, 0);
        logView.setText("Aguardando acao...\n" + selectedRom);
        scroll.addView(logView);
        root.addView(scroll);

        setContentView(root);
    }

    private void renderSurface(SurfaceHolder holder, String msg) {
        if (holder == null) return;
        Canvas c = null;
        try {
            c = holder.lockCanvas();
            if (c == null) return;
            c.drawColor(Color.parseColor("#1E2430"));
            Paint p = new Paint();
            p.setColor(Color.WHITE);
            p.setTextSize(28f);
            p.setAntiAlias(true);
            c.drawText("VOLT-NX | " + msg, 24f, 64f, p);
        } finally {
            if (c != null) holder.unlockCanvasAndPost(c);
        }
    }

    private void runFramesAsync(final long frames) {
        if (running) return;
        running = true;
        renderSurface(surfaceView.getHolder(), "Executando " + frames + "f");
        new Thread(new Runnable() {
            @Override
            public void run() {
                String status;
                try {
                    if (cachedRomPath != null && !cachedRomPath.isEmpty()) {
                        status = nativeRunRom(cachedRomPath, frames, 1L);
                    } else {
                        nativeAdvanceTicks(frames);
                        status = nativeGetStatus(1L);
                    }
                } catch (Throwable t) {
                    status = "JNI indisponivel neste build: " + t.getMessage();
                }
                final String finalStatus = status;
                uiHandler.post(new Runnable() {
                    @Override
                    public void run() {
                        running = false;
                        renderSurface(surfaceView.getHolder(), "Concluido");
                        logView.setText("ROM: " + selectedRom + "\n" + finalStatus);
                    }
                });
            }
        }, "volt-nx-worker").start();
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == PICK_ROM_CODE && resultCode == RESULT_OK && data != null && data.getData() != null) {
            Uri uri = data.getData();
            selectedRom = uri.toString();
            String copied = copyUriToCache(uri);
            if (copied != null) {
                cachedRomPath = copied;
                logView.setText("ROM pronta:\n" + selectedRom + "\nCache: " + cachedRomPath);
            } else {
                cachedRomPath = "";
                logView.setText("Falha ao copiar ROM do URI:\n" + selectedRom);
            }
        }
    }

    private String copyUriToCache(Uri uri) {
        String ext = ".nsp";
          String rawName = uri.getLastPathSegment();
          if (rawName != null && rawName.contains(".")) {
              String candidate = rawName.substring(rawName.lastIndexOf('.')).replaceAll("[^a-zA-Z0-9.]", "");
              if (candidate.length() >= 2 && candidate.length() <= 8) {
                  ext = candidate;
              }
          }
          File outFile = new File(getCacheDir(), "selected_rom" + ext);
        triggerAutoRunIfReady();
        try (InputStream in = getContentResolver().openInputStream(uri);
             OutputStream out = new FileOutputStream(outFile)) {
            if (in == null) return null;
            byte[] buf = new byte[65536];
            int n;
            while ((n = in.read(buf)) != -1) {
                out.write(buf, 0, n);
            }
            out.flush();
            return outFile.getAbsolutePath();
        } catch (Throwable t) {
            return null;
        }
    }
    
    private boolean autoRunOnRomLoad = true;
    private boolean showTouchControls = true;
    private boolean romAutoStarted = false;
    private android.widget.LinearLayout configPanelView = null;

    private void triggerAutoRunIfReady() {
        if (!autoRunOnRomLoad || romAutoStarted) return;
        romAutoStarted = true;
    }

    private void updateTouchControlsVisibility() {
        int v = showTouchControls ? android.view.View.VISIBLE : android.view.View.GONE;
        try {
            java.lang.reflect.Field f = this.getClass().getDeclaredField("touchOverlay");
            f.setAccessible(true);
            Object obj = f.get(this);
            if (obj instanceof android.view.View) {
                ((android.view.View) obj).setVisibility(v);
            }
        } catch (Throwable ignored) {}
    }

    private void attachConfigControls() {
        if (configPanelView != null) return;
        float d = getResources().getDisplayMetrics().density;
        android.widget.LinearLayout panel = new android.widget.LinearLayout(this);
        panel.setOrientation(android.widget.LinearLayout.VERTICAL);
        panel.setBackgroundColor(android.graphics.Color.argb(225, 22, 24, 30));
        int pad = (int) (12 * d);
        panel.setPadding(pad, pad, pad, pad);
        panel.setVisibility(android.view.View.GONE);

        android.widget.Switch swAuto = new android.widget.Switch(this);
        swAuto.setText("Auto ao abrir ROM");
        swAuto.setChecked(autoRunOnRomLoad);
        swAuto.setTextColor(android.graphics.Color.WHITE);
        swAuto.setOnCheckedChangeListener((b, checked) -> {
            autoRunOnRomLoad = checked;
            if (checked) triggerAutoRunIfReady();
        });

        android.widget.Switch swTouch = new android.widget.Switch(this);
        swTouch.setText("Controles na tela");
        swTouch.setChecked(showTouchControls);
        swTouch.setTextColor(android.graphics.Color.WHITE);
        swTouch.setOnCheckedChangeListener((b, checked) -> {
            showTouchControls = checked;
            updateTouchControlsVisibility();
        });

        panel.addView(swAuto);
        panel.addView(swTouch);

        android.widget.Button btnConfig = new android.widget.Button(this);
        btnConfig.setText("Config");
        btnConfig.setTextSize(12f);
        btnConfig.setOnClickListener(v -> {
            if (panel.getVisibility() == android.view.View.VISIBLE) {
                panel.setVisibility(android.view.View.GONE);
            } else {
                panel.setVisibility(android.view.View.VISIBLE);
            }
        });

        android.widget.FrameLayout.LayoutParams btnLp = new android.widget.FrameLayout.LayoutParams(
            android.widget.FrameLayout.LayoutParams.WRAP_CONTENT,
            android.widget.FrameLayout.LayoutParams.WRAP_CONTENT,
            android.view.Gravity.TOP | android.view.Gravity.END
        );
        btnLp.topMargin = (int) (8 * d);
        btnLp.rightMargin = (int) (8 * d);

        android.widget.FrameLayout.LayoutParams panelLp = new android.widget.FrameLayout.LayoutParams(
            (int) (220 * d),
            android.widget.FrameLayout.LayoutParams.WRAP_CONTENT,
            android.view.Gravity.TOP | android.view.Gravity.END
        );
        panelLp.topMargin = (int) (52 * d);
        panelLp.rightMargin = (int) (8 * d);

        addContentView(btnConfig, btnLp);
        addContentView(panel, panelLp);
        configPanelView = panel;
    }

}
