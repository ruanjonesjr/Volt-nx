package com.voltnx;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Color;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;

public class MainActivity extends Activity {
    private static final int PICK_ROM_CODE = 2001, PICK_FIRMWARE_CODE = 2002, PICK_KEYS_CODE = 2003;
    private static final long A=1L, B=2L, X=4L, Y=8L, L=64L, R=128L,
        ZL=256L, ZR=512L, PLUS=1024L, MINUS=2048L,
        LEFT=4096L, UP=8192L, RIGHT=16384L, DOWN=32768L;
    private static final int BG = Color.rgb(8, 12, 18);

    static { try { System.loadLibrary("volt_nx"); } catch (UnsatisfiedLinkError ignored) { } }

    public native long nativeAdvanceTicks(long frames);
    public native String nativeGetStatus(long buttons);
    public native String nativeRunRom(String romPath, long frames, long buttons);
    public native void nativeSetButtons(long buttons);
    public native void nativeSetSurface(android.view.Surface surface, int width, int height);
    public native boolean nativeRenderFrame();

    private final Handler ui = new Handler(Looper.getMainLooper());
    private SurfaceView screen;
    private TextView gameStatus;
    private TextView libraryStatus;
    private TextView systemStatus;
    private String selectedName = "Nenhum jogo selecionado";
    private String romPath = "";
    private volatile boolean booting = false;
    private boolean gameScreenVisible = false;
    private long heldButtons = 0L;
    private FrameLayout root;
    private final Runnable framePump = new Runnable() {
        @Override public void run() {
            if (!gameScreenVisible || screen == null) return;
            if (screen.getHolder().getSurface().isValid()) {
                boolean ok = nativeRenderFrame();
                if (!ok && gameStatus != null) gameStatus.setText(nativeGetStatus(heldButtons));
            }
            ui.postDelayed(this, 16L);
        }
    };

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().setStatusBarColor(BG);
        getWindow().setNavigationBarColor(BG);
        showLibraryScreen();
    }

    private void showLibraryScreen() {
        gameScreenVisible = false;
        ui.removeCallbacks(framePump);
        root = new FrameLayout(this);
        root.setBackgroundColor(BG);

        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(dp(20), dp(22), dp(20), dp(20));

        TextView title = label("VOLT-NX", 28, Color.WHITE);
        title.setTypeface(android.graphics.Typeface.DEFAULT_BOLD);
        page.addView(title);

        TextView subtitle = label("EMULADOR • ANDROID", 12, Color.LTGRAY);
        subtitle.setPadding(0, dp(3), 0, dp(28));
        page.addView(subtitle);

        TextView libraryTitle = label("Minha biblioteca", 20, Color.WHITE);
        libraryTitle.setTypeface(android.graphics.Typeface.DEFAULT_BOLD);
        page.addView(libraryTitle);

        TextView empty = label("Seus jogos aparecerão aqui.", 14, Color.LTGRAY);
        empty.setPadding(0, dp(12), 0, dp(18));
        page.addView(empty);

        Button open = new Button(this);
        open.setText("ABRIR JOGO");
        open.setOnClickListener(v -> chooseRom());
        page.addView(open, new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, dp(54)));

        libraryStatus = label("Selecione um arquivo NSP, XCI ou NRO.", 12, Color.GRAY);
        libraryStatus.setPadding(0, dp(18), 0, 0);
        page.addView(libraryStatus);

        TextView systemTitle = label("Configuração do sistema", 20, Color.WHITE);
        systemTitle.setTypeface(android.graphics.Typeface.DEFAULT_BOLD);
        systemTitle.setPadding(0, dp(28), 0, dp(6));
        page.addView(systemTitle);
        page.addView(label("Importe arquivos extraídos do seu próprio console.", 12, Color.LTGRAY));

        Button firmware = new Button(this);
        firmware.setText("SELECIONAR FIRMWARE");
        firmware.setOnClickListener(v -> chooseSystemFile(PICK_FIRMWARE_CODE));
        page.addView(firmware, new LinearLayout.LayoutParams(-1, dp(50)));

        Button keys = new Button(this);
        keys.setText("IMPORTAR PROD.KEYS");
        keys.setOnClickListener(v -> chooseSystemFile(PICK_KEYS_CODE));
        LinearLayout.LayoutParams keysLp = new LinearLayout.LayoutParams(-1, dp(50));
        keysLp.topMargin = dp(8);
        page.addView(keys, keysLp);

        systemStatus = label(getSystemFilesStatus(), 12, Color.LTGRAY);
        systemStatus.setPadding(0, dp(10), 0, 0);
        page.addView(systemStatus);

        root.addView(page, new FrameLayout.LayoutParams(
            FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
        setContentView(root);
    }

    private void showGameScreen() {
        gameScreenVisible = true;
        root = new FrameLayout(this);
        root.setBackgroundColor(Color.BLACK);

        screen = new SurfaceView(this);
        screen.setBackgroundColor(Color.rgb(13, 21, 32));
        root.addView(screen, new FrameLayout.LayoutParams(
            FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
        screen.getHolder().addCallback(new SurfaceHolder.Callback() {
            @Override public void surfaceCreated(SurfaceHolder holder) {
                if (!gameScreenVisible) return;
                nativeSetSurface(holder.getSurface(), Math.max(1, screen.getWidth()),
                    Math.max(1, screen.getHeight()));
                nativeRenderFrame();
                ui.removeCallbacks(framePump);
                ui.post(framePump);
            }
            @Override public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
                if (!gameScreenVisible) return;
                nativeSetSurface(holder.getSurface(), width, height);
                nativeRenderFrame();
            }
            @Override public void surfaceDestroyed(SurfaceHolder holder) {
                ui.removeCallbacks(framePump);
                nativeSetSurface(null, 0, 0);
            }
        });

        // Barra superior da sessão; os controles só existem nesta tela.
        LinearLayout topBar = new LinearLayout(this);
        topBar.setGravity(Gravity.CENTER_VERTICAL);
        topBar.setPadding(dp(8), dp(4), dp(8), dp(4));
        topBar.setBackgroundColor(0x99070B12);
        Button back = new Button(this);
        back.setText("‹");
        back.setMinWidth(dp(48));
        back.setOnClickListener(v -> returnToLibrary());
        topBar.addView(back);
        TextView name = label(selectedName, 13, Color.WHITE);
        topBar.addView(name, new LinearLayout.LayoutParams(0, dp(48), 1));
        Button exit = new Button(this);
        exit.setText("SAIR");
        exit.setOnClickListener(v -> returnToLibrary());
        topBar.addView(exit);
        FrameLayout.LayoutParams topLp = new FrameLayout.LayoutParams(
            FrameLayout.LayoutParams.MATCH_PARENT, dp(54), Gravity.TOP);
        root.addView(topBar, topLp);

        gameStatus = label("Inicializando sessão Vulkan...", 10, Color.WHITE);
        gameStatus.setBackgroundColor(0x88070B12);
        gameStatus.setPadding(dp(8), dp(4), dp(8), dp(4));
        FrameLayout.LayoutParams statusLp = new FrameLayout.LayoutParams(
            FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.WRAP_CONTENT,
            Gravity.BOTTOM);
        root.addView(gameStatus, statusLp);

        addGameControls(root);
        setContentView(root);
        getWindow().getDecorView().setSystemUiVisibility(
            android.view.View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY |
            android.view.View.SYSTEM_UI_FLAG_FULLSCREEN |
            android.view.View.SYSTEM_UI_FLAG_HIDE_NAVIGATION |
            android.view.View.SYSTEM_UI_FLAG_LAYOUT_STABLE |
            android.view.View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION |
            android.view.View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN);
    }

    private void addGameControls(FrameLayout layer) {
        // D-pad em cruz, botões ABXY em losango e sticks circulares.
        FrameLayout dpad = new FrameLayout(this);
        FrameLayout.LayoutParams dpadLp = new FrameLayout.LayoutParams(dp(166), dp(166),
            Gravity.BOTTOM | Gravity.START);
        dpadLp.leftMargin=dp(18); dpadLp.bottomMargin=dp(46);
        addPadKey(dpad,"▲",UP,Gravity.TOP|Gravity.CENTER_HORIZONTAL);
        addPadKey(dpad,"◀",LEFT,Gravity.CENTER_VERTICAL|Gravity.START);
        addPadKey(dpad,"▼",DOWN,Gravity.BOTTOM|Gravity.CENTER_HORIZONTAL);
        addPadKey(dpad,"▶",RIGHT,Gravity.CENTER_VERTICAL|Gravity.END);
        layer.addView(dpad,dpadLp);

        FrameLayout face = new FrameLayout(this);
        FrameLayout.LayoutParams faceLp = new FrameLayout.LayoutParams(dp(166),dp(166),
            Gravity.BOTTOM|Gravity.END);
        faceLp.rightMargin=dp(18); faceLp.bottomMargin=dp(42);
        addPadKey(face,"X",X,Gravity.TOP|Gravity.CENTER_HORIZONTAL);
        addPadKey(face,"Y",Y,Gravity.CENTER_VERTICAL|Gravity.START);
        addPadKey(face,"B",B,Gravity.BOTTOM|Gravity.CENTER_HORIZONTAL);
        addPadKey(face,"A",A,Gravity.CENTER_VERTICAL|Gravity.END);
        layer.addView(face,faceLp);

        TextView leftStick=stickBadge("L");
        FrameLayout.LayoutParams leftLp=new FrameLayout.LayoutParams(dp(104),dp(104),
            Gravity.BOTTOM|Gravity.START);
        leftLp.leftMargin=dp(190);leftLp.bottomMargin=dp(66);layer.addView(leftStick,leftLp);

        TextView rightStick=stickBadge("R");
        FrameLayout.LayoutParams rightLp=new FrameLayout.LayoutParams(dp(104),dp(104),
            Gravity.BOTTOM|Gravity.END);
        rightLp.rightMargin=dp(190);rightLp.bottomMargin=dp(66);layer.addView(rightStick,rightLp);

        LinearLayout shoulders=new LinearLayout(this);
        shoulders.setGravity(Gravity.CENTER);
        shoulders.addView(touchButton("L",L));
        shoulders.addView(touchButton("ZL",ZL));
        shoulders.addView(touchButton("−",MINUS));
        shoulders.addView(touchButton("+",PLUS));
        shoulders.addView(touchButton("ZR",ZR));
        shoulders.addView(touchButton("R",R));
        FrameLayout.LayoutParams shoulderLp=new FrameLayout.LayoutParams(
            FrameLayout.LayoutParams.MATCH_PARENT,dp(52),Gravity.TOP);
        shoulderLp.leftMargin=dp(8);shoulderLp.rightMargin=dp(8);
        shoulderLp.topMargin=dp(58);layer.addView(shoulders,shoulderLp);
    }

    private void addPadKey(FrameLayout parent,String text,long mask,int gravity){
        Button b=touchButton(text,mask);
        android.graphics.drawable.GradientDrawable shape=new android.graphics.drawable.GradientDrawable();
        shape.setShape(android.graphics.drawable.GradientDrawable.OVAL);
        shape.setColor(0xBBDCE3ED);shape.setStroke(dp(2),0x99FFFFFF);
        b.setBackground(shape);b.setTextColor(0xFF172231);b.setTextSize(15);
        b.setMinWidth(0);b.setMinHeight(0);
        FrameLayout.LayoutParams lp=new FrameLayout.LayoutParams(dp(54),dp(54),gravity);
        parent.addView(b,lp);
    }

    private TextView stickBadge(String label){
        TextView v=label(label,17,0xFF172231);
        v.setGravity(Gravity.CENTER);
        v.setTypeface(android.graphics.Typeface.DEFAULT_BOLD);
        android.graphics.drawable.GradientDrawable outer=new android.graphics.drawable.GradientDrawable();
        outer.setShape(android.graphics.drawable.GradientDrawable.OVAL);
        outer.setColor(0x776F7F91);outer.setStroke(dp(3),0xBBDCE3ED);
        v.setBackground(outer);
        return v;
    }

    private void returnToLibrary() {
        ui.removeCallbacks(framePump);
        gameScreenVisible = false;
        heldButtons = 0L;
        nativeSetButtons(0L);
        nativeSetSurface(null, 0, 0);
        screen = null;
        gameStatus = null;
        getWindow().getDecorView().setSystemUiVisibility(0);
        showLibraryScreen();
    }

    private TextView label(String value, int size, int color) {
        TextView t = new TextView(this);
        t.setText(value);
        t.setTextSize(size);
        t.setTextColor(color);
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
        b.setAlpha(0.78f);
        b.setOnTouchListener((v, event) -> {
            int action = event.getActionMasked();
            if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
                heldButtons |= mask;
                nativeSetButtons(heldButtons);
                v.setPressed(true);
                return true;
            }
            if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL ||
                action == MotionEvent.ACTION_POINTER_UP) {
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

    private void chooseSystemFile(int code) {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        startActivityForResult(intent, code);
    }

    private String getSystemFilesStatus() {
        File keys = new File(getFilesDir(), "system/keys/prod.keys");
        String firmware = getPreferences(MODE_PRIVATE).getString("firmware_name", "");
        return "prod.keys: " + (keys.isFile() ? "importado" : "não configurado")
            + "\nFirmware: " + (firmware.isEmpty() ? "não configurado" : firmware);
    }

    private boolean copyPrivate(Uri uri, File destination) {
        try {
            File parent = destination.getParentFile();
            if (parent != null && !parent.exists() && !parent.mkdirs()) return false;
            try (InputStream in = getContentResolver().openInputStream(uri);
                 OutputStream out = new FileOutputStream(destination, false)) {
                if (in == null) return false;
                byte[] buffer = new byte[65536];
                int count;
                while ((count = in.read(buffer)) != -1) out.write(buffer, 0, count);
                out.flush();
            }
            return destination.isFile() && destination.length() > 0;
        } catch (Exception e) { return false; }
    }

    @Override protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (resultCode != RESULT_OK || data == null || data.getData() == null) return;
        Uri uri = data.getData();
        String name = uri.getLastPathSegment();
        if (requestCode == PICK_FIRMWARE_CODE || requestCode == PICK_KEYS_CODE) {
            boolean keysFile = requestCode == PICK_KEYS_CODE;
            String safe = name == null ? "firmware.bin" : name.replaceAll("[^a-zA-Z0-9._-]", "_");
            File destination = keysFile
                ? new File(getFilesDir(), "system/keys/prod.keys")
                : new File(getFilesDir(), "system/firmware/" + safe);
            boolean ok = copyPrivate(uri, destination);
            if (ok && !keysFile) getPreferences(MODE_PRIVATE).edit()
                .putString("firmware_name", destination.getName()).apply();
            if (systemStatus != null) systemStatus.setText(
                (ok ? "Importação concluída.\n" : "Falha ao importar.\n") + getSystemFilesStatus());
            return;
        }
        if (requestCode != PICK_ROM_CODE) return;
        selectedName = name == null ? "Jogo selecionado" : name;
        String copied = copyToCache(uri, name);
        if (copied == null) {
            if (libraryStatus != null) libraryStatus.setText("Falha ao copiar o arquivo selecionado.");
            return;
        }
        romPath = copied;
        showGameScreen();
        runRom();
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
        } catch (Exception e) {
            return null;
        }
    }

    private void runRom() {
        if (booting || romPath.isEmpty()) return;
        booting = true;
        new Thread(() -> {
            String result;
            try { result = nativeRunRom(romPath, 1L, heldButtons); }
            catch (Throwable t) { result = "Falha no núcleo nativo: " + t.getMessage(); }
            final String message = result == null ? "Núcleo não retornou estado." : result;
            ui.post(() -> {
                booting = false;
                if (gameScreenVisible && gameStatus != null)
                    gameStatus.setText(message + "\n" + nativeGetStatus(heldButtons));
            });
        }, "volt-nx-boot").start();
    }

    @Override public void onBackPressed() {
        if (gameScreenVisible) returnToLibrary();
        else super.onBackPressed();
    }

    @Override protected void onDestroy() {
        ui.removeCallbacks(framePump);
        nativeSetButtons(0L);
        nativeSetSurface(null, 0, 0);
        super.onDestroy();
    }
}
