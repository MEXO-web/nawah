package com.nawah.engine;

import android.app.NativeActivity;
import android.graphics.Color;
import android.os.Bundle;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.SurfaceView;
import android.view.ViewGroup;
import android.widget.TextView;

// The engine's activity: the native GL surface, with one line of text on top of
// it until the first frame is drawn.
//
// The text is a real view in the app's own window, not a toast, because a toast
// is not captured by a screen recorder and disappears on its own. This stays up
// until the engine says it has drawn, and if the engine fails it keeps the last
// thing it said. A phone with no adb then has somewhere to look.
public class EngineActivity extends NativeActivity {

    private TextView overlay;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        overlay = new TextView(this);
        overlay.setText("Nawah is starting");
        overlay.setTextColor(Color.WHITE);
        overlay.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16f);
        overlay.setGravity(Gravity.CENTER);
        overlay.setBackgroundColor(Color.rgb(20, 23, 28));
        overlay.setPadding(48, 48, 48, 48);

        addContentView(overlay, new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

        // NativeActivity's content view is a SurfaceView, and a surface is its own
        // compositor layer: by default it is drawn over this window's views, which
        // hides the text. As a media overlay it goes behind the window instead, so
        // the text stays on top of the black until the engine has something
        // better to show.
        ViewGroup content = (ViewGroup) findViewById(android.R.id.content);
        if (content != null) {
            for (int i = 0; i < content.getChildCount(); ++i) {
                if (content.getChildAt(i) instanceof SurfaceView) {
                    ((SurfaceView) content.getChildAt(i)).setZOrderMediaOverlay(true);
                }
            }
        }
    }

    // Called from the engine (JNI) as it loads. Safe from any thread.
    public void setEngineStatus(final String text) {
        runOnUiThread(new Runnable() {
            @Override public void run() {
                if (overlay != null && overlay.getVisibility() == TextView.VISIBLE) {
                    overlay.setText(text);
                }
            }
        });
    }

    // Called from the engine (JNI) once a frame has been swapped: from here on
    // the screen speaks for itself.
    public void engineFirstFrame() {
        runOnUiThread(new Runnable() {
            @Override public void run() {
                if (overlay != null) overlay.setVisibility(TextView.GONE);
            }
        });
    }
}
