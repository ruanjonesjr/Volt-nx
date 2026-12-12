package com.voltnx.app;

import android.app.Activity;
import android.content.Intent;
import android.content.res.AssetManager;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Environment;
import android.view.Gravity;
import android.widget.Button;
import android.widget.EditText;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.File;

public class MainActivity extends Activity {
    private static final int REQ_PICK_ROM = 1001;
    private static String nativeLoadError = null;

    private EditText romPathInput;
    private TextView consoleView;

    static {
        try {
            System.loadLibrary("volt_nx");
        } catch (Throwable t) {
            nativeLoadError = t.getClass().getSimpleName() + ": " + t.getMessage();
        }
    }

    public native String runEmulatorSmokeTest(AssetManager assetManager, String romPath);

    private GradientDrawable makeCardBg(int fillColor, int strokeColor, float radiusDp) {
        float density = getResources().getDisplayMetrics().density;
        GradientDrawable d = new GradientDrawable();
        d.setColor(fillColor);
        d.setStroke((int) (1 * density), strokeColor);
        d.setCornerRadius(radiusDp * density);
        return d;
    }

    private Button makeActionButton(String label, int bgColor, int textColor) {
        float density = getResources().getDisplayMetrics().density;
        Button btn = new Button(this);
        btn.setText(label);
        btn.setAllCaps(false);
        btn.setTextSize(13f);
        btn.setTypeface(Typeface.DEFAULT_BOLD);
        btn.setTextColor(textColor);
        btn.setBackground(makeCardBg(bgColor, Color.parseColor("#334155"), 8f));
        int px = (int) (14 * density);
        int py = (int) (10 * density);
        btn.setPadding(px, py, px, py);
        return btn;
    }

    private String resolvePathFromUri(Uri uri) {
        if (uri == null) return "";
        if ("file".equalsIgnoreCase(uri.getScheme())) {
            return uri.getPath() != null ? uri.getPath() : "";
        }
        String path = uri.getPath();
        if (path != null) {
            int colon = path.indexOf(':');
            if (colon >= 0 && colon + 1 < path.length()) {
                String rel = path.substring(colon + 1);
                File candidate = new File(Environment.getExternalStorageDirectory(), rel);
                if (candidate.exists()) {
                    return candidate.getAbsolutePath();
                }
                return new File("/sdcard", rel).getAbsolutePath();
            }
        }
        return uri.toString();
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == REQ_PICK_ROM && resultCode == RESULT_OK && data != null) {
            Uri uri = data.getData();
            String resolved = resolvePathFromUri(uri);
            if (!resolved.isEmpty() && romPathInput != null) {
                romPathInput.setText(resolved);
            }
            if (consoleView != null) {
                consoleView.setText("Arquivo selecionado:\n" + resolved + "\n\nToque em 'Iniciar Teste' para inspecionar.");
            }
        }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        float density = getResources().getDisplayMetrics().density;
        int pad = (int) (16 * density);

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        root.setBackgroundColor(Color.parseColor("#0B0F19"));
        root.setPadding(pad, (int) (28 * density), pad, pad);

        LinearLayout header = new LinearLayout(this);
        header.setOrientation(LinearLayout.HORIZONTAL);
        header.setGravity(Gravity.CENTER_VERTICAL);
        header.setBackground(makeCardBg(Color.parseColor("#131B2E"), Color.parseColor("#1E293B"), 10f));
        header.setPadding(pad, (int) (12 * density), pad, (int) (12 * density));

        TextView titleView = new TextView(this);
        titleView.setText("VOLT-NX");
        titleView.setTextColor(Color.parseColor("#F8FAFC"));
        titleView.setTextSize(20f);
        titleView.setTypeface(Typeface.DEFAULT_BOLD);

        TextView badgeView = new TextView(this);
        badgeView.setText("  SWITCH CORE • JNI");
        badgeView.setTextColor(Color.parseColor("#38BDF8"));
        badgeView.setTextSize(12f);
        badgeView.setTypeface(Typeface.MONOSPACE);

        header.addView(titleView);
        header.addView(badgeView);
        root.addView(header);

        LinearLayout romCard = new LinearLayout(this);
        romCard.setOrientation(LinearLayout.VERTICAL);
        romCard.setBackground(makeCardBg(Color.parseColor("#111827"), Color.parseColor("#1E293B"), 10f));
        romCard.setPadding((int) (12 * density), (int) (12 * density), (int) (12 * density), (int) (12 * density));
        LinearLayout.LayoutParams romParams = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        romParams.topMargin = (int) (12 * density);
        romCard.setLayoutParams(romParams);

        TextView romLabel = new TextView(this);
        romLabel.setText("CAMINHO DA ROM (.NSP / .XCI / .NRO)");
        romLabel.setTextColor(Color.parseColor("#94A3B8"));
        romLabel.setTextSize(11f);
        romLabel.setTypeface(Typeface.DEFAULT_BOLD);
        romCard.addView(romLabel);

        romPathInput = new EditText(this);
        romPathInput.setText("/sdcard/Download/jogo.nsp");
        romPathInput.setTextColor(Color.parseColor("#E2E8F0"));
        romPathInput.setHintTextColor(Color.parseColor("#64748B"));
        romPathInput.setTextSize(13f);
        romPathInput.setTypeface(Typeface.MONOSPACE);
        romPathInput.setSingleLine(true);
        LinearLayout.LayoutParams inputParams = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        inputParams.topMargin = (int) (6 * density);
        romPathInput.setLayoutParams(inputParams);
        romCard.addView(romPathInput);

        root.addView(romCard);

        HorizontalScrollView actionScroll = new HorizontalScrollView(this);
        actionScroll.setHorizontalScrollBarEnabled(false);
        LinearLayout.LayoutParams actionScrollParams = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        actionScrollParams.topMargin = (int) (12 * density);
        actionScroll.setLayoutParams(actionScrollParams);

        LinearLayout actionRow = new LinearLayout(this);
        actionRow.setOrientation(LinearLayout.HORIZONTAL);

        Button runBtn = makeActionButton("Iniciar Teste", Color.parseColor("#0284C7"), Color.WHITE);
        Button pickBtn = makeActionButton("Escolher ROM", Color.parseColor("#1D4ED8"), Color.WHITE);
        Button clearBtn = makeActionButton("Limpar Log", Color.parseColor("#1E293B"), Color.parseColor("#CBD5E1"));

        LinearLayout.LayoutParams btnGap = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        btnGap.rightMargin = (int) (8 * density);
        runBtn.setLayoutParams(btnGap);
        pickBtn.setLayoutParams(btnGap);

        actionRow.addView(runBtn);
        actionRow.addView(pickBtn);
        actionRow.addView(clearBtn);
        actionScroll.addView(actionRow);
        root.addView(actionScroll);

        consoleView = new TextView(this);
        consoleView.setTextColor(Color.parseColor("#CBD5E1"));
        consoleView.setTextSize(12.5f);
        consoleView.setTypeface(Typeface.MONOSPACE);
        consoleView.setBackground(makeCardBg(Color.parseColor("#090D16"), Color.parseColor("#1E293B"), 10f));
        consoleView.setPadding((int) (12 * density), (int) (12 * density), (int) (12 * density), (int) (12 * density));

        ScrollView consoleScroll = new ScrollView(this);
        consoleScroll.setFillViewport(true);
        LinearLayout.LayoutParams consoleParams = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, 0, 1f);
        consoleParams.topMargin = (int) (12 * density);
        consoleScroll.setLayoutParams(consoleParams);
        consoleScroll.addView(consoleView);
        root.addView(consoleScroll);

        final Runnable executeCore = () -> {
            if (autoRunRomEnabled && romPathInput != null) {
                String p = romPathInput.getText().toString().trim();
                if (!p.isEmpty()) startContinuousRomNow(p);
            }

            String target = romPathInput.getText().toString().trim();
            if (nativeLoadError != null) {
                consoleView.setText("[FALHA NATIVA]\n" + nativeLoadError);
                return;
            }
            try {
                String report = runEmulatorSmokeTest(getAssets(), target);
                consoleView.setText("ROM: " + (target.isEmpty() ? "(padrao)" : target) + "\n\n" + report);
            } catch (Throwable t) {
                consoleView.setText("[ERRO JNI]\n" + t.getClass().getSimpleName() + ": " + t.getMessage());
            }
        };

        runBtn.setOnClickListener(v -> executeCore.run());
        pickBtn.setOnClickListener(v -> {
            try {
                Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
                intent.addCategory(Intent.CATEGORY_OPENABLE);
                intent.setType("*/*");
                startActivityForResult(intent, REQ_PICK_ROM);
            } catch (Throwable t) {
                consoleView.setText("[SELETOR INDISPONIVEL]\n" + t.getMessage());
            }
        });
        clearBtn.setOnClickListener(v -> consoleView.setText("Log limpo. Informe ou escolha uma ROM e toque em 'Iniciar Teste'."));

        consoleView.setText("VOLT-NX pronto para inspeção de ROM e núcleo.\nEscolha ou digite o caminho do arquivo e toque em 'Iniciar Teste'.");
        setContentView(root);
    }

    private final android.os.Handler continuousUiHandler = new android.os.Handler(android.os.Looper.getMainLooper());
    private boolean autoRunRomEnabled = true;
    private boolean continuousPollActive = false;

    private final Runnable continuousStatusPoll = new Runnable() {
        @Override
        public void run() {
            if (!continuousPollActive) return;
            try {
                if (nativeLoadError == null && consoleView != null) {
                    String st = nativeGetContinuousStatus();
                    if (st != null && !st.isEmpty()) {
                        consoleView.setText(st);
                    }
                }
            } catch (Throwable ignored) {}
            continuousUiHandler.postDelayed(this, 250L);
        }
    };

    private void startContinuousRomNow(String romPath) {
        if (nativeLoadError != null || romPath == null || romPath.trim().isEmpty()) return;
        try {
            nativeStartContinuousRom(romPath.trim());
            continuousPollActive = true;
            continuousUiHandler.removeCallbacks(continuousStatusPoll);
            continuousUiHandler.post(continuousStatusPoll);
        } catch (Throwable t) {
            if (consoleView != null) {
                consoleView.setText("[ERRO CONTINUO]\n" + t.getClass().getSimpleName() + ": " + t.getMessage());
            }
        }
    }


    public native void nativeStartContinuousRom(String romPath);
    public native void nativeStopContinuousRom();
    public native String nativeGetContinuousStatus();

}
