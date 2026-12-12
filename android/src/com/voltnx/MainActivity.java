package com.voltnx;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.MotionEvent;
import android.view.Surface;
import android.os.ParcelFileDescriptor;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import org.yuzu.yuzu_emu.NativeLibrary;
import org.yuzu.yuzu_emu.features.input.NativeInput;
import android.view.View;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.HashSet;

public class MainActivity extends Activity implements NativeLibrary.MainActivityBridge {
    private static volatile MainActivity activeActivity;
    private static final int PICK_ROM_CODE = 2001;
    private static final int BTN_A = 1 << 0, BTN_B = 1 << 1;
    private static final int BTN_X = 1 << 2, BTN_Y = 1 << 3;
    private static final int BTN_UP = 1 << 4, BTN_DOWN = 1 << 5;
    private static final int BTN_LEFT = 1 << 6, BTN_RIGHT = 1 << 7;
    private static final int BTN_PLUS = 1 << 8, BTN_MINUS = 1 << 9;
    private static final int BTN_L = 1 << 10, BTN_R = 1 << 11;
    private static final int BTN_ZL = 1 << 12, BTN_ZR = 1 << 13;

    static {
        try { System.loadLibrary("volt_nx"); }
        catch (UnsatisfiedLinkError ignored) {}
    }

    public native long nativeAdvanceTicks(long frames);
    public native String nativeGetStatus(long buttons);
    public native String nativeRunRom(String romPath, long frames, long buttons);
    private native void nativeSetSurface(Surface surface);
    private native void nativeSetTouchButton(int buttonMask, boolean pressed);
    private native void nativeSetLeftStick(float x, float y);
    private native void nativeSetRightStick(float x, float y);
    private native void nativeStartContinuousRom(String romPath);
    private native void nativeStopContinuousRom();
    private native String nativeGetContinuousStatus();

    private final Handler uiHandler = new Handler(Looper.getMainLooper());
    private SurfaceView surfaceView;
    private TextView logView;
    private TouchOverlay touchOverlay;
    private String selectedRom = "Nenhuma ROM selecionada";
    private String cachedRomPath = "";
    private boolean autoRunOnRomLoad = true;
    private boolean showTouchControls = true;
    private boolean gameStarted = false;
    private boolean running = false;
    private NativeLibrary yuzu;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        activeActivity = this;
        NativeLibrary.setActivityBridge(this);

        FrameLayout frame = new FrameLayout(this);
        frame.setBackgroundColor(Color.rgb(12, 14, 18));
        LinearLayout content = new LinearLayout(this);
        content.setOrientation(LinearLayout.VERTICAL);
        content.setPadding(18, 18, 18, 18);

        TextView title = new TextView(this);
        title.setText("VOLT-NX Android");
        title.setTextColor(Color.WHITE);
        title.setTextSize(21f);
        content.addView(title);

        surfaceView = new SurfaceView(this);
        LinearLayout.LayoutParams surfaceParams = new LinearLayout.LayoutParams(
            LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f);
        surfaceParams.setMargins(0, 14, 0, 12);
        content.addView(surfaceView, surfaceParams);
        surfaceView.getHolder().addCallback(new SurfaceHolder.Callback() {
            @Override public void surfaceCreated(SurfaceHolder holder) {
                nativeSetSurface(holder.getSurface());
                try { if (yuzu != null) yuzu.surfaceChanged(holder.getSurface()); }
                catch (Throwable error) { logView.setText("Falha ao conectar a superfície Yuzu: " + error.getMessage()); }
                renderSurface(holder, "Pronto");
            }
            @Override public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
                nativeSetSurface(holder.getSurface());
                try { if (yuzu != null) yuzu.surfaceChanged(holder.getSurface()); }
                catch (Throwable error) { logView.setText("Falha ao atualizar a superfície Yuzu: " + error.getMessage()); }
                renderSurface(holder, "Tela " + width + "x" + height);
            }
            @Override public void surfaceDestroyed(SurfaceHolder holder) {
                try { if (yuzu != null) yuzu.surfaceDestroyed(); } catch (Throwable ignored) {}
                nativeSetSurface(null);
            }
        });

        LinearLayout actions = new LinearLayout(this);
        actions.setOrientation(LinearLayout.HORIZONTAL);
        Button pick = new Button(this);
        pick.setText("Escolher ROM");
        pick.setOnClickListener(v -> chooseRom());
        actions.addView(pick, new LinearLayout.LayoutParams(0, -2, 1f));

        Button stop = new Button(this);
        stop.setText("Parar");
        stop.setOnClickListener(v -> stopGame());
        actions.addView(stop, new LinearLayout.LayoutParams(0, -2, 1f));
        content.addView(actions);

        Button config = new Button(this);
        config.setText("Configurações de controles");
        config.setOnClickListener(v -> {
            autoRunOnRomLoad = !autoRunOnRomLoad;
            logView.setText("Início automático: " + (autoRunOnRomLoad ? "ligado" : "desligado")
                + "\\nControles na tela: " + (showTouchControls ? "ligados" : "desligados"));
        });
        content.addView(config);

        ScrollView scroll = new ScrollView(this);
        logView = new TextView(this);
        logView.setTextColor(Color.rgb(220, 225, 235));
        logView.setText("Aguardando ROM...");
        scroll.addView(logView);
        content.addView(scroll, new LinearLayout.LayoutParams(-1, 90));

        frame.addView(content, new FrameLayout.LayoutParams(-1, -1));
        touchOverlay = new TouchOverlay();
        touchOverlay.setVisibility(View.GONE);
        frame.addView(touchOverlay, new FrameLayout.LayoutParams(-1, -1));
        setContentView(frame);

        try {
            if (!NativeLibrary.isNativeLibraryLoaded()) {
                throw new IllegalStateException(
                    "Não foi possível carregar libyuzu-android.so: "
                    + NativeLibrary.getNativeLibraryLoadError());
            }
            yuzu = new NativeLibrary();
            File yuzuDirectory = new File(getFilesDir(), "yuzu");
            if (!yuzuDirectory.exists() && !yuzuDirectory.mkdirs()) {
                throw new IllegalStateException("Não foi possível criar o diretório interno do Yuzu");
            }
            yuzu.setAppDirectory(yuzuDirectory.getAbsolutePath());
            yuzu.initializeGpuDriver(null, null, null, null);
            yuzu.initializeSystem(false);
            logView.setText("Núcleo Yuzu inicializado. Selecione um arquivo compatível.");
        } catch (Throwable error) {
            yuzu = null;
            logView.setText("Núcleo Yuzu indisponível: " + error.getMessage());
        }
    }

    private void chooseRom() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        startActivityForResult(intent, PICK_ROM_CODE);
    }

    private void renderSurface(SurfaceHolder holder, String message) {
        if (holder == null) return;
        Canvas canvas = null;
        try {
            canvas = holder.lockCanvas();
            if (canvas == null) return;
            canvas.drawColor(Color.rgb(25, 31, 43));
            Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
            paint.setColor(Color.WHITE);
            paint.setTextSize(25f);
            canvas.drawText("VOLT-NX | " + message, 24f, 52f, paint);
        } catch (Throwable ignored) {
        } finally {
            if (canvas != null) holder.unlockCanvasAndPost(canvas);
        }
    }

    private void startGameIfReady() {
        if (cachedRomPath.isEmpty() || gameStarted) return;
        if (yuzu == null) {
            logView.setText("O núcleo Yuzu não foi carregado. A compilação precisa incluir libyuzu-android.so.");
            return;
        }
        final String romPath = cachedRomPath;
        gameStarted = true;
        touchOverlay.setVisibility(showTouchControls ? View.VISIBLE : View.GONE);
        logView.setText("Iniciando o núcleo Yuzu em segundo plano...\\n" + selectedRom);
        Thread emulationThread = new Thread(() -> {
            try {
                yuzu.run(romPath, 0, true);
            } catch (Throwable error) {
                uiHandler.post(() -> logView.setText("Falha ao executar no núcleo Yuzu: " + error.getMessage()));
            } finally {
                uiHandler.post(() -> {
                    gameStarted = false;
                    if (touchOverlay != null) touchOverlay.setVisibility(View.GONE);
                });
            }
        }, "VOLT-NX-Yuzu");
        emulationThread.start();
    }

    @Override
    public ParcelFileDescriptor openContentUri(String path, String mode) throws Exception {
        return getContentResolver().openFileDescriptor(Uri.parse(path), mode);
    }

    @Override
    public boolean exists(String path) {
        try (ParcelFileDescriptor fd = getContentResolver().openFileDescriptor(Uri.parse(path), "r")) {
            return fd != null;
        } catch (Exception ignored) { return false; }
    }

    @Override
    public void onEmulationStarted() {
        MainActivity activity = activeActivity;
        if (activity != null) activity.uiHandler.post(() -> {
            if (activity.logView != null) activity.logView.setText("Yuzu: emulação iniciada.\\n" + activity.selectedRom);
        });
    }

    @Override
    public void onEmulationStopped(int status) {
        MainActivity activity = activeActivity;
        if (activity != null) activity.uiHandler.post(() -> {
            if (activity.logView != null) activity.logView.setText("Yuzu encerrou a emulação (código " + status + ").");
        });
    }

    @Override
    public void onProgramChanged(int programIndex) {
        MainActivity activity = activeActivity;
        if (activity != null) activity.uiHandler.post(() -> {
            if (activity.logView != null) activity.logView.setText("Yuzu mudou para o programa " + programIndex + ".");
        });
    }

    private void stopGame() {
        if (gameStarted) {
            try { if (yuzu != null) yuzu.stopEmulation(); } catch (Throwable ignored) {}
            try { nativeStopContinuousRom(); } catch (Throwable ignored) {}
        }
        gameStarted = false;
        if (touchOverlay != null) touchOverlay.releaseAll();
        if (touchOverlay != null) touchOverlay.setVisibility(View.GONE);
        if (surfaceView != null) renderSurface(surfaceView.getHolder(), "Parado");
        if (logView != null) logView.setText("Execução parada.\\n" + selectedRom);
    }

    @Override
    protected void onDestroy() {
        stopGame();
        if (activeActivity == this) activeActivity = null;
        NativeLibrary.setActivityBridge(null);
        super.onDestroy();
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != PICK_ROM_CODE || resultCode != RESULT_OK || data == null || data.getData() == null) return;
        Uri uri = data.getData();
        selectedRom = uri.toString();
        String copied = copyUriToCache(uri);
        if (copied == null) {
            logView.setText("Falha ao copiar o arquivo selecionado.");
            return;
        }
        cachedRomPath = copied;
        gameStarted = false;
        logView.setText("Arquivo selecionado:\\n" + selectedRom + "\\n" + copied);
        if (autoRunOnRomLoad) startGameIfReady();
    }

    private String copyUriToCache(Uri uri) {
        String ext = ".nsp";
        String rawName = uri.getLastPathSegment();
        if (rawName != null && rawName.contains(".")) {
            String candidate = rawName.substring(rawName.lastIndexOf('.')).replaceAll("[^a-zA-Z0-9.]", "");
            if (candidate.length() >= 2 && candidate.length() <= 8) ext = candidate;
        }
        File outFile = new File(getCacheDir(), "selected_rom" + ext);
        try (InputStream in = getContentResolver().openInputStream(uri);
             OutputStream out = new FileOutputStream(outFile)) {
            if (in == null) return null;
            byte[] buffer = new byte[65536];
            int count;
            while ((count = in.read(buffer)) != -1) out.write(buffer, 0, count);
            out.flush();
            return outFile.getAbsolutePath();
        } catch (Throwable error) {
            return null;
        }
    }

    private final class TouchOverlay extends View {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private int activeButtons = 0;
        private float stickX = 0f, stickY = 0f;
        private float rightStickX = 0f, rightStickY = 0f;
        private int stickPointer = -1, rightStickPointer = -1;
        private final HashSet<Integer> screenPointers = new HashSet<>();

        TouchOverlay() {
            super(MainActivity.this);
            setLayerType(View.LAYER_TYPE_SOFTWARE, null);
        }

        private float unit(float fraction) { return getWidth() * fraction; }
        private boolean inside(float x, float y, float cx, float cy, float radius) {
            float dx = x - cx, dy = y - cy;
            return dx * dx + dy * dy <= radius * radius;
        }

        private int buttonAt(float x, float y) {
            float w = getWidth(), h = getHeight(), r = Math.min(w, h) * 0.047f;
            if (inside(x,y,w*.865f,h*.70f,r)) return BTN_A;
            if (inside(x,y,w*.785f,h*.78f,r)) return BTN_B;
            if (inside(x,y,w*.785f,h*.62f,r)) return BTN_X;
            if (inside(x,y,w*.705f,h*.70f,r)) return BTN_Y;
            if (inside(x,y,w*.20f,h*.16f,r*1.05f)) return BTN_ZL;
            if (inside(x,y,w*.34f,h*.16f,r*1.05f)) return BTN_L;
            if (inside(x,y,w*.66f,h*.16f,r*1.05f)) return BTN_R;
            if (inside(x,y,w*.80f,h*.16f,r*1.05f)) return BTN_ZR;
            if (inside(x,y,w*.47f,h*.88f,r*.72f)) return BTN_MINUS;
            if (inside(x,y,w*.55f,h*.88f,r*.72f)) return BTN_PLUS;
            float dx=x-w*.38f, dy=y-h*.70f, dr=r*.90f;
            if (inside(x,y,w*.38f,h*.70f,dr*2.0f)) {
                if (Math.abs(dx) > Math.abs(dy)) return dx < 0 ? BTN_LEFT : BTN_RIGHT;
                return dy < 0 ? BTN_UP : BTN_DOWN;
            }
            return 0;
        }

        private int yuzuButtonId(int mask) {
            switch (mask) {
                case BTN_A: return 0;
                case BTN_B: return 1;
                case BTN_X: return 2;
                case BTN_Y: return 3;
                case BTN_L: return 6;
                case BTN_R: return 7;
                case BTN_ZL: return 8;
                case BTN_ZR: return 9;
                case BTN_PLUS: return 10;
                case BTN_MINUS: return 11;
                case BTN_LEFT: return 12;
                case BTN_UP: return 13;
                case BTN_RIGHT: return 14;
                case BTN_DOWN: return 15;
                default: return 0;
            }
        }

        private void updateTouches(MotionEvent event, int skipIndex) {
            int newMask = 0;
            HashSet<Integer> newScreenPointers = new HashSet<>();
            float newX = 0f, newY = 0f, newRightX = 0f, newRightY = 0f;
            int newStickPointer = -1, newRightStickPointer = -1;
            float leftCx = getWidth() * .17f, leftCy = getHeight() * .73f;
            float leftRadius = Math.min(getWidth(), getHeight()) * .15f;
            float rightCx = getWidth() * .84f, rightCy = getHeight() * .43f;
            float rightRadius = Math.min(getWidth(), getHeight()) * .105f;
            for (int i = 0; i < event.getPointerCount(); i++) {
                if (i == skipIndex) continue;
                float x = event.getX(i), y = event.getY(i);
                int id = event.getPointerId(i);
                if (inside(x, y, leftCx, leftCy, leftRadius * 1.45f)) {
                    float nx = (x - leftCx) / leftRadius;
                    float ny = (y - leftCy) / leftRadius;
                    float length = (float)Math.sqrt(nx * nx + ny * ny);
                    if (length > 1f) { nx /= length; ny /= length; }
                    newX = nx;
                    newY = ny;
                    newStickPointer = id;
                } else if (inside(x, y, rightCx, rightCy, rightRadius * 1.55f)) {
                    float nx = (x - rightCx) / rightRadius;
                    float ny = (y - rightCy) / rightRadius;
                    float length = (float)Math.sqrt(nx * nx + ny * ny);
                    if (length > 1f) { nx /= length; ny /= length; }
                    newRightX = nx;
                    newRightY = ny;
                    newRightStickPointer = id;
                } else {
                    int button = buttonAt(x, y);
                    if (button != 0) {
                        newMask |= button;
                    } else {
                        newScreenPointers.add(id);
                        float nx = getWidth() == 0 ? 0f : x / getWidth();
                        float ny = getHeight() == 0 ? 0f : y / getHeight();
                        if (screenPointers.contains(id)) NativeInput.onTouchMoved(id, nx, ny);
                        else NativeInput.onTouchPressed(id, nx, ny);
                    }
                }
            }
            for (int oldId : screenPointers) {
                if (!newScreenPointers.contains(oldId)) NativeInput.onTouchReleased(oldId);
            }
            screenPointers.clear();
            screenPointers.addAll(newScreenPointers);
            int changed = activeButtons ^ newMask;
            for (int bit = 0; bit < 14; bit++) {
                int mask = 1 << bit;
                if ((changed & mask) != 0) {
                    boolean pressed = (newMask & mask) != 0;
                    nativeSetTouchButton(mask, pressed);
                    NativeInput.onOverlayButtonEventImpl(0, yuzuButtonId(mask), pressed ? 1 : 0);
                }
            }
            activeButtons = newMask;
            stickX = newX;
            stickY = newY;
            rightStickX = newRightX;
            rightStickY = newRightY;
            stickPointer = newStickPointer;
            rightStickPointer = newRightStickPointer;
            nativeSetLeftStick(stickX, stickY);
            nativeSetRightStick(rightStickX, rightStickY);
            NativeInput.onOverlayJoystickEventImpl(0, 0, stickX, stickY);
            NativeInput.onOverlayJoystickEventImpl(0, 1, rightStickX, rightStickY);
            invalidate();
        }

        void releaseAll() {
            for (int id : screenPointers) NativeInput.onTouchReleased(id);
            screenPointers.clear();
            for (int bit = 0; bit < 14; bit++) {
                int mask = 1 << bit;
                if ((activeButtons & mask) != 0) {
                    nativeSetTouchButton(mask, false);
                    NativeInput.onOverlayButtonEventImpl(0, yuzuButtonId(mask), 0);
                }
            }
            activeButtons = 0;
            stickX = stickY = rightStickX = rightStickY = 0f;
            stickPointer = rightStickPointer = -1;
            nativeSetLeftStick(0f, 0f);
            nativeSetRightStick(0f, 0f);
            NativeInput.onOverlayJoystickEventImpl(0, 0, 0f, 0f);
            NativeInput.onOverlayJoystickEventImpl(0, 1, 0f, 0f);
            invalidate();
        }

        @Override public boolean onTouchEvent(MotionEvent event) {
            if (event.getActionMasked() == MotionEvent.ACTION_CANCEL) {
                releaseAll();
                return true;
            }
            int skip = event.getActionMasked() == MotionEvent.ACTION_POINTER_UP
                ? event.getActionIndex() : -1;
            if (event.getActionMasked() == MotionEvent.ACTION_UP) skip = 0;
            updateTouches(event, skip);
            return true;
        }

        private void circle(Canvas c, float x, float y, float radius, String label, boolean pressed) {
            paint.setColor(pressed ? Color.argb(190, 45, 145, 230) : Color.argb(125, 35, 43, 57));
            paint.setStyle(Paint.Style.FILL);
            c.drawCircle(x, y, radius, paint);
            paint.setColor(Color.argb(220, 235, 240, 248));
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(2.5f);
            c.drawCircle(x, y, radius, paint);
            paint.setStyle(Paint.Style.FILL);
            paint.setTextAlign(Paint.Align.CENTER);
            paint.setTextSize(radius * .78f);
            c.drawText(label, x, y + radius * .28f, paint);
        }

        @Override protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            float w=getWidth(), h=getHeight(), r=Math.min(w,h)*.047f;
            paint.setColor(Color.argb(45, 0, 0, 0));
            canvas.drawRect(0,0,w,h,paint);
            float cx=w*.17f, cy=h*.73f, sr=Math.min(w,h)*.15f;
            paint.setColor(Color.argb(100, 210, 220, 235));
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(3f);
            canvas.drawCircle(cx,cy,sr,paint);
            paint.setStyle(Paint.Style.FILL);
            canvas.drawCircle(cx+stickX*sr,cy+stickY*sr,sr*.42f,paint);
            float rcx=w*.84f, rcy=h*.43f, rsr=Math.min(w,h)*.105f;
            paint.setColor(Color.argb(100, 210, 220, 235));
            paint.setStyle(Paint.Style.STROKE);
            canvas.drawCircle(rcx,rcy,rsr,paint);
            paint.setStyle(Paint.Style.FILL);
            canvas.drawCircle(rcx+rightStickX*rsr,rcy+rightStickY*rsr,rsr*.42f,paint);
            circle(canvas,w*.865f,h*.70f,r,"A",(activeButtons&BTN_A)!=0);
            circle(canvas,w*.785f,h*.78f,r,"B",(activeButtons&BTN_B)!=0);
            circle(canvas,w*.785f,h*.62f,r,"X",(activeButtons&BTN_X)!=0);
            circle(canvas,w*.705f,h*.70f,r,"Y",(activeButtons&BTN_Y)!=0);
            circle(canvas,w*.20f,h*.16f,r,"ZL",(activeButtons&BTN_ZL)!=0);
            circle(canvas,w*.34f,h*.16f,r,"L",(activeButtons&BTN_L)!=0);
            circle(canvas,w*.66f,h*.16f,r,"R",(activeButtons&BTN_R)!=0);
            circle(canvas,w*.80f,h*.16f,r,"ZR",(activeButtons&BTN_ZR)!=0);
            circle(canvas,w*.47f,h*.88f,r*.72f,"-",(activeButtons&BTN_MINUS)!=0);
            circle(canvas,w*.55f,h*.88f,r*.72f,"+",(activeButtons&BTN_PLUS)!=0);
            circle(canvas,w*.38f,h*.70f,r*1.55f,"D",(activeButtons&(BTN_UP|BTN_DOWN|BTN_LEFT|BTN_RIGHT))!=0);
        }
    }

    @Override protected void onPause() {
        if (touchOverlay != null) touchOverlay.releaseAll();
        try {
            if (yuzu != null && yuzu.isRunning() && !yuzu.isPaused()) yuzu.pauseEmulation();
        } catch (Throwable ignored) {}
        super.onPause();
    }

    @Override protected void onResume() {
        super.onResume();
        try {
            if (yuzu != null && yuzu.isRunning() && yuzu.isPaused()) yuzu.unpauseEmulation();
        } catch (Throwable ignored) {}
    }
}
