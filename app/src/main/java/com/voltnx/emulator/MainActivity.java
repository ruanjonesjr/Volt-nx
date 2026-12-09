package com.voltnx.emulator;

import android.app.Activity;
import android.os.Bundle;
import android.widget.TextView;

public class MainActivity extends Activity {
    static {
        System.loadLibrary("volt_nx_jni");
    }

    public native String nativeDiagnosticsSummary();

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        TextView tv = new TextView(this);
        tv.setPadding(32, 32, 32, 32);
        tv.setText("VOLT-NX\n" + nativeDiagnosticsSummary());
        setContentView(tv);
    }
}
